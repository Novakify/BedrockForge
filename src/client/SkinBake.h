#pragma once
// Bedrock Forge client - any player's look as a plain 128 x 128 skin (classic layout), for the emote dancer.
//
// Classic skins (64 x 64 up to HD, slim or wide, the old 64 x 32) are resampled. Character Creator characters and skins
// with a model of their own keep their picture in another layout on another shape: their model is put in its rest pose and
// every pixel of the classic body looks straight inwards at it - what it sees first is its colour. No game headers;
// tested in tests/emotes. Original code for Bedrock Forge.
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "lyrics/core/Json.h"

namespace bedrock_forge::client::skinbake {

inline constexpr int kSide = 128;
struct Picture { // RGBA8, R in the low byte, top row first; frames = pictures stacked downwards (a model names its place on the whole sheet)
    int w = 0, h = 0, frames = 1;
    std::vector<uint32_t> px;
};
struct Look {
    std::array<uint32_t, kSide * kSide> px{};
    bool slim = true;
};
inline uint32_t alpha(uint32_t c) { return c >> 24; }

// ---- classic layouts
inline bool classicSize(int w, int h) { return w >= 64 && w <= 4096 && w % 64 == 0 && (h == w || h * 2 == w); }
inline bool slimByPixels(Look const& s) { // the classic tell: a 3 px arm leaves the last column of its picture empty
    for (int y : {20, 25, 31}) for (int x : {54, 55}) if (alpha(s.px[size_t(y * 2 * kSide + x * 2)]) > 9) return false;
    return true;
}
inline Look classic(Picture const& p) {
    Look      out;
    bool const old = p.h * 2 == p.w; // 64 x 32: no left limbs of their own, no second layer but the hat
    float const k = float(p.w) / float(kSide);
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            int sx = x, sy = y;
            if (old && y >= 64) { // the left limbs wear the right ones, mirrored
                int const X = x / 2, Y = y / 2;
                int bx, src;
                if (Y >= 48 && X >= 16 && X < 32) bx = 16, src = 0;       // leg
                else if (Y >= 48 && X >= 32 && X < 48) bx = 32, src = 40; // arm
                else continue;
                int const lx = X - bx, ly = Y - 48; // 4 px columns: right, front, left, back | top, bottom at 4..12
                int const col = lx / 4, in = 3 - lx % 4;
                int const from = ly < 4 ? col : col == 0 ? 2 : col == 2 ? 0 : col;
                sx = (src + from * 4 + in) * 2 + (1 - x % 2);
                sy = (16 + ly) * 2 + y % 2;
            }
            int const X = std::min(int((float(sx) + 0.5f) * k), p.w - 1), Y = std::min(int((float(sy) + 0.5f) * k), p.h - 1);
            out.px[size_t(y * kSide + x)] = p.px[size_t(Y) * size_t(p.w) + size_t(X)];
        }
    out.slim = !old && slimByPixels(out);
    return out;
}

// ---- models
using Json = ::bf::lyrics::json::Value;
struct V3 { float x = 0, y = 0, z = 0; };
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline float axis(V3 const& v, int i) { return i == 0 ? v.x : i == 1 ? v.y : v.z; }
struct Tri { V3 p[3]; float uv[3][2]; int part, pic; };
enum { Head, Body, RightArm, LeftArm, RightLeg, LeftLeg, Parts };

inline int partOf(std::string n) {
    for (auto& c : n) c = char(std::tolower(static_cast<unsigned char>(c)));
    auto has = [&](char const* s) { return n.rfind(s, 0) == 0; };
    if (has("head") || has("hat") || has("helmet")) return Head;
    if (has("rightarm") || has("rightsleeve")) return RightArm;
    if (has("leftarm") || has("leftsleeve")) return LeftArm;
    if (has("rightleg") || has("rightpants")) return RightLeg;
    if (has("leftleg") || has("leftpants")) return LeftLeg;
    if (n == "body" || n == "jacket" || n == "waist") return Body;
    return -1;
}
inline V3 vec(Json const& j, V3 def = {}) {
    return j.size() >= 3 ? V3{float(j[0].asNumber()), float(j[1].asNumber()), float(j[2].asNumber())} : def;
}
/// turn about a pivot, file axes (Bedrock mirrors x: the same signs as the emote bones)
inline V3 turned(V3 p, V3 piv, V3 deg) {
    if (deg.x == 0 && deg.y == 0 && deg.z == 0) return p;
    float const r = 3.14159265f / 180.f;
    float x = -(p.x - piv.x), y = p.y - piv.y, z = p.z - piv.z;
    float a = -deg.x * r, c = std::cos(a), s = std::sin(a), t = y * c - z * s; z = y * s + z * c; y = t;
    a = -deg.y * r, c = std::cos(a), s = std::sin(a); t = x * c + z * s; z = -x * s + z * c; x = t;
    a = deg.z * r, c = std::cos(a), s = std::sin(a); t = x * c - y * s; y = x * s + y * c; x = t;
    return {piv.x - x, piv.y + y, piv.z + z};
}

struct Bone { std::string name, parent; V3 pivot, rot; Json data; };
struct Model { std::vector<Bone> bones; float tw = 64, th = 64; bool ok = false; };

/// one geometry by name, both file styles ("minecraft:geometry" list, or "geometry.a:geometry.parent" keys)
inline Model findModel(Json const& root, std::string const& name, int depth = 0) {
    Model m;
    auto fill = [&](Json const& g, Json const& d, bool old) {
        m.ok = true;
        char const* const wk = old ? "texturewidth" : "texture_width";
        char const* const hk = old ? "textureheight" : "texture_height";
        if (d.has(wk)) m.tw = std::max(1.f, float(d[wk].asNumber(64)));
        if (d.has(hk)) m.th = std::max(1.f, float(d[hk].asNumber(64)));
        for (auto const& b : g["bones"].items()) {
            Bone n{b["name"].str(), b["parent"].str(), vec(b["pivot"]), vec(b["rotation"]), b};
            auto it = std::find_if(m.bones.begin(), m.bones.end(), [&](Bone const& o) { return o.name == n.name; });
            if (it == m.bones.end()) m.bones.push_back(std::move(n));
            else *it = std::move(n);
        }
    };
    if (root.has("minecraft:geometry")) {
        for (auto const& g : root["minecraft:geometry"].items())
            if (g["description"]["identifier"].str() == name) { fill(g, g["description"], false); break; }
        return m;
    }
    for (auto const& [k, g] : root.members()) {
        auto const c = k.find(':');
        if (k.substr(0, c) != name) continue;
        if (c != std::string::npos && depth < 8) m = findModel(root, k.substr(c + 1), depth + 1);
        fill(g, g, true);
        break;
    }
    return m;
}

inline void addModel(Model const& m, int pic, std::vector<Tri>& out) {
    std::map<std::string, int> at;
    for (size_t i = 0; i < m.bones.size(); ++i) at[m.bones[i].name] = int(i);
    for (auto const& b : m.bones) {
        std::vector<Bone const*> up;
        int part = partOf(b.name);
        for (Bone const* q = &b; q && up.size() < 64;) {
            up.push_back(q);
            if (part < 0) part = partOf(q->name);
            auto it = at.find(q->parent);
            q = q->parent.empty() || it == at.end() ? nullptr : &m.bones[size_t(it->second)];
        }
        if (part < 0) part = Body;
        auto world = [&](V3 p) { for (auto* q : up) p = turned(p, q->pivot, q->rot); return p; };
        auto quad = [&](V3 const (&v)[4], float const (&t)[4][2]) { // corners in order round the face
            for (auto const& i : {std::array<int, 3>{0, 1, 2}, std::array<int, 3>{0, 2, 3}}) {
                Tri q; q.part = part; q.pic = pic;
                for (int k = 0; k < 3; ++k) { q.p[k] = v[i[size_t(k)]]; q.uv[k][0] = t[i[size_t(k)]][0]; q.uv[k][1] = t[i[size_t(k)]][1]; }
                out.push_back(q);
            }
        };
        for (auto const& c : b.data["cubes"].items()) {
            V3 const  o = vec(c["origin"]), s = vec(c["size"]), cp = vec(c["pivot"], b.pivot), cr = vec(c["rotation"]);
            float const inf = float(c.has("inflate") ? c["inflate"].asNumber() : b.data["inflate"].asNumber());
            bool const  mir = (c.has("mirror") ? c["mirror"] : b.data["mirror"]).asBool();
            float const x0 = o.x - inf, x1 = o.x + s.x + inf, y0 = o.y - inf, y1 = o.y + s.y + inf, z0 = o.z - inf, z1 = o.z + s.z + inf;
            // north, south, east (its right, -x), west, up, down: corners as seen from outside, top left first
            V3 const f[6][4] = {{{x0, y1, z0}, {x1, y1, z0}, {x1, y0, z0}, {x0, y0, z0}}, {{x1, y1, z1}, {x0, y1, z1}, {x0, y0, z1}, {x1, y0, z1}},
                                {{x0, y1, z1}, {x0, y1, z0}, {x0, y0, z0}, {x0, y0, z1}}, {{x1, y1, z0}, {x1, y1, z1}, {x1, y0, z1}, {x1, y0, z0}},
                                {{x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, {x0, y1, z0}}, {{x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1}}};
            static char const* const names[6] = {"north", "south", "east", "west", "up", "down"};
            auto const& uv = c["uv"];
            for (int i = 0; i < 6; ++i) {
                float u, v, w, h;
                if (uv.isArray()) {
                    float const U = float(uv[0].asNumber()), V = float(uv[1].asNumber()), sx = std::floor(s.x), sy = std::floor(s.y), sz = std::floor(s.z);
                    float const r[6][4] = {{U + sz, V + sz, sx, sy}, {U + 2 * sz + sx, V + sz, sx, sy}, {U, V + sz, sz, sy},
                                           {U + sz + sx, V + sz, sz, sy}, {U + sz, V, sx, sz}, {U + sz + sx, V, sx, sz}};
                    int const k = mir && i == 2 ? 3 : mir && i == 3 ? 2 : i;
                    u = r[k][0]; v = r[k][1]; w = r[k][2]; h = r[k][3];
                    if (mir) u += w, w = -w;
                } else {
                    if (!uv.has(names[i])) continue;
                    auto const& q = uv[names[i]];
                    u = float(q["uv"][0].asNumber()); v = float(q["uv"][1].asNumber());
                    bool const sz = q.has("uv_size");
                    w = sz ? float(q["uv_size"][0].asNumber()) : i == 2 || i == 3 ? s.z : s.x;
                    h = sz ? float(q["uv_size"][1].asNumber()) : i >= 4 ? s.z : s.y;
                    if (i == 5) v += h, h = -h;
                }
                u /= m.tw; w /= m.tw; v /= m.th; h /= m.th;
                V3 p[4];
                for (int k = 0; k < 4; ++k) p[k] = world(turned(f[i][k], cp, cr));
                quad(p, {{u, v}, {u + w, v}, {u + w, v + h}, {u, v + h}});
            }
        }
        if (auto const& pm = b.data["poly_mesh"]; pm.isObject()) { // v runs upwards here
            bool const  norm = pm["normalized_uvs"].asBool();
            auto const &ps = pm["positions"], &ts = pm["uvs"];
            auto corner = [&](Json const& c, V3& p, float (&t)[2]) {
                auto const& q = ps[size_t(std::max<int64_t>(c[0].asInt(), 0))];
                auto const& e = ts[size_t(std::max<int64_t>(c[c.size() > 2 ? 2 : 1].asInt(), 0))];
                p = world(vec(q));
                t[0] = float(e[0].asNumber()) / (norm ? 1 : m.tw);
                t[1] = 1 - float(e[1].asNumber()) / (norm ? 1 : m.th);
            };
            auto const& polys = pm["polys"];
            if (polys.isArray()) {
                for (auto const& poly : polys.items()) {
                    size_t const n = poly.size();
                    if (n < 3 || n > 4) continue;
                    V3 p[4]; float t[4][2]{};
                    for (size_t k = 0; k < 4; ++k) corner(poly[std::min(k, n - 1)], p[k], t[k]);
                    quad(p, t);
                }
            } else { // "tri_list" / "quad_list": the lists run side by side
                size_t const n = polys.str() == "quad_list" ? 4 : 3, cnt = std::min(ps.size(), ts.size());
                for (size_t i = 0; i + n <= cnt; i += n) {
                    V3 p[4]; float t[4][2]{};
                    for (size_t k = 0; k < 4; ++k) {
                        size_t const q = i + std::min(k, n - 1);
                        p[k] = world(vec(ps[q]));
                        t[k][0] = float(ts[q][0].asNumber()) / (norm ? 1 : m.tw);
                        t[k][1] = 1 - float(ts[q][1].asNumber()) / (norm ? 1 : m.th);
                    }
                    quad(p, t);
                }
            }
        }
    }
}

/// Skins with a model of their own (packs, the Marketplace) mostly keep the classic layout and only move or stretch the
/// boxes (Novak's: a hunched witch, head 6 px forward). True = the picture can be used as it is; slim = its arms are 3 wide.
inline bool classicLayout(Model const& m, bool& slim) {
    static constexpr int at[Parts][2] = {{0, 0}, {16, 16}, {40, 16}, {32, 48}, {0, 16}, {16, 48}};
    if (m.tw != 64 || (m.th != 64 && m.th != 32)) return false;
    bool has[Parts]{};
    for (auto const& b : m.bones)
        for (auto const& c : b.data["cubes"].items()) {
            auto const& uv = c["uv"];
            if (!uv.isArray()) continue;
            V3 const s = vec(c["size"]);
            for (int p = 0; p < Parts; ++p) {
                if (int(uv[0].asNumber()) != at[p][0] || int(uv[1].asNumber()) != at[p][1]) continue;
                float const w = p == Head || p == Body ? 8.f : 4.f, d = p == Head ? 8.f : 4.f;
                bool const  arm = p == RightArm || p == LeftArm;
                if (std::fabs(s.z - d) > 0.5f || (std::fabs(s.x - w) > 0.5f && !(arm && std::fabs(s.x - 3) < 0.5f))) continue;
                has[p] = true;
                if (arm) slim = s.x < 3.5f;
            }
        }
    return has[Head] && has[Body] && has[RightArm] && has[RightLeg];
}

/// moves and sizes every part so that its biggest box stands where the classic one does
inline void fit(Model const& m, bool slim, std::vector<Tri>& tris) {
    float const aw = slim ? 3.f : 4.f;
    V3 const mid[Parts] = {{0, 28, 0}, {0, 18, 0}, {-4 - aw / 2, 18, 0}, {4 + aw / 2, 18, 0}, {-2, 6, 0}, {2, 6, 0}};
    V3 const size[Parts] = {{8, 8, 8}, {8, 12, 4}, {aw, 12, 4}, {aw, 12, 4}, {4, 12, 4}, {4, 12, 4}};
    V3 c[Parts], k[Parts];
    float best[Parts]{};
    std::map<std::string, Bone const*> at;
    for (auto const& b : m.bones) at[b.name] = &b;
    for (auto const& b : m.bones) {
        int const p = partOf(b.name);
        if (p < 0) continue;
        for (auto const& q : b.data["cubes"].items()) {
            V3 const o = vec(q["origin"]), s = vec(q["size"]);
            if (s.x * s.y * s.z <= best[p]) continue;
            best[p] = s.x * s.y * s.z;
            V3 w{o.x + s.x / 2, o.y + s.y / 2, o.z + s.z / 2};
            w = turned(w, vec(q["pivot"], b.pivot), vec(q["rotation"]));
            int n = 0;
            for (Bone const* u = &b; u && n++ < 64;) { w = turned(w, u->pivot, u->rot); auto it = at.find(u->parent); u = it == at.end() ? nullptr : it->second; }
            c[p] = w;
            k[p] = {size[p].x / s.x, size[p].y / s.y, size[p].z / s.z};
        }
    }
    for (auto& t : tris) {
        int const p = t.part;
        if (best[p] <= 0) continue;
        for (auto& v : t.p) v = {mid[p].x + (v.x - c[p].x) * k[p].x, mid[p].y + (v.y - c[p].y) * k[p].y, mid[p].z + (v.z - c[p].z) * k[p].z};
    }
}

/// the classic body looking at the model. fallback = its skin colour where there is nothing to see
inline Look bake(std::vector<Tri> const& tris, std::vector<Picture> const& pics, bool slim, uint32_t fallback) {
    Look out;
    out.slim = slim;
    float const aw = slim ? 3.f : 4.f;
    struct Box { V3 o, s; int u, v; };
    Box const box[Parts] = {{{-4, 24, -4}, {8, 8, 8}, 0, 0}, {{-4, 12, -2}, {8, 12, 4}, 16, 16}, {{-4 - aw, 12, -2}, {aw, 12, 4}, 40, 16},
                            {{4, 12, -2}, {aw, 12, 4}, 32, 48}, {{-4, 0, -2}, {4, 12, 4}, 0, 16}, {{0, 0, -2}, {4, 12, 4}, 16, 48}};
    std::vector<Tri const*> of[Parts];
    for (auto const& t : tris) of[t.part].push_back(&t);
    auto sample = [&](Tri const& t, float a, float b, float c) -> uint32_t {
        auto const& p = pics[size_t(t.pic)];
        float const u = t.uv[0][0] * a + t.uv[1][0] * b + t.uv[2][0] * c, v = t.uv[0][1] * a + t.uv[1][1] * b + t.uv[2][1] * c;
        int const x = std::clamp(int(std::floor(u * float(p.w))), 0, p.w - 1), y = std::clamp(int(std::floor(v * float(p.h))), 0, p.h - 1);
        return p.px[size_t(y) * size_t(p.w) + size_t(x)];
    };
    for (int part = 0; part < Parts; ++part) {
        auto const& B = box[part];
        float const w = B.s.x, h = B.s.y, d = B.s.z;
        // face: looks along axis n from side ns; across = the other axis; the picture's place
        struct F { int n; float ns; int c; float cs; int up; float us; float u0, v0, fw, fh; };
        float const U = float(B.u), V = float(B.v);
        F const fs[6] = {{2, -1, 0, 1, 1, 1, U + d, V + d, w, h}, {2, 1, 0, -1, 1, 1, U + 2 * d + w, V + d, w, h}, {0, -1, 2, -1, 1, 1, U, V + d, d, h},
                         {0, 1, 2, 1, 1, 1, U + d + w, V + d, d, h}, {1, 1, 0, 1, 2, 1, U + d, V, w, d}, {1, -1, 0, 1, 2, -1, U + d + w, V, w, d}};
        std::vector<size_t> holes;
        uint64_t sum[3]{}, cnt = 0;
        for (auto const& f : fs) {
            V3 const mid{B.o.x + w / 2, B.o.y + h / 2, B.o.z + d / 2};
            float const halfN = axis(B.s, f.n) / 2, halfC = axis(B.s, f.c) / 2, halfU = axis(B.s, f.up) / 2, start = halfN + 2.5f;
            int const nx = int(f.fw * 2), ny = int(f.fh * 2);
            for (int j = 0; j < ny; ++j)
                for (int i = 0; i < nx; ++i) {
                    // a hair off centre, so a ray never runs exactly along an edge two faces share
                    float const ca = axis(mid, f.c) + f.cs * ((float(i) + 0.503f) / float(nx) * 2 - 1) * halfC;
                    float const ua = axis(mid, f.up) + f.us * (1 - (float(j) + 0.497f) / float(ny) * 2) * halfU;
                    float best = 1e9f; uint32_t col = 0;
                    for (Tri const* t : of[part]) {
                        float const x0 = axis(t->p[0], f.c) - ca, y0 = axis(t->p[0], f.up) - ua, x1 = axis(t->p[1], f.c) - ca, y1 = axis(t->p[1], f.up) - ua,
                                    x2 = axis(t->p[2], f.c) - ca, y2 = axis(t->p[2], f.up) - ua;
                        float const a = x1 * y2 - x2 * y1, b = x2 * y0 - x0 * y2, c = x0 * y1 - x1 * y0, s = a + b + c;
                        if (std::fabs(s) < 1e-7f || a * s < 0 || b * s < 0 || c * s < 0) continue;
                        float const A = a / s, Bb = b / s, C = c / s;
                        float const n = axis(t->p[0], f.n) * A + axis(t->p[1], f.n) * Bb + axis(t->p[2], f.n) * C;
                        float const dist = start - (n - axis(mid, f.n)) * f.ns; // from the eye, inwards
                        if (dist < 0 || dist > start + 0.01f || dist >= best) continue;
                        uint32_t const q = sample(*t, A, Bb, C);
                        if (alpha(q) < 128) continue;
                        best = dist; col = q;
                    }
                    size_t const at = size_t(int(f.v0) * 2 + j) * kSide + size_t(int(f.u0) * 2 + i);
                    if (best > 1e8f) { holes.push_back(at); continue; }
                    out.px[at] = col | 0xFF000000u;
                    for (int k = 0; k < 3; ++k) sum[k] += (col >> (8 * k)) & 255;
                    ++cnt;
                }
        }
        uint32_t const fill = cnt ? uint32_t(sum[0] / cnt) | uint32_t(sum[1] / cnt) << 8 | uint32_t(sum[2] / cnt) << 16 | 0xFF000000u : fallback | 0xFF000000u;
        for (size_t at : holes) out.px[at] = fill;
    }
    return out;
}

/// geometry names in a resource patch: {"geometry": {"default": "geometry.x", "animated_face": "geometry.y"}}
inline std::string patchName(std::string const& patch, char const* key) {
    auto const j = ::bf::lyrics::json::parse(patch);
    return j ? (*j)["geometry"][key].str() : std::string();
}
inline bool standardBody(std::string const& geometry) {
    return geometry.empty() || geometry == "geometry.humanoid" || geometry == "geometry.humanoid.custom" || geometry == "geometry.humanoid.customSlim";
}

} // namespace bedrock_forge::client::skinbake
