// Renderer Foundation - see LLShim.h, Notice.h.
#include "LLShim.h"

#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"

extern "C" {
__declspec(dllimport) void* __stdcall GetProcessHeap();
__declspec(dllimport) int __stdcall   HeapLock(void* heap);
__declspec(dllimport) int __stdcall   HeapUnlock(void* heap);
}

namespace rf::ll_shim {
namespace {
// [The main-menu freeze, caught live 2026-12-30] LeviLamina installs a hook by suspending every other thread of the
// game, patching, and resuming them - and allocates memory in between. The spatial panel's prewarm worker hooked
// PeekMessageW about 4 s into the game while the main thread was inside RtlFreeHeap: it was suspended holding the heap's
// lock, the worker waited for that lock forever, and 118 of the game's 124 threads stayed suspended. No CPU use, no
// crash report, the window "not responding" on the title screen (minidump: SpatialPanel prewarmTick -> ensureInputHooks
// -> installSourceHooks -> ll_shim::hook -> PreLoader -> RtlEnterCriticalSection).
// Taking the heap lock first means no thread can be suspended while it owns it; this thread owns it already (the lock
// is recursive), so the allocations inside the hook call go through.
struct HeapHold {
    void* heap;
    bool  held;
    HeapHold() : heap(GetProcessHeap()), held(heap && HeapLock(heap)) {}
    ~HeapHold() { if (held) HeapUnlock(heap); }
};
}
HookHold::HookHold() : heap(GetProcessHeap()), held(heap && HeapLock(heap)) {}
HookHold::~HookHold() { if (held) HeapUnlock(heap); }
int hook(void* target, void* detour, void** original) {
    HeapHold hold;
    return ll::memory::hook(target, detour, original, ll::memory::HookPriority::Normal);
}
void unhook(void* target, void* detour) {
    HeapHold hold;
    ll::memory::unhook(target, detour);
}
void info(std::string const& msg) { ll::mod::NativeMod::current()->getLogger().info("{}", msg); }
void warn(std::string const& msg) { ll::mod::NativeMod::current()->getLogger().warn("{}", msg); }
void error(std::string const& msg) { ll::mod::NativeMod::current()->getLogger().error("{}", msg); }
} // namespace rf::ll_shim
