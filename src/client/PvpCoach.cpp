// PvP Coach HUD (see PvpCoach.h). Data: JSON events from the PvP Lab script (resources/pvplab).
#include "client/PvpCoach.h"
#include "client/Module.h"
#include "bf/Hud.h"
#include "lyrics/core/Json.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>
#include <format>
#include <mutex>
#include <string>

namespace bedrock_forge::client::pvpcoach {
namespace {
using bf::hud::Rgba;
namespace json = bf::lyrics::json;

int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
float tw(std::string const& s, float sc) { return 6.0f * sc * float(s.size()); }

struct Note { std::string text; int kind; int64_t at; };   // kind 0 info, 1 good, 2 bad
struct State {
    std::mutex m;
    int64_t    lastMsg = 0;
    float      reach = -1; int combo = 0, their = 0;
    std::deque<Note> feed;
    std::string drillLabel; int drillRep = 0, drillOk = 0, drillOf = 0, drillBest = 0;
    // last jump-reset / knockback measurement
    std::string kbQ; float kbTravel = 0, kbBase = -1; int64_t kbAt = 0;
    // round card
    std::string roundTitle, roundLine1, roundLine2; bool roundWon = false; int64_t roundAt = 0;
    int64_t comboFlashAt = 0;
} gS;

Rgba kNeon{0.78f, 0.42f, 1.0f, 1.0f};
Rgba kGood{0.45f, 1.0f, 0.55f, 1.0f};
Rgba kBad{1.0f, 0.62f, 0.35f, 1.0f};

void handle(json::Value const& v) {
    std::string const e = v["e"].asString();
    std::lock_guard l(gS.m);
    gS.lastMsg = nowMs();
    if (e == "live") { gS.reach = float(v["reach"].asNumber(-1)); gS.combo = int(v["combo"].asInt()); gS.their = int(v["their"].asInt()); }
    else if (e == "hit") { gS.combo = int(v["combo"].asInt()); gS.their = int(v["their"].asInt()); }
    else if (e == "combo") gS.comboFlashAt = nowMs();
    else if (e == "note") {
        std::string const k = v["kind"].asString();
        gS.feed.push_back({v["text"].asString(), k == "good" ? 1 : k == "bad" ? 2 : 0, nowMs()});
        while (gS.feed.size() > 4) gS.feed.pop_front();
    } else if (e == "drill") {
        gS.drillLabel = v["label"].asString(); gS.drillRep = int(v["rep"].asInt()); gS.drillOk = int(v["ok"].asInt());
        gS.drillOf = int(v["of"].asInt()); gS.drillBest = int(v["best"].asInt());
    } else if (e == "kb") {
        gS.kbQ = v["q"].asString(); gS.kbTravel = float(v["travel"].asNumber()); gS.kbAt = nowMs();
        gS.kbBase = v["base"].isNull() ? -1.f : float(v["base"].asNumber());
    } else if (e == "round") {
        gS.roundWon = v["won"].asBool();
        gS.roundTitle = gS.roundWon ? "ROUND WON" : "ROUND LOST";
        gS.roundLine1 = std::format("hits {} / {}   best combo {}   accuracy {}%", v["dealt"].asInt(), v["taken"].asInt(), v["best"].asInt(), v["acc"].asInt());
        gS.roundLine2 = std::format("first hit {}/{}   hit selects {}/{}   jump resets {}/{}   reach {:.2f}",
                                    v["first"].asInt(), v["ex"].asInt(), v["hs"].asInt(), v["hsTry"].asInt(), v["jr"].asInt(), v["jrTry"].asInt(), v["reach"].asNumber());
        gS.roundAt = nowMs();
    }
}
} // namespace

bool onChat(std::string const& message) {
    auto const at = message.find("PVPLAB|");
    if (at == std::string::npos) return false;
    try {
        if (auto v = json::parse(std::string_view(message).substr(at + 7))) handle(*v);
    } catch (...) {}
    return true;
}

void draw(Frame& f) {
    std::lock_guard l(gS.m);
    int64_t const now = nowMs();
    if (gS.lastMsg == 0 || now - gS.lastMsg > 5000) return;   // no lab running: nothing to show
    auto& ctx = f.ctx;
    float const sc = 1.0f, W = 190.f, x = f.width - W - 8.f, y0 = f.height * 0.30f;
    float y = y0;

    // panel
    bf::hud::fillBox(ctx, x - 6, y - 6, W + 12, 132, {0.05f, 0.03f, 0.09f, 0.62f});
    bf::hud::fillBox(ctx, x - 6, y - 6, 2, 132, kNeon);
    bf::hud::drawLabel(ctx, x, y, "PVP COACH", kNeon, 0.8f);
    y += 12;

    // range bar: 0..4 blocks, green band 2.4..3.0 (outspacing), your current reach marker
    if (gS.reach >= 0) {
        float const bw = W, bh = 6;
        auto px = [&](float d) { return x + std::clamp(d / 4.f, 0.f, 1.f) * bw; };
        bf::hud::fillBox(ctx, x, y, bw, bh, {1, 1, 1, 0.12f});
        bf::hud::fillBox(ctx, px(0.f), y, px(1.8f) - px(0.f), bh, {1.0f, 0.35f, 0.3f, 0.35f});
        bf::hud::fillBox(ctx, px(2.4f), y, px(3.0f) - px(2.4f), bh, {0.45f, 1.0f, 0.55f, 0.55f});
        bf::hud::fillBox(ctx, px(gS.reach) - 1, y - 2, 2, bh + 4, {1, 1, 1, 1});
        std::string const lab = gS.reach < 1.8f ? "too close" : gS.reach <= 3.0f ? "in range" : "out of range";
        Rgba const c = gS.reach < 1.8f ? kBad : gS.reach <= 3.0f ? kGood : Rgba{0.8f, 0.8f, 0.8f, 1};
        bf::hud::drawLabel(ctx, x, y + 9, std::format("reach {:.1f}  {}", gS.reach, lab), c, 0.75f);
        y += 22;
    }

    // combos
    float const flash = gS.comboFlashAt && now - gS.comboFlashAt < 300 ? 1.f - float(now - gS.comboFlashAt) / 300.f : 0.f;
    bf::hud::drawLabel(ctx, x, y, std::format("COMBO {}", gS.combo), {1, 1, 1 - flash * 0.5f, 1}, 1.2f + flash * 0.3f);
    bf::hud::drawLabel(ctx, x + 110, y + 3, std::format("theirs {}", gS.their), gS.their >= 2 ? kBad : Rgba{0.8f, 0.8f, 0.8f, 1}, 0.75f);
    y += 18;

    // last jump reset / knockback
    if (!gS.kbQ.empty() && now - gS.kbAt < 4000) {
        std::string t = gS.kbQ == "clean" ? "JR clean" : gS.kbQ == "late" ? "JR late" : gS.kbQ == "early" ? "JR early" : gS.kbQ == "air" ? "hit in the air" : "no JR";
        t += std::format("  pushed {:.1f}", gS.kbTravel);
        if (gS.kbBase >= 0) t += std::format(" (usual {:.1f})", gS.kbBase);
        bf::hud::drawLabel(ctx, x, y, t, gS.kbQ == "clean" ? kGood : gS.kbQ == "none" ? Rgba{0.8f, 0.8f, 0.8f, 1} : kBad, 0.75f);
    }
    y += 12;

    // drill
    if (!gS.drillLabel.empty()) {
        std::string const t = gS.drillOf ? std::format("{}  {}/{}  ({} of {})", gS.drillLabel, gS.drillOk, gS.drillRep, gS.drillRep, gS.drillOf)
                                         : std::format("{}  {}/{}", gS.drillLabel, gS.drillOk, gS.drillRep);
        bf::hud::drawLabel(ctx, x, y, t, {0.55f, 0.85f, 1.0f, 1}, 0.75f);
        if (gS.drillOf) {
            bf::hud::fillBox(ctx, x, y + 10, W, 3, {1, 1, 1, 0.12f});
            bf::hud::fillBox(ctx, x, y + 10, W * std::min(1.f, float(gS.drillRep) / float(gS.drillOf)), 3, {0.55f, 0.85f, 1.0f, 0.9f});
        }
    }
    y += 16;

    // feed (fades after 6 s)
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

    // round card, centre, 7 s
    if (gS.roundAt && now - gS.roundAt < 7000) {
        float const cw = std::max(tw(gS.roundLine2, 0.8f), tw(gS.roundLine1, 0.8f)) + 20, cx = (f.width - cw) / 2, cy = f.height * 0.18f;
        bf::hud::fillBox(ctx, cx, cy, cw, 44, {0.05f, 0.03f, 0.09f, 0.72f});
        bf::hud::fillBox(ctx, cx, cy, cw, 2, gS.roundWon ? kGood : kBad);
        bf::hud::drawLabel(ctx, cx + (cw - tw(gS.roundTitle, 1.1f)) / 2, cy + 6, gS.roundTitle, gS.roundWon ? kGood : kBad, 1.1f);
        bf::hud::drawLabel(ctx, cx + 10, cy + 20, gS.roundLine1, {1, 1, 1, 1}, 0.8f);
        bf::hud::drawLabel(ctx, cx + 10, cy + 31, gS.roundLine2, {0.8f, 0.8f, 0.8f, 1}, 0.8f);
    }
    (void)sc;
}
} // namespace bedrock_forge::client::pvpcoach
