// Bedrock Forge client - Weather sounds (for the Renderer Foundation Weather module), played through XAudio2.
// (Novak 2026-12-29: the synthesised rain and thunder "sound nowhere near a realistic thunderstorm" - use real
//  recordings-quality sounds.) The sounds are files now, in resources/client/sounds/weather (generated with ElevenLabs
//  Sound Effects from Novak's account, see CREDITS.md):
//   rain_loop.wav    steady rain, a seamless loop                    -> Weather: Rain
//   storm_loop.wav   a downpour in gusting wind, a seamless loop    -> Weather: Thunderstorm
//   thunder_close_N  a strike right by you: the crack is at the file's first sample, the thunder rolls on after it
//   thunder_far_N    distant thunder
// The thunder is started at the strike's own time (the flash and the sound share one clock), not a moment later.
// If a file is missing the old synthesised thunder stands in; a missing loop is simply silent.
#include <windows.h>
#include <xaudio2.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <random>
#include <cstdio>
#include <thread>
#include <chrono>
#include <atomic>
#include <vector>

namespace bedrock_forge::client::weathersounds {
namespace {
constexpr int kRate = 44100;
struct Snd { std::vector<short> pcm; int ch = 1; int rate = kRate; };
std::mutex              gMu;
IXAudio2*               gXa     = nullptr;
IXAudio2MasteringVoice* gMaster = nullptr;
bool                    gTried  = false;
std::filesystem::path   gDir;
Snd                     gLoop[2];             // 0 rain, 1 storm
std::vector<Snd>        gClose, gFar;
IXAudio2SourceVoice*    gLoopV[2]  = {nullptr, nullptr};
float                   gLoopVol[2] = {0.f, 0.f};
float                   gLoopWant[2] = {0.f, 0.f};
std::vector<IXAudio2SourceVoice*> gOneShots;
std::atomic<int64_t>    gLastCall{0};
int64_t nowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

/// 16-bit PCM .wav (mono or stereo); empty on anything else
Snd loadWav(std::filesystem::path const& p) {
    Snd s;
    std::ifstream in(p, std::ios::binary);
    if (!in) return s;
    std::vector<char> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (d.size() < 44 || std::memcmp(d.data(), "RIFF", 4) != 0 || std::memcmp(d.data() + 8, "WAVE", 4) != 0) return s;
    size_t at = 12; int bits = 0, fmtTag = 0;
    while (at + 8 <= d.size()) {
        uint32_t len = 0; std::memcpy(&len, d.data() + at + 4, 4);
        size_t const body = at + 8;
        if (body + len > d.size()) len = uint32_t(d.size() - body);
        if (std::memcmp(d.data() + at, "fmt ", 4) == 0 && len >= 16) {
            uint16_t tag = 0, ch = 0, bps = 0; uint32_t rate = 0;
            std::memcpy(&tag, d.data() + body, 2); std::memcpy(&ch, d.data() + body + 2, 2);
            std::memcpy(&rate, d.data() + body + 4, 4); std::memcpy(&bps, d.data() + body + 14, 2);
            fmtTag = tag; s.ch = ch; s.rate = int(rate); bits = bps;
        } else if (std::memcmp(d.data() + at, "data", 4) == 0) {
            if (fmtTag != 1 || bits != 16 || (s.ch != 1 && s.ch != 2) || s.rate < 8000) return Snd{};
            s.pcm.resize(len / 2);
            std::memcpy(s.pcm.data(), d.data() + body, s.pcm.size() * 2);
            return s;
        }
        at = body + len + (len & 1u);
    }
    return Snd{};
}
// Thunder, rebuilt (Novak 2026-12-29: "realistic lightning / thunder noises"). The old clap was one click and one
// even hiss of low noise. Real thunder is four things on top of each other, and each is built here:
//   * the crack: the channel tearing - a handful of sharp bright bursts in the first third of a second, not one
//   * the boom: the pressure wave - a low thump that drops in pitch as it dies
//   * the roll: deep brown noise that comes in waves (each stretch of the channel arrives at its own time), fading
//     over six to nine seconds
//   * the land answering: darker echoes of all of it, a third of a second to a second and a half later
std::vector<short> synthThunder(uint32_t seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> un(-1.f, 1.f), u01(0.f, 1.f);
    int const n = int(kRate * (7.0f + 2.5f * u01(rng)));
    std::vector<float> f(static_cast<size_t>(n), 0.f);
    {   // the crack
        int const strokes = 3 + int(u01(rng) * 4.f);
        for (int k = 0; k < strokes; ++k) {
            int const at = int(kRate * (k == 0 ? 0.f : 0.03f + 0.32f * u01(rng)));
            float const amp = (k == 0 ? 1.f : 0.35f + 0.5f * u01(rng)), dec = 22.f + 30.f * u01(rng);
            float hp = 0, prev = 0, lp = 0;
            for (int i = 0; i < kRate / 3 && at + i < n; ++i) {
                float const t = float(i) / kRate, w = un(rng);
                hp = 0.93f * (hp + w - prev); prev = w;          // bright
                lp += 0.45f * (hp - lp);                          // ... with the very top taken off (no hiss)
                f[size_t(at + i)] += amp * lp * std::exp(-t * dec) * std::min(1.f, t * 900.f) * 9.0f;
            }
        }
    }
    {   // the boom
        float ph = 0, lp = 0;
        for (int i = 0; i < kRate * 2 && i < n; ++i) {
            float const t = float(i) / kRate;
            ph += 6.2831853f * (34.f + 46.f * std::exp(-t * 5.f)) / kRate;
            lp += 0.02f * (un(rng) - lp);
            f[size_t(i)] += (std::sin(ph) * 0.6f + lp * 4.f) * std::exp(-t * 2.4f) * std::min(1.f, t * 60.f);
        }
    }
    {   // the roll
        struct Bump { float at, w, a; };
        std::vector<Bump> bumps;
        int const nb = 9 + int(u01(rng) * 6.f);
        for (int k = 0; k < nb; ++k) { float const at = 0.25f + 6.2f * std::pow(u01(rng), 1.3f); bumps.push_back({at, 0.15f + 0.40f * u01(rng), (0.45f + 0.55f * u01(rng)) * std::exp(-at * 0.24f)}); }
        float br = 0, lp = 0, lp2 = 0;
        for (int i = 0; i < n; ++i) {
            float const t = float(i) / kRate;
            br = 0.997f * br + 0.06f * un(rng);                   // brown noise
            lp += 0.016f * (br - lp); lp2 += 0.016f * (lp - lp2); // under ~110 Hz
            float env = 0.16f * std::exp(-t * 0.32f);
            for (auto const& b : bumps) { float const d = (t - b.at) / b.w; env += b.a * std::exp(-d * d); }
            f[size_t(i)] += lp2 * 3.6f * env * std::min(1.f, t * 8.f);
        }
    }
    {   // the echoes: darker and later
        std::vector<float> dry = f;
        float const dl[3] = {0.31f, 0.67f, 1.13f + 0.4f * u01(rng)}, gn[3] = {0.34f, 0.22f, 0.15f};
        for (int e = 0; e < 3; ++e) {
            int const off = int(dl[e] * kRate);
            float lp = 0;
            for (int i = 0; i + off < n; ++i) { lp += (0.10f - 0.02f * float(e)) * (dry[size_t(i)] - lp); f[size_t(i + off)] += lp * gn[e] * 1.0f; }
        }
    }
    float peak = 1e-6f;
    for (float v : f) peak = std::max(peak, std::fabs(v));
    int const tail = kRate / 2;                                   // the end fades to silence (no click)
    std::vector<short> out(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        float const k = i > n - tail ? float(n - i) / float(tail) : 1.f;
        float const v = std::tanh(f[size_t(i)] / peak * 1.3f) * 0.97f * k;   // a little squashed: loud all the way, never clipped
        out[size_t(i)] = short(std::clamp(v, -1.f, 1.f) * 31000.f);
    }
    return out;
}
// [No hitch at switch-on, release audit 2026-12-30] Bringing the audio engine up and reading the sound files used to
// happen on the game's thread the moment Weather was switched on: one frame of 70-80 ms (logs/perf.txt "hitches
// >50ms 1" at every first rain). Both now happen on a worker; until it is done the sounds simply have not started yet
// (the loops fade in anyway).
std::atomic<int> gInitBusy{0};
int64_t          gInitFailedAt = 0;
/// Call with gMu held. True once the engine and the files are there; otherwise a worker is (being) started.
bool init() {
    if (gXa) return true;
    if (gInitFailedAt && nowMs() - gInitFailedAt < 5000) return false;
    if (gInitBusy.exchange(1) != 0) return false;
    bool const needFiles = gClose.empty() && gFar.empty();
    std::filesystem::path const dir = gDir;
    std::thread([needFiles, dir] {
        Snd loop0, loop1; std::vector<Snd> closeV, farV;   // (windows.h defines `far` away)
        if (needFiles) {   // (the files are read once; the engine may come and go)
            loop0 = loadWav(dir / "rain_loop.wav");
            loop1 = loadWav(dir / "storm_loop.wav");
            for (int k = 1; k <= 6; ++k) { Snd s = loadWav(dir / ("thunder_close_" + std::to_string(k) + ".wav")); if (!s.pcm.empty()) closeV.push_back(std::move(s)); }
            for (int k = 1; k <= 6; ++k) { Snd s = loadWav(dir / ("thunder_far_" + std::to_string(k) + ".wav")); if (!s.pcm.empty()) farV.push_back(std::move(s)); }
            if (closeV.empty()) for (int k = 0; k < 3; ++k) closeV.push_back(Snd{synthThunder(77u + uint32_t(k) * 31u), 1, kRate});
            if (farV.empty()) farV = closeV;
        }
        (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        IXAudio2* xa = nullptr; IXAudio2MasteringVoice* mv = nullptr;
        if (HMODULE m = LoadLibraryW(L"xaudio2_9.dll")) {
            using Create = HRESULT(WINAPI*)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);
            auto create = reinterpret_cast<Create>(GetProcAddress(m, "XAudio2Create"));
            if (!create || FAILED(create(&xa, 0, XAUDIO2_DEFAULT_PROCESSOR))) xa = nullptr;
            if (xa && FAILED(xa->CreateMasteringVoice(&mv))) { xa->Release(); xa = nullptr; mv = nullptr; }
        }
        {
            std::lock_guard l(gMu);
            if (needFiles && gClose.empty() && gFar.empty()) { gLoop[0] = std::move(loop0); gLoop[1] = std::move(loop1); gClose = std::move(closeV); gFar = std::move(farV); }
            gXa = xa; gMaster = mv; gTried = true;
            gInitFailedAt = xa ? 0 : nowMs();
        }
        gInitBusy = 0;
    }).detach();
    return false;
}
WAVEFORMATEX fmt(Snd const& s) {
    WAVEFORMATEX wf{};
    wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = WORD(s.ch); wf.nSamplesPerSec = DWORD(s.rate); wf.wBitsPerSample = 16;
    wf.nBlockAlign = WORD(2 * s.ch); wf.nAvgBytesPerSec = DWORD(s.rate * 2 * s.ch);
    return wf;
}
float gFadeStep = 0.03f;
void loopLocked(int i, float level) {
    if (level <= 0.f && !gLoopV[i]) return;
    if (!init()) return;
    Snd const& s = gLoop[i];
    if (!gLoopV[i] && level > 0.f) {
        if (s.pcm.empty()) return;
        WAVEFORMATEX wf = fmt(s);
        if (FAILED(gXa->CreateSourceVoice(&gLoopV[i], &wf))) { gLoopV[i] = nullptr; return; }
        XAUDIO2_BUFFER b{};
        b.AudioBytes = UINT32(s.pcm.size() * sizeof(short)); b.pAudioData = reinterpret_cast<BYTE const*>(s.pcm.data());
        b.LoopCount = XAUDIO2_LOOP_INFINITE; b.Flags = XAUDIO2_END_OF_STREAM;
        if (FAILED(gLoopV[i]->SubmitSourceBuffer(&b))) { gLoopV[i]->DestroyVoice(); gLoopV[i] = nullptr; return; }
        gLoopVol[i] = 0.f; gLoopV[i]->SetVolume(0.f); gLoopV[i]->Start();
    }
    gLoopVol[i] += std::clamp(level - gLoopVol[i], -gFadeStep, gFadeStep);   // ~1.5 s fades (the worker sets the step from its own clock)
    if (gLoopV[i]) {
        gLoopV[i]->SetVolume(gLoopVol[i]);
        if (gLoopVol[i] <= 0.001f && level <= 0.f) { gLoopV[i]->Stop(); gLoopV[i]->DestroyVoice(); gLoopV[i] = nullptr; }
    }
}
/// Lets XAudio2 go once nothing plays (the next sound brings it back).
void releaseIdleLocked() {
    if (!gXa || gLoopV[0] || gLoopV[1]) return;
    for (auto* v : gOneShots) { XAUDIO2_VOICE_STATE st{}; v->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED); if (st.BuffersQueued) return; }
    for (auto* v : gOneShots) v->DestroyVoice();
    gOneShots.clear();
    if (gMaster) { gMaster->DestroyVoice(); gMaster = nullptr; }
    gXa->Release(); gXa = nullptr; gTried = false;
}
// [No hitches from the sounds, release audit 2026-12-30] A 30 minute storm showed a 55 - 115 ms frame every two or
// three minutes, each one at a thunderclap starting or one ending: the game's thread itself made and destroyed the
// XAudio2 voices (DestroyVoice waits for the audio thread), and the rain loops the same way when they start and stop.
// Now the game's thread only leaves a note (the two loop levels, a clap to play); one sound worker does every XAudio2
// call. It starts with the first sound and ends ~3 s after the last, taking the audio engine with it (a live audio
// engine at exit is a classic shutdown hang), so the loops still never keep playing on the menus.
std::mutex        gNoteMu;
float             gWantRain = 0.f, gWantStorm = 0.f;
struct Clap { float volume, closeK; };
std::vector<Clap> gClaps;
std::atomic<bool> gWorker{false};
void thunderLocked(float volume, float closeK) {
    if (volume <= 0.f || !init()) return;
    gOneShots.erase(std::remove_if(gOneShots.begin(), gOneShots.end(), [](IXAudio2SourceVoice* v) {
        XAUDIO2_VOICE_STATE st{}; v->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
        if (st.BuffersQueued == 0) { v->DestroyVoice(); return true; }
        return false;
    }), gOneShots.end());
    if (gOneShots.size() >= 4) return;
    auto const& set = closeK >= 0.6f ? gClose : gFar;
    if (set.empty()) return;
    static uint32_t r = 9; static int last = -1;
    int pick = 0;
    for (int tries = 0; tries < 4; ++tries) { r = r * 1103515245u + 12345u; pick = int((r >> 16) % uint32_t(set.size())); if (pick != last || set.size() == 1) break; }
    last = pick;
    Snd const& s = set[size_t(pick)];
    WAVEFORMATEX wf = fmt(s);
    IXAudio2SourceVoice* v = nullptr;
    if (FAILED(gXa->CreateSourceVoice(&v, &wf, 0, 2.0f))) return;
    r = r * 1103515245u + 12345u;
    v->SetFrequencyRatio(0.96f + 0.08f * float((r >> 16) & 0xffu) / 255.f);   // never quite the same clap twice
    v->SetVolume(std::clamp(volume * (0.55f + 0.45f * closeK), 0.f, 1.f));
    XAUDIO2_BUFFER b{};
    b.AudioBytes = UINT32(s.pcm.size() * sizeof(short)); b.pAudioData = reinterpret_cast<BYTE const*>(s.pcm.data()); b.Flags = XAUDIO2_END_OF_STREAM;
    if (FAILED(v->SubmitSourceBuffer(&b))) { v->DestroyVoice(); return; }
    v->Start();
    gOneShots.push_back(v);
    // Dev builds (config/dev.txt): a line per clap, so a silent screen capture can be given the same sounds afterwards.
    try {
        auto const mod = gDir.parent_path().parent_path().parent_path().parent_path();
        if (std::filesystem::exists(mod / "config" / "dev.txt")) {
            if (FILE* f = _wfopen((mod / "logs" / "weather_sounds.txt").c_str(), L"a")) {
                long long const ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
                XAUDIO2_VOICE_DETAILS d{}; v->GetVoiceDetails(&d); float vol = 0.f, fr = 1.f; v->GetVolume(&vol); v->GetFrequencyRatio(&fr);
                std::fprintf(f, "%lld thunder %s %d vol %.3f ratio %.4f\n", ms, closeK >= 0.6f ? "close" : "far", pick + 1, vol, fr);
                std::fclose(f);
            }
        }
    } catch (...) {}
}
void workerMain() {
    auto last = std::chrono::steady_clock::now();
    for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
        float rain = 0.f, storm = 0.f;
        std::vector<Clap> claps;
        { std::lock_guard n(gNoteMu); rain = gWantRain; storm = gWantStorm; claps.swap(gClaps); }
        bool const stale = nowMs() - gLastCall.load() > 600;   // the world's ticks stopped (a menu, the game closing): fade out
        if (stale) { rain = 0.f; storm = 0.f; }
        auto const now = std::chrono::steady_clock::now();
        float const dt = std::chrono::duration<float>(now - last).count();
        last = now;
        std::lock_guard l(gMu);
        gFadeStep = std::clamp(dt * 0.7f, 0.0005f, 0.1f);
        loopLocked(0, rain);
        loopLocked(1, storm);
        if (!stale) for (auto const& c : claps) thunderLocked(c.volume, c.closeK);
        if (stale && !gLoopV[0] && !gLoopV[1] && nowMs() - gLastCall.load() > 3000) {
            releaseIdleLocked();
            if (!gXa && gInitBusy.load() == 0) { gWorker = false; return; }
        }
    }
}
void wake() { if (!gWorker.exchange(true)) std::thread(workerMain).detach(); }
} // namespace

/// Where the sound files are (resources/client/sounds/weather). Call once before the first sound.
void setDir(std::filesystem::path const& dir) { std::lock_guard l(gMu); if (gDir.empty()) gDir = dir; }

/// Every atmos tick (in-world HUD frames): the two loops' target levels (0 = off), 0..1. They fade toward them.
void ambience(float rainLevel, float stormLevel) {
    gLastCall = nowMs();
    { std::lock_guard n(gNoteMu); gWantRain = rainLevel; gWantStorm = stormLevel; }
    if (rainLevel > 0.f || stormLevel > 0.f) wake();
}
void rain(float level) { ambience(level, 0.f); }

/// A thunderclap, now (near = the close strikes, louder).
void thunder(float volume, float closeK) {
    if (volume <= 0.f) return;
    gLastCall = nowMs();
    { std::lock_guard n(gNoteMu); if (gClaps.size() < 4) gClaps.push_back({volume, closeK}); }
    wake();
}

} // namespace bedrock_forge::client::weathersounds
