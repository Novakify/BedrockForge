#include "core/HookSafe.h"
#include "client/ShaderPacks.h"
#include "client/AsyncFile.h"
#include <sstream>

#include <algorithm>
#include <atomic>
#include <cwctype>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <mutex>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "client/PostFx.h"

#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"

#include "client/ForgeRender.h"
#include "client/Module.h"
#include "core/Win32Input.h"

namespace bedrock_forge::client::shaderpacks {

namespace {
namespace fs = std::filesystem;

// What the file hooks redirect to. Swapped atomically so the menu can change it while the renderer opens files.
struct State {
    std::wstring packDir;  // active shaderpack folder ("" = none)
    std::wstring rpDir;    // cache of material.bin files taken from the active resource packs ("" = off)
};
std::atomic<std::shared_ptr<State const>> gState{std::make_shared<State const>()};
fs::path                gPacksDir, gCfg;
std::string             gActiveName;
std::atomic<int>        gRedirects{0}, gRpRedirects{0};
std::atomic<int>        gSeen[4]{}, gRedirected[4]{};
// first few redirected names, logged later from a safe place (never log inside a file hook)
std::mutex             gNamesMutex;
std::vector<std::wstring> gNames;
std::vector<std::wstring> gSeenPaths; // every material path that reached the hook (first 200)
std::vector<win32::files::HookSite> gSites;

bool endsWithI(std::wstring_view s, std::wstring_view suffix) {
    if (s.size() < suffix.size()) return false;
    for (size_t i = 0; i < suffix.size(); ++i)
        if (std::towlower(s[s.size() - suffix.size() + i]) != std::towlower(suffix[i])) return false;
    return true;
}
bool containsI(std::wstring_view s, std::wstring_view needle) {
    if (needle.empty()) return false;
    auto it = std::search(s.begin(), s.end(), needle.begin(), needle.end(),
                          [](wchar_t a, wchar_t b) { return std::towlower(a) == std::towlower(b); });
    return it != s.end();
}

bool tryCandidate(std::wstring const& cand, wchar_t* out, unsigned long outLen) {
    std::error_code ec;
    if (cand.size() + 1 >= outLen || !fs::is_regular_file(fs::path(cand), ec)) return false;
    std::copy(cand.begin(), cand.end(), out);
    out[cand.size()] = 0;
    return true;
}

std::atomic<bool> gYield{false}; // Renderer Foundation is loaded: it owns material redirection
// which atmosphere's block shader the game really has: the pack that served the last RenderChunk.material.bin open
// (0 Cloud Sea, 1 Novak Glass, 2 another pack / vanilla, -1 not seen yet). Renderer Foundation's sky follows it, so
// sky and blocks never show two atmospheres at once (the game takes new block shaders only when it loads a world).
std::atomic<int> gLoadedAtmos{-1};
std::atomic<int>  gRcLastAtmos{-1};   // the pack the game got at its latest RenderChunk.material.bin open (0 Cloud Sea, 1 Novak Glass, 2 other / vanilla)
std::atomic<long long> gRcLastAt{0};
std::atomic<long> gRcVanilla{0};
std::atomic<long> gRcOpens{0};   // RenderChunk.material.bin opens seen (when does the game really take block shaders?)
int atmosOf(std::string const& pack) { return pack == "NovakGlass" ? 1 : pack == "CloudSea" ? 0 : 2; }

bool redirect(int api, wchar_t const* path, wchar_t* out, unsigned long outLen) {
    if (gYield.load(std::memory_order_relaxed)) return false;
    std::wstring_view p(path);
    if (!endsWithI(p, L".material.bin")) return false;
    auto st = gState.load();
    if (st->packDir.empty() && st->rpDir.empty()) {
        if (endsWithI(p, L"RenderChunk.material.bin")) { ++gRcVanilla; gRcLastAtmos = 2; gRcLastAt = (long long)GetTickCount64(); }
        return false;
    }
    if (api >= 0 && api < 4) ++gSeen[api];
    {
        std::lock_guard lock(gNamesMutex);
        if (gSeenPaths.size() < 200) gSeenPaths.push_back(std::to_wstring(api) + L" " + std::wstring(p));
    }
    if (containsI(p, st->packDir) || containsI(p, st->rpDir)) return false; // already ours
    if (!containsI(p, L"renderer\\materials\\") && !containsI(p, L"renderer/materials/")) return false;
    auto slash = p.find_last_of(L"\\/");
    std::wstring name(slash == std::wstring_view::npos ? p : p.substr(slash + 1));
    // priority: active resource packs (ForgeRender pack shaders) > shaderpack folder > vanilla
    bool hit = false, fromRp = false;
    if (!st->rpDir.empty() && tryCandidate(st->rpDir + L"\\" + name, out, outLen)) hit = fromRp = true;
    if (!hit && !st->packDir.empty())
        hit = tryCandidate(st->packDir + L"\\renderer\\materials\\" + name, out, outLen)
           || tryCandidate(st->packDir + L"\\" + name, out, outLen);
    if (endsWithI(name, L"RenderChunk.material.bin")) {
        ++gRcOpens;
        // only an open the pack really served counts: a server's own resource pack asks for RenderChunk variants no
        // pack has, right after the ones it does (Hive hub, 2026-12-31: "latest open got vanilla, 1 s ago" under Cloud Sea blocks)
        if (hit) {
            gRcLastAtmos = containsI(st->packDir, L"NovakGlass") ? 1 : containsI(st->packDir, L"CloudSea") ? 0 : 2;
            gRcLastAt    = (long long)GetTickCount64();
        }
    }
    if (!hit) return false;
    ++gRedirects;
    if (fromRp) ++gRpRedirects;
    if (api >= 0 && api < 4) ++gRedirected[api];
    std::lock_guard lock(gNamesMutex);
    if (gNames.size() < 60) gNames.push_back((fromRp ? L"rp:" : L"") + name);
    return true;
}

void publish(std::wstring packDir, std::wstring rpDir) {
    gState.store(std::make_shared<State const>(State{std::move(packDir), std::move(rpDir)}));
}
} // namespace

std::vector<std::string> listPacks() {
    std::vector<std::string> found;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(gPacksDir, ec))
        if (e.is_directory()) found.push_back(e.path().filename().string());
    std::sort(found.begin(), found.end());
    return found;
}

std::string activePack() { return gActiveName; }
int         loadedAtmosphere() { return gLoadedAtmos.load(); }
void        leftWorld() {}
std::string noteWorldJoined() {
    // The blocks show the pack the game last OPENED, not the one picked now: a local world reopens its block shader on
    // every join, a server does it once when you connect and never between its lobbies and games (Hive, 2026-12-31:
    // Cloud Sea -> Novak Glass in the BedWars lobby, two worlds later still "latest open got CloudSea, 89 s ago" - glass
    // city sky over cloud blocks). Renderer Foundation's sky follows this value, so the two always match.
    // (With plain / vanilla blocks loaded - you connected with no look on - there is nothing to match: the sky is the
    //  look picked now. Hive, 2026-12-31: Living Skies -> Cloud Sea in the hub showed the glass city, the look from
    //  the session before, because "vanilla" told Renderer Foundation nothing.)
    int const rc = gRcLastAtmos.load();
    gLoadedAtmos = rc == 0 || rc == 1 ? rc : atmosOf(gActiveName);
    static char const* const nm[] = {"none yet", "CloudSea", "NovakGlass", "other / vanilla"};
    long long const ago = gRcLastAt.load() ? ((long long)GetTickCount64() - gRcLastAt.load()) / 1000 : -1;
    return gActiveName + " (block shader opens so far: " + std::to_string(gRcOpens.load()) + ", with no pack: " + std::to_string(gRcVanilla.load()) +
           "; the game's latest block shader open got " + nm[std::clamp(gRcLastAtmos.load() + 1, 0, 3)] + ", " + std::to_string(ago) + " s ago)";
}

// E-024: with Renderer Foundation loaded, BF stopped redirecting and RF's own loader served nothing (vanilla terrain on
// Fancy). BF's loader is the proven one, so it keeps serving; it only yields if config/yield_to_rf exists.
bool yieldToRendererFoundation() {
    static int decided = -1;
    if (decided < 0) {
        std::error_code ec;
        decided = GetModuleHandleW(L"RendererFoundation.dll") && fs::exists(gCfg.parent_path() / "yield_to_rf", ec) ? 1 : 0;
        gYield  = decided == 1;
    }
    return gYield;
}

std::filesystem::path configFile() { return gCfg; }

bool setActivePack(std::string const& name) {
    std::error_code ec;
    std::string use = name;
    if (use.empty() || use == "off" || !fs::is_directory(gPacksDir / use, ec)) use = "off";
    gActiveName = use;
    if (int const rc = gRcLastAtmos.load(); gLoadedAtmos.load() < 0 || (rc != 0 && rc != 1))
        gLoadedAtmos = atmosOf(use);   // the first pack (at startup) is the one the game loads; over vanilla blocks the sky is the look picked now
    std::ofstream{gCfg} << use << "\n";
    if (!gCfg.empty()) std::ofstream{gCfg.parent_path() / "shaderpack.running"} << use << "\n";
    auto st = gState.load();
    publish(use == "off" ? std::wstring{} : (gPacksDir / use).wstring(), st->rpDir);
    return use != "off";
}

void setResourcePackCache(fs::path const& dir) {
    auto st = gState.load();
    publish(st->packDir, dir.empty() ? std::wstring{} : dir.wstring());
}

void install(fs::path const& modDir) {
    auto& log = ll::mod::NativeMod::current()->getLogger();
    gPacksDir = modDir / "shaderpacks";
    gCfg      = modDir / "config" / "shaderpack.txt";
    std::error_code ec;
    fs::create_directories(gPacksDir, ec);
    fs::create_directories(gCfg.parent_path(), ec);
    std::string active = "Anime";
    if (std::ifstream in{gCfg}; in) std::getline(in, active);
    while (!active.empty() && (active.back() == '\r' || active.back() == ' ')) active.pop_back();
    // Crash guard: shaderpack.running exists while the game runs with a pack and is removed on a clean shutdown.
    // Still there at startup = the last run crashed with that pack -> fall back (config/shaderpack.fallback, else off).
    auto running = gCfg.parent_path() / "shaderpack.running";
    if (fs::exists(running, ec)) {
        std::string crashed;
        if (std::ifstream in{running}; in) std::getline(in, crashed);
        // Only a real crash counts: CrashLogger wrote a report into <game>/logs/crash after the marker was written.
        // (A force-closed / hung game also leaves the marker but no report - keep the pack then.)
        bool realCrash = false;
        {
            wchar_t exe[MAX_PATH]{};
            GetModuleFileNameW(nullptr, exe, MAX_PATH);
            auto since = fs::last_write_time(running, ec);
            for (auto& e : fs::directory_iterator(fs::path(exe).parent_path() / "logs" / "crash", ec))
                if (e.is_regular_file(ec) && e.last_write_time(ec) > since) realCrash = true;
        }
        if (!realCrash) {
            log.info("[BF] shaderpacks: last run ended without a clean shutdown but no crash report -> keeping '{}'", active);
            fs::remove(gCfg.parent_path() / "shaderpack.crashstreak", ec);
        }
        // One crash is not proof: the game also crashes on its own (a shutdown fail-fast seen 2026-11-10/11 with the
        // pack on AND off - same stack). Only the second crash in a row with the same pack falls back.
        int streak = 0;
        if (realCrash && !crashed.empty() && crashed == active && active != "off") {
            if (std::ifstream in{gCfg.parent_path() / "shaderpack.crashstreak"}; in) in >> streak;
            ++streak;
            std::ofstream{gCfg.parent_path() / "shaderpack.crashstreak"} << streak << "\n";
            if (streak < 2) log.warn("[BF] shaderpacks: the last run crashed while '{}' was active - keeping it (a second crash in a row turns it off)", active);
        }
        if (realCrash && streak >= 2 && !crashed.empty() && crashed == active && active != "off") {
            std::string fb = "off";
            if (std::ifstream in{gCfg.parent_path() / "shaderpack.fallback"}; in) std::getline(in, fb);
            while (!fb.empty() && (fb.back() == '\r' || fb.back() == ' ')) fb.pop_back();
            if (fb == active) fb = "off";
            log.warn("[BF] shaderpacks: the last run crashed while '{}' was active -> using '{}' (see logs/crash)", active, fb);
            std::ofstream{gCfg.parent_path() / "shaderpack.crashed"} << active << "\n";
            active = fb;
        }
    }
    bool on = setActivePack(active);
    std::ofstream{running} << gActiveName << "\n";
    log.info("[BF] shaderpacks: {} found, active = '{}'", listPacks().size(), gActiveName);
    postfx::load(gPacksDir, gActiveName);
    if (!on && active != "off") log.warn("[BF] shaderpack '{}' not found in {}", active, gPacksDir.string());

    // Hooks go in even with no pack active: ForgeRender can switch packs and enable resource-pack shaders later.
    win32::files::setRedirect(&redirect);
    win32::files::HookSite sites[6];
    int n = win32::files::hookSites(sites, 6);
    for (int i = 0; i < n; ++i) {
        bf::HookHold hookHold;   // core/HookSafe.h
        int rc = ll::memory::hook(sites[i].target, sites[i].detour, sites[i].original, ll::memory::HookPriority::Normal);
        log.info("[BF] shaderpacks: hooked {} (rc {})", sites[i].name, rc);
        if (rc == 0) gSites.push_back(sites[i]);
    }
}

void writeReport() {
    static char const* api[4] = {"CreateFileW", "CreateFile2", "NtCreateFile", "NtOpenFile"};
    std::lock_guard lock(gNamesMutex);
    std::ostringstream out; // [BF] built here, written off the game thread (asyncfile)
    for (int i = 0; i < 4; ++i) out << api[i] << ": saw " << gSeen[i].load() << " material opens, redirected " << gRedirected[i].load() << "\n";
    auto st = gState.load();
    out << "active shaderpack: " << gActiveName << "\nresource-pack shaders: " << (st->rpDir.empty() ? "off" : fs::path(st->rpDir).string())
        << " (" << gRpRedirects.load() << " opens served)\nloaded from pack:";
    for (auto& n : gNames) out << " " << fs::path(n).string();
    out << "\n";
    forgerender::writeReport(out);
    out << "all material opens (api path):\n";
    for (auto& n : gSeenPaths) out << "  " << fs::path(n).string() << "\n";
    asyncfile::write(ll::mod::NativeMod::current()->getModDir() / "logs" / "shaderpacks.txt", out.str());
}

void reportOnce() {
    static bool done = false;
    if (done) return;
    done = true;
    auto& log = ll::mod::NativeMod::current()->getLogger();
    log.info("[BF] shaderpacks: {} materials redirected", gRedirects.load());
    writeReport(); // the game log is buffered and lost if the process is killed
}

void uninstall() {
    std::error_code ec;
    fs::remove(gCfg.parent_path() / "shaderpack.running", ec); // clean shutdown
    fs::remove(gCfg.parent_path() / "shaderpack.crashstreak", ec);
    win32::files::setRedirect(nullptr);
    for (auto& s : gSites) ll::memory::unhook(s.target, s.detour);
    gSites.clear();
    if (int n = gRedirects.load()) ll::mod::NativeMod::current()->getLogger().info("[BF] shaderpacks: {} materials were loaded from the pack", n);
}

} // namespace bedrock_forge::client::shaderpacks

extern "C" __declspec(dllexport) int BF_LoadedAtmosphere() { return bedrock_forge::client::shaderpacks::loadedAtmosphere(); }
