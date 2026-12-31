// LyricsFlow port - Windows/Bedrock side. Original code for Bedrock Forge.
//   Http_win.cpp     WinHTTP transport for the lyric search
//   Smtc_win.cpp     Windows media session (SMTC) via C++/WinRT: title/artist/position/state + play/pause/skip/seek
//   Runtime_win.cpp  the BF module: media thread, lyric fetch thread, per-frame Engine update, keybinds, config
//   World_win.cpp    IWorld over LeviLamina's BlockSource / players (placement raycasts, letter collisions)
#pragma once
#ifdef _WIN32
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <map>

#include "lyrics/core/Bands.h"
#include "lyrics/core/Fetcher.h"
#include "lyrics/core/Glyphs.h"
#include "lyrics/core/Media.h"
#include "lyrics/core/Panel.h"

namespace bf::lyrics::win {

/// [BF] open a file in Notepad (the lyric override editor). Shell_win.cpp
void openInNotepad(std::filesystem::path const& p);
/// [BF] Clip mode: press a key combo system-wide (virtual keys, modifiers first), on a short-lived thread. Shell_win.cpp
void pressHotkey(int const* vks, int count);
/// [BF] Clip to TikTok: wait for the recorder's new clip in `folder` (90 s), then make a vertical 1080x1920 copy next
/// to it with ffmpeg (hint / local / PATH / winget), on a low-priority background process. Logged to logFile.
void verticalClip(std::filesystem::path folder, std::filesystem::path ffmpegHint, std::filesystem::path localFfmpeg, std::filesystem::path logFile);

fetch::HttpResponse httpGet(std::string const& url, fetch::Headers const& headers, int64_t deadlineMs);

/// GlobalSystemMediaTransportControls. All calls block; use from a worker thread (it joins the MTA itself).
class Smtc {
public:
    Smtc();
    ~Smtc();
    /// Current session for the source filter (playing sessions first, like LyricsFlow); nullopt = nothing playing.
    std::optional<MediaSample> poll(Source src);
    void        playPause();
    void        next();
    void        previous();
    void        seek(int64_t ms);
    void        cycleRepeat(); // off -> list -> track -> off
    /// Cover art of the current session (PNG / JPEG bytes as the app provides them), empty if none.
    std::vector<uint8_t> thumbnail();
    std::string status() const; // "playing" / "paused" / "nothing" / "open_spotify" / "unsupported"
    bool        available() const;

private:
    struct Impl;
    std::unique_ptr<Impl> mImpl;
};

/// [BF] Decode image bytes (PNG / JPEG) to a small RGBA8 thumbnail (size x size). Empty on failure. Blocking, any
/// worker thread (WinRT BitmapDecoder).
std::vector<uint8_t> decodeSmallRgba(std::vector<uint8_t> const& bytes, uint32_t size);

/// [BF] Bass hits from what the PC is playing (WASAPI loopback, Audio_win.cpp). bassWanted(false) closes the device.
void  bassStart();
void  bassStop();
void  bassWanted(bool on);
/// 0..1, 1 on a hard bass hit, decaying; *live = audio is coming in right now.
float bassLevel(float dt, bool* live);
/// [BF] Song Memory: keep the loopback open while a song plays, and the 50 ms band frames it produced since the last call
void      memoryWanted(bool on);
void      audioFrames(std::vector<BandFrame>& out);
BandFrame audioLatest();
std::string audioDevice(); // [LyricsForge] the output the loopback listens to
/// [BF] stereo balance of what is playing, -1 left .. +1 right (0 when silent / mono)
float audioBalance();

/// Called from Core::enable(): registers the "lyricsflow" module (off by default), keybinds and threads.
/// modDir = mods/BedrockForgeCore (fonts under resources/lyricsflow/fonts), configDir = its config folder.
void install(std::filesystem::path const& modDir, std::filesystem::path const& configDir);
void uninstall();
/// Local player hit something or got hurt (Combat Safe dims lyrics for combatHoldMs). Any thread.
void noteCombat();

/// [BF] What Bedrock Forge's glass client menu draws with: the Outfit MSDF fonts (always kept in an atlas slot) and
/// the white icon atlas (resources/client). Fonts are null until their atlas is slotted. Any thread.
struct ClientUiAssets {
    Font const*                   regular = nullptr;
    Font const*                   bold    = nullptr;
    int                           icons   = -1; // atlas index, -1 = missing
    std::map<std::string, UiRect> iconRects;
};
ClientUiAssets clientUiAssets();
/// Open the LyricsFlow world panel on the next HUD frame (the menu closes first, the panel needs the HUD view).
void requestPanel();
/// ... and on a page (Panel::Tab as int; fxPage = the FX tab's sub page or -1). The menu's settings search uses it.
void requestPanelAt(int tab, int fxPage);
/// [LyricsForge] Video screen (Screen_win.cpp). A window the screen can show: key = "exe|title" (or "@monitor:N").
struct ScreenSource {
    std::string key, label;
    uint64_t    hwnd = 0;
    int         monitor = -1;
};
/// Visible top-level windows with a title (not Minecraft's own, not tool windows) + one entry per monitor. ~1 ms.
std::vector<ScreenSource> screenSources();
/// Every HUD frame: what RF should capture (BF_GetScreenConfig). Resolves cfg.screenWindow to a window (keeps the same
/// window while it lives, else the same title, else the same app); returns the label of what it found ("" = none).
std::string screenUpdate(Config const& cfg, bool inWorld);
/// What RF reports (BF_PutScreenStatus): one short line for the panel, and whether a picture is coming in.
std::string screenStatusLine();
bool        screenLive();

/// LyricsFlow's own on/off (the O key): lyrics drawn or not, independent of the module.
bool lyricsShown();
void setLyricsShown(bool on);

/// [BF] Now Playing card (client HUD, Purxiy "Spotify player"): what is playing and the line being sung.
struct NowPlaying {
    std::string title, artist, sourceApp, line, nextLine;
    int64_t     positionMs = 0, durationMs = 0;
    bool        playing = false, hasTrack = false;
    uint32_t    accent = 0; // vivid colour from the cover art (0xRRGGBB, 0 = none)
};
bool nowPlaying(NowPlaying& out);
/// [BF] LyricsForge Player only: the media player (L panel, the Player HUD card, media keys) and no lyrics / sky / Director.
void setPlayerOnly(bool on);
bool playerOnly();
/// [BF] media keys: 0 play / pause, 1 next, 2 previous (Apple Music, Spotify, any player that shows in Windows' media controls)
void mediaCommand(int which);
void testCommand(std::string const& c);   // dev test hook: "panel", "tab N", "{json settings}"

} // namespace bf::lyrics::win
#endif
