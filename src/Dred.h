#pragma once
struct ID3D12Device;
namespace rf::dred {
void beforeDevice();             // before the game makes its device: turn DRED on (only with config/Dred.txt)
void watch(ID3D12Device* dev);   // the game's device: report if it is removed / the driver faults
void check();                    // once per Present
bool on();
// Always on (no config): a short trail of what RF recorded into which command list, and a crash-safe note the moment a
// command list fails to Close (an invalid call was recorded into it - executing it removes the device) or the device
// is seen removed. Written straight to logs/rf_gpu_crash.txt (survives the crash; latest.log loses its last minute).
void crumb(void const* list, char const* what, unsigned long long a = 0, unsigned long long b = 0, unsigned long long c = 0);
void closeFailed(void const* list, long hr);
// Safe mode: two runs in a row that ended in a lost GPU device (or a command list of ours that failed to Close) and this
// run starts with the passes that write into the game's world lists switched off (World FX pass, glass replays) - the
// game stays playable instead of crashing on every start. Ten clean minutes end it: the next run is a normal one.
// State: config/GpuCrash.txt ("streak N"). Delete the file to leave safe mode by hand.
bool safeMode();
// Hang report (always on): check() is the game's heartbeat (every Present and every command list Close). When it stops
// for 15 s while the game is the window in front, a watcher thread writes mods/RendererFoundation/logs/hang/
// rf_hang_<time>.dmp (threads + stacks) and .txt (every thread's stack as module + offset). At most two per run, the
// four newest are kept. (2026-12-29: the game froze on the main menu with 0% CPU and left nothing to look at.)
} // namespace rf::dred
