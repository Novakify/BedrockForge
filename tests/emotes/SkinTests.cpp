// Any look -> plain skin (no game):  c++ -std=c++20 -Isrc tests/emotes/SkinTests.cpp src/lyrics/core/Json.cpp -o /tmp/s && /tmp/s
// A real look dumped in developer mode: /tmp/s model.json body-name look.rgba w h out.rgba [face-name face.rgba w h frames]
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include "client/SkinBake.h"
using namespace bedrock_forge::client::skinbake;
namespace json = ::bf::lyrics::json;

static Picture noise(int w, int h) {
    Picture  p{w, h, 1, std::vector<uint32_t>(size_t(w) * size_t(h))};
    uint32_t s = 7;
    for (auto& c : p.px) { s = s * 1664525u + 1013904223u; c = s | 0xFF000000u; }
    return p;
}
static std::string body(bool slim, bool perFace) { // the vanilla body, both uv styles
    struct B { char const* n; float o[3], s[3]; float u, v; };
    float const a = slim ? 3.f : 4.f;
    B const bs[] = {{"head", {-4, 24, -4}, {8, 8, 8}, 0, 0}, {"body", {-4, 12, -2}, {8, 12, 4}, 16, 16}, {"rightArm", {-4 - a, 12, -2}, {a, 12, 4}, 40, 16},
                    {"leftArm", {4, 12, -2}, {a, 12, 4}, 32, 48}, {"rightLeg", {-4, 0, -2}, {4, 12, 4}, 0, 16}, {"leftLeg", {0, 0, -2}, {4, 12, 4}, 16, 48}};
    std::ostringstream s;
    s << R"({"format_version":"1.12.0","minecraft:geometry":[{"description":{"identifier":"geometry.t","texture_width":64,"texture_height":64},"bones":[)";
    bool first = true;
    for (auto const& b : bs) {
        s << (first ? "" : ",") << "{\"name\":\"" << b.n << "\",\"pivot\":[0,0,0],\"cubes\":[{\"origin\":[" << b.o[0] << "," << b.o[1] << "," << b.o[2]
          << "],\"size\":[" << b.s[0] << "," << b.s[1] << "," << b.s[2] << "],\"uv\":";
        float const w = b.s[0], h = b.s[1], d = b.s[2], u = b.u, v = b.v;
        if (!perFace) s << "[" << u << "," << v << "]";
        else {
            auto f = [&](char const* n, float x, float y, float fw, float fh, char const* e) {
                s << "\"" << n << "\":{\"uv\":[" << x << "," << y << "],\"uv_size\":[" << fw << "," << fh << "]}" << e;
            };
            s << "{";
            f("north", u + d, v + d, w, h, ","); f("south", u + 2 * d + w, v + d, w, h, ","); f("east", u, v + d, d, h, ",");
            f("west", u + d + w, v + d, d, h, ","); f("up", u + d, v, w, d, ","); f("down", u + d + w, v + d, w, -d, "}");
        }
        s << "}]}";
        first = false;
    }
    s << "]}]}";
    return s.str();
}
int main(int argc, char** argv) {
    if (argc > 6) {
        auto rd  = [](char const* p) { std::ifstream f(p, std::ios::binary); std::ostringstream s; s << f.rdbuf(); return s.str(); };
        auto pic = [&](char const* p, int w, int h, int fr) {
            auto const s = rd(p);
            Picture q{w, h, fr, std::vector<uint32_t>(size_t(w) * size_t(h))};
            std::memcpy(q.px.data(), s.data(), std::min(s.size(), q.px.size() * 4));
            return q;
        };
        auto const j = json::parse(rd(argv[1]));
        if (!j) { std::puts("model does not parse"); return 1; }
        std::vector<Picture> pics{pic(argv[3], std::atoi(argv[4]), std::atoi(argv[5]), 1)};
        std::vector<Tri> t;
        auto const m = findModel(*j, argv[2]);
        bool slim = false;
        bool const plain = classicLayout(m, slim);
        std::printf("classic layout: %d, slim: %d\n", plain, slim);
        addModel(m, 0, t);
        if (argc <= 11) fit(m, slim, t);
        std::printf("%zu triangles\n", t.size());
        if (argc > 11) {
            pics.push_back(pic(argv[8], std::atoi(argv[9]), std::atoi(argv[10]), std::atoi(argv[11])));
            addModel(findModel(*j, argv[7]), 1, t);
            std::printf("%zu with the face\n", t.size());
        }
        auto const l = bake(t, pics, slim, 0xFF8899AAu);
        std::ofstream(argv[6], std::ios::binary).write(reinterpret_cast<char const*>(l.px.data()), std::streamsize(l.px.size() * 4));
        return 0;
    }
    int bad = 0;
    for (bool slim : {false, true})
        for (bool pf : {false, true}) {
            auto const p = noise(64, 64);
            auto const c = classic(p);
            auto const j = json::parse(body(slim, pf));
            std::vector<Tri> t;
            addModel(findModel(*j, "geometry.t"), 0, t);
            auto const b = bake(t, {p}, slim, 0);
            int n = 0, seen = 0;
            for (size_t i = 0; i < b.px.size(); ++i) if (b.px[i]) { ++seen; n += b.px[i] != c.px[i]; }
            std::printf("%s body, %s uv: %zu triangles, %d pixels seen, %d differ\n", slim ? "slim" : "wide", pf ? "per face" : "box", t.size(), seen, n);
            bad += n != 0 || seen < 5500;
        }
    for (int w : {64, 128, 256, 512, 1024}) { // HD skins keep their colours in place
        auto const p = noise(64, 64);
        Picture q{w, w, 1, std::vector<uint32_t>(size_t(w) * size_t(w))};
        for (int y = 0; y < w; ++y) for (int x = 0; x < w; ++x) q.px[size_t(y) * size_t(w) + size_t(x)] = p.px[size_t(y * 64 / w * 64 + x * 64 / w)];
        int const d = classic(q).px != classic(p).px;
        std::printf("%d x %d: %s\n", w, w, d ? "WRONG" : "right");
        bad += d;
    }
    {   // 64 x 32: the left leg's front is the right leg's front, mirrored. Slim or wide is told by the pixels
        auto const p = noise(64, 32);
        auto const c = classic(p);
        int const a = c.px[size_t(104 * 128 + 40)] != p.px[20 * 64 + 7] || c.slim;
        auto q = noise(64, 64);
        for (int y = 16; y < 32; ++y) for (int x = 54; x < 56; ++x) q.px[size_t(y * 64 + x)] = 0;
        int const b = !classic(q).slim || classic(noise(64, 64)).slim;
        std::printf("64 x 32: %s, slim / wide: %s\n", a ? "WRONG" : "right", b ? "WRONG" : "right");
        bad += a + b;
    }
    std::puts(bad ? "FAILED" : "all good");
    return bad;
}
