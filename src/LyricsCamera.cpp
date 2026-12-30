// Renderer Foundation - LyricsFlow port, spike S1 camera capture (see LyricsCamera.h). Original code.
// STAGED, UNVERIFIED IN GAME. Same world-camera test as SpatialCamera::onCamera (perspective projection, camera within
// 8 blocks of the local player's eyes) so the UI / item cameras are ignored.
#include "LyricsCamera.h"
#include "Panorama.h"
#include "LLShim.h"

#include <chrono>
#include <cmath>
#include <cstring>
#include <atomic>
#include <mutex>

#include <glm/glm.hpp>

#include "ll/api/memory/Hook.h"
#include "ll/api/service/Bedrock.h"

#include "mc/client/game/ClientInstance.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/deps/core/math/Matrix.h"
#include "mc/deps/renderer/Camera.h"
#include "mc/deps/renderer/MatrixStack.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/actor/Mob.h"
#include "mc/util/Timer.h"
#include "mc/client/options/IOptionRegistry.h"

#include <thread>

namespace rf::lyrics {
namespace {
std::mutex gMutex;
CameraSnap gSnap, gWorldSnap;   // the camera at the eye; the world's own (origin) camera as a stand-in
YouPose    gYou;                // where the game draws the local player this frame (wings / cape / halo anchor)
bool       gHooked = false;

int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::atomic<bool> gWanted{false};
std::atomic<bool> gUnderwaterCam{false};

// [Cosmetics tracking, 2026-12-30] (Novak: "a lot of the cosmetics have issues tracking and it shakes really bad when
// turning, especially the cape ... [the halo] moves weirdly when looking around in 3rd person".) The cape / wings /
// halo were anchored on a GUESS of where the game draws the body between two ticks (Bedrock Forge timed the ticks
// from the frames it saw them in; RF then carried that on by its speed, or rebuilt the position from the camera).
// Every miss of that guess moved the cloth against the body. The game's own blend factor is Timer::mAlpha, set once
// a frame by Timer::advanceTime: the hook below reads it there (a plain field, no virtual call - the virtual
// getFrameAlpha / getInterpolatedBodyRot read of 2026-11-18 crashed on 1.26.51's vtables), and onCamera blends the
// last two tick states with it exactly as the game does for the model it is about to draw.
std::atomic<std::thread::id> gCamThread{};      // the client's frame thread (the one the world camera is built on)
std::atomic<float>           gFrameAlpha{-1.f}; // Timer::mAlpha of this frame, -1 = not seen
std::atomic<uint32_t>        gTicks{0};         // client ticks counted by the same timer
std::atomic<void const*>     gTimer{nullptr};   // the timer we follow (the client has two: one pointer, so ticks are not counted twice)

void onCamera(mce::Camera& cam) {
    if (!gWanted.load(std::memory_order_relaxed)) return; // lyrics not drawing: touch nothing
    glm::mat4 const& P = *cam.projectionMatrixStack->top()._m;
    bool persp = std::fabs(P[3][3]) < 1e-4f && std::fabs(P[2][3]) > 0.5f && P[1][1] > 0.05f;
    if (!persp) return;
    // game reads first, outside the lock (lesson from cinematic 22bee91: no game calls under our locks)
    auto ci = ll::service::getClientInstance();
    if (!ci) return;
    auto* lp = ci->getLocalPlayer();
    if (!lp) return;
    Actor&    actor = *lp;
    // (2026-11-18: the per-frame pose read here - IClientInstance::getFrameAlpha + Actor::getInterpolatedBodyRot, both
    //  virtual - crashed the game in the graphics driver seconds after joining a world in Fancy, every time; the vtable
    //  slots in the headers don't match 1.26.51. Removed: the wings / cape / halo anchor is Bedrock Forge's own
    //  tick-interpolated pose (BfFxEvents v4) carried forward by its speed.)
    Vec3      feet  = actor.getFeetPos();
    glm::vec3 eye(feet.x, feet.y + 1.62f, feet.z);
    gCamThread.store(std::this_thread::get_id(), std::memory_order_relaxed);
    YouPose you;
    {   // the body as the game is about to draw it: the last two tick states, blended by the frame's own alpha
        static Vec3     pCur = feet, pPrev = feet;
        static float    bCur = 0, bPrev = 0, yCur = 0, yPrev = 0, xCur = 0, xPrev = 0;
        static uint32_t seenTick = 0; static bool init = false;
        float const al = gFrameAlpha.load(std::memory_order_relaxed);
        uint32_t const tk = gTicks.load(std::memory_order_relaxed);
        float body = 0; Vec2 rot{0, 0};
        bool ok = al >= 0.f && al <= 1.f;
        try { body = static_cast<Mob&>(actor).getYBodyRotation(); rot = actor.getRotation(); } catch (...) { ok = false; }
        if (ok) {
            if (!init || tk - seenTick > 3u) { pPrev = pCur = feet; bPrev = bCur = body; yPrev = yCur = rot.y; xPrev = xCur = rot.x; init = true; }
            else if (tk != seenTick) {   // a tick ran: what we held is the state before it (two ticks in one frame: the middle one is skipped, as the game skips it)
                pPrev = pCur; bPrev = bCur; yPrev = yCur; xPrev = xCur;
                pCur = feet; bCur = body; yCur = rot.y; xCur = rot.x;
            }
            seenTick = tk;
            float const dx = pCur.x - pPrev.x, dy = pCur.y - pPrev.y, dz = pCur.z - pPrev.z;
            if (dx * dx + dy * dy + dz * dz > 64.f) pPrev = pCur;                    // a teleport: no glide
            auto turn = [](float a, float b, float k) { return a + (std::fmod(b - a + 540.f, 360.f) - 180.f) * k; };   // the short way round
            you.valid = true;
            you.feet[0] = pPrev.x + (pCur.x - pPrev.x) * al; you.feet[1] = pPrev.y + (pCur.y - pPrev.y) * al; you.feet[2] = pPrev.z + (pCur.z - pPrev.z) * al;
            you.bodyYawDeg = turn(bPrev, bCur, al);
            you.headYawDeg = turn(yPrev, yCur, al);
            you.headPitchDeg = xPrev + (xCur - xPrev) * al;
            you.alpha = al;
            you.atMs = nowMs();
        }
    }
    if (you.valid) { std::lock_guard l(gMutex); gYou = you; }
    // [Third person, 2026-12-30] (Novak: "the halo flickers when you move the mouse ... looking straight down the halo
    // fully disappears".) In third person the game only refreshes the camera that stands behind you while the view is
    // changing; while it is still, the calls that keep coming are for a camera at your eye. Taking that one for the
    // view put the "camera" inside your head: everything anchored on you was drawn from the wrong place (or hidden as
    // first person) until the mouse moved again - on, off, on. The offset of the real camera from your eye is kept
    // (in the camera's own axes, so it turns with the view) and put back on whenever the call is the eye's.
    static glm::vec3 farLocal{0, 0, 0}, farFwd{0, 0, 1};
    static int64_t   farAt = 0;
    static bool      third = false;
    static int       lastOpt = 0;
    glm::vec3 const  ieye = you.valid ? glm::vec3(float(you.feet[0]), float(you.feet[1]) + 1.62f, float(you.feet[2])) : eye;
    auto rebuild = [&](glm::vec3 const& r3, glm::vec3 const& u3, glm::vec3 const& f3, glm::vec3& out) {
        int opt = lastOpt;
        try { opt = int(ci->getOptions().getPlayerViewPerspective()); } catch (...) {}
        int64_t const now = nowMs();
        if (opt == 0 && lastOpt != 0) third = false;                                   // F5 back to first person
        if (opt != 0 && farAt) third = true;
        // (a camera set by command does not show in the option: there, "still third person" holds until the view has
        //  turned and the far camera still did not come)
        if (third && opt == 0 && now - farAt > 400 && glm::dot(f3, farFwd) < 0.9998f) third = false;
        lastOpt = opt;
        if (third && farAt) out = ieye + r3 * farLocal.x + u3 * farLocal.y + f3 * farLocal.z;
    };
    glm::vec3 pos = *cam.mPosition;
    if (glm::length(pos - eye) >= 8.0f) { // not the camera at the eye
        // The world itself is drawn camera-relative: its camera sits at the origin and carries the real view. The
        // camera at the eye (the one used below) stops updating whenever the HUD is not drawn (F1, chat open, some
        // screens) - then the sky and the World FX pass lost their camera and vanished. Keep the origin camera as the
        // stand-in: its axes and projection, with the player's eye as the position.
        if (glm::length(pos) < 0.5f) {
            CameraSnap w;
            w.valid = true;
            glm::vec3 r2 = *cam.mRight, u2 = *cam.mUp, f2 = *cam.mForward;
            glm::vec3 wp = ieye;
            rebuild(r2, u2, f2, wp);
            w.pos[0] = wp.x; w.pos[1] = wp.y; w.pos[2] = wp.z;
            std::memcpy(w.right, &r2[0], sizeof w.right);
            std::memcpy(w.up, &u2[0], sizeof w.up);
            std::memcpy(w.forward, &f2[0], sizeof w.forward);
            std::memcpy(w.proj, &P[0][0], sizeof w.proj);
            w.fovYDeg = 2.0f * std::atan(1.0f / P[1][1]) * 57.2957795f;
            w.aspect  = P[1][1] / P[0][0];
            w.atMs    = nowMs();
            std::lock_guard l(gMutex);
            gWorldSnap = w;
        }
        return;
    }
    CameraSnap s;
    s.valid = true;
    glm::vec3 r = *cam.mRight, u = *cam.mUp, f = *cam.mForward;
    {
        glm::vec3 const off = pos - ieye;
        // (third pass: one or two frames at a time the wings / halo still dropped out - some other camera a step
        //  from the eye was being taken for the one behind you. The camera behind you stands a block or more away; a
        //  nearer one only counts when it lies the same way as the last real one - the game pulling the camera in
        //  against a wall.)
        glm::vec3 const loc(glm::dot(off, r), glm::dot(off, u), glm::dot(off, f));
        float const     len = glm::length(off), was = glm::length(farLocal);
        bool const      sameWay = farAt && was > 0.1f && len > 0.1f && glm::dot(loc, farLocal) / (len * was) > 0.9f;
        if (len > 1.0f || (len > 0.35f && sameWay)) { farLocal = loc; farFwd = f; farAt = nowMs(); third = true; }
        else rebuild(r, u, f, pos);
    }
    s.pos[0] = pos.x; s.pos[1] = pos.y; s.pos[2] = pos.z;
    std::memcpy(s.right, &r[0], sizeof s.right);
    std::memcpy(s.up, &u[0], sizeof s.up);
    std::memcpy(s.forward, &f[0], sizeof s.forward);
    std::memcpy(s.proj, &P[0][0], sizeof s.proj);
    s.fovYDeg = 2.0f * std::atan(1.0f / P[1][1]) * 57.2957795f;
    s.aspect  = P[1][1] / P[0][0];
    s.atMs    = nowMs();
    s.eyeCam  = true;
    std::lock_guard l(gMutex); // only plain data under the lock
    s.calls  = gSnap.calls + 1;
    s.chosen = gSnap.chosen + 1;
    gSnap    = s;
}
} // namespace

YouPose you() {
    std::lock_guard l(gMutex);
    return gYou;
}
CameraSnap camera() {
    std::lock_guard l(gMutex);
    int64_t const now = nowMs();
    if (gSnap.valid && now - gSnap.atMs <= 120) {
        // [Main Menu] the capture turns the view through the cube faces (with a 90 degree view) without turning the
        // player, and only the world's origin camera carries that: the sky and the World FX pass drawn from the eye
        // camera came out the same on every face of the menu panorama. While capturing, use the origin camera's axes
        // and projection. (Only then: other origin cameras - item previews - must never steer the sky in play.)
        // Under water the game narrows the view on the world's camera only: the glowing block outline and the other
        // World FX shapes were drawn a size too big and off the block. Same cure there.
        if ((rf::pano::capturing() || gUnderwaterCam.load(std::memory_order_relaxed)) && gWorldSnap.valid && now - gWorldSnap.atMs <= 120) {
            CameraSnap s = gSnap;
            std::memcpy(s.right, gWorldSnap.right, sizeof s.right);
            std::memcpy(s.up, gWorldSnap.up, sizeof s.up);
            std::memcpy(s.forward, gWorldSnap.forward, sizeof s.forward);
            std::memcpy(s.proj, gWorldSnap.proj, sizeof s.proj);
            s.fovYDeg = gWorldSnap.fovYDeg;
            s.aspect  = gWorldSnap.aspect;
            return s;
        }
        return gSnap;
    }
    if (gWorldSnap.valid && now - gWorldSnap.atMs <= 250) {   // the eye camera is stale: the HUD is hidden
        CameraSnap w = gWorldSnap;
        w.calls = gSnap.calls; w.chosen = gSnap.chosen;
        return w;
    }
    return gSnap;
}
} // namespace rf::lyrics

// the frame's alpha, where the game sets it (see gFrameAlpha)
LL_TYPE_INSTANCE_HOOK(RfFrameTimerHook, ll::memory::HookPriority::Low, Timer, &Timer::advanceTime, void, float preferredFrameStep) {
    origin(preferredFrameStep);
    using namespace rf::lyrics;
    if (std::this_thread::get_id() != gCamThread.load(std::memory_order_relaxed)) return;   // (the built-in server has timers of its own, on its thread)
    float const tps = this->mTicksPerSecond;
    if (tps < 19.f || tps > 21.f) return;
    void const* cur = gTimer.load(std::memory_order_relaxed);
    if (!cur) { gTimer.store(this, std::memory_order_relaxed); cur = this; }
    if (cur != this) return;
    gFrameAlpha.store(this->mAlpha, std::memory_order_relaxed);
    int const n = this->mTicks;
    if (n > 0) gTicks.fetch_add(uint32_t(n), std::memory_order_relaxed);
}

LL_TYPE_INSTANCE_HOOK(RfLyricsCameraHook, ll::memory::HookPriority::Low, mce::Camera, &mce::Camera::updateViewMatrixDependencies, void) {
    origin();
    rf::lyrics::onCamera(*this);
}

namespace rf::lyrics {
void installCamera() {
    if (gHooked) return;
    RfLyricsCameraHook::hook();
    RfFrameTimerHook::hook();
    gHooked = true;
}
void setCameraWanted(bool on) { gWanted.store(on, std::memory_order_relaxed); }
void setCameraUnderwater(bool on) { gUnderwaterCam.store(on, std::memory_order_relaxed); }
void uninstallCamera() {
    if (!gHooked) return;
    RfLyricsCameraHook::unhook();
    RfFrameTimerHook::unhook();
    gHooked = false;
}
} // namespace rf::lyrics
