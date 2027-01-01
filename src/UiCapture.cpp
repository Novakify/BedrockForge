// Renderer Foundation - Spatial GUI M0 capture spike (see UiCapture.h). Original code for Renderer Foundation.
#include <chrono>
#include "Panorama.h"
#include "UiCapture.h"
#include "Dred.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <imgui.h>

#include "LLShim.h"
#include "Options.h"
#include "LyricsPass.h"
#include "SkyPass.h"
#include "SpatialPanel.h"
#include "GlassArmor.h"
#include "WorldFx.h"

namespace rf::uicapture {
namespace {
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

uint64_t fnv1a(void const* p, size_t n) {
    auto     b = static_cast<uint8_t const*>(p);
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; ++i) {
        h ^= b[i];
        h *= 0x100000001b3ull;
    }
    return h;
}

std::string hex64(uint64_t v) {
    char b[24];
    snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(v));
    return b;
}

fs::path gConfigDir, gOutDir;
std::unordered_map<uint64_t, std::string> gUiHashes; // FNV-1a 64 of a vanilla UI pixel shader -> "group material/pass platform"

// ---------------------------------------------------------------- shared state (gMutex)
std::mutex gMutex;
std::unordered_map<ID3D12PipelineState*, std::string const*>        gUiPso;   // tagged UI pipelines
std::unordered_map<uint64_t, std::pair<size_t, uint32_t>>           gSeenPs;  // every PS hash -> (size, PSOs)
std::unordered_map<SIZE_T, ID3D12Resource*>                         gRtvRes;  // RTV descriptor -> resource (not owned)
std::unordered_map<ID3D12GraphicsCommandList*, SIZE_T>              gListRt0; // while watching: list -> bound RT0
std::unordered_map<ID3D12GraphicsCommandList*, ID3D12PipelineState*> gListPso; // while watching: list -> current PSO
std::atomic<long> gPsoCreated{0}, gPsoUi{0}, gPsoStream{0};

// M0.5: RTV handle resolution beyond CreateRenderTargetView
struct HeapInfo {
    ID3D12DescriptorHeap*      heap = nullptr; // not owned
    D3D12_DESCRIPTOR_HEAP_TYPE type{};
    SIZE_T                     start = 0;
    UINT                       count = 0, inc = 0, flags = 0, order = 0;
    UINT64                     gpuStart = 0; // shader-visible heaps only
};
std::vector<HeapInfo>                                            gHeaps;      // every heap created while hooked
std::unordered_map<SIZE_T, ID3D12Resource*>                      gRtvGuess;   // handle -> resource guessed from barriers
std::unordered_map<ID3D12GraphicsCommandList*, ID3D12Resource*>  gListLastRt; // while watching: last resource barriered INTO render-target state
std::unordered_map<ID3D12GraphicsCommandList*, std::unordered_map<ID3D12Resource*, UINT>> gListResState; // while watching: last StateAfter per resource
std::atomic<long> gRtvCreated{0}, gRtvCopied{0}, gCopyCalls{0}, gHeapsRtv{0};
std::atomic<UINT> gRtvInc{0};
// M0.5b: handles made before RF hooked (the swap-chain RTVs) are learned at Present: during the tracking frames, a frame
// whose UI draws all used ONE unknown handle maps that handle to the back buffer presented at the end of that frame.
std::unordered_map<SIZE_T, long> gFrameUnknownUi; // this frame: unknown RT0 handle -> UI draws
long                             gFrameUiDraws = 0, gLearned = 0;
int                              gTrackFrames  = 0;
thread_local bool                gInSnapshot   = false; // our own barriers/copies inside snapshot() must not re-enter the hooks (gMutex is held)
std::vector<std::string>         gLearnLog;
// M1 panel redirect
std::unordered_set<SIZE_T>                                   gBbHandles;   // RTV handles known to be swap-chain buffers
std::unordered_set<ID3D12Resource*>                          gBbRes;       // the swap chain's buffers, as seen at Present
std::atomic<long>                                            gBbForgot{0};
std::unordered_map<ID3D12GraphicsCommandList*, SIZE_T>       gListDsv;     // list -> bound DSV (0 = none)
std::unordered_set<ID3D12GraphicsCommandList*>               gListOnPanel; // lists currently bound to the panel target
std::unordered_set<ID3D12GraphicsCommandList*>               gListUi;      // lists that drew UI this frame (their re-binds of a back buffer stay on the panel)
std::atomic<long>                                            gSparedBinds{0}; // back-buffer binds of lists with no UI this frame, left alone
std::atomic_bool                                             gFrameRedirect{false}, gLearnOnly{false};
bool panelActive();
// Who receives the redirected UI this frame: the Spatial GUI panel / Cinematic scene or, when neither is up, the
// LyricsFlow "under the HUD" pass (spike S2, opt-in). Same mechanism, different target.
bool   redirectWanted() { return rf::panel::wantRedirect() || rf::lyrics::wantRedirect(); }
size_t redirectRtv() { return rf::panel::wantRedirect() ? rf::panel::targetRtv() : rf::lyrics::targetRtv(); }
void   redirectNoted() {
    if (rf::panel::wantRedirect()) rf::panel::noteRedirected();
    else rf::lyrics::noteRedirected();
}
void callOmSet(ID3D12GraphicsCommandList* list, UINT n, D3D12_CPU_DESCRIPTOR_HANDLE const* rts, BOOL single,
               D3D12_CPU_DESCRIPTOR_HANDLE const* ds);

enum State : int { Idle = 0, Tracking = 1, Capturing = 2 };
std::atomic<int>  gState{Idle};
std::atomic_bool  gRequest{false}, gTookA{false};
int               gCaptureFrames = 0;

struct Result {
    long                         uiDraws = 0;
    std::string                  firstUi;            // material of the first UI draw
    std::vector<ID3D12Resource*> uiTargets;          // distinct RT0 seen by UI draws
    std::vector<std::string>     uiTargetDescs;
    long                         uiDrawsNoTarget = 0; // UI draws whose RT0 wasn't known
    ComPtr<ID3D12Resource>       snapA;
    ID3D12Resource*              srcA = nullptr;      // not owned, only compared
    D3D12_RESOURCE_DESC          descA{};
    std::string                  noteA;
    std::string                  srcAHow;            // "created" / "copied" / "barrier guess"
    long                         uiDrawsGuessed = 0; // UI draws resolved via the barrier guess
    std::vector<std::pair<SIZE_T, long>> unknown;    // distinct unknown RT0 handles -> UI draws
} gRes;

// "heap #3 RTV non-shader-visible start 0x.. count 64, slot 5" or why not
std::string heapOf(SIZE_T h) {
    for (auto const& hi : gHeaps)
        if (hi.inc && h >= hi.start && h < hi.start + SIZE_T(hi.count) * hi.inc) {
            static char const* kT[] = {"CBV_SRV_UAV", "SAMPLER", "RTV", "DSV"};
            SIZE_T off = h - hi.start;
            return "heap #" + std::to_string(hi.order) + " " + (int(hi.type) < 4 ? kT[hi.type] : "type?") +
                   ((hi.flags & D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE) ? " shader-visible" : "") + " start 0x" +
                   hex64(hi.start) + " count " + std::to_string(hi.count) + " inc " + std::to_string(hi.inc) + ", slot " +
                   std::to_string(off / hi.inc) + (off % hi.inc ? " (MISALIGNED +" + std::to_string(off % hi.inc) + ")" : "");
        }
    return "NOT in any heap created while hooked (heap made before RF's hooks?)";
}
std::string gStatus = "idle", gVerdict;

std::string fmtName(DXGI_FORMAT f) {
    switch (f) {
    case DXGI_FORMAT_R8G8B8A8_UNORM: return "R8G8B8A8_UNORM";
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return "R8G8B8A8_UNORM_SRGB";
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: return "R8G8B8A8_TYPELESS";
    case DXGI_FORMAT_B8G8R8A8_UNORM: return "B8G8R8A8_UNORM";
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return "B8G8R8A8_UNORM_SRGB";
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: return "B8G8R8A8_TYPELESS";
    case DXGI_FORMAT_B8G8R8X8_UNORM: return "B8G8R8X8_UNORM";
    case DXGI_FORMAT_R10G10B10A2_UNORM: return "R10G10B10A2_UNORM";
    case DXGI_FORMAT_R10G10B10A2_TYPELESS: return "R10G10B10A2_TYPELESS";
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return "R16G16B16A16_FLOAT";
    case DXGI_FORMAT_R11G11B10_FLOAT: return "R11G11B10_FLOAT";
    default: return "format " + std::to_string(int(f));
    }
}

std::string descStr(D3D12_RESOURCE_DESC const& d) {
    return std::to_string(d.Width) + "x" + std::to_string(d.Height) + " " + fmtName(d.Format) + " samples " +
           std::to_string(d.SampleDesc.Count) + " mips " + std::to_string(d.MipLevels) + " array " +
           std::to_string(d.DepthOrArraySize) + (d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D ? "" : " (not 2D)");
}

// ---------------------------------------------------------------- snapshot A (game thread, inside the game's list)
void snapshot(ID3D12GraphicsCommandList* list, ID3D12Resource* rt) {
    D3D12_RESOURCE_DESC d = rt->GetDesc();
    gRes.srcA  = rt;
    gRes.descA = d;
    gTookA     = true; // one attempt only, whatever happens below
    if (d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.SampleDesc.Count != 1) {
        gRes.noteA = "first UI target is not a plain 2D texture (" + descStr(d) + "), not copied";
        return;
    }
    ComPtr<ID3D12Device> dev;
    if (FAILED(rt->GetDevice(IID_PPV_ARGS(&dev)))) { gRes.noteA = "GetDevice failed"; return; }
    D3D12_RESOURCE_DESC sd = d;
    sd.MipLevels           = 1;
    sd.DepthOrArraySize    = 1;
    sd.Flags               = D3D12_RESOURCE_FLAG_NONE;
    sd.Alignment           = 0;
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    HRESULT hr = dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &sd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                              IID_PPV_ARGS(&gRes.snapA));
    if (FAILED(hr)) { gRes.noteA = "CreateCommittedResource failed hr=" + hex64(uint32_t(hr)); return; }
    D3D12_RESOURCE_BARRIER b{};
    b.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource   = rt;
    b.Transition.Subresource = 0;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    b.Transition.StateAfter  = D3D12_RESOURCE_STATE_COPY_SOURCE;
    list->ResourceBarrier(1, &b);
    D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
    dst.pResource        = gRes.snapA.Get();
    dst.Type             = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.SubresourceIndex = 0;
    src.pResource        = rt;
    src.Type             = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    src.SubresourceIndex = 0;
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    list->ResourceBarrier(1, &b);
    gRes.noteA = "copied";
}

// A fault here must not take the game down: give up on this capture instead.
bool safeSnapshotInner(ID3D12GraphicsCommandList* list, ID3D12Resource* rt) {
    __try {
        snapshot(list, rt);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gTookA = true;
        return false;
    }
}
bool safeSnapshot(ID3D12GraphicsCommandList* list, ID3D12Resource* rt) {
    gInSnapshot = true;
    bool ok     = safeSnapshotInner(list, rt);
    gInSnapshot = false;
    return ok;
}

std::atomic<long> gLeakUi{0}, gLeakOther{0}, gLeakFrames{0}, gLeakFrameNow{0}, gPanelUiDraws{0};
std::atomic<long> gLastFrameUiDraws{0}; // UI draws that went to the panel target in the last finished frame
long gDrawHist[256] = {}; int gDrawHistN = 0;
void onDraw(ID3D12GraphicsCommandList* list) {
    std::lock_guard l(gMutex);
    auto p = gListPso.find(list);
    bool isUi = p != gListPso.end() && gUiPso.count(p->second);
    // flicker diagnostics: a draw that reaches the screen while the UI is meant to go to the panel target
    if (rf::panel::enabled() && !gListOnPanel.count(list))
        if (auto lt = gListRt0.find(list); lt != gListRt0.end() && gBbHandles.count(lt->second)) {
            if (isUi && !rf::panel::wantRedirect()) { ++gLeakUi; gLeakFrameNow = 1; }
            else if (!isUi && gFrameRedirect.load(std::memory_order_relaxed)) { ++gLeakOther; gLeakFrameNow = 1; }
        }
    if (p == gListPso.end()) return;
    auto u = gUiPso.find(p->second);
    if (u == gUiPso.end()) return;
    // M1 panel: first UI draw on a back buffer -> clear the panel target and bind it for the rest of the frame
    if (redirectWanted() && !gListOnPanel.count(list))
        if (auto lt = gListRt0.find(list); lt != gListRt0.end() && gBbHandles.count(lt->second)) {
            D3D12_CPU_DESCRIPTOR_HANDLE h{redirectRtv()};
            if (!gFrameRedirect.exchange(true)) {
                gInSnapshot = true; // its barriers / copy go to our hooks too: they must not lock gMutex again
                rf::panel::beforeUiClear(list);
                gInSnapshot = false;
                float const clear[4] = {0, 0, 0, 0};
                list->ClearRenderTargetView(h, clear, 0, nullptr);
            }
            auto                        ds = gListDsv.find(list);
            D3D12_CPU_DESCRIPTOR_HANDLE d{ds != gListDsv.end() ? ds->second : 0};
            callOmSet(list, 1, &h, FALSE, d.ptr ? &d : nullptr);
            gListOnPanel.insert(list);
        }
    if (gListOnPanel.count(list)) { redirectNoted(); ++gPanelUiDraws; gListUi.insert(list); }
    if (gState.load(std::memory_order_relaxed) == Idle) return;
    if (gState.load(std::memory_order_relaxed) == Tracking) {
        ++gFrameUiDraws;
        if (auto lt = gListRt0.find(list); lt != gListRt0.end() && !gRtvRes.count(lt->second)) ++gFrameUnknownUi[lt->second];
        return;
    }
    ++gRes.uiDraws;
    ID3D12Resource* rt = nullptr;
    char const*     how = "created";
    auto            lt  = gListRt0.find(list);
    if (lt != gListRt0.end()) {
        if (auto r = gRtvRes.find(lt->second); r != gRtvRes.end()) rt = r->second;
        else if (auto g = gRtvGuess.find(lt->second); g != gRtvGuess.end()) {
            // only trust the guess while this list's last barrier left it in RENDER_TARGET state (snapshot relies on it)
            auto ls = gListResState.find(list);
            if (ls != gListResState.end())
                if (auto st = ls->second.find(g->second); st != ls->second.end() && (st->second & D3D12_RESOURCE_STATE_RENDER_TARGET)) {
                    rt  = g->second;
                    how = "barrier guess";
                    ++gRes.uiDrawsGuessed;
                }
        }
    }
    if (rt && std::string(how) == "barrier guess") { // report only: the M0.5 run showed guesses pick the wrong target
        if (std::find(gRes.uiTargets.begin(), gRes.uiTargets.end(), rt) == gRes.uiTargets.end()) {
            gRes.uiTargets.push_back(rt);
            gRes.uiTargetDescs.push_back(descStr(rt->GetDesc()) + "  first UI material: " + *u->second + "  (barrier GUESS, not copied)");
        }
        rt = nullptr;
    }
    if (!rt) {
        ++gRes.uiDrawsNoTarget;
        SIZE_T h  = lt != gListRt0.end() ? lt->second : 0;
        auto   it = std::find_if(gRes.unknown.begin(), gRes.unknown.end(), [&](auto& e) { return e.first == h; });
        if (it != gRes.unknown.end()) ++it->second;
        else if (gRes.unknown.size() < 16) gRes.unknown.push_back({h, 1});
        return;
    }
    if (std::find(gRes.uiTargets.begin(), gRes.uiTargets.end(), rt) == gRes.uiTargets.end()) {
        gRes.uiTargets.push_back(rt);
        gRes.uiTargetDescs.push_back(descStr(rt->GetDesc()) + "  first UI material: " + *u->second + "  (resolved: " + how + ")");
    }
    if (gTookA) return;
    gRes.firstUi = *u->second;
    gRes.srcAHow = how;
    if (!safeSnapshot(list, rt)) gRes.noteA = "fault while copying (SEH), capture abandoned";
}

// ---------------------------------------------------------------- hooks
using CreateGps_t  = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, D3D12_GRAPHICS_PIPELINE_STATE_DESC const*, REFIID, void**);
using CreatePs_t   = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, void const*, REFIID, void**);
using CreateRtv_t  = void(STDMETHODCALLTYPE*)(ID3D12Device*, ID3D12Resource*, D3D12_RENDER_TARGET_VIEW_DESC const*, D3D12_CPU_DESCRIPTOR_HANDLE);
using SetPso_t     = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12PipelineState*);
using OmSet_t      = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, D3D12_CPU_DESCRIPTOR_HANDLE const*, BOOL,
                                          D3D12_CPU_DESCRIPTOR_HANDLE const*);
using Draw_t       = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, UINT);
using DrawIdx_t    = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, INT, UINT);
using CreateHeap_t = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, D3D12_DESCRIPTOR_HEAP_DESC const*, REFIID, void**);
using CopyDescs_t  = void(STDMETHODCALLTYPE*)(ID3D12Device*, UINT, D3D12_CPU_DESCRIPTOR_HANDLE const*, UINT const*, UINT,
                                             D3D12_CPU_DESCRIPTOR_HANDLE const*, UINT const*, D3D12_DESCRIPTOR_HEAP_TYPE);
using CopySimple_t = void(STDMETHODCALLTYPE*)(ID3D12Device*, UINT, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_CPU_DESCRIPTOR_HANDLE,
                                             D3D12_DESCRIPTOR_HEAP_TYPE);
using Barrier_t    = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, D3D12_RESOURCE_BARRIER const*);
using Topo_t       = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, D3D12_PRIMITIVE_TOPOLOGY);
using SetVb_t      = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, D3D12_VERTEX_BUFFER_VIEW const*);
using SetHeaps_t   = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, ID3D12DescriptorHeap* const*);
using SetRootSig_t = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12RootSignature*);
using SetTable_t   = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, D3D12_GPU_DESCRIPTOR_HANDLE);
using SetConst_t   = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT);
using SetConsts_t  = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, void const*, UINT);
using SetAddr_t    = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, D3D12_GPU_VIRTUAL_ADDRESS);
using SetIb_t      = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, D3D12_INDEX_BUFFER_VIEW const*);
using Close_t      = HRESULT(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*);
using CreateDsv_t  = void(STDMETHODCALLTYPE*)(ID3D12Device*, ID3D12Resource*, D3D12_DEPTH_STENCIL_VIEW_DESC const*, D3D12_CPU_DESCRIPTOR_HANDLE);
using CreateRs_t   = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, UINT, void const*, SIZE_T, REFIID, void**);
using CreateSrv_t  = void(STDMETHODCALLTYPE*)(ID3D12Device*, ID3D12Resource*, D3D12_SHADER_RESOURCE_VIEW_DESC const*, D3D12_CPU_DESCRIPTOR_HANDLE);
constexpr int kHooks = 28; // 13..20: graphics root state (LyricsFlow "My picture" in place of the sky)
void*         gTgt[kHooks]{};
void*         gDet[kHooks]{};
void*         gOrig[kHooks]{};
bool          gInstalled = false;

void callOmSet(ID3D12GraphicsCommandList* list, UINT n, D3D12_CPU_DESCRIPTOR_HANDLE const* rts, BOOL single,
               D3D12_CPU_DESCRIPTOR_HANDLE const* ds) {
    reinterpret_cast<OmSet_t>(gOrig[4])(list, n, rts, single, ds);
}

// Spatial GUI M1 v0.12: UI pipelines blend colour with SRC_ALPHA / INV_SRC_ALPHA but leave the alpha channel to
// whatever the game set; drawn into the panel's transparent target that loses coverage (dark UI pixels end up nearly
// transparent and the world shows through: washed-out panel). Make UI pipelines accumulate alpha as "over"
// (ONE / INV_SRC_ALPHA) so the target holds proper premultiplied colour + coverage. The swap chain ignores alpha,
// so the flat UI looks the same.
std::atomic<long> gUiAlphaFixed{0};
// Every cache keyed by a pipeline's address (UI tag, sky kind, Actor / item description, our glass pipelines, the World FX
// class) must forget the address when the game creates a pipeline there: the old pipeline is gone. A resource-pack
// reload (joining or leaving a server) destroys and rebuilds all of them, and the new ones land on old addresses -
// 2026-11-18: the driver hung ("badly formed commands") on the world load after the Hive, and on some Hive joins.
void forgetPsoAt(void* created) {
    ID3D12PipelineState* pso = nullptr;
    if (FAILED(static_cast<IUnknown*>(created)->QueryInterface(IID_PPV_ARGS(&pso))) || !pso) return;
    rf::glassarmor::forgetPso(pso);
    rf::sky::forgetPso(pso);
    rf::worldfx::forgetPso(pso);
    {
        std::lock_guard l(gMutex);
        gUiPso.erase(pso);
    }
    pso->Release();   // only used as a key
}
HRESULT STDMETHODCALLTYPE createGpsHook(ID3D12Device* d, D3D12_GRAPHICS_PIPELINE_STATE_DESC const* desc, REFIID riid, void** out) {
    D3D12_GRAPHICS_PIPELINE_STATE_DESC patched;
    if (desc && desc->PS.pShaderBytecode && desc->PS.BytecodeLength) {
        uint64_t h    = fnv1a(desc->PS.pShaderBytecode, desc->PS.BytecodeLength);
        bool     isUi = false;
        {
            std::lock_guard l(gMutex);
            isUi = gUiHashes.count(h) != 0;
        }
        if (isUi) {
            patched     = *desc;
            bool change = false;
            UINT n      = patched.BlendState.IndependentBlendEnable ? 8u : 1u;
            for (UINT i = 0; i < n; ++i) {
                auto& rt = patched.BlendState.RenderTarget[i];
                if (!rt.BlendEnable || rt.LogicOpEnable) continue;
                rt.SrcBlendAlpha  = D3D12_BLEND_ONE;
                rt.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
                rt.BlendOpAlpha   = D3D12_BLEND_OP_ADD;
                rt.RenderTargetWriteMask |= D3D12_COLOR_WRITE_ENABLE_ALPHA;
                change = true;
            }
            if (change) {
                desc = &patched;
                ++gUiAlphaFixed;
            }
        }
    }
    auto const tPso = std::chrono::steady_clock::now();
    HRESULT hr = reinterpret_cast<CreateGps_t>(gOrig[0])(d, desc, riid, out);
    if (auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - tPso).count(); ms > 60)
        ll_shim::warn("[RF] slow pipeline build (" + std::to_string(ms) + " ms) on thread " + std::to_string(GetCurrentThreadId()));
    if (SUCCEEDED(hr) && out && *out) forgetPsoAt(*out);   // before anything is noted about the new pipeline
    if (SUCCEEDED(hr) && desc && out && *out && desc->PS.pShaderBytecode && desc->PS.BytecodeLength) {
        ++gPsoCreated;
        uint64_t h = fnv1a(desc->PS.pShaderBytecode, desc->PS.BytecodeLength);
        { // Glass Armor M0 probe: note every pipeline (hashes, VS output signature, formats)
            ID3D12PipelineState* gp = nullptr;
            if (SUCCEEDED(static_cast<IUnknown*>(*out)->QueryInterface(IID_PPV_ARGS(&gp))) && gp) {
                rf::glassarmor::notePso(gp, *desc, h);
                rf::sky::notePsoRoot(gp, desc->pRootSignature);
                gp->Release(); // only used as a key
            }
        }
        std::lock_guard l(gMutex);
        auto& s = gSeenPs[h];
        s.first = desc->PS.BytecodeLength;
        ++s.second;
        if (int sk = rf::sky::kindOfHash(h)) { // LyricsFlow sky stage 2: Bedrock's Sky / Stars / SunMoon / Clouds
            ID3D12PipelineState* pso = nullptr;
            if (SUCCEEDED(static_cast<IUnknown*>(*out)->QueryInterface(IID_PPV_ARGS(&pso))) && pso) {
                rf::sky::notePso(pso, sk, *desc);
                pso->Release();
            }
        }
        if (auto it = gUiHashes.find(h); it != gUiHashes.end()) {
            ID3D12PipelineState* pso = nullptr;
            if (SUCCEEDED(static_cast<IUnknown*>(*out)->QueryInterface(IID_PPV_ARGS(&pso))) && pso) {
                gUiPso[pso] = &it->second;
                pso->Release(); // only used as a key
                ++gPsoUi;
            }
        }
    }
    return hr;
}
HRESULT STDMETHODCALLTYPE createStreamPsoHook(ID3D12Device* d, void const* desc, REFIID riid, void** out) {
    ++gPsoStream; // pipeline-state streams aren't parsed in M0; a non-zero count means UI PSOs may be missed
    HRESULT const hr = reinterpret_cast<CreatePs_t>(gOrig[1])(d, desc, riid, out);
    if (SUCCEEDED(hr) && out && *out) forgetPsoAt(*out);
    return hr;
}
void STDMETHODCALLTYPE createRtvHook(ID3D12Device* d, ID3D12Resource* res, D3D12_RENDER_TARGET_VIEW_DESC const* desc,
                                     D3D12_CPU_DESCRIPTOR_HANDLE h) {
    reinterpret_cast<CreateRtv_t>(gOrig[2])(d, res, desc, h);
    rf::glassarmor::tagAlive(res);   // watched: World FX checks it is still alive before using it
    std::lock_guard l(gMutex);
    ++gRtvCreated;
    if (res) gRtvRes[h.ptr] = res;
    else gRtvRes.erase(h.ptr);
    gRtvGuess.erase(h.ptr);
    // a view of something else was made at a handle we learned as "the back buffer" (the game reuses its RTV slots
    // when it rebuilds its targets - a resource-pack reload on joining / leaving a server): it is not the screen any more
    if (gBbHandles.count(h.ptr) && !gBbRes.count(res)) { gBbHandles.erase(h.ptr); ++gBbForgot; }
}
// ---------------------------------------------------------------- lock-free per-list sky state
// The VV sky injection runs on RenderDragon's recording threads tens of thousands of times a
// frame (one setPso + draw per sky-candidate). Taking gMutex there serialized the whole
// multithreaded command recording - the single biggest reason our stack ran slower than a
// hookless client with the aurora on. The sky only needs two things per list: the current PSO
// (and its sky kind) and the current IA (topology + vertex buffers). Keep those in a per-list
// SkyLS reached through a tiny thread-local cache, so the hot path never locks: a list is
// recorded by one thread at a time and setPso/setTopo/setVb/draw run in order on that thread,
// so plain fields are safe. SkyLS objects are never freed (a cached pointer would dangle) -
// a retired list just leaves an unused slot, which is cheap.
struct ListIa {
    bool                     haveTopo = false;
    D3D12_PRIMITIVE_TOPOLOGY topo{};
    UINT                     nVb = 0;
    D3D12_VERTEX_BUFFER_VIEW vb[8]{};
};
struct SkyLS {
    ID3D12PipelineState* pso  = nullptr;
    int                  kind = -1; // cached rf::sky::kindOf(pso); -1 = not yet computed for pso
    ListIa               ia;
    size_t               rt = 0, ds = 0; // the targets the game bound on this list in this recording
    bool                 bound = false;  // ... and that it did (a reset list keeps nothing)
    bool                 terr  = false;  // blocks were drawn on this list since its targets / last depth clear
    int                  rate  = 0;      // the coarse shading rate we set on this list for block draws (0 = none)
    ID3D12PipelineState* late  = nullptr; // Living Sky owed to this list: the game's sky pipeline it was deferred from
    bool                 lateTerr = false; // ... and blocks have been drawn on the list since then
};
std::mutex                                                        gSkyMutex; // only on a thread-local cache miss
std::unordered_map<ID3D12GraphicsCommandList*, std::unique_ptr<SkyLS>> gSkyReg;
SkyLS* skyLS(ID3D12GraphicsCommandList* list) {
    constexpr int           N = 8; // concurrently recorded lists per worker thread (small, fixed)
    struct Ent { ID3D12GraphicsCommandList* l; SkyLS* s; };
    static thread_local Ent cache[N]{};
    static thread_local int rr = 0;
    for (int i = 0; i < N; ++i)
        if (cache[i].l == list && cache[i].s) return cache[i].s;
    SkyLS* s;
    {
        std::lock_guard lk(gSkyMutex);
        auto            it = gSkyReg.find(list);
        if (it != gSkyReg.end()) s = it->second.get();
        else s = (gSkyReg[list] = std::make_unique<SkyLS>()).get();
    }
    cache[rr] = {list, s};
    rr        = (rr + 1) % N;
    return s;
}

// Panel / under-HUD / snapshot capture (the gMutex maps). The aurora sky is NOT in here any
// more: when nothing but the sky is on this is false and the per-command gMutex work is skipped.
bool panelActive() {
    return gState.load(std::memory_order_relaxed) != Idle || rf::panel::enabled() || rf::lyrics::tracking();
}

// [Look resolution] the game's block draws at the look's shading rate (rf::sky::terrainRate). Set when a block pipeline
// is bound, taken off again at the next other pipeline and before anything of ours is drawn on the list (target
// change, clear, close) - nothing but block pixels is ever shaded coarse.
void skyRate(ID3D12GraphicsCommandList* list, SkyLS* s, int want) {
    if (want == 0 && s->rate == 0) return;
    ID3D12GraphicsCommandList5* l5 = nullptr;
    if (FAILED(list->QueryInterface(IID_PPV_ARGS(&l5))) || !l5) { s->rate = 0; return; }
    l5->RSSetShadingRate(want == 1 ? D3D12_SHADING_RATE_2X1 : want == 2 ? D3D12_SHADING_RATE_2X2 : D3D12_SHADING_RATE_1X1, nullptr);
    l5->Release();
    s->rate = want;
}
void STDMETHODCALLTYPE setPsoHook(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pso) {
    reinterpret_cast<SetPso_t>(gOrig[3])(list, pso);
    if (gInSnapshot) return;
    if (rf::glassarmor::tracking()) rf::glassarmor::onSetPso(list, pso);
    if (rf::worldfx::tracking()) rf::worldfx::onSetPso(list, pso);
    if (rf::sky::wanted()) { // lock-free: refresh the cached kind only when this list's PSO changes
        SkyLS* s = skyLS(list);
        if (s->pso != pso) {
            s->pso  = pso;
            s->kind = rf::sky::kindOf(pso); // gPsoMutex, but per PSO-bind not per draw
        }
        skyRate(list, s, s->kind == rf::sky::Terrain ? rf::sky::terrainRate() : 0);
    }
    if (panelActive()) { // panel capture still wants list -> PSO
        std::lock_guard l(gMutex);
        gListPso[list] = pso;
    }
}
// Glass Armor M1b helpers (defined with the replay code below)
bool gaOn();
void gaFlush(ID3D12GraphicsCommandList* l);
void gaNoteRts(ID3D12GraphicsCommandList* l, SIZE_T rt0, SIZE_T dsv);
void gaNoteTopo(ID3D12GraphicsCommandList* l, D3D12_PRIMITIVE_TOPOLOGY t);
void gaNoteVb(ID3D12GraphicsCommandList* l, UINT start, UINT n, D3D12_VERTEX_BUFFER_VIEW const* v);
void gaNoteIb(ID3D12GraphicsCommandList* l, D3D12_INDEX_BUFFER_VIEW const* v);
void leaveWorld(ID3D12GraphicsCommandList* list);
void lateSky(ID3D12GraphicsCommandList* list, SkyLS* s);
void STDMETHODCALLTYPE omSetHook(ID3D12GraphicsCommandList* list, UINT n, D3D12_CPU_DESCRIPTOR_HANDLE const* rts, BOOL single,
                                 D3D12_CPU_DESCRIPTOR_HANDLE const* ds) {
    if (!gInSnapshot && rf::sky::wanted()) {
        SkyLS* s = skyLS(list);
        // (the game binds the same targets again between its sky and its blocks: only a real change of targets ends the wait)
        if (s->late && (s->rt != (n > 0 && rts ? rts[0].ptr : 0) || s->ds != (ds ? ds->ptr : 0))) lateSky(list, s);
        skyRate(list, s, 0);
        size_t const nrt = n > 0 && rts ? rts[0].ptr : 0, nds = ds ? ds->ptr : 0;
        if (s->terr && s->bound && (s->rt != nrt || s->ds != nds)) { rf::sky::noteLeave(0); leaveWorld(list); }   // the game leaves the world's targets
        if (s->rt != nrt || s->ds != nds) s->terr = false;
        s->rt = nrt, s->ds = nds, s->bound = true;
    }
    if (!gInSnapshot) rf::sky::noteTargetsBound(n > 0 && rts ? rts[0].ptr : 0, ds ? ds->ptr : 0);
    if (!gInSnapshot && (rf::worldfx::tracking() || rf::worldfx::targetsWanted())) rf::worldfx::onSetRts(list, n > 0 && rts ? rts[0].ptr : 0, ds ? ds->ptr : 0);
    if (gaOn()) {
        gaFlush(list); // pending armor belongs to the targets bound now
        gaNoteRts(list, n > 0 && rts ? rts[0].ptr : 0, ds ? ds->ptr : 0);
    }
    if (gInSnapshot || !panelActive()) { reinterpret_cast<OmSet_t>(gOrig[4])(list, n, rts, single, ds); return; }
    std::lock_guard l(gMutex);
    gListDsv[list] = ds ? ds->ptr : 0;
    // M1: once the frame's UI pass started, binds of a back buffer go to the panel target instead
    // (only lists that drew UI this frame: another thread may already record the next frame's world composite into a
    // back buffer while this frame's UI is under way - taking that to the panel target made the scene flicker)
    bool bbBind  = n > 0 && rts && gFrameRedirect.load(std::memory_order_relaxed) && redirectWanted() && gBbHandles.count(rts[0].ptr);
    bool toPanel = bbBind && gListUi.count(list);
    if (bbBind && !toPanel) ++gSparedBinds;
    if (toPanel) {
        rf::dred::crumb(list, "UI panel: a back-buffer bind sent to the panel target (rtv handle / dsv handle)", rts[0].ptr, ds ? ds->ptr : 0);
        D3D12_CPU_DESCRIPTOR_HANDLE h{redirectRtv()};
        reinterpret_cast<OmSet_t>(gOrig[4])(list, 1, &h, FALSE, ds);
        gListOnPanel.insert(list);
    } else {
        reinterpret_cast<OmSet_t>(gOrig[4])(list, n, rts, single, ds);
        gListOnPanel.erase(list);
    }
    if (n > 0 && rts) {
        SIZE_T h       = rts[0].ptr; // with single == TRUE rts[0] is still RT0
        gListRt0[list] = h;
        if (!gRtvRes.count(h))
            if (auto lr = gListLastRt.find(list); lr != gListLastRt.end() && lr->second) gRtvGuess[h] = lr->second;
    } else gListRt0.erase(list);
}
// ---- LyricsFlow sky stage 2: per-list topology + vertex buffers (what we put back after our draw).
// Lock-free: ListIa lives in the per-list SkyLS (declared above), written and read on the one
// thread recording this list, in order (setTopo/setVb precede the draw that reads them).
void STDMETHODCALLTYPE topoHook(ID3D12GraphicsCommandList* list, D3D12_PRIMITIVE_TOPOLOGY t) {
    reinterpret_cast<Topo_t>(gOrig[11])(list, t);
    if (gaOn()) gaNoteTopo(list, t);
    if (gInSnapshot || !rf::sky::wanted()) return;
    ListIa& s  = skyLS(list)->ia;
    s.haveTopo = true;
    s.topo     = t;
}
void STDMETHODCALLTYPE setVbHook(ID3D12GraphicsCommandList* list, UINT start, UINT n, D3D12_VERTEX_BUFFER_VIEW const* v) {
    reinterpret_cast<SetVb_t>(gOrig[12])(list, start, n, v);
    if (gaOn()) gaNoteVb(list, start, n, v);
    if (gInSnapshot || !rf::sky::wanted()) return;
    ListIa& s = skyLS(list)->ia;
    if (start != 0 || !v || n == 0 || n > 8) { s.nVb = 0; return; } // only the common "all streams from slot 0" form
    s.nVb = n;
    std::memcpy(s.vb, v, sizeof(D3D12_VERTEX_BUFFER_VIEW) * n);
}
void origSetPso(ID3D12GraphicsCommandList* l, ID3D12PipelineState* p) { reinterpret_cast<SetPso_t>(gOrig[3])(l, p); }
void origSetRts(ID3D12GraphicsCommandList* l, size_t rt, size_t ds) {
    D3D12_CPU_DESCRIPTOR_HANDLE r{rt}, d{ds};
    reinterpret_cast<OmSet_t>(gOrig[4])(l, 1, &r, FALSE, ds ? &d : nullptr);   // (ds 0: no depth bound)
}
void origTopo(ID3D12GraphicsCommandList* l, int t) { reinterpret_cast<Topo_t>(gOrig[11])(l, D3D12_PRIMITIVE_TOPOLOGY(t)); }
void origVb(ID3D12GraphicsCommandList* l, unsigned s, unsigned n, D3D12_VERTEX_BUFFER_VIEW const* v) { reinterpret_cast<SetVb_t>(gOrig[12])(l, s, n, v); }
void origDraw(ID3D12GraphicsCommandList* l, unsigned a, unsigned b, unsigned c, unsigned d) { reinterpret_cast<Draw_t>(gOrig[5])(l, a, b, c, d); }

// ---- graphics root state per list (only tracked while rf::sky::wantRoot(): "My picture" binds its own texture)
struct RootArg {
    int                   type = 0; // 1 table, 2 constants, 3 CBV, 4 SRV, 5 UAV
    UINT64                v    = 0;
    std::vector<uint32_t> c;        // constants by offset
    std::vector<bool>     cSet;
};
struct ListRoot {
    bool                  sigKnown = false, heapsKnown = false;
    ID3D12RootSignature*  sig = nullptr;
    UINT                  nHeaps = 0;
    ID3D12DescriptorHeap* heaps[2]{};
    std::unordered_map<UINT, RootArg> args;
};
std::unordered_map<ID3D12GraphicsCommandList*, ListRoot> gListRoot;
bool rootTracking() { return !gInSnapshot && (rf::sky::wantRoot() || rf::glassarmor::wantRoot()); }
void STDMETHODCALLTYPE setIbHook(ID3D12GraphicsCommandList* list, D3D12_INDEX_BUFFER_VIEW const* v);
HRESULT STDMETHODCALLTYPE closeHook(ID3D12GraphicsCommandList* list);
void STDMETHODCALLTYPE createDsvHook(ID3D12Device* d, ID3D12Resource* r, D3D12_DEPTH_STENCIL_VIEW_DESC const* desc, D3D12_CPU_DESCRIPTOR_HANDLE h) {
    reinterpret_cast<CreateDsv_t>(gOrig[23])(d, r, desc, h);
    rf::glassarmor::noteDsv(h.ptr, r);
}
HRESULT STDMETHODCALLTYPE createRsHook(ID3D12Device* d, UINT mask, void const* blob, SIZE_T size, REFIID iid, void** out) {
    HRESULT hr = reinterpret_cast<CreateRs_t>(gOrig[24])(d, mask, blob, size, iid, out);
    if (SUCCEEDED(hr) && out && *out) {
        ID3D12RootSignature* rs = nullptr;
        if (SUCCEEDED(static_cast<IUnknown*>(*out)->QueryInterface(IID_PPV_ARGS(&rs))) && rs) {
            rf::glassarmor::noteRootSig(rs, blob, size);
            rs->Release();
        }
    }
    return hr;
}
void STDMETHODCALLTYPE createSrvHook(ID3D12Device* d, ID3D12Resource* r, D3D12_SHADER_RESOURCE_VIEW_DESC const* desc, D3D12_CPU_DESCRIPTOR_HANDLE h) {
    reinterpret_cast<CreateSrv_t>(gOrig[21])(d, r, desc, h);
    rf::glassarmor::noteSrv(h.ptr, r); // always: textures make their SRVs once, long before a capture
}
HRESULT STDMETHODCALLTYPE closeHook(ID3D12GraphicsCommandList* list) {
    if (rf::sky::wanted()) { SkyLS* s = skyLS(list); if (s->late) lateSky(list, s); skyRate(list, s, 0); if (s->terr && s->bound) { rf::sky::noteLeave(2); leaveWorld(list); } s->terr = false; s->bound = false; }
    if (gaOn()) gaFlush(list); // the actor pass often ends the list: replay the held-back armor while its targets are bound
    HRESULT const hr = reinterpret_cast<Close_t>(gOrig[25])(list);
    rf::glassarmor::listClosed(list);
    if (FAILED(hr)) rf::dred::closeFailed(list, hr);
    rf::dred::check();   // the moment the device is seen removed (not only at the next Present, which may never come)   // crash-safe note: which of our work went into the bad list
    return hr;
}
void STDMETHODCALLTYPE setIbHook(ID3D12GraphicsCommandList* list, D3D12_INDEX_BUFFER_VIEW const* v) {
    reinterpret_cast<SetIb_t>(gOrig[22])(list, v);
    if (gaOn()) gaNoteIb(list, v);
}
void STDMETHODCALLTYPE setHeapsHook(ID3D12GraphicsCommandList* l, UINT n, ID3D12DescriptorHeap* const* h) {
    reinterpret_cast<SetHeaps_t>(gOrig[13])(l, n, h);
    if (!rootTracking()) return;
    std::lock_guard g(gMutex);
    auto& r = gListRoot[l];
    r.heapsKnown = n <= 2 && (h || n == 0);
    r.nHeaps     = r.heapsKnown ? n : 0;
    for (UINT i = 0; i < r.nHeaps; ++i) r.heaps[i] = h[i];
    // Glass Armor probe: shader-visible heaps made before the hooks went in are unknown to gHeaps - learn them here
    if (rf::glassarmor::wantRoot())
        for (UINT i = 0; i < r.nHeaps; ++i) {
            ID3D12DescriptorHeap* hp = h[i];
            if (!hp) continue;
            auto const gs = hp->GetGPUDescriptorHandleForHeapStart().ptr;
            bool known    = false;
            for (auto const& hi : gHeaps) known |= hi.heap == hp && hi.gpuStart == gs;
            if (known) continue;
            auto        dsc = hp->GetDesc();
            HeapInfo    hi;
            ID3D12Device* dev = nullptr;
            if (FAILED(hp->GetDevice(IID_PPV_ARGS(&dev))) || !dev) continue;
            hi.inc = dev->GetDescriptorHandleIncrementSize(dsc.Type);
            dev->Release();
            hi.heap     = hp;
            hi.type     = dsc.Type;
            hi.start    = hp->GetCPUDescriptorHandleForHeapStart().ptr;
            hi.count    = dsc.NumDescriptors;
            hi.flags    = UINT(dsc.Flags);
            hi.gpuStart = gs;
            hi.order    = UINT(gHeaps.size());
            if (gHeaps.size() < 4096) gHeaps.push_back(hi);
        }
}
void STDMETHODCALLTYPE setRootSigHook(ID3D12GraphicsCommandList* l, ID3D12RootSignature* sig) {
    reinterpret_cast<SetRootSig_t>(gOrig[14])(l, sig);
    if (!rootTracking()) return;
    std::lock_guard g(gMutex);
    auto& r    = gListRoot[l];
    r.sigKnown = true;
    r.sig      = sig;
    r.args.clear(); // a new root signature drops every root argument
}
void STDMETHODCALLTYPE setTableHook(ID3D12GraphicsCommandList* l, UINT i, D3D12_GPU_DESCRIPTOR_HANDLE h) {
    reinterpret_cast<SetTable_t>(gOrig[15])(l, i, h);
    if (!rootTracking()) return;
    std::lock_guard g(gMutex);
    auto& a = gListRoot[l].args[i];
    a.type  = 1;
    a.v     = h.ptr;
}
void noteConsts(ID3D12GraphicsCommandList* l, UINT i, UINT n, uint32_t const* d, UINT off) {
    std::lock_guard g(gMutex);
    auto& a = gListRoot[l].args[i];
    a.type  = 2;
    if (a.c.size() < off + n) { a.c.resize(off + n); a.cSet.resize(off + n); }
    for (UINT k = 0; k < n; ++k) { a.c[off + k] = d[k]; a.cSet[off + k] = true; }
}
void STDMETHODCALLTYPE setConstHook(ID3D12GraphicsCommandList* l, UINT i, UINT v, UINT off) {
    reinterpret_cast<SetConst_t>(gOrig[16])(l, i, v, off);
    if (rootTracking()) noteConsts(l, i, 1, &v, off);
}
void STDMETHODCALLTYPE setConstsHook(ID3D12GraphicsCommandList* l, UINT i, UINT n, void const* d, UINT off) {
    reinterpret_cast<SetConsts_t>(gOrig[17])(l, i, n, d, off);
    if (rootTracking() && d && n <= 64) noteConsts(l, i, n, static_cast<uint32_t const*>(d), off);
}
template <int Hook, int Type>
void STDMETHODCALLTYPE setAddrHook(ID3D12GraphicsCommandList* l, UINT i, D3D12_GPU_VIRTUAL_ADDRESS v) {
    reinterpret_cast<SetAddr_t>(gOrig[Hook])(l, i, v);
    if (!rootTracking()) return;
    std::lock_guard g(gMutex);
    auto& a = gListRoot[l].args[i];
    a.type  = Type;
    a.v     = v;
}
bool rootKnown(ID3D12GraphicsCommandList* l) {
    for (int i = 13; i <= 20; ++i)
        if (!gTgt[i]) return false;
    std::lock_guard g(gMutex);
    auto it = gListRoot.find(l);
    return it != gListRoot.end() && it->second.sigKnown && it->second.heapsKnown;
}
void origSetHeaps(ID3D12GraphicsCommandList* l, unsigned n, ID3D12DescriptorHeap* const* h) { reinterpret_cast<SetHeaps_t>(gOrig[13])(l, n, h); }
void origSetRootSig(ID3D12GraphicsCommandList* l, ID3D12RootSignature* s) { reinterpret_cast<SetRootSig_t>(gOrig[14])(l, s); }
void origSetTable(ID3D12GraphicsCommandList* l, unsigned i, UINT64 h) { reinterpret_cast<SetTable_t>(gOrig[15])(l, i, D3D12_GPU_DESCRIPTOR_HANDLE{h}); }
void origSetConsts(ID3D12GraphicsCommandList* l, unsigned i, unsigned n, void const* d, unsigned off) { reinterpret_cast<SetConsts_t>(gOrig[17])(l, i, n, d, off); }
/// Put the game's heaps, root signature and every root argument back (after our own root signature was bound).
void restoreRoot(ID3D12GraphicsCommandList* l) {
    ListRoot r;
    {
        std::lock_guard g(gMutex);
        auto it = gListRoot.find(l);
        if (it == gListRoot.end()) return;
        r = it->second;
    }
    reinterpret_cast<SetHeaps_t>(gOrig[13])(l, r.nHeaps, r.heaps);
    reinterpret_cast<SetRootSig_t>(gOrig[14])(l, r.sig);
    for (auto const& [i, a] : r.args) {
        switch (a.type) {
        case 1: reinterpret_cast<SetTable_t>(gOrig[15])(l, i, D3D12_GPU_DESCRIPTOR_HANDLE{a.v}); break;
        case 2:
            for (UINT k = 0; k < a.c.size(); ++k)
                if (a.cSet[k]) reinterpret_cast<SetConst_t>(gOrig[16])(l, i, a.c[k], k);
            break;
        case 3: reinterpret_cast<SetAddr_t>(gOrig[18])(l, i, a.v); break;
        case 4: reinterpret_cast<SetAddr_t>(gOrig[19])(l, i, a.v); break;
        case 5: reinterpret_cast<SetAddr_t>(gOrig[20])(l, i, a.v); break;
        default: break;
        }
    }
}

// ---------------------------------------------------------------- Glass Armor M1b: deferred armor draws
// Armor draws are held back and replayed when the list leaves the actor pass (first non-Actor draw, a render target
// change): by then every part of the player is drawn, so nothing paints over the glass, and the copy of the colour
// + depth targets taken right there is what the glass bends.
struct GaIa {
    D3D12_PRIMITIVE_TOPOLOGY topo{};
    UINT                     nVb = 0;
    D3D12_VERTEX_BUFFER_VIEW vb[8]{};
    bool                     haveIb = false;
    D3D12_INDEX_BUFFER_VIEW  ib{};
};
struct GaPending {
    ListRoot             root;
    GaIa                 ia;
    ID3D12PipelineState* glass = nullptr;
    ID3D12PipelineState* game  = nullptr;
    UINT                 a = 0, b = 0, c = 0, e = 0;
    INT                  d = 0;
    bool                 body = false; // Glass Body: the body root signature + our skin copy (root SRV t3 space9)
    bool                 item = false; // Glass Items (trace only)
    UINT64               skin = 0;
};
struct GaList {
    GaIa                   ia;
    SIZE_T                 rt0 = 0, dsv = 0;
    std::vector<GaPending> pending;
};
std::mutex                                               gGaMutex;
std::unordered_map<ID3D12GraphicsCommandList*, GaList>   gGa;
std::atomic<long>                                        gGaFlushes{0}, gGaFallback{0};

bool gaOn() { return !gInSnapshot && rf::glassarmor::enabled(); }
void gaNoteRts(ID3D12GraphicsCommandList* l, SIZE_T rt0, SIZE_T dsv) {
    std::lock_guard g(gGaMutex);
    auto& gl = gGa[l];
    gl.rt0   = rt0;
    gl.dsv   = dsv;
}
void gaNoteTopo(ID3D12GraphicsCommandList* l, D3D12_PRIMITIVE_TOPOLOGY t) {
    std::lock_guard g(gGaMutex);
    gGa[l].ia.topo = t;
}
void gaNoteVb(ID3D12GraphicsCommandList* l, UINT start, UINT n, D3D12_VERTEX_BUFFER_VIEW const* v) {
    std::lock_guard g(gGaMutex);
    auto& ia = gGa[l].ia;
    if (start == 0 && v && n > 0 && n <= 8) {
        ia.nVb = n;
        for (UINT k = 0; k < n; ++k) ia.vb[k] = v[k];
    } else ia.nVb = 0;
}
void gaNoteIb(ID3D12GraphicsCommandList* l, D3D12_INDEX_BUFFER_VIEW const* v) {
    std::lock_guard g(gGaMutex);
    auto& ia  = gGa[l].ia;
    ia.haveIb = v != nullptr;
    if (v) ia.ib = *v;
}
bool gaHasPending(ID3D12GraphicsCommandList* l) {
    std::lock_guard g(gGaMutex);
    auto it = gGa.find(l);
    return it != gGa.end() && !it->second.pending.empty();
}
void gaSetIa(ID3D12GraphicsCommandList* l, GaIa const& ia) {
    reinterpret_cast<Topo_t>(gOrig[11])(l, ia.topo);
    if (ia.nVb) reinterpret_cast<SetVb_t>(gOrig[12])(l, 0, ia.nVb, ia.vb);
    if (ia.haveIb) reinterpret_cast<SetIb_t>(gOrig[22])(l, &ia.ib);
}
void gaSetRoot(ID3D12GraphicsCommandList* l, ListRoot const& r, ID3D12RootSignature* sig) {
    reinterpret_cast<SetHeaps_t>(gOrig[13])(l, r.nHeaps, r.heaps);
    reinterpret_cast<SetRootSig_t>(gOrig[14])(l, sig);
    for (auto const& [i, a] : r.args) {
        switch (a.type) {
        case 1: reinterpret_cast<SetTable_t>(gOrig[15])(l, i, D3D12_GPU_DESCRIPTOR_HANDLE{a.v}); break;
        case 2:
            for (UINT k = 0; k < a.c.size(); ++k)
                if (a.cSet[k]) reinterpret_cast<SetConst_t>(gOrig[16])(l, i, a.c[k], k);
            break;
        case 3: reinterpret_cast<SetAddr_t>(gOrig[18])(l, i, a.v); break;
        case 4: reinterpret_cast<SetAddr_t>(gOrig[19])(l, i, a.v); break;
        case 5: reinterpret_cast<SetAddr_t>(gOrig[20])(l, i, a.v); break;
        default: break;
        }
    }
}
ID3D12Resource* rtvResource(SIZE_T h) {
    std::lock_guard g(gMutex);
    if (auto it = gRtvRes.find(h); it != gRtvRes.end()) return it->second;
    if (auto it = gRtvGuess.find(h); it != gRtvGuess.end()) return it->second;
    return nullptr;
}
void gaFlush(ID3D12GraphicsCommandList* l) {
    std::vector<GaPending> pend;
    GaList                 cur;
    {
        std::lock_guard g(gGaMutex);
        auto it = gGa.find(l);
        if (it == gGa.end() || it->second.pending.empty()) return;
        pend.swap(it->second.pending);
        cur.ia  = it->second.ia;
        cur.rt0 = it->second.rt0;
        cur.dsv = it->second.dsv;
    }
    ++gGaFlushes;
    rf::glassarmor::flushTimer(l, true);
    rf::glassarmor::FlushRes fr;
    // only targets still alive: a handle can outlive its texture, and the guess table can name the wrong one (2026-11-18:
    // the Hive lobby puts an item in your hand, Glass Items replays it, and the copy of a freed / wrong target crashed
    // the driver on every join)
    ID3D12Resource* rtA = rtvResourceOf(cur.rt0);
    {
        std::lock_guard g(gMutex);
        if (rtA && gRtvRes.find(SIZE_T(cur.rt0)) == gRtvRes.end()) rtA = nullptr;   // a guessed target: never copy it
    }
    rf::dred::crumb(l, "glass replay: draws / rtv handle / dsv handle", pend.size(), cur.rt0, cur.dsv);
    bool ok = rf::glassarmor::beginFlush(l, rtA, rf::glassarmor::dsvResource(cur.dsv), fr);
    for (auto const& p : pend) {
        unsigned             base = 0;
        ID3D12RootSignature* ext  = !ok ? nullptr : p.body ? rf::glassarmor::extendedRootBody(p.root.sig, &base)
                                                           : rf::glassarmor::extendedRoot(p.root.sig, &base);
        if (!ext) { // can't draw glass this time: draw the vanilla armor instead (never invisible)
            ++gGaFallback;
            if (p.item) { rf::glassarmor::traceItemReplay(1); continue; }   // the game's item already drew (drawIdxHook)
            gaSetRoot(l, p.root, p.root.sig);
            gaSetIa(l, p.ia);
            reinterpret_cast<SetPso_t>(gOrig[3])(l, p.game);
            reinterpret_cast<DrawIdx_t>(gOrig[6])(l, p.a, p.b, p.c, p.d, p.e);
            continue;
        }
        gaSetRoot(l, p.root, ext);
        reinterpret_cast<SetAddr_t>(gOrig[19])(l, base + 0, fr.scene);
        reinterpret_cast<SetAddr_t>(gOrig[19])(l, base + 1, fr.depth);
        reinterpret_cast<SetAddr_t>(gOrig[18])(l, base + 2, fr.params);
        reinterpret_cast<SetAddr_t>(gOrig[19])(l, base + 3, fr.prev);
        if (p.body) reinterpret_cast<SetAddr_t>(gOrig[19])(l, base + 4, p.skin);
        gaSetIa(l, p.ia);
        reinterpret_cast<SetPso_t>(gOrig[3])(l, p.glass);
        reinterpret_cast<DrawIdx_t>(gOrig[6])(l, p.a, p.b, p.c, p.d, p.e);
        if (p.item) rf::glassarmor::traceItemReplay(0);
    }
    if (ok) rf::glassarmor::endFlush(l, fr);
    rf::glassarmor::flushTimer(l, false);
    // put the game's state back exactly as it was before the trigger
    restoreRoot(l);
    gaSetIa(l, cur.ia);
    if (auto* pso = rf::glassarmor::listPso(l)) reinterpret_cast<SetPso_t>(gOrig[3])(l, pso);
}

// Looking down there is no cloud draw, and the post-world depth clear usually comes on ANOTHER command list (logged on
// the Hive: 2 of 3 frames) - the pass missed those frames and the game's plain fog blue flashed through. The sure
// anchor is this list itself: blocks were drawn on it into the world's targets, and now the game ends it (or binds
// other targets) without the pass having run - run it here, the world's targets still bound by the game itself.
void leaveWorld(ID3D12GraphicsCommandList* list) {
    SkyLS* s = skyLS(list);
    s->terr = false;
    if (gInSnapshot || !rf::sky::leaveWorldWanted(s->rt, s->ds)) return;
    rf::sky::GameState st;
    st.pso       = s->pso;
    st.haveTopo  = s->ia.haveTopo;
    st.topo      = int(s->ia.topo);
    st.nVb       = s->ia.nVb;
    st.vb        = s->ia.vb;
    st.rootKnown = rootKnown(list);
    rf::sky::Calls c{&origSetPso, &origTopo, &origVb, &origDraw, &origSetHeaps, &origSetRootSig, &origSetTable, &origSetConsts, &restoreRoot};
    c.setRts = &origSetRts;
    gInSnapshot = true;
    rf::sky::leaveWorldFx(list, st, c);
    gInSnapshot = false;
}

// [Living Sky after the blocks] the dome owed to this list is drawn now, in front of whatever the game does next
void lateSky(ID3D12GraphicsCommandList* list, SkyLS* s) {
    ID3D12PipelineState* const sky = s->late;
    s->late = nullptr; s->lateTerr = false;
    if (!sky || gInSnapshot) return;
    skyRate(list, s, 0);
    rf::sky::GameState st;
    st.pso       = s->pso;
    st.haveTopo  = s->ia.haveTopo;
    st.topo      = int(s->ia.topo);
    st.nVb       = s->ia.nVb;
    st.vb        = s->ia.vb;
    st.rootKnown = rootKnown(list);
    rf::sky::Calls c{&origSetPso, &origTopo, &origVb, &origDraw, &origSetHeaps, &origSetRootSig, &origSetTable, &origSetConsts, &restoreRoot};
    c.setRts = &origSetRts;
    gInSnapshot = true;
    rf::sky::lateGameSky(list, st, c, sky);
    gInSnapshot = false;
}

/// 0 = normal draw, 1 = skip it (vanilla sun / moon / stars), 2 = draw it, then our dome,
/// 3 = clouds: draw them (unless hidden), then our weather particles (depth-tested against the terrain there)
int skyDrawKind(ID3D12GraphicsCommandList* list, rf::sky::GameState& st, ListIa& ia, bool& drawOrig) {
    drawOrig = true;
    if (!rf::sky::wanted() || !gTgt[11] || !gTgt[12]) return 0;
    SkyLS*               s   = skyLS(list); // lock-free
    ID3D12PipelineState* pso = s->pso;
    if (!pso) return 0;
    int k = s->kind;
    if (k < 0) { k = rf::sky::kindOf(pso); s->kind = k; } // cold path: a draw beat setPso's cache fill
    if (k == rf::sky::Terrain) { rf::sky::noteTerrainDraw(); if (s->bound) s->terr = true; if (s->late) s->lateTerr = true; return 0; }
    if (s->rate) skyRate(list, s, 0);   // (a draw that is not a block draw never runs coarse)
    // the first draw after the blocks: the Living Sky goes in front of it. (Seen in game: something that is neither sky
    // nor block is drawn between the two, so "the first draw that is not a block" fired before any block was there.)
    if (s->late && s->lateTerr) lateSky(list, s);
    if (k == rf::sky::Rain) { if (rf::sky::hideGameRain()) { drawOrig = false; return 1; } return 0; }   // the game's own rain / snow under our Weather
    bool const rep = rf::sky::replacing();   // false: only the motion blur wants the pass - the game's own sky stays as it is
    if (!rep && k != rf::sky::Clouds) return 0;
    if (k == rf::sky::Hide) { drawOrig = false; return 1; }
    if (k == rf::sky::VvSky) { // Vibrant Visuals: the first vanilla star / sun / moon draw of the frame gets our sky
        if (!rf::sky::vvWanted()) return 0;
        drawOrig = false;
        if (!rf::sky::claimVvFrame()) return 1;
        st.pso = pso;
        ia     = s->ia;
        return 2;
    }
    if (k != rf::sky::Dome && k != rf::sky::Clouds) return 0;
    st.pso = pso;
    ia     = s->ia;
    if (k == rf::sky::Clouds) { drawOrig = !rep || !rf::sky::hideClouds(); return 3; }
    return 2;
}
void afterSky(ID3D12GraphicsCommandList* list, rf::sky::GameState& st, ListIa const& ia, int kind) {
    st.haveTopo  = ia.haveTopo;
    st.topo      = int(ia.topo);
    st.nVb       = ia.nVb;
    st.vb        = ia.vb;
    st.rootKnown = rootKnown(list);
    rf::sky::Calls c{&origSetPso, &origTopo, &origVb, &origDraw, &origSetHeaps, &origSetRootSig, &origSetTable, &origSetConsts, &restoreRoot};
    c.setRts = &origSetRts;
    gInSnapshot = true; // our calls bypass the hooks anyway; keep onDraw etc. out of it
    auto const t0 = std::chrono::steady_clock::now();
    if (kind == 2 && rf::sky::deferGameSky(list, st.pso)) { SkyLS* ls = skyLS(list); ls->late = st.pso; ls->lateTerr = false; gInSnapshot = false; return; }
    if (kind == 2) rf::sky::afterGameSky(list, st, c);
    else rf::sky::afterGameClouds(list, st, c);
    gInSnapshot = false;
    auto const ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    if (ms > 30) ll_shim::warn(std::string("[RF] slow frame: in-game ") + (kind == 2 ? "sky" : "weather") + " draw took " + std::to_string(ms) + " ms");
}

// looking down there is no cloud draw: the World FX pass runs right before the game's post-world depth clear instead
// (rf::sky::fallbackWorldFx)
using ClearDsv_t = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_CLEAR_FLAGS, FLOAT, UINT8, UINT, D3D12_RECT const*);
void STDMETHODCALLTYPE clearDsvHook(ID3D12GraphicsCommandList* list, D3D12_CPU_DESCRIPTOR_HANDLE dsv, D3D12_CLEAR_FLAGS flags, FLOAT depth, UINT8 stencil,
                                    UINT n, D3D12_RECT const* rects) {
    // (Fernando 2026-11-21: "Glass Items still glitching - fixed only with the toggle off") held-back glass draws (items,
    //  armour) must replay BEFORE the depth they were drawn against is wiped: the world's last actor draws were replayed
    //  after the world->hand depth clear, so a dropped / held item drew over everything for a frame, or vanished.
    if (!gInSnapshot && gaOn() && gaHasPending(list)) gaFlush(list);
    // the list that drew the world clears its depth (before the hand): the world is complete on it - the pass goes here
    if (!gInSnapshot && (flags & D3D12_CLEAR_FLAG_DEPTH) && rf::sky::wanted()) {
        SkyLS* s = skyLS(list);
        if (s->late && s->lateTerr) lateSky(list, s);   // the blocks are in: the dome needs their depth before it is wiped (a clear before the blocks changes nothing for it)
        skyRate(list, s, 0);
        if (s->terr && s->bound) { rf::sky::noteLeave(1); leaveWorld(list); }
    }
    if (!gInSnapshot && (flags & D3D12_CLEAR_FLAG_DEPTH) && rf::sky::fxFallbackWanted(list, dsv.ptr)) {
        SkyLS* s = skyLS(list);
        rf::sky::GameState st;
        st.pso       = s->pso;
        st.haveTopo  = s->ia.haveTopo;
        st.topo      = int(s->ia.topo);
        st.nVb       = s->ia.nVb;
        st.vb        = s->ia.vb;
        st.rootKnown = rootKnown(list);
        rf::sky::Calls c{&origSetPso, &origTopo, &origVb, &origDraw, &origSetHeaps, &origSetRootSig, &origSetTable, &origSetConsts, &restoreRoot};
        c.setRts = &origSetRts;
        gInSnapshot = true;
        rf::sky::fallbackWorldFx(list, st, c, dsv.ptr);
        gInSnapshot = false;
    }
    if (!gInSnapshot && (flags & D3D12_CLEAR_FLAG_DEPTH) && rf::sky::wanted()) skyLS(list)->terr = false;   // the world's depth is gone
    reinterpret_cast<ClearDsv_t>(gOrig[26])(list, dsv, flags, depth, stencil, n, rects);
}

// The world's colour clear: looking down there is no sky behind the void, and on the frames the World FX pass misses
// (its anchor is hard to catch there) the clear colour is what shows - the game's bright fog blue, flashing against the
// Novak / Cloud Sea background. The clear takes the atmosphere's own colour for what lies below instead.
using ClearRtv_t = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, D3D12_CPU_DESCRIPTOR_HANDLE, FLOAT const*, UINT, D3D12_RECT const*);
void STDMETHODCALLTYPE clearRtvHook(ID3D12GraphicsCommandList* list, D3D12_CPU_DESCRIPTOR_HANDLE rtv, FLOAT const* color, UINT n, D3D12_RECT const* rects) {
    if (!gInSnapshot && gaOn() && gaHasPending(list)) gaFlush(list);   // (same: replay before a target is cleared)
    float c[4];
    if (!gInSnapshot && color && rf::sky::worldClearColour(rtv.ptr, color, c)) color = c;
    reinterpret_cast<ClearRtv_t>(gOrig[27])(list, rtv, color, n, rects);
}

void STDMETHODCALLTYPE drawHook(ID3D12GraphicsCommandList* list, UINT a, UINT b, UINT c, UINT d) {
    rf::sky::GameState st;
    ListIa             ia;
    bool               orig = true;
    int                sk   = gInSnapshot ? 0 : skyDrawKind(list, st, ia, orig);
    if (!orig) rf::sky::noteHidden();
    if (orig) {
        if (!gInSnapshot && panelActive()) onDraw(list);
        if (!gInSnapshot && rf::glassarmor::capturing()) rf::glassarmor::onDraw(list, a, b);
        if (!gInSnapshot && rf::worldfx::recording()) rf::worldfx::onDraw(list, a, b); // may copy targets first (world -> UI)
        if (gaOn() && gaHasPending(list) && !rf::glassarmor::isActorPso(rf::glassarmor::listPso(list))) gaFlush(list);
        if (gaOn()) rf::glassarmor::traceItemDraw(list, 1000000u + a, false);   // non-indexed (vertex count + 1000000)
        reinterpret_cast<Draw_t>(gOrig[5])(list, a, b, c, d);
    }
    if (sk >= 2) afterSky(list, st, ia, sk);
}
void STDMETHODCALLTYPE drawIdxHook(ID3D12GraphicsCommandList* list, UINT a, UINT b, UINT c, INT d, UINT e) {
    rf::sky::GameState st;
    ListIa             ia;
    bool               orig = true;
    int                sk   = gInSnapshot ? 0 : skyDrawKind(list, st, ia, orig);
    if (!orig) rf::sky::noteHidden();
    if (orig) {
        if (!gInSnapshot && panelActive()) onDraw(list);
        if (!gInSnapshot && rf::glassarmor::capturing()) rf::glassarmor::onDraw(list, a, b);
        if (!gInSnapshot && rf::worldfx::recording()) rf::worldfx::onDraw(list, a, b); // may copy targets first (world -> UI)
        ID3D12PipelineState* gamePso = nullptr;
        rf::glassarmor::GlassDraw gd;
        ID3D12PipelineState* glass   = gaOn() ? rf::glassarmor::glassPsoFor(list, &gamePso, &gd) : nullptr;
        if (gaOn() && rf::glassarmor::itemsTracing()) {
            unsigned rw = 0, rh = 0;
            SIZE_T rt0 = 0;
            {
                std::lock_guard g(gGaMutex);
                if (auto it = gGa.find(list); it != gGa.end()) rt0 = it->second.rt0;
            }
            if (ID3D12Resource* r = rt0 ? rtvResource(rt0) : nullptr) { auto d = r->GetDesc(); rw = unsigned(d.Width), rh = d.Height; }
            rf::glassarmor::traceItemDraw(list, a, glass != nullptr, rw, rh);
        }
        if (glass) { // Glass Armor: hold the game's armor draw back, replay it with our shader after the actor pass
            GaPending p;
            {
                std::lock_guard g(gMutex);
                if (auto it = gListRoot.find(list); it != gListRoot.end()) p.root = it->second;
            }
            p.glass = glass;
            p.game  = gamePso;
            p.body  = gd.body;
            p.item  = gd.item;
            p.skin  = gd.skin;
            p.a = a, p.b = b, p.c = c, p.d = d, p.e = e;
            bool const item = p.item;
            bool queued = false;
            {
                std::lock_guard g(gGaMutex);
                auto& gl = gGa[list];
                p.ia     = gl.ia;
                if (p.root.sig && gl.ia.haveIb) { gl.pending.push_back(std::move(p)); queued = true; }
                else if (item) rf::glassarmor::traceItemReplay(2);
            }
            // never invisible (handoff 2026-11-18: "on Hive the held item is INVISIBLE - an empty hand is worse than no
            // glass"): a draw that couldn't be queued draws as the game's own; a held item ALWAYS draws the game's item
            // first and the glass replay lands over it, so a replay that makes no pixels still leaves the item there
            if (!queued || item) reinterpret_cast<DrawIdx_t>(gOrig[6])(list, a, b, c, d, e);
            // (2026-11-18: replaying item draws right here froze the game at the main menu - the flush copies the colour
            //  target, not allowed mid render pass. Items replay with the rest, at the pass end.)
        } else {
            if (gaOn() && gaHasPending(list) && !rf::glassarmor::isActorPso(rf::glassarmor::listPso(list))) gaFlush(list);
            reinterpret_cast<DrawIdx_t>(gOrig[6])(list, a, b, c, d, e);
        }
    }
    if (sk >= 2) afterSky(list, st, ia, sk);
}

HRESULT STDMETHODCALLTYPE createHeapHook(ID3D12Device* d, D3D12_DESCRIPTOR_HEAP_DESC const* desc, REFIID riid, void** out) {
    HRESULT hr = reinterpret_cast<CreateHeap_t>(gOrig[7])(d, desc, riid, out);
    if (SUCCEEDED(hr) && desc && out && *out) {
        ID3D12DescriptorHeap* heap = nullptr;
        if (SUCCEEDED(static_cast<IUnknown*>(*out)->QueryInterface(IID_PPV_ARGS(&heap))) && heap) {
            HeapInfo hi;
            hi.heap  = heap;
            hi.type  = desc->Type;
            hi.start = heap->GetCPUDescriptorHandleForHeapStart().ptr;
            hi.count = desc->NumDescriptors;
            hi.inc   = d->GetDescriptorHandleIncrementSize(desc->Type);
            hi.flags = UINT(desc->Flags);
            if (desc->Flags & D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE) hi.gpuStart = heap->GetGPUDescriptorHandleForHeapStart().ptr;
            heap->Release(); // only described
            if (desc->Type == D3D12_DESCRIPTOR_HEAP_TYPE_RTV) ++gHeapsRtv;
            std::lock_guard l(gMutex);
            hi.order = UINT(gHeaps.size());
            // a new heap can reuse an old heap's address range: drop overlapping old entries
            gHeaps.erase(std::remove_if(gHeaps.begin(), gHeaps.end(), [&](HeapInfo const& o) {
                return o.inc && hi.inc && o.start < hi.start + SIZE_T(hi.count) * hi.inc && hi.start < o.start + SIZE_T(o.count) * o.inc;
            }), gHeaps.end());
            if (gHeaps.size() < 4096) gHeaps.push_back(hi);
        }
    }
    return hr;
}

// copy dst[i] <- src[i] in the handle -> resource maps (caller holds gMutex)
void propagate(SIZE_T dst, SIZE_T src) {
    ID3D12Resource* now = nullptr;
    if (auto r = gRtvRes.find(src); r != gRtvRes.end()) { gRtvRes[dst] = now = r->second; ++gRtvCopied; }
    else gRtvRes.erase(dst);
    gRtvGuess.erase(dst);
    if (gBbHandles.count(dst) && !gBbRes.count(now)) { gBbHandles.erase(dst); ++gBbForgot; }   // (see createRtvHook)
}
UINT rtvInc(ID3D12Device* d) {
    UINT v = gRtvInc.load(std::memory_order_relaxed);
    if (!v) gRtvInc = v = d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    return v;
}

void STDMETHODCALLTYPE copyDescsHook(ID3D12Device* d, UINT nDst, D3D12_CPU_DESCRIPTOR_HANDLE const* dst, UINT const* dstSz,
                                     UINT nSrc, D3D12_CPU_DESCRIPTOR_HANDLE const* src, UINT const* srcSz,
                                     D3D12_DESCRIPTOR_HEAP_TYPE type) {
    reinterpret_cast<CopyDescs_t>(gOrig[8])(d, nDst, dst, dstSz, nSrc, src, srcSz, type);
    if (type == D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV && dst && src && rf::glassarmor::wantSrvs()) {
        static UINT sInc = d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        UINT di = 0, dOff = 0, si = 0, sOff = 0;
        while (di < nDst && si < nSrc) {
            UINT dN = dstSz ? dstSz[di] : 1, sN = srcSz ? srcSz[si] : 1;
            if (dOff >= dN) { ++di; dOff = 0; continue; }
            if (sOff >= sN) { ++si; sOff = 0; continue; }
            rf::glassarmor::copySrv(dst[di].ptr + SIZE_T(dOff) * sInc, src[si].ptr + SIZE_T(sOff) * sInc);
            ++dOff;
            ++sOff;
        }
        return;
    }
    if (type != D3D12_DESCRIPTOR_HEAP_TYPE_RTV || !dst || !src) return;
    ++gCopyCalls;
    UINT inc = rtvInc(d);
    std::lock_guard l(gMutex);
    // walk both range lists in lockstep (a null size array means ranges of 1)
    UINT di = 0, dOff = 0, si = 0, sOff = 0;
    while (di < nDst && si < nSrc) {
        UINT dN = dstSz ? dstSz[di] : 1, sN = srcSz ? srcSz[si] : 1;
        if (dOff >= dN) { ++di; dOff = 0; continue; }
        if (sOff >= sN) { ++si; sOff = 0; continue; }
        propagate(dst[di].ptr + SIZE_T(dOff) * inc, src[si].ptr + SIZE_T(sOff) * inc);
        ++dOff;
        ++sOff;
    }
}
void STDMETHODCALLTYPE copySimpleHook(ID3D12Device* d, UINT n, D3D12_CPU_DESCRIPTOR_HANDLE dst, D3D12_CPU_DESCRIPTOR_HANDLE src,
                                      D3D12_DESCRIPTOR_HEAP_TYPE type) {
    reinterpret_cast<CopySimple_t>(gOrig[9])(d, n, dst, src, type);
    if (type == D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV && rf::glassarmor::wantSrvs()) {
        static UINT sInc = d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        for (UINT i = 0; i < n; ++i) rf::glassarmor::copySrv(dst.ptr + SIZE_T(i) * sInc, src.ptr + SIZE_T(i) * sInc);
        return;
    }
    if (type != D3D12_DESCRIPTOR_HEAP_TYPE_RTV) return;
    ++gCopyCalls;
    UINT inc = rtvInc(d);
    std::lock_guard l(gMutex);
    for (UINT i = 0; i < n; ++i) propagate(dst.ptr + SIZE_T(i) * inc, src.ptr + SIZE_T(i) * inc);
}
void STDMETHODCALLTYPE barrierHook(ID3D12GraphicsCommandList* list, UINT n, D3D12_RESOURCE_BARRIER const* b) {
    // held-back glass draws replay while their targets are still render targets (a transition to a texture first, and
    // the replay wrote into a target in the wrong state: garbage / flicker on Hive items - 2026-11-21)
    if (!gInSnapshot && gaOn() && b && gaHasPending(list)) gaFlush(list);
    reinterpret_cast<Barrier_t>(gOrig[10])(list, n, b);
    if (b && rf::glassarmor::tracking()) rf::glassarmor::noteBarriers(list, n, b);
    if (gInSnapshot || gState.load(std::memory_order_relaxed) == Idle || !b) return;
    std::lock_guard l(gMutex);
    auto& st = gListResState[list];
    for (UINT i = 0; i < n; ++i) {
        if (b[i].Type != D3D12_RESOURCE_BARRIER_TYPE_TRANSITION || !b[i].Transition.pResource) continue;
        UINT after                        = UINT(b[i].Transition.StateAfter);
        st[b[i].Transition.pResource]     = after;
        if (after & D3D12_RESOURCE_STATE_RENDER_TARGET) gListLastRt[list] = b[i].Transition.pResource;
    }
}

// ---------------------------------------------------------------- readback + files (render thread, at Present)
float half2f(uint16_t h) {
    uint32_t s = (h >> 15) & 1u, e = (h >> 10) & 31u, m = h & 1023u;
    float    v = e == 0 ? std::ldexp(float(m), -24) : e == 31 ? 65504.0f : std::ldexp(float(m | 1024u), int(e) - 25);
    return s ? -v : v;
}
float uf(uint32_t v, int mbits) {
    uint32_t e = (v >> mbits) & 31u, m = v & ((1u << mbits) - 1u);
    if (e == 0) return std::ldexp(float(m), -14 - mbits);
    if (e == 31) return 65504.0f;
    return std::ldexp(float(m | (1u << mbits)), int(e) - 15 - mbits);
}
uint8_t lin8(float x) { return uint8_t(std::lround(std::pow(std::clamp(x, 0.0f, 1.0f), 1.0f / 2.2f) * 255.0f)); }
uint8_t un8(float x) { return uint8_t(std::lround(std::clamp(x, 0.0f, 1.0f) * 255.0f)); }

// One row -> RGBA8. false = format not handled.
bool toRgba8(DXGI_FORMAT f, uint8_t const* row, UINT w, uint8_t* out) {
    switch (f) {
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: memcpy(out, row, size_t(w) * 4); return true;
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8X8_UNORM:
        for (UINT x = 0; x < w; ++x) {
            out[4 * x] = row[4 * x + 2]; out[4 * x + 1] = row[4 * x + 1]; out[4 * x + 2] = row[4 * x];
            out[4 * x + 3] = f == DXGI_FORMAT_B8G8R8X8_UNORM ? 255 : row[4 * x + 3];
        }
        return true;
    case DXGI_FORMAT_R10G10B10A2_UNORM:
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
        for (UINT x = 0; x < w; ++x) {
            uint32_t v; memcpy(&v, row + 4 * x, 4);
            out[4 * x] = un8((v & 1023u) / 1023.0f); out[4 * x + 1] = un8(((v >> 10) & 1023u) / 1023.0f);
            out[4 * x + 2] = un8(((v >> 20) & 1023u) / 1023.0f); out[4 * x + 3] = un8((v >> 30) / 3.0f);
        }
        return true;
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
        for (UINT x = 0; x < w; ++x) {
            uint16_t c[4]; memcpy(c, row + 8 * x, 8);
            out[4 * x] = lin8(half2f(c[0])); out[4 * x + 1] = lin8(half2f(c[1])); out[4 * x + 2] = lin8(half2f(c[2]));
            out[4 * x + 3] = un8(half2f(c[3]));
        }
        return true;
    case DXGI_FORMAT_R11G11B10_FLOAT:
        for (UINT x = 0; x < w; ++x) {
            uint32_t v; memcpy(&v, row + 4 * x, 4);
            out[4 * x] = lin8(uf(v & 2047u, 6)); out[4 * x + 1] = lin8(uf((v >> 11) & 2047u, 6));
            out[4 * x + 2] = lin8(uf(v >> 22, 5)); out[4 * x + 3] = 255;
        }
        return true;
    default: return false;
    }
}

#pragma pack(push, 1)
struct BmpFile { uint16_t type; uint32_t size; uint16_t r1, r2; uint32_t off; };
struct BmpInfo { uint32_t size; int32_t w, h; uint16_t planes, bpp; uint32_t comp, img; int32_t xppm, yppm; uint32_t used, imp; };
#pragma pack(pop)

bool writeBmp(fs::path const& p, UINT w, UINT h, std::vector<uint8_t> const& rgba) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    uint32_t img = w * h * 4;
    BmpFile  fh{0x4D42, uint32_t(sizeof(BmpFile) + sizeof(BmpInfo)) + img, 0, 0, uint32_t(sizeof(BmpFile) + sizeof(BmpInfo))};
    BmpInfo  ih{uint32_t(sizeof(BmpInfo)), int32_t(w), -int32_t(h), 1, 32, 0, img, 2835, 2835, 0, 0}; // top-down BGRA
    f.write(reinterpret_cast<char const*>(&fh), sizeof fh);
    f.write(reinterpret_cast<char const*>(&ih), sizeof ih);
    std::vector<uint8_t> row(size_t(w) * 4);
    for (UINT y = 0; y < h; ++y) {
        uint8_t const* s = rgba.data() + size_t(y) * w * 4;
        for (UINT x = 0; x < w; ++x) { row[4 * x] = s[4 * x + 2]; row[4 * x + 1] = s[4 * x + 1]; row[4 * x + 2] = s[4 * x]; row[4 * x + 3] = s[4 * x + 3]; }
        f.write(reinterpret_cast<char const*>(row.data()), std::streamsize(row.size()));
    }
    return bool(f);
}

struct Readback {
    ComPtr<ID3D12Resource>             buf;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
    UINT                               rows = 0;
    UINT64                             rowBytes = 0, total = 0;
    D3D12_RESOURCE_DESC                desc{};
};

bool makeReadback(ID3D12Device* dev, D3D12_RESOURCE_DESC const& src, Readback& r) {
    r.desc               = src;
    D3D12_RESOURCE_DESC d = src;
    d.MipLevels = 1;
    d.DepthOrArraySize = 1;
    dev->GetCopyableFootprints(&d, 0, 1, 0, &r.fp, &r.rows, &r.rowBytes, &r.total);
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension        = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width            = r.total;
    bd.Height           = 1;
    bd.DepthOrArraySize = 1;
    bd.MipLevels        = 1;
    bd.SampleDesc.Count = 1;
    bd.Layout           = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return SUCCEEDED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&r.buf)));
}

void copyToReadback(ID3D12GraphicsCommandList* list, ID3D12Resource* tex, Readback& r) {
    D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
    dst.pResource       = r.buf.Get();
    dst.Type            = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint = r.fp;
    src.pResource        = tex;
    src.Type             = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    src.SubresourceIndex = 0;
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
}

// RGBA8 image from a mapped readback; empty = unsupported format
std::vector<uint8_t> decode(Readback& r) {
    std::vector<uint8_t> img;
    void*                p = nullptr;
    D3D12_RANGE          range{0, SIZE_T(r.total)};
    if (FAILED(r.buf->Map(0, &range, &p)) || !p) return img;
    UINT w = UINT(r.desc.Width), h = r.desc.Height;
    img.resize(size_t(w) * h * 4);
    bool ok = true;
    for (UINT y = 0; y < h && ok; ++y)
        ok = toRgba8(r.desc.Format, static_cast<uint8_t const*>(p) + r.fp.Offset + size_t(y) * r.fp.Footprint.RowPitch, w, img.data() + size_t(y) * w * 4);
    D3D12_RANGE none{0, 0};
    r.buf->Unmap(0, &none);
    if (!ok) img.clear();
    return img;
}

std::string stamp() {
    std::time_t t = std::time(nullptr);
    std::tm     tm{};
    localtime_s(&tm, &t);
    char b[32];
    std::strftime(b, sizeof b, "%Y%m%d-%H%M%S", &tm);
    return b;
}

void finish(ID3D12Device* dev, ID3D12CommandQueue* q, ID3D12Resource* bb) {
    std::lock_guard l(gMutex);
    std::ostringstream rep;
    fs::path           dir = gOutDir / stamp();
    std::error_code    ec;
    fs::create_directories(dir, ec);
    rep << "Renderer Foundation - Spatial GUI M0 capture spike\n"
        << "UI shader hashes loaded: " << gUiHashes.size() << "\n"
        << "UI pipelines with alpha fixed (v0.12): " << gUiAlphaFixed.load() << "\n"
        << "PSOs created (graphics desc): " << gPsoCreated.load() << ", tagged UI: " << gPsoUi.load()
        << ", created via pipeline-state stream (not inspected): " << gPsoStream.load() << "\n"
        << "RTVs tracked: " << gRtvRes.size() << " (CreateRenderTargetView calls " << gRtvCreated.load() << ", copied via CopyDescriptors* "
        << gRtvCopied.load() << " in " << gCopyCalls.load() << " RTV copy calls, barrier guesses " << gRtvGuess.size() << ")\n"
        << "Learned at Present (pre-hook handles -> back buffer): " << gLearned << "\n"
        << "Descriptor heaps seen: " << gHeaps.size() << " (RTV heaps created: " << gHeapsRtv.load() << ")\n"
        << "Frames watched: " << gCaptureFrames << "\n"
        << "UI draws seen: " << gRes.uiDraws << " (render target unknown for " << gRes.uiDrawsNoTarget << ", resolved by barrier guess "
        << gRes.uiDrawsGuessed << ")\n"
        << "First UI draw material: " << (gRes.firstUi.empty() ? "-" : gRes.firstUi) << "\n"
        << "Distinct UI render targets: " << gRes.uiTargets.size() << "\n";
    bool anyBb = false;
    for (size_t i = 0; i < gRes.uiTargets.size(); ++i) {
        bool isBb = gRes.uiTargets[i] == bb;
        anyBb |= isBb;
        rep << "  [" << i << "] " << gRes.uiTargetDescs[i] << (isBb ? "  <- current BACK BUFFER" : "") << "\n";
    }
    if (!gRes.unknown.empty()) {
        rep << "Unknown UI render-target handles (first = FIRST UNKNOWN):\n";
        for (auto& [h, n] : gRes.unknown) rep << "  0x" << hex64(h) << "  UI draws " << n << "  " << (h ? heapOf(h) : "no RT bound") << "\n";
    }
    rep << "Tracking frames:\n";
    for (auto& ln : gLearnLog) rep << "  " << ln << "\n";
    rep << "RTV heaps:\n";
    for (auto const& hi : gHeaps)
        if (hi.type == D3D12_DESCRIPTOR_HEAP_TYPE_RTV)
            rep << "  #" << hi.order << " start 0x" << hex64(hi.start) << " count " << hi.count << " inc " << hi.inc << "\n";
    if (!gRes.srcAHow.empty()) rep << "Snapshot A target resolved by: " << gRes.srcAHow << "\n";
    rep << "Snapshot A (before first UI draw): " << (gRes.noteA.empty() ? "not taken" : gRes.noteA)
        << (gRes.srcA ? "  " + descStr(gRes.descA) + (gRes.srcA == bb ? " (back buffer)" : " (intermediate target)") : "") << "\n";

    // readback of A (if copied) and B (back buffer, before RF draws anything)
    ComPtr<ID3D12CommandAllocator>    alloc;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence>               fence;
    Readback                          ra, rb;
    bool haveA = gRes.snapA && gRes.noteA == "copied";
    bool ok    = SUCCEEDED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc)))
          && SUCCEEDED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr, IID_PPV_ARGS(&list)))
          && SUCCEEDED(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))
          && makeReadback(dev, bb->GetDesc(), rb) && (!haveA || makeReadback(dev, gRes.descA, ra));
    std::vector<uint8_t> imgA, imgB;
    if (ok) {
        D3D12_RESOURCE_BARRIER br[2]{};
        UINT                   nb = 0;
        br[nb].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        br[nb].Transition = {bb, 0, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE};
        ++nb;
        if (haveA) {
            br[nb].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            br[nb].Transition = {gRes.snapA.Get(), 0, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE};
            ++nb;
        }
        list->ResourceBarrier(nb, br);
        copyToReadback(list.Get(), bb, rb);
        if (haveA) copyToReadback(list.Get(), gRes.snapA.Get(), ra);
        std::swap(br[0].Transition.StateBefore, br[0].Transition.StateAfter);
        list->ResourceBarrier(1, br);
        bool const closed = SUCCEEDED(list->Close());
        rf::dred::crumb(list.Get(), "UI capture: snapshot readback list (closed ok)", closed);
        ID3D12CommandList* lists[] = {list.Get()};
        if (closed) q->ExecuteCommandLists(1, lists);
        HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        q->Signal(fence.Get(), 1);
        bool done = fence->GetCompletedValue() >= 1;
        if (!done && ev && SUCCEEDED(fence->SetEventOnCompletion(1, ev))) done = WaitForSingleObject(ev, 2000) == WAIT_OBJECT_0;
        if (ev) CloseHandle(ev);
        if (!done) rep << "GPU readback timed out\n";
        else {
            imgB = decode(rb);
            if (haveA) imgA = decode(ra);
        }
    } else rep << "could not create readback resources\n";

    UINT w = UINT(rb.desc.Width), h = rb.desc.Height;
    rep << "Snapshot B (back buffer at Present): " << descStr(rb.desc) << (imgB.empty() ? "  NOT decoded" : "  written b.bmp") << "\n";
    if (!imgB.empty()) writeBmp(dir / "b.bmp", w, h, imgB);
    if (!imgA.empty()) {
        writeBmp(dir / "a.bmp", UINT(ra.desc.Width), ra.desc.Height, imgA);
        rep << "Snapshot A written a.bmp\n";
    } else if (haveA) rep << "Snapshot A NOT decoded (" << fmtName(ra.desc.Format) << ")\n";

    long changed = 0;
    UINT x0 = w, y0 = h, x1 = 0, y1 = 0;
    bool comparable = !imgA.empty() && !imgB.empty() && ra.desc.Width == rb.desc.Width && ra.desc.Height == rb.desc.Height;
    if (comparable) {
        std::vector<uint8_t> diff(imgB.size(), 0);
        for (UINT y = 0; y < h; ++y)
            for (UINT x = 0; x < w; ++x) {
                size_t i = (size_t(y) * w + x) * 4;
                int    m = 0;
                for (int c = 0; c < 3; ++c) m = std::max(m, std::abs(int(imgB[i + c]) - int(imgA[i + c])));
                if (m > 2) {
                    ++changed;
                    x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x); y1 = std::max(y1, y);
                    // UI pixels in their own colour, rest black
                    diff[i] = imgB[i]; diff[i + 1] = imgB[i + 1]; diff[i + 2] = imgB[i + 2];
                }
                diff[i + 3] = 255;
            }
        writeBmp(dir / "diff.bmp", w, h, diff);
        rep << "Changed pixels B vs A: " << changed << " of " << (long(w) * long(h));
        if (changed) rep << ", bounding box " << x0 << "," << y0 << " - " << x1 << "," << y1;
        rep << "  (diff.bmp = B where it differs from A)\n";
    }

    if (gRes.uiDraws == 0)
        gVerdict = gPsoUi.load() == 0
                       ? "NO UI PIPELINES TAGGED - the game's pixel shaders don't match ui_shaders.txt (see seen_ps_hashes.txt"
                         + std::string(gPsoStream.load() ? "; it also builds PSOs from pipeline-state streams" : "") + ")"
                       : "no UI draw in the watched frames - open the inventory, then press F7";
    else if (!gRes.srcA) gVerdict = "UI draws seen but their render target is unknown (RTVs copied, not created?)";
    else if (comparable && changed > 0 && gRes.srcA == bb)
        gVerdict = "METHOD 1 VIABLE: UI draws straight into the back buffer; diff.bmp holds it (" + std::to_string(changed) + " px)";
    else if (gRes.srcA != bb)
        gVerdict = "UI draws into an INTERMEDIATE target (see list) - try method 2 on that target, or diff after its composite";
    else gVerdict = "UI target is the back buffer but no difference found (UI drawn earlier/later than tracked?)";
    rep << "VERDICT: " << gVerdict << "\n";

    std::ofstream(dir / "report.txt") << rep.str();
    {
        std::vector<std::pair<uint64_t, std::pair<size_t, uint32_t>>> seen(gSeenPs.begin(), gSeenPs.end());
        std::sort(seen.begin(), seen.end(), [](auto& a, auto& b) { return a.second.second > b.second.second; });
        std::ofstream s(dir / "seen_ps_hashes.txt");
        s << "# every pixel shader the game built a PSO with: <fnv1a64> <bytes> <psos> [ui tag]\n";
        for (auto& [k, v] : seen) {
            auto it = gUiHashes.find(k);
            s << hex64(k) << " " << v.first << " " << v.second << (it != gUiHashes.end() ? "  UI " + it->second : "") << "\n";
        }
    }
    gStatus = "done -> " + dir.string();
    ll_shim::info("[RF] UI capture: " + gVerdict + " (" + dir.string() + ")");
}

void resetResult() {
    std::lock_guard l(gMutex);
    gRes = Result{};
    gListRt0.clear();
    gListPso.clear();
    gListLastRt.clear();
    gListResState.clear();
    gRtvGuess.clear();
    gFrameUnknownUi.clear();
    gFrameUiDraws = 0;
    gTrackFrames  = 0;
    gLearnLog.clear();
    gTookA         = false;
    gCaptureFrames = 0;
    gVerdict.clear();
    gStatus = "learning render targets (up to 12 frames)";
}
} // namespace

void init(fs::path const& configDir, fs::path const& outDir) {
    gConfigDir = configDir;
    gOutDir    = outDir;
    gUiHashes.clear();
    std::ifstream in(configDir / "ui_shaders.txt");
    std::string   line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        auto sp = line.find(' ');
        if (sp == std::string::npos) continue;
        try {
            gUiHashes[std::stoull(line.substr(0, sp), nullptr, 16)] = line.substr(sp + 1);
        } catch (...) {}
    }
}

bool install(Targets const& t) {
    if (gInstalled) return true;
    void* tg[kHooks]  = {t.createGraphicsPso, t.createStreamPso, t.createRtv,  t.setPso,          t.omSetRts,     t.drawInstanced,
                         t.drawIndexed,       t.createHeap,      t.copyDescs, t.copyDescsSimple, t.resourceBarrier,
                         t.iaSetTopology,     t.iaSetVb,         t.setHeaps,  t.setRootSig,     t.setTable,
                         t.setConst,          t.setConsts,       t.setCbv,    t.setSrv,          t.setUav,
                         t.createSrv,         t.iaSetIb,         t.createDsv, t.createRootSig,   t.close,
                         t.clearDsv,          t.clearRtv};
    void* det[kHooks] = {reinterpret_cast<void*>(&createGpsHook), reinterpret_cast<void*>(&createStreamPsoHook),
                         reinterpret_cast<void*>(&createRtvHook), reinterpret_cast<void*>(&setPsoHook),
                         reinterpret_cast<void*>(&omSetHook),     reinterpret_cast<void*>(&drawHook),
                         reinterpret_cast<void*>(&drawIdxHook),   reinterpret_cast<void*>(&createHeapHook),
                         reinterpret_cast<void*>(&copyDescsHook), reinterpret_cast<void*>(&copySimpleHook),
                         reinterpret_cast<void*>(&barrierHook),   reinterpret_cast<void*>(&topoHook),
                         reinterpret_cast<void*>(&setVbHook),     reinterpret_cast<void*>(&setHeapsHook),
                         reinterpret_cast<void*>(&setRootSigHook), reinterpret_cast<void*>(&setTableHook),
                         reinterpret_cast<void*>(&setConstHook),  reinterpret_cast<void*>(&setConstsHook),
                         reinterpret_cast<void*>(&setAddrHook<18, 3>), reinterpret_cast<void*>(&setAddrHook<19, 4>),
                         reinterpret_cast<void*>(&setAddrHook<20, 5>), reinterpret_cast<void*>(&createSrvHook),
                         reinterpret_cast<void*>(&setIbHook),     reinterpret_cast<void*>(&createDsvHook),
                         reinterpret_cast<void*>(&createRsHook),  reinterpret_cast<void*>(&closeHook),
                         reinterpret_cast<void*>(&clearDsvHook),  reinterpret_cast<void*>(&clearRtvHook)};
    int ok = 0;
    for (int i = 0; i < kHooks; ++i) {
        if (!tg[i]) continue;
        gDet[i] = det[i];
        if (ll_shim::hook(tg[i], det[i], &gOrig[i]) == 0) { gTgt[i] = tg[i]; ++ok; }
        else ll_shim::warn("[RF] UI capture hook " + std::to_string(i) + " failed");
    }
    // without the create/draw hooks the spike can't work; keep whatever installed (they only pass through when idle)
    gInstalled = true;
    gStatus    = gUiHashes.empty() ? "config/ui_shaders.txt missing or empty" : "idle - open a screen and press F7";
    ll_shim::info("[RF] UI capture spike: " + std::to_string(ok) + "/" + std::to_string(kHooks) + " hooks, " +
                  std::to_string(gUiHashes.size()) + " UI shader hashes");
    return ok > 0;
}

void uninstall() {
    for (int i = 0; i < kHooks; ++i)
        if (gTgt[i]) ll_shim::unhook(gTgt[i], gDet[i]);
    gInstalled = false;
}

void request() {
    if (gInstalled) gRequest = true;
}

void writeText(char const* name, char const* text) {
    std::error_code ec;
    fs::create_directories(gOutDir, ec);
    std::ofstream(gOutDir / name) << text;
}

long uiAlphaFixedCount() { return gUiAlphaFixed.load(); }
long pipelinesSeen() { return gPsoCreated.load() + gPsoStream.load(); }
void requestLearn() {
    if (!gInstalled) return;
    {
        std::lock_guard l(gMutex);
        if (!gBbHandles.empty()) return;
    }
    gLearnOnly = true;
    gRequest   = true;
}

void ownDraws(bool on) { gInSnapshot = on; }
bool isUiPipeline(ID3D12PipelineState* pso) {
    std::lock_guard l(gMutex);
    return gUiPso.count(pso) != 0;
}
bool haveUiShaderList() {
    std::lock_guard l(gMutex);
    return !gUiHashes.empty();
}
ID3D12Resource* rtvResourceOf(size_t handle) {   // for World FX: only a target that is still alive (never a freed one)
    ID3D12Resource* const r = rtvResource(SIZE_T(handle));
    return rf::glassarmor::isAlive(r) ? r : nullptr;
}
long lastFrameUiDraws() { return gLastFrameUiDraws.load(); }
std::string leakNote() {
    char b[400];
    long mn = 1 << 30, mx = 0, zero = 0, low = 0;
    int  n  = std::min(gDrawHistN, 256);
    for (int i = 0; i < n; ++i) { mn = std::min(mn, gDrawHist[i]); mx = std::max(mx, gDrawHist[i]); }
    for (int i = 0; i < n; ++i) { if (gDrawHist[i] == 0) ++zero; else if (gDrawHist[i] * 10 < mx * 9) ++low; }
    snprintf(b, sizeof b, "UI draws to the screen while redirecting: %ld, other draws to the screen after the UI began: %ld, frames with either: %ld, back-buffer binds of non-UI lists left alone: %ld\n"
             "UI draws per frame (last %d frames): min %ld max %ld, frames with none %ld, frames under 90%% of the max %ld",
             gLeakUi.load(), gLeakOther.load(), gLeakFrames.load(), gSparedBinds.load(), n, n ? mn : 0, mx, zero, low);
    return b;
}
void beforeOverlay(ID3D12Device* device, ID3D12CommandQueue* queue, ID3D12Resource* bb) {
    if (!gInstalled || !device || !queue || !bb) return;
    {
        std::lock_guard l(gMutex);
        if (gBbRes.size() > 16) gBbRes.clear();   // a resized swap chain: start again
        gBbRes.insert(bb);
    }
    rf::glassarmor::onPresent(device, queue);
    rf::pano::onPresent();   // [Main Menu] panorama capture
    rf::worldfx::onPresent(device, queue);
    if (gLeakFrameNow.exchange(0)) ++gLeakFrames;
    {
        long n = gPanelUiDraws.exchange(0);
        gLastFrameUiDraws = n;
        gDrawHist[gDrawHistN++ & 255] = n;
    }
    gFrameRedirect = false;
    {
        std::lock_guard l(gMutex);
        gListOnPanel.clear(); // the game re-binds its targets every frame
        gListUi.clear();
    }
    int s = gState.load();
    if (s == Idle) {
        if (gRequest.exchange(false)) {
            resetResult();
            gState = Tracking; // this frame: learn which RT every list binds
        }
        return;
    }
    if (s == Tracking) {
        std::lock_guard l(gMutex);
        ++gTrackFrames;
        std::string line = "frame " + std::to_string(gTrackFrames) + ": UI draws " + std::to_string(gFrameUiDraws) + ", unknown handles " +
                           std::to_string(gFrameUnknownUi.size());
        if (gFrameUnknownUi.size() == 1) {
            SIZE_T h   = gFrameUnknownUi.begin()->first;
            rf::glassarmor::tagAlive(bb);
            gRtvRes[h] = bb;
            gBbHandles.insert(h);
            rf::dred::crumb(nullptr, "UI panel: learned a back-buffer rtv handle", h, 0, gBbHandles.size());
            ++gLearned;
            line += " -> learned 0x" + hex64(h) + " = back buffer " + descStr(bb->GetDesc());
        }
        if (gLearnLog.size() < 16) gLearnLog.push_back(line);
        bool clean = gFrameUiDraws > 0 && gFrameUnknownUi.empty();
        gFrameUnknownUi.clear();
        gFrameUiDraws = 0;
        if ((clean && gTrackFrames >= 2) || gTrackFrames >= 12) {
            if (gLearnOnly.exchange(false)) {
                gState  = Idle;
                gStatus = "learned " + std::to_string(gBbHandles.size()) + " back-buffer RTVs (panel)";
            } else {
                gState  = Capturing;
                gStatus = "capturing";
            }
        }
        return;
    }
    // Capturing: the frame that just ended was watched
    ++gCaptureFrames;
    if (!gTookA && gCaptureFrames < 30) return; // no UI draw yet: keep watching up to 30 frames
    gState = Idle;
    finish(device, queue, bb);
}

void drawUi() {
    if (!ImGui::CollapsingHeader("Spatial GUI spike (M0)")) return;
    ImGui::Indent();
    if (!RfOptions::uiCaptureSpike) {
        ImGui::TextWrapped("Off. Set \"uiCaptureSpike\": true in RendererFoundation.json and restart the game.");
    } else {
        std::lock_guard l(gMutex);
        ImGui::Text("UI shader hashes: %zu   PSOs: %ld   UI PSOs: %ld   stream PSOs: %ld", gUiHashes.size(), gPsoCreated.load(),
                    gPsoUi.load(), gPsoStream.load());
        if (ImGui::Button("Capture next frame")) request();
        ImGui::SameLine();
        ImGui::TextDisabled("(or F7 with the inventory open)");
        ImGui::TextWrapped("Status: %s", gStatus.c_str());
        if (!gVerdict.empty()) ImGui::TextWrapped("Result: %s", gVerdict.c_str());
    }
    ImGui::Unindent();
}

void noteRtv(size_t h, void* res) {
    rf::glassarmor::tagAlive(static_cast<ID3D12Resource*>(res));
    std::lock_guard l(gMutex);
    ++gRtvCreated;
    if (res) gRtvRes[h] = static_cast<ID3D12Resource*>(res);
    else gRtvRes.erase(h);
    gRtvGuess.erase(h);
}

bool gpuDescToCpu(unsigned long long gpu, size_t& cpu, unsigned& inc) {
    std::lock_guard l(gMutex);
    for (auto const& hi : gHeaps)
        if (hi.gpuStart && gpu >= hi.gpuStart && gpu < hi.gpuStart + UINT64(hi.count) * hi.inc) {
            cpu = hi.start + SIZE_T(gpu - hi.gpuStart);
            inc = hi.inc;
            return true;
        }
    return false;
}

std::vector<std::pair<unsigned, unsigned long long>> rootTables(void* list) {
    std::vector<std::pair<unsigned, unsigned long long>> out;
    std::lock_guard l(gMutex);
    auto it = gListRoot.find(static_cast<ID3D12GraphicsCommandList*>(list));
    if (it == gListRoot.end()) return out;
    for (auto const& [i, a] : it->second.args)
        if (a.type == 1) out.emplace_back(i, a.v);
    return out;
}

} // namespace rf::uicapture
