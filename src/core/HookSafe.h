// Bedrock Forge - hooking without freezing the game.
//
// LeviLamina installs a hook by suspending every other thread of the game, patching, and resuming them. While they are
// suspended the hooking thread allocates memory - and if one of the suspended threads was inside the heap (holding its
// lock) at that instant, the hooking thread waits for that lock forever and the other 100+ threads never wake: the
// game sits frozen with no CPU use and no crash report. Caught live on 2026-12-30 (the "main-menu freeze"): 118 of 124
// threads suspended, the hooking thread and three later ones parked on the heap's critical section, the main thread
// stopped inside RtlFreeHeap.
//
// HookHold takes the process heap's lock BEFORE the hook call, so no thread can be suspended while it owns it; this
// thread already owns it (the lock is recursive), so its own allocations go through. Put one around every hook() /
// unhook() call that can run while the game is running.
#pragma once

extern "C" {
__declspec(dllimport) void* __stdcall GetProcessHeap();
__declspec(dllimport) int __stdcall   HeapLock(void* heap);
__declspec(dllimport) int __stdcall   HeapUnlock(void* heap);
}

namespace bf {
struct HookHold {
    void* heap;
    bool  held;
    HookHold() : heap(GetProcessHeap()), held(heap && HeapLock(heap)) {}
    ~HookHold() { if (held) HeapUnlock(heap); }
    HookHold(HookHold const&)            = delete;
    HookHold& operator=(HookHold const&) = delete;
};
} // namespace bf
