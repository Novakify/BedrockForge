// Bedrock Forge client - Weather sounds (for the Renderer Foundation Weather module). Original code: synthesised at
// first use (no sound files), played through XAudio2.
//   rain: a 6 s loop of soft filtered noise with scattered drip ticks, faded in / out with the module
//   thunder: crack, boom, a rolling rumble and its echoes, played a moment after each lightning strike (sound travels slower than light)
#include <windows.h>
#include <xaudio2.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <random>
#include <thread>
#include <chrono>
#include <atomic>
#include <vector>

namespace bedrock_forge::client::weathersounds {
namespace {
constexpr int kRate = 44100;
std::mutex              gMu;
IXAudio2*               gXa     = nullptr;
IXAudio2MasteringVoice* gMaster = nullptr;
bool                    gTried  = false;
std::vector<short>      gRain, gThunder[3];
IXAudio2SourceVoice*    gRainV  = nullptr;
float                   gRainVol = 0.f;
std::vector<IXAudio2SourceVoice*> gOneShots;
std::atomic<int64_t>    gLastCall{0};
int64_t nowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

std::vector<short> synthRain() {
    std::mt19937 rng(4242);
    std::uniform_real_distribution<float> un(-1.f, 1.f), u01(0.f, 1.f);
    int const n = kRate * 6;
    std::vector<float> f(size_t(n), 0.f);
    float b0 = 0, b1 = 0, b2 = 0, hp = 0, prev = 0;
    for (int i = 0; i < n; ++i) {                      // pinkish noise, the low end taken off: a steady hiss of rain
        float const w = un(rng);
        b0 = 0.99765f * b0 + w * 0.0990460f; b1 = 0.96300f * b1 + w * 0.2965164f; b2 = 0.57000f * b2 + w * 1.0526913f;
        float const p = (b0 + b1 + b2 + w * 0.1848f) * 0.18f;
        hp = 0.985f * (hp + p - prev); prev = p;
        f[size_t(i)] = hp * 0.55f;
    }
    for (int d = 0; d < 220; ++d) {                    // drips: tiny pitched ticks here and there
        int const at = int(u01(rng) * float(n - 4000));
        float const fr = 1800.f + 2600.f * u01(rng), a = 0.10f + 0.22f * u01(rng);
        for (int i = 0; i < 3000; ++i) { float const t = float(i) / kRate; f[size_t(at + i)] += a * std::sin(6.2831853f * fr * t) * std::exp(-t * 160.f); }
    }
    int const fade = kRate / 4;                        // a seamless loop: cross-fade the end into the start
    for (int i = 0; i < fade; ++i) { float const k = float(i) / fade; f[size_t(i)] = f[size_t(i)] * k + f[size_t(n - fade + i)] * (1.f - k); }
    std::vector<short> out(size_t(n - fade));
    for (size_t i = 0; i < out.size(); ++i) out[i] = short(std::clamp(f[i], -1.f, 1.f) * 30000.f);
    return out;
}
// Thunder, rebuilt (Fernando 2026-12-29: "realistic lightning / thunder noises"). The old clap was one click and one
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
bool init() {
    if (gTried) return gXa != nullptr;
    gTried = true;
    (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HMODULE m = LoadLibraryW(L"xaudio2_9.dll");
    if (!m) return false;
    using Create = HRESULT(WINAPI*)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);
    auto create = reinterpret_cast<Create>(GetProcAddress(m, "XAudio2Create"));
    if (!create || FAILED(create(&gXa, 0, XAUDIO2_DEFAULT_PROCESSOR))) { gXa = nullptr; return false; }
    if (FAILED(gXa->CreateMasteringVoice(&gMaster))) { gXa->Release(); gXa = nullptr; return false; }
    gRain = synthRain();
    for (int k = 0; k < 3; ++k) gThunder[k] = synthThunder(77u + uint32_t(k) * 31u);
    return true;
}
WAVEFORMATEX fmt() {
    WAVEFORMATEX wf{};
    wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = 1; wf.nSamplesPerSec = kRate; wf.wBitsPerSample = 16;
    wf.nBlockAlign = 2; wf.nAvgBytesPerSec = kRate * 2;
    return wf;
}
} // namespace

void rainLocked(float level);
/// Every atmos tick (in-world HUD frames): the rain loop's target level (0 = off), 0..1. Fades toward it. Leaving the
/// world stops the ticks; a watchdog then fades the loop out so it never keeps playing on the menus.
void releaseIdleLocked();
std::atomic<bool> gWatching{false};
void rain(float level) {
    gLastCall = nowMs();
    // the watchdog: fades the loop out once you leave the world, then lets XAudio2 go entirely (nothing of ours is
    // alive in the audio engine when the game closes - a live engine at exit is a classic shutdown hang)
    if (level > 0.f && !gWatching.exchange(true)) {
        std::thread([] {
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                if (nowMs() - gLastCall.load() <= 600) continue;
                std::lock_guard l(gMu);
                if (gRainV) { rainLocked(0.f); continue; }
                if (nowMs() - gLastCall.load() > 3000) { releaseIdleLocked(); if (!gXa) { gWatching = false; return; } }
            }
        }).detach();
    }
    std::lock_guard l(gMu);
    rainLocked(level);
}
void rainLocked(float level) {
    if (level <= 0.f && !gRainV) return;
    if (!init()) return;
    if (!gRainV && level > 0.f) {
        WAVEFORMATEX wf = fmt();
        if (FAILED(gXa->CreateSourceVoice(&gRainV, &wf))) { gRainV = nullptr; return; }
        XAUDIO2_BUFFER b{};
        b.AudioBytes = UINT32(gRain.size() * sizeof(short)); b.pAudioData = reinterpret_cast<BYTE const*>(gRain.data());
        b.LoopCount = XAUDIO2_LOOP_INFINITE; b.Flags = XAUDIO2_END_OF_STREAM;
        if (FAILED(gRainV->SubmitSourceBuffer(&b))) { gRainV->DestroyVoice(); gRainV = nullptr; return; }
        gRainVol = 0.f; gRainV->SetVolume(0.f); gRainV->Start();
    }
    gRainVol += std::clamp(level - gRainVol, -0.04f, 0.04f);   // ~1 s fades at the tick rate
    if (gRainV) {
        gRainV->SetVolume(gRainVol);
        if (gRainVol <= 0.001f && level <= 0.f) { gRainV->Stop(); gRainV->DestroyVoice(); gRainV = nullptr; }
    }
}
/// Lets XAudio2 go once nothing plays (the next sound brings it back).
void releaseIdleLocked() {
    if (!gXa || gRainV) return;
    for (auto* v : gOneShots) { XAUDIO2_VOICE_STATE st{}; v->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED); if (st.BuffersQueued) return; }
    for (auto* v : gOneShots) v->DestroyVoice();
    gOneShots.clear();
    if (gMaster) { gMaster->DestroyVoice(); gMaster = nullptr; }
    gXa->Release(); gXa = nullptr; gTried = false;
}
/// A thunderclap (near = louder, brighter).
void thunder(float volume, float closeK) {
    std::lock_guard l(gMu);
    if (volume <= 0.f || !init()) return;
    gOneShots.erase(std::remove_if(gOneShots.begin(), gOneShots.end(), [](IXAudio2SourceVoice* v) {
        XAUDIO2_VOICE_STATE st{}; v->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
        if (st.BuffersQueued == 0) { v->DestroyVoice(); return true; }
        return false;
    }), gOneShots.end());
    if (gOneShots.size() >= 3) return;
    static uint32_t r = 9;
    r = r * 1103515245u + 12345u;
    auto const& pcm = gThunder[(r >> 16) % 3];
    WAVEFORMATEX wf = fmt();
    IXAudio2SourceVoice* v = nullptr;
    if (FAILED(gXa->CreateSourceVoice(&v, &wf, 0, 2.0f))) return;
    v->SetFrequencyRatio(0.8f + 0.35f * closeK);
    v->SetVolume(std::clamp(volume * (0.45f + 0.55f * closeK), 0.f, 1.f));
    XAUDIO2_BUFFER b{};
    b.AudioBytes = UINT32(pcm.size() * sizeof(short)); b.pAudioData = reinterpret_cast<BYTE const*>(pcm.data()); b.Flags = XAUDIO2_END_OF_STREAM;
    if (FAILED(v->SubmitSourceBuffer(&b))) { v->DestroyVoice(); return; }
    v->Start();
    gOneShots.push_back(v);
}

} // namespace bedrock_forge::client::weathersounds
