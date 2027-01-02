// Bedrock Forge client - emotes (see Emotes.h, docs/EMOTES.md). Original code for Bedrock Forge.
#include "client/Emotes.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <format>
#include <fstream>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

#include "ll/api/event/render/UIRenderEvent.h"
#include "ll/api/memory/Hook.h"

#include "mc/client/game/IClientInstance.h"
#include "mc/client/options/IOptionRegistry.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/deps/core/image/Image.h"
#include "mc/deps/core/string/HashedString.h"
#include "mc/util/MolangScriptArg.h"
#include "mc/util/MolangVariableMap.h"
#include "mc/util/ThreadOwner.h"
#include "mc/deps/json/Value.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/actor/animation/ActorSkeletalAnimationPlayer.h"
#include "mc/world/actor/animation/ApplyAnimationContext.h"
#include "mc/world/actor/animation/BoneOrientation.h"
#include "mc/world/actor/animation/BoneOrientationTransform.h"
#include "mc/world/actor/player/AnimatedImageData.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/actor/player/SerializedSkinImpl.h"
#include "mc/world/actor/player/SerializedSkinRef.h"
#include "mc/world/actor/player/SkinImage.h"

#include "bf/Events.h"
#include "bf/Hud.h"
#include "Dev.h"
#include "client/ForgeRender.h"
#include "figura/win/DynTex.h"
#include "client/Menu.h"
#include "client/Module.h"
#include "client/SkinBake.h"
#include "core/HookSafe.h"
#include "core/Win32Input.h"
#include "lyrics/core/Json.h"

namespace bedrock_forge::client::emotes {
namespace w32 = bedrock_forge::win32;
namespace fs  = std::filesystem;
namespace {

char const* const kRenderer = "bf:emote_player";
char const* const kVanilla  = "minecraft:player";

struct Entry {
    Info              info;
    Clip              clip;
    std::atomic<bool> ready{false};
    std::atomic<float> peak{34.f};
};

std::vector<std::unique_ptr<Entry>> gEntries;
std::vector<Info>                   gList;
std::vector<std::string>            gSections;
std::set<std::string>               gFav;
std::mutex                          gFavMutex;
fs::path                            gFavFile;
std::thread*                        gLoader = nullptr;   // never destroyed: a joinable std::thread in a global ends the process at exit
std::atomic<bool>                   gQuit{false};
bf::events::Subscriptions           gSubs;

// ---- your look: read on the game's thread, turned into a plain skin by a worker when it is a Character Creator one
std::mutex        gSkinMutex;
Skin              gSkin;                      // for the wheel's figures
skinbake::Look    gLook;                      // for the dancer
std::atomic<int>  gLookVersion{0};            // counts up with every new look
std::string       gLookKey;                   // whose look it is (game thread)
std::thread*      gBaker = nullptr;
fs::path             gLogFile;

// what the pack's bf:emote_player wears: a 128 x 128 placeholder there, painted with your skin when an emote starts
// (seen in game 2027-01-01: on another client entity Texture.default is the file it names - Steve - not your skin)
char const* const kSkinTexture = "textures/entity/bf_emote_skin";

std::atomic<int>  gWanted{-2};   // play() / stop() from the menu: -2 = nothing asked, -1 = stop, else an emote
std::atomic<bool> gActive{false};
std::atomic<int>  gPlaying{-1};

// ---- [developer mode] config/emote_bench.txt: stands still and times each thing by itself -> logs/emote_bench.txt
namespace prof {
bool gNoSwap = false;
struct Phase { char const* name; int view, emote; bool swap, menu; };
constexpr Phase kPhases[] = {{"warm up, front", 2, -1, true, false}, {"warm up, emote", 2, 0, true, false},
                             {"front", 2, -1, true, false}, {"front, dancing", 2, 2, true, false}, {"front", 2, -1, true, false}, {"front, dancing", 2, 2, true, false},
                             {"front", 2, -1, true, false}, {"front, dancing", 2, 2, true, false}, {"front", 2, -1, true, false}, {"front, dancing", 2, 2, true, false},
                             {"first person", 0, -1, true, false}, {"wheel open", 0, -1, true, true}, {"first person", 0, -1, true, false},
                             {"from first person straight into a dance", 2, 1, true, false}, {"first person", 0, -1, true, false}};
int                                   gAt = -1;
int64_t                               gSince = 0, gOwnNs = 0;
std::chrono::steady_clock::time_point gPrev{};
std::vector<float>                    gMs, gStart;
float                                 gGap = 0, gGapStart = 0;
void const*                           gAnchor = nullptr;
int64_t                               gAnchorMs = 0;
} // namespace prof

// ---- the running emote (render thread only)
struct Run {
    LocalPlayer* player = nullptr;
    int          emote = -1;
    int64_t      startMs = 0;
    int64_t      changeMs = 0;   // the melt from `from` into the new emote
    Pose         from{};
    Pose         now{};
    bool         armed = false;  // the keys / clicks that picked the emote were let go
    double       x = 0, y = 0, z = 0;
    int          oldView = -1, setView = -1;
    std::string  ownId;          // your renderer before the emote: the game gives a player with a custom skin an id of its own
} gRun;

int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
Module* mod() { return Registry::get().find("emotes"); }
std::string readAll(fs::path const& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}
template <class T> decltype(auto) unwrap(T& v) {
    if constexpr (requires { v.get(); }) return (v.get());
    else return (v);
}

void note(std::string const& line) { // <mod>/logs/emotes.txt, this session
    static std::mutex mx;
    std::lock_guard l(mx);
    static bool first = true;
    std::ofstream(gLogFile, first ? std::ios::trunc : std::ios::app) << line << "\n";
    first = false;
}

bool packReady() { // BF Cosmetics 0.3 or newer is switched on ("<name>_<version>")
    std::string const n = forgerender::packInStack("BF Cosmetics");
    auto const        u = n.rfind('_');
    int maj = 0, min = 0;
    if (n.empty() || u == std::string::npos || std::sscanf(n.c_str() + u + 1, "%d.%d", &maj, &min) != 2) return false;
    return maj > 0 || min >= 3;
}

bool onOurs(Actor& a) { return a.getActorRendererId().getHash() == HashedString(kRenderer).getHash(); }
void setRenderer(Actor& a, bool ours) {
    if (onOurs(a) == ours) return;
    try {
        if (ours) gRun.ownId = a.getActorRendererId().getString();
        std::string const id = ours ? kRenderer : gRun.ownId.empty() ? std::string(kVanilla) : gRun.ownId;
        a.setActorRendererId(HashedString(id));
        note(std::format("renderer: {} (yours: '{}')", id, gRun.ownId));
    } catch (...) {}
}

// ---- the bones. The pack's drive animation only hides the vanilla body, turns the dancer and holds one bone of known
// values; the 73 slices are written straight into the pose the game is about to draw (no Molang: 657 variables and as
// many expressions per drawing of the player cost about a quarter of the frame rate).
struct BoneNow { float pos[3], rot[3], scale[3]; };
std::mutex                    gBoneMutex;
std::array<BoneNow, kSlices>  gBones{};
std::atomic<uint32_t>         gPosed{0};      // how often the game asked for the pose
std::atomic<int64_t>          gPoseNs{0};
uint64_t                      gDriveHash = 0;
// bfe_cal in the pack: position 16 32 48, rotation 10 20 30, scale 2 3 4 -> how this game version keeps each of them
constexpr float kCal[3][3] = {{16, 32, 48}, {10, 20, 30}, {2, 3, 4}};
float           gUnit[2][3] = {{1, 1, 1}, {1, 1, 1}};
std::atomic<bool> gCalibrated{false};

void setBones(Pose const& pose) {
    std::array<BoneNow, kSlices> n;
    for (int i = 0; i < kSlices; ++i) {
        auto const b = toBone(pose[size_t(i)], whereIs(i).part);
        n[size_t(i)] = {{float(b.pos.x), float(b.pos.y), float(b.pos.z)}, {float(b.rot.x), float(b.rot.y), float(b.rot.z)},
                        {float(b.scale.x), float(b.scale.y), float(b.scale.z)}};
    }
    std::lock_guard l(gBoneMutex);
    gBones = n;
}
int sliceOf(std::string const& bone) { // "bfe_12" -> 12, anything else -1
    if (bone.size() < 5 || bone.size() > 6 || std::memcmp(bone.data(), "bfe_", 4) != 0) return -1;
    int v = 0;
    for (size_t i = 4; i < bone.size(); ++i) { if (bone[i] < '0' || bone[i] > '9') return -1; v = v * 10 + bone[i] - '0'; }
    return v < kSlices ? v : -1;
}
void pose(std::vector<BoneOrientation>& bones) {
    for (auto& b : bones) {
        if (gCalibrated || unwrap(b.mName).getString() != "bfe_cal") continue;
        auto& d = unwrap(unwrap(b.mTransform).mData);
        bool  good = true;
        for (int k = 0; k < 2; ++k)
            for (int a = 0; a < 3; ++a) {
                Vec3 const& q = unwrap(d[k]);
                float const v = a == 0 ? q.x : a == 1 ? q.y : q.z;
                gUnit[k][a] = v / kCal[k][a];
                good = good && std::fabs(gUnit[k][a]) > 1e-4f && std::fabs(gUnit[k][a]) < 1e4f;
            }
        note(std::format("bone units: position {:.5f} {:.5f} {:.5f} rotation {:.5f} {:.5f} {:.5f} scale {:.3f} {:.3f} {:.3f}", gUnit[0][0], gUnit[0][1], gUnit[0][2],
                         gUnit[1][0], gUnit[1][1], gUnit[1][2], unwrap(d[2]).x, unwrap(d[2]).y, unwrap(d[2]).z));
        gCalibrated = good;
    }
    if (!gCalibrated) return;
    std::lock_guard l(gBoneMutex);
    for (auto& b : bones) {
        int const i = sliceOf(unwrap(b.mName).getString());
        if (i < 0) continue;
        auto const& n = gBones[size_t(i)];
        auto&       d = unwrap(unwrap(b.mTransform).mData);
        unwrap(d[0]) = Vec3(n.pos[0] * gUnit[0][0], n.pos[1] * gUnit[0][1], n.pos[2] * gUnit[0][2]);
        unwrap(d[1]) = Vec3(n.rot[0] * gUnit[1][0], n.rot[1] * gUnit[1][1], n.rot[2] * gUnit[1][2]);
        unwrap(d[2]) = Vec3(n.scale[0], n.scale[1], n.scale[2]);
    }
}

using BoneMap = std::unordered_map<::SkeletalHierarchyIndex, std::vector<::BoneOrientation>>;
LL_TYPE_INSTANCE_HOOK(BfEmotePoseHook, ll::memory::HookPriority::Normal, ActorSkeletalAnimationPlayer, &ActorSkeletalAnimationPlayer::$applyToPose, void,
                      ::ApplyAnimationContext const& ctx, ::RenderParams& params, BoneMap& bones, float weight) {
    origin(ctx, params, bones, weight);
    if (!gActive) return;                                       // every other animation of every mob: one flag
    try {
        if (this->$getRawName().getHash() != gDriveHash) return;
        auto const t = std::chrono::steady_clock::now();
        for (auto& [h, v] : bones) pose(v);
        gPoseNs += std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t).count();
        ++gPosed;
    } catch (...) {}
}

/// paints your look on the pack's placeholder when it changed (or the world, and its textures with it, is new)
void paint(IClientInstance& client, LocalPlayer* player) {
    static int          done = -1;
    static LocalPlayer* on = nullptr;
    int const v = gLookVersion;
    if (v == 0 || (v == done && player == on) || !packReady()) return;
    done = v; on = player;
    std::lock_guard l(gSkinMutex);
    int const res = int(::bf::figura::win::dynTexUploadEx(client, kSkinTexture, skinbake::kSide, skinbake::kSide, reinterpret_cast<uint8_t const*>(gLook.px.data())));
    note(std::format("look {} on the dancer: {} ({} arms)", v, res, gLook.slim ? "slim" : "wide"));
}

void finish(IClientInstance& client, LocalPlayer* player) {
    if (player && player == gRun.player) setRenderer(*player, false);
    if (gRun.setView >= 0) {
        try {   // only if the view is still the one we chose (F5 during the emote wins)
            auto& o = client.getOptions();
            if (o.getPlayerViewPerspective() == gRun.setView) o.setPlayerViewPerspective(gRun.oldView);
        } catch (...) {}
    }
    gRun     = {};
    gPlaying = -1;
    gActive  = false;
}

uint32_t gPosedAtStart = 0;

bool begin(IClientInstance& client, LocalPlayer& player, int e) {
    if (e < 0 || e >= int(gEntries.size()) || !gEntries[size_t(e)]->ready) return false;
    if (!packReady()) { notify("Emotes need the BF Cosmetics pack (0.3+)", false); return false; }
    int64_t const t = nowMs();
    bool const switching = gRun.emote >= 0 && gRun.player == &player;
    Pose const from = switching ? gRun.now : standing();
    if (!switching) {
        gRun = {};
        auto* m = mod();
        int const view = m ? int(m->num("view", 0)) : 0;   // 0 from the front, 1 from behind, 2 leave it
        if (view != 2) try {
            auto& o = client.getOptions();
            gRun.oldView = o.getPlayerViewPerspective();
            gRun.setView = view == 0 ? 2 : 1;
            if (gRun.oldView == gRun.setView) gRun.setView = -1;
            else o.setPlayerViewPerspective(gRun.setView);
        } catch (...) { gRun.setView = -1; }
    }
    grabSkin(client);
    paint(client, &player);
    gPosedAtStart = gPosed;
    gRun.player = &player;
    gRun.emote  = e;
    gRun.startMs = gRun.changeMs = t;
    gRun.from   = from;
    gRun.armed  = false;
    auto const& p = player.getPosition();
    gRun.x = p.x; gRun.y = p.y; gRun.z = p.z;
    gPlaying = e;
    gActive  = true;
    return true;
}

namespace prof {
fs::path file(char const* n) { return gFavFile.parent_path() / n; }
void step(IClientInstance& client, void const* view) { // every drawn screen; counts a frame when its own screen comes round
    int64_t const t = nowMs();
    if (gAt < 0) {
        static int64_t look = 0;
        if (t - look < 1000) return;
        look = t;
        std::error_code ec;
        if (!bf::dev::on() || !fs::exists(file("emote_bench.txt"), ec) || !client.getLocalPlayer()) return;
        fs::remove(file("emote_bench.done.txt"), ec);
        fs::rename(file("emote_bench.txt"), file("emote_bench.done.txt"), ec);
        gAt = 0; gSince = 0;
        std::ofstream(gLogFile.parent_path() / "emote_bench.txt", std::ios::app) << "---- bench\n";
    }
    {   // the longest time nothing at all was drawn (the anchor below changes with the screen and would count that as a gap)
        auto const        now = std::chrono::steady_clock::now();
        static auto       prev = now;
        float const       gap = std::chrono::duration<float, std::milli>(now - prev).count();
        prev = now;
        if (gSince) (t - gSince < 1000 ? gGapStart : gGap) = std::max(t - gSince < 1000 ? gGapStart : gGap, gap);
    }
    if (view != gAnchor) {
        if (t - gAnchorMs < 120) return;
        gAnchor = view;
    }
    gAnchorMs = t;
    auto const now = std::chrono::steady_clock::now();
    float const ms = std::chrono::duration<float, std::milli>(now - gPrev).count();
    gPrev = now;
    auto const& ph = kPhases[gAt];
    if (!gSince) { // the phase starts
        gSince = t; gMs.clear(); gStart.clear(); gGap = gGapStart = 0; gOwnNs = 0; gPoseNs = 0; gPosed = 0;
        gNoSwap = !ph.swap;
        try { client.getOptions().setPlayerViewPerspective(ph.view); } catch (...) {}
        gWanted = ph.emote >= 0 ? ph.emote : -1;
        if (ph.menu) menu::openEmotes(client);
        return;
    }
    (t - gSince < 1000 ? gStart : gMs).push_back(ms);
    if (t - gSince < 6000) return;
    if (ph.menu) menu::close();
    std::sort(gMs.begin(), gMs.end()); std::sort(gStart.begin(), gStart.end());
    double sum = 0;
    for (float v : gMs) sum += v;
    size_t const n = std::max<size_t>(gMs.size(), 1);
    std::ofstream(gLogFile.parent_path() / "emote_bench.txt", std::ios::app) << std::format(
        "{:<38} {:6.1f} FPS  {:5.2f} ms  1% worst {:5.1f}  worst {:5.1f} | longest gap: first second {:5.1f}, after {:5.1f} | ours {:.3f} ms, poses {:.2f} x {:.4f} ms a frame\n", ph.name,
        1000.0 * double(n) / std::max(sum, 1e-3), sum / double(n), gMs.empty() ? 0.f : gMs[n * 99 / 100], gMs.empty() ? 0.f : gMs.back(), gGapStart, gGap,
        double(gOwnNs) / 1e6 / double(n + gStart.size()), double(gPosed) / double(n + gStart.size()), gPosed ? double(gPoseNs) / 1e6 / double(gPosed) : 0.0);
    gSince = 0;
    if (++gAt >= int(std::size(kPhases))) {
        gAt = -1; gNoSwap = false; gWanted = -1;
        try { client.getOptions().setPlayerViewPerspective(0); } catch (...) {}
        std::ofstream(gLogFile.parent_path() / "emote_bench.txt", std::ios::app) << "done\n";
    }
}
} // namespace prof

bool anyKey(std::initializer_list<int> keys) {
    for (int k : keys) if (w32::keyDown(k)) return true;
    return false;
}

void frame(IClientInstance& client) {
    auto* player = client.getLocalPlayer();
    auto* m      = mod();
    {   // a new world: read and paint your look now, not when the first dance starts
        static LocalPlayer* seen = nullptr;
        static int64_t      at = 0;
        if (player != seen) { seen = player; at = player ? nowMs() : 0; gLookKey.clear(); }
        if (player && at && nowMs() - at > 1500) { at = 0; grabSkin(client); }
        if (player) paint(client, player);
    }
    int const wanted = gWanted.exchange(-2);
    if (!player || !m || !m->enabled) { if (gRun.emote >= 0) finish(client, player); return; }
    if (gRun.emote >= 0 && gRun.player != player) finish(client, player);   // another world: that player is gone
    if (wanted >= 0) begin(client, *player, wanted);
    else if (wanted == -1 && gRun.emote >= 0) { finish(client, player); return; }
    if (gRun.emote < 0) return;

    int64_t const t = nowMs();
    bool const inGame = w32::gameFocused() && w32::cursorHidden() && !menu::isOpen();
    // moving, jumping, sneaking, hitting or being pushed ends it
    bool const keys = inGame && anyKey({w32::vk::W, w32::vk::A, w32::vk::S, w32::vk::D, w32::vk::Space, 0xA0, w32::vk::LButton, w32::vk::RButton});
    if (!gRun.armed) { if (inGame && !keys) gRun.armed = true; }
    else if (keys) { finish(client, player); return; }
    auto const& p = player->getPosition();
    double const dx = p.x - gRun.x, dy = p.y - gRun.y, dz = p.z - gRun.z;
    if (dx * dx + dz * dz > 0.35 * 0.35 || dy * dy > 0.8 * 0.8 || !player->isAlive()) { finish(client, player); return; }

    Clip const& c = gEntries[size_t(gRun.emote)]->clip;
    double const s = double(t - gRun.startMs) / 1000.0 * std::clamp(double(m->num("speed", 1)), 0.25, 2.0);
    bool const repeat = m->flag("repeat", true);
    if (!repeat && s > (c.loops ? c.seconds() * 2 : c.seconds())) { finish(client, player); return; }
    gRun.now = repeat ? c.repeating(s) : c.frame(s);
    if (float const k = float(t - gRun.changeMs) / 220.f; k < 1) gRun.now = mix(gRun.from, gRun.now, k * k * (3 - 2 * k));

    bool third = true;
    try { third = client.getOptions().getPlayerViewPerspective() != 0; } catch (...) {}
    // the game draws the first-person arm and item through minecraft:player only (FiguraBridge, seen in game)
    if (third) {
        setBones(gRun.now);
        bool wide;
        { std::lock_guard l(gSkinMutex); wide = !gLook.slim; }
        static HashedString const kWide("variable.bfe_wide");
        player->mMolangVariables->setMolangVariable(kWide, MolangScriptArg(wide ? 1.0f : 0.0f));
    }
    setRenderer(*player, third && !prof::gNoSwap);
    if (third && !prof::gNoSwap && !menu::isOpen() && t - gRun.startMs > 1500 && gPosed == gPosedAtStart) { // never asked for a pose: better you than a lump
        note("the game never asked for the dancer's pose - emote stopped");
        finish(client, player);
    }
}

void saveFavorites() { // gFavMutex held
    std::ofstream f(gFavFile, std::ios::binary);
    f << "{\"favorites\":[";
    bool first = true;
    for (auto const& id : gFav) { f << (first ? "" : ",") << '"' << id << '"'; first = false; }
    f << "]}";
}
bool plainId(std::string const& s) {
    return !s.empty() && s.size() < 64 && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isalnum(c) || c == '_' || c == '-'; });
}
} // namespace

bool active() { return gActive; }
int  playing() { return gPlaying; }
bool packOn() { return packReady(); }
float peak(int i) { return i >= 0 && i < int(gEntries.size()) ? gEntries[size_t(i)]->peak.load() : 34.f; }
void play(int i) { gWanted = i; }
void stop() { gWanted = -1; }
std::vector<Info> const&        list() { return gList; }
std::vector<std::string> const& sections() { return gSections; }
bool isFavorite(int i) {
    std::lock_guard l(gFavMutex);
    return i >= 0 && i < int(gList.size()) && gFav.count(gList[size_t(i)].id) > 0;
}
void setFavorite(int i, bool on) {
    if (i < 0 || i >= int(gList.size())) return;
    std::lock_guard l(gFavMutex);
    if (on) gFav.insert(gList[size_t(i)].id);
    else gFav.erase(gList[size_t(i)].id);
    saveFavorites();
}
int wheelKey() {
    auto* m = mod();
    return m && m->enabled ? int(m->num("key", 'G') + 0.5f) : 0;
}

bool preview(int i, double t, float yaw, bool fine, std::vector<Quad>& out) {
    if (i < 0 || i >= int(gEntries.size()) || !gEntries[size_t(i)]->ready) return false;
    std::lock_guard l(gSkinMutex);
    figure(gEntries[size_t(i)]->clip.repeating(t), gSkin, yaw, fine, out);
    return true;
}

namespace {
skinbake::Picture picture(mce::Image const& img, float frames = 1) {
    skinbake::Picture p;
    auto const* src = reinterpret_cast<uint8_t const*>(img.mImageBytes.data());
    if (img.imageFormat != mce::ImageFormat::RGBA8Unorm || !src || !img.mWidth || !img.mHeight || img.mWidth > 4096 || img.mHeight > 16384
        || img.mImageBytes.size() < size_t(img.mWidth) * img.mHeight * 4) return p;
    p.w = int(img.mWidth); p.h = int(img.mHeight); p.frames = std::max(1, int(frames + 0.5f));
    p.px.resize(size_t(p.w) * size_t(p.h));
    std::memcpy(p.px.data(), src, p.px.size() * 4);
    return p;
}
void wear(skinbake::Look const& look) { // any thread
    Skin s;
    for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) s.px[size_t(y * 64 + x)] = look.px[size_t(y * 2) * skinbake::kSide + size_t(x * 2)];
    s.slim = look.slim;
    // the second layer over the first: hat, jacket, sleeves, trousers
    static constexpr int k[6][6] = {{32, 0, 32, 16, 0, 0}, {16, 32, 24, 16, 16, 16}, {40, 32, 16, 16, 40, 16}, {0, 32, 16, 16, 0, 16}, {48, 48, 16, 16, 32, 48}, {0, 48, 16, 16, 16, 48}};
    for (auto const& r : k)
        for (int y = 0; y < r[3]; ++y)
            for (int x = 0; x < r[2]; ++x) {
                uint32_t const c = look.px[size_t((r[1] + y) * 2) * skinbake::kSide + size_t((r[0] + x) * 2)];
                if ((c >> 24) > 127) s.px[size_t((r[5] + y) * 64 + r[4] + x)] = c;
            }
    s.ok = true;
    std::lock_guard l(gSkinMutex);
    gSkin = s;
    gLook = look;
    ++gLookVersion;
}
} // namespace

void grabSkin(IClientInstance& client) {
    try {
        auto* lp = client.getLocalPlayer();
        if (!lp) return;
        auto* up = static_cast<Player*>(lp)->mSkin.get();
        auto* sp = up ? up->mSkinImpl.get() : nullptr;
        if (!sp) return;
        auto& sk = sp->mObject;
        mce::Image const& img = unwrap(sk.mSkinImage);
        std::string const key = std::format("{}|{}x{}", unwrap(sk.mFullId), uint32_t(img.mWidth), uint32_t(img.mHeight));
        if (key == gLookKey) return;                                  // the look we already have
        bool const persona = unwrap(sk.mIsPersona), slimArms = unwrap(sk.mArmSizeType) == ::SharedTypes::persona::ArmSizeType::Slim;
        std::string const patch = unwrap(sk.mResourcePatch), body = skinbake::patchName(patch, "default");
        auto pic = picture(img);
        bool const plain = !persona && skinbake::standardBody(body) && skinbake::classicSize(pic.w, pic.h);
        note(std::format("your look: {}x{} body '{}' {}{}", pic.w, pic.h, body, persona ? "Character Creator" : "classic skin", plain ? "" : " -> repainted from its model"));
        if (pic.px.empty()) return;
        gLookKey = key;
        if (plain) {
            auto l = skinbake::classic(pic);
            if (body == "geometry.humanoid.customSlim") l.slim = true;
            wear(l);
            return;
        }
        // its model (rest pose) and pictures go to a worker: reading a model takes a few hundredths of a second
        struct Job { std::string key, body, face, model; std::vector<skinbake::Picture> pics; bool slim, persona; uint32_t skin; };
        auto job = std::make_shared<Job>();
        job->body = body;
        job->face = skinbake::patchName(patch, "animated_face");
        Json::Value const& g1 = unwrap(sk.mGeometryData);
        Json::Value const& g2 = unwrap(sk.mGeometryDataMutable);
        job->model = (g1.isNull() ? g2 : g1).toStyledString();
        job->pics.push_back(std::move(pic));
        for (auto const& a : unwrap(sk.mSkinAnimatedImages))
            if (int(unwrap(a.mType)) == 1) { auto p = picture(unwrap(a.mImage), unwrap(a.mFrames)); if (!p.px.empty()) { job->pics.push_back(std::move(p)); break; } }
        job->slim = slimArms;
        job->persona = persona;
        auto const& c = unwrap(sk.mSkinColor);
        auto ch = [](float v) { return uint32_t(std::clamp(v, 0.f, 1.f) * 255.f + 0.5f); };
        job->skin = ch(c.r) | ch(c.g) << 8 | ch(c.b) << 16 | 0xFF000000u;
        if (bf::dev::on()) {
            std::ofstream(gLogFile.parent_path() / "emote_model.json", std::ios::binary) << job->model;
            for (size_t i = 0; i < job->pics.size(); ++i) {
                auto const& p = job->pics[i];
                std::ofstream f(gLogFile.parent_path() / std::format("emote_look{}_{}x{}_{}.rgba", i, p.w, p.h, p.frames), std::ios::binary);
                f.write(reinterpret_cast<char const*>(p.px.data()), std::streamsize(p.px.size() * 4));
            }
            note("patch " + patch);
        }
        if (gBaker) { gBaker->join(); delete gBaker; }
        gBaker = new std::thread([job] {
            try {
                auto const t = std::chrono::steady_clock::now();
                std::vector<skinbake::Tri> tris;
                bool const sized = skinbake::classicSize(job->pics[0].w, job->pics[0].h);
                if (auto j = ::bf::lyrics::json::parse(job->model)) {
                    auto const body = skinbake::findModel(*j, job->body);
                    if (bool slim = job->slim; !job->persona && sized && skinbake::classicLayout(body, slim)) { // moved boxes, normal picture
                        auto l = skinbake::classic(job->pics[0]);
                        l.slim = slim;
                        wear(l);
                        note("its model keeps the classic layout: worn as it is");
                        return;
                    }
                    skinbake::addModel(body, 0, tris);
                    if (!job->persona) skinbake::fit(body, job->slim, tris);
                    if (job->pics.size() > 1 && !job->face.empty()) skinbake::addModel(skinbake::findModel(*j, job->face), 1, tris);
                }
                size_t const n = tris.size();
                wear(n || !sized ? skinbake::bake(tris, job->pics, job->slim, job->skin) : skinbake::classic(job->pics[0]));
                note(std::format("repainted from {} triangles in {:.0f} ms", n, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count()));
            } catch (...) {}
        });
    } catch (...) {}
}

void registerModules(Registry& r) {
    r.add("emotes", "Emotes", Category::Visual, "Dance: press the key for the emote wheel (only you see it; needs the BF Cosmetics pack)", true)
        .slider("key", "Emote wheel key", 'G', 0, 254, 1)
        .choice("view", "Camera", {"From the front", "From behind", "Leave it"}, 0)
        .toggleSetting("repeat", "Keep dancing until you move", true)
        .slider("speed", "Speed", 1.0f, 0.25f, 2.0f, 0.05f);
}

void install(fs::path const& modDir, fs::path const& configDir) {
    fs::path const dir = modDir / "resources" / "emotes";
    gFavFile = configDir / "emotes.json";
    gLogFile = modDir / "logs" / "emotes.txt";
    namespace json = ::bf::lyrics::json;
    if (auto f = json::parse(readAll(gFavFile)))
        for (auto const& v : (*f)["favorites"].items()) if (plainId(v.str())) gFav.insert(v.str());
    if (auto j = json::parse(readAll(dir / "index.json"))) {
        for (auto const& v : (*j)["sections"].items()) gSections.push_back(v.str());
        for (auto const& v : (*j)["emotes"].items()) {
            auto e = std::make_unique<Entry>();
            e->info.id = v["id"].str(); e->info.name = v["name"].str(); e->info.section = v["section"].str();
            std::error_code ec;
            if (!plainId(e->info.id) || !fs::exists(dir / (e->info.id + ".bfemote"), ec)) continue;
            if (std::find(gSections.begin(), gSections.end(), e->info.section) == gSections.end()) gSections.push_back(e->info.section);
            gList.push_back(e->info);
            gEntries.push_back(std::move(e));
        }
    }
    gDriveHash = HashedString("animation.bf_emote.drive").getHash();
    {
        ::bf::HookHold hold;
        BfEmotePoseHook::hook();
    }
    gLoader = new std::thread([dir] {
        for (auto& e : gEntries) {
            if (gQuit) return;
            try { if (e->clip.parse(readAll(dir / (e->info.id + ".bfemote")))) e->ready = true; } catch (...) {}
        }
        // how tall each one gets, for its size in the wheel (here, so opening the wheel the first time costs nothing)
        for (auto& e : gEntries) {
            if (gQuit || !e->ready) continue;
            float top = 34.f;
            for (double t = 0; t < e->clip.seconds(); t += 0.1) {
                Pose const p = e->clip.frame(t);
                for (auto const& s : p) top = std::max(top, s.p[2] + s.s[2] * 0.5f + 2.f);
            }
            e->peak = top;
        }
    });
    gSubs.on<ll::event::AfterUIRenderEvent>([](ll::event::AfterUIRenderEvent& ev) {
        auto& client = ev.uiRenderContext().mClient;
        static int64_t last = 0;
        if (int64_t const t = nowMs(); t != last) {   // several screens draw in one frame: once is enough
            last = t;
            auto const a = std::chrono::steady_clock::now();
            try { frame(client); } catch (...) {}
            prof::gOwnNs += std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - a).count();
        }
        try { prof::step(client, &ev.screenView()); } catch (...) {}
        if (!bf::hud::isHudScreen(ev.screenView())) return;
        static bool wasDown = false;
        int const  key  = wheelKey();
        bool const down = key > 0 && w32::gameFocused() && w32::keyDown(key);
        bool const edge = down && !wasDown;
        wasDown = down;
        if (edge && w32::cursorHidden() && !menu::isOpen() && client.getLocalPlayer() && !gList.empty()) menu::openEmotes(client);
    });
}

void uninstall() {
    gSubs.clear();
    gQuit = true;
    if (gLoader && gLoader->joinable()) gLoader->join();
    if (gBaker && gBaker->joinable()) gBaker->join();
    { ::bf::HookHold hold; BfEmotePoseHook::unhook(); }
}
} // namespace bedrock_forge::client::emotes
