// PvP Coach HUD (see PvpCoach.h). Data: JSON events from the PvP Lab script (resources/pvplab) + your own keys.
// Everything here is feedback about YOUR play: it never presses, aims or clicks anything.
#include "client/PvpCoach.h"
#include "client/Module.h"
#include "client/ShaderPacks.h"
#include "client/MatchFx.h"
#include "client/PostFx.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/level/Level.h"
#include <array>
#include <numbers>
#include "bf/Hud.h"
#include "lyrics/core/Json.h"
#include "ll/api/mod/NativeMod.h"

#include <algorithm>
#include <atomic>
#include <string_view>
#include <chrono>
#include <cmath>
#include <ctime>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace bedrock_forge::client::pvpcoach {
bool keyDown(int vk);   // PvpCoach_win.cpp
bool gameFocused();

namespace {
using bf::hud::Rgba;
namespace json = bf::lyrics::json;

int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
float tw(std::string const& s, float sc) { return 6.0f * sc * float(s.size()); }

constexpr int kW = 'W', kA = 'A', kS = 'S', kD = 'D', kSpace = 0x20;

struct Note { std::string text; int kind; int64_t at; };   // kind 0 info, 1 good, 2 bad
struct KeyStats {           // your inputs this round (read from your own keyboard)
    int     hitsWithW = 0, wTaps = 0, sTaps = 0;   // after your hits: did you ease off W (W-tap) or tap S?
    int64_t aMs = 0, dMs = 0;                       // strafe time each way while fighting
    int     spaceTaps = 0;
};
struct State {
    std::mutex m;
    int64_t    lastMsg = 0;
    float      reach = -1; int combo = 0, their = 0;
    std::deque<Note> feed;
    std::string drillLabel, drillHow; int drillRep = 0, drillOk = 0, drillOf = 0, drillBest = 0;
    std::string kbQ; float kbTravel = 0, kbBase = -1; int64_t kbAt = 0;
    // beat light: when their next hit is likely (from their rhythm)
    int64_t lastTakenAt = 0; std::deque<int> takenGaps;
    // round card
    std::string roundTitle, roundLine1, roundLine2, roundLine3; bool roundWon = false; int64_t roundAt = 0;
    std::vector<std::pair<int, int>> timeline;   // (tick offset, 1 = your hit / 0 = theirs)
    int64_t comboFlashAt = 0;
    // key analysis
    KeyStats ks;
    std::vector<int64_t> pendingWtap;   // your hits waiting to see if you eased off W
    bool wPrev = false, sPrev = false, spPrev = false; int64_t lastKeyPoll = 0;
    std::deque<int> wtapHist;           // your last 20 hits: did you W-tap (1) or not (0)
    // follow-along cues from the trainer (they fade as you get consistent)
    int64_t beatAt = 0, beatDueAt = 0; int beatLvl = 0;
    std::string cue; int cueLvl = 0; int64_t cueAt = 0;
    struct Skill { int lvl = 2, acc = -1; };
    std::map<std::string, Skill> skills;
    int aimPct = -1, sweetPct = -1; int64_t aimAt = 0;
    std::string zoneWant, hitPart; bool hitSweet = false; int64_t hitPartAt = 0;
    std::string toast; bool toastGood = true; int64_t toastAt = 0;
    std::string routine; int64_t routineAt = 0;
} gS;

int wtapRate() {
    if (gS.wtapHist.size() < 10) return -1;
    int s = 0; for (int x : gS.wtapHist) s += x;
    return int(100 * s / int(gS.wtapHist.size()));
}
void pushWtap(int ok) { gS.wtapHist.push_back(ok); if (gS.wtapHist.size() > 20) gS.wtapHist.pop_front(); }

Rgba kNeon{0.78f, 0.42f, 1.0f, 1.0f};
Rgba kGood{0.45f, 1.0f, 0.55f, 1.0f};
Rgba kBad{1.0f, 0.62f, 0.35f, 1.0f};
Rgba kDim{0.8f, 0.8f, 0.8f, 1.0f};

// session log: one JSON line per coach event, for progress reports (tools/PvPLab/report.py)
void logLine(std::string const& line) {
    if (auto* m = Registry::get().find("pvp_coach"); m && !m->flag("log", true)) return;
    try {
        static std::filesystem::path dir;
        if (dir.empty()) { dir = ll::mod::NativeMod::current()->getModDir() / "logs" / "pvplab"; std::filesystem::create_directories(dir); }
        std::time_t const t = std::time(nullptr);
        std::tm tm{};
        localtime_s(&tm, &t);
        char day[16]; std::strftime(day, sizeof day, "%Y-%m-%d", &tm);
        std::ofstream(dir / (std::string(day) + ".jsonl"), std::ios::app) << "{\"ts\":" << int64_t(t) << ",\"ev\":" << line << "}\n";
    } catch (...) {}
}

std::string keyLine(KeyStats const& k) {
    int const wt = k.hitsWithW ? int(std::lround(100.0 * k.wTaps / k.hitsWithW)) : -1;
    int64_t const tot = k.aMs + k.dMs;
    int const a = tot > 500 ? int(std::lround(100.0 * double(k.aMs) / double(tot))) : -1;
    std::string s = wt >= 0 ? std::format("W-tap after hits {}%", wt) : "W-tap after hits -";
    s += std::format("   S-taps {}", k.sTaps);
    s += a >= 0 ? std::format("   strafe A {}% / D {}%", a, 100 - a) : "   strafe -";
    return s;
}

void handle(json::Value const& v, std::string const& raw) {
    std::string const e = v["e"].asString();
    std::lock_guard l(gS.m);
    int64_t const now = nowMs();
    gS.lastMsg = now;
    if (e == "live") { gS.reach = float(v["reach"].asNumber(-1)); gS.combo = int(v["combo"].asInt()); gS.their = int(v["their"].asInt()); return; }
    if (e == "hit") {
        gS.combo = int(v["combo"].asInt()); gS.their = int(v["their"].asInt());
        if (v["by"].asString() == "you") {
            if (keyDown(kW)) { gS.ks.hitsWithW++; gS.pendingWtap.push_back(now); }
        } else {
            if (gS.lastTakenAt && now - gS.lastTakenAt < 1500) { gS.takenGaps.push_back(int(now - gS.lastTakenAt)); if (gS.takenGaps.size() > 6) gS.takenGaps.pop_front(); }
            gS.lastTakenAt = now;
        }
    } else if (e == "combo") gS.comboFlashAt = now;
    else if (e == "beat") { gS.beatAt = now; gS.beatDueAt = now + v["due"].asInt() * 50; gS.beatLvl = int(v["lvl"].asInt()); return; }
    else if (e == "cue") {
        std::string const k = v["k"].asString();
        if (k == "wtap") { int const r = wtapRate(); if (r >= 80) return; }   // you already W-tap on your own: no prompt
        gS.cue = k; gS.cueLvl = int(v["lvl"].asInt()); gS.cueAt = now; return;
    } else if (e == "guide") { gS.skills[v["k"].asString()] = {int(v["lvl"].asInt()), int(v["acc"].asInt())}; }
    else if (e == "aim") { gS.aimPct = int(v["pct"].asInt()); gS.sweetPct = int(v["sweet"].asInt(-1)); gS.zoneWant = v["zone"].asString(); gS.aimAt = now; }
    else if (e == "zone") { gS.hitPart = v["part"].asString(); gS.zoneWant = v["want"].asString(); gS.hitSweet = v["sweet"].asBool(); gS.hitPartAt = now; }
    else if (e == "set") {
        int const lv = int(v["level"].asInt()), prev = int(v["prev"].asInt()), pct = int(v["pct"].asInt());
        gS.toastGood = pct >= 80;
        gS.toast = lv > prev ? std::format("LEVEL UP  L{}   ({}%)", lv, pct) : lv < prev ? std::format("Back to L{}   ({}%)", lv, pct) : std::format("Set done  {}%", pct);
        gS.toastAt = now;
    } else if (e == "bench") {
        int const tot = int(v["total"].asInt()), prev = int(v["prev"].asInt(-1));
        gS.routine.clear();
        gS.toast = prev >= 0 ? std::format("BENCHMARK {}/100  ({:+d})", tot, tot - prev) : std::format("BENCHMARK {}/100", tot);
        gS.toastGood = prev < 0 || tot >= prev; gS.toastAt = now;
    } else if (e == "routine") {
        if (v["done"].asBool()) { gS.routine.clear(); gS.toast = std::format("ROUTINE DONE  streak {}", v["streak"].asInt()); gS.toastGood = true; gS.toastAt = now; }
        else { gS.routine = std::format("ROUTINE {}/{}  {}", v["step"].asInt(), v["of"].asInt(), v["label"].asString()); gS.routineAt = now; }
    }
    else if (e == "note") {
        std::string const k = v["kind"].asString();
        gS.feed.push_back({v["text"].asString(), k == "good" ? 1 : k == "bad" ? 2 : 0, now});
        while (gS.feed.size() > 4) gS.feed.pop_front();
    } else if (e == "drill") {
        gS.drillLabel = v["label"].asString(); gS.drillHow = v["how"].asString(); gS.drillRep = int(v["rep"].asInt()); gS.drillOk = int(v["ok"].asInt());
        gS.drillOf = int(v["of"].asInt()); gS.drillBest = int(v["best"].asInt());
    } else if (e == "kb") {
        gS.kbQ = v["q"].asString(); gS.kbTravel = float(v["travel"].asNumber()); gS.kbAt = now;
        gS.kbBase = v["base"].isNull() ? -1.f : float(v["base"].asNumber());
    } else if (e == "round") {
        gS.roundWon = v["won"].asBool();
        gS.roundTitle = gS.roundWon ? "ROUND WON" : "ROUND LOST";
        gS.roundLine1 = std::format("hits {} / {}   best combo {}   accuracy {}%", v["dealt"].asInt(), v["taken"].asInt(), v["best"].asInt(), v["acc"].asInt());
        gS.roundLine2 = std::format("first hit {}/{}   hit selects {}/{}   jump resets {}/{}   reach {:.2f}",
                                    v["first"].asInt(), v["ex"].asInt(), v["hs"].asInt(), v["hsTry"].asInt(), v["jr"].asInt(), v["jrTry"].asInt(), v["reach"].asNumber());
        gS.roundLine3 = keyLine(gS.ks);
        gS.timeline.clear();
        for (auto const& p : v["tl"].items()) gS.timeline.emplace_back(int(p[size_t{0}].asInt()), int(p[size_t{1}].asInt()));
        gS.roundAt = now;
        logLine(std::format("{{\"e\":\"keys\",\"wtap\":{},\"hitsW\":{},\"stap\":{},\"aMs\":{},\"dMs\":{},\"space\":{}}}",
                            gS.ks.wTaps, gS.ks.hitsWithW, gS.ks.sTaps, gS.ks.aMs, gS.ks.dMs, gS.ks.spaceTaps));
        gS.ks = {};
    }
    logLine(raw);
}

// your keys, ~60 times a second while the lab is running
void pollKeys(int64_t now) {
    if (!gameFocused()) { gS.lastKeyPoll = now; return; }
    int64_t const dt = gS.lastKeyPoll ? std::min<int64_t>(now - gS.lastKeyPoll, 100) : 0;
    gS.lastKeyPoll = now;
    bool const w = keyDown(kW), s = keyDown(kS), a = keyDown(kA), d = keyDown(kD), sp = keyDown(kSpace);
    if (gS.reach >= 0 && gS.reach < 4.5f) { if (a && !d) gS.ks.aMs += dt; if (d && !a) gS.ks.dMs += dt; }
    if (sp && !gS.spPrev) gS.ks.spaceTaps++;
    // a W-tap = you let go of W within 300 ms of landing a hit; an S-tap = you tapped S in that window
    for (auto it = gS.pendingWtap.begin(); it != gS.pendingWtap.end();) {
        if (now - *it > 300) { pushWtap(0); it = gS.pendingWtap.erase(it); continue; }
        if (!w && gS.wPrev) { gS.ks.wTaps++; pushWtap(1); it = gS.pendingWtap.erase(it); continue; }
        if (s && !gS.sPrev) { gS.ks.sTaps++; pushWtap(1); it = gS.pendingWtap.erase(it); continue; }
        ++it;
    }
    gS.wPrev = w; gS.sPrev = s; gS.spPrev = sp;
}
// ---- clean view: while the lab runs, every other client visual is held off (not saved: they come back after) ----
std::atomic<bool> gClean{false};
bool holdOff(Module const& m) {
    if (m.id == "pvp_coach" || m.id == "shaderpacks" || m.id == "main_menu") return false;   // blocks: decided at world load
    if (m.category == Category::Visual) return true;
    static constexpr std::string_view kAlso[] = {"hit_color", "combo", "reach_display", "target_hud",   // the coach shows these
                                                 "motion_blur", "hand_movement"};
    for (auto id : kAlso) if (m.id == id) return true;
    return false;   // HUD info, camera feel (FOV, sensitivity, zoom), movement: unchanged, so practice feels like matches
}
void setClean(bool on) {
    if (gClean.load() == on) return;
    gClean = on;
    auto& reg = Registry::get();
    for (auto& m : reg.all())
        if (on ? holdOff(*m) : m->suppressed) reg.suppress(*m, on);
}
// ---- hitbox overlay: the lab bots' real hitbox (white) and the sweet spot inside it (green), drawn on screen ----
// Fernando 2026-12-21: "the hitboxes on the body are not visible so I don't know if I'm hitting the sweet spot".
// Practice only: draws only in the PvP Lab and only on its own bots ("Bot Metronome", "Bot Balanced(2)" ...).
bool isLabBotName(std::string n) {
    if (auto nl = n.find('\n'); nl != std::string::npos) n.resize(nl);
    if (n.size() < 5 || n.compare(0, 4, "Bot ") != 0) return false;
    for (size_t i = 4; i < n.size(); ++i) {
        char const c = n[i];
        if (!(std::isalpha(uint8_t(c)) || std::isdigit(uint8_t(c)) || c == '(' || c == ')')) return false;
    }
    return true;
}
struct Cam { float px, py, pz, fx, fy, fz, rx, ry, rz, ux, uy, uz, tanH, aspect, w, h; };
bool project(Cam const& c, float x, float y, float z, float& sx, float& sy) {
    float const dx = x - c.px, dy = y - c.py, dz = z - c.pz;
    float const d = dx * c.fx + dy * c.fy + dz * c.fz;
    if (d < 0.08f) return false;
    float const rx = dx * c.rx + dy * c.ry + dz * c.rz, uy = dx * c.ux + dy * c.uy + dz * c.uz;
    sx = (0.5f + 0.5f * rx / (d * c.tanH * c.aspect)) * c.w;
    sy = (0.5f - 0.5f * uy / (d * c.tanH)) * c.h;
    return true;
}
// the screen rectangle a world box covers (false if any corner is behind the camera)
bool screenRect(Cam const& c, float x0, float y0, float z0, float x1, float y1, float z1, float& l, float& t, float& r, float& b) {
    l = t = 1e9f; r = b = -1e9f;
    for (int i = 0; i < 8; ++i) {
        float sx, sy;
        if (!project(c, i & 1 ? x1 : x0, i & 2 ? y1 : y0, i & 4 ? z1 : z0, sx, sy)) return false;
        l = std::min(l, sx), r = std::max(r, sx), t = std::min(t, sy), b = std::max(b, sy);
    }
    return r > 0 && b > 0 && l < c.w && t < c.h;
}
// a rectangle outline: 4 thin boxes (the old dotted 3D edges cost thousands of draws a frame: FPS 419 -> 78 with one bot)
void outline(MinecraftUIRenderContext& ctx, float l, float t, float r, float b, float w, Rgba col) {
    bf::hud::fillBox(ctx, l, t, r - l, w, col);
    bf::hud::fillBox(ctx, l, b - w, r - l, w, col);
    bf::hud::fillBox(ctx, l, t + w, w, b - t - 2 * w, col);
    bf::hud::fillBox(ctx, r - w, t + w, w, b - t - 2 * w, col);
}
void drawHitboxes(Frame& f) {
    LocalPlayer* lp = f.player;
    if (!lp) return;
    BfPostFxV1 const* pf = BF_GetPostFx();
    if (!pf || pf->fov < 5.f) return;
    float const al = matchfx::frameAlpha();
    Vec3 eye;
    try { eye = static_cast<Actor*>(lp)->getInterpolatedPosition(al); } catch (...) { return; }   // a player's position is its eyes
    float const yaw = pf->yaw * std::numbers::pi_v<float> / 180.f, pitch = pf->pitch * std::numbers::pi_v<float> / 180.f;
    Cam c{};
    c.px = eye.x, c.py = eye.y, c.pz = eye.z;
    c.fx = -std::sin(yaw) * std::cos(pitch), c.fy = -std::sin(pitch), c.fz = std::cos(yaw) * std::cos(pitch);   // yaw 0 = south (+Z)
    c.rx = -std::cos(yaw), c.ry = 0.f, c.rz = -std::sin(yaw);                                               // screen right
    c.ux = c.ry * c.fz - c.rz * c.fy, c.uy = c.rz * c.fx - c.rx * c.fz, c.uz = c.rx * c.fy - c.ry * c.fx;      // right x forward = up
    c.tanH = std::tan(pf->fov * 0.5f * std::numbers::pi_v<float> / 180.f), c.w = f.width, c.h = f.height, c.aspect = f.width / std::max(1.f, f.height);
    bool youAir = false;
    try { youAir = std::fabs(static_cast<Actor*>(lp)->getPosDelta().y) > 0.003f; } catch (...) {}   // moving up/down = off the ground
    float const feetY = eye.y - 1.62f;
    lp->getLevel().forEachPlayer([&](Player& pl) {
        Actor& a = pl;
        if (&a == static_cast<Actor*>(lp)) return true;
        std::string name;
        try { name = a.getNameTag(); } catch (...) { return true; }
        if (!isLabBotName(name)) return true;
        auto const& bb = a.getAABB();
        float ix = 0, iy = 0, iz = 0;
        try {
            auto const ip = a.getInterpolatedPosition(al), tp = a.getPosition();
            ix = ip.x - tp.x, iy = ip.y - tp.y, iz = ip.z - tp.z;
            if (ix * ix + iy * iy + iz * iz > 4.f) ix = iy = iz = 0.f;
        } catch (...) {}
        float const x0 = bb.min.x + ix, y0 = bb.min.y + iy, z0 = bb.min.z + iz, x1 = bb.max.x + ix, y1 = bb.max.y + iy, z1 = bb.max.z + iz;
        if (std::hypot((x0 + x1) * 0.5f - eye.x, (z0 + z1) * 0.5f - eye.z) > 12.f) return true;
        float l, t, r, b;
        if (!screenRect(c, x0, y0, z0, x1, y1, z1, l, t, r, b)) return true;
        outline(f.ctx, l, t, r, b, 1.5f, {1, 1, 1, 0.75f});
        // the sweet spot, same rules as the lab (trainer.js zone): legs if they're up, head if you're up, else neck/head
        bool themAir = false;
        try { themAir = std::fabs(a.getPosDelta().y) > 0.003f; } catch (...) {}
        float const dy = y0 - feetY, H = y1 - y0;
        float lo = 0.72f, hi = 1.f;
        if ((themAir && !youAir) || dy >= 0.5f) lo = 0.f, hi = 0.35f;
        else if ((youAir && !themAir) || dy <= -0.5f) lo = 0.8f, hi = 1.f;
        // the sweet spot: the same screen width as the hitbox, the band's height (a box seen from the side)
        float sl, st, sr, sb;
        if (screenRect(c, x0, y0 + H * lo, z0, x1, y0 + H * hi, z1, sl, st, sr, sb)) {
            sl = std::max(sl, l), sr = std::min(sr, r);
            bf::hud::fillBox(f.ctx, sl, st, sr - sl, sb - st, {0.35f, 1.f, 0.45f, 0.22f});
            outline(f.ctx, sl, st, sr, sb, 1.5f, {0.35f, 1.f, 0.45f, 0.95f});
        }
        return true;
    });
}
} // namespace

bool cleanActive() { return gClean.load(); }
std::atomic<bool> gInLab{false};
bool inLab() { return gInLab.load(); }
void tickClean() {
    auto* mod = Registry::get().find("pvp_coach");
    bool want = false;
    bool const cleanOn = mod && mod->enabled && mod->flag("clean", true);
    shaderpacks::setLabVanilla(cleanOn);
    {
        bool lab = shaderpacks::labWorld();
        std::lock_guard l(gS.m);
        lab = lab || (gS.lastMsg != 0 && nowMs() - gS.lastMsg < 8000);
        gInLab = lab;
    }
    if (shaderpacks::labWorld() && cleanOn) want = true;   // in a PvP Lab world: clean from the first frame
    if (cleanOn) {
        std::lock_guard l(gS.m);
        want = want || (gS.lastMsg != 0 && nowMs() - gS.lastMsg < 8000);   // lab events in the last 8 s
    }
    setClean(want);
}

bool onChat(std::string const& message) {
    if (message.find("PVPLAB|") == std::string::npos) return false;
    try {
        // A script's player.sendMessage() reaches the client as rawtext JSON: {"rawtext":[{"text":"PVPLAB|{\"e\":...}"}]}.
        // Unwrap it first; reading straight after "PVPLAB|" got the escaped inner JSON and every event failed to parse
        // (seen in game 2026-12-21: no panel, no session log, no clean view).
        std::string text = message;
        if (!message.empty() && message.front() == '{') {
            if (auto w = json::parse(message)) {
                std::string joined;
                for (auto const& part : (*w)["rawtext"].items()) joined += part["text"].asString();
                if (!joined.empty()) text = std::move(joined);
            }
        }
        auto const at = text.find("PVPLAB|");
        if (at == std::string::npos) return true;
        std::string const raw = text.substr(at + 7);
        if (auto v = json::parse(raw)) handle(*v, raw);
    } catch (...) {}
    return true;
}

void draw(Frame& f) {
    std::lock_guard l(gS.m);
    int64_t const now = nowMs();
    auto* mod = Registry::get().find("pvp_coach");
    // the hitbox overlay: anywhere in the lab, also between fights (a still dummy sends no events)
    if (gInLab.load() && (!mod || mod->flag("hitbox", true))) { try { drawHitboxes(f); } catch (...) {} }
    if (gS.lastMsg == 0 || now - gS.lastMsg > 5000) return;   // no lab running: nothing to show (servers never send these)
    pollKeys(now);
    bool const beatOn = !mod || mod->flag("beat", true);
    auto& ctx = f.ctx;
    float const W = 200.f, x = f.width - W - 8.f, y0 = f.height * 0.28f;
    float y = y0;

    bf::hud::fillBox(ctx, x - 6, y - 6, W + 12, 166, {0.05f, 0.03f, 0.09f, 0.62f});
    bf::hud::fillBox(ctx, x - 6, y - 6, 2, 166, kNeon);
    bf::hud::drawLabel(ctx, x, y, "PVP COACH", kNeon, 0.8f);
    if (!gS.routine.empty()) bf::hud::drawLabel(ctx, x + 62, y, gS.routine, {0.55f, 0.85f, 1.0f, 1}, 0.7f);
    y += 12;

    // range bar 0..4 blocks: red = too close, green = outspacing band 2.4..3.0
    if (gS.reach >= 0) {
        auto px = [&](float d) { return x + std::clamp(d / 4.f, 0.f, 1.f) * W; };
        bf::hud::fillBox(ctx, x, y, W, 6, {1, 1, 1, 0.12f});
        bf::hud::fillBox(ctx, px(0.f), y, px(1.8f) - px(0.f), 6, {1.0f, 0.35f, 0.3f, 0.35f});
        bf::hud::fillBox(ctx, px(2.4f), y, px(3.0f) - px(2.4f), 6, {0.45f, 1.0f, 0.55f, 0.55f});
        bf::hud::fillBox(ctx, px(gS.reach) - 1, y - 2, 2, 10, {1, 1, 1, 1});
        std::string const lab = gS.reach < 1.8f ? "too close" : gS.reach <= 3.0f ? "in range" : "out of range";
        bf::hud::drawLabel(ctx, x, y + 9, std::format("reach {:.1f}  {}", gS.reach, lab), gS.reach < 1.8f ? kBad : gS.reach <= 3.0f ? kGood : kDim, 0.75f);
        y += 22;
    }

    float const flash = gS.comboFlashAt && now - gS.comboFlashAt < 300 ? 1.f - float(now - gS.comboFlashAt) / 300.f : 0.f;
    bf::hud::drawLabel(ctx, x, y, std::format("COMBO {}", gS.combo), {1, 1, 1 - flash * 0.5f, 1}, 1.2f + flash * 0.3f);
    bf::hud::drawLabel(ctx, x + 110, y + 3, std::format("theirs {}", gS.their), gS.their >= 2 ? kBad : kDim, 0.75f);
    y += 18;

    if (!gS.kbQ.empty() && now - gS.kbAt < 4000) {
        std::string t = gS.kbQ == "clean" ? "JR clean" : gS.kbQ == "late" ? "JR late" : gS.kbQ == "early" ? "JR early" : gS.kbQ == "air" ? "hit in the air" : "no JR";
        t += std::format("  pushed {:.1f}", gS.kbTravel);
        if (gS.kbBase >= 0) t += std::format(" (usual {:.1f})", gS.kbBase);
        bf::hud::drawLabel(ctx, x, y, t, gS.kbQ == "clean" ? kGood : gS.kbQ == "none" ? kDim : kBad, 0.75f);
    }
    y += 12;

    if (!gS.drillLabel.empty()) {
        std::string const t = gS.drillOf ? std::format("{}  {}/{}  ({} of {})", gS.drillLabel, gS.drillOk, gS.drillRep, gS.drillRep, gS.drillOf)
                                         : std::format("{}  {}/{}", gS.drillLabel, gS.drillOk, gS.drillRep);
        bf::hud::drawLabel(ctx, x, y, t, {0.55f, 0.85f, 1.0f, 1}, 0.75f);
        // what to do, big and in the middle of the screen above the crosshair, the whole set
        if (!gS.drillHow.empty()) {
            float const tw = float(gS.drillHow.size()) * 6.0f * 1.1f;   // ~6 px per glyph at scale 1
            bf::hud::fillBox(ctx, f.width * 0.5f - tw * 0.5f - 6, f.height * 0.30f - 4, tw + 12, 17, {0, 0, 0, 0.45f});
            bf::hud::drawLabel(ctx, f.width * 0.5f - tw * 0.5f, f.height * 0.30f, gS.drillHow, {1.0f, 0.88f, 0.3f, 1}, 1.1f);
        }
        if (gS.drillOf) {
            bf::hud::fillBox(ctx, x, y + 10, W, 3, {1, 1, 1, 0.12f});
            bf::hud::fillBox(ctx, x, y + 10, W * std::min(1.f, float(gS.drillRep) / float(gS.drillOf)), 3, {0.55f, 0.85f, 1.0f, 0.9f});
        }
    }
    y += 16;

    // skills: how consistent you are and whether its cue is still on (full / faint / off = you own it)
    {
        static char const* const kOrder[][2] = {{"jr", "JR"}, {"hs", "HS"}, {"aim", "AIM"}, {"sweet", "SWT"}, {"space", "RNG"}, {"strafe", "STR"}, {"combo", "CMB"}};
        float cx = x;
        for (auto const& [k, lab] : kOrder) {
            auto it = gS.skills.find(k);
            int const acc = it == gS.skills.end() ? -1 : it->second.acc;
            int const lvl = it == gS.skills.end() ? 2 : it->second.lvl;
            Rgba c = lvl == 0 ? kGood : lvl == 1 ? Rgba{1, 0.85f, 0.4f, 1} : kDim;
            std::string const t = acc >= 0 ? std::format("{} {}", lab, acc) : std::string(lab);
            bf::hud::drawLabel(ctx, cx, y, t, c, 0.62f);
            cx += tw(t, 0.62f) + 6;
        }
        y += 10;
        std::string extra;
        if (gS.aimPct >= 0 && now - gS.aimAt < 6000) {
            extra += std::format("aim {}%", gS.aimPct);
            if (gS.sweetPct >= 0) extra += std::format("  sweet {}%", gS.sweetPct);
            extra += "   ";
        }
        if (int const r = wtapRate(); r >= 0) extra += std::format("W-tap {}%", r);
        if (!extra.empty()) { bf::hud::drawLabel(ctx, x, y, extra, kDim, 0.65f); y += 10; }
    }

    for (auto const& n : gS.feed) {
        float const a = std::clamp(1.f - float(now - n.at - 4000) / 2000.f, 0.f, 1.f);
        if (a <= 0) continue;
        Rgba c = n.kind == 1 ? kGood : n.kind == 2 ? kBad : Rgba{1, 1, 1, 1};
        c.a = a;
        std::string t = n.text;
        if (tw(t, 0.7f) > W) t = t.substr(0, size_t(W / (6.f * 0.7f)) - 2) + "..";
        bf::hud::drawLabel(ctx, x, y, t, c, 0.7f);
        y += 10;
    }

    // beat light (training wheels for jump resets): fills toward their PREDICTED next hit, from their own rhythm.
    // It shows timing you could read yourself (their swing rhythm); turn it off once you've got the feel.
    bool const exactBeat = gS.beatAt && now - gS.beatAt < 2500;
    if (beatOn && exactBeat && now < gS.beatDueAt + 150) {
        // their swing is on its way: the bar fills to it; jump when it's full (the TOCK sound lands on the same moment)
        float const k = std::clamp(1.f - float(gS.beatDueAt - now) / float(std::max<int64_t>(1, gS.beatDueAt - gS.beatAt)), 0.f, 1.f);
        float const bw = 46, bx = f.width / 2 - bw / 2, by = f.height / 2 + 14;
        bool const window = std::abs(now - gS.beatDueAt) <= 75;
        float const al = gS.beatLvl >= 2 ? 1.f : 0.45f;
        bf::hud::fillBox(ctx, bx, by, bw, 3, {1, 1, 1, 0.18f * al});
        bf::hud::fillBox(ctx, bx, by, bw * k, 3, window ? Rgba{kGood.r, kGood.g, kGood.b, al} : Rgba{1, 1, 1, 0.7f * al});
        if (window) bf::hud::drawLabel(ctx, f.width / 2 - tw("JUMP", 0.7f) / 2, by + 5, "JUMP", {kGood.r, kGood.g, kGood.b, al}, 0.7f);
    } else if (beatOn && !exactBeat && gS.lastTakenAt && now - gS.lastTakenAt < 1200 && gS.reach >= 0 && gS.reach < 3.6f) {
        int gap = 500;
        if (!gS.takenGaps.empty()) { int s = 0; for (int g : gS.takenGaps) s += g; gap = s / int(gS.takenGaps.size()); }
        float const k = float(now - gS.lastTakenAt) / float(gap);
        float const bw = 46, bx = f.width / 2 - bw / 2, by = f.height / 2 + 14;
        bool const window = k > 0.88f && k < 1.12f;
        bf::hud::fillBox(ctx, bx, by, bw, 3, {1, 1, 1, 0.18f});
        bf::hud::fillBox(ctx, bx, by, bw * std::min(1.f, k), 3, window ? kGood : Rgba{1, 1, 1, 0.7f});
        if (window) bf::hud::drawLabel(ctx, f.width / 2 - tw("JUMP", 0.7f) / 2, by + 5, "JUMP", kGood, 0.7f);
    }

    // your last hit vs the sweet spot for that moment (neck level / legs when they're up / head when you're up)
    if (!gS.hitPart.empty() && now - gS.hitPartAt < 700) {
        float const a = 1.f - float(now - gS.hitPartAt) / 700.f;
        std::string const t = gS.hitSweet ? gS.hitPart : std::format("{}  (aim {})", gS.hitPart, gS.zoneWant);
        Rgba c = gS.hitSweet ? kGood : kBad; c.a = a * 0.9f;
        bf::hud::drawLabel(ctx, f.width / 2 + 10, f.height / 2 - 4, t, c, 0.65f);
    }

    // follow-along prompt under the crosshair (dimmer when the cue is fading)
    if (!gS.cue.empty() && now - gS.cueAt < 450) {
        float const a = (gS.cueLvl >= 2 ? 1.f : 0.5f) * (1.f - float(now - gS.cueAt) / 450.f);
        std::string t; Rgba c{1, 1, 1, a}; float sc = 1.0f;
        if (gS.cue == "now") { t = "NOW"; c = {kGood.r, kGood.g, kGood.b, a}; sc = 1.4f; }
        else if (gS.cue == "back") { t = "BACK  (tap S)"; c = {kBad.r, kBad.g, kBad.b, a}; }
        else if (gS.cue == "wtap") { t = "W-tap"; c = {1, 1, 1, a * 0.8f}; sc = 0.8f; }
        else if (gS.cue == "strafe") { t = "< STRAFE >"; c = {0.55f, 0.85f, 1.0f, a}; }
        if (!t.empty()) bf::hud::drawLabel(ctx, f.width / 2 - tw(t, sc) / 2, f.height / 2 + 26, t, c, sc);
    }
    if (!gS.toast.empty() && now - gS.toastAt < 4000) {
        float const a = std::clamp(1.f - float(now - gS.toastAt - 3300) / 700.f, 0.f, 1.f);
        Rgba c = gS.toastGood ? kGood : kBad; c.a = a;
        bf::hud::drawLabel(ctx, f.width / 2 - tw(gS.toast, 1.2f) / 2, f.height * 0.36f, gS.toast, c, 1.2f);
    }

    // round card, centre, 8 s: numbers + your keys + a hit timeline (green you, orange them)
    if (gS.roundAt && now - gS.roundAt < 8000) {
        float const cw = std::max({tw(gS.roundLine2, 0.8f), tw(gS.roundLine1, 0.8f), tw(gS.roundLine3, 0.8f)}) + 20;
        float const cx = (f.width - cw) / 2, cy = f.height * 0.16f, ch = 66;
        bf::hud::fillBox(ctx, cx, cy, cw, ch, {0.05f, 0.03f, 0.09f, 0.75f});
        bf::hud::fillBox(ctx, cx, cy, cw, 2, gS.roundWon ? kGood : kBad);
        bf::hud::drawLabel(ctx, cx + (cw - tw(gS.roundTitle, 1.1f)) / 2, cy + 6, gS.roundTitle, gS.roundWon ? kGood : kBad, 1.1f);
        bf::hud::drawLabel(ctx, cx + 10, cy + 20, gS.roundLine1, {1, 1, 1, 1}, 0.8f);
        bf::hud::drawLabel(ctx, cx + 10, cy + 31, gS.roundLine2, kDim, 0.8f);
        bf::hud::drawLabel(ctx, cx + 10, cy + 42, gS.roundLine3, kDim, 0.8f);
        if (!gS.timeline.empty()) {
            int const span = std::max(1, gS.timeline.back().first);
            float const tx = cx + 10, tw2 = cw - 20, ty = cy + 55;
            bf::hud::fillBox(ctx, tx, ty + 3, tw2, 1, {1, 1, 1, 0.2f});
            for (auto const& [t, you] : gS.timeline)
                bf::hud::fillBox(ctx, tx + tw2 * float(t) / float(span) - 1, you ? ty : ty + 4, 2, 4, you ? kGood : kBad);
        }
    }
}
} // namespace bedrock_forge::client::pvpcoach
