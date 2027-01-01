// Renderer Foundation - LyricsFlow port: live sky preview pass (see SkyPass.h). Original code for Renderer Foundation.
// STAGED, NOT RUN IN GAME YET: compile-verified by CI only. Same D3D12 patterns as LyricsPass (root constants + SRV
// table per ring slot, premultiplied blend, PSO per back-buffer format, WIC decode on a worker thread).
#include "Dred.h"
#include "SpatialCamera.h"
#include "Panorama.h"
#include "D3D12Api.h"
#include "SkyPass.h"

#include <sstream>
#include <cstddef>
#include <deque>
#include <map>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <imgui.h>

#include "BfLyrics.h"
#include "LLShim.h"
#include "LyricsCamera.h"
#include "Cinematic.h"
#include <unordered_map>
#include <fstream>
#include <iterator>

#include "SkyMaterialScan.h"
#include "Overlay.h"
#include <filesystem>
#include "UiCapture.h"
#include "GlassArmor.h"
#include "DeathSounds.h"
#include "DeathClipData.h"
#include "WorldFx.h"
#include "PostFx.h"

#include "Lab.h"
#if __has_include("SkyShaders.h")
#include "SkyShaders.h"
#endif
#if __has_include("WorldFxShaders.h")
#include "WorldFxShaders.h"
#define RF_HAVE_WORLDFX_SHADERS 1
#else
#define RF_HAVE_WORLDFX_SHADERS 0
#endif
#include <memory>

namespace rf::sky {
void applySkyMode(int mode);   // [Sky] Bedrock Forge's Sky module: whose sky owns the screen (defined below)
namespace {
std::atomic<int>  gBlockResPin{-1};  // config/blockres.txt (A/B): -1 = the block draws follow "look_res"
std::atomic<int>  gVrsOk{-1};        // the device shades at a coarse rate per draw (variable rate shading tier 1+)
std::atomic<int>  gWorldSky{0};      // World FX standalone sky (0 off, 1 Cloud Sea), see the World FX section below
std::atomic<bool> gSkyShuffle{false}; // the current skymode came from the Sky module's Shuffle (sky only, never the blocks)
using Microsoft::WRL::ComPtr;

constexpr UINT kSlots    = 4;
constexpr UINT kMaxVerts = 4 * 6000;
constexpr UINT kTable    = 4; // t0 params, t1 sprites, t2 picture, t3 verts
constexpr UINT kVertOff  = 256; // bytes: params row at 0, vertices from here (multiple of 32)

struct Ui {
    bool  enabled    = false; // preview off until switched on in F6
    int   where      = 0;     // 0 corner window, 1 full screen
    float opacity    = 1.0f;
    float fovY       = 70.0f;
    bool  layers     = true;
    bool  replace    = true;  // stage 2: draw in place of Bedrock's sky
    bool  hideClouds = true;  // WorldSky hides vanilla clouds by default
    bool  vv         = true;  // Vibrant Visuals: replace the deferred sky too
    float vvGain     = 1.0f;  // Vibrant Visuals: brightness of our (sRGB -> linear) sky in the game's HDR target
    int   liveRate   = 2;     // Living Skies dome shading rate: 0 full, 1 = 2x1, 2 = 2x2 (Atmos.txt "livesky_rate")
    int   softRate   = -1;    // Ambience / Weather overlay shading rate: -1 by resolution, 0 full, 1 = 2x1, 2 = 2x2 (Atmos.txt "soft_rate")
    // [Sky] crossfade when the Sky module switches skies (Atmos.txt "sky_fade 1" turns it on).
    // OFF by default since the release audit (2026-12-29): the GPU was lost one second into a fade (Living Skies ->
    // Vanilla, device removed 0x887A0001, "sky fade: draw" the last thing in the crash report), and six earlier crash
    // reports end in the fade as well. A switch without the fade is one hard cut and has never been in a crash report.
    // The fade comes back on by default once it is rebuilt to draw from states it has seen in its own list.
    bool  skyFade    = false;
    int   lookRes    = 0;      // Cloud Sea / Novak Glass block pixels: 0 full, 1 = 2x1, 2 = 2x2 (Atmos.txt "look_res"; the Sky module's "Look resolution")
} gUi;
// [Sky] crossfade: 1 = keep the next frame (the old sky), 2 = kept -> switch now, 3 = the old sky fading out
std::atomic<int>     gFadeStage{0}, gFadePending{-1};
std::atomic<int64_t> gFadeAt{0};
constexpr float      kFadeMs = 1300.0f;
std::atomic<uint64_t> gPresentNo{0}, gVvClaimed{~0ull}; // Vibrant Visuals: one dome per frame
// World FX fallback bookkeeping, per depth clear of the world's depth buffer (not per Present: the game records a
// frame's lists out of step with Present, so counting clears per present number fired the fallback at the wrong clear -
// before the world was drawn - and the real pass was then skipped: the cloud sea vanished looking down / at high FPS)
std::atomic<bool> gSkySinceClear{false}, gFxSinceClear{false};
std::atomic_bool gActive{false};  // BF publishes an active sky (updated every Present)
std::atomic_bool gPictureOn{false}; // ... and it is "My picture"
std::atomic<bool> gBlurOnly{false};
// [Purxiy] Gold Ink puddles (Fernando 2026-11-19: "every hit adds a puddle that stays a while, different colours,
// stacking where you keep hitting - a trail of ink after a fight"). RF keeps its own list of puddles (the event ring
// is shared with jumps and swings and forgets them in a second or two): one per hit, up to 24, each with its seed.
struct InkPuddle { double x = 0, y = 0, z = 0; int64_t at = 0; float seed = 0, dx = 1, dz = 0; };
static InkPuddle gInk[24]; static int gInkNext = 0; static int64_t gInkSeen[48]{}; static int gInkSeenN = 0;
static bool inkAlive(int64_t nowMs, float life) { for (auto const& p : gInk) if (p.at > 0 && float(nowMs - p.at) < life * 1000.f) return true; return false; }  // no World FX sky, but motion blur is asked for: the pass runs for the blur alone (any sky: vanilla, LyricsForge)

// Haze + Mist (shaders/worldfx_atmos.hlsl): config/Atmos.txt, written by the Bedrock Forge client's Haze / Mist modules,
// read again about once a second. Any sky: with no World FX look the pass runs for them alone (like the motion blur).
struct AtmosSet {
    bool  haze = false, mist = false, hazeSpare = true, mistSpare = true;
    float hA[3]{1.0f, 0.62f, 0.74f}, hB[3]{1.0f, 0.78f, 0.70f}, hStrength = 0.45f, hHeight = 24.0f, hClear = 8.0f, hDrift = 1.0f, hGlow = 0.6f;
    float mC[3]{1.0f, 0.86f, 0.70f}, mDensity = 0.5f, mHeight = 10.0f, mClear = 6.0f, mDrift = 1.0f, mRays = 0.6f;
    bool  amb = false;   // Ambience: glowing particles drifting around you
    float aA[3]{1.0f, 0.70f, 0.55f}, aB[3]{0.80f, 0.60f, 1.0f}, aAmount = 1.0f, aSize = 1.0f, aGlow = 0.6f, aSpeed = 1.0f, aTwinkle = 0.5f, aRange = 24.0f;
    float aStyle = 0.0f, aDof = 1.0f, aReact = 1.0f, aDaylight = 0.5f;
    // hit / jump effects (events from Bedrock Forge)
    bool  jc = false, hs = false, rp = false, sw = false, rpRing = true, rpCrits = true;
    float jcC[3]{0.78f, 0.42f, 1.0f}, jcSize = 1.2f, jcDur = 1.1f, jcGlow = 0.6f;
    float hsA[3]{0.78f, 0.42f, 1.0f}, hsB[3]{0.95f, 0.92f, 1.0f}, hsSize = 1.0f, hsDur = 8.0f, hsGlow = 0.8f; float hsMode = 1.f;
    float rpC[3]{0.78f, 0.42f, 1.0f}, rpGlow = 0.8f, rpDur = 0.8f;
    float swC[3]{0.78f, 0.42f, 1.0f}, swSize = 1.0f, swGlow = 0.7f;
    bool  events() const { return jc || hs || rp || sw || pa; }
    // cosmetics (Purxiy trail / aura / halo)
    bool  trail = false, aura = false, halo = false, auraFp = false, haloFp = false;
    float trC[3]{0.78f, 0.42f, 1.0f}, trDur = 1.2f, trSize = 1.0f, trGlow = 0.6f, trStyle = 0.0f;
    float auC[3]{0.78f, 0.42f, 1.0f}, auSize = 1.0f, auSpeed = 1.0f, auGlow = 0.65f, auStyle = 0.0f;
    float haC[3]{0.95f, 0.85f, 1.0f}, haSize = 1.0f, haGlow = 0.7f, haHeight = 1.0f, haDesign = 0.0f;
    // [Purxiy wings / cape / block outline] (Bedrock Forge 2026-11-17)
    bool  wg = false, wgFp = false, cp = false, bo = false, boFace = true, boGlide = true;
    float wgC[3]{0.78f, 0.42f, 1.0f}, wgDesign = 0.0f, wgSize = 1.0f, wgGlow = 0.6f, wgFlap = 1.0f;
    float cpC[3]{0.78f, 0.42f, 1.0f}, cpC2[3]{0.95f, 0.92f, 1.0f}, cpDesign = 0.0f, cpGlow = 0.5f, cpSway = 1.0f;
    float boC[3]{0.78f, 0.42f, 1.0f}, boStyle = 0.0f, boW = 2.0f, boGlow = 0.6f, boFill = 0.12f;
    bool  cosmetics() const { return trail || aura || halo || wg || cp; }
    // Chroma / Radiance / Weather (Purxiy)
    bool  chroma = false, chLiving = true, rad = false, wx = false;
    float chTone[3]{0.80f, 0.74f, 0.92f}, chHint = 0.06f, chBrush = 6.0f, chMemory = 120.0f;
    float radC[3]{0.78f, 0.42f, 1.0f}, radWidth = 2.0f, radGlow = 0.6f, radFill = 0.2f, radSpeed = 1.0f;
    float wxMode = 0.0f, wxIntensity = 1.0f, wxWind = 0.45f, wxSize = 1.0f, wxRange = 24.0f, wxWet = 0.0f;
    int   wxWetLite = 0;       // puddles: 0 mirror image from a full frame copy (full pass), 1 no mirror image, 2 mirror image from the half-size picture (no frame copy)
    bool  wxLight = false; int64_t wxStrike = 0; float wxAz = 0.0f, wxNear = 0.5f;
    bool  bk = false, bkNear = true;
    float bkMode = 0.0f, bkDist = 24.0f, bkBand = 0.26f, bkBlur = 0.5f, bkHi = 0.6f, bkFringe = 0.45f;
    bool  cy = false, cySky = true, cu = false;   // [Purxiy] Cyberspace / Cute World
    float cyC[3]{0.2f, 0.9f, 1.0f}, cyReality = 0.85f, cyGlow = 1.0f, cyCircuits = 1.0f, cyScan = 6.0f;
    float cuC[3]{1.0f, 0.55f, 0.75f}, cuSoft = 0.7f, cuHearts = 1.0f, cuSparkle = 1.0f, cuPastel = 1.0f; bool cuEyes = true;
    bool  post() const { return chroma || rad || wx || bk || cy || cu; }
    bool  pa = false, paBreak = true;
    float paC[3]{0.78f, 0.42f, 1.0f}, paDur = 0.34f, paGlow = 0.6f;
    float tod = 0.0f;   // the game's time of day (0 noon), for the sun's glow and the rays
    bool  any() const { return (haze && hStrength > 0.0f) || (mist && mDensity > 0.0f) || (amb && aAmount > 0.0f) || events() || cosmetics() || post() || bo; }
};
// [Performance switches, 2026-12-29] config/WfxDev.txt (optional, read about once a second; for A/B measurements):
//   wx_free 0|1       the storm's light + its rain (and wet ground without the mirror) laid over the frame by the blend
//                     in one coarse draw, no frame copy (default 1; 0 = the full pass, as before)
//   skip_colour 0|1   no 4K colour copy on frames where no draw reads it (default 1)
//   skip_draws 0|1    measurement only: the copies are made but the rain / storm draws are left out
//   wet_lite -1|0|1|2 puddles: 0 the mirror image from a full copy of the frame (the full pass), 1 no mirror image,
//                     2 the mirror image from the half-size picture (one-draw storm); -1 = as the Weather module says (Atmos.txt wx_wetlite)
// (Tried and removed, 2026-12-30: reading the game's depth buffer in place instead of copying it. The game makes its
//  depth as a typed D24_UNORM_S8_UINT; a shader view of it loses the GPU device within three frames - and the copy
//  it would have saved measures 0.15 ms.)
//   fog_full 0|1      Mist / Haze always through the full pass (default 0: in the one coarse draw when they can be)
struct WfxDev { bool wxFree = true, skipColour = true, skipDraws = false, fogFull = false; int wetLite = -1; };
bool                  gCyTvAtPresent = false;   // Cyberspace's TV start-up is being drawn by the post pass this frame (render thread)
std::atomic<int>      gDevBits{1 | 2};      // 1 wxFree, 2 skipColour, 16 skipDraws, 32 fogFull
std::atomic<int>      gDevWetLite{-1};
std::mutex            gAtmosMutex;
AtmosSet              gAtmos;
std::atomic<bool>     gAtmosOn{false};
std::atomic<bool>     gStormLive{false};   // a thunderstorm is on, or still leaving (the pass keeps running until it has gone)
std::atomic<bool>     gOwnRain{false};     // the Weather module is on rain / snow / thunderstorm (the game's own rain is left out)
std::filesystem::path gAtmosFile;
// [File reads off the frame, 2026-12-30] pollAtmos ran on a frame thread and touched the disk there: once a second a
// stat of Atmos.txt and WfxDev.txt, twice a second one of Test.txt, and a read of Atmos.txt whenever Bedrock Forge had
// rewritten it - which in a thunderstorm is every strike. A storm soak showed a 55 - 115 ms frame every two or three
// minutes, always around a strike, that a no-effects run did not have. A small worker now does every file call and
// hands the text over; the frame thread only parses a string it already holds.
struct AtmosIo {
    std::mutex  mu;
    std::string atmos;   int atmosSerial = 0; bool atmosThere = false;
    std::string dev;     int devSerial = 0;   bool devThere = false;
    std::string test;    int testSerial = 0;
};
AtmosIo           gIo;
std::atomic<bool> gIoStarted{false};
std::string slurp(std::filesystem::path const& f) {
    std::ifstream in(f, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}
void atmosIoThread() {
    std::filesystem::file_time_type aT{}, dT{}; bool aHad = false, dHad = false;
    for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        if (gAtmosFile.empty()) continue;
        try {
            std::error_code ec;
            auto const dir = gAtmosFile.parent_path();
            auto const t = std::filesystem::last_write_time(gAtmosFile, ec);
            if (ec) { if (aHad) { aHad = false; std::lock_guard l(gIo.mu); gIo.atmosThere = false; ++gIo.atmosSerial; } }
            else if (!aHad || t != aT) {
                std::string text = slurp(gAtmosFile);
                if (text.empty()) continue;   // caught mid-write: next round
                aHad = true; aT = t;
                std::lock_guard l(gIo.mu); gIo.atmos = std::move(text); gIo.atmosThere = true; ++gIo.atmosSerial;
            }
            std::error_code dec;
            auto const df = dir / "WfxDev.txt";
            auto const dt = std::filesystem::last_write_time(df, dec);
            if (dec) { if (dHad) { dHad = false; std::lock_guard l(gIo.mu); gIo.devThere = false; ++gIo.devSerial; } }
            else if (!dHad || dt != dT) { dHad = true; dT = dt; std::string text = slurp(df); std::lock_guard l(gIo.mu); gIo.dev = std::move(text); gIo.devThere = true; ++gIo.devSerial; }
            auto const tf = dir / "Test.txt";
            if (std::filesystem::exists(tf, ec)) {
                std::string c;
                { std::ifstream in(tf); std::getline(in, c); }
                std::filesystem::remove(dir / "Test.done.txt", ec);
                std::filesystem::rename(tf, dir / "Test.done.txt", ec);
                while (!c.empty() && (c.back() == '\r' || c.back() == ' ')) c.pop_back();
                std::lock_guard l(gIo.mu); gIo.test = std::move(c); ++gIo.testSerial;
            }
        } catch (...) {}
    }
}
void pollAtmos() {
    if (gAtmosFile.empty()) return;
    if (!gIoStarted.exchange(true)) std::thread(atmosIoThread).detach();
    static int seenAtmos = 0, seenDev = 0, seenTest = 0;
    std::string atmosText, devText, testText; bool atmosThere = false, devThere = false, atmosNew = false, devNew = false, testNew = false;
    {
        std::unique_lock l(gIo.mu, std::try_to_lock);
        if (!l) return;   // the worker is handing something over: next frame
        if (gIo.atmosSerial != seenAtmos) { seenAtmos = gIo.atmosSerial; atmosNew = true; atmosThere = gIo.atmosThere; atmosText = gIo.atmos; }
        if (gIo.devSerial != seenDev) { seenDev = gIo.devSerial; devNew = true; devThere = gIo.devThere; devText = gIo.dev; }
        if (gIo.testSerial != seenTest) { seenTest = gIo.testSerial; testNew = true; testText = gIo.test; }
    }
    if (testNew) {   // [test] config/Test.txt: kill | impact | win | bed - run once (then renamed Test.done.txt): checks without the F6 panel
        std::string const& c = testText;
        if (c == "kill") testKill(); else if (c == "impact") testImpact(); else if (c == "win") testVictory(); else if (c == "bed") testBed();
        ll_shim::info("[RF] test: " + c);
    }
    if (devNew) {   // the performance switches (see WfxDev)
        if (!devThere) { gDevBits = 1 | 2; gDevWetLite = -1; ll_shim::info("[RF] WfxDev.txt gone: performance switches back to their defaults"); }
        else {
            WfxDev d; std::istringstream din(devText); std::string dk; int dv = 0;
            while (din >> dk >> dv) {
                if (dk == "wx_free") d.wxFree = dv != 0; else if (dk == "skip_colour") d.skipColour = dv != 0;
                else if (dk == "wet_lite") d.wetLite = std::clamp(dv, -1, 2);
                else if (dk == "skip_draws") d.skipDraws = dv != 0; else if (dk == "fog_full") d.fogFull = dv != 0;
            }
            gDevBits = (d.wxFree ? 1 : 0) | (d.skipColour ? 2 : 0) | (d.skipDraws ? 16 : 0) | (d.fogFull ? 32 : 0); gDevWetLite = d.wetLite;
            ll_shim::info("[RF] WfxDev.txt: wx_free " + std::to_string(d.wxFree) + ", skip_colour " + std::to_string(d.skipColour) + ", skip_draws " + std::to_string(d.skipDraws) + ", wet_lite " + std::to_string(d.wetLite) + ", fog_full " + std::to_string(d.fogFull));
        }
    }
    if (!atmosNew) return;
    if (!atmosThere) { gAtmosOn = false; return; }
    AtmosSet a;
    int skyMode = -1, shuffle = 0, clean = 0;
    std::istringstream in(atmosText);
    std::string   k;
    while (in >> k) {
        auto rd = [&](float& v) { in >> v; };
        auto rd3 = [&](float* v) { in >> v[0] >> v[1] >> v[2]; };
        if (k == "skymode") { int v = -1; in >> v; skyMode = v; }
        else if (k == "skyshuffle") in >> shuffle;   // the Sky module's Shuffle chose Cloud Sea / Novak Glass: sky only, blocks untouched
        else if (k == "clean") in >> clean;          // PvP Lab clean view
        else if (k == "livesky_rate") { int v = 2; in >> v; gUi.liveRate = std::clamp(v, 0, 2); }
        else if (k == "soft_rate") { int v = -1; in >> v; gUi.softRate = std::clamp(v, -1, 2); }
        else if (k == "sky_fade") { int v = 1; in >> v; gUi.skyFade = v != 0; }
        else if (k == "look_res") { int v = 0; in >> v; gUi.lookRes = std::clamp(v, 0, 2); }
        else if (k == "haze") { int v = 0; in >> v; a.haze = v != 0; }
        else if (k == "mist") { int v = 0; in >> v; a.mist = v != 0; }
        else if (k == "haze_a") rd3(a.hA); else if (k == "haze_b") rd3(a.hB);
        else if (k == "haze_strength") rd(a.hStrength); else if (k == "haze_height") rd(a.hHeight); else if (k == "haze_clear") rd(a.hClear);
        else if (k == "haze_drift") rd(a.hDrift); else if (k == "haze_glow") rd(a.hGlow);
        else if (k == "haze_creatures") { int v = 1; in >> v; a.hazeSpare = v != 0; }
        else if (k == "mist_color") rd3(a.mC);
        else if (k == "mist_density") rd(a.mDensity); else if (k == "mist_height") rd(a.mHeight); else if (k == "mist_clear") rd(a.mClear);
        else if (k == "mist_drift") rd(a.mDrift); else if (k == "mist_rays") rd(a.mRays);
        else if (k == "mist_creatures") { int v = 1; in >> v; a.mistSpare = v != 0; }
        else if (k == "tod") rd(a.tod);
        else if (k == "amb") { int v = 0; in >> v; a.amb = v != 0; }
        else if (k == "amb_a") rd3(a.aA); else if (k == "amb_b") rd3(a.aB);
        else if (k == "amb_amount") rd(a.aAmount); else if (k == "amb_size") rd(a.aSize); else if (k == "amb_glow") rd(a.aGlow);
        else if (k == "amb_speed") rd(a.aSpeed); else if (k == "amb_twinkle") rd(a.aTwinkle); else if (k == "amb_range") rd(a.aRange);
        else if (k == "amb_style") rd(a.aStyle); else if (k == "amb_dof") rd(a.aDof); else if (k == "amb_react") rd(a.aReact);
        else if (k == "amb_daylight") rd(a.aDaylight);
        else if (k == "jc") { int v = 0; in >> v; a.jc = v != 0; } else if (k == "jc_c") rd3(a.jcC);
        else if (k == "jc_size") rd(a.jcSize); else if (k == "jc_dur") rd(a.jcDur); else if (k == "jc_glow") rd(a.jcGlow);
        else if (k == "hs") { int v = 0; in >> v; a.hs = v != 0; } else if (k == "hs_a") rd3(a.hsA); else if (k == "hs_b") rd3(a.hsB);
        else if (k == "hs_mode") rd(a.hsMode); else if (k == "hs_size") rd(a.hsSize); else if (k == "hs_dur") rd(a.hsDur); else if (k == "hs_glow") rd(a.hsGlow);
        else if (k == "rp") { int v = 0; in >> v; a.rp = v != 0; } else if (k == "rp_c") rd3(a.rpC);
        else if (k == "rp_glow") rd(a.rpGlow); else if (k == "rp_dur") rd(a.rpDur);
        else if (k == "rp_crits") { int v = 1; in >> v; a.rpCrits = v != 0; } else if (k == "rp_ring") { int v = 1; in >> v; a.rpRing = v != 0; }
        else if (k == "sw") { int v = 0; in >> v; a.sw = v != 0; } else if (k == "sw_c") rd3(a.swC);
        else if (k == "sw_size") rd(a.swSize); else if (k == "sw_glow") rd(a.swGlow);
        else if (k == "trail") { int v = 0; in >> v; a.trail = v != 0; } else if (k == "trail_c") rd3(a.trC);
        else if (k == "trail_dur") rd(a.trDur); else if (k == "trail_size") rd(a.trSize); else if (k == "trail_glow") rd(a.trGlow); else if (k == "trail_style") rd(a.trStyle);
        else if (k == "aura") { int v = 0; in >> v; a.aura = v != 0; } else if (k == "aura_c") rd3(a.auC);
        else if (k == "aura_size") rd(a.auSize); else if (k == "aura_speed") rd(a.auSpeed); else if (k == "aura_glow") rd(a.auGlow); else if (k == "aura_style") rd(a.auStyle);
        else if (k == "aura_fp") { int v = 0; in >> v; a.auraFp = v != 0; }
        else if (k == "halo") { int v = 0; in >> v; a.halo = v != 0; } else if (k == "halo_c") rd3(a.haC);
        else if (k == "halo_size") rd(a.haSize); else if (k == "halo_glow") rd(a.haGlow); else if (k == "halo_height") rd(a.haHeight); else if (k == "halo_design") rd(a.haDesign);
        else if (k == "halo_fp") { int v = 0; in >> v; a.haloFp = v != 0; }
        else if (k == "chroma") { int v = 0; in >> v; a.chroma = v != 0; } else if (k == "ch_tone") rd3(a.chTone);
        else if (k == "ch_hint") rd(a.chHint); else if (k == "ch_brush") rd(a.chBrush); else if (k == "ch_memory") rd(a.chMemory);
        else if (k == "ch_living") { int v = 1; in >> v; a.chLiving = v != 0; }
        else if (k == "rad") { int v = 0; in >> v; a.rad = v != 0; } else if (k == "rad_c") rd3(a.radC);
        else if (k == "rad_width") rd(a.radWidth); else if (k == "rad_glow") rd(a.radGlow); else if (k == "rad_fill") rd(a.radFill); else if (k == "rad_speed") rd(a.radSpeed);
        else if (k == "bk") { int v = 0; in >> v; a.bk = v != 0; } else if (k == "bk_mode") rd(a.bkMode); else if (k == "bk_dist") rd(a.bkDist);
        else if (k == "bk_band") rd(a.bkBand); else if (k == "bk_blur") rd(a.bkBlur); else if (k == "bk_hi") rd(a.bkHi); else if (k == "bk_fringe") rd(a.bkFringe);
        else if (k == "bk_near") { int v = 1; in >> v; a.bkNear = v != 0; }
        else if (k == "pa") { int v = 0; in >> v; a.pa = v != 0; } else if (k == "pa_c") rd3(a.paC);
        else if (k == "pa_dur") rd(a.paDur); else if (k == "pa_glow") rd(a.paGlow); else if (k == "pa_break") { int v = 1; in >> v; a.paBreak = v != 0; }
        else if (k == "wx") { int v = 0; in >> v; a.wx = v != 0; } else if (k == "wx_mode") rd(a.wxMode);
        else if (k == "wx_intensity") rd(a.wxIntensity); else if (k == "wx_wind") rd(a.wxWind); else if (k == "wx_size") rd(a.wxSize); else if (k == "wx_range") rd(a.wxRange);
        else if (k == "wx_wet") rd(a.wxWet); else if (k == "wx_wetlite") { int v = 0; in >> v; a.wxWetLite = std::clamp(v, 0, 2); } else if (k == "wx_light") { int v = 0; in >> v; a.wxLight = v != 0; }
        else if (k == "wx_strike") { long long ms = 0; in >> ms >> a.wxAz >> a.wxNear; a.wxStrike = ms; }
        else if (k == "cy") { int v = 0; in >> v; a.cy = v != 0; } else if (k == "cy_c") rd3(a.cyC);
        else if (k == "cy_reality") rd(a.cyReality); else if (k == "cy_glow") rd(a.cyGlow); else if (k == "cy_circuits") rd(a.cyCircuits);
        else if (k == "cy_scan") rd(a.cyScan); else if (k == "cy_sky") { int v = 1; in >> v; a.cySky = v != 0; }
        else if (k == "cu") { int v = 0; in >> v; a.cu = v != 0; } else if (k == "cu_c") rd3(a.cuC);
        else if (k == "cu_soft") rd(a.cuSoft); else if (k == "cu_hearts") rd(a.cuHearts); else if (k == "cu_sparkle") rd(a.cuSparkle); else if (k == "cu_pastel") rd(a.cuPastel); else if (k == "cu_eyes") { int v = 1; in >> v; a.cuEyes = v != 0; }
        else if (k == "pano_capture") { int v = 0; in >> v; rf::pano::request(v); }
        else if (k == "freelook") { int key = 0, mode = 0; float dist = 4.0f; in >> key >> mode >> dist; rf::spatialcam::setFreelook(key, mode, dist); }
        else if (k == "wg") { int v = 0; in >> v; a.wg = v != 0; } else if (k == "wg_c") rd3(a.wgC);
        else if (k == "wg_design") rd(a.wgDesign); else if (k == "wg_size") rd(a.wgSize); else if (k == "wg_glow") rd(a.wgGlow); else if (k == "wg_flap") rd(a.wgFlap);
        else if (k == "wg_fp") { int v = 0; in >> v; a.wgFp = v != 0; }
        else if (k == "cp") { int v = 0; in >> v; a.cp = v != 0; } else if (k == "cp_c") rd3(a.cpC); else if (k == "cp_c2") rd3(a.cpC2);
        else if (k == "cp_design") rd(a.cpDesign); else if (k == "cp_glow") rd(a.cpGlow); else if (k == "cp_sway") rd(a.cpSway);
        else if (k == "bo") { int v = 0; in >> v; a.bo = v != 0; } else if (k == "bo_c") rd3(a.boC);
        else if (k == "bo_style") rd(a.boStyle); else if (k == "bo_w") rd(a.boW); else if (k == "bo_glow") rd(a.boGlow); else if (k == "bo_fill") rd(a.boFill);
        else if (k == "bo_face") { int v = 1; in >> v; a.boFace = v != 0; } else if (k == "bo_glide") { int v = 1; in >> v; a.boGlide = v != 0; }
        else { std::string skip; std::getline(in, skip); }
        if (!in) break;
    }
    a.hStrength = std::clamp(a.hStrength, 0.f, 1.f); a.hHeight = std::clamp(a.hHeight, 2.f, 96.f); a.hClear = std::clamp(a.hClear, 0.f, 48.f);
    a.aAmount = std::clamp(a.aAmount, 0.f, 2.f); a.aRange = std::clamp(a.aRange, 4.f, 48.f); a.aSize = std::clamp(a.aSize, 0.25f, 3.f);
    a.mDensity = std::clamp(a.mDensity, 0.f, 1.f); a.mHeight = std::clamp(a.mHeight, 2.f, 48.f); a.mClear = std::clamp(a.mClear, 0.f, 32.f);
    if (rf::lab::vvTest()) { a.haze = false; a.mist = false; skyMode = -1; }   // [Lab] VV test: no Haze / Mist tint, Sky module ignored
    gSkyShuffle = shuffle != 0;
    {   // [PvP Lab] clean view: no World FX sky / match FX / haze / mist while it is on; the sky you had comes back after
        static int skyBeforeClean = -1;
        bool const was = rf::lab::clean();
        if ((clean != 0) != was) {
            rf::lab::setClean(clean != 0);
            if (clean) { skyBeforeClean = gWorldSky.load(); gWorldSky = 0; rf::worldfx::setTargetsWanted(false); ll_shim::info("[RF] PvP Lab clean view: on"); }
            else { if (skyBeforeClean > 0) { gWorldSky = skyBeforeClean; rf::worldfx::setTargetsWanted(true); } ll_shim::info("[RF] PvP Lab clean view: off"); }
        }
        if (clean) { a.haze = false; a.mist = false; }
    }
    {
        std::lock_guard l(gAtmosMutex);
        gAtmos = a;
    }
    gAtmosOn = a.any();
    gOwnRain = a.wx && (a.wxMode < 1.5f || a.wxMode > 2.5f);
    static int lastSky = -1;   // applied only when it changes: Ctrl+F6 / F6 keep working between changes
    if (rf::lab::clean()) skyMode = -1;   // clean view: hold the sky; a change asked meanwhile is applied after (lastSky kept)
    if (skyMode >= 0 && skyMode != lastSky) {
        if (lastSky >= 0 && gUi.skyFade && gFadeStage.load() == 0) {   // keep a frame of the old sky first, then switch (fadeTick)
            gFadePending = skyMode;
            gFadeAt      = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
            gFadeStage   = 1;
            ll_shim::info("[RF] sky fade: switch to " + std::to_string(skyMode) + " asked - keeping a frame of the old sky first");
        } else {
            if (lastSky >= 0) ll_shim::info("[RF] sky fade: switch to " + std::to_string(skyMode) + " without a fade (" + (gUi.skyFade ? "a fade is still running" : "fade off") + ")");
            applySkyMode(skyMode);
        }
    }
    if (!rf::lab::clean()) lastSky = skyMode;   // (clean view holds the last sky asked, to put it back after)
}
void worldSkyPrepare(ID3D12Device* dev, ID3D12GraphicsCommandList* list);
bool matchFxLive();   // a kill / impact frame / fireworks / shards are playing (any sky): defined with matchFrame
// sky shaders learned from the game's own materials (learnGameMaterials / learnMaterialFile)
std::mutex                        gLearnMutex;
std::unordered_map<uint64_t, int> gLearned;            // pixel-shader hash -> Kind
int                               gLearnKind[7]{};     // learned shaders per Kind
int                               gLearnFiles = 0, gLearnMissing = 0, gLearnPack = 0;
std::atomic<long>                 gTagged[7]{};        // game pipelines tagged per Kind
std::atomic<long>                 gTaggedBuiltin{0};   // ... found only by the built-in 1.26.51 table

BF_CopySkyFrame_t bfCopy() {
    static BF_CopySkyFrame_t fn = nullptr;
    static int               delay = 0;
    if (fn || delay-- > 0) return fn;
    delay = 240;
    if (HMODULE m = GetModuleHandleW(L"BedrockForgeCore.dll"))
        fn = reinterpret_cast<BF_CopySkyFrame_t>(reinterpret_cast<void*>(GetProcAddress(m, "BF_CopySkyFrame")));
    return fn;
}

// ---------------------------------------------------------------- images (worker thread, WIC)
struct Decoded {
    UINT                 w = 0, h = 0;
    std::vector<uint8_t> rgba;
};
std::mutex       gDecMutex;
Decoded          gDecSprites, gDecPicture;
uint32_t         gDecodedGen = 0, gRequestedGen = 0, gUploadedGen = 0;
std::atomic_bool gDecoding{false};
std::string      gImgStatus = "none";

std::wstring wide(char const* s) {
    int          n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    std::wstring w(size_t(std::max(n, 1)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w.data(), n);
    w.resize(wcslen(w.c_str()));
    return w;
}

bool decode(std::wstring const& path, Decoded& out, UINT maxW) {
    if (path.empty()) return false;
    ComPtr<IWICImagingFactory> f;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return false;
    ComPtr<IWICBitmapDecoder> dec;
    if (FAILED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &dec))) return false;
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(dec->GetFrame(0, &frame))) return false;
    UINT w = 0, h = 0;
    frame->GetSize(&w, &h);
    ComPtr<IWICBitmapSource> src = frame;
    if (maxW && w > maxW) { // SkyImage: width clamped to 4096 (2:1)
        ComPtr<IWICBitmapScaler> sc;
        if (FAILED(f->CreateBitmapScaler(&sc)) || FAILED(sc->Initialize(frame.Get(), maxW, maxW / 2, WICBitmapInterpolationModeFant))) return false;
        src = sc;
    }
    ComPtr<IWICFormatConverter> conv;
    if (FAILED(f->CreateFormatConverter(&conv))) return false;
    if (FAILED(conv->Initialize(src.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return false;
    conv->GetSize(&out.w, &out.h);
    out.rgba.resize(size_t(out.w) * out.h * 4);
    return SUCCEEDED(conv->CopyPixels(nullptr, out.w * 4, UINT(out.rgba.size()), out.rgba.data()));
}

void startDecode(BfSkyFrameV1 const& h) {
    if (gDecoding.exchange(true)) return;
    std::wstring sp = wide(h.spritesFile), pic = wide(h.pictureFile);
    uint32_t     gen = h.imageGeneration;
    gRequestedGen    = gen;
    std::thread([sp, pic, gen] {
        HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        Decoded s, p;
        bool    okS = decode(sp, s, 0), okP = decode(pic, p, 4096);
        if (SUCCEEDED(co)) CoUninitialize();
        std::lock_guard l(gDecMutex);
        gDecSprites = std::move(s);
        gDecPicture = std::move(p);
        gDecodedGen = gen;
        gImgStatus  = std::string("sprites ") + (okS ? "ok" : "missing") + ", picture " + (pic.empty() ? "-" : okP ? "ok" : "failed");
        gDecoding   = false;
    }).detach();
}

// ---------------------------------------------------------------- D3D12 (overlay thread)
ComPtr<ID3D12Device>         gDevice;
ComPtr<ID3D12RootSignature>  gRoot;
ComPtr<ID3D12PipelineState>  gPsoDome, gPsoQuad;
DXGI_FORMAT                  gPsoFmt = DXGI_FORMAT_UNKNOWN;
ComPtr<ID3D12DescriptorHeap> gHeap;
UINT                         gInc = 0;
ComPtr<ID3D12Resource>       gBuf[kSlots];
uint8_t*                     gMap[kSlots]{};
ComPtr<ID3D12Resource>       gSprites, gPicture;
std::mutex                   gImgMutex; // gPicture is also read by stage 2 on the game's render threads
std::vector<ComPtr<ID3D12Resource>> gGrave;
uint32_t                     gSlotGen[kSlots] = {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu};
bool                         gBroken = false;
std::string                  gStatus = "off (F6 to preview)";
BfSkyFrameV1                 gHdr{};
std::vector<BfSkyVertV1>     gHost(kMaxVerts);
std::atomic<long>            gWeatherFrames{0}, gWeatherNoCam{0};
std::mutex                   gStage2Mutex;
std::string                  gStage2 = "waiting for a sky (pick one in the L panel)";
void setStage2(std::string v) { std::lock_guard l(gStage2Mutex); gStage2 = std::move(v); }
std::string stage2() { std::lock_guard l(gStage2Mutex); return gStage2; }

void fail(std::string const& what, HRESULT hr) {
    char b[16];
    snprintf(b, sizeof b, "%08X", uint32_t(hr));
    gStatus = "off: " + what + " failed (hr=0x" + b + ")";
    gBroken = true;
    ll_shim::error("[RF] sky pass " + gStatus);
}
D3D12_CPU_DESCRIPTOR_HANDLE cpu(UINT i) { auto h = gHeap->GetCPUDescriptorHandleForHeapStart(); h.ptr += SIZE_T(i) * gInc; return h; }
D3D12_GPU_DESCRIPTOR_HANDLE gpu(UINT i) { auto h = gHeap->GetGPUDescriptorHandleForHeapStart(); h.ptr += UINT64(i) * gInc; return h; }

void nullTex(D3D12_CPU_DESCRIPTOR_HANDLE h) {
    D3D12_SHADER_RESOURCE_VIEW_DESC s{};
    s.Format                  = DXGI_FORMAT_R8G8B8A8_UNORM;
    s.ViewDimension           = D3D12_SRV_DIMENSION_TEXTURE2D;
    s.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    s.Texture2D.MipLevels     = 1;
    gDevice->CreateShaderResourceView(nullptr, &s, h);
}
void texSrv(ID3D12Resource* r, D3D12_CPU_DESCRIPTOR_HANDLE h) {
    if (!r) { nullTex(h); return; }
    D3D12_SHADER_RESOURCE_VIEW_DESC s{};
    s.Format                  = DXGI_FORMAT_R8G8B8A8_UNORM;
    s.ViewDimension           = D3D12_SRV_DIMENSION_TEXTURE2D;
    s.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    s.Texture2D.MipLevels     = 1;
    gDevice->CreateShaderResourceView(r, &s, h);
}

bool createStatic(ID3D12Device* device) {
    gDevice = device;
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, kTable, 0, 0, 0};
    D3D12_ROOT_PARAMETER   params[2]{};
    params[0].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants        = {0, 0, 20};
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    params[1].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable  = {1, &range};
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_STATIC_SAMPLER_DESC smp[2]{};
    for (UINT i = 0; i < 2; ++i) {
        smp[i].Filter   = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        smp[i].AddressU = i == 1 ? D3D12_TEXTURE_ADDRESS_MODE_WRAP : D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        smp[i].AddressV = smp[i].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        smp[i].MaxLOD           = D3D12_FLOAT32_MAX;
        smp[i].ShaderRegister   = i;
        smp[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    D3D12_ROOT_SIGNATURE_DESC rs{2, params, 2, smp, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob>          blob, err;
    HRESULT                   hr = rf::d3d12api::SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err);
    if (FAILED(hr)) { fail("D3D12SerializeRootSignature", hr); return false; }
    if (FAILED(hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&gRoot)))) {
        fail("CreateRootSignature", hr);
        return false;
    }
    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kSlots * kTable, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    if (FAILED(hr = device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&gHeap)))) { fail("CreateDescriptorHeap", hr); return false; }
    gInc = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    D3D12_HEAP_PROPERTIES up{D3D12_HEAP_TYPE_UPLOAD};
    D3D12_RESOURCE_DESC   bd{};
    bd.Dimension        = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width            = kVertOff + UINT64(kMaxVerts) * sizeof(BfSkyVertV1);
    bd.Height           = 1;
    bd.DepthOrArraySize = 1;
    bd.MipLevels        = 1;
    bd.SampleDesc.Count = 1;
    bd.Layout           = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    for (UINT s = 0; s < kSlots; ++s) {
        if (FAILED(hr = device->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&gBuf[s])))) {
            fail("CreateCommittedResource(sky)", hr);
            return false;
        }
        D3D12_RANGE none{0, 0};
        void*       p = nullptr;
        gBuf[s]->Map(0, &none, &p);
        gMap[s] = static_cast<uint8_t*>(p);
        D3D12_SHADER_RESOURCE_VIEW_DESC pv{}; // t0: 16 x RGBA8_UNORM
        pv.Format                  = DXGI_FORMAT_R8G8B8A8_UNORM;
        pv.ViewDimension           = D3D12_SRV_DIMENSION_BUFFER;
        pv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        pv.Buffer.NumElements      = 32; // [LyricsForge] the sky now + the one being swept away
        device->CreateShaderResourceView(gBuf[s].Get(), &pv, cpu(s * kTable + 0));
        nullTex(cpu(s * kTable + 1));
        nullTex(cpu(s * kTable + 2));
        D3D12_SHADER_RESOURCE_VIEW_DESC vv{}; // t3: vertices
        vv.Format                     = DXGI_FORMAT_UNKNOWN;
        vv.ViewDimension              = D3D12_SRV_DIMENSION_BUFFER;
        vv.Shader4ComponentMapping    = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        vv.Buffer.FirstElement        = kVertOff / sizeof(BfSkyVertV1);
        vv.Buffer.NumElements         = kMaxVerts;
        vv.Buffer.StructureByteStride = sizeof(BfSkyVertV1);
        device->CreateShaderResourceView(gBuf[s].Get(), &vv, cpu(s * kTable + 3));
    }
    return true;
}

bool createPso(D3D12_SHADER_BYTECODE vs, D3D12_SHADER_BYTECODE ps, DXGI_FORMAT fmt, ComPtr<ID3D12PipelineState>& out) {
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = gRoot.Get();
    d.VS = vs;
    d.PS = ps;
    auto& rt = d.BlendState.RenderTarget[0];
    rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    rt.BlendEnable = TRUE;
    rt.SrcBlend = D3D12_BLEND_ONE;      rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;      rt.BlendOp = D3D12_BLEND_OP_ADD;
    rt.SrcBlendAlpha = D3D12_BLEND_ONE; rt.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA; rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    d.SampleMask                      = UINT_MAX;
    d.RasterizerState.FillMode        = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode        = D3D12_CULL_MODE_NONE;
    d.RasterizerState.DepthClipEnable = FALSE; // sky quads sit on the far plane
    d.PrimitiveTopologyType           = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets                = 1;
    d.RTVFormats[0]                   = fmt;
    d.SampleDesc.Count                = 1;
    HRESULT hr = gDevice->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&out));
    if (FAILED(hr)) { fail("CreateGraphicsPipelineState(sky)", hr); return false; }
    return true;
}

ComPtr<ID3D12Resource> upload(ID3D12GraphicsCommandList* list, Decoded const& d) {
    if (!d.w || !d.h) return nullptr;
    D3D12_HEAP_PROPERTIES def{D3D12_HEAP_TYPE_DEFAULT}, up{D3D12_HEAP_TYPE_UPLOAD};
    D3D12_RESOURCE_DESC   td{};
    td.Dimension        = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width            = d.w;
    td.Height           = d.h;
    td.DepthOrArraySize = 1;
    td.MipLevels        = 1;
    td.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    ComPtr<ID3D12Resource> tex, staging;
    if (FAILED(gDevice->CreateCommittedResource(&def, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&tex)))) return nullptr;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
    UINT64                             total = 0;
    gDevice->GetCopyableFootprints(&td, 0, 1, 0, &fp, nullptr, nullptr, &total);
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = total; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1; bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(gDevice->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&staging)))) return nullptr;
    uint8_t* p = nullptr;
    staging->Map(0, nullptr, reinterpret_cast<void**>(&p));
    for (UINT y = 0; y < d.h; ++y) std::memcpy(p + fp.Offset + UINT64(y) * fp.Footprint.RowPitch, d.rgba.data() + size_t(y) * d.w * 4, size_t(d.w) * 4);
    staging->Unmap(0, nullptr);
    D3D12_TEXTURE_COPY_LOCATION dst{tex.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
    dst.SubresourceIndex = 0;
    D3D12_TEXTURE_COPY_LOCATION src{staging.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
    src.PlacedFootprint = fp;
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    D3D12_RESOURCE_BARRIER b{};
    b.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource   = tex.Get();
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    b.Transition.StateAfter  = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    list->ResourceBarrier(1, &b);
    gGrave.push_back(staging);
    return tex;
}

void uploadImages(ID3D12GraphicsCommandList* list) {
    Decoded  s, p;
    uint32_t gen;
    {
        std::lock_guard l(gDecMutex);
        if (gDecodedGen == gUploadedGen) return;
        s = std::move(gDecSprites); p = std::move(gDecPicture);
        gen = gDecodedGen;
    }
    gGrave.clear(); // the previous staging buffers finished long ago
    if (gSprites) gGrave.push_back(gSprites);
    if (gPicture) gGrave.push_back(gPicture);
    auto ns = upload(list, s), np = upload(list, p);
    {
        std::lock_guard l(gImgMutex);
        gSprites = ns;
        gPicture = np;
    }
    gUploadedGen = gen;
}

void basis(float yawDeg, float pitchDeg, float f[3], float r[3], float u[3]) { // Minecraft yaw / pitch
    double y = yawDeg * 3.14159265358979 / 180.0, p = pitchDeg * 3.14159265358979 / 180.0;
    f[0] = float(-std::sin(y) * std::cos(p)); f[1] = float(-std::sin(p)); f[2] = float(std::cos(y) * std::cos(p));
    r[0] = float(-std::cos(y)); r[1] = 0; r[2] = float(-std::sin(y));
    u[0] = r[1] * f[2] - r[2] * f[1]; u[1] = r[2] * f[0] - r[0] * f[2]; u[2] = r[0] * f[1] - r[1] * f[0];
}
} // namespace

void record(ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* bb, D3D12_CPU_DESCRIPTOR_HANDLE const& bbRtv, unsigned slotIn) {
    ++gPresentNo;
    { // stage 2 needs to know whether a sky is on (cheap header-only copy) + the game camera
        static uint32_t lf = 0;
        static int      st = 0;
        BfSkyFrameV1    h{};
        h.size = sizeof h;
        auto c = bfCopy();
        if (c) c(&h, nullptr, 0);
        if (h.frame != lf) { lf = h.frame; st = 0; } else if (st < 1000) ++st;
        gActive = c && h.active && st < 30 && !rf::lab::vvTest() && !rf::lab::clean();   // [Lab] VV test / PvP Lab clean view: Bedrock Forge's sky never takes the screen
        if (gActive && gUi.replace) rf::lyrics::setCameraWanted(true);
        if (gWorldSky.load()) { rf::lyrics::setCameraWanted(true); worldSkyPrepare(device, list); }
        // [Match FX on any sky] the finishers, impact frames, fireworks and block shards ride the World FX pass. With
        // Living Skies / Vanilla (no World FX sky) the pass runs them alone, over the frame (Fernando 2026-11-19: they
        // only played on Novak Glass and Cloud Sea). Its textures (the skins the finishers wear) are made once.
        bool const matchLive = gWorldSky.load() == 0 && matchFxLive();
        if (matchLive) worldSkyPrepare(device, list);
        {   // motion blur without a World FX sky: the same pass, the blur draw only (it needs the world's targets + the camera)
            pollAtmos();
            {   // [Sky] crossfade steps
                int64_t const now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
                int const     fs  = gFadeStage.load();
                if (fs == 1 && now - gFadeAt.load() > 400) { applySkyMode(gFadePending.load()); gFadeStage = 0; ll_shim::info("[RF] sky fade: no World FX pass ran in 400 ms to keep a frame - switched without a fade"); }   // no pass ran to keep a frame: just switch
                else if (fs == 2) { applySkyMode(gFadePending.load()); gFadeAt = now; gFadeStage = 3; ll_shim::info("[RF] sky fade: old frame kept - switched, fading"); }
                else if (fs == 3 && float(now - gFadeAt.load()) > kFadeMs) gFadeStage = 0;
            }
            bool const bo = gWorldSky.load() == 0 && (rf::postfx::motionBlurWanted() > 0.0f || gAtmosOn.load(std::memory_order_relaxed) || gStormLive.load(std::memory_order_relaxed) || rf::pano::capturing() || gFadeStage.load() != 0 || matchLive);
            static bool was = false;
            gBlurOnly.store(bo, std::memory_order_relaxed);
            if (bo) rf::lyrics::setCameraWanted(true);
            if (bo != was) { was = bo; rf::worldfx::setTargetsWanted(gWorldSky.load() != 0 || bo); }
        }
        gPictureOn = gActive && h.picture;
        // stage 2 "My picture" needs the decoded panorama even with the preview off
        if (!gUi.enabled && !gBroken && gUi.replace && gPictureOn) {
            if (!gRoot && !createStatic(device)) return;
            if (h.imageGeneration != gRequestedGen && !gDecoding) startDecode(h);
            uploadImages(list);
            return;
        }
    }
    if (!gUi.enabled || gBroken) return;
#if !RF_HAVE_SKY_SHADERS
    gStatus = "sky shaders not in this build (CI generates SkyShaders.h)";
    (void)device; (void)list; (void)bb; (void)bbRtv; (void)slotIn;
    return;
#else
    UINT const slot = slotIn % kSlots;
    auto       copy = bfCopy();
    if (!copy) { gStatus = "waiting for Bedrock Forge (needs a BF build with BF_CopySkyFrame)"; return; }
    gHdr      = {};
    gHdr.size = sizeof gHdr;
    uint32_t n = copy(&gHdr, gHost.data(), kMaxVerts);
    static uint32_t lastFrame = 0;
    static int      stale     = 0;
    if (gHdr.frame != lastFrame) { lastFrame = gHdr.frame; stale = 0; } else if (stale < 1000) ++stale;
    if (!gHdr.active || stale >= 30) {
        gStatus = stale >= 30 ? "paused (no world / menu)" : "idle (pick a sky in the L panel, or the lyricsflow module is off)";
        return;
    }
    if (!gRoot && !createStatic(device)) return;
    D3D12_RESOURCE_DESC bd = bb->GetDesc();
    if (gPsoFmt != bd.Format) {
        gPsoDome.Reset(); gPsoQuad.Reset();
        if (!createPso({rf::lyrics::shaders::VSSky, sizeof rf::lyrics::shaders::VSSky}, {rf::lyrics::shaders::PSSky, sizeof rf::lyrics::shaders::PSSky}, bd.Format, gPsoDome)) return;
        if (!createPso({rf::lyrics::shaders::VSSkyQuad, sizeof rf::lyrics::shaders::VSSkyQuad}, {rf::lyrics::shaders::PSSkyQuad, sizeof rf::lyrics::shaders::PSSkyQuad}, bd.Format, gPsoQuad)) return;
        gPsoFmt = bd.Format;
    }
    if (gHdr.imageGeneration != gRequestedGen && !gDecoding) startDecode(gHdr);
    uploadImages(list);
    if (gSlotGen[slot] != gUploadedGen) { // only this slot's table: the others may still be in flight
        texSrv(gSprites.Get(), cpu(slot * kTable + 1));
        texSrv(gPicture.Get(), cpu(slot * kTable + 2));
        gSlotGen[slot] = gUploadedGen;
    }
    std::memcpy(gMap[slot], gHdr.params, sizeof gHdr.params);
    std::memcpy(gMap[slot] + sizeof gHdr.params, gHdr.prevParams, sizeof gHdr.prevParams); // [LyricsForge] sky sweep
    n = std::min(n / 4 * 4, kMaxVerts);
    if (n) std::memcpy(gMap[slot] + kVertOff, gHost.data(), size_t(n) * sizeof(BfSkyVertV1));

    float W = float(bd.Width), H = float(bd.Height);
    float vx = 0, vy = 0, vw = W, vh = H;
    if (gUi.where == 0) { vw = std::floor(W * 0.32f); vh = std::floor(vw * 9.0f / 16.0f); vx = W - vw - 16; vy = H - vh - 16; }
    D3D12_VIEWPORT vp{vx, vy, vw, vh, 0, 1};
    D3D12_RECT     sc{LONG(vx), LONG(vy), LONG(vx + vw), LONG(vy + vh)};
    list->RSSetViewports(1, &vp);
    list->RSSetScissorRects(1, &sc);
    list->OMSetRenderTargets(1, &bbRtv, FALSE, nullptr);
    list->SetGraphicsRootSignature(gRoot.Get());
    ID3D12DescriptorHeap* heaps[] = {gHeap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetGraphicsRootDescriptorTable(1, gpu(slot * kTable));
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    float c[20]{};
    float ty = std::tan(gUi.fovY * 0.5f * 3.14159265f / 180.0f), tx = ty * vw / std::max(vh, 1.0f);
    basis(gHdr.camYaw, gHdr.camPitch, c + 0, c + 4, c + 8);
    c[3] = tx; c[7] = ty; c[11] = gHdr.picture ? 1.0f : 0.0f;
    c[12] = gHdr.info[0]; c[13] = gHdr.info[1]; c[14] = gHdr.info[2]; c[15] = gUi.opacity;
    c[16] = gHdr.pictureAlpha; c[17] = gHdr.pictureBright;
    list->SetGraphicsRoot32BitConstants(0, 20, c, 0);
    list->SetPipelineState(gPsoDome.Get());
    list->DrawInstanced(3, 1, 0, 0);
    if (gUi.layers && n) {
        list->SetPipelineState(gPsoQuad.Get());
        list->DrawInstanced(n / 4 * 6, 1, 0, 0);
    }
    gStatus = std::string(gHdr.picture ? "picture" : "live dome") + ", " + std::to_string(n / 4) + " quads" +
              (gHdr.vertTotal > n ? " (truncated)" : "");
    // the overlay restores its own viewport-independent state; give ImGui the full target back
    D3D12_VIEWPORT full{0, 0, W, H, 0, 1};
    D3D12_RECT     fsc{0, 0, LONG(W), LONG(H)};
    list->RSSetViewports(1, &full);
    list->RSSetScissorRects(1, &fsc);
#endif
}

void drawUi() {
    if (!ImGui::CollapsingHeader("LyricsFlow sky (preview)")) return;
    ImGui::TextDisabled("Port of LyricsFlow 2.1's sky by 374m - personal build. Pick a sky in the L panel (Sky tab).");
    ImGui::TextDisabled("Stage 1: drawn over the frame from BF's camera, not yet in place of Bedrock's sky.");
    ImGui::Checkbox("Replace Bedrock's sky (stage 2)", &gUi.replace);
    ImGui::SameLine();
    ImGui::Checkbox("Hide vanilla clouds", &gUi.hideClouds);
    ImGui::Checkbox("Vibrant Visuals too", &gUi.vv);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(160);
    ImGui::SliderFloat("VV sky brightness", &gUi.vvGain, 0.01f, 1000.0f, "%.3g", ImGuiSliderFlags_Logarithmic);
    ImGui::SliderInt("Living Sky shading (0 full, 1 2x1, 2 2x2)", &gUi.liveRate, 0, 2);
    ImGui::Text("Stage 2: %s", stage2().c_str());
    {
        std::lock_guard l(gLearnMutex);
        ImGui::Text("Sky shaders learned from the game: %d files (%d from packs), sky %d, sun/stars %d, clouds %d, Vibrant Visuals %d",
                    gLearnFiles, gLearnPack, gLearnKind[Dome], gLearnKind[Hide], gLearnKind[Clouds], gLearnKind[VvSky]);
        if (gLearnMissing) ImGui::TextColored(ImVec4(1, .7f, .3f, 1), "%d sky material files could not be read", gLearnMissing);
        if (!gLearnKind[VvSky])
            ImGui::TextColored(ImVec4(1, .7f, .3f, 1), "No Vibrant Visuals sky shaders found - the game update may have changed the materials");
    }
    ImGui::Text("Game sky pipelines tagged: sky %ld, sun/stars %ld, clouds %ld, Vibrant Visuals %ld (%ld by the old table only)",
                gTagged[Dome].load(), gTagged[Hide].load(), gTagged[Clouds].load(), gTagged[VvSky].load(), gTaggedBuiltin.load());
    ImGui::Text("Weather: %ld frames drawn, %ld without the game camera", gWeatherFrames.load(), gWeatherNoCam.load());
    ImGui::Checkbox("Show sky preview", &gUi.enabled);
    ImGui::RadioButton("Corner window", &gUi.where, 0);
    ImGui::SameLine();
    ImGui::RadioButton("Full screen", &gUi.where, 1);
    ImGui::Checkbox("Stars / weather layers", &gUi.layers);
    ImGui::SliderFloat("Opacity##sky", &gUi.opacity, 0.0f, 1.0f);
    ImGui::SliderFloat("Vertical FOV", &gUi.fovY, 30.0f, 130.0f);
    ImGui::Separator();
    ImGui::Text("Status: %s", gStatus.c_str());
    ImGui::Text("Images: %s (gen %u)", gImgStatus.c_str(), gUploadedGen);
    ImGui::Text("BF frame %u, active %u, %u/%u verts, preset #%u", gHdr.frame, gHdr.active, gHdr.vertCount, gHdr.vertTotal,
                unsigned(gHdr.params[7][2]));
}


// ================================================================ stage 2: in place of Bedrock's sky
namespace {
struct GamePso {
    int                          kind = 0;
    bool                         vv   = false; // Vibrant Visuals pass: depth-test against the scene, HDR target
    float                        farZ = 1.0f;  // depth of "nothing there" (0 with reversed Z)
    ComPtr<ID3D12RootSignature>  root;
    DXGI_FORMAT                  rtv[8]{};
    UINT                         numRt = 0;
    DXGI_FORMAT                  dsv = DXGI_FORMAT_UNKNOWN;
    DXGI_SAMPLE_DESC             sample{1, 0};
    D3D12_DEPTH_STENCIL_DESC     dss{};
    ComPtr<ID3D12PipelineState>  dome, quads; // ours, made on first use (sky kind)
    ComPtr<ID3D12PipelineState>  picture;     // sky kind, own root signature
    ComPtr<ID3D12PipelineState>  weather;     // clouds kind, game root signature + the clouds' depth test
    bool                         failed = false;
    bool                         late   = false; // Living Sky drawn after the blocks: depth-tested like the Vibrant Visuals dome
};
std::mutex                                              gPsoMutex;
std::unordered_map<ID3D12PipelineState*, ComPtr<ID3D12RootSignature>> gRootOf;   // every game pipeline's root signature (gPsoMutex)
std::atomic<int>  gTerrRev{-1};      // the blocks' depth test: 1 reversed (greater), 0 normal (less); -1 not seen yet
std::atomic<int>  gLateSky{1};       // Living Sky after the blocks (config/latesky.txt: 0 = off)
std::atomic<int>  gLateMiss{0};
std::unordered_map<ID3D12PipelineState*, GamePso>       gGame;
std::atomic<long>                                       gInjected{0}, gHidden{0}, gSkipped{0};

#pragma pack(push, 1)
struct DomeVert {
    float    pos[2];
    uint32_t p[16]; // [LyricsForge] 13: the music right now (lightning, kick, beat, chorus wave), 14: sky sweep, 15: spectrum
    uint32_t prev[16]; // [LyricsForge] the sky being swept away (BfSkyFrameV1.prevParams)
    float    f[3], r[3], u[3], txy[2], info[4];
    float    extra[4]; // x = far depth, y = HDR gain, z = 1: sRGB -> linear (Vibrant Visuals), w = 0
};
struct QuadVert {
    float    pos[3];
    uint32_t col;
    float    f[3], r[3], u[3], txy[2];
    float    extra[4];
};
#pragma pack(pop)
constexpr UINT kRing = 8, kMaxQuadVerts = 6 * 4000;
constexpr UINT kRingBytes = 3 * sizeof(DomeVert) + kMaxQuadVerts * sizeof(QuadVert);
ComPtr<ID3D12Resource> gRing[kRing];
uint8_t*               gRingMap[kRing]{};
UINT                   gRingNext = 0;

/// Vibrant Visuals: only where the scene depth is still "far" (nothing drawn there = sky). The vanilla star / sun
/// pass tells us the depth convention: GREATER(_EQUAL) = reversed Z (far = 0), else far = 1. No depth writes.
void vvDepth(D3D12_GRAPHICS_PIPELINE_STATE_DESC& d, GamePso const& g) {
    bool const rev = g.dss.DepthFunc == D3D12_COMPARISON_FUNC_GREATER || g.dss.DepthFunc == D3D12_COMPARISON_FUNC_GREATER_EQUAL;
    d.DepthStencilState.DepthEnable    = TRUE;
    d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    d.DepthStencilState.DepthFunc      = rev ? D3D12_COMPARISON_FUNC_GREATER_EQUAL : D3D12_COMPARISON_FUNC_LESS_EQUAL;
    d.DepthStencilState.StencilEnable  = FALSE;
}

bool makeGamePsos(ID3D12Device* dev, GamePso& g) {
    if (g.vv && (g.dsv == DXGI_FORMAT_UNKNOWN || !g.dss.DepthEnable)) {
        setStage2("Vibrant Visuals: the vanilla star / sun pass has no depth buffer bound - can't find the sky pixels");
        return false;
    }
#if RF_HAVE_SKY_SHADERS
    for (int which = 0; which < 2; ++which) {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
        d.pRootSignature = g.root.Get();
        std::vector<D3D12_INPUT_ELEMENT_DESC> il;
        static char const* const kP = "PARAM";
        if (which == 0) {
            d.VS = {rf::lyrics::shaders::VSSkyGame, sizeof rf::lyrics::shaders::VSSkyGame};
            d.PS = {rf::lyrics::shaders::PSSkyGame, sizeof rf::lyrics::shaders::PSSkyGame};
            il.push_back({"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(DomeVert, pos), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
            for (UINT i = 0; i < 16; ++i) // [LyricsForge] all 16 texels: 15 = the 8-band spectrum (was missing: the sky never heard it)
                il.push_back({kP, i, DXGI_FORMAT_R8G8B8A8_UNORM, 0, UINT(offsetof(DomeVert, p) + 4 * i), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
            for (UINT i = 0; i < 4; ++i)
                il.push_back({"PREV", i, DXGI_FORMAT_R32G32B32A32_UINT, 0, UINT(offsetof(DomeVert, prev) + 16 * i), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
            il.push_back({"CAMF", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(DomeVert, f), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
            il.push_back({"CAMR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(DomeVert, r), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
            il.push_back({"CAMU", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(DomeVert, u), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
            il.push_back({"CAMT", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(DomeVert, txy), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
            il.push_back({"INFO", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(DomeVert, info), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
            il.push_back({"EXTRA", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(DomeVert, extra), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
        } else {
            d.VS = {rf::lyrics::shaders::VSSkyQuadGame, sizeof rf::lyrics::shaders::VSSkyQuadGame};
            d.PS = {rf::lyrics::shaders::PSSkyQuadGame, sizeof rf::lyrics::shaders::PSSkyQuadGame};
            il.push_back({"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(QuadVert, pos), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
            il.push_back({"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, offsetof(QuadVert, col), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
            il.push_back({"CAMF", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(QuadVert, f), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
            il.push_back({"CAMR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(QuadVert, r), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
            il.push_back({"CAMU", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(QuadVert, u), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
            il.push_back({"CAMT", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(QuadVert, txy), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
            il.push_back({"EXTRA", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(QuadVert, extra), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
        }
        d.InputLayout = {il.data(), UINT(il.size())};
        for (UINT i = 0; i < 8; ++i) {
            auto& rt = d.BlendState.RenderTarget[i];
            rt.RenderTargetWriteMask = i == 0 ? D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE : 0;
            rt.BlendEnable = i == 0;
            rt.SrcBlend = D3D12_BLEND_SRC_ALPHA; rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA; rt.BlendOp = D3D12_BLEND_OP_ADD;
            rt.SrcBlendAlpha = D3D12_BLEND_ZERO; rt.DestBlendAlpha = D3D12_BLEND_ONE; rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
            rt.LogicOp = D3D12_LOGIC_OP_NOOP;
        }
        d.BlendState.IndependentBlendEnable = g.numRt > 1;
        d.SampleMask                      = UINT_MAX;
        d.RasterizerState.FillMode        = D3D12_FILL_MODE_SOLID;
        d.RasterizerState.CullMode        = D3D12_CULL_MODE_NONE;
        d.RasterizerState.DepthClipEnable = FALSE;
        d.DepthStencilState.DepthEnable   = FALSE;
        d.DepthStencilState.StencilEnable = FALSE;
        if (g.vv || g.late) vvDepth(d, g);
        d.PrimitiveTopologyType           = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        d.NumRenderTargets                = g.numRt;
        for (UINT i = 0; i < g.numRt; ++i) d.RTVFormats[i] = g.rtv[i];
        d.DSVFormat  = g.dsv;
        d.SampleDesc = g.sample;
        HRESULT hr = dev->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(which == 0 ? &g.dome : &g.quads));
        if (FAILED(hr)) {
            char b[16];
            snprintf(b, sizeof b, "%08X", uint32_t(hr));
            setStage2(std::string("our pipeline failed on the game's root signature (hr=0x") + b + ")");
            ll_shim::error("[RF] sky stage 2: " + stage2());
            return false;
        }
    }
    return true;
#else
    (void)dev; (void)g;
    setStage2("sky shaders not in this build");
    return false;
#endif
}

bool ensureRing(ID3D12Device* dev) {
    if (gRing[0]) return true;
    D3D12_HEAP_PROPERTIES up{D3D12_HEAP_TYPE_UPLOAD};
    D3D12_RESOURCE_DESC   bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = kRingBytes; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1; bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    for (UINT i = 0; i < kRing; ++i) {
        if (FAILED(dev->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&gRing[i])))) {
            for (auto& r : gRing) r.Reset();
            setStage2("could not create the upload ring");
            return false;
        }
        D3D12_RANGE none{0, 0};
        void*       p = nullptr;
        gRing[i]->Map(0, &none, &p);
        gRingMap[i] = static_cast<uint8_t*>(p);
    }
    return true;
}


ComPtr<ID3D12RootSignature>  gPicRoot;
ComPtr<ID3D12DescriptorHeap> gPicHeap;
ComPtr<ID3D12Resource>       gPicKeep[kRing];
UINT                         gPicNext = 0, gPicInc = 0;
std::mutex                   gPicMutex;

bool makePictureRoot(ID3D12Device* dev) {
    if (gPicRoot) return true;
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
    D3D12_ROOT_PARAMETER   prm[2]{};
    prm[0].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    prm[0].Constants        = {0, 0, 16};
    prm[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    prm[1].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    prm[1].DescriptorTable  = {1, &range};
    prm[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC smp{};
    smp.Filter           = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    smp.AddressU         = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    smp.AddressV = smp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    smp.MaxLOD           = D3D12_FLOAT32_MAX;
    smp.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC rs{2, prm, 1, &smp, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob>          blob, err;
    if (FAILED(rf::d3d12api::SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err))) return false;
    if (FAILED(dev->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&gPicRoot)))) return false;
    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kRing, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    if (FAILED(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&gPicHeap)))) { gPicRoot.Reset(); return false; }
    gPicInc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    return true;
}

/// which: 2 = picture (own root signature, no input layout), 3 = weather (game root signature, clouds depth test)
ComPtr<ID3D12PipelineState> makeExtraPso(ID3D12Device* dev, GamePso const& g, int which) {
    ComPtr<ID3D12PipelineState> out;
#if RF_HAVE_SKY_SHADERS
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    std::vector<D3D12_INPUT_ELEMENT_DESC> il;
    if (which == 2) {
        if (g.vv) vvDepth(d, g);
        d.pRootSignature = gPicRoot.Get();
        d.VS = {rf::lyrics::shaders::VSSkyPicGame, sizeof rf::lyrics::shaders::VSSkyPicGame};
        d.PS = {rf::lyrics::shaders::PSSkyPicGame, sizeof rf::lyrics::shaders::PSSkyPicGame};
    } else {
        d.pRootSignature = g.root.Get();
        d.VS = {rf::lyrics::shaders::VSWeatherGame, sizeof rf::lyrics::shaders::VSWeatherGame};
        d.PS = {rf::lyrics::shaders::PSWeatherGame, sizeof rf::lyrics::shaders::PSWeatherGame};
        il.push_back({"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
        il.push_back({"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
        il.push_back({"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
        for (UINT r = 0; r < 4; ++r)
            il.push_back({"VPROW", r, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 24 + 16 * r, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
        d.InputLayout = {il.data(), UINT(il.size())};
        d.DepthStencilState                = g.dss; // the clouds' own depth test (same convention as the terrain)
        d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        d.DepthStencilState.StencilEnable  = FALSE;
    }
    for (UINT i = 0; i < 8; ++i) {
        auto& rt = d.BlendState.RenderTarget[i];
        rt.RenderTargetWriteMask = i == 0 ? D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE : 0;
        rt.BlendEnable = i == 0;
        rt.SrcBlend = D3D12_BLEND_SRC_ALPHA; rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA; rt.BlendOp = D3D12_BLEND_OP_ADD;
        rt.SrcBlendAlpha = D3D12_BLEND_ZERO; rt.DestBlendAlpha = D3D12_BLEND_ONE; rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        rt.LogicOp = D3D12_LOGIC_OP_NOOP;
    }
    d.BlendState.IndependentBlendEnable = g.numRt > 1;
    d.SampleMask                      = UINT_MAX;
    d.RasterizerState.FillMode        = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode        = D3D12_CULL_MODE_NONE;
    d.RasterizerState.DepthClipEnable = which == 3;
    d.PrimitiveTopologyType           = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets                = g.numRt;
    for (UINT i = 0; i < g.numRt; ++i) d.RTVFormats[i] = g.rtv[i];
    d.DSVFormat  = g.dsv;
    d.SampleDesc = g.sample;
    HRESULT hr   = dev->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&out));
    if (FAILED(hr)) {
        char b[16];
        snprintf(b, sizeof b, "%08X", uint32_t(hr));
        setStage2(std::string(which == 2 ? "picture" : "weather") + " pipeline failed (hr=0x" + b + ")");
        out.Reset();
    }
#else
    (void)dev; (void)g; (void)which;
#endif
    return out;
}

// ================================================================ World FX: standalone sky (Cloud Sea)
// Textures are made once on a worker (same maths as the Cloud Sea lab), uploaded at the next Present on the overlay's
// list, then the sky is drawn with its own root signature (16+4 constants, 2 SRVs, linear wrap sampler).
std::atomic<float> gDeckOffset{0.0f};
std::mutex         gWsMutex;
std::string        gWsStatus = "off";
void wsStatus(std::string s) { std::lock_guard l(gWsMutex); gWsStatus = std::move(s); }
struct WsTexData {
    std::vector<uint8_t>               noise; // 256 x 256 RGBA8
    std::vector<std::vector<uint16_t>> puff;  // 1024 x 1024 R16, all mips
};
std::mutex                   gWsTexMutex;
std::unique_ptr<WsTexData>   gWsTexReady;
std::atomic_bool             gWsTexStarted{false}, gWsTexUp{false};
ComPtr<ID3D12Resource>       gWsNoise, gWsPuff, gWsSkins, gWsClips;
std::deque<ComPtr<ID3D12Resource>> gSkinGrave; // replaced skin textures, kept while frames in flight may use them
uint64_t                     gSkinGen = ~0ull;
ComPtr<ID3D12RootSignature>  gWsRoot;
ComPtr<ID3D12DescriptorHeap> gWsHeap;
std::atomic<long>            gWsFrames{0};
auto const                   gWsT0 = std::chrono::steady_clock::now();
double                       gAnchor[3]{};
bool                         gAnchored = false;

std::unique_ptr<WsTexData> makeWsTextures() {
    auto d = std::make_unique<WsTexData>();
    uint32_t seed = 1234567u; // the lab's noise: same generator, same bytes
    d->noise.resize(256 * 256 * 4);
    for (auto& b : d->noise) { seed = seed * 1664525u + 1013904223u; b = uint8_t(seed >> 24); }
    constexpr int PN = 1024;
    auto domes = [](int N, double rMin, double rMax, uint32_t sd) {
        struct P { double x, y, r, h; };
        std::vector<P> pts;
        uint32_t s2 = sd;
        auto r2 = [&] { s2 = s2 * 1664525u + 1013904223u; return s2 / 4294967296.0; };
        for (int j = 0; j < N; ++j)
            for (int i = 0; i < N; ++i) {
                P p;
                p.x = (i + 0.15 + 0.7 * r2()) / N;
                p.y = (j + 0.15 + 0.7 * r2()) / N;
                p.r = (rMin + (rMax - rMin) * r2()) / N;
                p.h = 0.55 + 0.45 * r2();
                pts.push_back(p);
            }
        std::vector<float> o(size_t(PN) * PN);
        for (int y = 0; y < PN; ++y)
            for (int x = 0; x < PN; ++x) {
                double u = (x + 0.5) / PN, v = (y + 0.5) / PN, m = 0;
                int    ci = int(std::floor(u * N)), cj = int(std::floor(v * N));
                for (int dj = -1; dj <= 1; ++dj)
                    for (int di = -1; di <= 1; ++di) {
                        P const& p = pts[size_t(((cj + dj + N) % N) * N + ((ci + di + N) % N))];
                        double dx = std::fabs(u - p.x), dy = std::fabs(v - p.y);
                        if (dx > 0.5) dx = 1 - dx;
                        if (dy > 0.5) dy = 1 - dy;
                        double q = (dx * dx + dy * dy) / (p.r * p.r);
                        if (q < 1) m = std::max(m, std::pow(1 - q, 0.8) * p.h);
                    }
                o[size_t(y) * PN + x] = float(m);
            }
        return o;
    };
    auto d1 = domes(6, 0.62, 0.98, 11), d2 = domes(15, 0.60, 0.95, 23), d3 = domes(37, 0.55, 0.95, 37), d4 = domes(83, 0.5, 0.95, 51);
    std::vector<float> cur(size_t(PN) * PN);
    for (size_t i = 0; i < cur.size(); ++i)
        cur[i] = d1[i] * 0.60f + d2[i] * 0.26f * (0.35f + 0.65f * d1[i]) + d3[i] * 0.10f * (0.3f + 0.7f * d2[i]) + d4[i] * 0.04f;
    for (int n = PN;; n >>= 1) {
        std::vector<uint16_t> lv(cur.size());
        for (size_t i = 0; i < cur.size(); ++i) lv[i] = uint16_t(std::lround(std::clamp(cur[i], 0.0f, 1.0f) * 65535.0f));
        d->puff.push_back(std::move(lv));
        if (n == 1) break;
        int const          m = n >> 1;
        std::vector<float> nx(size_t(m) * m);
        for (int y = 0; y < m; ++y)
            for (int x = 0; x < m; ++x)
                nx[size_t(y) * m + x] = (cur[size_t(2 * y) * n + 2 * x] + cur[size_t(2 * y) * n + 2 * x + 1] +
                                         cur[size_t(2 * y + 1) * n + 2 * x] + cur[size_t(2 * y + 1) * n + 2 * x + 1]) * 0.25f;
        cur = std::move(nx);
    }
    return d;
}

/// texture with all its mips in one copy (levels[i] = tightly packed rows, bpp bytes per texel)
ComPtr<ID3D12Resource> uploadLevels(ID3D12Device* dev, ID3D12GraphicsCommandList* list, DXGI_FORMAT fmt, UINT w, UINT h, UINT bpp,
                                    std::vector<uint8_t const*> const& levels) {
    D3D12_HEAP_PROPERTIES def{D3D12_HEAP_TYPE_DEFAULT}, up{D3D12_HEAP_TYPE_UPLOAD};
    D3D12_RESOURCE_DESC   td{};
    td.Dimension        = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width            = w;
    td.Height           = h;
    td.DepthOrArraySize = 1;
    td.MipLevels        = UINT16(levels.size());
    td.Format           = fmt;
    td.SampleDesc.Count = 1;
    ComPtr<ID3D12Resource> tex, staging;
    if (FAILED(dev->CreateCommittedResource(&def, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&tex)))) return nullptr;
    UINT const n = UINT(levels.size());
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> fp(n);
    std::vector<UINT>   rows(n);
    std::vector<UINT64> rowBytes(n);
    UINT64              total = 0;
    dev->GetCopyableFootprints(&td, 0, n, 0, fp.data(), rows.data(), rowBytes.data(), &total);
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = total; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1; bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(dev->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&staging)))) return nullptr;
    uint8_t* p = nullptr;
    if (FAILED(staging->Map(0, nullptr, reinterpret_cast<void**>(&p)))) return nullptr;
    for (UINT m = 0; m < n; ++m) {
        UINT const lw = std::max(1u, w >> m);
        for (UINT y = 0; y < rows[m]; ++y)
            std::memcpy(p + fp[m].Offset + UINT64(y) * fp[m].Footprint.RowPitch, levels[m] + size_t(y) * lw * bpp, size_t(lw) * bpp);
    }
    staging->Unmap(0, nullptr);
    for (UINT m = 0; m < n; ++m) {
        D3D12_TEXTURE_COPY_LOCATION dst{tex.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
        dst.SubresourceIndex = m;
        D3D12_TEXTURE_COPY_LOCATION src{staging.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
        src.PlacedFootprint = fp[m];
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }
    D3D12_RESOURCE_BARRIER b{};
    b.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource   = tex.Get();
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    b.Transition.StateAfter  = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    list->ResourceBarrier(1, &b);
    gGrave.push_back(staging);
    return tex;
}

bool makeWsRoot(ID3D12Device* dev) {
    if (gWsRoot) return true;
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0};
    D3D12_ROOT_PARAMETER   prm[2]{};
    prm[0].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    prm[0].Constants        = {0, 0, 20};
    prm[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    prm[1].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    prm[1].DescriptorTable  = {1, &range};
    prm[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC smp{};
    smp.Filter           = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    smp.AddressU = smp.AddressV = smp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    smp.MaxLOD           = D3D12_FLOAT32_MAX;
    smp.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC rs{2, prm, 1, &smp, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob>          blob, err;
    if (FAILED(rf::d3d12api::SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err))) return false;
    return SUCCEEDED(dev->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&gWsRoot)));
}

/// once per Present while the Cloud Sea is on (overlay thread): textures, heap, root signature
void worldSkyPrepare(ID3D12Device* dev, ID3D12GraphicsCommandList* list) {
    if (gWsTexUp.load()) return;
    if (!gWsTexStarted.exchange(true)) {
        wsStatus("making the cloud textures");
        std::thread([] {
            auto t = makeWsTextures();
            std::lock_guard l(gWsTexMutex);
            gWsTexReady = std::move(t);
        }).detach();
        return;
    }
    std::unique_ptr<WsTexData> d;
    {
        std::lock_guard l(gWsTexMutex);
        d = std::move(gWsTexReady);
    }
    if (!d) return;
    if (!makeWsRoot(dev)) { wsStatus("root signature failed"); return; }
    gWsNoise = uploadLevels(dev, list, DXGI_FORMAT_R8G8B8A8_UNORM, 256, 256, 4, {d->noise.data()});
    std::vector<uint8_t const*> lv;
    for (auto& l : d->puff) lv.push_back(reinterpret_cast<uint8_t const*>(l.data()));
    gWsPuff = uploadLevels(dev, list, DXGI_FORMAT_R16_UNORM, 1024, 1024, 2, lv);
    if (!gWsNoise || !gWsPuff) { wsStatus("texture upload failed"); return; }
    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 4, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    if (FAILED(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&gWsHeap)))) { wsStatus("descriptor heap failed"); return; }
    UINT const inc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto       h   = gWsHeap->GetCPUDescriptorHandleForHeapStart();
    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.ViewDimension           = D3D12_SRV_DIMENSION_TEXTURE2D;
    sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sv.Format                  = DXGI_FORMAT_R8G8B8A8_UNORM;
    sv.Texture2D.MipLevels     = 1;
    dev->CreateShaderResourceView(gWsNoise.Get(), &sv, h);
    h.ptr += inc;
    sv.Format              = DXGI_FORMAT_R16_UNORM;
    sv.Texture2D.MipLevels = UINT(lv.size());
    dev->CreateShaderResourceView(gWsPuff.Get(), &sv, h);
    {   // t4: the players' skins for the death scenes (empty until Bedrock Forge sends some)
        std::vector<uint8_t> blank(64 * 1024 * 4, 0);
        gWsSkins = uploadLevels(dev, list, DXGI_FORMAT_R8G8B8A8_UNORM, 64, 1024, 4, {blank.data()});
        h.ptr += inc;
        sv.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sv.Texture2D.MipLevels = 1;
        if (gWsSkins) dev->CreateShaderResourceView(gWsSkins.Get(), &sv, h);
    }
    {   // t5: the death scenes' baked clips and ragdolls (too big for shader constants), 256 uints a row
        gWsClips = uploadLevels(dev, list, DXGI_FORMAT_R32_UINT, kDeathClipW, kDeathClipH, 4, {reinterpret_cast<uint8_t const*>(kDeathClipData)});
        h.ptr += inc;
        sv.Format = DXGI_FORMAT_R32_UINT; sv.Texture2D.MipLevels = 1;
        dev->CreateShaderResourceView(gWsClips.Get(), &sv, h);   // a null view if the upload failed: reads 0
    }
    gWsTexUp = true;
    wsStatus("ready - waiting for the game's sky draw");
}

ComPtr<ID3D12PipelineState> makeWsPso(ID3D12Device* dev, GamePso const& g) {
    ComPtr<ID3D12PipelineState> out;
#if RF_HAVE_WORLDFX_SHADERS
    if (!gWsRoot) return out;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = gWsRoot.Get();
    d.VS = {rf::worldfx::shaders::VSCloudSea, sizeof rf::worldfx::shaders::VSCloudSea};
    d.PS = {rf::worldfx::shaders::PSCloudSea, sizeof rf::worldfx::shaders::PSCloudSea};
    for (UINT i = 0; i < 8; ++i) {
        auto& rt = d.BlendState.RenderTarget[i];
        rt.RenderTargetWriteMask = i == 0 ? D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE : 0;
        rt.SrcBlend = D3D12_BLEND_ONE; rt.DestBlend = D3D12_BLEND_ZERO; rt.BlendOp = D3D12_BLEND_OP_ADD;
        rt.SrcBlendAlpha = D3D12_BLEND_ONE; rt.DestBlendAlpha = D3D12_BLEND_ZERO; rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        rt.LogicOp = D3D12_LOGIC_OP_NOOP;
    }
    d.BlendState.IndependentBlendEnable = g.numRt > 1;
    d.SampleMask                        = UINT_MAX;
    d.RasterizerState.FillMode          = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode          = D3D12_CULL_MODE_NONE;
    d.RasterizerState.DepthClipEnable   = FALSE;
    d.PrimitiveTopologyType             = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets                  = g.numRt;
    for (UINT i = 0; i < g.numRt; ++i) d.RTVFormats[i] = g.rtv[i];
    d.DSVFormat  = g.dsv;
    d.SampleDesc = g.sample;
    HRESULT hr   = dev->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&out));
    if (FAILED(hr)) {
        char b[16];
        snprintf(b, sizeof b, "%08X", uint32_t(hr));
        wsStatus(std::string("pipeline failed (hr=0x") + b + ")");
        out.Reset();
    }
#else
    (void)dev; (void)g;
    wsStatus("World FX shaders not in this build (CI generates WorldFxShaders.h)");
#endif
    return out;
}

// ---------------------------------------------------------------- World FX screen pass (shadows, occlusion, rim)
ComPtr<ID3D12RootSignature> gWfxRoot;
std::mutex                  gWfxMutex;
std::string                 gWfxStatus = "off";
std::map<std::string, long> gWfxWhy;   // why the pass did not draw, counted (logged with the WFX frames line)
std::atomic<long>           gWfxCalls{0};
void wfxStatus(std::string s) { std::lock_guard l(gWfxMutex); if (s.rfind("drawing", 0) != 0) ++gWfxWhy[s]; gWfxStatus = std::move(s); }   // (a pass that drew is no "why not")
void wfxStatusQuiet(char const* s) { std::lock_guard l(gWfxMutex); ++gWfxWhy[s]; }   // counted only (not shown as the status)
bool makeWfxRoot(ID3D12Device* dev) {
    std::lock_guard l(gWfxMutex);
    if (gWfxRoot) return true;
    D3D12_ROOT_PARAMETER prm[6]{};
    prm[0].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    prm[0].Constants        = {0, 0, 44};
    prm[4].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_CBV; // b1: the match (team lights, beacons, shards)
    prm[4].Descriptor       = {1, 0};
    prm[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    prm[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    prm[1].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_SRV;
    prm[1].Descriptor       = {0, 0};
    prm[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    prm[2].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_SRV;
    prm[2].Descriptor       = {1, 0};
    prm[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 4, 2, 0, 0}; // t2 noise, t3 cloud tops (the sky's textures), t4 skins, t5 clips
    prm[3].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    prm[3].DescriptorTable  = {1, &range};
    prm[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_DESCRIPTOR_RANGE range6{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 6, 0, 0}; // t6: the one-draw storm's picture of the frame (the game's colour target while that picture is drawn)
    prm[5].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    prm[5].DescriptorTable  = {1, &range6};
    prm[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC smp{};
    smp.Filter           = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    smp.AddressU = smp.AddressV = smp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    smp.MaxLOD           = D3D12_FLOAT32_MAX;
    smp.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC rs{6, prm, 1, &smp, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob>          blob, err;
    if (FAILED(rf::d3d12api::SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err))) return false;
    return SUCCEEDED(dev->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&gWfxRoot)));
}
ComPtr<ID3D12PipelineState> makeWfxPso(ID3D12Device* dev, GamePso const& g, bool glass, int depthMode = 0, bool kills = false, bool blur = false, bool atmos = false, bool atmosDepth = false, bool fade = false, bool atmosSoft = false, int wx = 0) {
    ComPtr<ID3D12PipelineState> out;
#if RF_HAVE_WORLDFX_SHADERS
    if (!makeWfxRoot(dev)) { wfxStatus("root signature failed"); return out; }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = gWfxRoot.Get();
    d.VS = {rf::worldfx::shaders::VSWorldFx, sizeof rf::worldfx::shaders::VSWorldFx};
    // builds of the pass: without the Novak Glass rim (Cloud Sea never pays for its registers) and with it - and each
    // again with the death scenes (80-odd kill animations, the pass's biggest code by far), used only on frames where
    // a kill is playing, so every other frame runs the lean pass
    // wx: 4 = the storm's light + rain in one coarse draw laid over the frame by a dual-source blend (depthMode 1 / 2: its
    //     sky / world half), 6 = the half-size picture of the frame it reads
    if (wx == 4) d.PS = {rf::worldfx::shaders::PSWorldFxWxOne, sizeof rf::worldfx::shaders::PSWorldFxWxOne};
    else if (wx == 6) d.PS = {rf::worldfx::shaders::PSWorldFxLow, sizeof rf::worldfx::shaders::PSWorldFxLow};
    else if (fade) d.PS = {rf::worldfx::shaders::PSWorldFxFade, sizeof rf::worldfx::shaders::PSWorldFxFade};   // [Sky] crossfade (shaders/worldfx_fade.hlsl)
    else if (atmosSoft) d.PS = {rf::worldfx::shaders::PSWorldFxAtmosSoft, sizeof rf::worldfx::shaders::PSWorldFxAtmosSoft};   // Ambience + Weather particles, added over the frame
    else if (atmosDepth) d.PS = {rf::worldfx::shaders::PSWorldFxAtmosDepth, sizeof rf::worldfx::shaders::PSWorldFxAtmosDepth};   // + the cape's depth
    else if (atmos) d.PS = {rf::worldfx::shaders::PSWorldFxAtmos, sizeof rf::worldfx::shaders::PSWorldFxAtmos};   // Haze + Mist (shaders/worldfx_atmos.hlsl)
    else if (blur) d.PS = {rf::worldfx::shaders::PSWorldFxBlur, sizeof rf::worldfx::shaders::PSWorldFxBlur};   // camera motion blur (shaders/worldfx_blur.hlsl)
    else if (kills) d.PS = glass ? D3D12_SHADER_BYTECODE{rf::worldfx::shaders::PSWorldFxGlassKills, sizeof rf::worldfx::shaders::PSWorldFxGlassKills}
                            : D3D12_SHADER_BYTECODE{rf::worldfx::shaders::PSWorldFxKills, sizeof rf::worldfx::shaders::PSWorldFxKills};
    else if (glass) d.PS = {rf::worldfx::shaders::PSWorldFxGlass, sizeof rf::worldfx::shaders::PSWorldFxGlass};
    else       d.PS = {rf::worldfx::shaders::PSWorldFx, sizeof rf::worldfx::shaders::PSWorldFx};
    for (UINT i = 0; i < 8; ++i) {
        auto& rt = d.BlendState.RenderTarget[i];
        rt.RenderTargetWriteMask = i == 0 ? D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE : 0;
        rt.SrcBlend = D3D12_BLEND_ONE; rt.DestBlend = D3D12_BLEND_ZERO; rt.BlendOp = D3D12_BLEND_OP_ADD;
        rt.SrcBlendAlpha = D3D12_BLEND_ONE; rt.DestBlendAlpha = D3D12_BLEND_ZERO; rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        rt.LogicOp = D3D12_LOGIC_OP_NOOP;
    }
    if (fade) {   // [Sky] the old frame over the new one
        auto& r0 = d.BlendState.RenderTarget[0];
        r0.BlendEnable = TRUE, r0.SrcBlend = D3D12_BLEND_SRC_ALPHA, r0.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    }
    if (atmosSoft) {   // laid over the frame: frame * (1 - a) + what the shader returns (a = 0 for pure light)
        auto& r0 = d.BlendState.RenderTarget[0];
        r0.BlendEnable = TRUE, r0.SrcBlend = D3D12_BLEND_ONE, r0.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    }
    if (wx == 4) {   // frame * m + a: the shader's second output is the multiplier (one render target only)
        auto& r0 = d.BlendState.RenderTarget[0];
        r0.BlendEnable = TRUE, r0.SrcBlend = D3D12_BLEND_ONE, r0.DestBlend = D3D12_BLEND_SRC1_COLOR;
    }
    d.BlendState.IndependentBlendEnable = g.numRt > 1;
    d.SampleMask                        = UINT_MAX;
    d.RasterizerState.FillMode          = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode          = D3D12_CULL_MODE_NONE;
    d.RasterizerState.DepthClipEnable   = FALSE;
    d.PrimitiveTopologyType             = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets                  = g.numRt;
    for (UINT i = 0; i < g.numRt; ++i) d.RTVFormats[i] = g.rtv[i];
    d.DSVFormat  = g.dsv;
    d.SampleDesc = g.sample;
    if (wx == 6) {   // our own half-size target: one RGBA8 target, no depth
        d.NumRenderTargets = 1; d.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        for (UINT i = 1; i < 8; ++i) d.RTVFormats[i] = DXGI_FORMAT_UNKNOWN;
        d.DSVFormat = DXGI_FORMAT_UNKNOWN; d.SampleDesc = {1, 0};
        d.BlendState.IndependentBlendEnable = FALSE;
        d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    }
    if (atmosDepth && g.dsv != DXGI_FORMAT_UNKNOWN) {   // [Cape] the pass writes depth: the scene's own back, the cloth's where it hangs in front
        d.DepthStencilState.DepthEnable    = TRUE;
        d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        d.DepthStencilState.DepthFunc      = D3D12_COMPARISON_FUNC_ALWAYS;
    }
    if (depthMode) {   // the pass split in two by the depth buffer: 1 = sky pixels only (drawn at depth 1), 2 = everything else
        d.DepthStencilState.DepthEnable    = TRUE;
        d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        d.DepthStencilState.DepthFunc      = depthMode == 1 ? D3D12_COMPARISON_FUNC_LESS_EQUAL : D3D12_COMPARISON_FUNC_GREATER;
    }
    HRESULT hr   = dev->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&out));
    if (FAILED(hr)) {
        char b[16];
        snprintf(b, sizeof b, "%08X", uint32_t(hr));
        wfxStatus(std::string("pipeline failed (hr=0x") + b + ")");
        out.Reset();
    }
#else
    (void)dev; (void)g;
#endif
    return out;
}

/// get-or-make one of our pipelines for a tagged game pipeline (never while holding gPsoMutex, see afterGameSky)
// [RF] Our pipelines are built from the game's sky / clouds pipeline state. They used to be made on the render thread
// the first time each *game pipeline object* drew: on servers (Hive) the game keeps creating new pipeline objects with
// the same state, and every new one cost a ~400 ms shader build mid-frame (seen in game as a freeze whenever the sky
// or a weather moment changed). Now they are cached by the state that matters, built once on a worker thread, and
// the frame never waits: until one is ready the game draws its own sky / no weather for those few frames.
std::string psoKey(GamePso const& g, int which) {
    std::string k;
    auto put = [&](void const* p, size_t n) { k.append(static_cast<char const*>(p), n); };
    put(&which, sizeof which);
    ID3D12RootSignature* root = (which == 2 || which >= 4) ? nullptr : g.root.Get();
    put(&root, sizeof root);
    put(&g.numRt, sizeof g.numRt);
    put(g.rtv, sizeof(DXGI_FORMAT) * g.numRt);
    put(&g.dsv, sizeof g.dsv);
    put(&g.sample, sizeof g.sample);
    if (which >= 5) return k;   // the World FX pass pipelines are made from the target formats alone: one build serves every game pipeline that draws to those targets (and a warm-up from the sky's pipeline is the one the pass finds)
    put(&g.dss, sizeof g.dss);
    put(&g.vv, sizeof g.vv);
    put(&g.farZ, sizeof g.farZ);
    put(&g.late, sizeof g.late);
    return k;
}
std::mutex                                                   gDerMutex;
std::unordered_map<std::string, ComPtr<ID3D12PipelineState>> gDer;     // key -> ready pipeline (null = failed)
std::unordered_map<std::string, bool>                        gDerBusy;  // being built
std::atomic<int>                                             gDerBuilt{0}, gDerMsMax{0};

ID3D12PipelineState* derived(ID3D12Device* dev, GamePso const& g, int which) { // 0 dome, 1 quads, 2 picture, 3 weather, 4 World FX sky
    std::string const key = psoKey(g, which);
    {
        std::lock_guard l(gDerMutex);
        if (auto it = gDer.find(key); it != gDer.end()) return it->second.Get();
        if (gDerBusy.count(key)) return nullptr;
        gDerBusy[key] = true;
    }
    ComPtr<ID3D12Device> d(dev);
    std::thread([d, g, which, key] {
        auto const t0 = std::chrono::steady_clock::now();
        if (which >= 5) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);   // the big pass shaders take seconds to build: never in the game's way
        GamePso work = g;
        std::vector<std::pair<std::string, ComPtr<ID3D12PipelineState>>> made;
        if (which <= 1) {
            work.dome.Reset(); work.quads.Reset();
            bool const ok = makeGamePsos(d.Get(), work);
            made.push_back({psoKey(g, 0), ok ? work.dome : nullptr});
            made.push_back({psoKey(g, 1), ok ? work.quads : nullptr});
        } else
            // World FX: 5 Cloud Sea, 6 glass, 7 / 8 glass sky / terrain halves; +10 the same with the death scenes
            made.push_back({key, which == 28 || which == 29 ? makeWfxPso(d.Get(), g, false, which == 28 ? 1 : 2, false, false, false, false, false, false, 4)   // the one-draw storm: its sky / world halves
                           : which >= 32 && which <= 35 ? makeWfxPso(d.Get(), g, false, which % 2 == 0 ? 1 : 2, which >= 34)                                             // Cloud Sea's sky / world halves (+ death scenes)
                           : which == 31 ? makeWfxPso(d.Get(), g, false, 0, false, false, false, false, false, false, 6)                                           // the half-size picture of the frame
                           : which == 23 ? makeWfxPso(d.Get(), g, false, 0, false, false, false, false, false, true) : which == 22 ? makeWfxPso(d.Get(), g, false, 0, false, false, false, false, true) : which == 20 ? makeWfxPso(d.Get(), g, false, 0, false, false, true, true) : which == 19 ? makeWfxPso(d.Get(), g, false, 0, false, false, true) : which == 9 ? makeWfxPso(d.Get(), g, false, 0, false, true) : which >= 5 ? makeWfxPso(d.Get(), g, which % 10 >= 6, which % 10 == 7 ? 1 : which % 10 == 8 ? 2 : 0, which >= 15)
                                            : which == 4 ? makeWsPso(d.Get(), g) : makeExtraPso(d.Get(), g, which)});
        int const ms = int(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
        {
            std::lock_guard l(gDerMutex);
            for (auto& [k, p] : made) { gDer[k] = p; gDerBusy.erase(k); }
        }
        ++gDerBuilt;
        if (ms > gDerMsMax.load()) gDerMsMax = ms;
        ll_shim::info("[RF] sky pipeline " + std::to_string(which) + " built on a worker in " + std::to_string(ms) + " ms (" +
                      std::to_string(gDerBuilt.load()) + " so far)");
    }).detach();
    return nullptr;
}

ID3D12PipelineState* extraPso(ID3D12Device* dev, ID3D12PipelineState* game, int which) {
    GamePso g;
    {
        std::lock_guard l(gPsoMutex);
        auto it = gGame.find(game);
        if (it == gGame.end()) return nullptr;
        g = it->second;
    }
    return derived(dev, g, which);
}

void vpRows(float const f[3], float const r[3], float const u[3], float const proj[16], float rows[4][4]) {
    float V[4][4] = {{r[0], r[1], r[2], 0}, {u[0], u[1], u[2], 0}, {-f[0], -f[1], -f[2], 0}, {0, 0, 0, 1}};
    float out[16];
    for (int col = 0; col < 4; ++col)
        for (int row = 0; row < 4; ++row) {
            float s = 0;
            for (int k = 0; k < 4; ++k) s += proj[k * 4 + row] * V[k][col];
            out[col * 4 + row] = s;
        }
    for (int i = 0; i < 4; ++i)
        for (int c = 0; c < 4; ++c) rows[i][c] = out[c * 4 + i];
}

struct CamB { float f[3], r[3], u[3], tx, ty; };
CamB pickCam(BfSkyFrameV1 const& h) {
    CamB       c{};
    auto       s   = rf::lyrics::camera();
    int64_t    now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (s.valid && now - s.atMs < 250 && s.proj[0] != 0 && s.proj[5] != 0) {
        std::memcpy(c.f, s.forward, sizeof c.f);
        std::memcpy(c.r, s.right, sizeof c.r);
        std::memcpy(c.u, s.up, sizeof c.u);
        c.tx = 1.0f / std::fabs(s.proj[0]);
        c.ty = 1.0f / std::fabs(s.proj[5]);
        return c;
    }
    basis(h.camYaw, h.camPitch, c.f, c.r, c.u);
    c.ty = std::tan(gUi.fovY * 0.5f * 3.14159265f / 180.0f);
    c.tx = c.ty * 16.0f / 9.0f;
    return c;
}
} // namespace

namespace {

int builtinKind(uint64_t h) {
    switch (h) {
    case 0xd9972838e1f3a16full: case 0xe12627ef9fbf72f5ull: return Dome;   // Sky (Opaque)
    case 0x98a771a0871307d3ull: case 0x21dd4e6159f0b6d7ull:                // Stars
    case 0xeb7192a1099bd0a4ull: case 0x58b1282fc2ca3f98ull: return Hide;   // SunMoon
    case 0x23a6297867ab6cc7ull: case 0x8480faaf71cfdfcaull: return Clouds; // Clouds
    // Vibrant Visuals (deferred): StarsForwardPBR / SunMoonForwardPBR pass ForwardPBRTransparent (main view; the
    // ForwardPBRTransparentSkyProbe variants draw the reflection probe and stay vanilla), CloudsForwardPBR the same
    case 0x27e7fe771b768d6full: case 0x273041e66dbfeec4ull:                // StarsForwardPBR (SM65 / SM60)
    case 0x96b9d91fc5b00e36ull: case 0x7d76328b74749755ull: return VvSky;  // SunMoonForwardPBR
    case 0x5e8488d4230fb66bull: case 0x525642266eb1f729ull: return Clouds; // CloudsForwardPBR
    default: return None;
    }
}

std::string_view canonical(std::wstring_view fileName) { // "starsforwardpbr.material.bin" -> "StarsForwardPBR"
    constexpr std::wstring_view ext = L".material.bin";
    if (fileName.size() <= ext.size()) return {};
    auto stem = fileName.substr(0, fileName.size() - ext.size());
    for (auto m : rf::skyscan::kMaterials) {
        if (m.size() != stem.size()) continue;
        bool eq = true;
        for (size_t i = 0; i < m.size() && eq; ++i) eq = towlower(stem[i]) == towlower(wchar_t(m[i]));
        if (eq) return m;
    }
    return {};
}
} // namespace

void learnMaterialFile(std::filesystem::path const& file, std::wstring_view fileName, char const* source) {
    auto name = canonical(fileName);
    if (name.empty()) return;
    std::ifstream f(file, std::ios::binary);
    if (!f) { std::lock_guard l(gLearnMutex); ++gLearnMissing; return; }
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), {});
    auto shaders = rf::skyscan::scan(d.data(), d.size());
    std::lock_guard l(gLearnMutex);
    ++gLearnFiles;
    if (source && *source) ++gLearnPack;
    for (auto& s : shaders)
        if (int k = rf::skyscan::kindFor(name, s); k > 0 && k < 7)
            if (gLearned.emplace(s.hash, k).second) ++gLearnKind[k];
}

void learnGameMaterials(std::filesystem::path const& dir, std::filesystem::path const& modsDir) {
    for (auto m : rf::skyscan::kMaterials) {
        std::wstring fn(m.begin(), m.end());
        fn += L".material.bin";
        learnMaterialFile(dir / fn, fn, nullptr);
    }
    // Bedrock Forge serves its packs' RenderChunk by redirecting the file open (RF never sees those bytes): learn
    // every pack's block shader too, so its draws mark the world as drawn
    // (Nov 15: the log always said "learned (20)" - the vanilla 20 only; the packs' own block shaders were never learned,
    //  so after switching Cloud Sea <-> Novak Glass without a restart the world's block draws went unrecognised and up to
    //  a third of frames had no sky pass: the flicker. Look for the packs next to RF's own mod folder too.)
    std::error_code ec;
    std::vector<std::filesystem::path> roots = {dir.parent_path().parent_path().parent_path() / "mods" / "BedrockForgeCore" / "shaderpacks"};
    if (!modsDir.empty()) roots.push_back(modsDir / "BedrockForgeCore" / "shaderpacks");
    int files = 0; std::string where;
    for (auto const& packs : roots) {
        if (!std::filesystem::is_directory(packs, ec)) continue;
        for (auto const& e : std::filesystem::directory_iterator(packs, ec)) {
            auto const f = e.path() / "renderer" / "materials" / "RenderChunk.material.bin";
            if (e.is_directory(ec) && std::filesystem::is_regular_file(f, ec)) { learnMaterialFile(f, L"RenderChunk.material.bin", nullptr); ++files; }
        }
        where = packs.string();
        if (files) break;
    }
    std::lock_guard l(gLearnMutex);
    ll_shim::info("[RF] World FX: block shaders learned (" + std::to_string(gLearnKind[Terrain]) + ", " + std::to_string(files) + " shaderpack files from " +
                  (where.empty() ? std::string("nowhere - no shaderpacks folder found") : where) + "): the pass knows when the world was drawn");
}

int kindOfHash(uint64_t h) {
    {
        std::lock_guard l(gLearnMutex);
        if (auto it = gLearned.find(h); it != gLearned.end()) return it->second;
    }
    int k = builtinKind(h);
    if (k) ++gTaggedBuiltin;
    return k;
}

void notePso(ID3D12PipelineState* pso, int kind, D3D12_GRAPHICS_PIPELINE_STATE_DESC const& d) {
    if (!pso || !kind) return;
    GamePso g;
    g.kind  = kind;
    g.root  = d.pRootSignature;
    g.numRt = std::min<UINT>(d.NumRenderTargets, 8);
    for (UINT i = 0; i < g.numRt; ++i) g.rtv[i] = d.RTVFormats[i];
    g.dsv    = d.DSVFormat;
    g.sample = d.SampleDesc;
    g.dss    = d.DepthStencilState;
    g.vv     = kind == VvSky;
    g.farZ   = (d.DepthStencilState.DepthFunc == D3D12_COMPARISON_FUNC_GREATER || d.DepthStencilState.DepthFunc == D3D12_COMPARISON_FUNC_GREATER_EQUAL)
                   ? 0.0f : 1.0f;
    if (kind > 0 && kind < 7) ++gTagged[kind];
    if (kind == Terrain && d.DepthStencilState.DepthEnable && d.DepthStencilState.DepthWriteMask == D3D12_DEPTH_WRITE_MASK_ALL)
        gTerrRev.store(g.farZ == 0.0f ? 1 : 0, std::memory_order_relaxed);
    std::lock_guard l(gPsoMutex);
    gGame[pso] = std::move(g);
}
void notePsoRoot(ID3D12PipelineState* pso, ID3D12RootSignature* root) {
    if (!pso) return;
    std::lock_guard l(gPsoMutex);
    gRootOf[pso] = root;
}

void forgetPso(ID3D12PipelineState* pso) {
    // (2026-11-18 crash: only sky-kind pipelines were ever written here, so any other pipeline the game later created at a
    //  dead sky / cloud pipeline's address was treated as the sky: our dome and the World FX pass were drawn on its draws)
    static std::vector<GamePso> old;   // kept: their root signatures stay alive (keys of the derived-pipeline cache)
    std::lock_guard l(gPsoMutex);
    gRootOf.erase(pso);
    auto it = gGame.find(pso);
    if (it == gGame.end()) return;
    old.push_back(std::move(it->second));
    gGame.erase(it);
}
int kindOf(ID3D12PipelineState* pso) {
    if (!pso) return None;
    std::lock_guard l(gPsoMutex);
    auto it = gGame.find(pso);
    if (it == gGame.end()) return None;
    return it->second.kind;
}

// "Look resolution" on the game's own block draws (2026-12-31, Hive BedWars 4K at Performance: Cloud Sea 150-169 FPS,
// Novak Glass 108-120 - the gap was Novak Glass's block shader, run per pixel while our pass over it ran per 2x2): with
// Cloud Sea / Novak Glass on, the blocks are shaded at the same rate as the pass. 0 full, 1 = 2x1, 2 = 2x2. Depth and
// edges stay per pixel (the rate only thins the shader runs), hand / players / HUD are other pipelines: untouched.
int terrainRate() {
    if (gWorldSky.load(std::memory_order_relaxed) == 0 || gVrsOk.load(std::memory_order_relaxed) != 1 || rf::pano::capturing()) return 0;
    int const pin = gBlockResPin.load(std::memory_order_relaxed);
    return pin >= 0 ? pin : gUi.lookRes;
}
bool replacing() { return (gUi.replace && gActive.load(std::memory_order_relaxed) && !gBroken) || gWorldSky.load(std::memory_order_relaxed) != 0; }   // a sky of ours takes the game's place
bool fxOn() { return gWorldSky.load(std::memory_order_relaxed) != 0 || gBlurOnly.load(std::memory_order_relaxed); }                                  // the World FX pass has work (a look, or the blur alone)
bool wanted() { return replacing() || gBlurOnly.load(std::memory_order_relaxed); }
bool wantRoot() { return wanted() && (gPictureOn.load(std::memory_order_relaxed) || fxOn()); }
bool hideClouds() { return gUi.hideClouds || gWorldSky.load(std::memory_order_relaxed) != 0; }
bool hideGameRain() { return gOwnRain.load(std::memory_order_relaxed) || gStormLive.load(std::memory_order_relaxed); }

namespace {
bool drawPicture(ID3D12GraphicsCommandList* list, GameState const& st, Calls const& calls, ID3D12Device* dev, GamePso const& g,
                 BfSkyFrameV1 const& h);
} // namespace

// ---- the match (Bedrock Forge MatchFx, BF_GetMatchFx): must match src/client/MatchFx.h in Bedrock Forge
namespace {
struct BfMatchTeamV1 { float pos[3]; float col[3]; uint32_t alive; int64_t changedMs; };
struct BfMatchEventV1 { int32_t x, y, z; uint32_t kind; int64_t atMs; float col[4]; uint32_t seed; uint32_t floorDy; };
struct BfMatchFxV1 {
    uint32_t size, version, active, frame;
    float phase, phaseTarget, timeOfDay;
    uint32_t bedsBroken;
    int64_t nowMs;
    uint32_t nTeams, nEvents;
    BfMatchTeamV1 teams[16];
    BfMatchEventV1 events[256];
    struct TeamEx { float threat; uint32_t elim; uint32_t mine; int64_t elimMs; float vis[3]; float yaw; uint32_t hasVis; } teamEx[16]; // v3, v4
    struct Proj { uint32_t kind, n; int64_t lastMs; float col[3]; float pts[12][4]; } proj[16]; // v5
    struct Skin { uint32_t gen, ok; uint8_t px[64 * 64 * 4]; } skins[16]; // v6: classic 64x64 skins (kill events: floorDy = slot + 1)
    uint32_t mySkin; // v6: your own skin's slot + 1 (0 = none)
    float hp, hpMax; uint32_t streak, pad7; int64_t beatMs, killMs; // v7: you (health, kills this life, the heartbeat BF plays)
    float mapTint[4]; char mapName[32]; // v8: the map's theme tint (rgb, strength) and its name
};
constexpr size_t kMatchV5Size = offsetof(BfMatchFxV1, skins);
constexpr size_t kMatchV6Size = offsetof(BfMatchFxV1, mySkin) + sizeof(uint32_t);
constexpr size_t kMatchV7Size = offsetof(BfMatchFxV1, mapTint);
using MatchGet = BfMatchFxV1 const* (*)();
using MatchUse = void (*)(int);
using MatchPreview = void (*)(float);
struct MatchCb {
    float m0[4]; float tPos[16][4]; float tCol[16][4]; float eA[8][4]; float eB[8][4]; float eC[8][4];
    float m1[4]; float tAge[16][4]; float trMin[4], trMax[4]; float gA[48][4]; float gB[48][4];
    float bVis[16][4]; // the server's bed model per team: xyz feet (world), w = yaw (radians); w = -100: none
    float fallen[24][4]; // the fallen: one star per final kill this match - xyz = sky direction, w = age (s); m0.y... count in m2.x
    float m2[4];
    float gColF[24][4]; // their colours
    float pInfo[8][4];  // projectile trails: rgb = team colour, w = kind (0 none) + 8 * points
    float pPts[8][12][4]; // their points, newest first: xyz world, w = seconds ago
    float m3[4];          // you: x = health 0..1 (-1 unknown), y = heartbeat 0..1, z = kill run 0..1, w = seconds since your last kill
    float m4[4];          // x = fireworks shells in fwS
    float fwS[40][3][4];  // the shells in the air this frame (fwcpu::shells)
};
static_assert(sizeof(MatchCb) == (57 + 1 + 16 + 2 + 96 + 16 + 24 + 1 + 24 + 8 + 96 + 1 + 1 + 120) * 16 && sizeof(MatchCb) <= 8192, "cbuffer M layout");
BfMatchFxV1 const* gSkinSrc = nullptr; // skins to upload (drawWorldFxPass)
struct MatchFrame { float phase = 0; MatchCb cb{}; int beds = 0; float bedMinY = 0, bedCx = 0, bedCz = 0; };
std::mutex  gMatchMutex;
MatchFrame  gMatch;
int64_t     gMatchAt = -1;
std::string gMatchStatus = "Bedrock Forge not found (living sky stays golden)";
MatchPreview gMatchPreview = nullptr;
void matchFns(MatchGet& g, MatchUse& u) {
    static MatchGet sg = nullptr;
    static MatchUse su = nullptr;
    static int      delay = 0;
    if (!sg && delay-- <= 0) {
        delay = 240;
        if (HMODULE m = GetModuleHandleW(L"BedrockForgeCore.dll")) {
            sg = reinterpret_cast<MatchGet>(reinterpret_cast<void*>(GetProcAddress(m, "BF_GetMatchFx")));
            su = reinterpret_cast<MatchUse>(reinterpret_cast<void*>(GetProcAddress(m, "BF_MatchFxConsumer")));
            gMatchPreview = reinterpret_cast<MatchPreview>(reinterpret_cast<void*>(GetProcAddress(m, "BF_MatchFxPreview")));
        }
    }
    g = sg, u = su;
}
int64_t steadyMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
} // namespace
// Glass Body (GlassArmor.cpp): the players' skins BF has grabbed (read-only views of BF's own memory; null = empty slot)
int bfSkins(BfSkinView out[16]) {
    MatchGet get; MatchUse use;
    matchFns(get, use);
    BfMatchFxV1 const* b = get ? get() : nullptr;
    if (!b || b->version < 6 || b->size < kMatchV6Size) return -1;
    for (int i = 0; i < 16; ++i) out[i] = {b->skins[i].ok ? b->skins[i].px : nullptr, b->skins[i].gen};
    return b->mySkin <= 16 ? int(b->mySkin) : 0;
}
// once per frame (cheap after the first call): the match as the World FX shaders want it
// F6 "Test kill": a fake kill 6 blocks in front of you (normal / final kill alternate)
std::atomic<int> gTestKillReq{0};
struct TestKill { float p[3]; int64_t at = -100000; int kind = 3; } gTestKill;
void testKill() {   // set right here from the latest camera (the pass may not run at all until a moment is live: Living Skies)
    auto const snap = rf::lyrics::camera();
    if (!snap.valid) { ++gTestKillReq; return; }
    for (int a = 0; a < 3; ++a) gTestKill.p[a] = float(snap.pos[a]) + snap.forward[a] * 6.0f;
    gTestKill.p[1] = float(snap.pos[1]) - 1.62f;
    gTestKill.kind = gTestKill.kind == 3 ? 4 : 3;
    gTestKill.at = steadyMs();
}
std::atomic<int> gTestImpactReq{0};
struct TestImpact { float p[3]; int64_t at = -100000; } gTestImpact;
void testImpact() {
    auto const snap = rf::lyrics::camera();
    if (!snap.valid) { ++gTestImpactReq; return; }
    for (int a = 0; a < 3; ++a) gTestImpact.p[a] = float(snap.pos[a]) + snap.forward[a] * 3.0f;
    gTestImpact.p[1] = float(snap.pos[1]) - 1.62f;
    gTestImpact.at = steadyMs();
}
std::atomic<int64_t> gTestWinAt{-1000000};
void testVictory() { gTestWinAt = steadyMs(); }
std::atomic<int64_t> gTestVitalsAt{-1000000};
void testVitals() { gTestVitalsAt = steadyMs(); }
// F6 "Test bed": a bed 3 blocks in front of you, lying towards you, that plays its life: 10 s standing, 10 s under
// attack, then it breaks (any world - for judging the cosmetic beds without a match)
std::atomic<int> gTestBedReq{0};
// The light of the victory fireworks on the world (shaders/fireworks.hlsli fwLight, same numbers): the sum of every
// burning shell. It is one value per frame, so it is worked out here once instead of in every pixel of the world.
namespace fwcpu {
float H(float x) { float v = std::sin(x * 12.9898f + 4.1414f) * 43758.5453f; return v - std::floor(v); }
float T0(int b) { return b < 24 ? 0.55f + float(b >> 1) * 0.56f : (b < 47 ? 7.35f + float(b - 24) * 0.15f : 10.95f + float(b - 47) * 0.035f); }
constexpr int   kBodyType[12] = {0, 0, 4, 1, 0, 2, 1, 5, 0, 4, 3, 2};
constexpr int   kBodyTier[12] = {0, 1, 1, 2, 0, 2, 1, 0, 1, 2, 0, 2};
constexpr float kLife[7] = {2.4f, 2.9f, 4.4f, 3.2f, 2.3f, 3.5f, 1.9f};
float smooth(float e0, float e1, float x) { float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }
void light(float age, float const srgb[3], float seed, float out[3]) {
    float team[3], mx = 0.05f;
    for (int k = 0; k < 3; ++k) { team[k] = std::pow(std::max(srgb[k], 0.0f), 2.2f); mx = std::max(mx, team[k]); }
    for (int k = 0; k < 3; ++k) team[k] /= mx;
    out[0] = out[1] = out[2] = 0.0f;
    for (int b = 0; b < 52; ++b) {
        float const a0 = age - T0(b) - 0.55f;
        if (a0 < -0.25f || a0 > 4.8f) continue;
        float const sb = seed * 0.0013f + float(b) * 1.731f;
        int const pr = b >> 1;
        float const sp = seed * 0.0013f + float(pr) * 3.117f;
        float t0 = T0(b);
        int type, tier;
        if (b < 24) { type = kBodyType[pr]; tier = kBodyTier[pr]; t0 += H(sp) * 0.16f + ((b & 1) ? 0.06f : 0.0f); }
        else if (b < 47) {
            float const hh = H(sb + 5.0f);
            type = hh < 0.50f ? 2 : (hh < 0.80f ? 0 : (hh < 0.86f ? 3 : (hh < 0.95f ? 1 : 5)));
            tier = type == 2 ? (H(sb + 6.0f) < 0.6f ? 2 : 1) : (type == 3 ? 0 : (H(sb + 6.0f) < 0.5f ? 1 : 0));
            t0 += H(sb) * 0.05f;
        } else { type = 2; tier = 2; }
        float const hv = H(sb + 3.0f);
        float R = tier == 0 ? 0.105f + 0.04f * hv : (tier == 1 ? 0.17f + 0.05f * hv : 0.25f + 0.07f * hv);
        if (type == 2) R *= 1.15f;
        if (b >= 47) R = 0.34f;
        float const a = age - (t0 + 0.55f);
        if (a <= 0.0f) continue;
        float const life = kLife[type];
        float const glow = 2.4f * std::exp(-a * 5.5f) + (type == 2 ? 0.62f : 0.42f) * smooth(life, life * 0.5f, a) * smooth(0.0f, 0.25f, a);
        float col[3];
        if (type == 2 || type == 5 || type == 6) { col[0] = 1.25f; col[1] = 0.70f; col[2] = 0.22f; }
        else if (type == 3) { col[0] = 1.0f; col[1] = 0.96f; col[2] = 0.88f; }
        else {
            int const v = b % 4;
            float c[3];
            for (int k = 0; k < 3; ++k) {
                float const gbr = team[(k + 1) % 3], brg = team[(k + 2) % 3];
                c[k] = v == 1 ? team[k] + (gbr - team[k]) * 0.26f : (v == 3 ? team[k] + (brg - team[k]) * 0.26f : team[k]);
            }
            float const m = std::max(std::max(c[0], std::max(c[1], c[2])), 0.05f);
            for (int k = 0; k < 3; ++k) col[k] = c[k] / m * 1.15f;
        }
        for (int k = 0; k < 3; ++k) out[k] += col[k] * glow * (R / 0.2f);
    }
    float const as0 = age - 8.1f;
    if (as0 > 0.0f && as0 < 3.6f)
        for (int si = 0; si < 12; ++si) {
            float const as = as0 - (float(si) * 0.24f + H(seed * 0.0017f + float(si) * 2.3f) * 0.1f);
            if (as > 0.0f && as < 0.6f) { float const k = 3.0f * std::exp(-as * 12.0f); out[0] += 1.0f * k; out[1] += 0.96f * k; out[2] += 0.88f * k; }
        }
}
// The shells in the air at this moment, set up once per frame for every sky pixel (fireworks.hlsli fwShellKind /
// fwShellDir / fwColour / fwGlow, same numbers): the shader then only loops over these instead of all 52 with their
// hashes and trig. out[i] = {dir.xyz, R}, {colour, glow}, {a, type, draw seed, hash}. Returns how many.
constexpr int kFwMaxShells = 26;   // at once (was 40)
int shells(float age, float const srgb[3], float seed, float yaw, float (*out)[3][4], int maxN) {
    float team[3], mx = 0.05f;
    for (int k = 0; k < 3; ++k) { team[k] = std::pow(std::max(srgb[k], 0.0f), 2.2f); mx = std::max(mx, team[k]); }
    for (int k = 0; k < 3; ++k) team[k] /= mx;
    int n = 0;
    // two passes: shells still bursting / burning first, then the fading glitter while there is room - at the finale's
    // peak (~70 FPS at 4K with every shell in the air) the oldest glitter is what gives way
    for (int pass = 0; pass < 2; ++pass)
    for (int b = 0; b < 52 && n < maxN; ++b) {
        float const a0 = age - T0(b) - 0.55f;
        if (a0 < -0.80f || a0 > 7.5f) continue;
        float const sb = seed * 0.0013f + float(b) * 1.731f;
        int const pr = b >> 1;
        float const sp = seed * 0.0013f + float(pr) * 3.117f;
        float t0 = T0(b);
        int type, tier;
        if (b < 24) { type = kBodyType[pr]; tier = kBodyTier[pr]; t0 += H(sp) * 0.16f + ((b & 1) ? 0.06f : 0.0f); }
        else if (b < 47) {
            float const hh = H(sb + 5.0f);
            type = hh < 0.50f ? 2 : (hh < 0.80f ? 0 : (hh < 0.86f ? 3 : (hh < 0.95f ? 1 : 5)));
            tier = type == 2 ? (H(sb + 6.0f) < 0.6f ? 2 : 1) : (type == 3 ? 0 : (H(sb + 6.0f) < 0.5f ? 1 : 0));
            t0 += H(sb) * 0.05f;
        } else { type = 2; tier = 2; }
        float const hv = H(sb + 3.0f);
        float R = tier == 0 ? 0.105f + 0.04f * hv : (tier == 1 ? 0.17f + 0.05f * hv : 0.25f + 0.07f * hv);
        if (type == 2) R *= 1.15f;
        if (b >= 47) R = 0.34f;
        float const a = age - (t0 + 0.55f);
        float const life = kLife[type];
        if (a < -0.56f || a > life + 3.0f) continue;
        if ((a > life + 0.4f) != (pass == 1)) continue;
        // direction
        float const side = (b & 1) ? 1.0f : -1.0f;
        float az = b < 24 ? side * (0.15f + (tier == 2 ? 0.34f : 0.62f) * H(sp + 1.0f))
                 : (b < 47 ? (H(sb + 2.0f) - 0.5f) * 2.5f : (float(b - 47) - 2.0f) * 0.36f + (H(sb + 2.0f) - 0.5f) * 0.08f);
        float el = tier == 0 ? 0.13f + 0.05f * hv : (tier == 1 ? 0.25f + 0.09f * hv : 0.40f + 0.10f * hv);
        if (b >= 47) el = 0.50f + 0.05f * hv;
        az += yaw;
        // colour + glow
        float col[3];
        if (type == 2 || type == 5 || type == 6) { col[0] = 1.25f; col[1] = 0.70f; col[2] = 0.22f; }
        else if (type == 3) { col[0] = 1.0f; col[1] = 0.96f; col[2] = 0.88f; }
        else {
            int const v = b % 4;
            float c[3];
            for (int k = 0; k < 3; ++k) {
                float const gbr = team[(k + 1) % 3], brg = team[(k + 2) % 3];
                c[k] = v == 1 ? team[k] + (gbr - team[k]) * 0.26f : (v == 3 ? team[k] + (brg - team[k]) * 0.26f : team[k]);
            }
            float const m = std::max(std::max(c[0], std::max(c[1], c[2])), 0.05f);
            for (int k = 0; k < 3; ++k) col[k] = c[k] / m * 1.15f;
        }
        float const glow = a <= 0.0f ? 0.0f
            : 2.4f * std::exp(-a * 5.5f) + (type == 2 ? 0.62f : 0.42f) * smooth(life, life * 0.5f, a) * smooth(0.0f, 0.25f, a);
        auto& o = out[n++];
        o[0][0] = std::cos(az) * std::cos(el); o[0][1] = std::sin(el); o[0][2] = std::sin(az) * std::cos(el); o[0][3] = R;
        o[1][0] = col[0]; o[1][1] = col[1]; o[1][2] = col[2]; o[1][3] = glow;
        o[2][0] = a; o[2][1] = float(type); o[2][2] = seed * 0.011f + float(b) * 7.77f; o[2][3] = H(float(b));
    }
    return n;
}
} // namespace fwcpu

std::atomic<float> gViewYaw{0.0f};   // where the camera looks (atan2(forward.z, forward.x)), for the fireworks
struct TestBed { float p[3]; float yaw = 0; int64_t at = -1000000; } gTestBed;
void testBed() { ++gTestBedReq; }
// death scenes: each kill gets one, dealt from a shuffled bag of all of them (a new shuffle when it runs out, never
// the same one twice in a row). 0-6 LyricsFlow's death animations (by 374m); 7-11 Finishers (by akeresmods): First
// Finisher, Shield Counter, Headbutt, Kick, Ultimate Attack; 12 Ragdollified (by raiiiden); 13 Sable Ragdolls (by
// Leonardoinc22) - all used with their authors' permission (shaders/death_scenes*.hlsli)
// 14-62 Finishers 2 (by kyryi / dulimo): its 40 death effects and 9 specials; 63-79 Epic Fight's signature skills (by
// Yesman and team) - also used with their authors' permission
// 80-83 Bedrock Forge originals: Shatter, Light Pillar, Constellation, Afterglow (scene codes 82-85; picked from the 4 previews -
// Afterglow left out)
constexpr int kDeathScenes = 84;   // in the bag / the F6 list; 12 and 13 each have two variants (scene codes 12-15)
static int deathSceneFor(uint64_t key) {
    static uint64_t keys[32]{}; static int vals[32]{}; static int nk = 0;
    for (int i = 0; i < 32; ++i) if (keys[i] == key && key) return vals[i];
    static int bag[kDeathScenes]; static int left = 0, last = -1;
    static uint32_t rng = 0x9E3779B9u ^ uint32_t(steadyMs());
    auto rnd = [&] { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; };
    if (left == 0) {
        for (int i = 0; i < kDeathScenes; ++i) bag[i] = i;
        for (int i = kDeathScenes - 1; i > 0; --i) std::swap(bag[i], bag[rnd() % uint32_t(i + 1)]);
        if (bag[kDeathScenes - 1] == last) std::swap(bag[kDeathScenes - 1], bag[0]);   // the next one dealt is bag[left - 1]
        left = kDeathScenes;
    }
    int const v = bag[--left];
    last = v;
    keys[nk % 32] = key; vals[nk % 32] = v; ++nk;
    return v;
}
// the scene code the shader draws: Ragdollified (12) and Sable Ragdolls (13) each come in two baked variants - the
// CPU picks one, so the sounds (DeathSounds.cpp) land with what is drawn: 12 melee / 13 side, 14 slump / 15 roll
static int deathSceneCode(int scene, uint64_t key) {
    uint32_t const h = uint32_t((key * 0x9E3779B97F4A7C15ull) >> 40);
    if (scene == 12) return 12 + int(h % 100u >= 55u);
    if (scene == 13) return 14 + int(h & 1u);
    if (scene >= 14) return scene + 2;   // Finishers 2: codes 16-64, Epic Fight: 65-81, originals 82-85
    return scene;
}
// where the camera looked when a kill came (the finishers lay the pair out side-on to it); kept per kill so the scene
// doesn't swing round as you turn
static float killYawFor(uint64_t key) {
    static uint64_t keys[32]{}; static float vals[32]{}; static int nk = 0;
    for (int i = 0; i < 32; ++i) if (keys[i] == key && key) return vals[i];
    float const y = gViewYaw.load(std::memory_order_relaxed);
    keys[nk % 32] = key; vals[nk % 32] = y; ++nk;
    return y;
}
std::wstring wfxConfigFile(wchar_t const* name); // config/<name> next to the World FX logs (empty until known)
static MatchFrame matchFrame(WorldFxLook const& look) {
    int64_t const now = steadyMs();
    std::lock_guard l(gMatchMutex);
    if (gMatchAt >= 0 && now - gMatchAt < 4) return gMatch;
    gMatchAt = now;
    MatchFrame f;
    MatchGet get; MatchUse use;
    matchFns(get, use);
    BfMatchFxV1 const* b = get ? get() : nullptr;
    bool const ok = b && b->version >= 5 && b->size >= kMatchV5Size;
    bool const v6 = ok && b->version >= 6 && b->size >= kMatchV6Size;
    bool const v7 = ok && b->version >= 7 && b->size >= kMatchV7Size;
    bool const v8 = ok && b->version >= 8 && b->size >= sizeof(BfMatchFxV1);
    gSkinSrc = v6 ? b : nullptr;
    // 2: we draw the beds. With a World FX sky always; with any other sky (Living Skies, vanilla) the match-only pass
    //    draws the "Your Figura" bed (Fernando 2026-12-25: the stick figure bed was gone on Hive once the sky was not
    //    Cloud Sea). The Novak bed is lit by the World FX look, so it stays with those skies.
    bool const bedsAnySky = look.bedStyle == 1 && !rf::lab::clean() && gWsTexUp.load() && gWsHeap;
    if (use) use((look.living && ok && gWorldSky.load() != 0 ? 1 : 0) | (look.beds && ok && (gWorldSky.load() != 0 || bedsAnySky) ? 2 : 0));
    if (gMatchPreview) gMatchPreview(look.phase); // the game's time of day follows the preview too
    if (ok) {
        f.phase = look.living ? std::clamp(b->phase, 0.0f, 2.0f) : 0.0f;
        uint32_t nt = std::min<uint32_t>(b->nTeams, 16), k = 0;
        for (uint32_t i = 0; i < nt; ++i) {
            auto const& t = b->teams[i];
            float const a = float(now - t.changedMs) / 1000.0f;
            float st = 0, fl = 0;
            if (t.alive) st = std::clamp(a / 1.5f, 0.0f, 1.0f);
            else {
                st = std::max(0.0f, 1.0f - a / 1.4f) * (0.75f + 0.25f * std::sin(a * 41.0f)); // the light gutters out
                fl = a < 0.18f ? a / 0.18f : std::exp(-(a - 0.18f) * 3.2f);
            }
            auto const& x = b->teamEx[i];
            auto& c = f.cb;
            std::memcpy(c.tPos[k], t.pos, 12); c.tPos[k][3] = st;
            std::memcpy(c.tCol[k], t.col, 12); c.tCol[k][3] = fl;
            c.tAge[k][0] = t.alive ? -1.0f : a;
            c.tAge[k][1] = x.threat;                                                            // enemies at this bed
            c.tAge[k][2] = x.elim ? std::clamp(float(now - x.elimMs) / 4000.0f, 0.0f, 1.0f) : 0.0f; // the island going dark
            c.tAge[k][3] = x.mine ? 1.0f : 0.0f;
            // the last place we saw this team's bed model, so the bed can play its fall for a moment after it breaks
            static float lastVis[16][4]; static bool lastOk[16];
            if (x.hasVis && t.alive) {
                std::memcpy(c.bVis[k], x.vis, 12); c.bVis[k][3] = x.yaw * 3.14159265f / 180.0f;
                std::memcpy(lastVis[i & 15], c.bVis[k], 16); lastOk[i & 15] = true;
            } else if (!t.alive && lastOk[i & 15] && a >= 0.0f && a < 3.0f) std::memcpy(c.bVis[k], lastVis[i & 15], 16);
            else { c.bVis[k][3] = -100.0f; if (t.alive) lastOk[i & 15] = false; }
            ++k;
        }
        f.cb.m0[0] = float(k);
        // the map, from its beds (every Bed Wars island has one): the cloud deck goes under the lowest island
        for (uint32_t i = 0; i < nt; ++i) {
            auto const& t = b->teams[i];
            f.bedMinY = f.beds ? std::min(f.bedMinY, t.pos[1]) : t.pos[1];
            f.bedCx += t.pos[0], f.bedCz += t.pos[2], ++f.beds;
        }
        if (f.beds) f.bedCx /= float(f.beds), f.bedCz /= float(f.beds);
        // the newest block events that are still playing (8 at most)
        uint32_t ne = 0;
        uint32_t const total = b->nEvents;
        // the fallen: every final kill this match leaves a star in its team colour (they gather as the match goes on)
        {
            static uint32_t seenTo = 0;
            struct Star { float d[3]; float col[3]; int64_t at; };
            static std::vector<Star> stars;
            if (total < seenTo) { stars.clear(); seenTo = 0; }            // a new match (BF reset its events)
            for (uint32_t j = seenTo; j < total; ++j) {
                if (total - j > 256) continue;
                auto const& e = b->events[j % 256];
                if (e.kind != 4 || stars.size() >= 24) continue;
                float const h1v = float((e.seed * 2654435761u) % 10007u) / 10007.0f, h2v = float((e.seed * 40503u) % 9973u) / 9973.0f;
                float const az = h1v * 6.2831853f, el = 0.30f + 0.75f * h2v;   // high in the sky
                Star st{{std::cos(az) * std::cos(el), std::sin(el), std::sin(az) * std::cos(el)}, {e.col[0], e.col[1], e.col[2]}, e.atMs};
                stars.push_back(st);
            }
            seenTo = total;
            auto& c = f.cb;
            uint32_t ns = 0;
            for (auto const& st : stars) {
                std::memcpy(c.fallen[ns], st.d, 12); c.fallen[ns][3] = float(now - st.at) / 1000.0f;
                c.gColF[ns][0] = st.col[0], c.gColF[ns][1] = st.col[1], c.gColF[ns][2] = st.col[2], c.gColF[ns][3] = 1;
                ++ns;
            }
            c.m2[0] = float(ns);
        }
        for (uint32_t j = 0; j < 256 && j < total && ne < 8; ++j) {
            auto const& e = b->events[(total - 1 - j) % 256];
            float const age = float(now - e.atMs) / 1000.0f * look.slow;   // F6 review: slow motion
            if (age < 0) continue;
            if (age > 16.0f) break; // older ones are older still (a win's fireworks run 15.5 s)
            if ((e.kind == 2 && age > 0.72f) || (e.kind == 1 && age > 2.4f) || (e.kind == 3 && age > 4.8f) || (e.kind == 4 && age > 4.8f) ||
                (e.kind == 5 && age > 1.6f) || (e.kind == 6 && age > 15.5f) || (e.kind == 7 && age > 0.7f) || (e.kind == 8 && age > 0.55f) || (e.kind == 9 && age > 0.8f) || (e.kind == 10 && age > 0.9f) || e.kind > 10) continue;
            if (e.kind == 9) continue;   // footstep ripples: gone (seen on Hive: a pink flash across the ground with every step)
            if (e.kind == 10) continue;  // generator pulses: gone too (seen on Hive: a pink flash every time a generator drops)
            if (e.kind >= 3 && e.kind <= 8 && !look.kills) continue;   // kill / respawn moments: off until redone (F6 'Kill moments')
            if (e.kind >= 3) f.cb.m1[2] = 1.0f;
            auto& c = f.cb;
            c.eA[ne][0] = float(e.x); c.eA[ne][1] = float(e.y); c.eA[ne][2] = float(e.z); c.eA[ne][3] = age;
            std::memcpy(c.eB[ne], e.col, 12); c.eB[ne][3] = float(e.kind);
            c.eC[ne][0] = float(e.seed % 100000u);
            c.eC[ne][1] = e.kind == 8 ? float(e.floorDy) * 0.1f : (e.floorDy > 64 ? -1.0f : float(e.floorDy));   // hits: view yaw
            c.eC[ne][2] = e.col[3];   // hits: 2 you were hit, 1 your hit, 0 someone else's
            if (e.kind == 3 || e.kind == 4) {
                uint64_t const key = uint64_t(e.atMs) * 31u + uint64_t(e.seed);
                int const sc = deathSceneCode(look.deathScene >= 0 ? look.deathScene : deathSceneFor(key), key);
                c.eC[ne][1] = killYawFor(key);
                float const kp[3] = {float(e.x) + 0.5f, float(e.y), float(e.z) + 0.5f};
                rf::deathsfx::onKill(key, sc, age, kp, look.killSfx);
                uint32_t const slot1 = v6 && e.floorDy >= 1 && e.floorDy <= 16 && b->skins[e.floorDy - 1].ok ? e.floorDy : 0;
                c.eC[ne][3] = float(sc) + 128.0f * float(slot1);   // scene (0..127) + the victim's skin slot
                // the phantoms (Finishers / Epic Fight killers) wear your own skin, when Bedrock Forge sent it
                c.eC[ne][2] = float(v6 && b->mySkin >= 1 && b->mySkin <= 16 && b->skins[b->mySkin - 1].ok ? b->mySkin : 0);
            } else if (e.kind == 6) {   // the fireworks go up where you were looking when the win came, and stay there
                static int64_t winAt = -1; static float winYaw = 0.0f;
                if (winAt != e.atMs) { winAt = e.atMs; winYaw = gViewYaw.load(std::memory_order_relaxed); }
                c.eC[ne][3] = winYaw;
                fwcpu::light(age, e.col, c.eC[ne][0], c.eA[ne]);   // the show's light on the world, once per frame
                if (c.m4[0] == 0.0f) c.m4[0] = float(fwcpu::shells(age, e.col, c.eC[ne][0], winYaw, c.fwS, fwcpu::kFwMaxShells));
            } else c.eC[ne][3] = 0.0f;
            ++ne;
        }
        if (float const ta = float(now - gTestKill.at) / 1000.0f * look.slow; ta >= 0.0f && ta < 4.8f && ne < 8) {
            auto& c = f.cb;
            c.eA[ne][0] = std::floor(gTestKill.p[0]); c.eA[ne][1] = std::floor(gTestKill.p[1]); c.eA[ne][2] = std::floor(gTestKill.p[2]); c.eA[ne][3] = ta;
            c.eB[ne][0] = 0.30f; c.eB[ne][1] = 0.62f; c.eB[ne][2] = 1.0f; c.eB[ne][3] = float(gTestKill.kind);
            c.eC[ne][0] = 4242.0f; c.eC[ne][1] = killYawFor(uint64_t(gTestKill.at) + 7u);
            int const tsc = deathSceneCode(look.deathScene >= 0 ? look.deathScene : deathSceneFor(uint64_t(gTestKill.at) + 7u), uint64_t(gTestKill.at) + 7u);
            float const tkp[3] = {std::floor(gTestKill.p[0]) + 0.5f, std::floor(gTestKill.p[1]), std::floor(gTestKill.p[2]) + 0.5f};
            rf::deathsfx::onKill(uint64_t(gTestKill.at) + 7u, tsc, ta, tkp, look.killSfx);
            c.eC[ne][3] = float(tsc) + 128.0f * float(v6 && b->mySkin >= 1 && b->mySkin <= 16 && b->skins[b->mySkin - 1].ok ? b->mySkin : 0);
            c.eC[ne][2] = float(v6 && b->mySkin >= 1 && b->mySkin <= 16 && b->skins[b->mySkin - 1].ok ? b->mySkin : 0);
            f.cb.m1[2] = 1.0f;
            ++ne;
        }
        if (float const ti = float(now - gTestImpact.at) / 1000.0f * look.slow; ti >= 0.0f && ti < 0.55f && ne < 8) {   // F6: a crit lands
            auto& c = f.cb;
            c.eA[ne][0] = std::floor(gTestImpact.p[0]); c.eA[ne][1] = std::floor(gTestImpact.p[1]); c.eA[ne][2] = std::floor(gTestImpact.p[2]); c.eA[ne][3] = ti;
            c.eB[ne][0] = 1.0f; c.eB[ne][1] = 1.0f; c.eB[ne][2] = 1.0f; c.eB[ne][3] = 8.0f;
            c.eC[ne][0] = 4343.0f; c.eC[ne][1] = 0.0f; c.eC[ne][2] = 1.25f; c.eC[ne][3] = 0.0f;
            f.cb.m1[2] = 1.0f;
            ++ne;
        }
        if (float const tw = float(now - gTestWinAt.load()) / 1000.0f * look.slow; tw >= 0.0f && tw < 15.5f && ne < 8) {
            auto& c = f.cb;
            static int64_t testAt = -1; static float testYaw = 0.0f;
            if (testAt != gTestWinAt.load()) { testAt = gTestWinAt.load(); testYaw = gViewYaw.load(std::memory_order_relaxed); }
            c.eA[ne][3] = tw; c.eB[ne][0] = 0.30f; c.eB[ne][1] = 0.62f; c.eB[ne][2] = 1.0f; c.eB[ne][3] = 6.0f; c.eC[ne][0] = 777.0f;
            c.eC[ne][3] = testYaw;
            fwcpu::light(tw, c.eB[ne], c.eC[ne][0], c.eA[ne]);
            if (c.m4[0] == 0.0f) c.m4[0] = float(fwcpu::shells(tw, c.eB[ne], c.eC[ne][0], testYaw, c.fwS, fwcpu::kFwMaxShells));
            f.cb.m1[2] = 1.0f;
            ++ne;
        }
        f.cb.m0[1] = float(ne);
        // fresh blocks for the trails: the newest 48 placements younger than 9 s
        uint32_t ng = 0;
        float    lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
        for (uint32_t j = 0; j < 256 && j < total && ng < 48; ++j) {
            auto const& e = b->events[(total - 1 - j) % 256];
            float const age = float(now - e.atMs) / 1000.0f * look.slow;
            if (age > 9.0f) break;
            if (e.kind != 2 || age < 0) continue;
            auto& c = f.cb;
            c.gA[ng][0] = float(e.x); c.gA[ng][1] = float(e.y); c.gA[ng][2] = float(e.z); c.gA[ng][3] = age;
            std::memcpy(c.gB[ng], e.col, 12);
            float const p[3] = {float(e.x), float(e.y), float(e.z)};
            for (int a = 0; a < 3; ++a) lo[a] = std::min(lo[a], p[a]), hi[a] = std::max(hi[a], p[a] + 1.0f);
            ++ng;
        }
        // the fuse: each fresh block is stitched to the block placed just before it next to it (a bridge being built,
        // 0.03-0.6 s apart, sharing a face). gB.w = side the stitch comes from (1..6: -x +x -y +y -z +z, 0 none)
        // + 8 * its place along the chain (the pulse runs down the chain at the builder's pace)
        {
            auto& c = f.cb;
            int prev[48]; int chainN[48];
            for (uint32_t i = 0; i < ng; ++i) {
                prev[i] = -1; float bestGap = 1e9f;
                for (uint32_t k = 0; k < ng; ++k) {
                    float const gap = c.gA[k][3] - c.gA[i][3];             // older by
                    if (k == i || gap < 0.03f || gap > 0.6f) continue;
                    int const dx = int(c.gA[i][0] - c.gA[k][0]), dy = int(c.gA[i][1] - c.gA[k][1]), dz = int(c.gA[i][2] - c.gA[k][2]);
                    if (std::abs(dx) + std::abs(dy) + std::abs(dz) != 1) continue;
                    if (gap < bestGap) bestGap = gap, prev[i] = int(k);
                }
            }
            for (uint32_t i = 0; i < ng; ++i) { // chain position: steps back to the start (bounded)
                int n = 0, q = prev[i];
                while (q >= 0 && n < 64) ++n, q = prev[q];
                chainN[i] = n;
            }
            for (uint32_t i = 0; i < ng; ++i) {
                int side = 0;
                if (prev[i] >= 0) {
                    int const k = prev[i];
                    int const dx = int(c.gA[i][0] - c.gA[k][0]), dy = int(c.gA[i][1] - c.gA[k][1]), dz = int(c.gA[i][2] - c.gA[k][2]);
                    side = dx < 0 ? 2 : dx > 0 ? 1 : dy < 0 ? 4 : dy > 0 ? 3 : dz < 0 ? 6 : 5;   // the face toward the previous block
                }
                c.gB[i][3] = float(side + 8 * chainN[i]);
            }
        }
        // projectile trails (the 8 most recently seen)
        {
            uint32_t np = 0;
            for (uint32_t i = 0; i < 16 && np < 8; ++i) {
                auto const& pr = b->proj[i];
                if (!pr.kind || pr.n < 2 || now - pr.lastMs > 1500) continue;
                auto& c = f.cb;
                std::memcpy(c.pInfo[np], pr.col, 12);
                c.pInfo[np][3] = float(pr.kind + 8 * pr.n);
                float const extra = float(now - pr.lastMs) / 1000.0f - pr.pts[0][3]; // BF filled ages at its frame
                for (uint32_t j = 0; j < pr.n; ++j) { std::memcpy(c.pPts[np][j], pr.pts[j], 12); c.pPts[np][j][3] = pr.pts[j][3] + std::max(0.0f, extra); }
                ++np;
            }
            f.cb.m2[1] = float(np);
        }
        f.cb.m1[0] = float(ng);
        std::memcpy(f.cb.trMin, lo, 12); std::memcpy(f.cb.trMax, hi, 12);
        gMatchStatus = "phase " + std::to_string(b->phase).substr(0, 4) + " (target " + std::to_string(int(b->phaseTarget)) + "), beds " +
                       std::to_string(b->nTeams) + " (" + std::to_string(b->bedsBroken) + " broken), block events " + std::to_string(total);
    } else if (get) gMatchStatus = "Bedrock Forge match bridge is older than this RF (update Bedrock Forge)";
    if (look.phase >= 0) f.phase = std::clamp(look.phase, 0.0f, 2.0f);
    f.cb.m0[2] = look.teams;
    f.cb.m0[3] = look.shards;
    f.cb.m1[1] = look.waves;
    if (float const ta = float(now - gTestBed.at) / 1000.0f; ta >= 0.0f && ta < 27.0f && f.cb.m0[0] < 15.5f) {
        int const k = int(f.cb.m0[0]);
        auto& c = f.cb;
        std::memcpy(c.tPos[k], gTestBed.p, 12); c.tPos[k][3] = ta < 23.0f ? 1.0f : 0.0f;
        c.tCol[k][0] = 0.12f; c.tCol[k][1] = 0.38f; c.tCol[k][2] = 1.0f; c.tCol[k][3] = 0.0f;
        c.tAge[k][0] = ta < 23.0f ? -1.0f : ta - 23.0f;
        c.tAge[k][1] = ta > 10.0f && ta < 20.0f ? 1.0f : 0.0f;
        c.tAge[k][2] = 0.0f; c.tAge[k][3] = 1.0f;
        std::memcpy(c.bVis[k], gTestBed.p, 12); c.bVis[k][3] = gTestBed.yaw;
        c.m0[0] = float(k + 1);
    }
    f.cb.m1[3] = look.beds ? 1.0f : 0.0f;
    f.cb.m2[2] = float(look.bedStyle);
    {   // tension: the share of teams that are out (3+ teams known), eased so the world tightens over a few seconds
        static float gT = 0.0f; static int64_t gTAt = 0;
        int known = 0, out = 0;
        if (ok) for (uint32_t i = 0; i < std::min<uint32_t>(b->nTeams, 16); ++i) { ++known; out += b->teamEx[i].elim ? 1 : 0; }
        float const target = look.tension >= 0.0f ? look.tension : (known >= 3 ? std::clamp(float(out) / float(known - 1), 0.0f, 1.0f) : 0.0f);
        float const dt = gTAt ? std::clamp(float(now - gTAt) / 1000.0f, 0.0f, 0.2f) : 0.0f;
        gTAt = now;
        gT += (target - gT) * std::min(1.0f, dt * (look.tension >= 0.0f ? 6.0f : 0.45f));
        f.cb.m2[3] = look.living || look.tension >= 0.0f ? gT : 0.0f;
    }
    if (look.trails <= 0.0f) f.cb.m1[0] = 0;
    {   // you: kills this life -> warmth at the edges
        float hp = -1.0f, beat = 0.0f, run = 0.0f, sinceKill = 99.0f;
        if (v7 && b->hpMax > 0.0f && b->hp > 0.0f) {
            hp = std::clamp(b->hp / b->hpMax, 0.0f, 1.0f);
            if (b->beatMs > 0) {
                float const t = float(now - b->beatMs) / 1000.0f;   // lub ... dub
                beat = std::exp(-t * t * 90.0f) + 0.6f * std::exp(-(t - 0.20f) * (t - 0.20f) * 110.0f);
            }
            run = b->streak >= 2 ? std::clamp(float(b->streak - 1) / 4.0f, 0.0f, 1.0f) : 0.0f;
            if (b->killMs > 0) sinceKill = float(now - b->killMs) / 1000.0f;
        }
        if (float const tv = float(now - gTestVitalsAt.load()) / 1000.0f; tv >= 0.0f && tv < 10.0f) {   // F6 test
            run = 0.75f; sinceKill = std::fmod(tv, 3.0f);
        }
        hp = -1.0f, beat = 0.0f;   // the low-health edges are gone (Fernando didn't like them); only the kill run is drawn
        if (!look.vitals) hp = -1.0f, run = 0.0f;
        f.cb.m3[0] = hp; f.cb.m3[1] = std::min(beat, 1.0f); f.cb.m3[2] = run; f.cb.m3[3] = sinceKill;
    }
    {   // test teams for a single-player world: config/wfxteams.txt = "<teams> <beds broken> <teams out>" puts that many
        // teams in a ring round the camera (the first ones' beds broken / out, timed from when the file was written)
        static int64_t readAt = -100000; static int ft[3] = {0, 0, 0}; static int64_t since = 0;
        if (now - readAt > 1000) {
            readAt = now;
            int a = 0, b2 = 0, c2 = 0;
            std::wstring const fn = wfxConfigFile(L"wfxteams.txt");
            if (std::FILE* fp = fn.empty() ? nullptr : _wfopen(fn.c_str(), L"r")) {
                if (std::fscanf(fp, "%d %d %d", &a, &b2, &c2) != 3) a = 0;
                std::fclose(fp);
            }
            if (ft[0] != a || ft[1] != b2 || ft[2] != c2) since = now;
            ft[0] = a, ft[1] = b2, ft[2] = c2;
        }
        if (ft[0] >= 2) {
            static float const cols[8][3] = {{1, 0.1f, 0.1f}, {0.1f, 0.3f, 1}, {0.1f, 1, 0.2f}, {1, 0.9f, 0.1f}, {0.1f, 1, 1}, {1, 0.2f, 1}, {1, 1, 1}, {0.6f, 0.6f, 0.6f}};
            auto const snapT = rf::lyrics::camera();
            float const a = float(now - since) / 1000.0f, cam[3] = {float(snapT.pos[0]), float(snapT.pos[1]), float(snapT.pos[2])};
            int const n = std::min(ft[0], 8);
            for (int i = 0; i < n; ++i) {
                float const ang = 6.2832f * float(i) / float(n);
                auto& c = f.cb;
                c.tPos[i][0] = cam[0] + std::cos(ang) * 45.0f; c.tPos[i][1] = cam[1] - 2.0f; c.tPos[i][2] = cam[2] + std::sin(ang) * 45.0f;
                bool const broken = i < ft[1], out = i < ft[2];
                c.tPos[i][3] = broken ? 0.0f : 1.0f;
                std::memcpy(c.tCol[i], cols[i], 12); c.tCol[i][3] = 0.0f;
                c.bVis[i][3] = -100.0f; c.tAge[i][0] = broken ? a : -1.0f; c.tAge[i][1] = 0.0f; c.tAge[i][2] = out ? std::clamp(a / 4.0f, 0.0f, 1.0f) : 0.0f; c.tAge[i][3] = i == n - 1 ? 1.0f : 0.0f;
            }
            f.cb.m0[0] = float(n);
        }
    }
    {   // for the city: how many teams are still in (trMin.w) and how far you have fallen under the islands (trMax.w)
        int const nt = std::clamp(int(f.cb.m0[0]), 0, 16);
        int alive = 0; float yS = 0;
        for (int i = 0; i < nt; ++i) { alive += f.cb.tAge[i][2] < 0.5f; yS += f.cb.tPos[i][1]; }
        f.cb.trMin[3] = float(alive);
        auto const snapF = rf::lyrics::camera();
        f.cb.trMax[3] = nt > 0 && snapF.valid ? std::clamp((yS / float(nt) - 14.0f - float(snapF.pos[1])) / 30.0f, 0.0f, 1.0f) : 0.0f;
    }
    {   // the map's theme tint (m4.yzw, 1 = none): from BF (the Hive vote), or config/maptint.txt "r g b strength" to try one
        float t[4] = {1, 1, 1, 0};
        if (v8) std::memcpy(t, b->mapTint, 16);
        static int64_t readAt = -100000; static float ov[4] = {1, 1, 1, -1};
        if (now - readAt > 2000) {
            readAt = now; ov[3] = -1;
            if (std::FILE* fp = _wfopen(wfxConfigFile(L"maptint.txt").c_str(), L"r")) {
                if (std::fscanf(fp, "%f %f %f %f", &ov[0], &ov[1], &ov[2], &ov[3]) != 4) ov[3] = -1;
                std::fclose(fp);
            }
        }
        if (ov[3] >= 0) std::memcpy(t, ov, 16);
        float const k = std::clamp(t[3], 0.0f, 1.0f);
        for (int i = 0; i < 3; ++i) f.cb.m4[1 + i] = 1.0f + (std::clamp(t[i], 0.0f, 2.0f) - 1.0f) * k;
    }
    gMatch = f;
    return f;
}
std::string matchStatus() { std::lock_guard l(gMatchMutex); return gMatchStatus; }
// per-frame constant buffer ring (upload heap) for cbuffer M
constexpr UINT kMcbSlots = 16, kMcbStride = 8192;
ComPtr<ID3D12Resource> gMcb;
uint8_t*               gMcbMap = nullptr;
UINT                   gMcbNext = 0;
static D3D12_GPU_VIRTUAL_ADDRESS uploadRing(ID3D12Device* dev, void const* data, size_t size);
static D3D12_GPU_VIRTUAL_ADDRESS uploadMatch(ID3D12Device* dev, MatchCb const& cb) { return uploadRing(dev, &cb, sizeof cb); }
static D3D12_GPU_VIRTUAL_ADDRESS uploadRing(ID3D12Device* dev, void const* data, size_t size) {
    if (size > kMcbStride) return 0;
    std::lock_guard l(gMatchMutex);
    if (!gMcb) {
        D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC   d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, d.Width = kMcbSlots * kMcbStride, d.Height = 1, d.DepthOrArraySize = 1, d.MipLevels = 1;
        d.SampleDesc.Count = 1, d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&gMcb)))) return 0;
        void* p = nullptr;
        D3D12_RANGE none{0, 0};
        if (FAILED(gMcb->Map(0, &none, &p))) { gMcb.Reset(); return 0; }
        gMcbMap = static_cast<uint8_t*>(p);
    }
    UINT const slot = gMcbNext++ % kMcbSlots;
    std::memcpy(gMcbMap + slot * kMcbStride, data, size);
    return gMcb->GetGPUVirtualAddress() + UINT64(slot) * kMcbStride;
}

std::atomic<float> gQuality{1.0f}; // World FX quality 0..1 (adaptQuality, set from the World FX pass)

// The cloud deck: under the map. Anchored where you stand when you arrive in a world; a teleport (a new world, a server
// sending you to a match, a respawn) re-anchors it, a fall into the void never does (falls are continuous).
double  gLastPos[3]{};
int64_t gLastPosMs = 0;
static void updateAnchor(double const* pos) {
    int64_t const now = steadyMs();
    double const  jump = std::sqrt((pos[0] - gLastPos[0]) * (pos[0] - gLastPos[0]) + (pos[1] - gLastPos[1]) * (pos[1] - gLastPos[1]) +
                                   (pos[2] - gLastPos[2]) * (pos[2] - gLastPos[2]));
    bool const tp = gLastPosMs != 0 && now - gLastPosMs < 1000 && jump > 30.0;
    if (!gAnchored || tp || now - gLastPosMs > 5000 || std::hypot(pos[0] - gAnchor[0], pos[2] - gAnchor[2]) > 1500.0) {
        gAnchor[0] = pos[0]; gAnchor[1] = pos[1]; gAnchor[2] = pos[2];
        gAnchored  = true;
    }
    std::memcpy(gLastPos, pos, sizeof gLastPos);
    gLastPosMs = now;
}
// a Bed Wars map (beds known): the deck sits under the lowest island and the towers keep clear of the map's centre
static void deckOf(MatchFrame const& m, float& y, float& cx, float& cz) {
    if (m.beds >= 2) { y = float(std::floor(m.bedMinY) - 55.0 + gDeckOffset.load()); cx = m.bedCx; cz = m.bedCz; return; }
    y  = float(std::floor(gAnchor[1]) - 56.0 + gDeckOffset.load());
    cx = float(gAnchor[0]); cz = float(gAnchor[2] - 25.0);
}

bool drawWorldSky(ID3D12GraphicsCommandList* list, GameState const& st, Calls const& calls);
void followLoadedAtmosphere();
void domeFallback(ID3D12GraphicsCommandList* list, GameState const& st, Calls const& calls);
static bool drawLivingSky(ID3D12GraphicsCommandList* list, GameState const& st, Calls const& calls, ID3D12Device* devRaw, GamePso const& g,
                          ID3D12PipelineState* domePso, ID3D12PipelineState* quadPso);
static void warmEffects(ID3D12Device* devRaw, GamePso const& g) {
    ComPtr<ID3D12Device> dev(devRaw);
    // [No first-use wait, 2026-12-29] the effects' pipelines are built here, in the background, while the world is
    // simply being played - not when an effect is first switched on. (The full atmos pass takes the GPU driver about
    // ten seconds to build: the storm only darkened ~10 s after it was switched on, Cyberspace's start-up came ~13 s
    // late.) One after another, smallest first, so a worker is never building more than one.
    if (!g.vv && g.numRt >= 1) {
        static const int warm[] = {23, 28, 29, 31, 19, 9, 22};
        for (int w : warm) if (!derived(dev.Get(), g, w)) break;
    }
}
bool afterGameSky(ID3D12GraphicsCommandList* list, GameState const& st, Calls const& calls) {
    if (gWorldSky.load(std::memory_order_relaxed)) {
        bool const r = drawWorldSky(list, st, calls);
        // domeFallback(list, st, calls);   // off: in game the pass ran ~120 times a second there, yet 5 of 6 frames still
        //                                     showed the plain blue - its picture is wiped (the frame's colour clear runs after it)
        return r;
    }
    if (!st.nVb || !st.vb || !st.haveTopo) { ++gSkipped; setStage2("skipped a sky draw (list state not tracked yet)"); return false; }
    ComPtr<ID3D12Device> dev;
    if (FAILED(list->GetDevice(IID_PPV_ARGS(&dev)))) return false;
    ID3D12PipelineState* domePso = nullptr;
    ID3D12PipelineState* quadPso = nullptr;
    GamePso g; // copy: our CreateGraphicsPipelineState goes through UiCapture's hook (takes its mutex) -> never
               // create pipelines while holding gPsoMutex (UiCapture's draw hook takes gMutex, then gPsoMutex)
    {
        std::lock_guard l(gPsoMutex);
        auto it = gGame.find(st.pso);
        if (it == gGame.end() || it->second.failed) return false;
        g = it->second;
    }
    domePso = derived(dev.Get(), g, 0);
    quadPso = derived(dev.Get(), g, 1);
    warmEffects(dev.Get(), g);
    if (!domePso || !quadPso) { ++gSkipped; setStage2("preparing the sky pipeline (built in the background)"); return false; }
    return drawLivingSky(list, st, calls, dev.Get(), g, domePso, quadPso);
}

// [Living Sky after the blocks, 2026-12-31] The dome used to be drawn where the game draws its sky: before the world,
// on every pixel of the screen, and the world was then drawn over most of them (4K test island: Fast 233 / Balanced
// 148 / Sharp 84 FPS). Now the game's sky draw only marks the list; the dome is drawn right before the first draw
// that is neither a block nor a hidden sun / moon / star - with a depth test, so only the pixels no block covered are
// shaded. Players, water, particles and clouds come after it exactly as before. If blocks are not drawn first on that
// list (or the list ends), the dome simply lands earlier: the old picture at the old cost.
namespace { extern std::filesystem::path gWfxConfig; }   // (defined with the World FX settings below)
int lateG(ID3D12PipelineState* skyPso, GamePso& g) {   // 0 = ok, else why not (logged when it changes)
    int const rev = gTerrRev.load(std::memory_order_relaxed);
    if (rev < 0) return 5;
    {
        std::lock_guard l(gPsoMutex);
        auto it = gGame.find(skyPso);
        if (it == gGame.end() || it->second.failed) return 6;
        g = it->second;
    }
    if (g.vv) return 7;
    if (g.dsv == DXGI_FORMAT_UNKNOWN) return 8;
    if (g.numRt < 1) return 9;
    g.late = true;
    g.farZ = rev ? 0.0f : 1.0f;
    g.dss  = {};
    g.dss.DepthEnable = TRUE;
    g.dss.DepthFunc   = rev ? D3D12_COMPARISON_FUNC_GREATER : D3D12_COMPARISON_FUNC_LESS;
    return 0;
}
bool deferGameSky(ID3D12GraphicsCommandList* list, ID3D12PipelineState* skyPso) {
    static std::atomic<int> said{-1};
    {   // config/latesky.txt (0 / 1), looked at once a second: the A/B switch
        static std::atomic<int64_t> next{0};
        int64_t const now = int64_t(GetTickCount64());
        if (now >= next.load(std::memory_order_relaxed) && !gWfxConfig.empty()) {
            next.store(now + 1000, std::memory_order_relaxed);
            std::error_code ec;
            auto const lf = gWfxConfig.parent_path() / "latesky.txt";
            int lv = -1;
            if (std::filesystem::exists(lf, ec)) { std::ifstream li(lf); if (!(li >> lv)) lv = -1; }
            if (lv >= 0) gLateSky.store(lv ? 1 : 0, std::memory_order_relaxed);
        }
    }
    GamePso g;
    ComPtr<ID3D12Device> dev;
    int why = !gLateSky.load(std::memory_order_relaxed) ? 1 : gWorldSky.load(std::memory_order_relaxed) ? 2 : gPictureOn.load(std::memory_order_relaxed) ? 3 : rf::pano::capturing() ? 4 : lateG(skyPso, g);
    if (!why && FAILED(list->GetDevice(IID_PPV_ARGS(&dev)))) why = 10;
    if (!why && !bfCopy()) why = 11;
    if (!why) {
        ID3D12PipelineState* const a = derived(dev.Get(), g, 0);
        ID3D12PipelineState* const b = derived(dev.Get(), g, 1);
        if (!a || !b) why = 12;   // until they are built the dome is drawn in the sky's place, as before
    }
    if (said.exchange(why) != why) {
        static char const* const nm[] = {"on", "switched off", "a World FX sky is on", "My picture is on", "menu capture", "no block pipeline seen yet", "the sky pipeline is unknown",
                                         "Vibrant Visuals", "the sky pipeline has no depth format", "no render target", "no device", "no sky data", "its pipelines are being built"};
        ll_shim::info(std::string("[RF] Living Sky after the blocks: ") + nm[std::clamp(why, 0, 12)]);
    }
    return why == 0;
}
bool lateGameSky(ID3D12GraphicsCommandList* list, GameState const& st, Calls const& calls, ID3D12PipelineState* skyPso) {
    GamePso g;
    if (lateG(skyPso, g)) return false;
    {   // our pipeline was built on the sky's root signature: the draw we go in front of must use the same one
        std::lock_guard l(gPsoMutex);
        auto it = gRootOf.find(st.pso);
        if (!st.pso || it == gRootOf.end() || it->second.Get() != g.root.Get()) {
            if (gLateMiss.fetch_add(1) + 1 >= 3 && gLateSky.exchange(0))
                ll_shim::warn("[RF] Living Sky after the blocks: the next draw uses another root signature - back to drawing it in the sky's place");
            return false;
        }
    }
    ComPtr<ID3D12Device> dev;
    if (FAILED(list->GetDevice(IID_PPV_ARGS(&dev)))) return false;
    {   // the effects' pipelines keep warming from the plain sky state, as in afterGameSky
        GamePso plain;
        bool    have = false;
        { std::lock_guard l(gPsoMutex); if (auto it = gGame.find(skyPso); it != gGame.end()) { plain = it->second; have = true; } }
        if (have) warmEffects(dev.Get(), plain);
    }
    ID3D12PipelineState* const domePso = derived(dev.Get(), g, 0);
    ID3D12PipelineState* const quadPso = derived(dev.Get(), g, 1);
    if (!domePso || !quadPso) { ++gSkipped; return false; }
    if (!st.nVb || !st.vb || !st.haveTopo) { ++gSkipped; return false; }
    return drawLivingSky(list, st, calls, dev.Get(), g, domePso, quadPso);
}

static bool drawLivingSky(ID3D12GraphicsCommandList* list, GameState const& st, Calls const& calls, ID3D12Device* devRaw, GamePso const& g,
                          ID3D12PipelineState* domePso, ID3D12PipelineState* quadPso) {
    ComPtr<ID3D12Device> dev(devRaw);
    {
        static std::mutex ringMutex;
        std::lock_guard   l(ringMutex);
        if (!ensureRing(dev.Get())) return false;
    }
    auto copy = bfCopy();
    if (!copy) return false;
    static thread_local std::vector<BfSkyVertV1> host(kMaxVerts);
    BfSkyFrameV1 h{};
    h.size     = sizeof h;
    uint32_t n = copy(&h, host.data(), kMaxVerts);
    if (!h.active) return false;
    if (h.picture) return g.late ? false : drawPicture(list, st, calls, dev.Get(), g, h);

    CamB cam = pickCam(h);
    UINT slot;
    {
        std::lock_guard l(gPsoMutex);
        slot = gRingNext++ % kRing;
    }
    uint8_t*  base = gRingMap[slot];
    DomeVert* dv   = reinterpret_cast<DomeVert*>(base);
    float const tri[3][2] = {{-1, -1}, {-1, 3}, {3, -1}};
    for (int k = 0; k < 3; ++k) {
        DomeVert& v = dv[k];
        v.pos[0] = tri[k][0]; v.pos[1] = tri[k][1];
        for (int i = 0; i < 16; ++i) std::memcpy(&v.p[i], h.params[i], 4);
        std::memcpy(v.prev, h.prevParams, sizeof v.prev);
        std::memcpy(v.f, cam.f, 12); std::memcpy(v.r, cam.r, 12); std::memcpy(v.u, cam.u, 12);
        v.txy[0] = cam.tx; v.txy[1] = cam.ty;
        v.info[0] = h.info[0]; v.info[1] = h.info[1]; v.info[2] = h.info[2]; v.info[3] = h.info[3]; // w: music pulse
        v.extra[0] = (g.vv || g.late) ? g.farZ : 1.0f; v.extra[1] = g.vv ? gUi.vvGain : 1.0f; v.extra[2] = g.vv ? 1.0f : 0.0f; v.extra[3] = 0;
    }
    // sky-layer quads only (stars, constellations, shooting stars, lightning); weather needs depth: not here yet
    QuadVert* qv  = reinterpret_cast<QuadVert*>(base + 3 * sizeof(DomeVert));
    UINT      nq  = 0;
    static int const kCorner[6] = {0, 1, 2, 0, 2, 3};
    for (uint32_t q = 0; q + 3 < n && nq + 6 <= kMaxQuadVerts; q += 4) {
        if (host[q].flags & (BF_SKY_WORLD | BF_SKY_SPRITE)) continue;
        for (int k = 0; k < 6; ++k) {
            auto const& s = host[q + uint32_t(kCorner[k])];
            QuadVert&   v = qv[nq++];
            std::memcpy(v.pos, s.pos, 12);
            v.col = s.color;
            std::memcpy(v.f, cam.f, 12); std::memcpy(v.r, cam.r, 12); std::memcpy(v.u, cam.u, 12);
            v.txy[0] = cam.tx; v.txy[1] = cam.ty;
            v.extra[0] = (g.vv || g.late) ? g.farZ : 1.0f; v.extra[1] = g.vv ? gUi.vvGain : 1.0f; v.extra[2] = g.vv ? 1.0f : 0.0f; v.extra[3] = 0;
        }
    }
    D3D12_GPU_VIRTUAL_ADDRESS gpu = gRing[slot]->GetGPUVirtualAddress();
    D3D12_VERTEX_BUFFER_VIEW  vd{gpu, UINT(3 * sizeof(DomeVert)), UINT(sizeof(DomeVert))};
    calls.setPso(list, domePso);
    calls.setTopo(list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    calls.setVb(list, 0, 1, &vd);
    // [Living Skies] perf: the dome is LyricsFlow's whole sky shader (dozens of noise steps per pixel) run on every
    // pixel of the screen before the world is drawn over it - measured ~6 ms on a hilly map, ~10 ms on a flat one at
    // 1440p. The sky is soft: one shader run per 2x2 pixels (variable rate shading) looks the same and costs a quarter.
    // Stars, constellations and lightning (the quads below) stay at full rate, so they stay sharp.
    ComPtr<ID3D12GraphicsCommandList5> l5;
    {
        static int vrs = -1;
        if (vrs < 0) {
            D3D12_FEATURE_DATA_D3D12_OPTIONS6 o6{};
            vrs = SUCCEEDED(dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS6, &o6, sizeof o6)) &&
                          o6.VariableShadingRateTier != D3D12_VARIABLE_SHADING_RATE_TIER_NOT_SUPPORTED ? 1 : 0;
        }
        if (vrs != 1 || gUi.liveRate <= 0 || FAILED(list->QueryInterface(IID_PPV_ARGS(&l5)))) l5.Reset();
    }
    if (l5) l5->RSSetShadingRate(gUi.liveRate == 1 ? D3D12_SHADING_RATE_2X1 : D3D12_SHADING_RATE_2X2, nullptr);
    rf::dred::crumb(list, "sky: Living Sky dome after the game's sky (game pso)", size_t(st.pso));
    calls.draw(list, 3, 1, 0, 0);
    if (l5) l5->RSSetShadingRate(D3D12_SHADING_RATE_1X1, nullptr);
    if (nq) {
        D3D12_VERTEX_BUFFER_VIEW vq{gpu + 3 * sizeof(DomeVert), UINT(nq * sizeof(QuadVert)), UINT(sizeof(QuadVert))};
        calls.setPso(list, quadPso);
        calls.setVb(list, 0, 1, &vq);
        calls.draw(list, nq, 1, 0, 0);
    }
    // the game's state back
    calls.setPso(list, st.pso);
    calls.setTopo(list, st.topo);
    calls.setVb(list, 0, st.nVb, st.vb);
    ++gInjected;
    if ((gInjected.load() & 63) == 1) setStage2(std::string(g.vv ? "Vibrant Visuals: " : "") + "drawing in place of Bedrock's sky (" + std::to_string(gInjected.load()) + " frames, " + std::to_string(nq / 6) +
              " quads, vanilla sun/moon/stars hidden: " + std::to_string(gHidden.load()) + ")");
    return true;
}


namespace {
bool drawPicture(ID3D12GraphicsCommandList* list, GameState const& st, Calls const& calls, ID3D12Device* dev, GamePso const& g,
                 BfSkyFrameV1 const& h) {
    if (!st.rootKnown) { setStage2("My picture: waiting for the game's root state (tracking starts with the picture)"); return false; }
    ComPtr<ID3D12Resource> pic;
    {
        std::lock_guard l(gImgMutex);
        pic = gPicture;
    }
    if (!pic) { setStage2("My picture: loading the image"); return false; }
    ID3D12PipelineState* pso = nullptr;
    UINT                 slot;
    {
        std::lock_guard l(gPicMutex);
        if (!makePictureRoot(dev)) { setStage2("My picture: root signature failed"); return false; }
        slot = gPicNext++ % kRing;
        gPicKeep[slot] = pic; // alive while frames that use it are in flight
        D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
        sv.Format                  = DXGI_FORMAT_R8G8B8A8_UNORM;
        sv.ViewDimension           = D3D12_SRV_DIMENSION_TEXTURE2D;
        sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        sv.Texture2D.MipLevels     = 1;
        auto cpuH = gPicHeap->GetCPUDescriptorHandleForHeapStart();
        cpuH.ptr += SIZE_T(slot) * gPicInc;
        dev->CreateShaderResourceView(pic.Get(), &sv, cpuH);
    }
    pso = extraPso(dev, st.pso, 2);
    if (!pso) return false;
    CamB  cam = pickCam(h);
    float c[16]{};
    std::memcpy(c + 0, cam.f, 12); c[3] = cam.tx;
    std::memcpy(c + 4, cam.r, 12); c[7] = cam.ty;
    std::memcpy(c + 8, cam.u, 12); c[11] = h.pictureAlpha;
    c[12] = h.pictureBright;
    c[13] = g.vv ? g.farZ : 1.0f;   // far depth
    c[14] = g.vv ? gUi.vvGain : 1.0f; // HDR gain
    c[15] = g.vv ? 1.0f : 0.0f;     // sRGB -> linear
    auto gpuH = gPicHeap->GetGPUDescriptorHandleForHeapStart();
    gpuH.ptr += UINT64(slot) * gPicInc;
    ID3D12DescriptorHeap* heaps[] = {gPicHeap.Get()};
    calls.setHeaps(list, 1, heaps);
    calls.setRootSig(list, gPicRoot.Get());
    calls.setConsts(list, 0, 16, c, 0);
    calls.setTable(list, 1, gpuH.ptr);
    calls.setPso(list, pso);
    calls.setTopo(list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    rf::dred::crumb(list, "sky: picture / second dome after the game's sky (game pso)", size_t(st.pso));
    calls.draw(list, 3, 1, 0, 0);
    calls.restoreRoot(list);
    calls.setPso(list, st.pso);
    calls.setTopo(list, st.topo);
    ++gInjected;
    if ((gInjected.load() & 63) == 1) setStage2("My picture in place of Bedrock's sky (" + std::to_string(gInjected.load()) + " frames)");
    return true;
}
} // namespace

bool drawWorldFxPass(ID3D12GraphicsCommandList* list, GameState const& st, Calls const& calls);
bool afterGameClouds(ID3D12GraphicsCommandList* list, GameState const& st, Calls const& calls) {
    if (gWorldSky.load(std::memory_order_relaxed)) return drawWorldFxPass(list, st, calls); // the World FX look rides here
    if (gBlurOnly.load(std::memory_order_relaxed)) drawWorldFxPass(list, st, calls);        // any other sky: the pass draws the motion blur alone
    if (!st.nVb || !st.vb || !st.haveTopo) return false;
    auto copy = bfCopy();
    if (!copy) return false;
    static thread_local std::vector<BfSkyVertV1> host(kMaxVerts);
    BfSkyFrameV1 h{};
    h.size     = sizeof h;
    uint32_t n = copy(&h, host.data(), kMaxVerts);
    if (!h.active || h.picture || !n) return false;
    auto snap = rf::lyrics::camera(); // weather needs the real projection (depth must match the terrain)
    int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (!snap.valid || now - snap.atMs > 250) { ++gWeatherNoCam; return false; }
    ComPtr<ID3D12Device> dev;
    if (FAILED(list->GetDevice(IID_PPV_ARGS(&dev)))) return false;
    ID3D12PipelineState* pso = extraPso(dev.Get(), st.pso, 3);
    if (!pso) return false;
    {
        static std::mutex ringMutex;
        std::lock_guard   l(ringMutex);
        if (!ensureRing(dev.Get())) return false;
    }
    float rows[4][4];
    vpRows(snap.forward, snap.right, snap.up, snap.proj, rows);
    UINT slot;
    {
        std::lock_guard l(gPsoMutex);
        slot = gRingNext++ % kRing;
    }
    struct WVert { float pos[3], uv[2]; uint32_t col; float m[4][4]; };
    static_assert(sizeof(WVert) == 88, "weather vertex = input layout");
    WVert* wv  = reinterpret_cast<WVert*>(gRingMap[slot]);
    UINT   max = UINT(kRingBytes / sizeof(WVert));
    UINT   nv  = 0;
    static int const kCorner[6] = {0, 1, 2, 0, 2, 3};
    for (uint32_t q = 0; q + 3 < n && nv + 6 <= max; q += 4) {
        if (!(host[q].flags & BF_SKY_WORLD)) continue;
        for (int k = 0; k < 6; ++k) {
            auto const& s = host[q + uint32_t(kCorner[k])];
            WVert&      v = wv[nv++];
            std::memcpy(v.pos, s.pos, 12);
            v.uv[0] = s.uv[0]; v.uv[1] = s.uv[1];
            v.col   = s.color;
            std::memcpy(v.m, rows, sizeof rows);
        }
    }
    if (!nv) return true;
    D3D12_VERTEX_BUFFER_VIEW vw{gRing[slot]->GetGPUVirtualAddress(), UINT(nv * sizeof(WVert)), UINT(sizeof(WVert))};
    calls.setPso(list, pso);
    calls.setTopo(list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    calls.setVb(list, 0, 1, &vw);
    rf::dred::crumb(list, "sky: weather after the game's clouds (game pso)", size_t(st.pso));
    calls.draw(list, nv, 1, 0, 0);
    calls.setPso(list, st.pso);
    calls.setTopo(list, st.topo);
    calls.setVb(list, 0, st.nVb, st.vb);
    ++gWeatherFrames;
    return true;
}

void noteHidden() { ++gHidden; }

std::atomic<float> gNovakPhase{-1.0f};
std::atomic<float> gWorldPhase{0.0f};
std::atomic<bool>  gWorldNovak{false};
float novakMatchK() { return gNovakPhase.load(std::memory_order_relaxed); }
float cloudSeaMatchK() {
    if (!gWorldSky.load(std::memory_order_relaxed) || gWorldNovak.load(std::memory_order_relaxed)) return -1.0f;
    return std::clamp(gWorldPhase.load(std::memory_order_relaxed) * 0.5f, 0.0f, 1.0f);
}
bool drawWorldSky(ID3D12GraphicsCommandList* list, GameState const& st, Calls const& calls) {
    followLoadedAtmosphere();
    GamePso g;
    {
        std::lock_guard l(gPsoMutex);
        auto it = gGame.find(st.pso);
        if (it == gGame.end()) return false;
        g = it->second;
    }
    if (g.vv) { wsStatus("Vibrant Visuals is on: the Cloud Sea draws on the classic renderer for now (turn VV off)"); return false; }
    if (!st.rootKnown) { wsStatus("waiting for the game's root state"); return false; }
    if (!gWsTexUp.load()) return false;
    auto    snap = rf::lyrics::camera();
    int64_t now  = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (!snap.valid || now - snap.atMs > 250 || snap.proj[0] == 0 || snap.proj[5] == 0) { wsStatus("waiting for the game camera"); return false; }
    ComPtr<ID3D12Device> dev;
    if (FAILED(list->GetDevice(IID_PPV_ARGS(&dev)))) return false;
    ID3D12PipelineState* pso = derived(dev.Get(), g, 4);
    if (!pso) { wsStatus("building the sky pipeline (in the background)"); return false; }
    double const* pos = snap.pos;
    updateAnchor(pos);
    float const t = float(std::fmod(std::chrono::duration<double>(std::chrono::steady_clock::now() - gWsT0).count(), 20000.0));
    float c[20]{};
    std::memcpy(c + 0, snap.forward, 12); c[3] = 1.0f / std::fabs(snap.proj[0]);
    std::memcpy(c + 4, snap.right, 12);   c[7] = 1.0f / std::fabs(snap.proj[5]);
    std::memcpy(c + 8, snap.up, 12);      c[11] = t;
    c[12] = float(pos[0]); c[13] = float(pos[1]); c[14] = float(pos[2]);
    MatchFrame const mfs = matchFrame(worldFxLook());
    deckOf(mfs, c[15], c[16], c[17]);
    c[18] = gQuality.load() + (worldFxLook().glass > 0.0f ? 2.0f : 0.0f); c[19] = mfs.phase;
    gNovakPhase = worldFxLook().glass > 0.0f ? std::clamp(mfs.phase * 0.5f, 0.0f, 1.0f) : -1.0f;
    gWorldPhase = mfs.phase, gWorldNovak = worldFxLook().glass > 0.0f;   // + 2: the Novak Glass atmosphere (cloud_sea.hlsl)
    ID3D12DescriptorHeap* heaps[] = {gWsHeap.Get()};
    calls.setHeaps(list, 1, heaps);
    calls.setRootSig(list, gWsRoot.Get());
    calls.setConsts(list, 0, 20, c, 0);
    calls.setTable(list, 1, gWsHeap->GetGPUDescriptorHandleForHeapStart().ptr);
    calls.setPso(list, pso);
    calls.setTopo(list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    rf::dred::crumb(list, "sky: World FX sky draw (game pso)", size_t(st.pso));
    calls.draw(list, 3, 1, 0, 0);
    calls.restoreRoot(list);
    calls.setPso(list, st.pso);
    if (st.haveTopo) calls.setTopo(list, st.topo);
    gSkySinceClear = true;   // this frame's world is being drawn into the buffer now
    long const n = ++gWsFrames;
    if ((n & 63) == 1) wsStatus("drawing (" + std::to_string(n) + " frames, deck at y " + std::to_string(int(c[15])) + ")");
    return true;
}

namespace {
WorldFxLook           gLook;
bool matchFxLive() {
    if (rf::lab::clean()) return false;   // PvP Lab clean view: no kill / impact animations, fireworks or shards
    WorldFxLook const look = gLook;
    MatchFrame const m = matchFrame(look);
    if (look.beds && look.bedStyle == 1 && m.cb.m0[0] > 0.5f) return true;   // "Your Figura" beds stand on this map (or the test bed): drawn on any sky
    if (!look.kills) return false;
    return m.cb.m1[2] > 0.5f || (m.cb.m0[1] > 0.5f && m.cb.m0[3] > 0.0f);
}
std::filesystem::path gWfxConfig;
struct WfxBufs { ComPtr<ID3D12Resource> scene, depth; UINT64 sceneSize = 0, depthSize = 0; } gWfxBufs;
std::atomic<long>     gWfxFrames{0};
bool wfxBuffer(ID3D12Device* dev, ComPtr<ID3D12Resource>& b, UINT64& have, UINT64 need) {
    if (b && have >= need) return true;
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC   d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, d.Width = need, d.Height = 1, d.DepthOrArraySize = 1, d.MipLevels = 1;
    d.SampleDesc.Count = 1, d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> nb;
    if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&nb)))) return false;
    if (b) gGrave.push_back(b); // still referenced by frames in flight
    b = nb, have = need;
    return true;
}
void wfxBarrier(ID3D12GraphicsCommandList* l, ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
    if (a == b) return;
    D3D12_RESOURCE_BARRIER x{};
    x.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    x.Transition.pResource = r, x.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    x.Transition.StateBefore = a, x.Transition.StateAfter = b;
    l->ResourceBarrier(1, &x);
}
} // namespace

// The pass gives back quality only when the pass ITSELF is what the frame is spending its time on.
// (Before, 2026-11: it fell whenever the frame rate was under 150, whatever the reason - and quality 0 saves ~7% of a
//  pass that costs about 1 ms. So on any PC that does not reach 150 FPS on its own (a 144 Hz v-sync, a mid-range GPU,
//  a busy server hub) the look sat at its cheapest for good: no board script, no far rings, coarser clouds, for a
//  twentieth of a millisecond. Release audit 2026-12-28: logs/worldfx/pass_ms.txt shows "quality 0" on most lines of
//  a Cloud Sea session at 105-134 FPS with the pass at 0.6-2.3 ms.)
// Now: only when the frame rate is actually low (under 120 FPS) AND the pass's own GPU time (the timestamp queries
// around it) is a big share of the frame - over a third of it and over 3 ms: the quality gives ground, to 0.5 - and to
// 0 only under 75 FPS with the pass past half the frame. Otherwise it climbs back to full. Without a pass timing (no
// timestamp queries) it only gives ground under 60 FPS.
// (first in-game run, 2026-12-29: 216 FPS, the pass 3.25 ms of a 4.6 ms frame - "a big share" alone held the quality
//  at 0.19 on a frame rate nobody needs help with.)
namespace wfxperf { extern std::atomic<float> qualityPin; extern std::atomic<float> ms; }
float adaptQuality() {
    if (float const pin = wfxperf::qualityPin.load(); pin >= 0.0f) { gQuality = pin; return pin; }
    static int64_t lastUs = 0;
    static float   ema = 1.0f / 160.0f;
    int64_t const  now = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    float q = gQuality.load();
    if (lastUs) {
        float dt = float(now - lastUs) * 1e-6f;
        if (dt > 0.0f && dt < 0.25f) {
            ema = ema * 0.95f + dt * 0.05f;
            float const frameMs = ema * 1000.0f, passMs = wfxperf::ms.load();
            bool  heavy, veryHeavy;
            if (passMs > 0.0f) {
                heavy     = frameMs > 1000.0f / 120.0f && passMs > 3.0f && passMs > frameMs * 0.34f;
                veryHeavy = frameMs > 1000.0f / 75.0f && passMs > 5.0f && passMs > frameMs * 0.5f;
            }
            else               { heavy = frameMs > 1000.0f / 60.0f;                 veryHeavy = frameMs > 1000.0f / 40.0f; }
            if (heavy) q = std::max(std::min(q, veryHeavy ? 0.0f : 0.5f), q - 0.01f);
            else       q = std::min(1.0f, q + 0.004f);
        }
    }
    lastUs = now;
    gQuality = q;
    return q;
}

// looking down, Bedrock culls its cloud draw - the draw the World FX pass rides on - so the pass (cloud sea, beds,
// effects) would vanish. Then it runs at the frame's first UI draw instead, on the same targets (one per frame, never both)
std::atomic<uint64_t> gFxRanNo{~0ull}, gFxFallbackNo{~0ull};
std::atomic<bool>     gUnderwater{false};
void setUnderwater(bool on) {
    static std::atomic<bool> first{true};
    if (first.exchange(false)) ll_shim::info("[RF] World FX: watching the camera for water (client thread)");
    rf::lyrics::setCameraUnderwater(on);
    if (gUnderwater.exchange(on, std::memory_order_relaxed) != on) ll_shim::info(std::string("[RF] World FX: under water ") + (on ? "- the pass draws the water" : "- out of the water"));
}
std::atomic<size_t>   gFxRt{0}, gFxDs{0};
// every (colour, depth) target pair the pass has run on: the game may swap between two sets of world targets frame to
// frame - a single remembered pair let the looking-down fallback run on every other frame only (the flicker)
std::atomic<size_t>   gFxPairRt[8]{}, gFxPairDs[8]{};
std::atomic<int>      gFxPairNext{0};
void   rememberFxPair(size_t rt, size_t ds) {
    for (int i = 0; i < 8; ++i) if (gFxPairDs[i].load() == ds) { gFxPairRt[i] = rt; return; }
    int const i = gFxPairNext.fetch_add(1) & 7;
    gFxPairDs[i] = ds, gFxPairRt[i] = rt;
}
// (colour, depth) target pairs the GAME bound lately (OMSetRenderTargets): a handle we did not see the game bind this
// frame may point at a freed target (the world's targets are rebuilt when a server switches world - binding a remembered
// one crashed the driver joining the Hive)
std::mutex gSeenMutex;
struct SeenRts { size_t rt = 0, ds = 0; int64_t ms = 0; };
SeenRts gSeen[32];
int64_t nowMsSky() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
bool seenRecently(size_t rt, size_t ds, int64_t within) {
    int64_t const t = nowMsSky();
    std::lock_guard l(gSeenMutex);
    for (auto const& e : gSeen) if (e.rt == rt && e.ds == ds && t - e.ms <= within) return true;
    return false;
}
bool worldClearColour(size_t rtv, float const* game, float out[4]) {
    if (!gWorldSky.load(std::memory_order_relaxed) || !rtv) return false;
    bool isWorld = false;
    for (int i = 0; i < 8; ++i) if (gFxPairRt[i].load(std::memory_order_relaxed) == rtv) isWorld = true;
    if (!isWorld) return false;
    auto ss = [](float a, float b, float x) { float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); };
    float const k = gWorldPhase.load(std::memory_order_relaxed);
    float const night = ss(1.15f, 1.9f, k), dusk = ss(0.0f, 1.0f, k);
    float day[3], eve[3], dark[3];
    if (gWorldNovak.load(std::memory_order_relaxed)) {   // the glass city under the islands / the black void at night
        float const d[3] = {0.16f, 0.30f, 0.52f}, e[3] = {0.20f, 0.16f, 0.34f}, n[3] = {0.0f, 0.0f, 0.0f};
        std::copy(d, d + 3, day), std::copy(e, e + 3, eve), std::copy(n, n + 3, dark);
    } else {                                             // the cloud sea's tops
        float const d[3] = {0.84f, 0.80f, 0.76f}, e[3] = {0.86f, 0.55f, 0.38f}, n[3] = {0.05f, 0.06f, 0.11f};
        std::copy(d, d + 3, day), std::copy(e, e + 3, eve), std::copy(n, n + 3, dark);
    }
    for (int i = 0; i < 3; ++i) out[i] = (day[i] + (eve[i] - day[i]) * dusk) * (1.0f - night) + dark[i] * night;
    out[3] = game[3];
    return true;
}
void noteTargetsBound(size_t rt, size_t ds) {
    if (!rt) return;
    int64_t const t = nowMsSky();
    std::lock_guard l(gSeenMutex);
    int oldest = 0;
    for (int i = 0; i < 32; ++i) {
        if (gSeen[i].rt == rt && gSeen[i].ds == ds) { gSeen[i].ms = t; return; }
        if (gSeen[i].ms < gSeen[oldest].ms) oldest = i;
    }
    gSeen[oldest] = {rt, ds, t};
}
size_t fxPairRt(size_t ds) {   // 0: not a world depth buffer
    for (int i = 0; i < 8; ++i) if (gFxPairDs[i].load(std::memory_order_relaxed) == ds) return gFxPairRt[i].load(std::memory_order_relaxed);
    return 0;
}
std::atomic<long> gDbgClears{0}, gDbgFbOk{0}, gDbgFbNo{0}, gDbgCloud{0}, gDbgStale{0}, gDbgDome{0};
std::atomic<int64_t> gLastCloudPassMs{0};
std::atomic<ID3D12PipelineState*> gFxPso{nullptr};
// ---- GPU time of the World FX pass (timestamps round the copies + the draw), for the F6 readout and the A/B bench.
// An 8-frame ring: frame n writes slot n % 8 and reads the slot written 7 frames ago (long finished on the GPU).
namespace wfxperf {
ComPtr<ID3D12QueryHeap> heap;
ComPtr<ID3D12Resource>  buf;
uint64_t const*         map = nullptr;
bool                    failed = false;
std::atomic<float>      ms{0.0f};       // smoothed pass time
float                   ema = 0.0f;
std::filesystem::path   logDir;
} // namespace wfxperf
std::wstring wfxConfigFile(wchar_t const* name) {
    if (wfxperf::logDir.empty()) return L"";
    return (wfxperf::logDir.parent_path().parent_path() / "config" / name).wstring();
}
namespace wfxperf {
// A/B bench: config/wfxbench.txt = "glass A B [phase P] [seconds S]" -> the pass alternates glass A / B every 2 s for
// S seconds (default 30) and writes the average GPU ms of each to logs/worldfx/bench.txt
struct Bench { bool on = false; std::string key = "glass"; float a = 0, b = 1, phase = -2, quality = -1; WorldFxLook saved{};
               int64_t t0 = 0, len = 30000; double sum[2]{}; int n[2]{}; } bench;
std::atomic<float> qualityPin{-1.0f};   // >= 0: the bench holds the quality still (no adapting while it measures)
// the look field a bench compares (one at a time); false if the name is unknown
bool setField(WorldFxLook& l, std::string const& k, float v) {
    if (k == "glass") l.glass = v; else if (k == "shadow") { l.shadow = v; l.shadows = true; } else if (k == "shadows") l.shadows = v != 0;
    else if (k == "ao") l.ao = v; else if (k == "rim") l.rim = v; else if (k == "rays") l.rays = v; else if (k == "clouds") l.clouds = v;
    else if (k == "ink") l.ink = v; else if (k == "air") l.air = v; else if (k == "living") l.living = v != 0;
    else if (k == "teams") l.teams = v; else if (k == "shards") l.shards = v; else if (k == "waves") l.waves = v; else if (k == "trails") l.trails = v;
    else if (k == "beds") l.beds = v != 0; else if (k == "kills") l.kills = v != 0; else if (k == "vitals") l.vitals = v != 0;
    else if (k == "blurtest") l.blurTest = int(v); else if (k == "blurmove") l.blurMove = v; else if (k == "quality") qualityPin = v; else if (k == "tension") l.tension = v; else if (k == "skyrate") l.skyRate = v;
    else return false;
    return true;
}
int64_t lastPoll = 0, lastLog = 0;
double  logSum = 0; int logN = 0;

bool begin(ID3D12Device* dev, ID3D12GraphicsCommandList* list, uint64_t frame) {
    if (failed) return false;
    if (!heap) {
        D3D12_QUERY_HEAP_DESC qd{}; qd.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP; qd.Count = 16;
        D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC rd{}; rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = 16 * 8; rd.Height = 1;
        rd.DepthOrArraySize = 1; rd.MipLevels = 1; rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(dev->CreateQueryHeap(&qd, IID_PPV_ARGS(&heap))) ||
            FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&buf)))) {
            failed = true; heap.Reset(); buf.Reset(); return false;
        }
        void* p = nullptr;
        D3D12_RANGE r{0, 16 * 8};
        if (FAILED(buf->Map(0, &r, &p))) { failed = true; return false; }
        map = static_cast<uint64_t const*>(p);
    }
    list->EndQuery(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, UINT(frame % 8) * 2);
    return true;
}
void end(ID3D12GraphicsCommandList* list, uint64_t frame) {
    UINT const k = UINT(frame % 8);
    list->EndQuery(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, k * 2 + 1);
    list->ResolveQueryData(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, k * 2, 2, buf.Get(), UINT64(k) * 16);
    if (frame < 8) return;
    UINT const  o = UINT((frame + 1) % 8);
    uint64_t const a = map[o * 2], b = map[o * 2 + 1], f = rf::overlay::timestampFrequency();
    if (!f || b <= a) return;
    float const v = float(double(b - a) * 1000.0 / double(f));
    if (v > 100.0f) return;
    ema = ema <= 0.0f ? v : ema * 0.95f + v * 0.05f;
    ms = ema;
    logSum += v; ++logN;
    int64_t const now = steadyMs();
    if (bench.on) {
        int64_t const t = now - bench.t0;
        if (t >= bench.len) {
            bench.on = false;
            gLook = bench.saved;
            qualityPin = -1.0f;
            std::ofstream o2(logDir / "bench.txt", std::ios::app);
            o2 << bench.key << " " << bench.a << ": " << (bench.n[0] ? bench.sum[0] / bench.n[0] : 0.0) << " ms (" << bench.n[0] << " frames) | "
               << bench.key << " " << bench.b << ": " << (bench.n[1] ? bench.sum[1] / bench.n[1] : 0.0) << " ms (" << bench.n[1] << " frames) | phase "
               << bench.phase << " | quality " << gQuality.load() << (bench.quality >= 0 ? " (held)" : "") << "\n";
        } else {
            int const which = int(t / 2000) & 1;
            setField(gLook, bench.key, which ? bench.b : bench.a);
            if (bench.key != "quality") qualityPin = bench.quality;
            if (bench.phase > -1.5f) gLook.phase = bench.phase;
            if (t % 2000 > 400) { bench.sum[which] += v; ++bench.n[which]; }   // skip the switch-over frames
        }
    }
    if (now - lastLog >= 5000 && logN) {
        std::ofstream o2(logDir / "pass_ms.txt", std::ios::app);
        o2 << now / 1000 << " pass " << logSum / logN << " ms | glass " << gLook.glass << " | phase " << gLook.phase << " | quality " << gQuality.load() << "\n";
        logSum = 0; logN = 0; lastLog = now;
    }
}
void pollBench() {
    int64_t const now = steadyMs();
    if (bench.on || now - lastPoll < 1000 || logDir.empty()) return;
    lastPoll = now;
    std::error_code ec;
    {   // A/B for the block shading rate: config/blockres.txt holds 0 / 1 / 2 (no file = follow "look_res")
        auto const bf = logDir.parent_path().parent_path() / "config" / "blockres.txt";
        int v = -1;
        if (std::filesystem::exists(bf, ec)) { std::ifstream bi(bf); if (!(bi >> v)) v = -1; }
        gBlockResPin.store(std::clamp(v, -1, 2), std::memory_order_relaxed);
        auto const lf = logDir.parent_path().parent_path() / "config" / "latesky.txt";
        static int lateWas = -2;
        int lv = -1;
        if (std::filesystem::exists(lf, ec)) { std::ifstream li(lf); if (!(li >> lv)) lv = -1; }
        if (lv != lateWas) { lateWas = lv; if (lv >= 0) { gLateSky.store(lv ? 1 : 0); gLateMiss = 0; } }
    }
    auto const f = logDir.parent_path().parent_path() / "config" / "wfxbench.txt";
    if (!std::filesystem::exists(f, ec)) return;
    std::ifstream in(f);
    std::string k; float v, w;
    Bench b; b.saved = gLook;
    while (in >> k) {
        WorldFxLook probe{};
        if (k == "phase" && in >> v) b.phase = v;
        else if (k == "hold" && in >> v) b.quality = std::clamp(v, 0.0f, 1.0f);   // hold the quality here while measuring
        else if (setField(probe, k, 0.0f) && in >> v >> w) { b.key = k; b.a = v; b.b = w; qualityPin = -1.0f; }
        else if (k == "seconds" && in >> v) b.len = int64_t(std::clamp(v, 4.0f, 300.0f) * 1000.0f);
    }
    in.close();
    std::filesystem::remove(f, ec);
    b.t0 = now; b.on = true;
    bench = b;
}
} // namespace wfxperf
float worldFxGpuMs() { return wfxperf::ms.load(); }
bool  worldFxBenchRunning() { return wfxperf::bench.on; }

static bool drawWorldFxPassImpl(ID3D12GraphicsCommandList* list, GameState const& st, Calls const& calls);
static thread_local bool tGameDrewHere = false;   // set around the end-of-world anchor: the game drew blocks into the bound targets on this list
bool drawWorldFxPass(ID3D12GraphicsCommandList* list, GameState const& st, Calls const& calls) {
    ++gWfxCalls;
    if (gFxSinceClear.load()) { wfxStatusQuiet("already drawn since the world's clear"); return false; } // once per world
    bool const ok = drawWorldFxPassImpl(list, st, calls);
    if (ok) {
        size_t rt0 = 0, dsv = 0;
        if (rf::worldfx::listTargets(list, rt0, dsv)) gFxRt = rt0, gFxDs = dsv, rememberFxPair(rt0, dsv);
        gFxPso = st.pso;
        gFxSinceClear = true;
        ++gDbgCloud;
        gLastCloudPassMs = nowMsSky();
    }
    return ok;
}
// The fallback anchor: a depth clear of the world's depth buffer that comes AFTER this frame's sky was drawn into it
// (the game clears once at the start of the frame, and again after the world - before the hand). If the cloud draw
// (and so the pass) has not come by then, the pass runs right before that clear, while the world's depth is still there.
// The post-world depth clear: the first clear of the world's depth buffer after this frame's sky draw - or, looking
// steeply down (no sky draw at all), after the world's block draws. (Two earlier tries guessed it from counting the
// clears - the Hive HUD clears the buffer many times a frame - and fired at wrong clears: pink flashes, wild FPS.
// Block draws only happen in the world itself, so the HUD / hand clears never see them.)
std::atomic<bool> gTerrainSinceClear{false};
void noteTerrainDraw() { if (!gTerrainSinceClear.load(std::memory_order_relaxed)) gTerrainSinceClear.store(true, std::memory_order_relaxed); }
bool fxFallbackWanted(ID3D12GraphicsCommandList* /*list*/, size_t dsv) {   // (a try to only count clears over the world's target made Novak flicker everywhere - reverted)
    if (!fxOn() || !gFxPso.load(std::memory_order_relaxed) || !fxPairRt(dsv)) return false;
    ++gDbgClears;
    bool const sky  = gSkySinceClear.exchange(false);
    bool const done = gFxSinceClear.exchange(false);
    bool const terr = gTerrainSinceClear.exchange(false);
    return (sky || terr) && !done;
}
bool fallbackWorldFx(ID3D12GraphicsCommandList* list, GameState const& st, Calls const& calls, size_t dsvClear) {
    size_t const wrt = fxPairRt(dsvClear);
    if (!wrt) { ++gDbgFbNo; return false; }
    // The post-world clear is often the first call on a freshly reset command list: what we remember as "bound" there is
    // left over from that list's last recording (seen in game: ~60 refusals a second looking down - the flicker). Bind
    // the world's own targets for the pass, and put back what was remembered afterwards (the game binds its own before
    // its next draw on a fresh list anyway).
    size_t oldRt = 0, oldDs = 0;
    bool const hadOld = rf::worldfx::listTargets(list, oldRt, oldDs);
    if (!calls.setRts) { ++gDbgFbNo; return false; }
    if (!(hadOld && oldRt == wrt && oldDs == dsvClear)) { ++gDbgStale; return false; }   // binding the world's targets ourselves crashed the driver joining the Hive (twice, even only for pairs the game bound in the last 250 ms) - off until understood
    calls.setRts(list, wrt, dsvClear);
    rf::worldfx::onSetRts(list, wrt, dsvClear);
    size_t const rt0 = wrt;
    GameState s2 = st;
    s2.pso = gFxPso.load();
    // At this depth clear the game can be on a fresh command list: targets set, but no viewport or scissor yet (D3D12
    // starts a list with an empty scissor). Give the pass the whole target; the game sets its own before its next draw.
    if (ID3D12Resource* rt = rf::uicapture::rtvResourceOf(rt0)) {
        auto const rd = rt->GetDesc();
        D3D12_VIEWPORT vp{0.0f, 0.0f, float(rd.Width), float(rd.Height), 0.0f, 1.0f};
        D3D12_RECT     sc{0, 0, LONG(rd.Width), LONG(rd.Height)};
        list->RSSetViewports(1, &vp);
        list->RSSetScissorRects(1, &sc);
    }
    bool const ok = drawWorldFxPassImpl(list, s2, calls);
    if (hadOld && (oldRt != wrt || oldDs != dsvClear) && seenRecently(oldRt, oldDs, 250)) {   // (a stale leftover is not put back)
        calls.setRts(list, oldRt, oldDs);
        rf::worldfx::onSetRts(list, oldRt, oldDs);
    }
    if (st.pso) calls.setPso(list, st.pso);         // the game goes on with its own pipeline
    if (st.haveTopo) calls.setTopo(list, st.topo);
    if (ok) ++gDbgFbOk; else ++gDbgFbNo;
    {   // looking-down diagnostics, every ~5 s while the fallback is in use
        static std::atomic<int64_t> last{0};
        int64_t const nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (nowMs - last.load() > 5000) {
            last = nowMs;
            int pairs = 0; for (auto& d : gFxPairDs) pairs += d.load() != 0;
            ll_shim::info("[RF] World FX looking-down: world clears " + std::to_string(gDbgClears.exchange(0)) + ", fallback ok " + std::to_string(gDbgFbOk.exchange(0)) +
                          ", refused " + std::to_string(gDbgFbNo.exchange(0)) + ", cloud passes " + std::to_string(gDbgCloud.exchange(0)) + ", target pairs " + std::to_string(pairs) + ", stale " + std::to_string(gDbgStale.exchange(0)) + ", sky-draw passes " + std::to_string(gDbgDome.exchange(0)));
        }
    }
    static std::atomic<long> nFb{0};
    if ((nFb.fetch_add(1) & 255) == 0) ll_shim::info(std::string("[RF] World FX: no cloud draw this frame (looking down) - pass run at the depth clear: ") + (ok ? "ok" : "skipped"));
    return ok;
}
// Looking down there is no cloud draw, and the post-world depth clear the fallback waits for usually comes on a fresh
// list where the world's targets are not bound (logged: ~60 refusals a second = the flicker; binding them ourselves
// crashed the driver joining the Hive). So when the cloud pass has not run for a few frames, the pass also runs right
// after the game's own sky draw - on the game's own list, its own targets bound, depth still cleared: every pixel is
// sky there, the background (sky / city / void) goes down first and the world is drawn over it. It marks the frame done,
// so the clear fallback does not add a second, different look on the frames it does manage.
// looking-down diagnostics (Nov 14: five fixes in, measure instead of guessing): why the end-of-world anchor skips
std::atomic<long> gLvAt[3]{}, gLvNoPso{0}, gLvDone{0}, gLvPair{0}, gLvCloud{0}, gLvOk{0}, gLvFail{0}, gFrames{0}, gFramesNoPass{0};
std::atomic<long> gPassesThisFrame{0};
void noteLeave(int where) { if (where >= 0 && where < 3) ++gLvAt[where]; }
std::atomic<uint64_t> gPresentSeq{0};   // displayed frames (the motion blur steps its "one frame ago" pose once per frame)
void lookDownFrameTick() {   // once per Present: did any path draw the pass this frame?
    ++gPresentSeq;
    ++gFrames;
    // (flicker, 2026-11-19: "skies / buildings flicker when I look at them". The once-a-frame flag was only cleared at
    //  the world's depth clear; on frames without that clear (no clouds in view: looking at buildings / down) it stayed
    //  set from the last frame, so the cloud pass AND the end-of-world pass both thought they had already run - logged
    //  in game: 123 of 591 frames with no pass at all = the sky look, fog and cosmetics blinking off. A new frame is a
    //  new frame: clear it at every Present too.)
    gFxSinceClear.store(false);
    if (gWorldSky.load(std::memory_order_relaxed) && gPassesThisFrame.exchange(0) == 0) ++gFramesNoPass;
    static int64_t last = 0;
    int64_t const t = nowMsSky();
    if (t - last < 5000) return;
    last = t;
    if (!gWorldSky.load(std::memory_order_relaxed)) return;
    ll_shim::info("[RF] WFX frames " + std::to_string(gFrames.exchange(0)) + ", frames WITHOUT the pass " + std::to_string(gFramesNoPass.exchange(0)) +
                  " | world-list ends: targets " + std::to_string(gLvAt[0].exchange(0)) + ", depth clear " + std::to_string(gLvAt[1].exchange(0)) +
                  ", close " + std::to_string(gLvAt[2].exchange(0)) + " -> ran " + std::to_string(gLvOk.exchange(0)) + ", failed " + std::to_string(gLvFail.exchange(0)) +
                  ", skipped: already done " + std::to_string(gLvDone.exchange(0)) + ", not world targets " + std::to_string(gLvPair.exchange(0)) +
                  ", clouds recent " + std::to_string(gLvCloud.exchange(0)) + ", no pso " + std::to_string(gLvNoPso.exchange(0)) +
                  " | cloud-draw calls " + std::to_string(gWfxCalls.exchange(0)) + [] {
                      std::lock_guard l(gWfxMutex);
                      std::string w;
                      for (auto const& [k, v] : gWfxWhy) w += ", '" + k + "' x" + std::to_string(v);
                      gWfxWhy.clear();
                      return w.empty() ? std::string() : " | not drawn:" + w.substr(1);
                  }());
}
// Measured on the Hive (Nov 14): looking down, the game draws the world into OTHER colour + depth targets than the one
// pair the cloud pass taught us (3 of 4 world lists, "not world targets") - those frames had no pass at all: the
// flicker, both skies. A list the game itself drew blocks into, on targets of the very same size and format as the
// known world pair, is the world too: learn it.
bool learnWorldPair(size_t rt, size_t ds) {
    size_t const krt = gFxRt.load(), kds = gFxDs.load();
    if (!rt || !ds || !krt || !kds) return false;
    ID3D12Resource* a = rf::uicapture::rtvResourceOf(rt);
    ID3D12Resource* b = rf::uicapture::rtvResourceOf(krt);
    ID3D12Resource* da = rf::glassarmor::dsvResource(ds);
    ID3D12Resource* db = rf::glassarmor::dsvResource(kds);
    if (!a || !b || !da || !db) return false;
    auto const ra = a->GetDesc(), rb = b->GetDesc(), sa = da->GetDesc(), sb = db->GetDesc();
    if (ra.Width != rb.Width || ra.Height != rb.Height || ra.Format != rb.Format) return false;
    if (sa.Width != sb.Width || sa.Height != sb.Height || sa.Format != sb.Format) return false;
    rememberFxPair(rt, ds);
    static std::atomic<int> n{0};
    if (n.fetch_add(1) < 8) ll_shim::info("[RF] World FX: another world target pair learned (" + std::to_string(ra.Width) + "x" + std::to_string(ra.Height) + ")");
    return true;
}
bool leaveWorldWanted(size_t rt, size_t ds) {
    if (!rt || !fxOn() || !gFxPso.load(std::memory_order_relaxed)) { ++gLvNoPso; return false; }
    if (gFxSinceClear.load()) { ++gLvDone; return false; }
    if (fxPairRt(ds) != rt && !learnWorldPair(rt, ds)) { ++gLvPair; return false; }   // only the world's own targets
    // (no 60 ms wait after the last cloud pass any more: measured, the cloud pass of a frame always comes before the world
    //  list ends - "already done" - so the wait only left the frames while you turn below the horizon without the pass)
    return true;
}
bool leaveWorldFx(ID3D12GraphicsCommandList* list, GameState const& st, Calls const& calls) {
    GameState s2 = st;
    s2.pso = gFxPso.load();
    tGameDrewHere = true;
    bool const ok = drawWorldFxPassImpl(list, s2, calls);
    tGameDrewHere = false;
    if (ok) { gFxSinceClear = true; ++gDbgDome; ++gLvOk; } else ++gLvFail;
    if (st.pso) calls.setPso(list, st.pso);
    if (st.haveTopo) calls.setTopo(list, st.topo);
    static std::atomic<int64_t> lastLog{0};
    if (int64_t const t = nowMsSky(); t - lastLog.load() > 5000) {
        lastLog = t;
        ll_shim::info("[RF] World FX looking-down: end-of-world passes " + std::to_string(gDbgDome.exchange(0)) + ", clear-fallback ok " + std::to_string(gDbgFbOk.exchange(0)) +
                      ", missed " + std::to_string(gDbgFbNo.exchange(0) + gDbgStale.exchange(0)) + ", cloud passes " + std::to_string(gDbgCloud.exchange(0)));
    }
    return ok;
}
void domeFallback(ID3D12GraphicsCommandList* list, GameState const& st, Calls const& calls) {
    if (!gFxPso.load(std::memory_order_relaxed) || gFxSinceClear.load()) return;
    if (nowMsSky() - gLastCloudPassMs.load() < 60) return;      // the clouds are being drawn: the normal pass runs
    size_t rt0 = 0, dsv = 0;
    if (!rf::worldfx::listTargets(list, rt0, dsv) || rt0 != fxPairRt(dsv)) return;   // only on the world's own targets
    GameState s2 = st;
    s2.pso = gFxPso.load();
    if (drawWorldFxPassImpl(list, s2, calls)) { gFxSinceClear = true; ++gDbgDome; }
    static std::atomic<int64_t> lastLog{0};
    if (int64_t const t = nowMsSky(); t - lastLog.load() > 5000) {
        lastLog = t;
        ll_shim::info("[RF] World FX looking-down (sky draw): passes " + std::to_string(gDbgDome.exchange(0)) + ", clear-fallback ok " + std::to_string(gDbgFbOk.exchange(0)) +
                      ", refused " + std::to_string(gDbgFbNo.exchange(0) + gDbgStale.exchange(0)));
    }
    if (st.pso) calls.setPso(list, st.pso);
    if (st.haveTopo) calls.setTopo(list, st.topo);
}
static bool drawWorldFxPassImpl(ID3D12GraphicsCommandList* list, GameState const& st, Calls const& calls) {
    WorldFxLook const look = gLook;
    bool const blurOnly = gWorldSky.load(std::memory_order_relaxed) == 0;   // no World FX sky: only the motion blur draw
    // the pass also carries the cloud sea (sky pixels + terrain under the deck), so it runs with the block look off too
    if (rf::dred::safeMode()) { wfxStatus("safe mode: off for this run (the last two runs lost the GPU device)"); return false; }
    if (!st.rootKnown) { wfxStatus("waiting for the game's root state"); return false; }
    if (!blurOnly && (!gWsTexUp.load() || !gWsHeap)) { wfxStatus("waiting for the cloud textures"); return false; }
    GamePso g;
    {
        std::lock_guard l(gPsoMutex);
        auto it = gGame.find(st.pso);
        if (it == gGame.end()) { wfxStatus("not a tagged game pipeline"); return false; }
        g = it->second;
    }
    if (g.vv) { wfxStatus("Vibrant Visuals: not yet (classic renderer only)"); return false; }
    size_t rt0 = 0, dsv = 0;
    if (!rf::worldfx::listTargets(list, rt0, dsv)) { wfxStatus("waiting for the frame's targets"); return false; }
    ID3D12Resource* rt = rf::uicapture::rtvResourceOf(rt0);
    ID3D12Resource* ds = rf::glassarmor::dsvResource(dsv);
    if (!rt || !ds) { wfxStatus("frame targets unknown"); return false; }
    auto rd = rt->GetDesc(), dd = ds->GetDesc();
    if (rd.SampleDesc.Count > 1 || dd.SampleDesc.Count > 1) { wfxStatus("MSAA target: not supported"); return false; }
    bool const bgra = rd.Format == DXGI_FORMAT_B8G8R8A8_UNORM || rd.Format == DXGI_FORMAT_B8G8R8A8_TYPELESS || rd.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    bool const rgba = rd.Format == DXGI_FORMAT_R8G8B8A8_UNORM || rd.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS || rd.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    if (!bgra && !rgba) { wfxStatus("colour target is not 8-bit RGBA (format " + std::to_string(int(rd.Format)) + ", " + std::to_string(rd.Width) + "x" + std::to_string(rd.Height) + ")"); return false; }
    if (dd.Format != DXGI_FORMAT_D24_UNORM_S8_UINT && dd.Format != DXGI_FORMAT_R24G8_TYPELESS) { wfxStatus("depth is not D24S8 (format " + std::to_string(int(dd.Format)) + ")"); return false; }
    auto    snap = rf::lyrics::camera();
    int64_t now  = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (!snap.valid || now - snap.atMs > 250 || snap.proj[0] == 0 || snap.proj[5] == 0) { wfxStatus("waiting for the game camera"); return false; }
    ComPtr<ID3D12Device> dev;
    if (FAILED(list->GetDevice(IID_PPV_ARGS(&dev)))) return false;
    // [Main Menu] the panorama capture copies the world here: before the HUD and your hand are drawn
    auto const panoGrab = [&] { if (rf::pano::capturing()) rf::pano::grab(dev.Get(), list, rt, rd, bgra, 1.0f / snap.proj[0], 1.0f / snap.proj[5]); };
    // ---- camera motion blur, part 1: what the camera did since the last frame (see the draw below). Worked out before
    //      any GPU work: with no World FX sky and a still camera the pass has nothing to do at all.
    // (audit 2: no velocity against the clock any more - the streak is a share of the real pose-to-pose motion, so it
    //  always fits the gap between the two frames you see; the clock only caps it on slow frames)
    struct BlurPose { double pos[3]{}; float f[3]{}, r[3]{}, u[3]{}; };
    struct BlurCam { bool have = false; uint64_t frame = ~0ull; BlurPose last, before; float avgDt = 0.007f; std::chrono::steady_clock::time_point at{}; };
    static BlurCam bc;
    BlurPose now2;
    for (int a = 0; a < 3; ++a) { now2.pos[a] = snap.pos[a]; now2.f[a] = snap.forward[a]; now2.r[a] = snap.right[a]; now2.u[a] = snap.up[a]; }
    // (audit 3, 2026-11-19 - "laggy": the step used to follow the camera hook's call count, which can tick twice in one
    //  frame; then that frame measured no motion at all and the blur pulsed on / off frame to frame. It steps once per
    //  displayed frame now: "one frame ago" is the pose of the frame you last saw.)
    uint64_t const frameNo = gPresentSeq.load(std::memory_order_relaxed);
    if (frameNo != bc.frame || !bc.have) {
        auto const tNow = std::chrono::steady_clock::now();
        double const dt = std::chrono::duration<double>(tNow - bc.at).count();
        if (bc.have && dt < 0.1) { bc.before = bc.last; bc.avgDt += (float(std::clamp(dt, 0.002, 0.05)) - bc.avgDt) * 0.05f; }
        else bc.before = now2;                                   // the first frame, or after a pause: no motion known
        bc.last = now2; bc.have = true; bc.frame = frameNo; bc.at = tNow;
    } else bc.last = now2;   // a second pass in the same frame: the newest pose, the same "before"
    BlurPose pa = bc.before;                                    // the camera one frame ago
    float strength = rf::postfx::motionBlurWanted();
    float const blurMove = rf::postfx::motionBlurMove() >= 0.0f ? std::min(rf::postfx::motionBlurMove(), 1.5f) : look.blurMove;   // the client menu's slider wins over F6
    float blurFrac = 0.0f;
    if (strength > 0.0f) blurFrac = std::min(0.6f * strength, 0.006f * strength / bc.avgDt);
    if (rf::pano::capturing()) blurFrac = 0.0f;
    // (Fernando 2026-11-19: "every time I use motion blur it's broken or costs a lot of FPS - Blueberry's is buttery
    //  with zero FPS drop". Blueberry-style Smooth = FRAME BLENDING: each frame keeps a share of the one before (an
    //  exponential trail in time). No per-pixel gather, no velocity, no depth tests: one frame copy + one full-screen
    //  blend, ~0.1 ms at 1440p. The share follows the frame time, so the trail lasts the same ~ms at 60 or 240 FPS.)
    int const blurStyle = rf::postfx::motionBlurStyle() >= 0.0f ? int(rf::postfx::motionBlurStyle() + 0.5f) : look.blurStyle;
    float blendA = 0.0f;
    if (strength > 0.0f && blurStyle == 0 && !rf::pano::capturing()) {
        float const tau = 0.0075f * std::clamp(strength, 0.1f, 3.0f);          // the trail's time constant (s)
        blendA = std::min(std::exp(-bc.avgDt / tau), 0.86f);
        blurFrac = 0.0f;                                                       // not both
    }   // [Main Menu] the camera jumps 90 degrees per face: no smear in the panorama   // 60% of the gap at strength 1, never more than 6 ms of motion
    float bT[3] = {float(now2.pos[0] - pa.pos[0]), float(now2.pos[1] - pa.pos[1]), float(now2.pos[2] - pa.pos[2])};
    if (bT[0] * bT[0] + bT[1] * bT[1] + bT[2] * bT[2] > 9.0f) { pa = now2; bT[0] = bT[1] = bT[2] = 0.0f; }   // a teleport / respawn, not a move
    if (look.blurTest) {   // bench / review: a steady pretend motion (as if 6 ms ago), so a still frame shows the blur and its cost
        pa = now2; bT[0] = bT[1] = bT[2] = 0.0f; blurFrac = 1.0f;
        if (look.blurTest == 2) for (int a = 0; a < 3; ++a) bT[a] = snap.right[a] * 5.6f * 0.006f;   // a sprint sideways
        else {                                                                                        // 120 degrees a second
            float const cs = std::cos(0.0126f), sn = std::sin(0.0126f);
            for (float* b3 : {pa.f, pa.r, pa.u}) { float const x = b3[0], z = b3[2]; b3[0] = x * cs - z * sn; b3[2] = x * sn + z * cs; }
        }
    }
    for (int a = 0; a < 3; ++a) bT[a] *= blurMove;
    bool  blurNeed = false;
    float blurDead = 1.0f;
    ID3D12PipelineState* bp = nullptr;
    if (blurFrac > 0.0f) {
        rf::postfx::noteWorldBlur();
        float const focal = float(rd.Width) * 0.5f * std::fabs(snap.proj[0]);   // pixels per radian at the middle
        blurDead = std::max(0.9f, float(rd.Width) / 2560.0f);
        float w3[3]{};
        auto cross = [&](float const a[3], float const b[3]) { w3[0] += a[1] * b[2] - a[2] * b[1]; w3[1] += a[2] * b[0] - a[0] * b[2]; w3[2] += a[0] * b[1] - a[1] * b[0]; };
        cross(pa.f, now2.f); cross(pa.r, now2.r); cross(pa.u, now2.u);          // 2 sin(angle) * axis
        float const wl = 0.5f * std::sqrt(w3[0] * w3[0] + w3[1] * w3[1] + w3[2] * w3[2]) * blurFrac;
        float const tl = std::sqrt(bT[0] * bT[0] + bT[1] * bT[1] + bT[2] * bT[2]) * blurFrac;
        bp = derived(dev.Get(), g, 9);
        // would anything move a pixel past the dead zone? (turning: everywhere; moving: a thing 0.6 blocks away)
        blurNeed = bp && (wl * focal * 1.5f > blurDead || tl * focal / 0.6f > blurDead);
    }
    AtmosSet atm;
    { std::lock_guard l(gAtmosMutex); atm = gAtmos; }
    // [Thunderstorm, the way in and out] (Fernando 2026-12-29: "when you first enable it the sky is bright, then it just
    // randomly cuts to darker lighting - that needs to happen gradually, naturally"). The storm's light used to appear
    // the frame its pipeline finished building (about ten seconds after switching on, with only the rain until then).
    // Now the storm has an amount, gStormK 0..1: it rises over ~9 s once the storm's pass can draw, and falls over ~6 s
    // when the storm is switched off - the rain thins and the daylight comes back while it falls (the storm keeps
    // drawing, with its last settings, until it is gone).
    static float gStormK = 0.f; static bool gStormPassUp = false; static int64_t gStormTick = 0;
    static float gStormKeep[5] = {1.f, 1.f, 1.f, 24.f, 0.f}; static int gStormKeepLite = 0;
    bool stormHold = false;
    {
        int64_t const nowS = steadyMs();
        float const dtS = gStormTick ? std::clamp(float(nowS - gStormTick) / 1000.f, 0.f, 0.1f) : 0.f;
        gStormTick = nowS;
        bool const want = atm.wx && atm.wxMode > 2.5f;
        if (want) {
            gStormKeep[0] = atm.wxIntensity; gStormKeep[1] = atm.wxWind; gStormKeep[2] = atm.wxSize; gStormKeep[3] = atm.wxRange; gStormKeep[4] = atm.wxWet; gStormKeepLite = atm.wxWetLite;
            if (gStormPassUp) gStormK = std::min(1.f, gStormK + dtS / 9.f);
        } else if (gStormK > 0.f) {
            gStormK = std::max(0.f, gStormK - dtS / 6.f);
            if (gStormK > 0.f && !atm.wx) {   // switched off: it leaves, it does not vanish
                atm.wx = true; atm.wxMode = 3.f; atm.wxIntensity = gStormKeep[0]; atm.wxWind = gStormKeep[1]; atm.wxSize = gStormKeep[2];
                atm.wxRange = gStormKeep[3]; atm.wxWet = gStormKeep[4]; atm.wxWetLite = gStormKeepLite; atm.wxLight = false; stormHold = true;
            } else if (atm.wx) gStormK = 0.f;   // another weather took over: that one is the picture now
        }
        if (!want && !stormHold) gStormPassUp = false;
        gStormLive.store(gStormK > 0.f, std::memory_order_relaxed);
    }
    bool atmosNeed = (gAtmosOn.load(std::memory_order_relaxed) || stormHold) && atm.any();
    // [Soft overlay, release audit 2026-12-29] Ambience's lights and Weather's rain / snow / embers are light in the
    // air: they go in their own blended draw (PSWorldFxAtmosSoft, coarse shading rate) and the full-rate pass - which
    // rewrites every pixel - only runs for the things that reshape the picture (haze, mist, cosmetics, Chroma, Radiance,
    // Bokeh, Cyberspace, Cute World, wet / lava ground, a lightning flash, hit / jump effects).
    bool softOn = atmosNeed && ((atm.amb && atm.aAmount > 0.f) || atm.wx);
    bool wxFull = false, oneCand = false;
    int const devBits = gDevBits.load(std::memory_order_relaxed);
    int const wetLite = gDevWetLite.load(std::memory_order_relaxed) >= 0 ? gDevWetLite.load(std::memory_order_relaxed) : atm.wxWetLite;
    // the one coarse draw reads a half-size picture of the frame: the game's colour target has to be one a shader can
    // sample; with Ambience on the lights keep their own overlay and the full pass draws the rest, as before
    bool const oneOk = (devBits & 1) && (rd.Format == DXGI_FORMAT_R8G8B8A8_UNORM || rd.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS || rd.Format == DXGI_FORMAT_B8G8R8A8_UNORM || rd.Format == DXGI_FORMAT_B8G8R8A8_TYPELESS) &&
                       !(rd.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) && g.numRt == 1 && g.dsv != DXGI_FORMAT_UNKNOWN && calls.setRts && rt0 && dsv && !(atm.amb && atm.aAmount > 0.f);
    bool const fogOn = (atm.haze && atm.hStrength > 0.f) || (atm.mist && atm.mDensity > 0.f);
    if (atm.wx) {
        bool const rainLike = atm.wxMode < 0.5f || atm.wxMode > 2.5f;   // rain, thunderstorm
        if (!rainLike && atm.wxMode > 1.5f && atm.wxWet > 0.f) wxFull = true;   // fire: lava ground
        if (rainLike) {
            bool strike = false;
            if (atm.wxLight && atm.wxStrike > 0) {   // a lightning strike is playing: flash, bolt, impact frame - the full pass
                int64_t const wall = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
                strike = wall - atm.wxStrike >= 0 && wall - atm.wxStrike < 1600;
            }
            // [One coarse draw, 2026-12-30] between strikes the storm's light, its rain (and wet ground without the
            // mirror) are laid over the frame by the blend alone: no frame copy, no full-rate rewrite
            // (shaders/worldfx_atmos.hlsl PSWorldFxWxOne). It reads a half-size picture of the frame, so the game's colour
            // target has to be one a shader can sample; with Ambience on the lights and the rain keep their own overlay.
            bool const look = atm.wxMode > 2.5f || atm.wxWet > 0.f;   // there is something to lay over the frame
            if (strike) wxFull = true;
            else if (look) {
                oneCand = oneOk && (atm.wxWet <= 0.f || wetLite > 0);
                if (!oneCand) wxFull = true;
            }
        }
    }
    // [Mist / Haze in the one coarse draw, 2026-12-30] alone, or with rain / a thunderstorm, they are laid over the frame
    // by that draw (PSWorldFxWxOne): no frame copy, no full-rate rewrite. With snow / embers, Ambience, or anything
    // that reshapes the picture, the full pass draws them as before. (WfxDev.txt "fog_full 1": always the full pass.)
    bool const fogOne = fogOn && oneOk && !wxFull && !(devBits & 32) && (!atm.wx || atm.wxMode < 0.5f || atm.wxMode > 2.5f);
    if (fogOne) oneCand = true;
    bool const fullMain = (fogOn && !fogOne) || atm.cosmetics() || atm.chroma || atm.rad || atm.bk || atm.cy || atm.cu || wxFull;
    if (fogOne && atmosNeed) softOn = true;   // (the coarse draw goes where the overlay goes)
    bool fullNeed = atmosNeed && fullMain;
    if (atmosNeed && !fullMain) {
        // only the hit / jump effects are on: the pass costs a frame copy and a full-screen draw - only while one plays
        atmosNeed = false;
        if (auto const* ev = rf::postfx::fxEvents()) {
            int64_t const nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
            float const maxAge = std::max({atm.jcDur, atm.hsDur, atm.rpDur, atm.paDur, 0.9f});
            for (auto const& e : ev->e) if (e.atMs > 0 && e.kind != 0 && float(nowMs - e.atMs) < maxAge * 1000.0f) { atmosNeed = true; break; }
            if (atm.hs && inkAlive(nowMs, std::max(atm.hsDur, 8.0f))) atmosNeed = true;   // puddles still on the ground
            // Block Outline: only while you aim at a block (and a moment after, while it fades)
            if (atm.bo && ev->version >= 3 && ev->size >= offsetof(rf::postfx::BfFxEventsV1, pvx) && nowMs - ev->bAtMs < 600) {
                static int64_t lastBlockMs = 0;
                if (ev->bface != 255u) lastBlockMs = nowMs;
                if (nowMs - lastBlockMs < 400) atmosNeed = true;
            }
        }
        fullNeed = atmosNeed;          // one of them is playing: the full pass draws it
        atmosNeed = fullNeed || softOn;
    }
    // [Cape] with the cape on, the pass also writes depth (where the cloth hangs) so later draws - Glass Armor - go behind
    // it; only while the world's depth is writable here
    bool const capeDepth = fullNeed && atm.cp && rf::glassarmor::stateOf(ds, D3D12_RESOURCE_STATE_DEPTH_WRITE) == D3D12_RESOURCE_STATE_DEPTH_WRITE;
    // the overlay's pipeline is small (it builds in a moment); until it is there the full pass draws the particles as before
    ID3D12PipelineState* const softPso = softOn ? derived(dev.Get(), g, 23) : nullptr;
    bool const softSplit = softPso != nullptr;
    bool const fullDraw  = fullNeed || (softOn && !softSplit);
    ID3D12PipelineState* ap = atmosNeed && fullDraw ? derived(dev.Get(), g, capeDepth ? 20 : 19) : nullptr;   // Haze + Mist
    // the one-draw storm: on frames where the full pass is not drawing (it draws the same light itself when it is)
    ID3D12PipelineState* oneSky = nullptr; ID3D12PipelineState* oneTer = nullptr; ID3D12PipelineState* lowPso = nullptr;
    bool oneDraw = oneCand && softSplit && !fullDraw;
    if (oneDraw) {
        oneSky = derived(dev.Get(), g, 28); oneTer = derived(dev.Get(), g, 29); lowPso = derived(dev.Get(), g, 31);
        if (!oneSky || !oneTer || !lowPso) oneDraw = false;   // (being built - a moment: until then only the rain falls)
    }
    // prewarm: the cape's depth variant takes ~2 s to build (worker) - start it with the plain one, so the cape is
    // there the moment it's switched on instead of popping in a couple of seconds late
    if (fullNeed && !capeDepth) (void)derived(dev.Get(), g, 20);
    if (!ap && !softSplit) atmosNeed = false;
    // F6 "Test bed" / config/Test.txt "bed": taken here, before the match-only decision (it used to be taken inside the
    // look's own block, which a sky without World FX only enters once a bed is already standing: the test never began)
    if (gTestBedReq.exchange(0)) {
        float fx = snap.forward[0], fz = snap.forward[2], fl = std::sqrt(fx * fx + fz * fz);
        if (fl < 1e-3f) fx = 0, fz = 1, fl = 1;
        fx /= fl, fz /= fl;
        gTestBed.p[0] = float(snap.pos[0]) + fx * 3.5f; gTestBed.p[2] = float(snap.pos[2]) + fz * 3.5f;
        gTestBed.p[1] = float(snap.pos[1]) - 1.62f;
        gTestBed.yaw = std::atan2(fx, -fz);   // its foot towards you: (-sin yaw, cos yaw) = -forward
        gTestBed.at = steadyMs();
    }
    // [Match FX on any sky] no World FX sky, but a kill / impact frame / fireworks / shards are playing: the pass draws them alone
    bool const matchOnly = blurOnly && gWsTexUp.load() && gWsHeap && matchFxLive();
    bool const blendNeed = blendA > 0.0f;
    if (blendNeed) rf::postfx::noteWorldBlur();                                // the Present-time blur stays off
    if (blurOnly && !blurNeed && !blendNeed && !atmosNeed && !matchOnly && gFadeStage.load() == 0) {   // nothing to draw: the frame counts as done (and the pass's anchors learn from it)
        if (gAtmosOn.load(std::memory_order_relaxed) && !ap && !softSplit) { wfxStatus("building the haze / mist pipeline (in the background)"); return false; }
        if (blurFrac > 0.0f && !bp) { wfxStatus("building the motion blur pipeline (in the background)"); return false; }
        {   // the grab copies out of the colour target as a render target: only when it is one here (see the states note below)
            int const in = rf::glassarmor::stateInList(list, rt);
            if ((in >= 0 ? unsigned(in) : rf::glassarmor::stateOf(rt, D3D12_RESOURCE_STATE_RENDER_TARGET)) == unsigned(D3D12_RESOURCE_STATE_RENDER_TARGET)) panoGrab();
        }
        ++gPassesThisFrame;
        return true;
    }
    // a kill playing this frame: the pass with the death scenes (built in the background the first time; until it is
    // ready the lean pass draws and the kill simply has no scene yet)
    bool const killsNow = (!blurOnly || matchOnly) && [&] { MatchFrame const m0 = matchFrame(look); return m0.cb.m0[1] > 0.5f && m0.cb.m1[2] > 0.5f; }();
    int const kAdd = killsNow ? 10 : 0;
    ID3D12PipelineState* pso = nullptr;
    if (killsNow) pso = derived(dev.Get(), g, (look.glass > 0.0f && !matchOnly ? 6 : 5) + kAdd);
    else if (!blurOnly || matchOnly) derived(dev.Get(), g, (look.glass > 0.0f && !matchOnly ? 6 : 5) + 10);   // warm it up before the first kill needs it
    bool const killPso = pso != nullptr;
    if (!pso && (!blurOnly || matchOnly)) pso = derived(dev.Get(), g, look.glass > 0.0f && !matchOnly ? 6 : 5);
    if (!pso && !blurOnly) { wfxStatus("building the pass pipeline (in the background)"); return false; }
    // (2026-11-23: joining a server crashed the game inside the GPU driver - with the World FX sky off no World FX pipeline
    //  had been built yet, so its root signature did not exist and the blur-only path bound a null one. Make sure it
    //  exists before anything is recorded; skip the frame if it can't be made.)
    if (!gWfxRoot && !makeWfxRoot(dev.Get())) { wfxStatus("root signature failed"); return false; }
    bool const matchDraw = matchOnly && pso;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fpC{}, df{};
    UINT64 rTot = 0, dTot = 0;
    dev->GetCopyableFootprints(&rd, 0, 1, 0, &fpC, nullptr, nullptr, &rTot);
    dev->GetCopyableFootprints(&dd, 0, 1, 0, &df, nullptr, nullptr, &dTot);
    {
        std::lock_guard l(gWfxMutex);
        if (!wfxBuffer(dev.Get(), gWfxBufs.scene, gWfxBufs.sceneSize, rTot) || !wfxBuffer(dev.Get(), gWfxBufs.depth, gWfxBufs.depthSize, dTot)) {
            gWfxStatus = "buffers failed"; return false;
        }
    }
    ID3D12Resource* sb = gWfxBufs.scene.Get();
    ID3D12Resource* db = gWfxBufs.depth.Get();
    // What state are the world's targets in, HERE, on this list? Two sources:
    //  - the list itself moved them (rf::glassarmor::stateInList): a fact. The game does that at the end of its world
    //    list - both to COPY_SOURCE - and the pass anchored at that list's Close then starts from there.
    //  - else the last transition seen on any list (stateOf): a guess, good only when it says "still being drawn to".
    // (2026-12-25: the game closed while joining The Hive - device removed at Present, 0x887A0001, after a command list
    //  failed to Close. In 6 of the 7 such reports in logs/rf_gpu_crash.txt the last thing on the trail is this copy with
    //  the colour target's guessed state 0 (COMMON): the game had let go of that target - a server join / pack reload
    //  remakes them - and barriers recorded from a wrong state are an invalid call. First answer: sit the frame out
    //  unless the guess says RENDER_TARGET. That also sat out every frame the game had moved the targets to COPY_SOURCE
    //  itself (about one frame every 3 s in Cloud Sea: a one-frame flash of the plain sky), and before it the pass ran
    //  on those frames but left the colour target in RENDER_TARGET where the game expects COPY_SOURCE - a state the
    //  NVIDIA driver forgives and others may not. 2026-12-28: facts are used as they are and put back exactly.)
    int const inRt = rf::glassarmor::stateInList(list, rt), inDs = rf::glassarmor::stateInList(list, ds);
    auto rtState = D3D12_RESOURCE_STATES(inRt >= 0 ? unsigned(inRt) : rf::glassarmor::stateOf(rt, D3D12_RESOURCE_STATE_RENDER_TARGET));
    auto dsState = D3D12_RESOURCE_STATES(inDs >= 0 ? unsigned(inDs) : rf::glassarmor::stateOf(ds, D3D12_RESOURCE_STATE_DEPTH_WRITE));
    // [Looking down, 2026-12-30] The end-of-world anchor only fires on a list the game itself has just drawn blocks on,
    // into these very targets (tGameDrewHere). A draw needs its colour target in RENDER_TARGET and its depth in
    // DEPTH_WRITE, so with no transition on this list that IS their state here - whatever the any-list table says. The
    // table said COPY_SOURCE (last frame's end of the world list, recorded in parallel with this one) about once a
    // second looking straight down in third person: the pass sat those frames out = cape / wings / halo blinking.
    // Only that one case is read this way, and only for targets the game moved within the last two frames: a target it
    // let go of (server join: the 2026-12-25 crash, guessed state COMMON) still sits the frame out.
    if (tGameDrewHere && inRt < 0 && inDs < 0 && rtState == D3D12_RESOURCE_STATE_COPY_SOURCE && dsState == D3D12_RESOURCE_STATE_COPY_SOURCE &&
        rf::glassarmor::stateFresh(rt, unsigned(D3D12_RESOURCE_STATE_COPY_SOURCE), 2) && rf::glassarmor::stateFresh(ds, unsigned(D3D12_RESOURCE_STATE_COPY_SOURCE), 2)) {
        rtState = D3D12_RESOURCE_STATE_RENDER_TARGET;
        dsState = D3D12_RESOURCE_STATE_DEPTH_WRITE;
        static std::atomic<long> n{0};
        if (long const k = ++n; k <= 3 || k % 2000 == 0) ll_shim::info("[RF] World FX pass: targets read as being drawn to (the game drew blocks on this list), " + std::to_string(k) + " so far");
    }
    bool const rtOk = rtState == D3D12_RESOURCE_STATE_RENDER_TARGET || (inRt >= 0 && rtState == D3D12_RESOURCE_STATE_COPY_SOURCE);
    bool const dsOk = dsState == D3D12_RESOURCE_STATE_DEPTH_WRITE || dsState == D3D12_RESOURCE_STATE_DEPTH_READ || (inDs >= 0 && dsState == D3D12_RESOURCE_STATE_COPY_SOURCE);
    if (!rtOk || !dsOk) {
        static std::atomic<long> skipped{0};
        long const n = ++skipped;
        if (n <= 5 || n % 500 == 0)
            ll_shim::warn("[RF] World FX pass skipped: the world's targets are not in a state the pass can start from (colour " + std::to_string(unsigned(rtState)) +
                          (inRt >= 0 ? " on this list" : " guessed") + ", depth " + std::to_string(unsigned(dsState)) + (inDs >= 0 ? " on this list" : " guessed") + "), " +
                          std::to_string(n) + " so far");
        wfxStatus("skipped a frame: the game is remaking its targets");
        return false;
    }
    wfxperf::pollBench();
    uint64_t const tsFrame = uint64_t(gWfxFrames.load());
    bool const timed = wfxperf::begin(dev.Get(), list, tsFrame);
    // [No needless copies, 2026-12-29] Measured at 4K: the colour copy is ~0.25 ms and the depth copy ~0.15 ms of every
    // frame the pass runs, whatever it draws. The colour copy is now only made on frames where a draw reads the frame
    // (the World FX look, the full atmos pass, the blur, the blends, lights that add); rain / snow / the storm between
    // strikes are laid over the frame by the blend and never read it. (The depth copy stays: see WfxDev.)
    bool const lookDraws  = !blurOnly || matchDraw;
    bool const softAdds0  = softSplit && ((atm.amb && atm.aAmount > 0.f) || (atm.wx && atm.wxMode > 1.5f && atm.wxMode < 2.5f));
    bool const colourNeed = !(devBits & 2) || lookDraws || (ap && fullDraw) || blurNeed || blendNeed || gFadeStage.load() != 0 || softAdds0 || rf::pano::capturing();
    // the one-draw storm's half-size picture of the frame (our own target) + its views
    static ComPtr<ID3D12Resource> lowTex; static UINT lowW = 0, lowH = 0; static ComPtr<ID3D12DescriptorHeap> lowRtvHeap;
    if (oneDraw) {
        UINT const w2 = (UINT(rd.Width) + 1) / 2, h2 = (rd.Height + 1) / 2;
        if (!lowRtvHeap) {
            D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; hd.NumDescriptors = 1;
            if (FAILED(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&lowRtvHeap)))) oneDraw = false;
        }
        if (oneDraw && (!lowTex || lowW != w2 || lowH != h2)) {
            D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
            D3D12_RESOURCE_DESC td{};
            td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; td.Width = w2; td.Height = h2; td.DepthOrArraySize = 1; td.MipLevels = 1;
            td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1; td.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            ComPtr<ID3D12Resource> nt;
            if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&nt)))) oneDraw = false;
            else {
                std::lock_guard l(gWfxMutex);
                if (lowTex) gGrave.push_back(lowTex);   // still referenced by frames in flight
                lowTex = nt; lowW = w2; lowH = h2;
                dev->CreateRenderTargetView(lowTex.Get(), nullptr, lowRtvHeap->GetCPUDescriptorHandleForHeapStart());
            }
        }
    }
    static ComPtr<ID3D12DescriptorHeap> depthHeap; static UINT depthSlot = 0;
    if (oneDraw && !depthHeap) {   // our views of the game's colour target (a ring: frames still in flight keep theirs) and of our picture
        D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors = 16; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (FAILED(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&depthHeap)))) oneDraw = false;
    }
    {
        static int lastMode = -1, notes = 0;
        int const mode = (colourNeed ? 1 : 0) | (oneDraw ? 8 : 0) | (oneDraw && fogOne ? 16 : 0);
        if (mode != lastMode && notes < 60) {
            lastMode = mode; ++notes;
            ll_shim::info(std::string("[RF] World FX pass: ") + (colourNeed ? "colour + depth copied" : "depth copied, no colour copy") +
                          (oneDraw ? (fogOne ? ", mist / haze (+ storm light, rain) in one coarse draw" : ", storm light + rain in one coarse draw") : "") + " (colour format " + std::to_string(int(rd.Format)) + ", depth format " + std::to_string(int(dd.Format)) + ", flags " + std::to_string(int(dd.Flags)) + ")");
        }
    }
    D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
    dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    // while the pass draws: colour is a render target, depth is what the game's depth view needs (its draws test against
    // it, the cape writes it). A depth the game had already moved to COPY_SOURCE is writable for the pass and goes back.
    auto const dsDraw = dsState == D3D12_RESOURCE_STATE_COPY_SOURCE ? D3D12_RESOURCE_STATE_DEPTH_WRITE : dsState;
    auto const statesBack = [&] {   // every state exactly as the game left it; our buffers ready for the next frame's copy
        wfxBarrier(list, sb, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
        wfxBarrier(list, db, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
        wfxBarrier(list, rt, D3D12_RESOURCE_STATE_RENDER_TARGET, rtState);
        wfxBarrier(list, ds, dsDraw, dsState);
    };
    rf::dred::crumb(list, "World FX pass copy: colour state / depth state / w<<32|h (colour fmt<<48, depth fmt<<56)", rtState, dsState,
                    (rd.Width << 32) | rd.Height | (UINT64(rd.Format) << 48) | (UINT64(dd.Format) << 56));
    wfxBarrier(list, rt, rtState, D3D12_RESOURCE_STATE_COPY_SOURCE);
    wfxBarrier(list, ds, dsState, D3D12_RESOURCE_STATE_COPY_SOURCE);
    if (colourNeed) {
        dst.pResource = sb, dst.PlacedFootprint = fpC, src.pResource = rt, src.SubresourceIndex = 0;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }
    dst.pResource = db, dst.PlacedFootprint = df, src.pResource = ds, src.SubresourceIndex = 0;
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    wfxBarrier(list, rt, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    wfxBarrier(list, ds, D3D12_RESOURCE_STATE_COPY_SOURCE, dsDraw);
    wfxBarrier(list, sb, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    wfxBarrier(list, db, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

    float c[44]{};
    std::memcpy(c + 0, snap.forward, 12); c[3] = 1.0f / std::fabs(snap.proj[0]);
    std::memcpy(c + 4, snap.right, 12);   c[7] = 1.0f / std::fabs(snap.proj[5]);
    std::memcpy(c + 8, snap.up, 12);      c[11] = float(std::fmod(std::chrono::duration<double>(std::chrono::steady_clock::now() - gWsT0).count(), 1000.0));
    c[12] = 0.025f; c[13] = look.air; c[14] = look.glass; c[15] = bgra ? 1.0f : 0.0f; // Bedrock world near plane (probe-verified); the living world's strength
    c[16] = float(rd.Width); c[17] = float(rd.Height); c[18] = float(fpC.Footprint.RowPitch); c[19] = float(df.Footprint.RowPitch);
    c[20] = 0.17605f; c[21] = 0.11247f; c[22] = -0.97794f; c[23] = look.shadows ? look.shadow : 0.0f;
    gViewYaw.store(std::atan2(snap.forward[2], snap.forward[0]), std::memory_order_relaxed);
    { float const lp[3] = {float(snap.pos[0]), float(snap.pos[1]), float(snap.pos[2])}; rf::deathsfx::setListener(lp, snap.forward); }
    if (!blurOnly || matchDraw) {   // ---- the World FX look itself (everything down to the motion blur); or, with no World FX sky, the match's moments alone
    if (gTestImpactReq.exchange(0)) {   // the victim stands 3 blocks ahead (put a mob there to see its silhouette)
        for (int a = 0; a < 3; ++a) gTestImpact.p[a] = float(snap.pos[a]) + snap.forward[a] * 3.0f;
        gTestImpact.p[1] = float(snap.pos[1]) - 1.62f;
        gTestImpact.at = steadyMs();
    }
    if (gTestKillReq.exchange(0)) {
        for (int a = 0; a < 3; ++a) gTestKill.p[a] = float(snap.pos[a]) + snap.forward[a] * 6.0f;
        gTestKill.p[1] = float(snap.pos[1]) - 1.62f;
        gTestKill.kind = gTestKill.kind == 3 ? 4 : 3;
        gTestKill.at = steadyMs();
    }
    MatchFrame const mf = matchFrame(look);
    updateAnchor(snap.pos);
    if (BfMatchFxV1 const* sb2 = gSkinSrc) {   // new skins from Bedrock Forge: one 64 x 1024 texture, slot by slot
        uint64_t gen = 0;
        for (int i = 0; i < 16; ++i) gen = gen * 1315423911ull + sb2->skins[i].gen * 2ull + sb2->skins[i].ok;
        if (gen != gSkinGen) {
            gSkinGen = gen;
            std::vector<uint8_t> px(64 * 1024 * 4, 0);
            for (int i = 0; i < 16; ++i)
                if (sb2->skins[i].ok) std::memcpy(px.data() + size_t(i) * 64 * 64 * 4, sb2->skins[i].px, 64 * 64 * 4);
            if (auto tex = uploadLevels(dev.Get(), list, DXGI_FORMAT_R8G8B8A8_UNORM, 64, 1024, 4, {px.data()})) {
                if (gWsSkins) gSkinGrave.push_back(gWsSkins);
                while (gSkinGrave.size() > 4) gSkinGrave.pop_front();
                gWsSkins = tex;
                D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
                sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                sv.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sv.Texture2D.MipLevels = 1;
                auto hh = gWsHeap->GetCPUDescriptorHandleForHeapStart();
                hh.ptr += 2 * size_t(dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV));
                dev->CreateShaderResourceView(gWsSkins.Get(), &sv, hh);
            }
        }
    }
    D3D12_GPU_VIRTUAL_ADDRESS const mcb = uploadMatch(dev.Get(), mf.cb);
    if (!mcb) {   // nothing drawn yet, but the barriers above are on the list: put every state back before leaving
        if (timed) wfxperf::end(list, tsFrame);
        statesBack();
        wfxStatus("match buffer failed");
        return false;
    }
    c[24] = look.shadows ? look.ao : 0.0f; c[25] = look.shadows ? look.rim : 0.0f; c[26] = float(look.debug); c[27] = mf.phase;
    // the cloud sea, depth-tested against the terrain: same deck + clock as the sky pass (drawWorldSky)
    c[28] = float(snap.pos[0]); c[29] = float(snap.pos[1]); c[30] = float(snap.pos[2]);
    deckOf(mf, c[31], c[32], c[33]);
    c[34] = float(std::fmod(std::chrono::duration<double>(std::chrono::steady_clock::now() - gWsT0).count(), 20000.0));
    c[35] = gAnchored ? 1.0f : 0.0f;
    c[36] = look.rays; c[37] = look.clouds; c[38] = adaptQuality(); c[39] = look.ink;
    c[41] = gUnderwater.load(std::memory_order_relaxed) && !matchDraw ? 1.0f : 0.0f;   // your head under water: the pass draws the water instead
    if (matchDraw) { c[13] = 0.0f; c[14] = 0.0f; c[42] = 1.0f; }   // the match's moments only: no living air, no glass rim, no look
    ID3D12DescriptorHeap* heaps[] = {gWsHeap.Get()};
    calls.setHeaps(list, 1, heaps);
    calls.setRootSig(list, gWfxRoot.Get());
    calls.setConsts(list, 0, 44, c, 0);
    calls.setTable(list, 3, gWsHeap->GetGPUDescriptorHandleForHeapStart().ptr);
    list->SetGraphicsRootShaderResourceView(1, sb->GetGPUVirtualAddress());
    list->SetGraphicsRootShaderResourceView(2, db->GetGPUVirtualAddress());
    list->SetGraphicsRootConstantBufferView(4, mcb);
    calls.setTopo(list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    // Novak Glass: the sky and its city are the dear part of the pass (measured 5.6 - 6.9 ms at 4K, most of it sky and
    // void pixels). Split the pass by the depth buffer: sky pixels in one draw shaded at a coarse rate (variable rate
    // shading: one shader run per 2x2 pixels), blocks and players in a second draw at full rate - they stay sharp.
    ComPtr<ID3D12GraphicsCommandList5> l5;
    ID3D12PipelineState* psoSky = nullptr; ID3D12PipelineState* psoTer = nullptr;
    // Cloud Sea takes the same split from 1440p up (Hive BedWars at 3840x2160, 2026-12-31: the pass 4-5 ms, a match at
    // 90-110 FPS against 155 without the look; islands in the air = most of the screen is sky and cloud deck, all of it
    // shaded per pixel). Clouds are soft: 2x2 at 4K, 2x1 at 1440p; 1080p stays per pixel.
    int const glassRate = int(look.skyRate + 0.5f);
    int const seaRate   = rd.Height >= 1800 ? glassRate : rd.Height >= 1300 ? std::min(glassRate, 1) : 0;
    // "Look resolution" (Novak, 2026-12-31: a full-resolution look or a faster PvP one, his switch): the block half of the
    // split is shaded 2x1 (Balanced) or 2x2 (Performance) as well - the world under the look at half resolution, hand and
    // HUD untouched (they draw after the pass). With it on the split runs at every resolution and the sky half goes 2x2.
    int const terRate = matchDraw ? 0 : gUi.lookRes;
    int const rate = matchDraw ? 0 : terRate > 0 ? 2 : look.glass > 0.0f ? glassRate : seaRate;
    if (rate > 0 && SUCCEEDED(list->QueryInterface(IID_PPV_ARGS(&l5)))) {
        static int vrs = -1;
        if (vrs < 0) {
            D3D12_FEATURE_DATA_D3D12_OPTIONS6 o6{};
            vrs = SUCCEEDED(dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS6, &o6, sizeof o6)) && o6.VariableShadingRateTier != D3D12_VARIABLE_SHADING_RATE_TIER_NOT_SUPPORTED ? 1 : 0;
        }
        gVrsOk.store(vrs, std::memory_order_relaxed);
        if (vrs == 1) {
            if (look.glass > 0.0f) {
                if (killPso) { psoSky = derived(dev.Get(), g, 17); psoTer = derived(dev.Get(), g, 18); }
                if (!psoSky || !psoTer) { psoSky = derived(dev.Get(), g, 7); psoTer = derived(dev.Get(), g, 8); }
            } else {   // Cloud Sea's halves: 32 / 33, with the death scenes 34 / 35. Until both are built (or while a kill
                       // plays and its halves are not there yet) the one full draw below stays - never a kill without its scene
                psoSky = derived(dev.Get(), g, killPso ? 34 : 32); psoTer = derived(dev.Get(), g, killPso ? 35 : 33);
                if (!killPso) { (void)derived(dev.Get(), g, 34); (void)derived(dev.Get(), g, 35); }   // warm them before the first kill
            }
        }
    }
    if (psoSky && psoTer) {
        D3D12_VIEWPORT vp{0.0f, 0.0f, float(rd.Width), float(rd.Height), 1.0f, 1.0f};   // every pixel at depth 1: the sky's depth
        list->RSSetViewports(1, &vp);
        c[40] = 1.0f;
        calls.setConsts(list, 0, 44, c, 0);
        calls.setPso(list, psoSky);
        l5->RSSetShadingRate(rate == 1 ? D3D12_SHADING_RATE_2X1 : D3D12_SHADING_RATE_2X2, nullptr);
        calls.draw(list, 3, 1, 0, 0);
        l5->RSSetShadingRate(D3D12_SHADING_RATE_1X1, nullptr);
        c[40] = 0.0f;
        calls.setConsts(list, 0, 44, c, 0);
        calls.setPso(list, psoTer);
        if (terRate > 0) l5->RSSetShadingRate(terRate == 1 ? D3D12_SHADING_RATE_2X1 : D3D12_SHADING_RATE_2X2, nullptr);
        calls.draw(list, 3, 1, 0, 0);
        if (terRate > 0) l5->RSSetShadingRate(D3D12_SHADING_RATE_1X1, nullptr);
        vp.MinDepth = 0.0f;
        list->RSSetViewports(1, &vp);
    } else {
        calls.setPso(list, pso);
        calls.draw(list, 3, 1, 0, 0);
    }
    } else {       // no World FX sky: only what the blur draw needs
        // (2026-11-23: joining a server crashed the game in the GPU driver right here - the root signature is only made
        //  with a World FX pipeline, and with the World FX sky off none had been made yet: SetGraphicsRootSignature(null).
        //  Make it now, and skip this frame's pass if that fails.)
        calls.setRootSig(list, gWfxRoot.Get());
        list->SetGraphicsRootShaderResourceView(1, sb->GetGPUVirtualAddress());
        list->SetGraphicsRootShaderResourceView(2, db->GetGPUVirtualAddress());
        if (oneDraw) { ID3D12DescriptorHeap* dh[] = {depthHeap.Get()}; calls.setHeaps(list, 1, dh); }
        calls.setTopo(list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    }
    // the things that move by themselves (Bedrock Forge: players, mobs, dropped items), camera-relative: the blur leaves
    // them sharp, the haze / mist leave them their colours. Yourself only in third person - in first person the camera
    // is inside your own box.
    auto uploadActors = [&]() -> D3D12_GPU_VIRTUAL_ADDRESS {
        struct ActCb { float info[4]; float pos[24][4]; float dim[24][4]; float amb[4][4]; float evP[16][4]; float evK[16][4]; float fx[7][4];
                       float pl[4]; float trP[32][4]; float cs[6][4];
                       float chP[48][4]; float ch[2][4]; float rad[2][4]; float wx[2][4]; float bk[2][4]; float pa[2][4]; float trB[4]; float wxL[4];
                       float bo[3][4]; float wg[2][4]; float cp[3][4]; float cy[2][4]; float cu[2][4]; float ink[24][4]; float inkInfo[4]; float inkD[24][4]; float pl2[4]; } acb{};   // amb / ev / fx / cosmetics / post: worldfx_atmos.hlsl
        acb.pl[3] = -100.f;
        acb.ch[0][3] = -1.f;
        if (atm.post()) {
            auto lin = [](float v) { return v * v; };
            if (atm.chroma) {
                // Round 4 (Fernando 2026-12-29: "choppy - you walk, it takes a minute and then boom, a spot is coloured").
                // Point 0 is you, every frame. Behind you a point is left every third of a brush; it is born under your
                // own disc (same size: no pop) and swells to the full brush over ~3 s. The old end of the trail fades
                // out over its last seconds - also when it is pushed out by the 47-point limit - instead of vanishing.
                // (worldfx_atmos.hlsl chroma(): w = floor(grow * 1000) + fade * 0.999)
                struct ChPt { double x, y, z; int64_t born; int64_t kill; };
                static std::deque<ChPt> walked;
                int64_t const nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
                double const fx = snap.pos[0], fy = snap.pos[1] - 1.62, fz = snap.pos[2];
                double const step = std::max(0.6, double(atm.chBrush) * 0.3);
                auto const far2 = [&](ChPt const& p) { double ax = fx - p.x, ay = fy - p.y, az = fz - p.z; return ax * ax + ay * ay + az * az; };
                if (!walked.empty() && far2(walked.front()) > 40.0 * 40.0) walked.clear();   // a teleport / respawn: a new trail
                if (walked.empty() || far2(walked.front()) >= step * step) walked.push_front({fx, fy, fz, nowMs, 0});
                float const mem = std::max(atm.chMemory, 3.0f);
                for (size_t i = 0; i < walked.size(); ++i) {   // too many, or remembered long enough: begin to let go
                    auto& p = walked[i];
                    if (!p.kill && (i >= 44 || float(nowMs - p.born) > (mem - 2.5f) * 1000.f)) p.kill = nowMs;
                }
                while (!walked.empty() && walked.back().kill && nowMs - walked.back().kill > 2500) walked.pop_back();
                // you: grow carries how fast you move (the crest on your own front is brightest while you walk)
                static double lx = 0, lz = 0; static int64_t lt = 0; static float spd = 0.f;
                if (lt && nowMs > lt) { float const v = float(std::hypot(fx - lx, fz - lz) * 1000.0 / double(nowMs - lt)); if (v < 40.f) spd += (v - spd) * 0.15f; }
                lx = fx; lz = fz; lt = nowMs;
                int n = 0;
                acb.chP[0][0] = 0.f; acb.chP[0][1] = -1.62f; acb.chP[0][2] = 0.f;
                acb.chP[0][3] = std::floor((1.f - std::clamp(spd / 4.3f, 0.f, 1.f)) * 1000.f) + 0.999f;
                n = 1;
                for (auto const& p : walked) {
                    acb.chP[n][0] = float(p.x - snap.pos[0]); acb.chP[n][1] = float(p.y - snap.pos[1]); acb.chP[n][2] = float(p.z - snap.pos[2]);
                    float const grow = std::clamp(float(nowMs - p.born) / 1500.f, 0.f, 1.f);
                    float fade = 1.f;
                    if (p.kill) { float const u = std::clamp(float(nowMs - p.kill) / 2500.f, 0.f, 1.f); fade = 1.f - u * u * (3.f - 2.f * u); }
                    acb.chP[n][3] = std::floor(grow * 1000.f) + fade * 0.999f;
                    if (++n == 48) break;
                }
                for (int k = 0; k < 3; ++k) acb.ch[0][k] = lin(atm.chTone[k]);
                acb.ch[0][3] = atm.chHint; acb.ch[1][0] = atm.chBrush; acb.ch[1][1] = atm.chMemory; acb.ch[1][2] = atm.chLiving ? 1.f : 0.f; acb.ch[1][3] = float(n);
            }
            if (atm.rad) {
                for (int k = 0; k < 3; ++k) acb.rad[0][k] = lin(atm.radC[k]);
                acb.rad[0][3] = std::max(1.f, atm.radWidth * float(rd.Height) / 1080.f);
                acb.rad[1][0] = atm.radGlow; acb.rad[1][1] = atm.radFill; acb.rad[1][2] = atm.radSpeed; acb.rad[1][3] = 1.f;
            }
            if (atm.bk) {
                acb.bk[0][0] = atm.bkMode; acb.bk[0][1] = atm.bkDist; acb.bk[0][2] = atm.bkBand; acb.bk[0][3] = std::max(atm.bkBlur, 0.01f);
                acb.bk[1][0] = atm.bkHi; acb.bk[1][1] = atm.bkNear ? 1.f : 0.f; acb.bk[1][2] = atm.bkFringe;
            }
            if (atm.wx) {
                acb.wx[0][0] = atm.wxMode; acb.wx[0][1] = atm.wxIntensity; acb.wx[0][2] = atm.wxWind; acb.wx[0][3] = atm.wxSize;
                acb.wx[1][0] = atm.wxRange; acb.wx[1][1] = (atm.wxMode < 0.5f || atm.wxMode > 1.5f) ? atm.wxWet : 0.f;   // rain / thunderstorm: wet ground; fire: lava ground
                if (atm.wxMode > 2.5f) {   // the storm's amount: its light, and how much of its rain is falling yet
                    float const sk = gStormK * gStormK * (3.f - 2.f * gStormK);
                    acb.wx[1][2] = sk; acb.wx[0][1] *= 0.30f + 0.70f * sk; acb.wx[1][1] *= sk;
                    if (stormHold) acb.wx[0][1] = atm.wxIntensity * sk;
                }
                acb.wx[1][3] = 1.f;   // (was stuck inside the comment above: the weather never drew in game - Fernando 2026-11-20 "only the sounds")
                acb.wxL[3] = -1.f;
                if (atm.wxLight && atm.wxStrike > 0 && (atm.wxMode < 0.5f || atm.wxMode > 2.5f)) {   // the strike time is Bedrock Forge's (wall clock): it plays the thunder
                    int64_t const wall = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
                    float const age = float(wall - atm.wxStrike) / 1000.f;
                    if (age >= 0.f && age < 1.5f) {
                        acb.wxL[0] = std::exp(-age * 5.f) + 0.6f * std::exp(-std::pow((age - 0.18f) / 0.05f, 2.f)) + 0.35f * std::exp(-std::pow((age - 0.42f) / 0.06f, 2.f));
                        acb.wxL[1] = atm.wxAz; acb.wxL[2] = atm.wxNear; acb.wxL[3] = age;
                    }
                }
            }
        }
        if (atm.cosmetics()) {   // you, and your path (sampled every 50 ms, kept for the trail's duration)
            struct TrPt { double x, y, z; int64_t at; };
            static std::deque<TrPt> path;
            int64_t const nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
            auto const* ev = rf::postfx::fxEvents();
            // (Fernando 2026-11-19: "the cape flashes when moving a lot or sprinting". Two causes: a frame with no fresh
            //  pose left pl unknown, so the cape / wings / halo skipped that frame - a blink; and the anchor hopped between
            //  this-frame's pose and the extrapolated BF pose (they differ by a few cm at sprint speed), yanking the cloth.
            //  Now the last good pose is held (carried on with its speed) for up to 0.4 s, and a switch of source eases
            //  over ~80 ms instead of jumping.)
            static double hx = 0, hy = 0, hz = 0, hyaw = 0, hvx = 0, hvy = 0, hvz = 0; static int64_t hAt = 0;
            static int lastSrc = -1; static double ox = 0, oy = 0, oz = 0, oyaw = 0; static int64_t lastOut = 0;
            bool fresh = false; int src = 0; double ax = 0, ay = 0, az = 0, ayaw = 0;
            if (ev && ev->version >= 2 && (ev->pflags & 1u) && nowMs - ev->pAtMs < 500) {
                // BF (v4) writes where the game draws you + how fast that moves; carry it over the time since it wrote, so
                // the wings / cape / halo sit on the body this frame, not on last frame's (shook when sprinting, jumping
                // and turning - Fernando 2026-11-17). Older BF: as written.
                ax = ev->px, ay = ev->py, az = ev->pz, ayaw = ev->pyaw; src = 1;
                if (auto const yp = rf::lyrics::you(); yp.valid && nowMs - yp.atMs <= 100) {   // best: this frame's own pose
                    // (2026-12-30: this is now the game's own blend of the last two ticks - LyricsCamera.cpp - so nothing
                    //  below second-guesses it: no carry-on by speed, no anchor rebuilt from the camera)
                    ax = yp.feet[0], ay = yp.feet[1], az = yp.feet[2], ayaw = yp.bodyYawDeg; src = 2;
                    acb.pl2[0] = yp.headYawDeg * 0.01745329f; acb.pl2[1] = yp.headPitchDeg * 0.01745329f; acb.pl2[2] = 1.f;
                } else if (ev->version >= 4 && ev->size >= sizeof(rf::postfx::BfFxEventsV1)) {
                    double const lead = std::clamp(double(nowMs - ev->pAtMs), 0.0, 40.0) / 1000.0;
                    ax += ev->pvx * lead, ay += ev->pvy * lead, az += ev->pvz * lead, ayaw += ev->pyawRate * lead;
                }
                if (ev->version >= 4 && ev->size >= sizeof(rf::postfx::BfFxEventsV1)) hvx = ev->pvx, hvy = ev->pvy, hvz = ev->pvz;
                // (Fernando 2026-11-24: "cosmetics still shake ... not tracking well") BF can only GUESS where between two
                // ticks the game draws you (it sees ticks a frame late), and every miss shook the cape / wings / halo against
                // the body. The camera the game draws this very frame is built from that exact blend: in first person it
                // sits at your eye, in third person on the line through your eye along the view. So: your eye = camera +
                // forward * d, with d (0 first person, ~4 behind, ~-4 in front) and a small fixed offset learned slowly from
                // BF's pose - BF's guess only nudges those, it no longer moves the anchor frame to frame.
                if (src != 2 && snap.valid && snap.eyeCam && nowMs - snap.atMs <= 40 && !(rf::cine::active())) {
                    static double cd = 0, cr[3] = {0, 0, 0}; static bool cInit = false;
                    double const ex = ax - snap.pos[0], ey = ay + 1.62 - snap.pos[1], ez = az - snap.pos[2];
                    double const dRaw = ex * snap.forward[0] + ey * snap.forward[1] + ez * snap.forward[2];
                    double const rx = ex - snap.forward[0] * dRaw, ry = ey - snap.forward[1] * dRaw, rz = ez - snap.forward[2] * dRaw;
                    double const sp = std::sqrt(hvx * hvx + hvy * hvy + hvz * hvz);
                    if (!cInit || std::fabs(dRaw - cd) > 1.5) { cd = std::fabs(dRaw) < 0.6 ? 0.0 : dRaw; cr[0] = cr[1] = cr[2] = 0; cInit = true; }
                    double const kd = sp < 0.05 ? 0.25 : 0.04;               // still: BF is exact, follow it; moving: barely
                    cd += ((std::fabs(dRaw) < 0.6 ? 0.0 : dRaw) - cd) * kd;
                    if (sp < 0.05) { cr[0] += (rx - cr[0]) * 0.1; cr[1] += (ry - cr[1]) * 0.1; cr[2] += (rz - cr[2]) * 0.1; }
                    double const rr = std::sqrt(rx * rx + ry * ry + rz * rz);
                    if (rr < 1.2 && std::fabs(cr[0]) + std::fabs(cr[1]) + std::fabs(cr[2]) < 0.8) {   // the camera is on you (not freelook / a cutscene)
                        ax = snap.pos[0] + snap.forward[0] * cd + cr[0];
                        ay = snap.pos[1] + snap.forward[1] * cd + cr[1] - 1.62;
                        az = snap.pos[2] + snap.forward[2] * cd + cr[2];
                        src = 3;
                    }
                }
                hx = ax, hy = ay, hz = az, hyaw = ayaw, hAt = nowMs; fresh = true;
            } else if (hAt && nowMs - hAt < 400) {   // a gap: hold the last pose, carried on with its speed
                double const g = double(nowMs - hAt) / 1000.0;
                ax = hx + hvx * g, ay = hy + hvy * g, az = hz + hvz * g, ayaw = hyaw; src = lastSrc;
            }
            if (src != 0) {
                static double px0 = 0, py0 = 0, pz0 = 0, pyaw0 = 0;
                if (lastSrc > 0 && src != lastSrc) { ox = px0 - ax; oy = py0 - ay; oz = pz0 - az; oyaw = std::remainder(pyaw0 - ayaw, 360.0); }
                double const dk = lastOut ? std::exp(-double(std::max<int64_t>(nowMs - lastOut, 0)) / 80.0) : 0.0;
                ox *= dk, oy *= dk, oz *= dk, oyaw *= dk;
                if (std::fabs(ox) + std::fabs(oy) + std::fabs(oz) > 3.0) ox = oy = oz = 0;   // a teleport: no easing
                ax += ox, ay += oy, az += oz, ayaw += oyaw;
                px0 = ax, py0 = ay, pz0 = az, pyaw0 = ayaw; lastSrc = src; lastOut = nowMs;
                acb.pl[0] = float(ax - snap.pos[0]); acb.pl[1] = float(ay - snap.pos[1]); acb.pl[2] = float(az - snap.pos[2]);
                acb.pl[3] = float(ayaw) * 0.01745329f;
            }
            if (fresh) {
                if (path.empty() || nowMs - path.front().at >= 50) {
                    if (!path.empty()) {   // a teleport is not a path
                        double const dx = ev->px - path.front().x, dz = ev->pz - path.front().z;
                        if (dx * dx + dz * dz > 64.0) path.clear();
                    }
                    path.push_front({ev->px, ev->py, ev->pz, nowMs});
                }
            }
            while (!path.empty() && (path.size() > 32 || float(nowMs - path.back().at) > atm.trDur * 1000.f + 100.f)) path.pop_back();
            int n = 0;
            for (auto const& p : path) {
                acb.trP[n][0] = float(p.x - snap.pos[0]); acb.trP[n][1] = float(p.y - snap.pos[1]); acb.trP[n][2] = float(p.z - snap.pos[2]);
                acb.trP[n][3] = float(nowMs - p.at) / 1000.f;
                if (++n == 32) break;
            }
            if (n > 1) {   // the bounding sphere of the path, so the shader skips the 32 segments far from it
                float lo[3]{1e9f, 1e9f, 1e9f}, hi[3]{-1e9f, -1e9f, -1e9f};
                for (int i = 0; i < n; ++i) for (int k = 0; k < 3; ++k) { lo[k] = std::min(lo[k], acb.trP[i][k]); hi[k] = std::max(hi[k], acb.trP[i][k]); }
                float r2 = 0.f;
                for (int k = 0; k < 3; ++k) { acb.trB[k] = 0.5f * (lo[k] + hi[k]); r2 += 0.25f * (hi[k] - lo[k]) * (hi[k] - lo[k]); }
                acb.trB[3] = std::sqrt(r2) + 1.0f + 0.4f * atm.trSize * (1.f + atm.trGlow);
            }
            auto lin = [](float v) { return v * v; };
            for (int k = 0; k < 3; ++k) { acb.cs[0][k] = lin(atm.trC[k]); acb.cs[2][k] = lin(atm.auC[k]); acb.cs[4][k] = lin(atm.haC[k]); }
            acb.cs[0][3] = atm.trail ? atm.trDur : 0.f;
            acb.cs[1][0] = atm.trSize; acb.cs[1][1] = atm.trGlow; acb.cs[1][2] = atm.trStyle; acb.cs[1][3] = float(n);
            acb.cs[2][3] = atm.aura ? atm.auSize : 0.f;
            acb.cs[3][0] = atm.auSpeed; acb.cs[3][1] = atm.auGlow; acb.cs[3][2] = atm.auStyle; acb.cs[3][3] = atm.auraFp ? 1.f : 0.f;
            acb.cs[4][3] = atm.halo ? atm.haSize : 0.f;
            acb.cs[5][0] = atm.haGlow; acb.cs[5][1] = atm.haHeight; acb.cs[5][2] = atm.haDesign; acb.cs[5][3] = atm.haloFp ? 1.f : 0.f;
        }
        if (atm.events()) {   // hit / jump events still young enough to show
            auto lin = [](float v) { return v * v; };
            for (int k = 0; k < 3; ++k) {
                acb.fx[0][k] = lin(atm.jcC[k]); acb.fx[2][k] = lin(atm.hsA[k]); acb.fx[3][k] = lin(atm.hsB[k]);
                acb.fx[4][k] = lin(atm.rpC[k]); acb.fx[6][k] = lin(atm.swC[k]);
            }
            acb.fx[0][3] = atm.jc ? atm.jcSize : 0.f; acb.fx[1][0] = atm.jcDur; acb.fx[1][1] = atm.jcGlow;
            acb.fx[1][2] = atm.hs ? atm.hsSize : 0.f; acb.fx[1][3] = atm.hsDur; acb.fx[2][3] = atm.hsGlow;
            acb.fx[3][3] = atm.rp ? std::max(atm.rpGlow, 0.01f) : 0.f; acb.fx[4][3] = atm.rpDur;
            acb.fx[5][0] = atm.rpRing ? 1.f : 0.f; acb.fx[5][1] = atm.rpCrits ? 1.f : 0.f; acb.fx[5][2] = atm.sw ? atm.swSize : 0.f; acb.fx[5][3] = atm.swGlow;
            int n = 0;
            if (auto const* ev = rf::postfx::fxEvents()) {
                int64_t const nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
                float const maxAge = std::max({atm.jcDur, atm.hsDur, atm.rpDur, atm.paDur, 0.9f});
                for (uint32_t i = 0; i < 32 && n < 16; ++i) {
                    auto const& e = ev->e[(ev->frame + 31u - i) % 32u];   // newest first
                    if (e.atMs <= 0 || e.kind == 0) continue;
                    float const age = float(nowMs - e.atMs) / 1000.0f;
                    if (age < 0.f || age > maxAge) continue;
                    float const dx = float(double(e.x) - snap.pos[0]), dy = float(double(e.y) - snap.pos[1]), dz = float(double(e.z) - snap.pos[2]);
                    if (dx * dx + dy * dy + dz * dz > 80.0f * 80.0f) continue;
                    acb.evP[n][0] = dx; acb.evP[n][1] = dy; acb.evP[n][2] = dz; acb.evP[n][3] = age;
                    acb.evK[n][0] = float(e.kind); acb.evK[n][1] = e.a; acb.evK[n][2] = float((e.atMs * 2654435761ull) % 1000ull) / 1000.0f;
                    ++n;
                }
            }
            acb.fx[6][3] = float(n);
            if (atm.hs) {   // new hits become puddles; live puddles go to the shader
                int64_t const nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
                if (auto const* ev = rf::postfx::fxEvents()) {
                    for (uint32_t i = 0; i < 32; ++i) {
                        auto const& e = ev->e[i];
                        if (e.atMs <= 0 || (e.kind != 2 && e.kind != 3) || nowMs - e.atMs > 1500) continue;
                        bool seen = false;
                        for (int k = 0; k < 48; ++k) if (gInkSeen[k] == e.atMs) { seen = true; break; }
                        if (seen) continue;
                        gInkSeen[gInkSeenN++ % 48] = e.atMs;
                        // at most one splash a second (Fernando 2026-11-20: butterfly clicking made ~12 a second - massive lag)
                        static int64_t lastInkAt = 0;
                        if (e.atMs - lastInkAt < 1000) continue;
                        lastInkAt = e.atMs;
                        InkPuddle& p = gInk[gInkNext++ % 24];
                        p.x = e.x; p.y = e.y; p.z = e.z; p.at = e.atMs;
                        p.seed = float((uint64_t(e.atMs) * 2654435761ull) % 1000ull) / 1000.0f;
                        {   // the way the ink is thrown: from you to the one you hit (Purxiy: a long splatter running away from you)
                            double hx = e.x - ev->px, hz = e.z - ev->pz, hl = std::sqrt(hx * hx + hz * hz);
                            if (hl > 1e-3) { p.dx = float(hx / hl); p.dz = float(hz / hl); }
                            else { float const a = p.seed * 6.2831853f; p.dx = std::cos(a); p.dz = std::sin(a); }
                        }
                    }
                }
                float const life = std::max(atm.hsDur, 8.0f);
                int m = 0;
                for (auto const& p : gInk) {
                    if (p.at <= 0) continue;
                    float const age = float(nowMs - p.at) / 1000.0f;
                    if (age < 0.f || age > life) continue;
                    acb.ink[m][0] = float(p.x - snap.pos[0]); acb.ink[m][1] = float(p.y - snap.pos[1]); acb.ink[m][2] = float(p.z - snap.pos[2]);
                    acb.ink[m][3] = age + std::floor(p.seed * 1000.f) * 100.f;   // age + seed packed (age < 100 s)
                    acb.inkD[m][0] = p.dx; acb.inkD[m][1] = p.dz;
                    ++m;
                }
                acb.inkInfo[0] = float(m); acb.inkInfo[1] = life; acb.inkInfo[2] = atm.hsMode;
            }
            if (atm.pa) {
                for (int k = 0; k < 3; ++k) acb.pa[0][k] = lin(atm.paC[k]);
                acb.pa[0][3] = std::max(atm.paDur, 0.05f); acb.pa[1][0] = atm.paGlow; acb.pa[1][1] = atm.paBreak ? 1.f : 0.f;
            }
        }
        if (atm.amb) {
            auto lin = [](float v) { return v * v; };
            for (int k = 0; k < 3; ++k) { acb.amb[0][k] = lin(atm.aA[k]); acb.amb[1][k] = lin(atm.aB[k]); }
            acb.amb[0][3] = atm.aAmount; acb.amb[1][3] = atm.aSize;
            acb.amb[2][0] = atm.aGlow; acb.amb[2][1] = atm.aSpeed; acb.amb[2][2] = atm.aTwinkle; acb.amb[2][3] = atm.aRange;
            acb.amb[3][0] = atm.aStyle; acb.amb[3][1] = atm.aDof; acb.amb[3][2] = atm.aReact; acb.amb[3][3] = atm.aDaylight;
        }
        if (auto const* ba = rf::postfx::blurActors()) {
            int n = 0;
            for (uint32_t i = 0; i < ba->count && i < 32 && n < 24; ++i) {
                auto const& e = ba->a[i];
                float const dx = float(double(e.x) - snap.pos[0]), dy = float(double(e.y) - snap.pos[1]), dz = float(double(e.z) - snap.pos[2]);
                if (dx * dx + dz * dz < (e.r + 0.35f) * (e.r + 0.35f) && dy < 0.3f && dy + e.h > -0.3f) continue;   // the camera is in it: you, first person
                if (dx * dx + dy * dy + dz * dz > 70.0f * 70.0f) continue;
                acb.pos[n][0] = dx; acb.pos[n][1] = dy; acb.pos[n][2] = dz; acb.pos[n][3] = e.r; acb.dim[n][0] = e.h;
                acb.dim[n][1] = e.pad[0]; acb.dim[n][2] = e.pad[1]; acb.dim[n][3] = e.pad[2];   // [Cute World] head yaw, yaw known, real height (+1000 player)
                ++n;
            }
            acb.info[0] = float(n);
        }
        {   // [Purxiy] wings / cape / block outline (shaders/worldfx_atmos.hlsl: bo0..2, wg0..1, cp0..2)
            auto lin = [](float v) { return v * v; };
            int64_t const nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
            auto const* ev = rf::postfx::fxEvents();
            static int64_t gWingsOnAt = 0; static bool gWingsWas = false;   // when the wings came on: they unfold
            if (atm.wg && !gWingsWas) gWingsOnAt = nowMs;
            gWingsWas = atm.wg;
            if (atm.wg) {
                for (int k = 0; k < 3; ++k) acb.wg[0][k] = lin(atm.wgC[k]);
                acb.wg[0][3] = std::max(atm.wgSize, 0.05f);
                acb.wg[1][0] = atm.wgDesign; acb.wg[1][1] = atm.wgGlow; acb.wg[1][2] = atm.wgFlap; acb.wg[1][3] = (atm.wgFp ? 1.f : -1.f) * (1.f + std::min(float(nowMs - gWingsOnAt) / 1000.f, 60.f));   // sign: first person, size: 1 + s since on (the unfold)
            }
            if (atm.cp) {   // the cape flows back with your speed (from your positions, smoothed)
                static double lx = 0, lz = 0; static int64_t lt = 0; static float spd = 0;
                if (ev && ev->version >= 4 && ev->size >= sizeof(rf::postfx::BfFxEventsV1) && (ev->pflags & 1u)) {   // v4: the speed itself
                    float const v = std::sqrt(ev->pvx * ev->pvx + ev->pvz * ev->pvz);
                    if (v < 40.f) spd += (std::min(v / 5.6f, 1.6f) - spd) * 0.12f;
                } else if (ev && ev->version >= 2 && (ev->pflags & 1u)) {
                    if (lt && nowMs > lt) {
                        double const dx = ev->px - lx, dz = ev->pz - lz;
                        float const v = float(std::sqrt(dx * dx + dz * dz) * 1000.0 / double(nowMs - lt));
                        if (v < 40.f) spd += (std::min(v / 5.6f, 1.6f) - spd) * 0.12f;
                    }
                    lx = ev->px; lz = ev->pz; lt = nowMs;
                }
                for (int k = 0; k < 3; ++k) { acb.cp[0][k] = lin(atm.cpC[k]); acb.cp[1][k] = lin(atm.cpC2[k]); }
                acb.cp[0][3] = std::max(atm.cpGlow, 0.01f); acb.cp[1][3] = atm.cpDesign;
                acb.cp[2][0] = atm.cpSway; acb.cp[2][1] = spd; acb.cp[2][2] = ev && (ev->pflags & 2u) ? 0.f : 1.f;
                {   // how fast your body turns (from the anchor yaw, frame to frame, eased): the cape lifts out as you turn
                    static float lastYaw = 0.f, turn = 0.f; static int64_t lt2 = 0;
                    float const yaw = acb.pl[3];
                    if (lt2 && nowMs > lt2) {
                        float dyw = std::fmod(yaw - lastYaw + 9.42477796f, 6.28318531f) - 3.14159265f;
                        float const rate = std::fabs(dyw) * 1000.f / float(nowMs - lt2);   // rad / s
                        turn += (std::min(rate / 6.0f, 1.f) - turn) * (rate / 6.0f > turn ? 0.35f : 0.06f);   // quick up, slow settle
                    }
                    lastYaw = yaw; lt2 = nowMs;
                    acb.cp[2][3] = turn;
                }
            }
            static int64_t cyOnAt = 0; static bool cyWas = false;   // when Cyberspace came on: the sweep-in wavefront
            if (atm.cy && !cyWas) cyOnAt = nowMs;
            cyWas = atm.cy;
            // the TV start-up (1.5 s) is drawn on the finished frame by the post pass when it is there (hand + HUD go
            // dark with the world); this pass then leaves it out (flag 256)
            gCyTvAtPresent = false;
            if (atm.cy && nowMs - cyOnAt < 1500 && rf::postfx::tvReady()) {
                float const col[3] = {lin(atm.cyC[0]), lin(atm.cyC[1]), lin(atm.cyC[2])};
                rf::postfx::noteTv(float(nowMs - cyOnAt) / 1000.f, col);
                gCyTvAtPresent = true;
            }
            if (atm.cy) {
                for (int k = 0; k < 3; ++k) acb.cy[0][k] = lin(atm.cyC[k]);
                acb.cy[0][3] = std::max(atm.cyReality, 0.01f);
                acb.cy[1][0] = atm.cyGlow; acb.cy[1][1] = atm.cyCircuits; acb.cy[1][2] = atm.cyScan; acb.cy[1][3] = (atm.cySky ? 1.f : -1.f) * (1.f + std::min(float(nowMs - cyOnAt) / 1000.f, 60.f));   // sign: data sky, size: 1 + s since on
            }
            if (atm.cu) {
                for (int k = 0; k < 3; ++k) acb.cu[0][k] = lin(atm.cuC[k]);
                acb.cu[0][3] = atm.cuSoft; acb.cu[1][0] = atm.cuHearts; acb.cu[1][1] = atm.cuSparkle; acb.cu[1][2] = atm.cuPastel; acb.cu[1][3] = atm.cuEyes ? 2.f : 1.f;   // 2: anime eyes on faces
            }
            if (atm.bo && ev && ev->version >= 3 && ev->size >= offsetof(rf::postfx::BfFxEventsV1, pvx) && !rf::pano::capturing()) {   // (not baked into the title-screen capture)
                static double gx = 0, gy = 0, gz = 0; static float fade = 0; static int64_t lt = 0; static bool have = false;
                float const dt = lt ? std::clamp(float(nowMs - lt) / 1000.f, 0.f, 0.1f) : 0.f; lt = nowMs;
                bool const on = ev->bface != 255u && nowMs - ev->bAtMs < 500;
                if (on) {
                    double const tx = ev->bx, ty = ev->by, tz = ev->bz;
                    double const far2 = (tx - gx) * (tx - gx) + (ty - gy) * (ty - gy) + (tz - gz) * (tz - gz);
                    if (!have || !atm.boGlide || far2 > 36.0) { gx = tx; gy = ty; gz = tz; }
                    else { double const k = 1.0 - std::exp(-double(dt) * 22.0); gx += (tx - gx) * k; gy += (ty - gy) * k; gz += (tz - gz) * k; }
                    have = true;
                }
                fade = std::clamp(fade + (on ? 1.f : -1.f) * dt * 8.f, 0.f, 1.f);
                for (int k = 0; k < 3; ++k) acb.bo[0][k] = lin(atm.boC[k]);
                acb.bo[0][3] = have ? atm.boW * fade : 0.f;
                acb.bo[1][0] = float(gx - snap.pos[0]); acb.bo[1][1] = float(gy - snap.pos[1]); acb.bo[1][2] = float(gz - snap.pos[2]);
                acb.bo[1][3] = atm.boGlow;
                acb.bo[2][0] = atm.boFill * fade; acb.bo[2][1] = atm.boStyle; acb.bo[2][2] = atm.boFace && on ? float(ev->bface) : -1.f;
            }
        }
        return uploadRing(dev.Get(), &acb, sizeof acb);
    };
    bool sceneDirty = !blurOnly || matchDraw || !colourNeed;   // the World FX look drew over the scene copy's source (or no copy was made): take it again before reading it
    auto recopyScene = [&] {
        wfxBarrier(list, sb, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
        wfxBarrier(list, rt, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        dst.pResource = sb, dst.PlacedFootprint = fpC, src.pResource = rt, src.SubresourceIndex = 0;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        wfxBarrier(list, rt, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        wfxBarrier(list, sb, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        sceneDirty = false;
    };
    // ---- Haze + Mist (shaders/worldfx_atmos.hlsl): over the world as the pass left it, before the blur streaks it
    if (atmosNeed) {
        if (sceneDirty && ap && fullDraw) recopyScene();   // (only the full pass reads the frame here)
        D3D12_GPU_VIRTUAL_ADDRESS const va = uploadActors();
        if (va) {
            float a[44]{};
            std::memcpy(a, c, 12 * sizeof(float));                  // c0..c2: the camera (c2.w = time)
            static uint32_t aseed = 0;
            auto lin = [](float v) { return v * v; };               // the shader works in gamma-2 light
            a[12] = (c[15] > 0.5f ? 1.f : 0.f) + (atm.haze ? 2.f : 0.f) + (atm.mist ? 4.f : 0.f) + (atm.hazeSpare ? 8.f : 0.f) + (atm.mistSpare ? 16.f : 0.f) + (softSplit ? 32.f : 0.f) + (wetLite == 1 ? 64.f : 0.f) + (wetLite == 2 ? 128.f : 0.f) + (gCyTvAtPresent ? 256.f : 0.f);
            a[13] = float(snap.pos[1]) - 1.62f;                     // the ground: your feet
            a[14] = gQuality.load(); a[15] = float(++aseed & 1023u);
            a[16] = c[16]; a[17] = c[17]; a[18] = c[18]; a[19] = c[19];
            for (int k = 0; k < 3; ++k) a[20 + k] = float(std::fmod(snap.pos[k], 4096.0));   // (wrapped: the noise needs small numbers)
            a[23] = atm.tod;
            for (int k = 0; k < 3; ++k) { a[24 + k] = lin(atm.hA[k]); a[28 + k] = lin(atm.hB[k]); a[36 + k] = lin(atm.mC[k]); }
            a[27] = atm.haze ? atm.hStrength : 0.f; a[31] = atm.hHeight;
            a[32] = atm.hClear; a[33] = atm.hDrift; a[34] = atm.hGlow;
            a[35] = 0.f;                                            // (which half the one-draw storm draws: set at its draws)
            a[39] = atm.mist ? atm.mDensity : 0.f;
            a[40] = atm.mHeight; a[41] = atm.mClear; a[42] = atm.mDrift; a[43] = atm.mRays;
            list->SetGraphicsRootConstantBufferView(4, va);
            calls.setConsts(list, 0, 44, a, 0);
            if (ap && fullDraw) {
                if (atm.wx && atm.wxMode > 2.5f) gStormPassUp = true;
                calls.setPso(list, ap);
                calls.draw(list, 3, 1, 0, 0);
                sceneDirty = true;
            }
            if (softSplit && !(devBits & 16)) {   // the particles, over the frame as it is now
                // (performance audit 2026-12-29: rain / snow / the storm's rain are a veil - the blend lays it over the frame
                //  by itself, the overlay's own copy of the frame only matters for the lights that ADD (Ambience, embers).
                //  Without those the second 4K frame copy is skipped.)
                bool const softAdds = (atm.amb && atm.aAmount > 0.f) || (atm.wx && atm.wxMode > 1.5f && atm.wxMode < 2.5f);
                if (sceneDirty && softAdds) recopyScene();   // the full pass just rewrote it: the overlay adds to what is there
                // one shader run per 2x2 pixels at 4K, per 2x1 at 1440p, every pixel below (there the pass is cheap and
                // the glows are only a few pixels wide); a step coarser while the adaptive quality is giving ground
                int rate = gUi.softRate;
                if (rate < 0) {
                    rate = rd.Height >= 1800 ? 2 : rd.Height >= 1300 ? 1 : 0;
                    if (gQuality.load() < 0.5f) rate = std::min(rate + 1, 2);
                }
                ComPtr<ID3D12GraphicsCommandList5> s5;
                if (rate > 0) {
                    static int vrs = -1;
                    if (vrs < 0) {
                        D3D12_FEATURE_DATA_D3D12_OPTIONS6 o6{};
                        vrs = SUCCEEDED(dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS6, &o6, sizeof o6)) && o6.VariableShadingRateTier != D3D12_VARIABLE_SHADING_RATE_TIER_NOT_SUPPORTED ? 1 : 0;
                    }
                    if (vrs != 1 || FAILED(list->QueryInterface(IID_PPV_ARGS(&s5)))) s5.Reset();
                }
                if (s5) s5->RSSetShadingRate(rate == 1 ? D3D12_SHADING_RATE_2X1 : D3D12_SHADING_RATE_2X2, nullptr);
                if (oneDraw) {
                    if (atm.wx && atm.wxMode > 2.5f) gStormPassUp = true;
                    // first the half-size picture of the frame (the game's colour target, sampled into our own target) ...
                    UINT const inc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
                    UINT const slot = depthSlot++ % 14u;            // (slots 0..13: the game's target; 15: our picture)
                    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
                    sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                    sv.Format = bgra ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM; sv.Texture2D.MipLevels = 1;
                    auto ch = depthHeap->GetCPUDescriptorHandleForHeapStart(); ch.ptr += size_t(slot) * inc;
                    dev->CreateShaderResourceView(rt, &sv, ch);
                    static ID3D12Resource* lowViewOf = nullptr;
                    if (lowViewOf != lowTex.Get()) {
                        lowViewOf = lowTex.Get();
                        D3D12_SHADER_RESOURCE_VIEW_DESC lv = sv; lv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                        auto lh = depthHeap->GetCPUDescriptorHandleForHeapStart(); lh.ptr += size_t(15) * inc;
                        dev->CreateShaderResourceView(lowTex.Get(), &lv, lh);
                    }
                    UINT64 const heapGpu = depthHeap->GetGPUDescriptorHandleForHeapStart().ptr;
                    rf::dred::crumb(list, "one-draw storm: half-size picture: colour fmt / w<<32|h / low w<<32|h", UINT64(rd.Format), (rd.Width << 32) | rd.Height, (UINT64(lowW) << 32) | lowH);
                    wfxBarrier(list, rt, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                    wfxBarrier(list, lowTex.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
                    calls.setRts(list, lowRtvHeap->GetCPUDescriptorHandleForHeapStart().ptr, 0);
                    D3D12_VIEWPORT lvp{0.0f, 0.0f, float(lowW), float(lowH), 0.0f, 1.0f};
                    list->RSSetViewports(1, &lvp);
                    if (s5) s5->RSSetShadingRate(D3D12_SHADING_RATE_1X1, nullptr);
                    calls.setTable(list, 5, heapGpu + UINT64(slot) * inc);
                    calls.setPso(list, lowPso);
                    calls.draw(list, 3, 1, 0, 0);
                    wfxBarrier(list, lowTex.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                    wfxBarrier(list, rt, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
                    calls.setRts(list, rt0, dsv);                   // the game's targets again
                    // ... then the storm's light + its rain over the frame: the sky's pixels, then the world's
                    if (s5) s5->RSSetShadingRate(rate == 1 ? D3D12_SHADING_RATE_2X1 : D3D12_SHADING_RATE_2X2, nullptr);
                    calls.setTable(list, 5, heapGpu + UINT64(15) * inc);
                    D3D12_VIEWPORT vp{0.0f, 0.0f, float(rd.Width), float(rd.Height), 1.0f, 1.0f};   // every pixel at depth 1: the sky's depth
                    list->RSSetViewports(1, &vp);
                    a[35] = 2.f; calls.setConsts(list, 0, 44, a, 0);
                    calls.setPso(list, oneSky);
                    calls.draw(list, 3, 1, 0, 0);
                    a[35] = 3.f; calls.setConsts(list, 0, 44, a, 0);
                    calls.setPso(list, oneTer);
                    calls.draw(list, 3, 1, 0, 0);
                    vp.MinDepth = 0.0f;
                    list->RSSetViewports(1, &vp);
                    a[35] = 0.f; calls.setConsts(list, 0, 44, a, 0);
                } else {
                    calls.setPso(list, softPso);
                    calls.draw(list, 3, 1, 0, 0);
                }
                if (s5) s5->RSSetShadingRate(D3D12_SHADING_RATE_1X1, nullptr);
                sceneDirty = true;
            }
        }
    }
    // ---- camera motion blur, part 2 (shaders/worldfx_blur.hlsl): the world as the pass left it, streaked along each
    //      pixel's own path over a shutter time. Here, not at Present: there is depth (walking and strafing blur too, near
    //      more than far) and the hand + HUD are not drawn yet, so they stay sharp. Costs nothing while the camera is still.
    if (blurNeed) {
        if (sceneDirty) recopyScene();   // the pass / the haze just drew over the scene: take it again (with nothing drawn the first copy is the scene)
        float b[44]{};
        std::memcpy(b, c, 12 * sizeof(float));                      // c0..c2: the camera, as the pass used it
        static uint32_t seed = 0;
        b[11] = float(++seed & 1023u);
        b[12] = blurFrac; b[13] = float(rd.Width) * 0.03f; b[14] = blurDead; b[15] = (c[15] > 0.5f ? 1.0f : 0.0f) + (look.blurTest == 3 ? 4.0f : 0.0f);
        b[16] = c[16]; b[17] = c[17]; b[18] = c[18]; b[19] = c[19];
        for (int a = 0; a < 3; ++a) { b[20 + a] = pa.f[a]; b[24 + a] = pa.r[a]; b[28 + a] = pa.u[a]; }
        b[23] = bT[0]; b[27] = bT[1]; b[31] = bT[2];
        D3D12_GPU_VIRTUAL_ADDRESS const acbVa = uploadActors();
        if (!acbVa) blurNeed = false;
        else list->SetGraphicsRootConstantBufferView(4, acbVa);
        if (blurNeed) {
        calls.setConsts(list, 0, 44, b, 0);
        calls.setPso(list, bp);
        calls.draw(list, 3, 1, 0, 0);
        }
    }
    {   // ---- Smooth motion blur: blend the last frame's picture over this one, then keep this one for the next
        static ComPtr<ID3D12Resource> histBuf;
        static UINT64                 histSize = 0;
        static UINT                   histW = 0, histH = 0, histPitch = 0;
        static bool                   histInSrv = false, histValid = false;
        static uint64_t               histFrame = ~0ull;
        static float                  histF[3]{}; static double histP[3]{};
        if (!blendNeed) histValid = false;
        else if (histFrame != frameNo) {                                      // once per displayed frame
            ID3D12PipelineState* fp = derived(dev.Get(), g, 22);
            bool ok;
            {
                std::lock_guard l(gWfxMutex);
                ID3D12Resource* const before = histBuf.Get();
                ok = wfxBuffer(dev.Get(), histBuf, histSize, rTot);
                if (histBuf.Get() != before) { histInSrv = false; histValid = false; }
            }
            float const dF = snap.forward[0] * histF[0] + snap.forward[1] * histF[1] + snap.forward[2] * histF[2];
            double const dP = std::hypot(snap.pos[0] - histP[0], std::hypot(snap.pos[1] - histP[1], snap.pos[2] - histP[2]));
            bool const cut = dF < 0.5f || dP > 4.0;                            // a teleport / respawn / snap: no trail across it
            bool const sameSize = histW == UINT(rd.Width) && histH == rd.Height;
            if (ok && fp && histValid && histInSrv && sameSize && !cut && frameNo - histFrame <= 2) {
                float f[44]{};
                f[12] = blendA; f[13] = blendA; f[15] = bgra ? 1.0f : 0.0f;   // the same share for sky and world
                f[16] = float(rd.Width); f[17] = float(rd.Height); f[18] = float(histPitch); f[19] = float(df.Footprint.RowPitch);
                f[20] = float(histW); f[21] = float(histH);
                calls.setConsts(list, 0, 44, f, 0);
                list->SetGraphicsRootShaderResourceView(1, histBuf->GetGPUVirtualAddress());
                list->SetGraphicsRootShaderResourceView(2, db->GetGPUVirtualAddress());
                calls.setPso(list, fp);
                calls.draw(list, 3, 1, 0, 0);
            }
            if (ok) {   // keep what is on screen now (after the blend: the trail decays exponentially)
                if (histInSrv) wfxBarrier(list, histBuf.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
                wfxBarrier(list, rt, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
                dst.pResource = histBuf.Get(), dst.PlacedFootprint = fpC, src.pResource = rt, src.SubresourceIndex = 0;
                list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
                wfxBarrier(list, rt, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
                wfxBarrier(list, histBuf.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                histInSrv = true; histValid = true; histFrame = frameNo;
                histW = UINT(rd.Width), histH = rd.Height, histPitch = fpC.Footprint.RowPitch;
                for (int k = 0; k < 3; ++k) histF[k] = snap.forward[k], histP[k] = snap.pos[k];
            }
        }
    }
    {   // ---- [Sky] crossfade: keep the frame before a switch, then let it dissolve into the new sky
        static ComPtr<ID3D12Resource> fadeBuf;
        static UINT64                 fadeSize = 0;
        static UINT                   fadeW = 0, fadeH = 0, fadePitch = 0;
        static bool                   fadeBgra = false, fadeInSrv = false;
        static float                  fadeF[3]{}, fadeP[3]{};
        int const fs = gFadeStage.load();
        if (fs == 1) {
            bool ok;
            {
                std::lock_guard l(gWfxMutex);
                ID3D12Resource* const before = fadeBuf.Get();
                ok = wfxBuffer(dev.Get(), fadeBuf, fadeSize, rTot);   // (made in COPY_DEST)
                if (fadeBuf.Get() != before) fadeInSrv = false;       // a new buffer starts in COPY_DEST: no barrier from SRV
            }
            if (ok) {
                rf::dred::crumb(list, "sky fade: keep a frame: buffer was SRV / w<<32|h / bytes", fadeInSrv, (rd.Width << 32) | rd.Height, rTot);
                if (fadeInSrv) wfxBarrier(list, fadeBuf.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
                wfxBarrier(list, rt, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
                dst.pResource = fadeBuf.Get(), dst.PlacedFootprint = fpC, src.pResource = rt, src.SubresourceIndex = 0;
                list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
                wfxBarrier(list, rt, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
                wfxBarrier(list, fadeBuf.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                fadeInSrv = true;
                fadeW = UINT(rd.Width), fadeH = rd.Height, fadePitch = fpC.Footprint.RowPitch, fadeBgra = bgra;
                for (int k = 0; k < 3; ++k) fadeF[k] = snap.forward[k], fadeP[k] = float(snap.pos[k]);
                gFadeStage = 2;
            }
        } else if (fs == 3 && fadeBuf && fadeInSrv && fadeW > 0 && fadeH > 0) {   // (the world may draw at another size now: the shader scales)
            ID3D12PipelineState* fp = derived(dev.Get(), g, 22);
            {
                static int64_t lastNote = 0;
                if (steadyMs() - lastNote > 2000) { lastNote = steadyMs(); ll_shim::info(std::string("[RF] sky fade: drawing (pipeline ") + (fp ? "ready" : "not built yet") + ")"); }
            }
            if (fp) {
                rf::dred::crumb(list, "sky fade: draw: kept w<<32|h / now w<<32|h", (UINT64(fadeW) << 32) | fadeH, (rd.Width << 32) | rd.Height);
                float const t  = std::clamp(float(steadyMs() - gFadeAt.load()) / kFadeMs, 0.0f, 1.0f);
                float const a  = 1.0f - t * t * (3.0f - 2.0f * t);
                float const dF = snap.forward[0] * fadeF[0] + snap.forward[1] * fadeF[1] + snap.forward[2] * fadeF[2];
                float const dP = std::hypot(float(snap.pos[0]) - fadeP[0], std::hypot(float(snap.pos[1]) - fadeP[1], float(snap.pos[2]) - fadeP[2]));
                float const still = std::clamp((dF - 0.9990f) / 0.0008f, 0.0f, 1.0f) * std::clamp(1.0f - dP / 0.5f, 0.0f, 1.0f);
                float f[44]{};
                f[12] = a; f[13] = 0.7f * a * still; f[15] = fadeBgra ? 1.0f : 0.0f;
                f[16] = float(rd.Width); f[17] = float(rd.Height); f[18] = float(fadePitch); f[19] = float(df.Footprint.RowPitch);
                f[20] = float(fadeW); f[21] = float(fadeH);   // the kept frame's own size
                calls.setConsts(list, 0, 44, f, 0);
                list->SetGraphicsRootShaderResourceView(1, fadeBuf->GetGPUVirtualAddress());
                list->SetGraphicsRootShaderResourceView(2, db->GetGPUVirtualAddress());
                calls.setPso(list, fp);
                calls.draw(list, 3, 1, 0, 0);
            }
        } else if (fs == 3) (void)derived(dev.Get(), g, 22);   // (warm-up)
        if (fs == 0) (void)derived(dev.Get(), g, 22);           // keep the fade pipeline ready for the first switch
    }
    if (timed) wfxperf::end(list, tsFrame);
    panoGrab();   // [Main Menu] after the clouds, sky and world looks: the panorama is the world as you see it
    statesBack();
    calls.restoreRoot(list);
    calls.setPso(list, st.pso);
    if (st.haveTopo) calls.setTopo(list, st.topo);
    ++gPassesThisFrame;
    long const n = ++gWfxFrames;
    if ((n & 63) == 1) wfxStatus("drawing (" + std::to_string(n) + " frames, " + std::to_string(rd.Width) + "x" + std::to_string(rd.Height) +
                                 ", quality " + std::to_string(int(gQuality.load() * 100.0f)) + "%)");
    return true;
}

WorldFxLook& worldFxLook() { return gLook; }
std::string  worldFxStatus() { std::lock_guard l(gWfxMutex); return gWfxStatus; }
void loadWorldFxSettings(std::filesystem::path const& configDir) {
    gWfxConfig = configDir / "WorldFx.txt";
    gAtmosFile = configDir / "Atmos.txt";
    wfxperf::logDir = configDir.parent_path() / "logs" / "worldfx";
    std::ifstream in(gWfxConfig);
    std::string   k;
    float         v;
    while (in >> k >> v) {
        if (k == "cloudsea") { int const ws = rf::lab::vvTest() ? 0 : int(v); gWorldSky = ws; rf::worldfx::setTargetsWanted(ws != 0); }   // [Lab] VV test: no World FX sky
        else if (k == "shadows") gLook.shadows = v != 0;
        else if (k == "shadow") gLook.shadow = std::clamp(v, 0.f, 1.f);
        else if (k == "ao") gLook.ao = std::clamp(v, 0.f, 1.f);
        else if (k == "rim") gLook.rim = std::clamp(v, 0.f, 2.f);
        else if (k == "deck") gDeckOffset = std::clamp(v, -80.f, 80.f);
        else if (k == "rays") gLook.rays = std::clamp(v, 0.f, 3.f);
        else if (k == "clouds") gLook.clouds = std::clamp(v, 0.f, 1.f);
        else if (k == "ink") gLook.ink = std::clamp(v, 0.f, 1.f);
        else if (k == "glass") gLook.glass = std::clamp(v, 0.f, 1.5f);
        else if (k == "air") gLook.air = std::clamp(v, 0.f, 1.5f);
        else if (k == "vitals") gLook.vitals = v != 0;
        else if (k == "skyrate") gLook.skyRate = std::clamp(v, 0.f, 2.f);
        else if (k == "beds") gLook.beds = v != 0;
        else if (k == "kills") gLook.kills = v != 0;
        else if (k == "bedstyle") gLook.bedStyle = std::clamp(int(v), 0, 1);
        else if (k == "deathscene") gLook.deathScene = std::clamp(int(v), -1, kDeathScenes - 1);
        else if (k == "killsfx") gLook.killSfx = std::clamp(float(v), 0.0f, 1.0f);
        else if (k == "living") gLook.living = v != 0;
        else if (k == "teams") gLook.teams = std::clamp(v, 0.f, 2.f);
        else if (k == "shards") gLook.shards = std::clamp(v, 0.f, 1.f);
        else if (k == "waves") gLook.waves = std::clamp(v, 0.f, 2.f);
        else if (k == "trails") gLook.trails = std::clamp(v, 0.f, 1.f);
        else if (k == "blurmove") gLook.blurMove = std::clamp(v, 0.f, 1.5f);
        else if (k == "blurstyle") gLook.blurStyle = std::clamp(int(v), 0, 1);
    }
}
// One switch for the whole look: the Renderer Foundation side (sky, void, light, rim: the glass strength) and Bedrock
// Forge's block shaders (its config/shaderpack.txt names the pack: BF picks the change up while the game runs; the
// blocks follow when a world is next joined). Returns false if that pack is not installed (the RF side still switches).
// Bedrock Forge says which block shader the game really loaded (it takes new ones only when a world loads); the sky
// follows that, so the two never show different atmospheres (seen in game: Ctrl+F6 switched the sky at once and the
// blocks kept the other look - both at once).
using LoadedAtmos_t = int (*)();
LoadedAtmos_t bfLoadedAtmos() {
    static LoadedAtmos_t f = nullptr;
    static int64_t       tried = -100000;
    if (!f && steadyMs() - tried > 4000) {
        tried = steadyMs();
        if (HMODULE m = GetModuleHandleW(L"BedrockForgeCore.dll")) f = reinterpret_cast<LoadedAtmos_t>(reinterpret_cast<void*>(GetProcAddress(m, "BF_LoadedAtmosphere")));
    }
    return f;
}
std::atomic<int64_t> gAtmosNoteAt{-100000};
std::atomic<int>     gAtmosWanted{-1};                        // Ctrl+F6 asked for this one (-1: none pending)
std::atomic<int>     gAtmosNoteWhich{0}, gAtmosNoteKind{0};   // kind 0: switched now, 1: queued for the next world, 2: pack missing
void followLoadedAtmosphere() {
    static int64_t at = 0;
    int64_t const  now = steadyMs();
    if (now - at < 250) return;
    at = now;
    auto f = bfLoadedAtmos();
    if (!f) return;
    int const a = f();
    if (a != 0 && a != 1) return;
    bool const novak = gLook.glass > 0.0f;
    if (novak == (a == 1)) return;
    gLook.glass = a == 1 ? 1.0f : 0.0f;
    saveWorldFxSettings();
    if (gAtmosWanted.load() == a) gAtmosWanted = -1;
    gAtmosNoteWhich = a, gAtmosNoteKind = 0, gAtmosNoteAt = now;
}
bool setAtmosphere(int which) {
    if (!bfLoadedAtmos()) gLook.glass = which == 1 ? (gLook.glass > 0.0f ? gLook.glass : 1.0f) : 0.0f;   // no Bedrock Forge: the sky alone
    saveWorldFxSettings();
    if (gWfxConfig.empty()) return false;
    std::error_code ec;
    auto const bf   = gWfxConfig.parent_path().parent_path().parent_path() / "BedrockForgeCore";
    char const* name = which == 1 ? "NovakGlass" : "CloudSea";
    if (!std::filesystem::is_directory(bf / "shaderpacks" / name, ec)) return false;
    {   // remember the block pack you had before an atmosphere took over, so Living Skies / Vanilla can put it back
        std::string cur;
        if (std::ifstream in{bf / "config" / "shaderpack.txt"}; in) std::getline(in, cur);
        while (!cur.empty() && (cur.back() == '\r' || cur.back() == ' ')) cur.pop_back();
        if (cur != "CloudSea" && cur != "NovakGlass") std::ofstream(bf / "config" / "shaderpack.before_atmos") << (cur.empty() ? "off" : cur) << "\n";
    }
    std::ofstream(bf / "config" / "shaderpack.txt") << name << "\n";
    return true;
}
// Living Skies / Vanilla picked in the Sky module: the Cloud Sea / Novak Glass BLOCK shaders go too (back to the pack you
// had before, else off). Before this they stayed: Fernando 2026-12-20 "cloud sea textures are stuck on" - the Sky
// Shuffle had switched the blocks to Cloud Sea and nothing ever switched them back. Takes effect when a world next loads.
void restoreBlockPack() {
    if (gWfxConfig.empty()) return;
    std::error_code ec;
    auto const bf = gWfxConfig.parent_path().parent_path().parent_path() / "BedrockForgeCore";
    std::string cur, before = "off";
    if (std::ifstream in{bf / "config" / "shaderpack.txt"}; in) std::getline(in, cur);
    while (!cur.empty() && (cur.back() == '\r' || cur.back() == ' ')) cur.pop_back();
    if (cur != "CloudSea" && cur != "NovakGlass") return;   // not an atmosphere's blocks: leave your pack alone
    if (std::ifstream in{bf / "config" / "shaderpack.before_atmos"}; in) std::getline(in, before);
    while (!before.empty() && (before.back() == '\r' || before.back() == ' ')) before.pop_back();
    if (before.empty() || before == "CloudSea" || before == "NovakGlass" || !std::filesystem::is_directory(bf / "shaderpacks" / before, ec)) before = "off";
    std::ofstream(bf / "config" / "shaderpack.txt") << before << "\n";
    gAtmosWanted = -1;
    ll_shim::info("[RF] sky: " + cur + " block shaders -> '" + before + "' (Living Skies / Vanilla picked; next world you load)");
}
void toggleAtmosphere() {
    if (rf::lab::vvTest()) { ll_shim::info("[RF] lab: Ctrl+F6 ignored - VV test session"); return; }
    int const cur = gAtmosWanted.load() >= 0 ? gAtmosWanted.load() : (gLook.glass > 0.0f ? 1 : 0);
    int const to  = 1 - cur;
    bool const ok = setAtmosphere(to);
    gAtmosWanted    = to;
    gAtmosNoteWhich = to;
    gAtmosNoteKind  = !ok ? 2 : (bfLoadedAtmos() && (gLook.glass > 0.0f ? 1 : 0) != to ? 1 : 0);
    gAtmosNoteAt    = steadyMs();
}
// [Sky] 0 vanilla, 1 Cloud Sea, 2 Novak Glass, 3 Living Skies (Bedrock Forge's own sky layer: the World FX sky steps aside)
void applySkyMode(int mode) {
    if ((mode == 1 || mode == 2) && gSkyShuffle.load()) {   // a Shuffle turn: the sky only (blocks can't change mid-world anyway)
        if (!bfLoadedAtmos() || bfLoadedAtmos()() == 2) gLook.glass = mode == 2 ? std::max(gLook.glass, 1.0f) : 0.0f;
        setWorldSky(1);
        // a Shuffle turn means the Sky module is on Living Skies: an atmosphere's block pack must not stay named for the
        // next start. (Release audit 2026-12-29: Novak Glass -> Living Skies while the Shuffle's first sky was Cloud
        // Sea - this branch ran instead of the one below, shaderpack.txt stayed 'NovakGlass', and the next launch
        // would have put glass blocks under the Living Skies.)
        restoreBlockPack();
    } else if (mode == 1 || mode == 2) {
        int const want = mode == 2 ? 1 : 0;
        int const cur  = gAtmosWanted.load() >= 0 ? gAtmosWanted.load() : (gLook.glass > 0.0f ? 1 : 0);
        if (cur != want) toggleAtmosphere();   // the same switch as Ctrl+F6 (block pack + look; shows its note)
        // the look already matches: its block / item shader pack still has to be the one named in shaderpack.txt. Living
        // Skies / Vanilla put that file back to your own pack (restoreBlockPack) and nothing named the atmosphere's again
        // (Fernando 2026-12-26: Cloud Sea on, sky and textures there, "no weapons or armor" - the pack was 'off').
        else setAtmosphere(want);
        setWorldSky(1);
    } else {
        setWorldSky(0);
        if (!gSkyShuffle.load()) restoreBlockPack();
    }
    saveWorldFxSettings();
}
bool atmosphereNote(std::string& text, float& alpha) {
    int64_t const age = steadyMs() - gAtmosNoteAt.load();
    if (age < 0 || age > 3500) return false;
    alpha = age < 3000 ? 1.0f : 1.0f - float(age - 3000) / 500.0f;
    int const k = gAtmosNoteKind.load();
    text = std::string(gAtmosNoteWhich.load() ? "Novak Glass" : "Cloud Sea") +
           (k == 1 ? "  -  from your next world, or the next time you connect to a server" : k == 2 ? "  -  (that block pack is not installed)" : "");
    return true;
}
void saveWorldFxSettings() {
    if (gWfxConfig.empty() || rf::lab::vvTest()) return;   // [Lab] VV test: the forced-off sky must not overwrite your WorldFx.txt
    std::ofstream out(gWfxConfig);
    out << "cloudsea " << gWorldSky.load() << "\nshadows " << (gLook.shadows ? 1 : 0) << "\nshadow " << gLook.shadow << "\nao " << gLook.ao
        << "\nrim " << gLook.rim << "\ndeck " << gDeckOffset.load() << "\nrays " << gLook.rays << "\nclouds " << gLook.clouds << "\nink " << gLook.ink << "\nglass " << gLook.glass << "\nbeds " << (gLook.beds ? 1 : 0)
        << "\nskyrate " << gLook.skyRate << "\nkills " << (gLook.kills ? 1 : 0) << "\nbedstyle " << gLook.bedStyle << "\ndeathscene " << gLook.deathScene << "\nkillsfx " << gLook.killSfx
        << "\nliving " << (gLook.living ? 1 : 0) << "\nteams " << gLook.teams << "\nshards " << gLook.shards << "\nwaves " << gLook.waves << "\ntrails " << gLook.trails << "\nair " << gLook.air << "\nvitals " << (gLook.vitals ? 1 : 0) << "\nblurmove " << gLook.blurMove << "\nblurstyle " << gLook.blurStyle << "\n";
}

void setWorldSky(int kind) {
    if (rf::lab::vvTest()) kind = 0;   // [Lab] VV test: Ctrl+F6 / F6 / the Sky module cannot bring a World FX sky back
    gWorldSky = kind;
    rf::worldfx::setTargetsWanted(kind != 0);
    if (!kind) wsStatus("off");
    else if (!gWsTexUp.load()) wsStatus("starting (textures are made at the next frame)");
}
int         worldSky() { return gWorldSky.load(); }
void        setWorldSkyDeck(float o) { gDeckOffset = o; }
float       worldSkyDeck() { return gDeckOffset.load(); }
std::string worldSkyStatus() { std::lock_guard l(gWsMutex); return gWsStatus; }
bool vvWanted() { return gUi.vv && gWorldSky.load(std::memory_order_relaxed) == 0; }
bool claimVvFrame() {
    uint64_t const now = gPresentNo.load(std::memory_order_relaxed);
    return gVvClaimed.exchange(now) != now;
}

} // namespace rf::sky
