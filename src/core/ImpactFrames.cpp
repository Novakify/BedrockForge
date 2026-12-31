#include "core/HookSafe.h"
#include "core/ImpactFrames.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <random>

#include "ll/api/event/entity/ActorHurtEvent.h"
#include "ll/api/event/render/UIRenderEvent.h"
#include "ll/api/memory/Hook.h"

#include "mc/world/actor/Actor.h"
#include "mc/world/actor/ActorDamageSource.h"
#include "mc/world/actor/player/Player.h"
#include "mc/client/player/LocalPlayer.h"

#include "bf/Hud.h"

namespace bedrock_forge::impact {

namespace {
using clock = std::chrono::steady_clock;

std::atomic<long long> gLocalPlayer{0};
std::atomic<int64_t>   gImpactAtMs{0}; // when the last impact started (steady clock ms)
std::atomic<uint32_t>  gImpactSeq{0};  // bumps per impact; render thread plays the sound once per bump
std::atomic<float>     gImpactDamage{0};

// Trigger-rule state (hurt events arrive on the integrated server thread).
std::mutex   gRuleMutex;
float        gChance    = -1.0f; // -1 = not initialised from settings yet
int64_t      gLastHitMs = 0;
std::mt19937 gRand{std::random_device{}()};

int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(clock::now().time_since_epoch()).count();
}
Settings const* gSettings = nullptr;

bool passesRules(Settings const& s, float damage) {
    if (damage < s.minDamage) return false;
    std::lock_guard lock(gRuleMutex);
    int64_t const now = nowMs();
    if (gChance < 0 || now - gLastHitMs > s.chanceRecoverMs) gChance = s.chance;
    gLastHitMs = now;
    if (s.cooldownMs > 0 && now - gImpactAtMs.load() < s.cooldownMs) return false;
    if (std::uniform_real_distribution<float>(0.0f, 1.0f)(gRand) >= gChance) return false;
    gChance = std::max(0.0f, gChance - s.chanceDecay);
    return true;
}

void fire(float damage) {
    gImpactDamage = damage;
    gImpactAtMs   = nowMs();
    ++gImpactSeq;
}

std::atomic<void (*)()> gCritListener{nullptr};
std::atomic<int64_t>    gCritHeardAt{0};
std::atomic<int64_t>    gLastCritAt{0};
// A crit can be reported twice in single-player (server Player + client LocalPlayer): 1 trigger per 100 ms.
void onCrit(char const*) {
    gLastCritAt = nowMs();
    if (auto* fn = gCritListener.load(); fn && nowMs() - gCritHeardAt.load() > 100) { gCritHeardAt = nowMs(); fn(); }
    auto const* s = gSettings;
    if (!s || !s->enabled || !s->critOnly) return;
    if (nowMs() - gImpactAtMs.load() < 100) return;
    if (!passesRules(*s, s->minDamage)) return; // crits always count as a "full" hit; chance/cooldown still apply
    fire(6.0f);
}

// Tiny deterministic RNG so each impact keeps the same line pattern for its whole duration.
struct Rng {
    uint32_t s;
    float    next() {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return (s & 0xFFFFFF) / float(0xFFFFFF);
    }
};

void drawSpeedLines(MinecraftUIRenderContext& ctx, float w, float h, int count, uint32_t seed, Rgb c, float alpha) {
    Rng   rng{seed * 2654435761u + 1u};
    float cx = w * 0.5f, cy = h * 0.5f;
    for (int i = 0; i < count; ++i) {
        float thick = 0.6f + rng.next() * 1.6f;
        float reach = 0.35f + rng.next() * 0.45f; // how far toward the centre (fraction of half-size)
        float a     = alpha * (0.5f + rng.next() * 0.5f);
        bf::hud::Rgba col{c.r, c.g, c.b, a};
        switch (i % 4) {
        case 0: bf::hud::fillBox(ctx, 0, rng.next() * h, cx * reach, thick, col); break;          // left
        case 1: { float len = cx * reach; bf::hud::fillBox(ctx, w - len, rng.next() * h, len, thick, col); break; } // right
        case 2: bf::hud::fillBox(ctx, rng.next() * w, 0, thick, cy * reach, col); break;          // top
        default: { float len = cy * reach; bf::hud::fillBox(ctx, rng.next() * w, h - len, thick, len, col); break; } // bottom
        }
    }
}

void drawVignette(MinecraftUIRenderContext& ctx, float w, float h, float alpha) {
    // Four stacked bands per edge approximate a soft vignette with plain rectangles.
    for (int i = 0; i < 4; ++i) {
        float t = (i + 1) * 0.04f, a = alpha * (0.35f - i * 0.07f);
        bf::hud::fillBox(ctx, 0, 0, w, h * t, {0, 0, 0, a});
        bf::hud::fillBox(ctx, 0, h * (1 - t), w, h * t, {0, 0, 0, a});
        bf::hud::fillBox(ctx, 0, 0, w * t, h, {0, 0, 0, a});
        bf::hud::fillBox(ctx, w * (1 - t), 0, w * t, h, {0, 0, 0, a});
    }
}
} // namespace

LL_TYPE_INSTANCE_HOOK(BfCritHook, ll::memory::HookPriority::Normal, Player, &Player::$emitCriticalHitParticles, void,
                      Actor const& target, int particleCount) {
    origin(target, particleCount);
    if (gLocalPlayer != 0 && getOrCreateUniqueID().rawID == gLocalPlayer) onCrit("player");
}
LL_TYPE_INSTANCE_HOOK(BfLocalCritHook, ll::memory::HookPriority::Normal, LocalPlayer, &LocalPlayer::$emitCriticalHitParticles, void,
                      Actor const& target, int particleCount) {
    origin(target, particleCount);
    // (2026-11-24) not a crit by itself: on Hive the client draws its own predicted crit on a falling hit the server
    // never counts. Single-player crits come through the server Player above, server crits through the AnimatePacket.
}

void setLocalPlayerId(long long rawId) { gLocalPlayer = rawId; }
void setCritListener(void (*fn)()) { gCritListener = fn; }
namespace { std::atomic<uint64_t> gMyTarget{0}, gMyRid{0}; std::atomic<int64_t> gMyAttackAt{0}; }
void noteMyAttack(uint64_t targetRid, uint64_t myRid) { gMyTarget = targetRid; gMyRid = myRid; gMyAttackAt = nowMs(); }
void reportServerCrit(uint64_t rid) {
    if (rid == 0 || nowMs() - gMyAttackAt.load() > 700) return;
    if (rid != gMyTarget.load() && rid != gMyRid.load()) return;   // someone else's crit nearby
    onCrit("server");
}
int64_t lastCritMs() { return gLastCritAt.load(); }

void uninstall() {
    bf::HookHold hookHoldOut;
    BfCritHook::unhook();
    BfLocalCritHook::unhook();
    gSettings = nullptr;
}

void install(bf::events::Subscriptions& subs, ll::mod::NativeMod& mod, Settings const& s) {
    gSettings = &s;
    bf::HookHold hookHold;
    BfCritHook::hook();
    BfLocalCritHook::hook();
    // Integrated-server thread in single-player. Only atomics / the rule mutex are touched here.
    subs.on<ll::event::ActorHurtEvent>([&s](ll::event::ActorHurtEvent& ev) {
        if (!s.enabled || s.critOnly || gLocalPlayer == 0) return;
        auto const& src = ev.source();
        if (!src.isEntitySource()) return;
        if (src.getDamagingEntityUniqueID().rawID != gLocalPlayer) return;
        if (!passesRules(s, ev.damage())) return;
        fire(ev.damage());
    });

    // Client render thread: draw the frames and play the sound.
    subs.on<ll::event::AfterUIRenderEvent>([&s, &mod](ll::event::AfterUIRenderEvent& ev) {
        static uint32_t soundedSeq = 0;
        if (!s.enabled) return;
        auto& view = ev.screenView();
        if (!bf::hud::isHudScreen(view)) return;

        int64_t const at = gImpactAtMs.load();
        if (at == 0) return;
        int64_t const t      = nowMs() - at;
        int const     length = std::max(1, s.lengthMs);
        if (t < 0 || t > length + s.fadeMs) return;

        auto&          ctx = ev.uiRenderContext();
        uint32_t const seq = gImpactSeq.load();
        if (seq != soundedSeq) {
            soundedSeq = seq;
            if (s.pitch > 0.0f) ctx.mClient.playUI(s.sound, s.volume, s.pitch);
            mod.getLogger().debug("[BF] impact #{} dmg {:.1f}", seq, gImpactDamage.load());
        }

        float const w = view.mSize->x, h = view.mSize->y;
        float const k = std::clamp(s.intensity, 0.0f, 1.0f);
        int const   lines =
            s.speedLines ? static_cast<int>(s.lines * std::clamp(gImpactDamage.load() / 6.0f, 0.6f, 1.6f)) : 0;

        if (t < length) {
            int const  frames = std::max(1, s.frameCount);
            int const  idx    = static_cast<int>(t * frames / length);
            bool const swap   = s.alternate && (idx % 2 == 1);
            Rgb const  bg     = swap ? s.foreground : s.background;
            Rgb const  fg     = swap ? s.background : s.foreground;
            if (s.backgroundAlpha > 0) bf::hud::fillBox(ctx, 0, 0, w, h, {bg.r, bg.g, bg.b, s.backgroundAlpha * k});
            if (s.useFrameTextures && s.frameTextures > 0) {
                // Burst animation runs across the whole sequence; 16:9 masks are stretched to the screen.
                int const tex = std::min(s.frameTextures - 1, static_cast<int>(t * s.frameTextures / length));
                bf::hud::drawTexture(ctx, s.framePath + std::to_string(tex), 0, 0, w, h, {fg.r, fg.g, fg.b, k});
            }
            drawSpeedLines(ctx, w, h, lines, seq + idx * 7u, fg, 0.95f * k);
        } else if (s.fadeMs > 0) {
            float fade = 1.0f - float(t - length) / float(s.fadeMs);
            drawVignette(ctx, w, h, fade * k);
            drawSpeedLines(ctx, w, h, lines / 2, seq, {1, 1, 1}, 0.6f * fade * k);
        }
    });
}

} // namespace bedrock_forge::impact
