// Renderer Foundation - GPU crash report (DRED), opt-in.
//
// Why: since 2026-11-13 the game sometimes dies inside the graphics driver (nvoglv64.dll, always the same game call),
// e.g. a few seconds after joining a world. That is the driver tripping over a GPU fault ("device removed") that
// happened earlier: the call that crashes is not the one at fault. D3D12's Device Removed Extended Data records which
// GPU work was running and which allocation a page fault hit - written to logs/rf_gpu_crash.txt.
//
// Off unless mods/RendererFoundation/config/Dred.txt exists (breadcrumbs cost a little CPU on every command list).
#include "Dred.h"
#include "LLShim.h"
#include <windows.h>
#include <d3d12.h>
#include <dbghelp.h>
#include <tlhelp32.h>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <algorithm>
#include <cstdio>
#include <mutex>
#include <chrono>

namespace rf::dred {
namespace {
namespace fs = std::filesystem;
std::atomic<bool>           gOn{false}, gReported{false};
std::atomic<ID3D12Device*>  gDev{nullptr};
PVOID                       gVeh = nullptr;

fs::path versionDir() {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    return fs::path(exe).parent_path();
}
std::string narrow(wchar_t const* w) {
    std::string s;
    if (!w) return "-";
    for (; *w; ++w) s += *w < 128 ? char(*w) : '?';
    return s;
}
std::string narrow(char const* c) { return c ? std::string(c) : std::string("-"); }

struct Crumb { void const* list; char const* what; unsigned long long a, b, c; long long ms; };
// per kind (the label's address): its last few, its count and when it last ran - so a kind that runs twice a frame cannot
// push the rare ones (a sky switch, a panel bind, a readback) out of the trail
struct Kind { char const* what = nullptr; Crumb last[6]{}; unsigned long long n = 0; };
constexpr int kKinds = 48;
Kind          gKinds[kKinds]{};
std::mutex    gCrumbMx;
std::atomic<int> gCloseNotes{0};
long long nowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
std::string stamp() {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    char b[40];
    std::snprintf(b, sizeof b, "%02d:%02d:%02d.%03d", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    return b;
}
void trail(std::ostringstream& o, void const* list, int) {   // every kind of RF GPU work: how often, how long ago, its last few
    std::lock_guard l(gCrumbMx);
    long long const now = nowMs();
    std::vector<Kind const*> v;
    for (auto const& k : gKinds) if (k.what) v.push_back(&k);
    std::sort(v.begin(), v.end(), [](Kind const* x, Kind const* y) { return x->last[(x->n - 1) % 6].ms < y->last[(y->n - 1) % 6].ms; });
    if (v.empty()) o << "  (RF recorded nothing yet)\n";
    for (Kind const* k : v) {
        o << "  " << k->what << ": " << k->n << " times, last " << (now - k->last[(k->n - 1) % 6].ms) << " ms ago\n";
        unsigned const m = unsigned(std::min<unsigned long long>(k->n, 6));
        for (unsigned i = 0; i < m; ++i) {
            Crumb const& c = k->last[(k->n - m + i) % 6];
            if (list && c.list != list && i + 1 < m) continue;
            o << "      -" << (now - c.ms) << " ms  list " << c.list << (c.list == list && list ? " (THIS list)" : "") << "  0x" << std::hex << c.a << " 0x" << c.b
              << " 0x" << c.c << std::dec << "\n";
        }
    }
}
// ---- safe mode (see Dred.h) ----
std::atomic<int>  gSafe{-1};          // -1: not read yet, 0 / 1
std::atomic<int>  gStreak{0};         // crashes in a row before this run
std::atomic<bool> gCrashNoted{false}, gCleanNoted{false};
long long         gRunStart = 0;
fs::path streakFile() { return versionDir() / "mods" / "RendererFoundation" / "config" / "GpuCrash.txt"; }
void readStreak() {
    int n = 0;
    if (std::ifstream in{streakFile()}; in) { std::string k; in >> k >> n; if (k != "streak") n = 0; }
    n = n < 0 ? 0 : n > 99 ? 99 : n;
    gStreak   = n;
    gRunStart = nowMs();
    int const safe = n >= 2 ? 1 : 0;
    gSafe = safe;
    if (safe)
        ll_shim::warn("[RF] SAFE MODE: the last " + std::to_string(n) + " runs lost the GPU device - the World FX pass and the glass replays are off for this run. "
                      "Ten clean minutes and the next run is a normal one (or delete config/GpuCrash.txt).");
}
void noteCrash() {   // once per run: this run counts as a crashed one
    if (gCrashNoted.exchange(true)) return;
    if (gSafe.load() < 0) readStreak();
    std::error_code ec;
    fs::create_directories(streakFile().parent_path(), ec);
    std::ofstream(streakFile()) << "streak " << gStreak.load() + 1 << "\n";
}
void noteCleanRun() {   // from check(), once: ten minutes without losing the device
    if (gCrashNoted.load() || gCleanNoted.load() || gSafe.load() < 0 || nowMs() - gRunStart < 600000) return;
    gCleanNoted = true;
    std::error_code ec;
    if (gSafe.load() == 1) std::ofstream(streakFile()) << "streak 1\n";   // a normal run next; one more crash and it is safe mode again
    else fs::remove(streakFile(), ec);
}
void write(std::string const& s) {
    std::error_code ec;
    fs::create_directories(versionDir() / "logs", ec);
    std::ofstream(versionDir() / "logs" / "rf_gpu_crash.txt", std::ios::app) << s << "\n";
}

void report(char const* why) {
    if (gReported.exchange(true)) return;
    noteCrash();
    ID3D12Device* dev = gDev.load();
    std::ostringstream o;
    o << stamp() << " Renderer Foundation GPU crash report (" << why << ")\n";
    if (!dev) { o << "no device\n"; }
    else {
        HRESULT const r = dev->GetDeviceRemovedReason();
        o << "device removed reason: 0x" << std::hex << unsigned(r) << std::dec << (r == S_OK ? " (not removed)" : "") << "\n";
        ID3D12DeviceRemovedExtendedData1* dred = nullptr;
        if (SUCCEEDED(dev->QueryInterface(IID_PPV_ARGS(&dred))) && dred) {
            D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT1 bc{};
            if (SUCCEEDED(dred->GetAutoBreadcrumbsOutput1(&bc))) {
                int n = 0, finished = 0;
                for (auto const* node = bc.pHeadAutoBreadcrumbNode; node && n < 64; node = node->pNext, ++n) {
                    UINT const done  = node->pLastBreadcrumbValue ? *node->pLastBreadcrumbValue : 0;
                    UINT const total = node->BreadcrumbCount;
                    if (done >= total) { ++finished; continue; }   // finished lists say nothing
                    o << "list '" << narrow(node->pCommandListDebugNameW) << "' queue '" << narrow(node->pCommandQueueDebugNameW) << "': " << done
                      << " of " << total << " ops done; next ops:";
                    for (UINT i = done; i < total && i < done + 12; ++i) o << " " << int(node->pCommandHistory[i]);
                    o << "\n";
                }
                o << "DRED breadcrumbs: " << n << " lists seen, " << finished << " of them finished\n";
            }
            D3D12_DRED_PAGE_FAULT_OUTPUT1 pf{};
            if (SUCCEEDED(dred->GetPageFaultAllocationOutput1(&pf))) {
                o << "page fault VA: 0x" << std::hex << pf.PageFaultVA << std::dec << "\n";
                int n = 0;
                for (auto const* a = pf.pHeadExistingAllocationNode; a && n < 16; a = a->pNext, ++n)
                    o << "  existing allocation at the VA: '" << narrow(a->ObjectNameW) << "' type " << int(a->AllocationType) << "\n";
                n = 0;
                for (auto const* a = pf.pHeadRecentFreedAllocationNode; a && n < 16; a = a->pNext, ++n)
                    o << "  recently FREED allocation at the VA: '" << narrow(a->ObjectNameW) << "' type " << int(a->AllocationType) << "\n";
            }
            dred->Release();
        } else o << "DRED not available (was it on before the device was made?)\n";
    }
    o << "RF's GPU work, by kind (least recent first):\n";
    trail(o, nullptr, 0);
    write(o.str());
}

LONG CALLBACK onException(EXCEPTION_POINTERS* e) {
    if (!e || !e->ExceptionRecord || e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || gReported.load()) return EXCEPTION_CONTINUE_SEARCH;
    HMODULE m = nullptr;
    char    name[MAX_PATH]{};
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCSTR>(e->ExceptionRecord->ExceptionAddress), &m) && m)
        GetModuleFileNameA(m, name, MAX_PATH);
    std::string const mod = name;
    if (mod.find("nv") == std::string::npos && mod.find("d3d12") == std::string::npos) return EXCEPTION_CONTINUE_SEARCH;   // only driver faults
    report(("access violation in " + mod).c_str());
    return EXCEPTION_CONTINUE_SEARCH;
}
} // namespace

void beforeDevice() {
    std::error_code ec;
    if (gOn.load() || !fs::exists(versionDir() / "mods" / "RendererFoundation" / "config" / "Dred.txt", ec)) return;
    using GetDbg_t = HRESULT(WINAPI*)(REFIID, void**);
    HMODULE d3d = GetModuleHandleW(L"d3d12.dll");
    if (!d3d) d3d = LoadLibraryW(L"d3d12.dll");
    auto get = d3d ? reinterpret_cast<GetDbg_t>(GetProcAddress(d3d, "D3D12GetDebugInterface")) : nullptr;
    ID3D12DeviceRemovedExtendedDataSettings* s = nullptr;
    if (!get || FAILED(get(IID_PPV_ARGS(&s))) || !s) { ll_shim::warn("[RF] GPU crash report: DRED settings not available"); return; }
    s->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
    s->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
    s->Release();
    gOn = true;
    ll_shim::info("[RF] GPU crash report on (config/Dred.txt): a driver crash writes logs/rf_gpu_crash.txt");
}
void crumb(void const* list, char const* what, unsigned long long a, unsigned long long b, unsigned long long c) {
    std::lock_guard l(gCrumbMx);
    for (auto& k : gKinds) {
        if (k.what && k.what != what) continue;
        k.what = what;
        k.last[k.n++ % 6] = {list, what, a, b, c, nowMs()};
        return;
    }
}
void closeFailed(void const* list, long hr) {
    noteCrash();   // executing this list removes the device: the run is lost from here
    if (gCloseNotes.fetch_add(1) >= 12) return;   // the first few say it all
    std::ostringstream o;
    o << stamp() << " a command list FAILED to Close (hr 0x" << std::hex << unsigned(hr) << std::dec << ", list " << list
      << "): an invalid call was recorded into it. RF's GPU work so far (THIS list marked):\n";
    trail(o, list, 0);
    if (ID3D12Device* dev = gDev.load()) o << "device removed reason now: 0x" << std::hex << unsigned(dev->GetDeviceRemovedReason()) << std::dec << "\n";
    write(o.str());
}
void watch(ID3D12Device* dev) {
    if (!dev) return;
    ID3D12Device* none = nullptr;
    if (gDev.compare_exchange_strong(none, dev)) dev->AddRef();
    if (!gVeh) gVeh = AddVectoredExceptionHandler(1, &onException);
}
bool safeMode() {
    if (gSafe.load() < 0) readStreak();
    return gSafe.load() == 1;
}
namespace {
// ---- hang report (see Dred.h) ----
std::atomic<long long>     gBeatMs{0};
std::atomic<unsigned long> gBeatTid{0};
std::atomic<bool>          gHangWatch{false};
using MiniDump_t = BOOL(WINAPI*)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION, PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);
MiniDump_t gMiniDump = nullptr;   // found when the watch starts: nothing is loaded at the moment of a hang
struct Frames { unsigned long tid; int n; unsigned long long pc[48]; };
// one thread's return addresses, read while it is suspended. No allocation and no C++ objects here: the thread may
// hold the heap, and a broken frame must not take the watcher down
int walkThread(HANDLE th, unsigned long long* pc, int max) {
    int n = 0;
    __try {
        CONTEXT c{};
        c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
        if (!GetThreadContext(th, &c)) return 0;
        while (n < max && c.Rip) {
            pc[n++] = c.Rip;
            DWORD64 base = 0;
            PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(c.Rip, &base, nullptr);
            if (!fn) {   // a leaf: the return address is on top of the stack
                c.Rip = *reinterpret_cast<DWORD64*>(c.Rsp);
                c.Rsp += 8;
                continue;
            }
            PVOID   handler = nullptr;
            DWORD64 frame   = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, fn, &c, &handler, &frame, nullptr);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return n;
}
std::string whereIs(unsigned long long pc) {
    HMODULE m = nullptr;
    char    b[96];
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(pc), &m) && m) {
        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(m, path, MAX_PATH);
        std::snprintf(b, sizeof b, "+0x%llx", pc - reinterpret_cast<unsigned long long>(m));
        return narrow(fs::path(path).filename().c_str()) + b;
    }
    std::snprintf(b, sizeof b, "0x%llx", pc);
    return b;
}
void writeHang(long long quietMs) {
    std::error_code ec;
    fs::path const dir = versionDir() / "mods" / "RendererFoundation" / "logs" / "hang";
    fs::create_directories(dir, ec);
    {   // the four newest reports stay
        std::vector<fs::path> old;
        for (auto const& e : fs::directory_iterator(dir, ec)) if (e.path().extension() == ".dmp") old.push_back(e.path());
        std::sort(old.begin(), old.end());
        for (size_t i = 0; i + 3 < old.size(); ++i) { fs::remove(old[i], ec); fs::path t = old[i]; t.replace_extension(".txt"); fs::remove(t, ec); }
    }
    SYSTEMTIME t{};
    GetLocalTime(&t);
    char name[64];
    std::snprintf(name, sizeof name, "rf_hang_%04d%02d%02d-%02d%02d%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    fs::path const base = dir / name;
    {
        std::ofstream o(base.string() + ".txt");
        o << "The game stopped drawing for " << quietMs / 1000 << " s while it was the window in front (" << stamp() << ").\n"
          << "last frame came from thread " << gBeatTid.load() << "; this report was written by thread " << GetCurrentThreadId() << "\n";
    }
    // 1. the dump first (threads, their stacks, the module list): if the stack list below gets stuck, this is on disk
    if (gMiniDump) {
        HANDLE f = CreateFileW((base.wstring() + L".dmp").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f != INVALID_HANDLE_VALUE) {
            BOOL const ok = gMiniDump(GetCurrentProcess(), GetCurrentProcessId(), f, MINIDUMP_TYPE(MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules), nullptr, nullptr, nullptr);
            CloseHandle(f);
            std::ofstream(base.string() + ".txt", std::ios::app) << (ok ? "dump written\n" : "dump failed\n");
        }
    }
    // 2. every thread's stack as module + offset (readable without a debugger)
    static Frames fr[256];
    int           count = 0;
    unsigned long const me = GetCurrentThreadId(), pid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        THREADENTRY32 e{};
        e.dwSize = sizeof e;
        for (BOOL more = Thread32First(snap, &e); more && count < 256; more = Thread32Next(snap, &e)) {
            if (e.th32OwnerProcessID != pid || e.th32ThreadID == me) continue;
            HANDLE th = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, e.th32ThreadID);
            if (!th) continue;
            if (SuspendThread(th) != DWORD(-1)) {
                fr[count].tid = e.th32ThreadID;
                fr[count].n   = walkThread(th, fr[count].pc, 48);
                ResumeThread(th);
                ++count;
            }
            CloseHandle(th);
        }
        CloseHandle(snap);
    }
    std::ostringstream o;
    for (int i = 0; i < count; ++i) {
        o << "\nthread " << fr[i].tid << (fr[i].tid == gBeatTid.load() ? "  (drew the last frame)" : "") << "\n";
        for (int k = 0; k < fr[i].n; ++k) o << "  " << whereIs(fr[i].pc[k]) << "\n";
    }
    std::ofstream(base.string() + ".txt", std::ios::app) << o.str();
    // (no line through the game's logger here: a frozen game may hold its lock - see the watchdog in Overlay.cpp)
}
DWORD WINAPI hangWatch(void*) {
    long long lastLoop = nowMs(), lastFront = 0;
    int       written = 0;
    bool      inStall = false;
    for (;;) {
        Sleep(1000);
        long long const now = nowMs();
        if (now - lastLoop > 5000) gBeatMs = now;   // this thread did not run either (the PC slept, a debugger): not a hang
        lastLoop = now;
        DWORD pid = 0;
        if (HWND fg = GetForegroundWindow()) GetWindowThreadProcessId(fg, &pid);
        if (pid == GetCurrentProcessId()) lastFront = now;
        long long const quiet = now - gBeatMs.load();
        if (quiet < 15000) { inStall = false; continue; }
        // backstop for the freeze watchdog in Overlay.cpp (that one only starts once the overlay has its window): a game
        // that has drawn nothing for 30 s in front of the player is ended here. Off with config/Watchdog.txt = "0".
        if (inStall && quiet > 30000 && now - lastFront < 20000) {
            bool off = false;
            if (std::ifstream in{versionDir() / "mods" / "RendererFoundation" / "config" / "Watchdog.txt"}; in) off = in.get() == '0';
            if (!off) TerminateProcess(GetCurrentProcess(), 0xF2EF);
        }
        // a hidden or covered game may stop drawing by itself: only a stall in front of the player counts
        if (inStall || written >= 2 || now - lastFront > 20000) continue;
        inStall = true;
        ++written;
        writeHang(quiet);
    }
}
void beat() {
    gBeatMs  = nowMs();
    gBeatTid = GetCurrentThreadId();
    if (!gHangWatch.exchange(true)) {
        if (HMODULE h = LoadLibraryW(L"dbghelp.dll")) gMiniDump = reinterpret_cast<MiniDump_t>(GetProcAddress(h, "MiniDumpWriteDump"));
        if (HANDLE t = CreateThread(nullptr, 0, &hangWatch, nullptr, 0, nullptr)) CloseHandle(t);
    }
}
} // namespace
void check() {
    beat();
    if (gSafe.load() < 0) readStreak();
    noteCleanRun();
    if (gReported.load()) return;
    ID3D12Device* dev = gDev.load();
    if (dev && dev->GetDeviceRemovedReason() != S_OK) report("device removed, seen at Present");
}
bool on() { return gOn.load(); }
} // namespace rf::dred
