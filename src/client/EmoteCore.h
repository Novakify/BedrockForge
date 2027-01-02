#pragma once
// Bedrock Forge client - emotes, the part without the game: .bfemote clips, sampling, and the little live figures of the
// emote wheel. Unit-tested on Linux (tests/emotes). Original code for Bedrock Forge. Format and axes: docs/EMOTES.md.
//
// The rubber body is a stack of one-pixel slices (73 of them); every slice has its own centre, turn and size in every
// frame. Clip axes: x = the character's left, y = backwards, z = up, unit = one skin pixel.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "figura/core/FbMath.h"

namespace bedrock_forge::client::emotes {

inline constexpr int kSlices = 73, kTorso = 24; // body 0-23 (hips up), leg R, arm R, leg L, arm L (12 each, top down), head

struct Slice {
    float p[3];  // centre
    float q[4];  // turn (x, y, z, w)
    float s[3];  // full size
};
using Pose = std::array<Slice, kSlices>;

enum class Part { Body, LegR, ArmR, LegL, ArmL, Head };
struct Where { Part part; int row; };
inline Where whereIs(int i) {
    if (i < kTorso) return {Part::Body, i};
    if (i == kSlices - 1) return {Part::Head, 0};
    int const k = i - kTorso;
    return {Part(1 + k / 12), k % 12};
}
inline void restSize(Part p, float out[3]) {
    out[0] = p == Part::Body || p == Part::Head ? 8.f : p == Part::ArmL || p == Part::ArmR ? 3.f : 4.f;
    out[1] = p == Part::Head ? 8.f : 4.f;
    out[2] = p == Part::Head ? 8.f : p == Part::Body ? 0.5f : 1.f;
}

inline Slice mix(Slice const& a, Slice const& b, float t) {
    Slice o;
    for (int k = 0; k < 3; ++k) o.p[k] = a.p[k] + (b.p[k] - a.p[k]) * t, o.s[k] = a.s[k] + (b.s[k] - a.s[k]) * t;
    float d = 0;
    for (int k = 0; k < 4; ++k) d += a.q[k] * b.q[k];
    float const sg = d < 0 ? -1.f : 1.f;
    float n = 0;
    for (int k = 0; k < 4; ++k) { o.q[k] = a.q[k] * (1 - t) + b.q[k] * t * sg; n += o.q[k] * o.q[k]; }
    n = std::sqrt(std::max(n, 1e-9f));
    for (float& v : o.q) v /= n;
    return o;
}
inline Pose mix(Pose const& a, Pose const& b, float t) {
    Pose o;
    for (size_t i = 0; i < o.size(); ++i) o[i] = mix(a[i], b[i], t);
    return o;
}
inline Pose standing() {
    Pose o{};
    for (int i = 0; i < kSlices; ++i) {
        auto const w = whereIs(i);
        auto&      s = o[size_t(i)];
        s.q[3] = 1;
        restSize(w.part, s.s);
        switch (w.part) {
        case Part::Head: s.p[2] = 28; break;
        case Part::Body: s.p[2] = 12.25f + float(w.row) * 0.5f; break;
        case Part::LegR: case Part::LegL: s.p[0] = w.part == Part::LegR ? -2.f : 2.f; s.p[2] = 11.5f - float(w.row); break;
        default: s.p[0] = w.part == Part::ArmR ? -5.5f : 5.5f; s.p[2] = 23.5f - float(w.row); break;
        }
    }
    return o;
}

/// One .bfemote file: "BFEM", u16 version, u16 bones, u32 frames, f32 fps, u8 loop + 3 pad, then per frame per slice
/// int16 x 10: centre * 256, turn * 32767, full size * 1024.
struct Clip {
    std::vector<int16_t> data;
    uint32_t frames = 0;
    float    fps = 30;
    bool     loops = false; // the last frame runs straight into the first

    float seconds() const { return float(frames) / fps; }
    bool  parse(std::string const& b) {
        if (b.size() < 20 || std::memcmp(b.data(), "BFEM", 4) != 0) return false;
        uint16_t ver, bones; uint32_t n; float f;
        std::memcpy(&ver, b.data() + 4, 2); std::memcpy(&bones, b.data() + 6, 2);
        std::memcpy(&n, b.data() + 8, 4); std::memcpy(&f, b.data() + 12, 4);
        if (ver != 1 || bones != kSlices || n < 2 || n > 60 * 600 || !(f >= 1 && f <= 240)) return false;
        size_t const want = size_t(n) * kSlices * 10 * 2;
        if (b.size() - 20 != want) return false;
        loops = b[16] != 0;
        data.resize(want / 2);
        std::memcpy(data.data(), b.data() + 20, want);
        frames = n; fps = f;
        return true;
    }
    Slice at(uint32_t f, int i) const {
        int16_t const* d = data.data() + (size_t(f) * kSlices + size_t(i)) * 10;
        Slice s;
        for (int k = 0; k < 3; ++k) s.p[k] = float(d[k]) / 256.f, s.s[k] = float(d[7 + k]) / 1024.f;
        for (int k = 0; k < 4; ++k) s.q[k] = float(d[3 + k]) / 32767.f;
        return s;
    }
    Pose frame(double t) const { // t clamped to the clip (a looping clip wraps)
        double f = t * fps;
        uint32_t a, b;
        if (loops) { f = std::fmod(f, double(frames)); if (f < 0) f += frames; a = uint32_t(f) % frames; b = (a + 1) % frames; }
        else { f = std::clamp(f, 0.0, double(frames - 1)); a = uint32_t(f); b = std::min(a + 1, frames - 1); }
        float const u = float(f - std::floor(f));
        Pose o;
        for (int i = 0; i < kSlices; ++i) o[size_t(i)] = mix(at(a, i), at(b, i), u);
        return o;
    }
    /// the clip on repeat from t = 0: a clip that does not loop by itself melts its end into its start
    Pose repeating(double t) const {
        if (loops) return frame(t);
        double const blend = std::min(0.35, seconds() * 0.25), len = seconds() - blend;
        bool const   first = t < len;
        double const u = std::fmod(std::max(t, 0.0), len);
        Pose p = frame(u);
        if (!first && u < blend) {
            float k = float(u / blend);
            p = mix(frame(len + u), p, k * k * (3 - 2 * k));
        }
        return p;
    }
};

/// What a slice's Bedrock bone takes (rotation degrees, offset pixels, scale) - same conventions FiguraBridge proved in game.
inline ::bf::figura::BoneOut toBone(Slice const& s, Part part) {
    float const x = s.q[0], y = s.q[1], z = s.q[2], w = s.q[3];
    double const r[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)},
                            {2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)},
                            {2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)}};
    // clip axes -> Blockbench axes: (x, y, z) -> (-x, z, y)
    static constexpr int    ax[3] = {0, 2, 1};
    static constexpr double sg[3] = {-1, 1, 1};
    ::bf::figura::Mat4 m;
    for (int a = 0; a < 3; ++a)
        for (int b = 0; b < 3; ++b) m.at(a, b) = sg[a] * sg[b] * r[ax[a]][ax[b]];
    m.v14 = -s.p[0]; m.v24 = s.p[2]; m.v34 = s.p[1];
    auto o = ::bf::figura::decomposeForBedrock(m, {});
    float h[3];
    restSize(part, h);
    o.scale = {s.s[0] / h[0], s.s[2] / h[2], s.s[1] / h[1]};
    return o;
}

// ---------------------------------------------------------------- the little figures of the wheel
struct Skin { // 64 x 64 classic layout, base layer with the second layer already painted on
    std::array<uint32_t, 64 * 64> px{}; // RGBA8, R in the low byte
    bool slim = true, ok = false;
};
struct Quad { float x, y, rx, ry, ux, uy; uint32_t col; }; // a parallelogram: centre, half extents right / up (pixels, y down)

inline uint32_t shade(uint32_t c, float k) {
    auto f = [&](int sh) { return uint32_t(std::clamp(float((c >> sh) & 255) * k, 0.f, 255.f)) << sh; };
    return f(0) | f(8) | f(16) | 0xFF000000u;
}
inline uint32_t average(Skin const& s, int x0, int y0, int x1, int y1) {
    uint32_t r = 0, g = 0, b = 0, n = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            uint32_t const c = s.px[size_t((y & 63) * 64 + (x & 63))];
            if ((c >> 24) < 10) continue;
            r += c & 255; g += (c >> 8) & 255; b += (c >> 16) & 255; ++n;
        }
    return n ? (r / n) | (g / n) << 8 | (b / n) << 16 | 0xFF000000u : 0xFF5A3C8Cu;
}
/// The pose as flat coloured tiles, far ones first, looking at the front with the figure turned by yaw (degrees).
/// fine = the face pixel by pixel; otherwise 2 x 2 pixel tiles.
inline void figure(Pose const& pose, Skin const& skin, float yawDeg, bool fine, std::vector<Quad>& out) {
    float const a = yawDeg * 3.14159265f / 180.f, e = 0.16f;
    float const R[3] = {std::cos(a), std::sin(a), 0}, B[3] = {std::sin(a) * std::cos(e), -std::cos(a) * std::cos(e), std::sin(e)};
    float const U[3] = {B[1] * R[2] - B[2] * R[1], B[2] * R[0] - B[0] * R[2], B[0] * R[1] - B[1] * R[0]};
    auto dot = [](float const* p, float const* q) { return p[0] * q[0] + p[1] * q[1] + p[2] * q[2]; };
    static constexpr int kBase[6][2] = {{16, 16}, {0, 16}, {40, 16}, {16, 48}, {32, 48}, {0, 0}};
    std::array<std::pair<float, int>, kSlices> order;
    for (int i = 0; i < kSlices; ++i) order[size_t(i)] = {dot(pose[size_t(i)].p, B), i};
    std::sort(order.begin(), order.end());
    for (auto const& [depth, i] : order) {
        auto const  w = whereIs(i);
        auto const& s = pose[size_t(i)];
        if (w.part == Part::Body && !fine && (w.row & 1)) continue; // torso slices are half a pixel: every other one, doubled
        float const k = w.part == Part::Body && !fine ? 2.f : 1.f;
        float ax[3][3];
        for (int c = 0; c < 3; ++c) {
            float v[3] = {0, 0, 0}; v[c] = s.s[c] * 0.5f * (c == 2 ? k : 1.f);
            float const* q = s.q;
            float const t[3] = {q[1] * v[2] - q[2] * v[1] + q[3] * v[0], q[2] * v[0] - q[0] * v[2] + q[3] * v[1], q[0] * v[1] - q[1] * v[0] + q[3] * v[2]};
            ax[c][0] = v[0] + 2 * (q[1] * t[2] - q[2] * t[1]);
            ax[c][1] = v[1] + 2 * (q[2] * t[0] - q[0] * t[2]);
            ax[c][2] = v[2] + 2 * (q[0] * t[1] - q[1] * t[0]);
        }
        bool const head = w.part == Part::Head, limb = !head && w.part != Part::Body;
        bool const arm = w.part == Part::ArmL || w.part == Part::ArmR;
        int const  W = arm ? (skin.slim ? 3 : 4) : limb ? 4 : 8, D = head ? 8 : 4;
        int const  u = kBase[int(w.part)][0], v = kBase[int(w.part)][1];
        int const  row = head ? v + 8 : w.part == Part::Body ? v + 4 + (kTorso - 1 - w.row) / 2 : v + 4 + w.row;
        // face: normal axis + sign, across axis + sign, along axis, texture column, width, rows, light
        struct F { int n; float ns; int c; float cs; int up; float us; int u0, wide, v0, tall; float light; };
        F const fs[6] = {{1, -1, 0, 1, 2, 1, u + D, W, row, head ? 8 : 1, 1.0f},          // front
                         {1, 1, 0, -1, 2, 1, u + 2 * D + W, W, row, head ? 8 : 1, 0.92f}, // back
                         {0, -1, 1, -1, 2, 1, u, D, row, head ? 8 : 1, 0.78f},            // its right
                         {0, 1, 1, 1, 2, 1, u + D + W, D, row, head ? 8 : 1, 0.78f},      // its left
                         {2, 1, 0, 1, 1, 1, u + D, W, head ? v : row, head ? 8 : 1, 1.06f},     // top
                         {2, -1, 0, 1, 1, -1, u + D, W, head ? row + 7 : row, 1, 0.6f}};        // underneath
        for (auto const& f : fs) {
            float const nz = dot(ax[f.n], B) * f.ns;
            if (nz <= 0.02f) continue;
            float const nlen = std::sqrt(dot(ax[f.n], ax[f.n]));
            if (nz / nlen < (f.n == 2 ? 0.14f : 0.06f) && !head) continue; // edge-on: a sliver nobody sees
            int const cell = head ? (fine ? 1 : 2) : f.wide == 3 ? (fine ? 1 : 3) : fine ? 1 : 2;
            int const nx = std::max(1, f.wide / cell), ny = head && f.tall > 1 ? f.tall / cell : 1;
            float cx[3], r[3], up[3];
            for (int c = 0; c < 3; ++c) { cx[c] = s.p[c] + ax[f.n][c] * f.ns; r[c] = ax[f.c][c] * f.cs; up[c] = ax[f.up][c] * f.us; }
            if (k > 1) for (int c = 0; c < 3; ++c) cx[c] += ax[2][c] * 0.5f;
            float const X = dot(cx, R), Y = dot(cx, U), rx = dot(r, R), ry = dot(r, U), ux = dot(up, R), uy = dot(up, U);
            for (int j = 0; j < ny; ++j)
                for (int q = 0; q < nx; ++q) {
                    float const fx = (float(q) + 0.5f) / float(nx) * 2 - 1, fy = 1 - (float(j) + 0.5f) / float(ny) * 2;
                    uint32_t const c = average(skin, f.u0 + q * f.wide / nx, f.v0 + j * f.tall / ny, f.u0 + (q + 1) * f.wide / nx,
                                               f.v0 + std::max((j + 1) * f.tall / ny, j * f.tall / ny + 1));
                    out.push_back({X + rx * fx + ux * fy, -(Y + ry * fx + uy * fy), rx / float(nx), -ry / float(nx), ux / float(ny), -uy / float(ny),
                                   shade(c, f.light)});
                }
        }
    }
}

} // namespace bedrock_forge::client::emotes
