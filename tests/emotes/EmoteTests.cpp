// Emote core test (Linux / any compiler, no game):  c++ -std=c++20 -Isrc tests/emotes/EmoteTests.cpp -o /tmp/t && /tmp/t
// Puts every slice where the pack's bones would put it (rotation, then offset, pivot 0, Bedrock's signs) and compares
// with the clip itself; also loads all clips of resources/emotes.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "client/EmoteCore.h"
using namespace bedrock_forge::client::emotes;

int main() {
    int    clips = 0;
    double worst = 0, jump = 0;
    for (auto const& e : std::filesystem::directory_iterator("resources/emotes")) {
        if (e.path().extension() != ".bfemote") continue;
        std::ifstream f(e.path(), std::ios::binary);
        std::ostringstream s; s << f.rdbuf();
        Clip c;
        if (!c.parse(s.str())) { std::printf("cannot read %s\n", e.path().string().c_str()); return 1; }
        ++clips;
        if (Clip bad; bad.parse(s.str().substr(0, s.str().size() - 7))) return 2;
        for (uint32_t k = 0; k < c.frames; k += 7)
            for (int i = 0; i < kSlices; ++i) {
                Slice const sl = c.at(k, i);
                auto const  b = toBone(sl, whereIs(i).part);
                float h[3]; restSize(whereIs(i).part, h);
                for (int corner = 0; corner < 8; ++corner) {
                    double const sx = corner & 1 ? .5 : -.5, sy = corner & 2 ? .5 : -.5, sz = corner & 4 ? .5 : -.5;
                    // clip: turn the sized box, move it
                    double const v[3] = {sx * sl.s[0], sy * sl.s[1], sz * sl.s[2]};
                    double n = 0; for (float q : sl.q) n += double(q) * q;
                    double const q[4] = {sl.q[0] / std::sqrt(n), sl.q[1] / std::sqrt(n), sl.q[2] / std::sqrt(n), sl.q[3] / std::sqrt(n)};
                    double const t[3] = {q[1] * v[2] - q[2] * v[1] + q[3] * v[0], q[2] * v[0] - q[0] * v[2] + q[3] * v[1], q[0] * v[1] - q[1] * v[0] + q[3] * v[2]};
                    double const p[3] = {v[0] + 2 * (q[1] * t[2] - q[2] * t[1]) + sl.p[0], v[1] + 2 * (q[2] * t[0] - q[0] * t[2]) + sl.p[1], v[2] + 2 * (q[0] * t[1] - q[1] * t[0]) + sl.p[2]};
                    // pack: file axes (x = its left, y up, z back), mirrored on x for the turn like Blockbench does
                    ::bf::figura::Mat4 m;
                    m.scale(b.scale.x, b.scale.y, b.scale.z);
                    m.rotateX(-b.rot.x); m.rotateY(-b.rot.y); m.rotateZ(b.rot.z);
                    auto const r = m.apply({-sx * h[0], sz * h[2], sy * h[1]});
                    double const file[3] = {-r.x + b.pos.x, r.y + b.pos.y, r.z + b.pos.z};
                    worst = std::max({worst, std::abs(file[0] - p[0]), std::abs(file[1] - p[2]), std::abs(file[2] - p[1])});
                }
            }
        Pose last = c.repeating(0); // no jump anywhere, also where the dance starts again
        double top = 0, seam = 0;
        for (double t = 1 / 120.0; t < c.seconds() * 2.2; t += 1 / 120.0) {
            Pose const p = c.repeating(t);
            double d = 0;
            for (int i = 0; i < kSlices; ++i) for (int k = 0; k < 3; ++k) d = std::max(d, double(std::abs(p[size_t(i)].p[k] - last[size_t(i)].p[k])));
            double const u = std::fmod(t, c.loops ? c.seconds() : c.seconds() - std::min(0.35, c.seconds() * 0.25));
            (u < 0.36 && t > 1 ? seam : top) = std::max(u < 0.36 && t > 1 ? seam : top, d);
            last = p;
        }
        std::printf("%-12s %5.1f s  fastest slice %.2f px per 1/120 s, over the restart %.2f\n", e.path().stem().string().c_str(), c.seconds(), top, seam);
        jump = std::max(jump, seam);
    }
    std::printf("%d clips, bones vs clip: worst corner %.4f px\n", clips, worst);
    return clips == 16 && worst < 0.02 ? 0 : 3;
}
