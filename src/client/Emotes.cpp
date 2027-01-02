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

#include "mc/client/game/IClientInstance.h"
#include "mc/client/options/IOptionRegistry.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/deps/core/image/Image.h"
#include "mc/deps/core/string/HashedString.h"
#include "mc/util/MolangScriptArg.h"
#include "mc/util/MolangVariableMap.h"
#include "mc/util/ThreadOwner.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/actor/player/SerializedSkinImpl.h"
#include "mc/world/actor/player/SerializedSkinRef.h"
#include "mc/world/actor/player/SkinImage.h"

#include "bf/Events.h"
#include "bf/Hud.h"
#include "client/ForgeRender.h"
#include "figura/win/DynTex.h"
#include "client/Menu.h"
#include "client/Module.h"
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

std::mutex gSkinMutex;
Skin       gSkin;
std::vector<uint8_t> gSkinPixels;      // 128 x 128 RGBA, both layers, for the dancer's own texture
fs::path             gLogFile;

// what the pack's bf:emote_player wears: a 128 x 128 placeholder there, painted with your skin when an emote starts
// (seen in game 2027-01-01: on another client entity Texture.default is the file it names - Steve - not your skin)
char const* const kSkinTexture = "textures/entity/bf_emote_skin";
constexpr int     kSkinSide = 128;

std::atomic<int>  gWanted{-2};   // play() / stop() from the menu: -2 = nothing asked, -1 = stop, else an emote
std::atomic<bool> gActive{false};
std::atomic<int>  gPlaying{-1};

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
    bool         wide = false;
    std::string  ownId;          // your renderer before the emote: the game gives a player with a custom skin an id of its own
} gRun;
std::vector<HashedString> gNames; // 73 x 9 + v.bfe_wide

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
    static bool first = true;
    std::ofstream(gLogFile, first ? std::ios::trunc : std::ios::app) << line << "\n";
    first = false;
}

bool packReady() { // BF Cosmetics 0.2 or newer is switched on ("<name>_<version>")
    std::string const n = forgerender::packInStack("BF Cosmetics");
    auto const        u = n.rfind('_');
    int maj = 0, min = 0;
    if (n.empty() || u == std::string::npos || std::sscanf(n.c_str() + u + 1, "%d.%d", &maj, &min) != 2) return false;
    return maj > 0 || min >= 2;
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

void write(Actor& a, Pose const& pose, bool wide) { // every frame, all of them: a renderer switch empties the map
    auto&  map = a.mMolangVariables.get();
    size_t n   = 0;
    auto   put = [&](double v) { map.setMolangVariable(gNames[n++], MolangScriptArg(float(v))); };
    for (int i = 0; i < kSlices; ++i) {
        auto const b = toBone(pose[size_t(i)], whereIs(i).part);
        put(b.rot.x); put(b.rot.y); put(b.rot.z);
        put(b.pos.x); put(b.pos.y); put(b.pos.z);
        put(b.scale.x); put(b.scale.y); put(b.scale.z);
    }
    put(wide ? 1 : 0);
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

bool begin(IClientInstance& client, LocalPlayer& player, int e) {
    if (e < 0 || e >= int(gEntries.size()) || !gEntries[size_t(e)]->ready) return false;
    if (!packReady()) { notify("Emotes need the BF Cosmetics pack (0.2+)", false); return false; }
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
    {
        std::lock_guard l(gSkinMutex);
        if (gSkinPixels.size() == size_t(kSkinSide * kSkinSide * 4))
            note(std::format("skin on the dancer: {}", int(::bf::figura::win::dynTexUploadEx(client, kSkinTexture, kSkinSide, kSkinSide, gSkinPixels.data()))));
        else note("skin: not readable, the dancer wears the placeholder");
    }
    { std::lock_guard l(gSkinMutex); gRun.wide = gSkin.ok && !gSkin.slim; }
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

bool anyKey(std::initializer_list<int> keys) {
    for (int k : keys) if (w32::keyDown(k)) return true;
    return false;
}

void frame(IClientInstance& client) {
    auto* player = client.getLocalPlayer();
    auto* m      = mod();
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
    if (third) write(*player, gRun.now, gRun.wide);
    bool const was = onOurs(*player);
    setRenderer(*player, third);
    if (third && !was) write(*player, gRun.now, gRun.wide);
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

void grabSkin(IClientInstance& client) {
    try {
        auto* lp = client.getLocalPlayer();
        if (!lp) return;
        auto* up = static_cast<Player*>(lp)->mSkin.get();
        auto* sp = up ? up->mSkinImpl.get() : nullptr;
        if (!sp) return;
        mce::Image const& img = unwrap(sp->mObject.mSkinImage);
        uint32_t const w = img.mWidth, h = img.mHeight;
        auto const*    src = reinterpret_cast<uint8_t const*>(img.mImageBytes.data());
        int const      step = (w == 64 && (h == 64 || h == 32)) ? 1 : (w == 128 && h == 128) ? 2 : 0;
        if (!step || img.imageFormat != mce::ImageFormat::RGBA8Unorm || !src || img.mImageBytes.size() < size_t(w) * h * 4) return;
        auto at = [&](int x, int y) -> uint32_t {
            if (h == 32 && y >= 32) {   // a legacy skin has no left limbs: they wear the right ones
                if (y >= 48 && x >= 16 && x < 32) x -= 16, y -= 32;
                else if (y >= 48 && x >= 32 && x < 48) x += 8, y -= 32;
                else return 0;
            }
            uint32_t c;
            std::memcpy(&c, src + (size_t(y) * size_t(step) * w + size_t(x) * size_t(step)) * 4, 4);
            return c;
        };
        std::vector<uint8_t> full(size_t(kSkinSide * kSkinSide * 4));
        for (int y = 0; y < kSkinSide; ++y)
            for (int x = 0; x < kSkinSide; ++x) {
                uint32_t c;
                if (step == 2) std::memcpy(&c, src + (size_t(y) * w + size_t(x)) * 4, 4);
                else c = at(x / 2, y / 2);
                std::memcpy(full.data() + (size_t(y) * kSkinSide + size_t(x)) * 4, &c, 4);
            }
        Skin s;
        for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) s.px[size_t(y * 64 + x)] = at(x, y);
        s.slim = h == 64 * uint32_t(step) && (at(54, 20) >> 24) < 10 && (at(55, 31) >> 24) < 10;   // the classic tell: a 3 px arm leaves these empty
        // the second layer over the first: hat, jacket, sleeves, trousers
        static constexpr int k[6][6] = {{32, 0, 32, 16, 0, 0}, {16, 32, 24, 16, 16, 16}, {40, 32, 16, 16, 40, 16}, {0, 32, 16, 16, 0, 16}, {48, 48, 16, 16, 32, 48}, {0, 48, 16, 16, 16, 48}};
        if (h != 32)
            for (auto const& r : k)
                for (int y = 0; y < r[3]; ++y)
                    for (int x = 0; x < r[2]; ++x) {
                        uint32_t const c = at(r[0] + x, r[1] + y);
                        if ((c >> 24) > 127) s.px[size_t((r[5] + y) * 64 + r[4] + x)] = c;
                    }
        s.ok = true;
        std::lock_guard l(gSkinMutex);
        gSkin = s;
        gSkinPixels = std::move(full);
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
    static char const* const suf[9] = {"rx", "ry", "rz", "px", "py", "pz", "sx", "sy", "sz"};
    for (int i = 0; i < kSlices; ++i) for (auto* s : suf) gNames.emplace_back(std::format("variable.bfe{}{}", i, s));
    gNames.emplace_back("variable.bfe_wide");
    gLoader = new std::thread([dir] {
        for (auto& e : gEntries) {
            if (gQuit) return;
            try { if (e->clip.parse(readAll(dir / (e->info.id + ".bfemote")))) e->ready = true; } catch (...) {}
        }
    });
    gSubs.on<ll::event::AfterUIRenderEvent>([](ll::event::AfterUIRenderEvent& ev) {
        auto& client = ev.uiRenderContext().mClient;
        static int64_t last = 0;
        if (int64_t const t = nowMs(); t != last) {   // several screens draw in one frame: once is enough
            last = t;
            try { frame(client); } catch (...) {}
        }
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
}
} // namespace bedrock_forge::client::emotes
