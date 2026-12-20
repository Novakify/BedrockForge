// PvP Coach: the Windows bits (key states for the W-tap / strafe analysis). Reads your own keys only.
#include <windows.h>

namespace bedrock_forge::client::pvpcoach {
bool keyDown(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }
bool gameFocused() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}
} // namespace bedrock_forge::client::pvpcoach
