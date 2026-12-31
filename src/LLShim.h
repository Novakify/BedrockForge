// Renderer Foundation - thin wrapper so files that include d3d12.h never include LeviLamina headers
// (LeviLamina's predefine header declares some D3D12 structs itself). See Notice.h.
#pragma once
#include <string>

namespace rf::ll_shim {
int  hook(void* target, void* detour, void** original);
void unhook(void* target, void* detour);
// Around any direct LeviLamina hook()/unhook() call (the LL_*_HOOK classes): holds the process heap's lock so no thread
// is suspended inside the heap while LeviLamina patches (see LLShim.cpp: the main-menu freeze).
struct HookHold {
    void*         heaps[256];
    bool          held[256];
    unsigned long n;
    HookHold();
    ~HookHold();
    HookHold(HookHold const&)            = delete;
    HookHold& operator=(HookHold const&) = delete;
};
void info(std::string const& msg);
void warn(std::string const& msg);
void error(std::string const& msg);
} // namespace rf::ll_shim
