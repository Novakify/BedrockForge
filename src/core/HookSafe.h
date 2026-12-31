// Bedrock Forge - hooking without freezing the game.
//
// LeviLamina installs a hook by suspending every other thread of the game, patching, and resuming them. While they are
// suspended the hooking thread allocates memory - and if one of the suspended threads was inside the heap (holding its
// lock) at that instant, the hooking thread waits for that lock forever and the other 100+ threads never wake: the
// game sits frozen with no CPU use and no crash report. Caught live on 2026-12-30 (the "main-menu freeze"): 118 of 124
// threads suspended, the hooking thread and three later ones parked on the heap's critical section, the main thread
// stopped inside RtlFreeHeap.
//
// HookHold takes the lock of every heap of the process BEFORE the hook call, so no thread can be suspended while it owns one; this
// thread already owns them (the locks are recursive), so its own allocations go through. Put one around every hook() /
// unhook() call that can run while the game is running.
#pragma once

extern "C" {
__declspec(dllimport) unsigned long __stdcall GetProcessHeaps(unsigned long count, void** heaps);
__declspec(dllimport) int __stdcall           HeapLock(void* heap);
__declspec(dllimport) int __stdcall           HeapUnlock(void* heap);
}

namespace bf {
// Every heap of the process, not only the default one: the stress test (hookstress, 2026-12-30) still froze with the
// default heap held - the hooking thread sat in RtlReAllocateHeap on another heap (the loader's, under its resource
// lookup) whose lock a suspended thread owned. Heaps without a lock (HEAP_NO_SERIALIZE) refuse HeapLock and are skipped.
struct HookHold {
    void*         heaps[256];
    bool          held[256];
    unsigned long n;
    HookHold() : n(GetProcessHeaps(256, heaps)) {
        if (n > 256) n = 0;   // more heaps than fit: the list was not filled in
        for (unsigned long i = 0; i < n; ++i) held[i] = heaps[i] && HeapLock(heaps[i]);
    }
    ~HookHold() {
        for (unsigned long i = n; i-- > 0;) if (held[i]) HeapUnlock(heaps[i]);
    }
    HookHold(HookHold const&)            = delete;
    HookHold& operator=(HookHold const&) = delete;
};
} // namespace bf
