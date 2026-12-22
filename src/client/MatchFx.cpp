#include "core/ImpactFrames.h"
#include "client/PvpCoach.h"
#include "ll/api/event/world/ClientLevelTickEvent.h"
#include <cstdio>
#include <cctype>
#include <array>
#include <unordered_map>
// Bedrock Forge - MatchFx: the match state World FX reacts to (see MatchFx.h). Original code for Bedrock Forge.
#include "client/MatchFx.h"
#include "client/ShaderPacks.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

#include "ll/api/event/EventBus.h"
#include "ll/api/event/world/BlockChangedEvent.h"
#include "ll/api/event/client/ClientJoinLevelEvent.h"

#include "mc/client/game/IClientInstance.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/world/actor/Actor.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "mc/deps/vanilla_components/StateVectorComponent.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/actor/player/PlayerListEntry.h"
#include "mc/world/actor/player/SerializedSkinRef.h"
#include "mc/world/actor/player/SerializedSkinImpl.h"
#include "mc/world/actor/player/SkinImage.h"
#include "mc/util/ThreadOwner.h"
#include "mc/deps/core/image/Image.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/Weather.h"
#include "mc/world/level/dimension/Dimension.h"
#include "mc/deps/core/math/Color.h"
#include "mc/world/level/BlockPos.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/item/ItemStack.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/block/BlockType.h"
#include "mc/world/level/block/actor/BedBlockActor.h"
#include "mc/world/level/block/actor/BlockActor.h"

#include "bf/Events.h"
#include "client/Module.h"
namespace bedrock_forge::client { void pushFxEvent(uint32_t kind, float x, float y, float z, float a); }
extern "C" __declspec(dllimport) short __stdcall GetAsyncKeyState(int vKey);
#include "ll/api/mod/NativeMod.h"

namespace {
using namespace std::chrono;
// diagnostics straight to <mod>/logs/matchfx.txt, flushed per line (the game's log is buffered and loses its tail)
template <class... A>
void note(std::format_string<A...> f, A&&... a) {
    try {
        std::string line = std::format(f, std::forward<A>(a)...);
        static std::filesystem::path file = [] {
            auto dir = ll::mod::NativeMod::current()->getModDir() / "logs";
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
            return dir / "matchfx.txt";
        }();
        std::time_t t = std::time(nullptr);
        std::tm tm{};
        localtime_s(&tm, &t);
        std::ofstream(file, std::ios::app | std::ios::binary) << std::format("{:02}:{:02}:{:02} ", tm.tm_hour, tm.tm_min, tm.tm_sec) << line << "\n";
    } catch (...) {}
}
int64_t nowMs() { return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count(); }

BfMatchFxV1          gFx{};
std::mutex           gMutex; // block events arrive on the server thread too (single-player)
std::atomic<int64_t> gConsumerMs{0};
std::atomic<int64_t> gBedsWantedMs{0}; // RF draws cosmetic beds (consumer bit 2)
std::atomic<int64_t> gHudMs{0};
std::atomic<float>   gPreview{-1.0f};
std::atomic<bool>    gNewLevel{false}; // joined a world (Hive moves you hub -> lobby -> map this way)
bf::events::Subscriptions gSubs;

// Bedrock dye order (bed colour data): white, orange, magenta, light blue, yellow, lime, pink, gray, light gray,
// cyan, purple, blue, brown, green, red, black. Team light colours, a touch more saturated than the wool so they read
// as light, not paint.
float const kDye[16][3] = {
    {0.92f, 0.94f, 1.00f}, {1.00f, 0.48f, 0.10f}, {0.86f, 0.24f, 0.86f}, {0.30f, 0.62f, 1.00f},
    {1.00f, 0.84f, 0.16f}, {0.42f, 0.92f, 0.16f}, {1.00f, 0.44f, 0.66f}, {0.50f, 0.52f, 0.58f},
    {0.74f, 0.76f, 0.80f}, {0.10f, 0.80f, 0.86f}, {0.58f, 0.22f, 1.00f}, {0.20f, 0.34f, 1.00f},
    {0.62f, 0.38f, 0.20f}, {0.22f, 0.70f, 0.18f}, {1.00f, 0.16f, 0.12f}, {0.34f, 0.30f, 0.44f},
};

struct Bed { int x, y, z; int dye = 14; bool alive = true; int64_t changed = 0; bool dyeKnown = false; bool elim = false; int64_t elimMs = 0; float threat = 0; int64_t hitMs = 0; float vis[3]{}; float yaw = 0; int64_t visMs = 0; };
std::vector<Bed> gBeds;
uint32_t         gBroken = 0;
int64_t          gResetMs = 0;
bool             gIsMap = false;   // a Bed Wars map: a bed by where you arrived + beds spread over islands, or a bed broke
bool             gSpawnBed = false; // a bed next to where you arrived
float            gTarget = 0, gPhase = 0;
double           gAnchor[3]{};
bool             gAnchored = false;
// incremental scan for beds around the player (a few thousand blocks per frame)
int gScanI = 0;
bool gScanPaused = false;
double gScanC[3]{}; // centre of the current scan pass (the player's position when it started)
constexpr int kScanR = 160, kScanDown = 40, kScanUp = 24, kPerFrame = 12000;

// a bed: vanilla's, or a server's own bed block (any "...bed..." block that is not bedrock)
bool isBedName(std::string const& n) {
    if (n == "minecraft:bed") return true;
    if (n.find("bed") == std::string::npos || n.find("bedrock") != std::string::npos) return false;
    if (n.find("gen") != std::string::npos) return false;  // The Hive: hive:bed_gen_hitbox is the generator by the bed
    return n.find("minecraft:") != 0; // vanilla's flower beds etc. are not team beds; The Hive's is hive:bed_hitbox
}
bool isBed(Block const& b) { return isBedName(b.getTypeName()); }
// a server bed that is not vanilla's has no dye: take the team colour from the coloured blocks around it (The Hive lays
// the team's carpet / wool under and around the bed)
int dyeOfName(std::string const& n) {
    static char const* kNames[16] = {"white", "orange", "magenta", "light_blue", "yellow", "lime", "pink", "gray",
                                     "light_gray", "cyan", "purple", "blue", "brown", "green", "red", "black"};
    auto c = n.find(':');
    std::string base = c == std::string::npos ? n : n.substr(c + 1);
    for (char const* suffix : {"_carpet", "_wool", "_concrete", "_stained_glass", "_terracotta"}) {
        auto k = base.rfind(suffix);
        if (k == std::string::npos || k + std::strlen(suffix) != base.size()) continue;
        std::string col = base.substr(0, k);
        if (col == "silver") col = "light_gray";
        for (int i = 0; i < 16; ++i)
            if (col == kNames[i]) return i;
    }
    return -1;
}
int dyeAround(BlockSource& bs, int x, int y, int z) {
    int votes[16]{};
    for (int dy = -2; dy <= 1; ++dy)
        for (int dz = -3; dz <= 3; ++dz)
            for (int dx = -3; dx <= 3; ++dx) {
                int d = dyeOfName(bs.getBlock(BlockPos{x + dx, y + dy, z + dz}).getTypeName());
                if (d >= 0) ++votes[d];
            }
    int best = -1, n = 0;
    for (int i = 0; i < 16; ++i)
        if (votes[i] > n) n = votes[i], best = i;
    return best;
}
std::unordered_map<std::string, uint32_t> gCensus; // diagnostics: exposed blocks of this map by name (one full scan pass)
bool                     gCensusDone = false;
std::vector<std::string> gSeenNames; // diagnostics: every bed-like block name seen (logged once each)
bool boring(std::string const& n) {
    return n == "minecraft:air" || n.find("water") != std::string::npos || n.find("lava") != std::string::npos ||
           n == "minecraft:fire" || n == "minecraft:soul_fire" || n.find("structure_void") != std::string::npos;
}

Bed* bedNear(int x, int y, int z) { // a bed is two blocks: both halves are one bed
    for (auto& b : gBeds)
        if (std::abs(b.x - x) <= 1 && std::abs(b.y - y) <= 1 && std::abs(b.z - z) <= 1) return &b;
    return nullptr;
}

// ---- who is still in the match (Fernando, Nov 15: lobbies that are not full, people leaving mid-game, and SkyWars -
//      no beds at all, nobody comes back). Beds alone can't tell any of that. The roster is everyone in the tab list
//      when the match starts; a player is OUT once the server's kill line says so for good (any kill where nobody
//      respawns - SkyWars and the like; a FINAL kill in Bed Wars) or once they are gone from the tab list (left).
//      The sky follows the share of players still in it, with the clock as a floor - so every scene plays whatever
//      the lobby's size and whoever leaves.
std::string lower(std::string const& m);
std::string gMyName;   // the local player's name as chat spells it (lower case)
struct Roster {
    std::vector<std::string> names;      // lower case, as chat spells them
    std::vector<char>        out, left;  // per name
    int64_t startMs = 0;                 // when the match began (arrival on the map)
    int     kills = 0;                   // kill lines that named someone on the roster
    bool    over = false;                // the server said the game is over
    int     start() const { return int(names.size()); }
    int     gone() const { int n = 0; for (size_t i = 0; i < names.size(); ++i) n += (out[i] || left[i]) ? 1 : 0; return n; }
} gRoster;
bool gLms = false;   // a last-one-standing game (SkyWars...): no beds here, and the server has started naming the dead
void rosterReset() { gRoster = Roster{}; gLms = false; }
// the tab list, once a second: the roster fills during the match's first 20 s, after that it only loses people
void rosterPoll(LocalPlayer& lp, int64_t now) {
    static int64_t last = 0;
    if (now - last < 1000) return;
    last = now;
    std::vector<std::string> cur;
    try { gMyName = lower(static_cast<Player&>(lp).getRealName()); } catch (...) {}
    try {
        for (auto const& [uuid, entry] : lp.getLevel().getPlayerList()) { (void)uuid; std::string n = lower(*entry.mName); if (n.size() >= 3) cur.push_back(std::move(n)); }
    } catch (...) { return; }
    if (!gRoster.startMs) gRoster.startMs = now;
    if (now - gRoster.startMs < 20000 && gRoster.kills == 0) {
        for (auto& n : cur)
            if (std::find(gRoster.names.begin(), gRoster.names.end(), n) == gRoster.names.end() && gRoster.names.size() < 64) {
                gRoster.names.push_back(n); gRoster.out.push_back(0); gRoster.left.push_back(0);
            }
        return;
    }
    if (cur.empty()) return;   // (a loading screen: nobody "left")
    for (size_t i = 0; i < gRoster.names.size(); ++i) {
        bool const here = std::find(cur.begin(), cur.end(), gRoster.names[i]) != cur.end();
        if (!here && !gRoster.left[i]) { gRoster.left[i] = 1; note("roster: {} left ({} of {} still in)", gRoster.names[i], gRoster.start() - gRoster.gone(), gRoster.start()); }
        if (here && gRoster.left[i] && !gRoster.out[i]) gRoster.left[i] = 0;   // back (a reconnect)
    }
}
// a kill line: who did it take out? ("b was killed by a": the first name; "a killed b" / "a eliminated b": the last)
void rosterKill(std::string const& s, bool fin, bool you, std::string const& me) {
    if (gRoster.names.empty()) return;
    size_t first = std::string::npos, lastAt = 0; int iFirst = -1, iLast = -1, n = 0;
    for (size_t i = 0; i < gRoster.names.size(); ++i) {
        size_t at = s.find(gRoster.names[i]);
        if (you && gRoster.names[i] == me) at = 0;
        if (at == std::string::npos) continue;
        ++n;
        if (at < first) first = at, iFirst = int(i);
        if (at >= lastAt) lastAt = at, iLast = int(i);
    }
    if (n == 0) return;
    ++gRoster.kills;
    if (!gIsMap && gBeds.empty() && !gLms && gRoster.start() >= 3) { gLms = true; note("no beds here and the server names the dead: a last-one-standing match (SkyWars...), {} players", gRoster.start()); }
    if (gIsMap && !fin) return;                              // Bed Wars: they respawn unless it was final
    int const v = (s.find(" by ") != std::string::npos || you) ? iFirst : iLast;
    if (v >= 0 && !gRoster.out[size_t(v)]) {
        gRoster.out[size_t(v)] = 1;
        note("roster: {} is out ({} of {} still in)", gRoster.names[size_t(v)], gRoster.start() - gRoster.gone(), gRoster.start());
    }
}
// same match after a big jump? (SkyWars: dying sends you off to spectate - a teleport, with no beds to recognise the map by)
bool rosterSameMatch(LocalPlayer& lp) {
    if (!gLms || gRoster.over || gRoster.start() < 3) return false;
    int here = 0;
    try {
        for (auto const& [uuid, entry] : lp.getLevel().getPlayerList()) { (void)uuid; if (std::find(gRoster.names.begin(), gRoster.names.end(), lower(*entry.mName)) != gRoster.names.end()) ++here; }
    } catch (...) { return false; }
    return here * 2 >= gRoster.start() - gRoster.gone() && here >= 2;
}

void retarget() { // living match sky: start golden, 4 beds down -> dusk, one (or no) bed left -> night
    int alive = 0;
    for (auto& b : gBeds) alive += b.alive ? 1 : 0;
    float t = 0;
    // (Fernando: on The Hive the first bed goes in the first 30-40 s - far too soon for the sky to turn. Dusk waits
    //  for 4 broken beds; on maps with fewer than 8 beds, for half of them, at least 2.)
    uint32_t const need = gBeds.size() >= 8 ? 4u : std::max<uint32_t>(2u, uint32_t(gBeds.size() + 1) / 2u);
    if (gBroken >= need && gIsMap) t = 1;
    if (gBroken >= 1 && gBeds.size() >= 2 && alive <= 1) t = 2;
    // the players (any lobby size, leavers, SkyWars): dusk once 40% are out, night for the last quarter (at least the
    // last two). Bed Wars is slower to call it - a final kill is rarer than a SkyWars death: half out, then a quarter left.
    if ((gIsMap || gLms) && gRoster.start() >= 3 && !gRoster.over) {
        int const   st = gRoster.start(), in = st - gRoster.gone();
        float const frac = float(in) / float(st);
        if (gLms) {
            if (frac <= 0.60f) t = std::max(t, 1.0f);
            if (in <= std::max(2, (st + 2) / 4)) t = 2;
        } else if (gRoster.kills > 0 || gBroken > 0) {
            if (frac <= 0.50f) t = std::max(t, 1.0f);
            if (frac <= 0.25f) t = 2;
        }
        // the clock as a floor: a slow match still gets its evening and its night
        double const min = double(nowMs() - gRoster.startMs) / 60000.0;
        if (min >= (gLms ? 2.5 : 6.0)) t = std::max(t, 1.0f);
        if (min >= (gLms ? 4.5 : 11.0)) t = 2;
    }
    gTarget = std::max(gTarget, t); // never back to day inside one match
}

void onBroken(int x, int y, int z) {
    if (Bed* b = bedNear(x, y, z); b && b->alive) {
        b->alive = false, b->changed = nowMs();
        ++gBroken;
        gIsMap = true;
        note("bed at {} {} {} broken ({} so far)", b->x, b->y, b->z, gBroken);
        retarget();
    }
}

// the server put a bed back (you hit your own bed: the client breaks it, the server says no and re-sends it)
void revive(Bed* b, char const* why) {
    if (!b || b->alive || nowMs() - b->changed > 15000) return;
    b->alive = true, b->changed = nowMs() - 100000; // (no "just placed" fade)
    if (gBroken > 0) --gBroken;
    if (gBroken == 0) gTarget = 0;
    note("bed at {} {} {} is back ({})", b->x, b->y, b->z, why);
}

void pushEvent(BlockSource& bs, int x, int y, int z, uint32_t kind, Block const& b) {
    auto& e = gFx.events[gFx.nEvents % 256];
    e.x = x, e.y = y, e.z = z, e.kind = kind, e.atMs = nowMs();
    mce::Color c = b.getBlockType().mMapColor;
    e.col[0] = c.r, e.col[1] = c.g, e.col[2] = c.b, e.col[3] = 1;
    e.seed = uint32_t(x * 73856093) ^ uint32_t(y * 19349663) ^ uint32_t(z * 83492791) ^ uint32_t(e.atMs);
    e.floorDy = 255;
    for (int d = 1; d <= 6; ++d) { // what the pieces will land on
        Block const& below = bs.getBlock(BlockPos{x, y - d, z});
        if (!below.isAir() && !boring(below.getTypeName())) { e.floorDy = uint32_t(d - 1); break; }
    }
    ++gFx.nEvents;
}

float   gMe[3]{};         // your feet, last frame
void onChange(ll::event::BlockChangedEvent& ev) {
    if (ev.layer() != 0) return;
    auto const& p    = ev.pos();
    auto const& prev = ev.previousBlock();
    auto const& next = ev.newBlock();
    try {   // [BF] Place Animation (Renderer Foundation): a soft light on a block as it appears / goes, near you
        if (bedrock_forge::client::Registry::get().on("place_animation")) {
            bool const placed = prev.getTypeName() == "minecraft:air" && next.getTypeName() != "minecraft:air";
            bool const broke  = prev.getTypeName() != "minecraft:air" && next.getTypeName() == "minecraft:air";
            static int64_t lastAt = 0; static int lx = 0, ly = 0, lz = 0;
            int64_t const t = nowMs();
            bool const dup = t - lastAt < 150 && lx == p.x && ly == p.y && lz == p.z;   // single-player fires twice
            // (2026-11-24, Fernando: "the pink hue keeps happening randomly, I don't know the trigger") - this fired for EVERY
            // block anyone changed within 80 blocks: on Hive that is every bridge, bed and TNT around you, a purple-pink
            // glow popping up at random. Only blocks within your reach now (your own building / breaking).
            float const ex = float(p.x) + 0.5f - gMe[0], ey = float(p.y) + 0.5f - (gMe[1] + 1.62f), ez = float(p.z) + 0.5f - gMe[2];
            bool const mine = ex * ex + ey * ey + ez * ez < 5.6f * 5.6f;
            if ((placed || broke) && !dup && mine) {
                lastAt = t; lx = p.x; ly = p.y; lz = p.z;
                bedrock_forge::client::pushFxEvent(placed ? 5u : 6u, float(p.x), float(p.y), float(p.z), 0.f);
            }
        }
    } catch (...) {}
    std::lock_guard l(gMutex);
    if (!gAnchored) return;
    double const dx = p.x + 0.5 - gScanC[0], dy = p.y + 0.5 - gScanC[1], dz = p.z + 0.5 - gScanC[2];
    double const d2 = dx * dx + dy * dy + dz * dz;
    bool const near = d2 < 72.0 * 72.0;     // shards: only what you can see break
    bool const seen = d2 < 220.0 * 220.0;   // placements: the whole map (bridge trails show rushes coming)
    // single-player fires twice (server + client BlockSource): one event per block per 150 ms
    int64_t const now = nowMs();
    for (uint32_t k = 0; k < 64 && k < gFx.nEvents; ++k) {
        auto const& e = gFx.events[(gFx.nEvents - 1 - k) % 256];
        if (now - e.atMs > 150) break;
        if (e.x == p.x && e.y == p.y && e.z == p.z) return;
    }
    if (isBed(prev) && !isBed(next)) onBroken(p.x, p.y, p.z);
    else if (!boring(prev.getTypeName()) && next.getTypeName() == "minecraft:air")
        for (auto& b : gBeds) // a block of a bed's defence broken
            if (b.alive && std::abs(b.x - p.x) <= 4 && std::abs(b.z - p.z) <= 4 && p.y - b.y >= -1 && p.y - b.y <= 4) b.hitMs = now;
    if (isBed(next)) revive(bedNear(p.x, p.y, p.z), "its block came back");
    if (isBed(next) && !bedNear(p.x, p.y, p.z) && gBeds.size() < 16) gBeds.push_back({p.x, p.y, p.z, 14, true, now});
    std::string const& pn = prev.getTypeName();
    std::string const& nn = next.getTypeName();
    if (!seen) return;
    // (Fernando 2026-11-27: "the weird pink hue keeps happening especially when there are a lot of players, FFA
    //  SkyWars") every block anyone placed in view made a lavender cloud puff, every block broken a burst of shards:
    //  with a full lobby bridging that's a constant pink-purple shimmer. Only your own building now (within reach).
    float const mx = float(p.x) + 0.5f - gMe[0], my = float(p.y) + 0.5f - (gMe[1] + 1.62f), mz = float(p.z) + 0.5f - gMe[2];
    bool const mineB = mx * mx + my * my + mz * mz < 8.0f * 8.0f;
    if (mineB && near && !boring(pn) && nn == "minecraft:air") pushEvent(ev.blockSource(), p.x, p.y, p.z, 1, prev);
    else if (mineB && pn == "minecraft:air" && !boring(nn)) pushEvent(ev.blockSource(), p.x, p.y, p.z, 2, next);
}

// ---- kills. A remote server only tells the client two things: a chat line ("FINAL KILL! a eliminated b", "b was
// killed by a", "You were killed by a") and the victim being moved (respawn / spectator teleport) or removed. Neither
// alone is enough (names come in any order; pearls teleport too), together they are: the player named in a kill line
// who jumped or vanished within ~2 s is the victim, and where they stood just before is where they died.
struct Track { std::string name; float pos[3]; float prev[3]; int dye = -1; int64_t seen = 0; bool local = false; };
struct Gone { std::string name; float pos[3]; int dye; int64_t at; bool local; };
struct KillLine { std::string text; bool fin; bool you; int64_t at; std::vector<Gone> cands; }; // cands: players it names, where they stood
std::vector<Track>    gTracks;
std::vector<Gone>     gGone;  // players that jumped / vanished in the last ~2.5 s
std::vector<KillLine> gKills; // kill lines in the last ~2.5 s, not matched yet

std::string lower(std::string const& m) {
    std::string s;
    for (size_t i = 0; i < m.size(); ++i) {
        if (uint8_t(m[i]) == 0xC2 && i + 1 < m.size() && uint8_t(m[i + 1]) == 0xA7) { i += 2; continue; }
        if (uint8_t(m[i]) == 0xA7) { ++i; continue; }
        s += char(std::tolower(uint8_t(m[i])));
    }
    return s;
}
// the team colour a name tag is drawn in (The Hive colours names by team): its first colour code -> dye
int dyeOfTag(std::string const& t) {
    for (size_t i = 0; i + 1 < t.size(); ++i) {
        char c = 0;
        if (uint8_t(t[i]) == 0xC2 && i + 2 < t.size() && uint8_t(t[i + 1]) == 0xA7) c = char(std::tolower(uint8_t(t[i + 2])));
        else continue;
        switch (c) {
        case '0': return 15; case '1': return 11; case '2': return 13; case '3': return 9; case '4': return 14;
        case '5': return 10; case '6': return 1;  case '7': return 8;  case '8': return 7; case '9': return 11;
        case 'a': return 5;  case 'b': return 3;  case 'c': return 14; case 'd': return 6; case 'e': return 4;
        case 'f': return 0;  default: break;
        }
    }
    return -1;
}
int64_t gLocalDeadAt = 0; // when you last died (a respawn follows)
std::atomic<int64_t> gArmorEv[3]{}; // the stick armor's moments: bed broken by you, your kill, your respawn
// ---- skins for RF's death scenes: each player's skin image, once, into one of 16 slots (64x64 classic layout)
struct SkinSlot { std::string name; bool local = false; };
SkinSlot gSkinSlots[16];
std::vector<std::string> gSkinFailed; // tried, not usable (odd size / format): don't look again this match
int skinSlotOf(std::string const& name, bool local) {
    for (int i = 0; i < 16; ++i)
        if (gFx.skins[i].ok && gSkinSlots[i].local == local && gSkinSlots[i].name == name) return i;
    return -1;
}
void clearSkins() {
    for (int i = 0; i < 16; ++i) { gFx.skins[i].ok = 0, ++gFx.skins[i].gen; gSkinSlots[i] = {}; }
    gFx.mySkin = 0;
    gSkinFailed.clear();
}
template <class T> decltype(auto) skinUnwrap(T& v) {
    if constexpr (requires { v.get(); }) return (v.get());
    else return (v);
}
void grabSkin(Player& pl, std::string const& name, bool local) {
    if (skinSlotOf(name, local) >= 0) return;
    if (std::find(gSkinFailed.begin(), gSkinFailed.end(), name) != gSkinFailed.end()) return;
    int slot = -1;
    for (int i = 0; i < 16 && slot < 0; ++i)
        if (!gFx.skins[i].ok) slot = i;
    if (slot < 0) return; // full (more than 16 players seen): the rest get the team-colour figure
    try {
        auto* up = pl.mSkin.get();
        if (!up) return;
        auto* sp = up->mSkinImpl.get();
        if (!sp) return;
        mce::Image const& img = skinUnwrap(sp->mObject.mSkinImage);
        uint32_t const w = img.mWidth, h = img.mHeight;
        auto const*    src = reinterpret_cast<uint8_t const*>(img.mImageBytes.data());
        size_t const   n = img.mImageBytes.size();
        int const      step = (w == 64 && (h == 64 || h == 32)) ? 1 : ((w == 128 && h == 128) ? 2 : 0);
        if (!step || img.imageFormat != mce::ImageFormat::RGBA8Unorm || !src || n < size_t(w) * h * 4) {
            if (gSkinFailed.size() < 64) gSkinFailed.push_back(name);
            note("skin of '{}': {}x{} format {} ({} bytes) - not usable, team-colour figure instead", name, w, h, int(img.imageFormat), n);
            return;
        }
        auto& s = gFx.skins[slot];
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x) {
                int sx = x, sy = y;
                if (h == 32 && y >= 32) { // a legacy 64x32 skin has no left limbs: they wear the right ones
                    if (y >= 48 && x >= 16 && x < 32) sx = x - 16, sy = y - 32;
                    else if (y >= 48 && x >= 32 && x < 48) sx = x + 8, sy = y - 32;
                    else { std::memset(s.px + (y * 64 + x) * 4, 0, 4); continue; }
                }
                std::memcpy(s.px + (y * 64 + x) * 4, src + (size_t(sy) * step * w + size_t(sx) * step) * 4, 4);
            }
        gSkinSlots[slot] = {name, local};
        ++s.gen, s.ok = 1;
        if (local) gFx.mySkin = uint32_t(slot + 1);
        note("skin of '{}' -> slot {} ({}x{})", name, slot, w, h);
    } catch (...) {}
}

int64_t gShowAt = 0; // when the fireworks show last started (a win): frame() plays its sound
void pushFx(float const* pos, uint32_t kind, int dye) { // 5 = you respawned, 6 = a team won
    if (kind == 6) gShowAt = nowMs();
    auto& e = gFx.events[gFx.nEvents % 256];
    e.x = int32_t(std::floor(pos[0])), e.y = int32_t(std::floor(pos[1])), e.z = int32_t(std::floor(pos[2]));
    e.kind = kind, e.atMs = nowMs();
    int const d = dye >= 0 ? dye : 0;
    e.col[0] = kDye[d][0], e.col[1] = kDye[d][1], e.col[2] = kDye[d][2], e.col[3] = 1;
    e.seed = uint32_t(e.atMs) * 2246822519u, e.floorDy = 255;
    ++gFx.nEvents;
}
int myDye() { // your team: the bed by where you arrived
    int d = -1; double best = 30.0 * 30.0;
    for (auto const& b : gBeds)
        if (b.dyeKnown) {
            double q = (b.x + 0.5 - gAnchor[0]) * (b.x + 0.5 - gAnchor[0]) + (b.z + 0.5 - gAnchor[2]) * (b.z + 0.5 - gAnchor[2]);
            if (q < best) best = q, d = b.dye;
        }
    return d;
}
bool gKillMine = false;   // the kill message being handled names you (your kill / your death)
void pushKill(Gone const& g0, bool fin) {
    // (Fernando 2026-11-27, FFA SkyWars: "the weird pink hue keeps happening, a lot of players") every death anywhere
    // lit the ground round the body in the victim's name colour (pink / magenta with no team). Kill moments only for
    // your kills, your deaths, and deaths right by you now.
    if (!g0.local && !gKillMine && g0.name.rfind("test", 0) != 0) {
        double const kx = g0.pos[0] - gMe[0], ky = g0.pos[1] - gMe[1], kz = g0.pos[2] - gMe[2];
        if (kx * kx + ky * ky + kz * kz > 10.0 * 10.0) return;
    }
    static std::string lastName;
    static int64_t     lastAt = 0;
    int64_t const      t0 = nowMs();
    if (g0.name == lastName && t0 - lastAt < 3000) return; // "you died!" + "final kill! a eliminated you": one death
    lastName = g0.name, lastAt = t0;
    if (g0.local) gLocalDeadAt = t0;
    Gone g = g0;
    if (g.dye < 0) { // no colour on the name tag: the team whose bed is nearest (for you: the one by where you arrived)
        double best = 1e18;
        double const cx = g.local ? gAnchor[0] : g.pos[0], cz = g.local ? gAnchor[2] : g.pos[2];
        for (auto const& b : gBeds)
            if (b.dyeKnown) {
                double d = (b.x - cx) * (b.x - cx) + (b.z - cz) * (b.z - cz);
                if (d < best) best = d, g.dye = b.dye;
            }
    }
    auto& e = gFx.events[gFx.nEvents % 256];
    e.x = int32_t(std::floor(g.pos[0])), e.y = int32_t(std::floor(g.pos[1])), e.z = int32_t(std::floor(g.pos[2]));
    e.kind = fin ? 4u : 3u, e.atMs = nowMs();
    int const d = g.dye >= 0 ? g.dye : 0;
    e.col[0] = kDye[d][0], e.col[1] = kDye[d][1], e.col[2] = kDye[d][2], e.col[3] = g.local ? 1.0f : 0.0f;
    e.seed = uint32_t(e.atMs) * 2654435761u;
    e.floorDy = 255;
    {   // the victim's skin, for the death scene (a test kill wears yours)
        int const slot = (g.local || g.name.rfind("test", 0) == 0) ? int(gFx.mySkin) - 1 : skinSlotOf(g.name, false);
        if (slot >= 0) e.floorDy = uint32_t(slot + 1);
    }
    ++gFx.nEvents;
    note("{} at {:.0f} {:.0f} {:.0f}: {} (team colour {})", fin ? "FINAL KILL" : "kill", g.pos[0], g.pos[1], g.pos[2], g.name, g.dye);
}
void matchKills(int64_t now) {
    for (auto k = gKills.begin(); k != gKills.end();) {
        bool done = false;
        gKillMine = k->you;
        // the named player who jumped away / vanished around the line is the victim, where they stood before
        for (auto g = gGone.begin(); g != gGone.end() && !done; ++g) {
            if (std::llabs(g->at - k->at) > 2500) continue;
            bool const named = (g->local && k->you) || (g->name.size() >= 3 && k->text.find(g->name) != std::string::npos);
            if (!named) continue;
            pushKill(*g, k->fin);
            gGone.erase(g);
            done = true;
        }
        // one player named (the killer is out of range, or "you were killed"): that is the victim, now
        if (!done && k->cands.size() == 1) { pushKill(k->cands[0], k->fin); done = true; }
        // two named and nobody moved yet: after 1 s go by the wording - "b was killed by a" names the victim first,
        // "final kill! a eliminated b" / "a killed b" names them last
        if (!done && k->cands.size() > 1 && now - k->at > 1000) {
            bool const passive = k->text.find(" by ") != std::string::npos;
            pushKill(passive ? k->cands.front() : k->cands.back(), k->fin);
            done = true;
        }
        gKillMine = false;
        if (done || now - k->at > 2500) k = gKills.erase(k);
        else ++k;
    }
    std::erase_if(gGone, [&](Gone const& g) { return now - g.at > 2500; });
}
void trackPlayers(LocalPlayer& lp, int64_t now) {
    auto const& me = lp.getPosition();
    for (auto& t : gTracks) t.prev[0] = t.pos[0], t.prev[1] = t.pos[1], t.prev[2] = t.pos[2];
    std::vector<char> hit(gTracks.size(), 0);
    lp.getLevel().forEachPlayer([&](Player& pl) {
        auto const q = static_cast<Actor&>(pl).getFeetPos(); // (getPosition is the eyes)
        bool const local = static_cast<Actor*>(&pl) == static_cast<Actor*>(&lp);
        if (!local && std::hypot(q.x - me.x, q.z - me.z) > 180.0) return true; // the whole map (islands are far apart)
        // the name chat uses: the real (gamer) name; a remote player may not carry it on the client, then the name tag
        // (first line, without a "[rank]" in front)
        std::string name;
        try { name = lower(pl.getRealName()); } catch (...) {}
        if (name.empty()) {
            try { name = lower(static_cast<Actor&>(pl).getNameTag()); } catch (...) {}
            if (auto nl = name.find('\n'); nl != std::string::npos) name.resize(nl);
            if (auto rb = name.rfind(']'); rb != std::string::npos) name = name.substr(rb + 1);
            while (!name.empty() && uint8_t(name.front()) <= ' ') name.erase(name.begin());
            while (!name.empty() && uint8_t(name.back()) <= ' ') name.pop_back();
        }
        if (name.empty() && !local) return true; // nameless: nothing in chat can point at it
        Track* t = nullptr;
        for (size_t i = 0; i < gTracks.size(); ++i)
            if (gTracks[i].name == name && gTracks[i].local == local) { t = &gTracks[i]; hit[i] = 1; break; }
        if (!t) {
            if (gTracks.size() >= 64) return true;
            gTracks.push_back({name, {q.x, q.y, q.z}, {q.x, q.y, q.z}, -1, now, local});
            note("player '{}'{}", name, local ? " (you)" : "");
            hit.push_back(1);
            t = &gTracks.back();
        }
        if (t->dye < 0) try { t->dye = dyeOfTag(static_cast<Actor&>(pl).getNameTag()); } catch (...) {}
        if (!local) grabSkin(pl, name, false);
        float const j = std::sqrt((q.x - t->pos[0]) * (q.x - t->pos[0]) + (q.y - t->pos[1]) * (q.y - t->pos[1]) + (q.z - t->pos[2]) * (q.z - t->pos[2]));
        if (j > 10.0f && now - t->seen < 400) {
            gGone.push_back({t->name, {t->pos[0], t->pos[1], t->pos[2]}, t->dye, now, local}); // moved away at once
            // you, moved 2.5-15 s after dying: that is the respawn (the first move is to the spectator spot)
            if (local && gLocalDeadAt && now - gLocalDeadAt > 2500 && now - gLocalDeadAt < 15000) {
                float const at[3] = {q.x, q.y, q.z};
                pushFx(at, 5, myDye());
                gArmorEv[2] = nowMs();
                gLocalDeadAt = 0;
                note("you respawned");
            }
        }
        t->pos[0] = q.x, t->pos[1] = q.y, t->pos[2] = q.z, t->seen = now;
        return true;
    });
    for (size_t i = 0; i < gTracks.size();) { // gone from the world (a spectator is hidden / removed)
        if (!hit[i]) {
            if (now - gTracks[i].seen < 400) gGone.push_back({gTracks[i].name, {gTracks[i].pos[0], gTracks[i].pos[1], gTracks[i].pos[2]}, gTracks[i].dye, now, gTracks[i].local});
            gTracks.erase(gTracks.begin() + long(i)), hit.erase(hit.begin() + long(i));
        } else ++i;
    }
    matchKills(now);
}

// ---- projectiles: everything flying (client actor list), a short history of where it was, for RF's trails
struct ProjT { Actor const* a; uint32_t kind; float col[3]; struct P { float x, y, z; int64_t t; } pts[12]; uint32_t n; int64_t seen; };
std::vector<ProjT> gProj;
uint32_t projKind(std::string const& t) {
    if (t.find("arrow") != std::string::npos) return 1;
    if (t.find("ender_pearl") != std::string::npos || t.find("pearl") != std::string::npos) return 2;
    if (t.find("fireball") != std::string::npos) return 3;
    if (t.find("snowball") != std::string::npos || t.find("egg") != std::string::npos) return 4;
    if (t.find("trident") != std::string::npos || t.find("projectile") != std::string::npos) return 5;
    return 0;
}
void trackProjectiles(LocalPlayer& lp, int64_t now) {
    std::vector<char> hit(gProj.size(), 0);
    try {
        for (Actor* a : lp.getLevel().getRuntimeActorList()) {
            if (!a || a->isPlayer()) continue;
            std::string t;
            try { t = a->getTypeName(); } catch (...) { continue; }
            uint32_t const k = projKind(t);
            if (!k) continue;
            auto const p = a->getPosition();
            ProjT* pr = nullptr;
            for (size_t i = 0; i < gProj.size(); ++i) if (gProj[i].a == a) { pr = &gProj[i]; hit[i] = 1; break; }
            if (!pr) {
                if (gProj.size() >= 16) continue;
                ProjT n{}; n.a = a; n.kind = k; n.col[0] = n.col[1] = n.col[2] = 1.0f;
                // the shooter's team: the nearest tracked player at launch, by their name-tag colour
                float bd = 9.0f;
                for (auto const& tr : gTracks)
                    if (tr.dye >= 0) {
                        float d = std::hypot(tr.pos[0] - p.x, tr.pos[2] - p.z) + std::abs(tr.pos[1] + 1.4f - p.y);
                        if (d < bd) bd = d, n.col[0] = kDye[tr.dye][0], n.col[1] = kDye[tr.dye][1], n.col[2] = kDye[tr.dye][2];
                    }
                gProj.push_back(n); hit.push_back(1); pr = &gProj.back();
                static std::vector<std::string> seenP;
                if (std::find(seenP.begin(), seenP.end(), t) == seenP.end()) { seenP.push_back(t); note("projectile type '{}' (kind {})", t, k); }
            }
            // the head follows it every frame; a new point is laid every ~0.6 blocks (so 12 points cover a few metres
            // of flight). A stuck arrow stops moving: its trail fades out
            auto& head = pr->pts[0];
            bool const moved = pr->n == 0 || std::abs(head.x - p.x) + std::abs(head.y - p.y) + std::abs(head.z - p.z) > 0.02f;
            if (moved) {
                auto const& anchor = pr->pts[pr->n > 1 ? 1 : 0];
                float const d = std::sqrt((anchor.x - p.x) * (anchor.x - p.x) + (anchor.y - p.y) * (anchor.y - p.y) + (anchor.z - p.z) * (anchor.z - p.z));
                if (pr->n < 2 || d > 0.6f) {
                    for (int i = 11; i > 0; --i) pr->pts[i] = pr->pts[i - 1];
                    pr->n = std::min<uint32_t>(pr->n + 1, 12);
                }
                pr->pts[0] = {p.x, p.y, p.z, now};
                pr->seen = now;
            }
        }
    } catch (...) {}
    for (size_t i = 0; i < gProj.size();) { // gone (hit something / despawned) or stuck: keep 1.5 s for the fade
        if (now - gProj[i].seen > 1500) { gProj.erase(gProj.begin() + long(i)); hit.erase(hit.begin() + long(i)); }
        else { if (!hit[i]) gProj[i].a = nullptr; ++i; }
    }
    for (size_t i = 0; i < 16; ++i) {
        auto& o = gFx.proj[i];
        if (i >= gProj.size()) { o.kind = 0; o.n = 0; continue; }
        auto const& pr = gProj[i];
        o.kind = pr.kind, o.n = pr.n, o.lastMs = pr.seen;
        std::memcpy(o.col, pr.col, 12);
        for (uint32_t j = 0; j < pr.n; ++j) o.pts[j][0] = pr.pts[j].x, o.pts[j][1] = pr.pts[j].y, o.pts[j][2] = pr.pts[j].z, o.pts[j][3] = float(now - pr.pts[j].t) / 1000.0f;
    }
}

// move an actor on this client only (its render position): the server never hears of it
void moveLocal(Actor* a, float x, float y, float z) {
    if (auto sv = a->getEntityContext().tryGetComponent<StateVectorComponent>()) {
        sv->mPos.get()     = Vec3{x, y, z};
        sv->mPosPrev.get() = Vec3{x, y, z};
    }
}

// ---- hits: the server shows a hurt animation on someone (ActorEvent 2) -> impact light on them (kind 8)
struct PendingHit { uint64_t rid; int64_t at; };
std::vector<PendingHit> gHits;
int64_t gLastClickMs = -100000;
uint32_t gMineEvIdx = 0; int64_t gMineEvAt = -100000;   // your last hit's impact light (a late real crit upgrades it)   // your last attack click (left mouse): only a hit right after one is yours
void resolveHits(LocalPlayer& lp, int64_t now) {
    if (gHits.empty()) return;
    std::vector<PendingHit> hits;
    hits.swap(gHits);
    auto const me = lp.getPosition();
    float const yaw = lp.getRotation().y * 3.14159265f / 180.0f, pitch = lp.getRotation().x * 3.14159265f / 180.0f;
    float const fx = -std::sin(yaw) * std::cos(pitch), fy = -std::sin(pitch), fz = std::cos(yaw) * std::cos(pitch);
    // a critical hit (falling, off the ground) or a mace hit: World FX draws its impact frame only for these
    bool heavy = false;
    try {
        // (2026-11-24: the falling-hit guess flashed impact frames on Hive, where those hits are not crits) the
        // game's own crit only - it can also come just after this (onRealCrit upgrades the light then)
        heavy = now - bedrock_forge::impact::lastCritMs() < 700;
        std::string nm = lp.getSelectedItem().getName();
        std::transform(nm.begin(), nm.end(), nm.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
        heavy = heavy || nm.find("mace") != std::string::npos;
    } catch (...) {}
    try {
        for (Actor* a : lp.getLevel().getRuntimeActorList()) {
            if (!a) continue;
            uint64_t id = 0;
            try { id = uint64_t(a->getRuntimeID().rawID); } catch (...) { continue; }
            for (auto const& h : hits) {
                if (h.rid != id || now - h.at > 500) continue;
                auto const f = a->getFeetPos();
                if (std::hypot(f.x - me.x, f.z - me.z) > 64.0) break;
                int dye = -1;
                try { dye = dyeOfTag(a->getNameTag()); } catch (...) {}
                // yours: right in front of you, within reach
                float const dx = f.x - me.x, dy = f.y + 1.0f - me.y, dz = f.z - me.z;
                float const dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                // (seen in game: a mob burning in the sun in front of you counted as your hit - and as a mace hit while
                //  you held one. Yours = you clicked within 0.4 s.)
                bool const mine = a != static_cast<Actor*>(&lp) && now - gLastClickMs < 400 && dist < 5.0f && (dx * fx + dy * fy + dz * fz) / std::max(dist, 0.01f) > 0.75f;
                bool const self = a == static_cast<Actor*>(&lp);
                auto& e = gFx.events[gFx.nEvents % 256];
                e.x = int32_t(std::floor(f.x)), e.y = int32_t(std::floor(f.y)), e.z = int32_t(std::floor(f.z));
                e.kind = 8, e.atMs = now;
                int const d = dye >= 0 ? dye : 0;
                e.col[0] = kDye[d][0], e.col[1] = kDye[d][1], e.col[2] = kDye[d][2];
                if (mine) note("your hit{} on '{}'", heavy ? " (crit / mace: impact frame)" : "", [&] { try { return a->getTypeName(); } catch (...) { return std::string(); } }());
                e.col[3] = self ? 2.0f : (mine ? (heavy ? 1.25f : 1.0f) : 0.0f);   // 2 you were hit, 1 your hit (1.25 crit / mace), 0 someone else's
                if (mine) gMineEvIdx = gFx.nEvents, gMineEvAt = now;
                e.seed = uint32_t(now) * 2654435761u;
                e.floorDy = uint32_t(std::lround((std::fmod(lp.getRotation().y + 720.0f, 360.0f)) * 10.0f)); // your view yaw x10
                ++gFx.nEvents;
                break;
            }
        }
    } catch (...) {}
}

void resetMatch(double const* pos) {
    note("new match at {:.0f} {:.0f} {:.0f} (had {} beds, {} broken)", pos[0], pos[1], pos[2], gBeds.size(), gBroken);
    gBeds.clear();
    gBroken = 0;
    gFx.streak = 0;
    gIsMap  = false;
    gSpawnBed = false;
    gResetMs = nowMs();
    gTarget = gPhase = 0;
    rosterReset();
    gScanI  = 0;
    gScanPaused = false;
    gCensus.clear(), gCensusDone = false;
    gFx.nEvents = 0;
    gTracks.clear(); gGone.clear(); gKills.clear();
    clearSkins();
    gAnchor[0] = pos[0], gAnchor[1] = pos[1], gAnchor[2] = pos[2];
    gAnchored = true;
}

void scan(BlockSource& bs, double const* pos) { // walk a box around the player a slice at a time, note every bed (and its dye)
    if (gScanPaused) return;
    int const sx = 2 * kScanR + 1, sy = kScanDown + kScanUp + 1;
    long const total = long(sx) * sx * sy;
    if (gScanI == 0) std::memcpy(gScanC, pos, sizeof gScanC);
    int const ax = int(std::floor(gScanC[0])), ay = int(std::floor(gScanC[1])), az = int(std::floor(gScanC[2]));
    for (int n = 0; n < kPerFrame; ++n) {
        long i = gScanI;
        gScanI = int((gScanI + 1) % total);
        int const y = ay - kScanDown + int(i % sy);
        long r = i / sy;
        int const x = ax - kScanR + int(r % sx), z = az - kScanR + int(r / sx);
        if (y < -64 || y > 319) continue;
        BlockPos const bp{x, y, z};
        Block const&   b = bs.getBlock(bp);
        std::string const& tn = b.getTypeName();
        if (!gCensusDone && !b.isAir()) { // a block anyone can see: one side open to air
            static constexpr int kN[6][3]{{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
            for (auto const& d : kN)
                if (bs.getBlock(BlockPos{x + d[0], y + d[1], z + d[2]}).isAir()) { ++gCensus[tn]; break; }
        }
        if (gScanI == 0 && !gCensusDone && !gCensus.empty()) { // a full pass: write this map's palette once
            gCensusDone = true;
            std::vector<std::pair<std::string, uint32_t>> v(gCensus.begin(), gCensus.end());
            std::sort(v.begin(), v.end(), [](auto const& a, auto const& b) { return a.second > b.second; });
            try {
                auto dir = ll::mod::NativeMod::current()->getModDir() / "logs" / "census";
                std::error_code ec;
                std::filesystem::create_directories(dir, ec);
                std::ofstream o(dir / std::format("census_{}_{}_{}.txt", int(gScanC[0]), int(gScanC[2]), nowMs() / 1000), std::ios::binary);
                o << std::format("# exposed blocks within {} blocks of {:.0f} {:.0f} {:.0f}; map={} beds={}\n", kScanR, gScanC[0], gScanC[1], gScanC[2], gIsMap ? 1 : 0, gBeds.size());
                for (auto const& [n, c] : v) o << c << " " << n << "\n";
            } catch (...) {}
            note("census written ({} block types)", v.size());
        }
        if (tn.find("bed") != std::string::npos && tn != "minecraft:bedrock" &&
            std::find(gSeenNames.begin(), gSeenNames.end(), tn) == gSeenNames.end() && gSeenNames.size() < 64) {
            gSeenNames.push_back(tn);
            note("block name seen: {} at {} {} {}", tn, x, y, z);
        }
        if (!isBed(b)) continue;
        Bed* bed = bedNear(x, y, z);
        if (!bed) {
            if (gBeds.size() >= 16) continue;
            gBeds.push_back({x, y, z, 14, true, nowMs()});
            bed = &gBeds.back();
            note("bed at {} {} {}", x, y, z);
            bool const byAnchor = std::hypot(x + 0.5 - gAnchor[0], z + 0.5 - gAnchor[2]) < 24.0;
            bool const byYou    = nowMs() - gResetMs < 15000 && std::hypot(x + 0.5 - gScanC[0], z + 0.5 - gScanC[2]) < 24.0;
            if (!gSpawnBed && (byAnchor || byYou)) {
                gSpawnBed = true; // a map has beds on islands far apart; a lobby's decoration beds sit together
                note("a bed by the spawn");
            }
        }
        if (auto* ba = tn == "minecraft:bed" ? bs.getBlockEntity(bp) : nullptr) bed->dye = std::clamp(int(static_cast<BedBlockActor*>(ba)->mDyeColor), 0, 15), bed->dyeKnown = true;
        else if (tn != "minecraft:bed" && !bed->dyeKnown) {
            int d = dyeAround(bs, x, y, z);
            if (d >= 0) { bed->dye = d; bed->dyeKnown = true; note("bed at {} {} {}: team colour {} (from the blocks around it)", x, y, z, d); }
        }
        // a broken bed seen standing again: only a long time later (a new map reusing the spot); The Hive leaves the hitbox
        // a moment after the 'bed destroyed' line, which must not bring it back
        if (!bed->alive && nowMs() - bed->changed > 90000) { bed->alive = true, bed->changed = nowMs(); }
    }
}
} // namespace

namespace {
// [Cute World] who just got hit: your own hits (noteHit) and anyone whose health dropped - their face reacts for 0.7 s
struct HurtMark { uint64_t rid = 0; int64_t at = 0; float hp = -1.f; uint32_t salt = 0; };
HurtMark gHurt[32]{};
HurtMark* hurtSlot(uint64_t rid, bool make) {
    HurtMark* old = &gHurt[0];
    for (auto& h : gHurt) { if (h.rid == rid) return &h; if (h.at < old->at) old = &h; }
    if (!make) return nullptr;
    *old = HurtMark{rid, 0, -1.f, 0};
    return old;
}
}   // namespace
namespace bedrock_forge::client::matchfx {
void noteHit(uint64_t rid) { if (auto* h = hurtSlot(rid, true)) { h->at = nowMs(); ++h->salt; } }
}
namespace {
BfBlurActorsV1   gBlurActors[2]{};
std::atomic<int> gBlurActorsCur{0};
uint32_t         gBlurActorsFrame = 0;
} // namespace
extern "C" __declspec(dllexport) BfBlurActorsV1 const* BF_GetBlurActors() { return &gBlurActors[gBlurActorsCur.load(std::memory_order_acquire)]; }
namespace bedrock_forge::client::matchfx {
std::atomic<int64_t> gTickMs{0};   // the last client level tick (for the frame's interpolation alpha)
int64_t lastTickMs() { return gTickMs.load(std::memory_order_relaxed); }
float frameAlpha() { return std::clamp(float(nowMs() - gTickMs.load(std::memory_order_relaxed)) / 50.0f, 0.0f, 1.0f); }
void blurActorsFrame(LocalPlayer& lp, bool cuteOn, bool keepStill) {
    int const w = gBlurActorsCur.load(std::memory_order_relaxed) ^ 1;
    BfBlurActorsV1& o = gBlurActors[w];
    o.count = 0; o.size = sizeof o; o.version = 1; o.frame = ++gBlurActorsFrame;
    try {
        auto const me = static_cast<Actor&>(lp).getFeetPos();
        for (int pass = 0; pass < 2; ++pass)   // players first: they must never be the ones that do not fit
            for (Actor* a : lp.getLevel().getRuntimeActorList()) {
                if (!a || o.count >= 32) continue;
                bool const player = a->isPlayer();
                if (player != (pass == 0)) continue;
                float dx = 0, dy = 0, dz = 0;
                try { auto const d = a->getPosDelta(); dx = d.x; dy = d.y; dz = d.z; } catch (...) {}
                if (!player && !cuteOn && !keepStill && dx * dx + dy * dy + dz * dz < 0.004f * 0.004f) continue;   // (Radiance / Ripple / Bokeh want still mobs too)   // it stands still: part of the world, it blurs with it
                auto const& bb = a->getAABB();
                // (Fernando 2026-11-20: "cute faces glitching in match and flickering") the box is the TICK position -
                // up to a tick (50 ms: a sprint-strafe or a knockback, 0.3+ blocks) away from where the body is drawn, so
                // the face slid off the head and the front-face test failed and passed frame to frame. Drawn = where the
                // game interpolates it this frame: shift the box by (interpolated - tick position).
                float ix = 0.f, iy = 0.f, iz = 0.f;
                try {
                    float const al = std::clamp(float(nowMs() - gTickMs.load(std::memory_order_relaxed)) / 50.0f, 0.0f, 1.0f);
                    auto const ip = a->getInterpolatedPosition(al);
                    auto const tp = a->getPosition();
                    ix = ip.x - tp.x, iy = ip.y - tp.y, iz = ip.z - tp.z;
                    if (ix * ix + iy * iy + iz * iz > 4.0f) ix = iy = iz = 0.f;   // a teleport: trust the box
                } catch (...) {}
                float const cx = (bb.min.x + bb.max.x) * 0.5f + ix, cz = (bb.min.z + bb.max.z) * 0.5f + iz;
                if ((cx - me.x) * (cx - me.x) + (cz - me.z) * (cz - me.z) > 64.0f * 64.0f) continue;
                // room for arms, a held sword, a cape - and for the tick the client's position runs behind what is drawn
                float const lagH = std::min(std::hypot(dx, dz), 0.6f), lagV = std::min(std::fabs(dy), 0.6f);
                auto& e = o.a[o.count++];
                e.x = cx; e.z = cz; e.y = bb.min.y + iy - 0.1f - lagV;
                e.r = std::max(bb.max.x - bb.min.x, bb.max.z - bb.min.z) * 0.5f + (player ? 0.45f : 0.2f) + lagH;
                e.h = (bb.max.y - bb.min.y) + 0.45f + 2.0f * lagV;
                // [Cute World] where its face points (head yaw, radians) and its real box, so RF can paint anime eyes on it
                // (in game: the face slid down when looking up, and on a mob it sat on the side / back of the head - the body
                //  yaw is not where the head looks) head yaw + pitch, packed: yaw (rad, -pi..pi) + 10 * (pitch deg + 90)
                try {
                    float yawD = a->getInterpolatedHeadRot(1.0f), pitchD = a->getRotation().x;
                    float yr = std::remainder(yawD, 360.0f) * 3.14159265f / 180.0f;
                    e.pad[0] = yr + 10.0f * std::round(std::clamp(pitchD, -90.0f, 90.0f) + 90.0f);
                    e.pad[1] = 1.0f;
                } catch (...) { e.pad[1] = 0.0f; }
                e.pad[2] = (bb.max.y - bb.min.y) + (player ? 1000.0f : 0.0f);   // real height (+1000: a player)
                if (cuteOn && e.pad[1] > 0.5f) {   // which face (one of 12, stays theirs) + a reaction while just hurt (1 startled, 2 shy, 3 mad)
                    uint64_t rid = 0;
                    try { rid = uint64_t(a->getRuntimeID().rawID); } catch (...) {}
                    uint64_t hsh = rid * 0x9E3779B97F4A7C15ull;
                    int const face = int((hsh >> 33) % 22ull);   // their own face (of 22)
                    HurtMark* hm = hurtSlot(rid, true);
                    try {
                        float const hp = float(a->getHealth());
                        if (hm->hp >= 0.f && hp < hm->hp - 0.01f) { hm->at = nowMs(); ++hm->salt; }
                        hm->hp = hp;
                    } catch (...) {}
                    // in a fight (hit in the last 8 s): a combat face (of 12), a new random one every hit; the first 0.45 s shake
                    int combat = 0, fresh = 0;
                    if (hm->at > 0 && nowMs() - hm->at < 8000) {
                        combat = 1 + int(((hsh >> 11) ^ (uint64_t(hm->salt) * 0x9E3779B97F4A7C15ull)) % 12ull);
                        fresh = nowMs() - hm->at < 450 ? 1 : 0;
                    }
                    e.pad[1] = 1.0f + float(face) + 100.0f * float(combat) + 10000.0f * float(fresh);
                }
            }
    } catch (...) { o.count = 0; }
    gBlurActorsCur.store(w, std::memory_order_release);
}
} // namespace bedrock_forge::client::matchfx
extern "C" __declspec(dllexport) BfMatchFxV1 const* BF_GetMatchFx() {
    std::lock_guard l(gMutex);
    gFx.size = sizeof gFx, gFx.version = 8;
    gFx.active = nowMs() - gHudMs.load() < 250 ? 1u : 0u;
    gFx.nowMs  = nowMs();
    return &gFx;
}
extern "C" __declspec(dllexport) void BF_MatchFxConsumer(int on) {
    gConsumerMs   = (on & 1) ? nowMs() : 0; // bit 1: living sky (BF moves the time of day)
    gBedsWantedMs = (on & 2) ? nowMs() : 0; // bit 2: RF draws cosmetic beds (BF hides the server's bed models)
}
extern "C" __declspec(dllexport) void BF_MatchFxPreview(float phase) { gPreview = phase; }

namespace bedrock_forge::client::matchfx {

void install() {
    gSubs.on<ll::event::BlockChangedEvent>([](ll::event::BlockChangedEvent& ev) { try { onChange(ev); } catch (...) {} });
    gSubs.on<ll::event::ClientJoinLevelEvent>([](ll::event::ClientJoinLevelEvent&) { gNewLevel = true; });
    gSubs.on<ll::event::ClientLevelTickEvent>([](ll::event::ClientLevelTickEvent&) { gTickMs.store(nowMs(), std::memory_order_relaxed); });
}
void uninstall() { gSubs.clear(); }

void frame(IClientInstance& client, LocalPlayer* lp) {
    if (!lp) return;
    int64_t const now  = nowMs();
    int64_t const last = gHudMs.exchange(now);
    float const   dt   = last ? std::clamp(float(now - last) / 1000.0f, 0.0f, 0.1f) : 0.0f;
    auto const&   p    = lp->getPosition();
    double const  pos[3]{p.x, p.y, p.z};
    {   // look helper (only with config/lookkeys.txt present): numpad 4/6/8/2 or the arrow keys turn the view, for looking around a map
        //  when no mouse is at hand. Off for players: nothing reads the numpad unless that file is there.
        static int64_t checkedAt = 0; static bool on = false;
        if (now - checkedAt > 5000) {
            checkedAt = now;
            std::error_code ec;
            on = std::filesystem::exists(ll::mod::NativeMod::current()->getModDir() / "config" / "lookkeys.txt", ec);
        }
        if (on && dt > 0.0f) {
            auto const down = [](int a, int b) { return ((GetAsyncKeyState(a) & 0x8000) || (GetAsyncKeyState(b) & 0x8000)) ? 1.0f : 0.0f; };
            float const yawV = down(0x66, 0x27) - down(0x64, 0x25);   // numpad 6 / right arrow, numpad 4 / left arrow
            float const pitV = down(0x62, 0x28) - down(0x68, 0x26);   // numpad 2 / down arrow, numpad 8 / up arrow
            if (yawV != 0.0f || pitV != 0.0f) {
                auto& r = const_cast<Vec2&>(lp->getRotation());
                r.y = std::fmod(r.y + yawV * 90.0f * dt + 540.0f, 360.0f) - 180.0f;
                r.x = std::clamp(r.x + pitV * 60.0f * dt, -89.0f, 89.0f);
            }
        }
    }
    std::lock_guard l(gMutex);
    // a new match / world: a big sideways jump (Hive sends you to a new map) or a long time out of the world
    // or a teleport (> 30 blocks in one frame) to somewhere with none of this match's beds nearby (a respawn on the
    // same map keeps the match; a server moving you to the next map / the lobby starts a new one)
    static double lastPos[3]{};
    double const  jump = std::sqrt((pos[0] - lastPos[0]) * (pos[0] - lastPos[0]) + (pos[1] - lastPos[1]) * (pos[1] - lastPos[1]) +
                                   (pos[2] - lastPos[2]) * (pos[2] - lastPos[2]));
    bool newPlace = false;
    if (last && now - last < 20000 && jump > 30.0) { // (a loading screen in between is still a teleport)
        newPlace = true;
        if (gIsMap)
            for (auto const& b : gBeds)
                if (std::hypot(b.x - pos[0], b.z - pos[2]) < 160.0) { newPlace = false; break; }
    }
    lastPos[0] = pos[0], lastPos[1] = pos[1], lastPos[2] = pos[2];
    gMe[0] = float(pos[0]), gMe[1] = float(pos[1]) - 1.62f, gMe[2] = float(pos[2]);
    // the server re-sent the world (a respawn / spectating on the same map, or a new world - The Hive's hub, lobby and
    // maps share coordinates, so distance can't tell): 3 s later, are this match's standing beds still there?
    static int64_t verifyAt = 0;
    static std::vector<BlockPos> verifyBeds; // the standing beds as they were before the re-send
    if (gNewLevel.exchange(false)) {
        if (!gIsMap) newPlace = true;
        else {
            verifyAt = now + 3000;
            verifyBeds.clear();
            for (auto const& b : gBeds)
                if (b.alive) verifyBeds.push_back(BlockPos{b.x, b.y, b.z});
            gScanPaused = true; // don't mix another world's beds (the hub's) into this match while we look
        }
    }
    if (verifyAt && now >= verifyAt) {
        verifyAt = 0;
        gScanPaused = false;
        int known = 0, still = 0;
        BlockSource& bs = lp->getDimensionBlockSource();
        for (auto const& b : verifyBeds) { ++known; still += isBed(bs.getBlock(b)) ? 1 : 0; }
        if (known == 0 || still == 0) newPlace = true;
        note("world re-sent: {} of {} standing beds still there -> {}", still, known, newPlace ? "new match" : "same match");
    }
    // a long time away from the HUD (a death screen, a menu) is only a new match when you came back somewhere else
    // every 3 s: the standing beds near you must still be beds. All of them gone without a break = you are somewhere
    // else (Hive moves you between hub, lobby and maps on the same coordinates, not always with a world change);
    // one gone while others stand = it broke without a block update we saw
    static int64_t lastCheck = 0;
    if (gIsMap && !newPlace && now - lastCheck > 3000) {
        lastCheck = now;
        BlockSource& bs = lp->getDimensionBlockSource();
        int checked = 0, missing = 0;
        std::vector<Bed*> gone;
        for (auto& b : gBeds) {
            if (!b.alive || std::hypot(b.x + 0.5 - pos[0], b.z + 0.5 - pos[2]) > 48.0) continue;
            ++checked;
            if (!isBed(bs.getBlock(BlockPos{b.x, b.y, b.z}))) { ++missing; gone.push_back(&b); }
        }
        if (checked >= 1 && missing == checked && (checked >= 2 || !gSpawnBed || gBroken == 0)) {
            newPlace = true;
            note("none of the {} standing beds near you are there any more -> new place", checked);
        } else
            for (Bed* b : gone) { b->alive = false, b->changed = now, ++gBroken; note("bed at {} {} {} gone (no block update seen)", b->x, b->y, b->z); }
    }
    if (last && now - last > 20000 && !newPlace) {
        if (!gIsMap) newPlace = true;
        else {
            verifyAt = now + 3000;
            verifyBeds.clear();
            for (auto const& b : gBeds)
                if (b.alive) verifyBeds.push_back(BlockPos{b.x, b.y, b.z});
            gScanPaused = true;
        }
    }
    if (newPlace && rosterSameMatch(*lp)) { newPlace = false; note("a big jump, but the same players are here: same match (spectating)"); }
    if (!gAnchored || newPlace || (std::hypot(pos[0] - gAnchor[0], pos[2] - gAnchor[2]) > 1500.0 && !gLms)) resetMatch(pos);
    rosterPoll(*lp, now);
    scan(lp->getDimensionBlockSource(), pos);
    if (gIsMap) {
        // the server's bed models: an entity standing on each bed (The Hive draws its bed as an entity over an invisible
        // hitbox block). Track where it stands; while RF draws a cosmetic bed, hide it on this screen only (the block,
        // the hitbox and the server are untouched)
        static std::vector<std::string> seenTypes;
        bool const hide = now - gBedsWantedMs.load() < 600;
        try {
            for (Actor* a : lp->getLevel().getRuntimeActorList()) {
                if (!a || a->isPlayer()) continue;
                auto p2 = a->getPosition();
                {   // generators: The Hive's 'hivebed:generator' entities; a fresh item appearing on one is a drop -> kind 10
                    //  (World FX lights the generator for a moment: something everyone sees happen, nothing hidden)
                    static std::vector<std::array<float, 3>> gens;
                    static std::vector<uint64_t> seenItems;
                    static int64_t genReset = 0;
                    if (gResetMs != genReset) { genReset = gResetMs; gens.clear(); seenItems.clear(); }
                    std::string tk;
                    try { tk = a->getTypeName(); } catch (...) {}
                    if (tk == "hivebed:generator") {
                        bool known = false;
                        for (auto const& g : gens) known |= std::abs(g[0] - p2.x) < 0.6f && std::abs(g[2] - p2.z) < 0.6f && std::abs(g[1] - p2.y) < 1.5f;
                        if (!known && gens.size() < 48) gens.push_back({p2.x, p2.y, p2.z});
                    } else if (tk == "minecraft:item") {
                        uint64_t rid = 0;
                        try { rid = uint64_t(a->getRuntimeID().rawID); } catch (...) {}
                        if (rid && std::find(seenItems.begin(), seenItems.end(), rid) == seenItems.end()) {
                            if (seenItems.size() > 4096) seenItems.erase(seenItems.begin(), seenItems.begin() + 2048);
                            seenItems.push_back(rid);
                            for (auto const& g : gens) {
                                if (std::abs(g[0] - p2.x) > 1.6f || std::abs(g[2] - p2.z) > 1.6f || std::abs(g[1] - p2.y) > 3.0f) continue;
                                auto& e = gFx.events[gFx.nEvents % 256];
                                e.x = int32_t(std::floor(g[0])), e.y = int32_t(std::floor(g[1])), e.z = int32_t(std::floor(g[2]));
                                e.kind = 10, e.atMs = now;
                                e.col[0] = g[0] - std::floor(g[0]), e.col[1] = g[1] - std::floor(g[1]), e.col[2] = g[2] - std::floor(g[2]), e.col[3] = 1.0f;
                                e.seed = uint32_t(rid), e.floorDy = 0;
                                ++gFx.nEvents;
                                break;
                            }
                        }
                    }
                }
                {   // census: every kind of entity on this map, once (finding The Hive's generators)
                    static std::vector<std::string> allTypes;
                    std::string t0;
                    try { t0 = a->getTypeName(); } catch (...) {}
                    if (allTypes.size() < 96 && std::find(allTypes.begin(), allTypes.end(), t0) == allTypes.end()) {
                        allTypes.push_back(t0);
                        note("entity kind: '{}' at {:.1f} {:.1f} {:.1f}", t0, p2.x, p2.y, p2.z);
                    }
                }
                bool const parked = p2.y < -400.0f;             // ours: moved out of sight (below), its real spot is kept
                for (auto& b : gBeds) {
                    if (parked) { // a model we moved: find its bed by x/z
                        if (std::abs(p2.x - b.vis[0]) > 0.01f || std::abs(p2.z - b.vis[2]) > 0.01f) continue;
                        if (!hide || !b.alive) { moveLocal(a, b.vis[0], b.vis[1], b.vis[2]); } // give it back
                        else b.visMs = now;
                        continue;
                    }
                    if (std::abs(p2.x - (b.x + 0.5)) > 2.0 || std::abs(p2.z - (b.z + 0.5)) > 2.0 || std::abs(p2.y - b.y) > 2.5) continue;
                    std::string t;
                    try { t = a->getTypeName(); } catch (...) {}
                    if (std::find(seenTypes.begin(), seenTypes.end(), t) == seenTypes.end()) {
                        seenTypes.push_back(t);
                        auto const r = a->getRotation();
                        note("actor on a bed: '{}' at {:.2f} {:.2f} {:.2f} rot {:.1f} {:.1f} (bed {} {} {})", t, p2.x, p2.y, p2.z, r.x, r.y, b.x, b.y, b.z);
                    }
                    if (t.find("bed") == std::string::npos) continue; // only the bed model (not a generator, a hologram)
                    b.vis[0] = p2.x, b.vis[1] = p2.y, b.vis[2] = p2.z, b.yaw = a->getRotation().y, b.visMs = now;
                    // hide it on this screen: move the model out of sight (client side only - the server never hears of
                    // it, the bed's hitbox block is where it always was)
                    if (hide && b.alive) moveLocal(a, p2.x, -500.0f, p2.z);
                }
            }
        } catch (...) {}
        trackPlayers(*lp, now);
        // threat: the bed's defence is being broken (blocks right around it going down) - something everyone could see
        // happen, not where players are (that would be an unfair wallhack)
        for (auto& b : gBeds) {
            float const want = b.alive && b.hitMs && now - b.hitMs < 6000 ? 1.0f : 0.0f;
            b.threat += (want - b.threat) * std::min(1.0f, dt * (want > b.threat ? 6.0f : 1.5f));
        }
    }
    {   // F9: a test bridge - 14 placements along the ground in front of you, one every 150 ms (the fuse, without a mouse)
        static bool    down9 = false;
        static int     left = 0;
        static int64_t nextAt = 0;
        static int     bx = 0, by = 0, bz = 0, sx = 0, sz = 0;
        bool const k9 = (GetAsyncKeyState(0x78) & 0x8000) != 0; // VK_F9
        if (k9 && !down9) {
            float const yaw = lp->getRotation().y * 3.14159265f / 180.0f;
            float const fx = -std::sin(yaw), fz = std::cos(yaw);
            if (std::abs(fx) > std::abs(fz)) sx = fx > 0 ? 1 : -1, sz = 0; else sx = 0, sz = fz > 0 ? 1 : -1;
            bx = int(std::floor(pos[0])) + sx * 2, by = int(std::floor(pos[1] - 1.62)) - 1, bz = int(std::floor(pos[2])) + sz * 2;
            {   // the ground under the start (you may be flying)
                BlockSource& bs = lp->getDimensionBlockSource();
                for (int d = 0; d < 40 && bs.getBlock(BlockPos{bx, by, bz}).isAir(); ++d) --by;
            }
            left = 14, nextAt = now;
        }
        down9 = k9;
        if (left > 0 && now >= nextAt) {
            auto& e = gFx.events[gFx.nEvents % 256];
            e.x = bx, e.y = by, e.z = bz, e.kind = 2, e.atMs = now;
            e.col[0] = kDye[11][0], e.col[1] = kDye[11][1], e.col[2] = kDye[11][2], e.col[3] = 1;
            e.seed = uint32_t(now), e.floorDy = 0;
            ++gFx.nEvents;
            bx += sx, bz += sz, --left, nextAt = now + 150;
        }
    }
    grabSkin(*lp, "\x01me", true); // your own skin (any world: test kills wear it)
    {   // F8: test the match moments in turn - kill, final kill, respawn, victory (to see them without a fight)
        static bool down = false;
        static int  step = 0;
        bool const k = (GetAsyncKeyState(0x77) & 0x8000) != 0; // VK_F8
        if (k && !down) {
            float const yaw = lp->getRotation().y * 3.14159265f / 180.0f;
            float const ahead[3] = {float(pos[0]) - std::sin(yaw) * 5.0f, float(pos[1]) - 1.62f, float(pos[2]) + std::cos(yaw) * 5.0f};
            float const here[3]  = {float(pos[0]), float(pos[1]) - 1.62f, float(pos[2])};
            switch (step++ % 4) {
            case 0: pushKill(Gone{"test" + std::to_string(step), {ahead[0], ahead[1], ahead[2]}, 3, now, false}, false); break;
            case 1: pushKill(Gone{"test" + std::to_string(step), {ahead[0], ahead[1], ahead[2]}, 14, now, false}, true); break;
            case 2: pushFx(here, 5, 5); break;
            default: pushFx(here, 6, 4); break;
            }
        }
        down = k;
    }
    {   // the fireworks show has a sound: the programme RF draws (Renderer Foundation shaders/fireworks.hlsli) - each
        // pair of shells whistles up and bursts, the finale is a barrage, the last crowns go together, then the glitter
        static int64_t showOf = 0, playedTo = -1;
        if (gShowAt != showOf) { showOf = gShowAt; playedTo = -1; }
        if (showOf && now - showOf < 16000) {
            int64_t const t = now - showOf;
            auto cue = [&](int64_t at, char const* name, float vol, float pitch) {
                if (at > playedTo && at <= t) client.playUI(name, vol, pitch);
            };
            static int const kTier[12] = {0, 1, 1, 2, 0, 2, 1, 0, 1, 2, 0, 2};
            for (int pr = 0; pr < 12; ++pr) {
                int64_t const t0 = 600 + pr * 560;
                cue(t0, "firework.launch", 0.28f, 0.92f + 0.05f * float(pr % 3));
                cue(t0 + 560, kTier[pr] == 2 ? "firework.large_blast" : "firework.blast", kTier[pr] == 2 ? 0.62f : 0.48f, 0.94f + 0.04f * float(pr % 4));
                cue(t0 + 625, kTier[pr] == 2 ? "firework.large_blast" : "firework.blast", 0.34f, 1.02f + 0.03f * float(pr % 3));
                if (kTier[pr] == 2) cue(t0 + 1500, "firework.twinkle", 0.40f, 1.0f);
            }
            for (int i = 0; i < 23; ++i)
                cue(7900 + i * 150, i % 3 == 0 ? "firework.large_blast" : "firework.blast", 0.42f + 0.03f * float(i % 5), 0.84f + 0.035f * float(i % 7));
            cue(11500, "firework.large_blast", 0.80f, 0.80f);
            cue(11560, "firework.large_blast", 0.70f, 0.92f);
            cue(11650, "firework.large_blast", 0.70f, 0.70f);
            cue(12400, "firework.twinkle", 0.60f, 1.00f);
            cue(13300, "firework.twinkle", 0.42f, 0.90f);
            playedTo = t;
        }
    }
    {   // you: health (only to see a death, which ends the kill run). The low-health heartbeat was removed (not liked).
        float hp = 0.0f, hpMax = 0.0f;
        try { hp = float(lp->getHealth()); hpMax = float(lp->getMaxHealth()); } catch (...) {}
        static float lastHp = -1.0f;
        if (lastHp > 0.0f && hp <= 0.0f) gFx.streak = 0;             // died: the run is over
        lastHp = hp;
        gFx.hp = hp, gFx.hpMax = hpMax;
    }
    {   // your steps (kind 9): a faint ring where your foot lands - only walking / running on the ground, not sneaking and
        // not looking down (bridging: nothing flashes under you), at most one every 0.38 s
        static int64_t lastStep = 0;
        try {
            Vec3 const pd = lp->getPosDelta();
            float const sp = std::sqrt(pd.x * pd.x + pd.z * pd.z) * 20.0f;   // blocks a second
            if (lp->isOnGround() && !lp->isSneaking() && sp > 2.5f && lp->getRotation().x < 35.0f && now - lastStep > 380) {
                lastStep = now;
                auto& e = gFx.events[gFx.nEvents % 256];
                e.x = int32_t(std::floor(pos[0])), e.y = int32_t(std::floor(pos[1] - 1.62 - 0.05)), e.z = int32_t(std::floor(pos[2]));
                e.kind = 9, e.atMs = now;
                e.col[0] = float(pos[0] - std::floor(pos[0])), e.col[1] = 0.0f, e.col[2] = float(pos[2] - std::floor(pos[2])), e.col[3] = sp;
                e.seed = uint32_t(now), e.floorDy = 0;
                ++gFx.nEvents;
            }
        } catch (...) {}
    }
    {
        static bool wasDown = false;
        bool const down = (GetAsyncKeyState(0x01) & 0x8000) != 0;
        if (down && !wasDown) gLastClickMs = now;
        wasDown = down;
    }
    trackProjectiles(*lp, now); // (any world: arrows look the same in single player)
    resolveHits(*lp, now);
    retarget();
    // the light leaves slowly: ~20 s golden -> dusk, ~25 s dusk -> night. Novak Glass much slower (Fernando: the
    // glass city must not flash into its night; it sinks into the dark, building after building lighting up):
    // ~75 s to dusk, ~100 s to night
    static bool    novak = false;
    static int64_t novakAt = 0;
    if (now - novakAt > 2000) { novakAt = now; novak = shaderpacks::activePack() == "NovakGlass"; }
    // (Cloud Sea, Nov 15: 20 s / 25 s was a sunset on fast-forward. Its evening now has a real twilight - afterglow,
    //  blue hour, moonrise - and needs the time to be seen: ~60 s to sunset, ~90 s on to full night)
    float const up0 = novak ? 1.0f / 75.0f : 1.0f / 60.0f, up1 = novak ? 1.0f / 100.0f : 1.0f / 90.0f;
    float const rate = gTarget > gPhase ? (gPhase < 1.0f ? up0 : up1) : 1.0f / 3.0f;
    if (gPhase < gTarget) gPhase = std::min(gTarget, gPhase + rate * dt);
    else gPhase = std::max(gTarget, gPhase - rate * dt);
    gFx.phase = gPhase, gFx.phaseTarget = gTarget, gFx.bedsBroken = gBroken;
    if (!gIsMap && gSpawnBed) {
        for (size_t i = 0; i < gBeds.size() && !gIsMap; ++i)
            for (size_t j = i + 1; j < gBeds.size(); ++j)
                // two teams: beds far apart AND of two known, different colours (the Hive hub's decoration beds have no team
                // blocks around them, a lobby's beds share one colour)
                if (gBeds[i].dyeKnown && gBeds[j].dyeKnown && gBeds[i].dye != gBeds[j].dye
                    && std::hypot(double(gBeds[i].x - gBeds[j].x), double(gBeds[i].z - gBeds[j].z)) >= 20.0) {
                    gIsMap = true;
                    note("beds of two teams on islands apart - this is a Bed Wars map");
                    break;
                }
    }
    uint32_t nt = 0;
    if (gIsMap)
        for (auto const& b : gBeds) {
            if (!b.dyeKnown || nt >= 16) continue; // a bed with no team colour is decoration, not a team
            auto& x = gFx.teamEx[nt];
            x.threat = b.threat, x.elim = b.elim ? 1u : 0u, x.elimMs = b.elimMs;
            x.mine = std::hypot(b.x + 0.5 - gAnchor[0], b.z + 0.5 - gAnchor[2]) < 30.0 ? 1u : 0u; // the bed by where you arrived
            x.hasVis = now - b.visMs < 1500 ? 1u : 0u;
            x.vis[0] = b.vis[0], x.vis[1] = b.vis[1], x.vis[2] = b.vis[2], x.yaw = b.yaw;
            auto& t = gFx.teams[nt++];
            t.pos[0] = b.x + 0.5f, t.pos[1] = b.y + 0.6f, t.pos[2] = b.z + 0.5f;
            std::memcpy(t.col, kDye[b.dye], sizeof t.col);
            t.alive = b.alive ? 1u : 0u, t.changedMs = b.changed;
        }
    gFx.nTeams = nt;
    ++gFx.frame;
    static int64_t lastNote = 0;
    if (now - lastNote > 10000) {
        lastNote = now;
        int alive = 0;
        for (auto& b : gBeds) alive += b.alive ? 1 : 0;
        note("status: at {:.0f} {:.0f} {:.0f}, map {}, beds {} ({} alive), broken {}, phase {:.2f} -> {:.0f}, events {}, roster {} ({} out or left, lms {})", pos[0], pos[1], pos[2],
             gIsMap, gBeds.size(), alive, gBroken, gPhase, gTarget, gFx.nEvents, gRoster.start(), gRoster.gone(), gLms);
    }
    // the game's own time of day follows: golden hour, sunset, moonlit night (vanilla: 0 noon, 0.25 sunset, 0.5 midnight)
    float const k = gPreview.load() >= 0.0f ? std::min(gPreview.load(), 2.0f) : gPhase;
    gFx.timeOfDay = k < 1.0f ? 0.205f + 0.065f * k : 0.27f + 0.08f * (k - 1.0f);
    // The blocks' daylight (the light map) does not ask for the time of day: it follows the level's clock. Measured in
    // Hive matches: with only getTimeOfDay answered, the sky followed the match and the blocks followed the server's
    // clock (Novak Glass lit its dusk colours in broad day). So the client's own copy of the clock is set too - only
    // on a client-side level (a server we joined): it is this player's picture, nothing is sent.
    // (only once you have been in the world a few seconds: a lobby load right after a /hub was bounced to the server
    //  list with the clock being set while the world was still arriving. No weather: it was never the cause.)
    static int64_t inWorldSince = 0;
    if (!last || now - last > 1000) inWorldSince = now;
    static int64_t lastGateNote = 0;
    if (now - lastGateNote > 10000) { lastGateNote = now; note("clock gate: consumer {} ms ago, in world {} ms", nowMs() - gConsumerMs.load(), now - inWorldSince); }
    if (nowMs() - gConsumerMs.load() <= 500 && now - inWorldSince > 5000) {
        auto& lv = lp->getLevel();
        if (lv.isClientSide()) {
            // the ticks the shaders' daylight scale was measured at (CloudSea/common.hlsli csPhaseFromDaylight):
            // 10920 golden hour, 12480 dusk, 14400 night
            int const tick = int(6000.0f + gFx.timeOfDay * 24000.0f) % 24000;
            // (restored: the flash every step that was blamed on this was the footstep ripples; set only after 5 s in
            //  the world - a lobby load was bounced while the clock was set mid-load)
            if (lv.getTime() != tick) lv.setTime(tick);
            static int64_t lastClockNote = 0;
            if (now - lastClockNote > 10000) { lastClockNote = now; note("clock: level {} (target {}), time of day {:.3f}", lv.getTime(), tick, gFx.timeOfDay); }
        }
    }
}

// the map's theme, from words in its name (Hive names its maps; anything unknown keeps the atmosphere's own look)
static void setMapTheme(std::string const& name) {
    struct Th { char const* words[8]; float r, g, b, k; };
    static Th const themes[] = {
        {{"snow", "ice", "frost", "winter", "arctic", "igloo", "frozen", "glacier"}, 0.72f, 0.88f, 1.00f, 0.45f},
        {{"desert", "sand", "egypt", "pyramid", "mesa", "canyon", "dune", "oasis"}, 1.00f, 0.74f, 0.42f, 0.45f},
        {{"jungle", "forest", "temple", "garden", "tree", "bamboo", "swamp", "woods"}, 0.62f, 1.00f, 0.66f, 0.38f},
        {{"nether", "lava", "hell", "volcano", "inferno", "magma", "fire", "dragon"}, 1.00f, 0.48f, 0.34f, 0.45f},
        {{"ocean", "coral", "beach", "reef", "atlantis", "pirate", "island", "lagoon"}, 0.48f, 0.90f, 1.00f, 0.40f},
        {{"mushroom", "candy", "sweet", "cake", "fairy", "dream", "toy", "party"}, 1.00f, 0.62f, 0.95f, 0.38f},
        {{"castle", "medieval", "kingdom", "village", "palace", "tower", "knight", "royal"}, 1.00f, 0.88f, 0.70f, 0.30f},
        {{"space", "moon", "galaxy", "alien", "mars", "planet", "star", "cosmic"}, 0.72f, 0.58f, 1.00f, 0.42f},
    };
    float r = 1, g = 1, b = 1, k = 0;
    for (auto const& t : themes)
        for (auto const* w : t.words)
            if (w && name.find(w) != std::string::npos) { r = t.r, g = t.g, b = t.b, k = t.k; goto found; }
found:
    gFx.mapTint[0] = r, gFx.mapTint[1] = g, gFx.mapTint[2] = b, gFx.mapTint[3] = k;
    std::snprintf(gFx.mapName, sizeof gFx.mapName, "%s", name.c_str());
    note("map: '{}' -> tint {:.2f} {:.2f} {:.2f} x {:.2f}", name, r, g, b, k);
}

void onText(std::string const& m) {
    std::string s;
    s.reserve(m.size());
    for (size_t i = 0; i < m.size(); ++i) {
        if (uint8_t(m[i]) == 0xC2 && i + 1 < m.size() && uint8_t(m[i + 1]) == 0xA7) { i += 2; continue; } // §x
        s += char(std::tolower(uint8_t(m[i])));
    }
    std::lock_guard l(gMutex);
    if (size_t w = s.find(" won with "); w != std::string::npos && s.find("vote") != std::string::npos) {   // Hive: "<map> won with N votes!"
        size_t a = s.find_last_of(">!:", w);                                                               // past any "» " prefix
        std::string name = s.substr(a == std::string::npos ? 0 : a + 1, w - (a == std::string::npos ? 0 : a + 1));
        while (!name.empty() && (name.front() == ' ' || uint8_t(name.front()) >= 0x80)) name.erase(name.begin());
        if (!name.empty() && name.size() < 40) setMapTheme(name);
    }
    if (s.find("destroy your own bed") != std::string::npos) { // the server refused: the bed you hit is still standing
        Bed* best = nullptr; double bd = 1e9;
        for (auto& b : gBeds)
            if (!b.alive) { double d = std::hypot(b.x - gMe[0], b.z - gMe[2]); if (d < bd) bd = d, best = &b; }
        revive(best, "the server said it's your own");
    }
    {   // a kill line (not a bed / team line)
        if (gIsMap) note("text: {}", s.substr(0, 120)); // (finding the server's kill lines)
        bool const killy = s.find("death.") != std::string::npos || s.find("kill") != std::string::npos || s.find("slain") != std::string::npos || s.find("died") != std::string::npos ||
                           s.find("fell") != std::string::npos || s.find("void") != std::string::npos ||
                           (s.find("eliminated") != std::string::npos && s.find("team") == std::string::npos);
        if (killy && s.find("bed") == std::string::npos && s.find("vote") == std::string::npos) {
            bool const youR = s.find("you were") != std::string::npos || s.find("you died") != std::string::npos || s.find("you fell") != std::string::npos;
            rosterKill(s, s.find("final") != std::string::npos, youR, gMyName);
            // your kill: you are the killer ("b was killed by you/me", "me eliminated b", "you killed b")
            if (!youR) {
                size_t const by = s.find(" by "), me = gMyName.size() >= 3 ? s.find(gMyName) : std::string::npos;
                bool const mine = (me != std::string::npos && (by != std::string::npos ? me > by : me < s.size() / 2)) ||
                                  s.find("you killed") != std::string::npos || s.find("you eliminated") != std::string::npos ||
                                  s.find("by you") != std::string::npos;
                if (mine) { gArmorEv[1] = nowMs(); note("your kill: {}", s.substr(0, 100)); }
            }
        }
        if (killy && s.find("bed") == std::string::npos && gIsMap) {
            bool const you = s.find("you were") != std::string::npos || s.find("you died") != std::string::npos || s.find("you fell") != std::string::npos;
            note("kill line: {}", s.substr(0, 160));
            KillLine kl{s, s.find("final") != std::string::npos, you, nowMs(), {}};
            std::vector<std::pair<size_t, Gone>> named;
            for (auto const& t : gTracks) {
                size_t at = t.name.size() >= 3 ? s.find(t.name) : std::string::npos;
                if (t.local && you) at = 0;
                if (at != std::string::npos) named.push_back({at, Gone{t.name, {t.pos[0], t.pos[1], t.pos[2]}, t.dye, kl.at, t.local}});
            }
            std::sort(named.begin(), named.end(), [](auto const& x, auto const& y) { return x.first < y.first; });
            for (auto& n : named) kl.cands.push_back(n.second);
            // the wording names the victim: "b was killed by a" first, "final kill! a eliminated b" / "a killed b" last.
            // Decide now (the HUD frames that run the matcher stop under the death / game-over screens)
            if (!kl.cands.empty()) {
                bool const passive = s.find(" by ") != std::string::npos;
                Gone v = passive ? kl.cands.front() : kl.cands.back();
                for (auto const& g : gGone) // they were already moved (respawn / spectator): where they stood before
                    if (g.name == v.name && g.local == v.local && kl.at - g.at < 2500) { v.pos[0] = g.pos[0], v.pos[1] = g.pos[1], v.pos[2] = g.pos[2]; }
                gKillMine = false;
                for (auto const& c : kl.cands) gKillMine |= c.local;
                pushKill(v, kl.fin);
                gKillMine = false;
                for (auto const& c : kl.cands) // you got the kill: a beat for you
                    if (c.local && !v.local) {
                        float const at[3] = {c.pos[0], c.pos[1], c.pos[2]};
                        pushFx(at, 7, myDye()); note("your kill");
                        ++gFx.streak, gFx.killMs = nowMs();
                        break;
                    }
            } else
                gKills.push_back(std::move(kl));
            if (gKills.size() > 16) gKills.erase(gKills.begin());
            matchKills(nowMs());
        }
    }
    bool const bedGone = s.find("bed") != std::string::npos && (s.find("destroy") != std::string::npos || s.find("broke") != std::string::npos);
    bool const teamOut = s.find("team") != std::string::npos && s.find("eliminated") != std::string::npos && s.find("final kill") == std::string::npos;
    if (teamOut) { // the team is out: its island goes dark (its bed may have broken long before)
        struct W2 { char const* w; int d[2]; };
        static W2 const kW[] = {{"red", {14, -1}}, {"blue", {11, 3}}, {"green", {13, 5}}, {"lime", {5, 13}}, {"yellow", {4, 1}},
                                {"aqua", {9, 3}}, {"cyan", {9, 3}}, {"white", {0, 8}}, {"pink", {6, 2}}, {"gray", {7, 8}},
                                {"grey", {7, 8}}, {"orange", {1, 4}}, {"magenta", {2, 10}}, {"purple", {10, 2}}, {"black", {15, 7}},
                                {"brown", {12, 1}}};
        W2 const* fw = nullptr; size_t at = std::string::npos;
        for (auto const& w : kW) { size_t k = s.find(w.w); if (k != std::string::npos && (at == std::string::npos || k < at)) at = k, fw = &w; }
        if (fw)
            for (int k = 0; k < 2; ++k) {
                bool any = false;
                for (auto& b : gBeds)
                    if (b.dyeKnown && b.dye == fw->d[k] && !b.elim) { b.elim = true, b.elimMs = nowMs(), any = true; note("team out: bed at {} {} {}", b.x, b.y, b.z); }
                if (any) break;
            }
    }
    if (bedGone && s.find("your bed") == std::string::npos) {   // a bed you broke: your name after "by" (or "you destroyed")
        size_t const by = s.find(" by "), me = gMyName.size() >= 3 ? s.find(gMyName) : std::string::npos;
        if ((by != std::string::npos && me != std::string::npos && me > by) || s.find("by you") != std::string::npos ||
            s.find("you destroyed") != std::string::npos || s.find("you broke") != std::string::npos) {
            gArmorEv[0] = nowMs();
            note("you broke a bed");
        }
    }
    if (bedGone || teamOut) {
        // which team? the server names its colour (The Hive: "BLUE BED DESTROYED", "Aqua Team has been eliminated!")
        struct W { char const* w; int d[2]; };
        static W const kWords[] = {{"red", {14, -1}}, {"blue", {11, 3}}, {"green", {13, 5}}, {"lime", {5, 13}}, {"yellow", {4, 1}},
                                   {"aqua", {9, 3}}, {"cyan", {9, 3}}, {"white", {0, 8}}, {"pink", {6, 2}}, {"gray", {7, 8}},
                                   {"grey", {7, 8}}, {"orange", {1, 4}}, {"magenta", {2, 10}}, {"purple", {10, 2}}, {"black", {15, 7}},
                                   {"brown", {12, 1}}};
        Bed* hit = nullptr;
        if (s.find("your bed") != std::string::npos) { // ours: the bed by where we arrived
            double best = 1e9;
            for (auto& b : gBeds)
                if (b.alive) {
                    double d = std::hypot(b.x + 0.5 - gAnchor[0], b.z + 0.5 - gAnchor[2]);
                    if (d < best) best = d, hit = &b;
                }
        }
        // the colour word that comes first (a player name after "by" may hold one too)
        W const* first = nullptr;
        size_t   at    = std::string::npos;
        for (auto const& w : kWords) {
            size_t k = s.find(w.w);
            if (k != std::string::npos && (at == std::string::npos || k < at)) at = k, first = &w;
        }
        // its bed: the first dye that any bed of this match has (alive or not); if that bed already went down (the block
        // update came first), this message is about it - nothing more to break
        if (!hit && first)
            for (int k = 0; k < 2 && !hit; ++k) {
                bool any = false;
                for (auto& b : gBeds)
                    if (b.dye == first->d[k]) {
                        any = true;
                        if (b.alive) { hit = &b; break; }
                    }
                if (any) break;
            }
        if (hit) {
            hit->alive = false, hit->changed = nowMs();
            ++gBroken;
            note("bed at {} {} {} broken (the server said: {})", hit->x, hit->y, hit->z, s.substr(0, 80));
        } else if (bedGone && gBroken == 0 && !first) gBroken = 1; // a bed we couldn't see went down
        gIsMap = true;
        retarget();
    }
    if (s.find("respawned") != std::string::npos && gIsMap) { // the server says you are back
        static int64_t lastRs = 0;
        if (nowMs() - lastRs > 3000) { lastRs = nowMs(); gLocalDeadAt = 0; pushFx(gMe, 5, myDye()); gArmorEv[2] = nowMs(); note("you respawned (server)"); }
    }
    if ((s.find("champion") != std::string::npos || s.find("victory") != std::string::npos || s.find(" won") != std::string::npos ||
         s.find(" wins") != std::string::npos) && s.find("vote") == std::string::npos && gIsMap) {
        static int64_t lastWin = 0;
        if (nowMs() - lastWin > 20000) {
            lastWin = nowMs();
            static char const* kN[16] = {"white", "orange", "magenta", "aqua", "yellow", "lime", "pink", "gray",
                                         "light gray", "cyan", "purple", "blue", "brown", "green", "red", "black"};
            int d = -1; size_t at = std::string::npos;
            for (int i = 0; i < 16; ++i) { size_t k = s.find(kN[i]); if (k != std::string::npos && k < at) at = k, d = i; }
            if (s.find("you") != std::string::npos && d < 0) d = myDye();
            float const p[3] = {float(gAnchor[0]), float(gAnchor[1]), float(gAnchor[2])};
            pushFx(p, 6, d);
            note("a team won (colour {}): {}", d, s.substr(0, 60));
        }
    }
    if (s.find("game over") != std::string::npos) { gRoster.over = true; note("game over (the server said so)"); }
    if (s.find("all beds") != std::string::npos || s.find("bed destruction") != std::string::npos ||
        s.find("sudden death") != std::string::npos)
        gTarget = 2;
}

void onRealCrit() {
    if (nowMs() - gMineEvAt > 600) return;
    auto& e = gFx.events[gMineEvIdx % 256];
    if (e.kind == 8 && e.col[3] > 0.9f && e.col[3] < 1.1f) e.col[3] = 1.25f;
}
void onActorEvent(uint64_t rid, int event) {
    if (event != 2 || !rid) return;   // 2 = hurt
    pvpcoach::noteHurt(rid);
    std::lock_guard l(gMutex);
    if (gHits.size() < 32) gHits.push_back({rid, nowMs()});
}

bool timeOverride(float& t) {
    if (nowMs() - gConsumerMs.load() > 500) return false;
    t = gFx.timeOfDay;
    return true;
}
int64_t armorEventMs(int kind) { return kind >= 0 && kind < 3 ? gArmorEv[kind].load() : 0; }
} // namespace bedrock_forge::client::matchfx
