// LyricsFlow port - world panel (see Panel.h). Ported from LyricsFlow 2.1 app.cosmetic.WorldPanel (374m, MIT) for
// Novak's personal build: layout, sizes, colours, timings and option mapping follow the 2.1 bytecode. Original C++.
//
// Differences, on purpose:
// - Unicode glyphs the Minecraft font draws through its fallback fonts (play / pause / skip / repeat / note / close)
//   are drawn with LyricsFlow's own icon PNGs from the UI atlas.
// - Radial-gradient discs (Java ring()) are drawn as flat discs.
// - The Cosmetics tab (hats, death animations, glow ring: not in the Bedrock port) is the FPS page instead.
// - "Normal" / "Open full menu" / "Back to the normal menu" ask the game side to open Bedrock Forge's menu (there is no
//   LyricsFlow full-screen menu in the port yet).
// - Sliders also follow a held click ([BF] drag); Java sets them on the click only.
#include "lyrics/core/Panel.h"
#include "lyrics/core/Studio.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>

#include "lyrics/core/Perf.h"
#include "lyrics/core/Text.h"

namespace bf::lyrics {

namespace {
// WorldPanel constants (RGB)
// LyricsFlow 1.0 "Menu color": these seven follow Config::menuColor (0 = the WorldPanel purple below). Set by
// applyMenuColor() at the top of every Panel::frame (render thread only).
uint32_t ACCENT  = 0x9D7DFF; // 10321407
uint32_t ACCENT2 = 0xDCD0FF; // 14471167
uint32_t DEEP2   = 0x7A5AE8; // 8018664 (selected gradient bottom)
uint32_t TOP     = 0x1A1634; // 1709620
uint32_t BOTTOM  = 0x0B0A17; // 723479
uint32_t EDGE1   = 0xB9A9F0; // 12167664 (border top)
uint32_t EDGE2   = 0x6E58C8; // 7231688  (border bottom)
uint32_t BTN_IN  = 0x2A2645; // 2762309
uint32_t mixRgb(uint32_t a, uint32_t b, float t) {
    auto ch = [&](int sh) { float x = float((a >> sh) & 255), y = float((b >> sh) & 255); return uint32_t(x + (y - x) * t + 0.5f) << sh; };
    return ch(16) | ch(8) | ch(0);
}
// the same idea as LyricsFlow's refreshPalette(): neutral dark cards tinted a little by the colour, the colour itself
// (a touch lighter) for switches and the selected state
void applyMenuColor(uint32_t m) {
    static uint32_t last = 0xFF000000u;
    m &= 0xFFFFFF;
    if (m == last) return;
    last = m;
    if (m == 0) {
        ACCENT = 0x9D7DFF; ACCENT2 = 0xDCD0FF; DEEP2 = 0x7A5AE8; TOP = 0x1A1634; BOTTOM = 0x0B0A17; EDGE1 = 0xB9A9F0; EDGE2 = 0x6E58C8; BTN_IN = 0x2A2645;
        return;
    }
    ACCENT  = mixRgb(m, 0xFFFFFF, 0.12f);
    ACCENT2 = mixRgb(m, 0xFFFFFF, 0.62f);
    DEEP2   = mixRgb(m, 0x000000, 0.22f);
    TOP     = mixRgb(0x17171C, m, 0.16f);
    BOTTOM  = mixRgb(0x0F0F12, m, 0.07f);
    EDGE1   = mixRgb(m, 0xFFFFFF, 0.45f);
    EDGE2   = mixRgb(m, 0x000000, 0.25f);
    BTN_IN  = mixRgb(0x26262E, m, 0.20f);
}
constexpr uint32_t WHITE   = 0xFFFFFF;
constexpr uint32_t GREY    = 0xC5C5C5; // 12961221
constexpr uint32_t GREEN   = 0x1ED760; // 2021216
constexpr uint32_t CLOSE_R = 0xFF5A7A; // 16734842
constexpr uint32_t NOCOVER = 0x2C2C36; // 2894902

float clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }
float outCubic(float t) { t = 1 - t; return 1 - t * t * t; }
float inOut(float t) { return t < 0.5f ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3.0f) / 2; }
uint32_t lerpRgb(uint32_t a, uint32_t b, float t) {
    t = clamp01(t);
    auto ch = [&](int s) { return uint32_t(std::lround(float((a >> s) & 255) + (float((b >> s) & 255) - float((a >> s) & 255)) * t)) << s; };
    return ch(16) | ch(8) | ch(0);
}
uint32_t opaque(uint32_t rgb) { return 0xFF000000u | (rgb & 0xFFFFFF); }

std::string fmtTime(int64_t ms) { // WorldPanel.fmt: m:ss
    int64_t s = std::max<int64_t>(0, ms / 1000);
    char    b[24];
    std::snprintf(b, sizeof b, "%d:%02d", int(s / 60), int(s % 60));
    return b;
}
std::string fontName(std::string const& id) {
    static std::map<std::string, std::string> const names{{"lyricsflow_script", "LyricsForge"}, {"outfit", "Outfit"}, {"outfit_bold", "Outfit Bold"},
                                                          {"greatvibes", "Great Vibes"},       {"kaushan", "Kaushan"}, {"dancing", "Dancing"},
                                                          {"pacifico", "Pacifico"},            {"poppins", "Poppins"}, {"minecraft", "Minecraft"},
                                                          // [BF] display fonts (OFL / Apache, Google Fonts)
                                                          {"bebas", "Bebas Tall"}, {"bangers", "Comic Bangers"}, {"monoton", "Neon Tubes"},
                                                          {"gothic", "Gothic"}, {"creepster", "Creepy"}, {"arcade", "Arcade Pixel"},
                                                          {"orbitron", "Sci-Fi"}, {"marker", "Marker"}, {"glitch", "Glitch"},
                                                          {"typewriter", "Typewriter"}, {"abril", "Fat Serif"}, {"fredoka", "Bubble"},
                                                          {"righteous", "Retro"}, {"rocksalt", "Scribble"}, {"nosifer", "Blood Drip"},
                                                          {"audiowide", "Racing"}, {"shrikhand", "Groovy"}, {"cinzel", "Royal"},
                                                          // [BF] LyricsFlow 2.2
                                                          {"caveatbrush", "Brush"}, {"comfortaa", "Comfortaa"}, {"lobster", "Lobster"},
                                                          // LyricsFlow 1.0: the rest of its lyric fonts
                                                          {"courgette", "Courgette"}, {"damion", "Damion"}, {"grandhotel", "Grand Hotel"},
                                                          {"marck", "Marck Script"}, {"norican", "Norican"}, {"quicksand", "Quicksand"},
                                                          {"syne", "Syne"}, {"yellowtail", "Yellowtail"}, {"yesteryear", "Yesteryear"}};
    auto it = names.find(id);
    return it == names.end() ? id : it->second;
}
} // namespace

std::vector<Panel::SkyPresetInfo> const& Panel::skyOrder() { // SkyPreset.order() + enum colours (top, horizon)
    static std::vector<SkyPresetInfo> const v{
        {"summer", "Summer Day", 0x1C5CD6, 0xB0D6F8},         {"dawn", "Pastel Dawn", 0x4676E6, 0xFFC4CE}, // realistic
        {"dusk", "Wildfire Dusk", 0x2E2878, 0xFF8448},        {"bright_night", "Bright Night", 0x140E46, 0x2860BE},
        {"silver_lining", "Silver Lining", 0x2854AA, 0xC4D6E8},
        {"vortex", "Vortex", 0x05040F, 0x1A0E3A},             {"plasma", "Plasma", 0x02040E, 0x0E1A3A}, // LyricsFlow 1.0
        {"kaleido", "Kaleidoscope", 0x080414, 0x241040},      {"hologrid", "Hologram", 0x010A10, 0x05303A},
        {"twin_suns", "Twin Suns", 0x1A0A2A, 0xC25A3A},       {"crystal", "Crystal", 0x060A1A, 0x1C3050},
        {"fireworks", "Fireworks", 0x03040C, 0x161A34},       {"saturn", "Giant Planet", 0x04060E, 0x1A2238},
        {"biolume", "Biolume", 0x010812, 0x063040},           {"meteor_shower", "Meteor Shower", 0x02030A, 0x111A30},
        {"rift", "Rift", 0x03030C, 0x1A0B2E},                 {"supernova", "Supernova", 0x040612, 0x101A3A}, // LyricsFlow 2.2
        {"warp", "Warp", 0x020512, 0x0A1C40},                 {"silk", "Silk", 0x02100E, 0x0B3A3A},
        {"eclipse", "Eclipse", 0x050A1E, 0x7A3A1C},
        {"inferno", "Inferno", 0x1A0402, 0x7A1C06},           {"matrix", "Matrix", 0x000804, 0x021C0C},
        {"prism", "Prism", 0x070414, 0x1A1036},               {"pulsar", "Pulsar", 0x02030C, 0x0A1430},
        {"aquarell", "Watercolor", 0xE6C8E8, 0xFFE4D2},        {"synthwave", "Synthwave", 0x0B0524, 0x5A1A6E},
        {"aurora", "Aurora", 0x020A14, 0x0B2A33},             {"nebula", "Nebula", 0x07031A, 0x1E0A3A},
        {"black_hole", "Black hole", 0x010005, 0x0B0618},     {"event_horizon", "Event Horizon", 0x000000, 0x2A1206}, {"deep_voyage", "Deep Voyage", 0x000000, 0x0A1E2A}, {"mirror_sky", "Mirror Sky", 0x0034F0, 0x96E8FF}, {"lake_sunset", "Lake Sunset", 0x42488C, 0xFF7820}, {"lupine_sunset", "Lupine Sunset", 0x52288C, 0xFF7A2A},     {"cosmos", "Cosmos", 0x03020C, 0x12092C},
        {"neon_city", "Neon City", 0x050816, 0x2A0E4A},       {"golden_hour", "Golden Hour", 0x2A2350, 0xFF9C5C},
        {"cotton_candy", "Cotton candy", 0x4F90F5, 0xFFC8E4}, {"sakura", "Sakura", 0x3A1A4C, 0xFFB4D9},
        {"frost", "Frost night", 0x0A1A30, 0x5F94C8},         {"midnight", "Midnight", 0x02030A, 0x101A3A},
        {"deep_sea", "Deep Sea", 0x02171E, 0x0B4A5A},         {"blood_moon", "Blood Moon", 0x150306, 0x4A0A12},
        {"storm", "Storm", 0x0E1118, 0x2E3442},               {"custom", "Custom sky", 0x0A0618, 0x2A1648},
    };
    return v;
}

// LyricsFlow 1.0 "Search settings" (its search box finds a setting by name; here the Bedrock Forge menu's search does it
// and opens the panel on the page). One row per control: label, the help line, where it is.
std::vector<Panel::SettingRef> const& Panel::settingsIndex() {
    static std::vector<SettingRef> const v{
        {"Sky", "Replace the Minecraft sky with a LyricsForge sky", "Sky", Tab::Sky, -1},
        {"Random", "A different sky for every song", "Sky", Tab::Sky, -1},
        {"Strength", "How much the effect shows", "Sky", Tab::Sky, -1},
        {"Speed", "How fast it moves", "Sky", Tab::Sky, -1},
        {"Pattern", "Size of the sky's shapes: small and busy or big and calm", "Sky", Tab::Sky, -1},
        {"Lyrics in the sky", "Show the song's lyrics in the world", "Lyrics", Tab::Lyrics, -1},
        {"Floating words", "Words float near you instead of far up in the sky", "Lyrics", Tab::Lyrics, -1},
        {"Follow view", "The line in the sky turns with you when you look away from it", "Lyrics", Tab::Lyrics, -1},
        {"Beat pulse", "Words pulse with the beat", "Lyrics", Tab::Lyrics, -1},
        {"Music notes", "Little notes float up while music plays", "Lyrics", Tab::Lyrics, -1},
        {"Sky reacts", "The sky moves and flashes with the music", "Lyrics", Tab::Lyrics, -1},
        {"Underground", "Keep showing lyrics in caves and indoors", "Lyrics", Tab::Lyrics, -1},
        {"Spread out", "Spread the words wider around you", "Lyrics", Tab::Lyrics, -1},
        {"Whole line", "Show the full lyric line in one row", "Lyrics", Tab::Lyrics, -1},
        {"Opacity", "How see-through it is", "Lyrics", Tab::Lyrics, -1},
        {"Size", "How big it is", "Lyrics", Tab::Lyrics, -1},
        {"Distance", "How far away the lyrics sit", "Lyrics", Tab::Lyrics, -1},
        {"Capitals", "WRITE THE LYRICS IN CAPITALS", "Look", Tab::Look, -1},
        {"Glow", "Soft glow around the letters", "Look", Tab::Look, -1},
        {"Typed out", "Letters appear one by one, like typing", "Look", Tab::Look, -1},
        {"3D colours", "Two-colour letters with a 3D edge", "Look", Tab::Look, -1},
        {"No shadow", "No shadow under the letters", "Look", Tab::Look, -1},
        {"Strong", "A dark shadow: easiest to read", "Look", Tab::Look, -1},
        {"Wave", "Letters ride a wave", "FX > Words", Tab::Fx, 0},
        {"Rainbow", "Letters cycle through rainbow colours", "FX > Words", Tab::Fx, 0},
        {"Beat shake", "Letters shake on heavy beats", "FX > Words", Tab::Fx, 0},
        {"Land flat", "Fallen letters lie flat on the ground", "FX > Words", Tab::Fx, 0},
        {"Ground look (video)", "One click: block letters that drop and land on the ground", "FX > Words", Tab::Fx, 0},
        {"Break power", "How hard words burst apart when they leave", "FX > Words", Tab::Fx, 0},
        {"Director", "Auto-pilot: picks looks and effects to fit each part of the song", "FX > Director", Tab::Fx, 2},
        {"Title card", "Show the song's name when it starts", "FX > Director", Tab::Fx, 2},
        {"Hero words", "Make the most important words bigger", "FX > Director", Tab::Fx, 2},
        {"Contrast", "Keep lyrics readable against a bright or busy sky", "FX > Director", Tab::Fx, 2},
        {"Sky writes", "Stars draw key words in the sky", "FX > Director", Tab::Fx, 2},
        {"Memory", "Remember the look you used for each song", "FX > Director", Tab::Fx, 2},
        {"Album", "Take colours from the album cover", "FX > Director", Tab::Fx, 2},
        {"Motes", "Glowing specks around you that sparkle with the music", "FX > Director", Tab::Fx, 2},
        {"Grade", "Movie-style colour tint on the whole screen", "FX > Director", Tab::Fx, 2},
        {"Impact", "Quick flash frames on the biggest beats", "FX > Director", Tab::Fx, 2},
        {"Bars", "Black movie bars top and bottom", "FX > Director", Tab::Fx, 2},
        {"FOV breath", "Your view gently zooms with the music", "FX > Director", Tab::Fx, 2},
        {"Dynamic", "Big contrast between parts of the song", "FX > Director", Tab::Fx, 2},
        {"Cinema", "Everything goes off at the drop", "FX > Director", Tab::Fx, 2},
        {"Words", "Important words move and stretch", "FX > Director", Tab::Fx, 2},
        {"Cuts", "The look changes at each new part of the song", "FX > Director", Tab::Fx, 2},
        {"Tint", "Colour the world to match the song", "FX > Director", Tab::Fx, 2},
        {"Outro", "A closing moment when the song ends", "FX > Director", Tab::Fx, 2},
        {"Sky light", "The sky's colours light up the world", "FX > Director", Tab::Fx, 2},
        {"PvP calm", "Tone everything down while you are fighting", "FX > Director", Tab::Fx, 2},
        {"Remember per song", "Each song keeps the scene you picked for it", "FX > Scenes", Tab::Fx, 3},
        {"Ribbon", "Sung words trail behind in a ribbon", "FX > Cinema", Tab::Fx, 4},
        {"Impacts", "Falling letters kick up sparks where they land", "FX > Cinema", Tab::Fx, 4},
        {"Stereo drift", "Words lean left or right with the sound", "FX > Cinema", Tab::Fx, 4},
        {"Showcase", "Demo mode: cycles through the looks by itself", "FX > Cinema", Tab::Fx, 4},
        {"Snow", "Let it snow with any sky", "FX > Cinema", Tab::Fx, 4},
        {"Lyrics", "Show or hide the lyrics", "FX > Cinema", Tab::Fx, 4},
        {"Beats", "Keep the effects going in parts with no singing", "FX > Cinema", Tab::Fx, 4},
        {"Start tap sync", "Fix the timing yourself: tap as each line starts", "FX > Cinema", Tab::Fx, 4},
        {"Pin here", "Lock floating lyrics to this spot in the world", "FX > Cinema", Tab::Fx, 4},
        {"Show it", "Show the small music player on screen", "FX > Player", Tab::Fx, 5},
        {"Lyrics in it", "Show the current lyric line inside the player", "FX > Player", Tab::Fx, 5},
        {"Rounded", "Rounded corners on the player", "FX > Player", Tab::Fx, 5},
        {"Cover colour", "Player takes its colour from the album cover", "FX > Player", Tab::Fx, 5},
        {"Translate", "Show a translation under foreign lyrics", "FX > Player", Tab::Fx, 5},
        {"Portals", "Windows in the sky that open on big moments", "FX > Player", Tab::Fx, 5},
        {"Framing", "Lyrics placed like camera shots", "FX > Player", Tab::Fx, 5},
        {"Intensity", "How strong the whole show is", "Home", Tab::Home, -1},
        {"Chorus", "A bigger look during the chorus", "FX > Cinema", Tab::Fx, 4},
        {"Drops", "A big moment when the beat drops", "Home", Tab::Home, -1},
        {"Save as my scene", "Save the current look as your own scene", "More > FPS & quality", Tab::Fps, -1},
        {"Top bar", "The bar at the top with the current lyric line", "More", Tab::More, -1},
        {"My picture", "Use your own picture as the sky", "More", Tab::More, -1},
        {"FPS & quality", "Speed settings: trade looks for FPS", "More", Tab::More, -1},
        {"Full menu", "Open the Bedrock Forge menu", "More", Tab::More, -1},
        {"Edit lyrics", "Fix or add the lyrics for this song", "More", Tab::More, -1},
        {"Video screen", "Show a window from your PC as a screen in the world", "More", Tab::More, -1},
        {"Chill", "Everything on: best for building and exploring", "More > FPS & quality", Tab::Fps, -1},
        {"PvP", "Calm and out of your way: best for fights", "More > FPS & quality", Tab::Fps, -1},
        {"Fast", "Most FPS, simpler look", "More > FPS & quality", Tab::Fps, -1},
        {"Pretty", "Best look, costs FPS", "More > FPS & quality", Tab::Fps, -1},
        {"Automatic FPS", "Turns effects down by itself when FPS drop", "More > FPS & quality", Tab::Fps, -1},
        {"Screen", "Turn the video screen on or off", "More > Video screen", Tab::Screen, -1},
        {"Fade in fights", "The screen fades out while you fight", "More > Video screen", Tab::Screen, -1},
        {"Put it here", "Move the screen to where you are looking", "More > Video screen", Tab::Screen, -1},
        {"Refresh list", "Look again for open windows", "More > Video screen", Tab::Screen, -1},
        {"Sharp", "Sharpen the video (good for anime)", "More > Video screen", Tab::Screen, -1},
        {"Max", "Strongest sharpening, costs FPS", "More > Video screen", Tab::Screen, -1},
        {"Skies", "Pick the sky: 50+ live skies", "Sky", Tab::Sky, -1},
        {"Fonts", "The lyric font", "Look", Tab::Look, -1},
        {"Text color", "The colour of the lyrics", "Look", Tab::Look, -1},
        {"Lyrics timing", "Lyrics early or late? Shift them", "Lyrics", Tab::Lyrics, -1},
        {"Menu color", "The colour of this panel", "More", Tab::More, -1},
        {"Words come in", "How words appear: pop, fade, rise, drop, spin, zoom, glitch, typed", "FX > Words", Tab::Fx, 0},
        {"Words leave", "How words go: float up, drift, fade, fall, shatter, dissolve, explode, burn", "FX > Words", Tab::Fx, 0},
        {"Animated letters", "Letter effects: neon, fire, water, ice, electric, lava, glitch, galaxy, ink, holographic", "FX > Letters", Tab::Fx, 1},
        {"Player", "The look of the music player card", "More", Tab::More, -1},
    };
    return v;
}

// LyricsFlow 1.0 "Menu color" (its 12 dots; the first = the default purple)
std::vector<uint32_t> const& Panel::menuColors() {
    static std::vector<uint32_t> const v{0, 0xC850E8, 0xF070B8, 0xF06E6A, 0xF8A85A, 0xF8E070, 0x5AE8A0, 0x3AD8C8, 0x7AC8F8, 0x5A78F0, 0xE8E8F0, 0xFFFFFF};
    return v;
}

// ---------------------------------------------------------------- open / close / mapping
double Panel::openDistance(float fovY) {
    // [BF] release audit 2026-12-30 (Novak: "rework the ui ... bigger for more space, better readable text"): at the
    // Java mod's fixed 3.2 blocks the whole panel was a quarter of the screen at his FOV 110 - the text a few pixels
    // tall. It now opens at the distance where it is 62 % of the screen's height at whatever FOV you play on (about
    // 57 % of the width on 16:9), never further than the old 3.2 and never closer than 1.1 blocks.
    if (!(fovY > 1.0f && fovY < 179.0f)) return 3.2;
    double const t = std::tan(double(fovY) * 3.14159265358979 / 360.0);
    return std::clamp(double(kPanelH) * kPanelK / (0.62 * 2.0 * t), 1.1, 3.2);
}
void Panel::open(Vec3 eye, Vec3 look, int64_t nowMs, float fovY) {
    double len = std::sqrt(look.x * look.x + look.z * look.z);
    float  fx = len < 1e-4 ? 0.0f : float(look.x / len), fz = len < 1e-4 ? 1.0f : float(look.z / len);
    double const dist = openDistance(fovY);
    mPos = {eye.x + fx * dist, eye.y - 0.05, eye.z + fz * dist};
    mNx = -fx; mNz = -fz;
    mRx = -fz; mRz = fx;
    mBorn = nowMs; mClosing = -1; mPageTime = 0;
    mHov.clear(); mHot.clear(); mActive.clear();
    mHovered = false;
}
void Panel::close(int64_t nowMs) {
    if (mBorn >= 0 && mClosing < 0) mClosing = nowMs;
}
bool Panel::visible(int64_t nowMs) const { return mBorn >= 0 && (mClosing < 0 || nowMs - mClosing < 900); }

Vec3 Panel::toWorld(float x, float y) const {
    return {mPos.x + mRx * (x - 190.0f) * kPanelK, mPos.y + (111.0f - y) * kPanelK, mPos.z + mRz * (x - 190.0f) * kPanelK};
}

std::optional<std::array<float, 2>> Panel::aimAt(Vec3 eye, Vec3 look) const {
    double d = look.x * mNx + look.z * mNz;
    if (d > -1e-4) return std::nullopt;
    double t = ((mPos.x - eye.x) * mNx + (mPos.z - eye.z) * mNz) / d;
    if (t <= 0 || t > 14.0) return std::nullopt;
    double hx = eye.x + look.x * t - mPos.x, hy = eye.y + look.y * t - mPos.y, hz = eye.z + look.z * t - mPos.z;
    float  u = float((hx * mRx + hz * mRz) / kPanelK) + 190.0f;
    float  v = 111.0f - float(hy / kPanelK);
    if (u < 14.0f || v < 0.0f || u > kPanelW || v > kPanelH) return std::nullopt;
    return std::array<float, 2>{u, v};
}

// ---------------------------------------------------------------- frame context
// [BF] What each switch does, in one plain line. Shown in place of the song line while the pointer rests on a control
// (Novak, 2026-12-31: "make sure the LyricsForge UI is very understandable and not confusing"). Keyed by the label.
char const* hintFor(std::string const& label) {
    static std::map<std::string, char const*> const h{
        // Sky
        {"Sky", "Replace the Minecraft sky with a LyricsForge sky"},
        {"Random", "A different sky for every song"},
        {"Strength", "How much the effect shows"},
        {"Speed", "How fast it moves"},
        {"Pattern", "Size of the sky's shapes: small and busy or big and calm"},
        // Words come in / Words leave
        {"in:Pop", "Each word pops in as it is sung"},
        {"in:Fade", "Words fade in softly"},
        {"in:Rise", "Words rise up into place"},
        {"in:Drop", "Words drop in from above"},
        {"in:Spin", "Words spin into place"},
        {"in:Zoom", "Words fly in from far away"},
        {"in:Glitch", "Words flicker in like a broken screen"},
        {"in:Typed", "Letters appear one by one, like typing"},
        {"out:Float up", "The old line floats up and away"},
        {"out:Drift", "The old line drifts off sideways"},
        {"out:Fade", "The old line fades out"},
        {"out:Fall", "Letters fall to the ground and lie there"},
        {"out:Shatter", "Letters crack apart and fall"},
        {"out:Dissolve", "Letters melt into dust"},
        {"out:Explode", "Letters blow apart"},
        {"out:Burn", "Letters burn away from the bottom"},
        {"out:Glitch", "Letters flicker out like a broken screen"},
        {"out:Vortex", "Letters get pulled into a swirl"},
        // Lyrics
        {"Lyrics in the sky", "Show the song's lyrics in the world"},
        {"Floating words", "Words float near you instead of far up in the sky"},
        {"Follow view", "The line in the sky turns with you when you look away from it"},
        {"Beat pulse", "Words pulse with the beat"},
        {"Music notes", "Little notes float up while music plays"},
        {"Sky reacts", "The sky moves and flashes with the music"},
        {"Underground", "Keep showing lyrics in caves and indoors"},
        {"Spread out", "Spread the words wider around you"},
        {"Whole line", "Show the full lyric line in one row"},
        {"Opacity", "How see-through it is"},
        {"Size", "How big it is"},
        {"Distance", "How far away the lyrics sit"},
        // Look
        {"Capitals", "WRITE THE LYRICS IN CAPITALS"},
        {"Glow", "Soft glow around the letters"},
        {"Typed out", "Letters appear one by one, like typing"},
        {"3D colours", "Two-colour letters with a 3D edge"},
        {"No shadow", "No shadow under the letters"},
        {"Strong", "A dark shadow: easiest to read"},
        // FX
        {"Wave", "Letters ride a wave"},
        {"Rainbow", "Letters cycle through rainbow colours"},
        {"Beat shake", "Letters shake on heavy beats"},
        {"Land flat", "Fallen letters lie flat on the ground"},
        {"Ground look (video)", "One click: block letters that drop and land on the ground"},
        {"Break power", "How hard words burst apart when they leave"},
        {"Director", "Auto-pilot: picks looks and effects to fit each part of the song"},
        {"Title card", "Show the song's name when it starts"},
        {"Hero words", "Make the most important words bigger"},
        {"Contrast", "Keep lyrics readable against a bright or busy sky"},
        {"Sky writes", "Stars draw key words in the sky"},
        {"Memory", "Remember the look you used for each song"},
        {"Album", "Take colours from the album cover"},
        {"Motes", "Glowing specks around you that sparkle with the music"},
        {"Grade", "Movie-style colour tint on the whole screen"},
        {"Impact", "Quick flash frames on the biggest beats"},
        {"Bars", "Black movie bars top and bottom"},
        {"FOV breath", "Your view gently zooms with the music"},
        {"Dynamic", "Big contrast between parts of the song"},
        {"Cinema", "Everything goes off at the drop"},
        {"Words", "Important words move and stretch"},
        {"Cuts", "The look changes at each new part of the song"},
        {"Tint", "Colour the world to match the song"},
        {"Outro", "A closing moment when the song ends"},
        {"Sky light", "The sky's colours light up the world"},
        {"PvP calm", "Tone everything down while you are fighting"},
        {"Remember per song", "Each song keeps the scene you picked for it"},
        {"Ribbon", "Sung words trail behind in a ribbon"},
        {"Impacts", "Falling letters kick up sparks where they land"},
        {"Stereo drift", "Words lean left or right with the sound"},
        {"Showcase", "Demo mode: cycles through the looks by itself"},
        {"Snow", "Let it snow with any sky"},
        {"Lyrics", "Show or hide the lyrics"},
        {"Beats", "Keep the effects going in parts with no singing"},
        {"Start tap sync", "Fix the timing yourself: tap as each line starts"},
        {"Tap sync (needs lyrics)", "Needs a song with lyrics first"},
        {"Undo", "Take back the last tap"},
        {"Save", "Save your timing for this song"},
        {"Cancel", "Stop without saving"},
        {"Pin here", "Lock floating lyrics to this spot in the world"},
        {"Unpin", "Lyrics follow you again"},
        {"Show it", "Show the small music player on screen"},
        {"Lyrics in it", "Show the current lyric line inside the player"},
        {"Rounded", "Rounded corners on the player"},
        {"Cover colour", "Player takes its colour from the album cover"},
        {"Translate", "Show a translation under foreign lyrics"},
        {"Portals", "Windows in the sky that open on big moments"},
        {"Framing", "Lyrics placed like camera shots"},
        // Home
        {"Intensity", "How strong the whole show is"},
        {"Chorus", "A bigger look during the chorus"},
        {"Drops", "A big moment when the beat drops"},
        {"Save as my scene", "Save the current look as your own scene"},
        {"Advanced \xE2\x80\xBA", "Every detail switch (the FX tab)"},
        // More / FPS / screen
        {"Menu color", "The colour of this panel"},
        {"Top bar", "The bar at the top with the current lyric line"},
        {"My picture", "Use your own picture as the sky"},
        {"FPS & quality", "Speed settings: trade looks for FPS"},
        {"Full menu", "Open the Bedrock Forge menu"},
        {"Edit lyrics", "Fix or add the lyrics for this song"},
        {"Video screen", "Show a window from your PC as a screen in the world"},
        {"Video screen (on)", "Show a window from your PC as a screen in the world"},
        {"Close", "Close this panel"},
        {"Chill", "Everything on: best for building and exploring"},
        {"PvP", "Calm and out of your way: best for fights"},
        {"Fast", "Most FPS, simpler look"},
        {"Pretty", "Best look, costs FPS"},
        {"Automatic FPS", "Turns effects down by itself when FPS drop"},
        {"Screen", "Turn the video screen on or off"},
        {"Fade in fights", "The screen fades out while you fight"},
        {"Put it here", "Move the screen to where you are looking"},
        {"Refresh list", "Look again for open windows"},
        {"Sharp", "Sharpen the video (good for anime)"},
        {"Max", "Strongest sharpening, costs FPS"},
        {"Normal", "Open the Bedrock Forge menu"},
    };
    auto it = h.find(label);
    if (it != h.end()) return it->second;
    if (label.rfind("Auto: ", 0) == 0) return "Auto: every song gets a scene that fits it";
    if (label.rfind("Clip mode", 0) == 0) return "Saves a replay clip of your best moments";
    if (label.rfind("Target", 0) == 0) return "The FPS that Automatic tries to hold";
    return nullptr;
}

struct Panel::Ctx {
    Panel&                   p;
    PanelInput const&        in;
    FontSet const&           fonts;
    PanelAssets const&       assets;
    std::vector<BfGlyphV1>&  out;
    std::vector<BfGlyphV1>   late; // text: drawn after all shapes (Java "late" runnables)
    std::vector<PanelAction> actions;
    Font const*              font = nullptr;
    float                    bodyA = 1, pageA = 1, recA = 1;
    Vec3                     base, ax, by; // px -> world (relative to origin): P = base + ax * x + by * y
    bool                     changed = false;
    std::string              hotNow;
    char const*              hint = nullptr;   // [BF] the control under the pointer, explained (see hintFor)
    void tip(std::string const& id, std::string const& label) {
        if (p.mHovered && p.mHot == id) {
            // the "Words come in" / "Words leave" choices share names (Fade, Glitch): look them up by list first
            std::string const key = id.size() > 2 && id[0] == 'f' && (id[1] == 'i' || id[1] == 'o') && id[2] >= '0' && id[2] <= '9'
                                        ? std::string(id[1] == 'i' ? "in:" : "out:") + label : label;
            if (char const* h = hintFor(key)) hint = h;
        }
    }

    void frame(Vec3 b, Vec3 x, Vec3 y) { base = b; ax = x; by = y; }
    Vec3 at(float x, float y) const { return base + ax * double(x) + by * double(y); }

    // ---- interaction (panel px; last frame's hot id decides clicks, like the end-first walk over Java's hits list)
    bool over(float x, float y, float w, float h) const { return p.mHovered && p.mHx >= x && p.mHy >= y && p.mHx < x + w && p.mHy < y + h; }
    float hv(std::string const& id, bool on) {
        float& v = p.mHov[id];
        v += ((on ? 1.0f : 0.0f) - v) * std::min(1.0f, in.dt * 14.0f);
        return v;
    }
    // [BF] Forgiving aim: every target reaches kSlop px past its box and the nearest box wins, so the crosshair doesn't
    // have to sit exactly on a label. Hover glow follows last frame's winner, i.e. exactly what a click would hit.
    static constexpr float kSlop = 3.5f;
    float                  hotScore = 1e30f;
    bool claim(std::string const& id, float x, float y, float w, float h) {
        if (!p.mHovered) return false;
        float dx = std::max({x - p.mHx, 0.0f, p.mHx - (x + w)}), dy = std::max({y - p.mHy, 0.0f, p.mHy - (y + h)});
        float d  = std::sqrt(dx * dx + dy * dy);
        if (d > kSlop) return false;
        float cx = (p.mHx - (x + w / 2)) / std::max(1.0f, w), cy = (p.mHy - (y + h / 2)) / std::max(1.0f, h);
        float score = d * 10.0f + std::sqrt(cx * cx + cy * cy); // inside beats near; then closest to the middle
        if (score >= hotScore) return false;
        hotScore = score;
        hotNow   = id;
        return true;
    }
    float hit(std::string const& id, float x, float y, float w, float h) {
        claim(id, x, y, w, h);
        return hv(id, p.mHovered && p.mHot == id);
    }
    bool clicked(std::string const& id) const { return in.click && p.mHot == id; }

    // ---- primitives
    void quad(float cx, float cy, float hw, float hh, BfGlyphV1& q) const {
        Vec3 c = at(cx, cy), r = ax * double(hw), u = by * double(-hh);
        q.pos[0] = float(c.x); q.pos[1] = float(c.y); q.pos[2] = float(c.z);
        q.right[0] = float(r.x); q.right[1] = float(r.y); q.right[2] = float(r.z);
        q.up[0] = float(u.x); q.up[1] = float(u.y); q.up[2] = float(u.z);
    }
    /// WorldPanel.round: rounded rect, vertical gradient c1 (top) -> c2 (bottom).
    void round(float x, float y, float w, float h, float r, uint32_t c1, uint32_t c2, float alpha) {
        if (alpha <= 0.003f || w <= 0 || h <= 0) return;
        BfGlyphV1 q{};
        quad(x + w / 2, y + h / 2, w / 2, h / 2, q);
        q.fill     = toRgba(opaque(c1));
        q.fill2    = toRgba(opaque(c2));
        q.alpha    = alpha;
        float half = std::min(w, h) / 2;
        q.outlineW = clamp01(std::min(r, half) / std::max(0.01f, half));
        q.glowW    = 1.0f;
        q.uv[2] = q.uv[3] = 1.0f; // the SOLID shape is measured from uv 0..1 across the quad
        q.flags    = BF_GLYPH_SOLID | (c1 != c2 ? BF_GLYPH_GRADIENT : 0u);
        out.push_back(q);
    }
    /// [BF] A neat outlined button box: thin ring (brightens + turns accent on hover), dark inset, faint fill.
    void box(float x, float y, float w, float h, float r, float hv, float a, bool sel = false) {
        float const t = 0.75f;
        if (sel) {
            round(x - t, y - t, w + 2 * t, h + 2 * t, r + t, ACCENT2, ACCENT, (0.55f + 0.3f * hv) * a);
            round(x, y, w, h, r, ACCENT, DEEP2, 0.92f * a);
            return;
        }
        round(x - t, y - t, w + 2 * t, h + 2 * t, r + t, lerpRgb(WHITE, ACCENT2, hv), lerpRgb(WHITE, ACCENT, hv), (0.13f + 0.32f * hv) * a);
        round(x, y, w, h, r, 0x1D1A36, 0x16132B, 0.94f * a);
        round(x, y, w, h, r, WHITE, WHITE, (0.035f + 0.07f * hv) * a);
    }
    /// [BF] Glass card (RF frosts + bends the world behind it): dark violet tint, white rim, violet inner glow.
    /// Same look as Bedrock Forge's glass client menu. Panel px -> screen px is unknown here, so bevel / refraction
    /// are given in screen px directly (the panel is ~1/3 of the screen tall at its 3.2 block distance).
    void glass(float x, float y, float w, float h, float r, float alpha) {
        if (alpha <= 0.003f || w <= 0 || h <= 0) return;
        BfGlyphV1 q{};
        quad(x + w / 2, y + h / 2, w / 2, h / 2, q);
        float half = std::min(w, h) / 2;
        q.outlineW = clamp01(std::min(r, half) / std::max(0.01f, half));
        q.uv[2] = q.uv[3] = 1.0f;
        q.fill     = 0x6A240A13u;            // rgb (19, 10, 36), tint 0.42: text stays readable on bright skies
        q.glowW    = 26.0f;                  // bevel px
        q.glowK    = 18.0f;                  // refraction px
        q.pxRange  = 1.0f;                   // fully frosted
        q.outline  = 0xE6FFFFFFu;            // white rim
        q.glow     = 0x55FF4CB1u;            // violet inner edge glow (177, 76, 255)
        q.alpha    = alpha;
        q.flags    = BF_GLYPH_SOLID | BF_GLYPH_GLASS;
        out.push_back(q);
    }
    void disc(float cx, float cy, float r, uint32_t rgb, float alpha) { round(cx - r, cy - r, 2 * r, 2 * r, r, rgb, rgb, alpha); }
    /// corner = rounded corners in px ([BF], RF masks them like SOLID), blur = soft blur radius in uv ([BF] BLUR)
    void imageAt(int atlas, UiRect const& uv, float x, float y, float w, float h, float alpha, uint32_t tint = WHITE, bool isLate = false,
                 float corner = 0, float blur = 0) {
        if (atlas < 0 || alpha <= 0.003f) return;
        BfGlyphV1 q{};
        quad(x + w / 2, y + h / 2, w / 2, h / 2, q);
        q.uv[0] = uv.u0; q.uv[1] = uv.v0; q.uv[2] = uv.u1; q.uv[3] = uv.v1;
        q.fill = q.fill2 = toRgba(opaque(tint));
        q.alpha = alpha;
        q.atlas = uint32_t(atlas);
        q.flags = BF_GLYPH_IMAGE;
        if (corner > 0) q.outlineW = clamp01(corner / std::max(0.01f, std::min(w, h) / 2));
        if (blur > 0) { q.flags |= BF_GLYPH_BLUR; q.glowW = blur; }
        (isLate ? late : out).push_back(q);
    }
    /// [BF] Glass with its own tint / rim / inner glow (RF glass, same maths as glass() above; the Neon player's
    /// smoked glass with a neon rim). Colours 0xRRGGBB, amounts 0..1.
    void glassEx(float x, float y, float w, float h, float r, uint32_t tint, float tintA, uint32_t rim, float rimA, uint32_t inner,
                 float innerA, float alpha) {
        if (alpha <= 0.003f || w <= 0 || h <= 0) return;
        BfGlyphV1 q{};
        quad(x + w / 2, y + h / 2, w / 2, h / 2, q);
        float half = std::min(w, h) / 2;
        q.outlineW = clamp01(std::min(r, half) / std::max(0.01f, half));
        q.uv[2] = q.uv[3] = 1.0f;
        auto argb  = [](uint32_t rgb, float k) { return (uint32_t(std::lround(clamp01(k) * 255.0f)) << 24) | (rgb & 0xFFFFFFu); };
        q.fill     = toRgba(argb(tint, tintA));
        q.glowW    = 26.0f; // bevel px (as glass())
        q.glowK    = 18.0f; // refraction px
        q.pxRange  = 1.0f;  // fully frosted
        q.outline  = toRgba(argb(rim, rimA));
        q.glow     = toRgba(argb(inner, innerA));
        q.alpha    = alpha;
        q.flags    = BF_GLYPH_SOLID | BF_GLYPH_GLASS;
        out.push_back(q);
    }
    /// isLate = drawn with the text, on top of everything (Java draws glyph icons through the late text pass)
    bool image(std::string const& name, float x, float y, float w, float h, float alpha, uint32_t tint = WHITE, bool isLate = false) {
        auto it = assets.ui.find(name);
        if (assets.uiAtlas < 0 || it == assets.ui.end()) return false;
        imageAt(assets.uiAtlas, it->second, x, y, w, h, alpha, tint, isLate);
        return true;
    }
    // ---- text in Minecraft-font units: scale 1 = 7 px cap height, y = top of the text (Java textAt)
    float mcSize(float scale) const { return font ? 7.0f * scale / std::max(0.1f, font->capHeight) : 8.0f * scale; }
    float textW(std::string_view s, float scale) const { return font ? font->width(s) * mcSize(scale) : float(s.size()) * 6.0f * scale; }
    std::string ellip(std::string s, float maxW, float scale) const { // WorldPanel.ellip
        if (textW(s, scale) <= maxW) return s;
        auto cps = text::codepoints(s);
        while (!cps.empty()) {
            cps.pop_back();
            std::string t;
            for (uint32_t cp : cps) text::append(t, cp);
            t += "...";
            if (textW(t, scale) <= maxW) return t;
        }
        return "...";
    }
    /// [BF] Shrink a label (down to 82%) before cutting it with "...".
    float fit(std::string const& s, float maxW, float scale) const {
        float w = textW(s, scale);
        return w <= maxW ? scale : std::max(scale * 0.82f, scale * maxW / std::max(1.0f, w));
    }
    void text(std::string const& s, float x, float y, float scale, uint32_t rgb, float alpha, bool centered = false) {
        if (!font || s.empty() || alpha <= 0.01f) return;
        float const size = mcSize(scale);
        float       pen  = centered ? x - textW(s, scale) / 2 : x;
        float const base = y + 7.0f * scale; // baseline under a 7 px cap
        for (uint32_t cp : text::codepoints(s)) {
            GlyphMetrics const* g = font->find(cp);
            if (!g) g = font->find(cp == 0x2039 ? '<' : cp == 0x203A ? '>' : cp == 0x2026 ? '.' : cp == 0xB7 ? '-' : '?');
            float adv = g ? g->advance : 0.5f;
            if (g && !g->empty) {
                BfGlyphV1 q{};
                quad(pen + (g->pl + g->pr) * 0.5f * size, base - (g->pb + g->pt) * 0.5f * size, (g->pr - g->pl) * 0.5f * size,
                     (g->pt - g->pb) * 0.5f * size, q);
                q.uv[0] = g->u0; q.uv[1] = g->v0; q.uv[2] = g->u1; q.uv[3] = g->v1;
                q.fill = q.fill2 = toRgba(opaque(rgb));
                q.alpha   = alpha;
                q.atlas   = font->atlasIndex;
                q.pxRange = font->pxRange;
                q.flags   = font->flags;
                late.push_back(q);
            }
            pen += adv * size;
        }
    }

    /// [BF] text in another font, optionally with a soft SDF glow around it (neon); bitmap fonts get no glow
    void textF(Font const* f, std::string const& s, float x, float y, float scale, uint32_t rgb, float alpha, bool centered = false,
               uint32_t glowRgb = 0, float glowA = 0, float glowW = 0.3f) {
        Font const* keep = font;
        if (f) font = f;
        size_t const n0 = late.size();
        text(s, x, y, scale, rgb, alpha, centered);
        if (glowA > 0)
            for (size_t i = n0; i < late.size(); ++i) {
                auto& q = late[i];
                if (q.flags & BF_GLYPH_BITMAP) continue;
                q.glow  = toRgba((uint32_t(std::lround(clamp01(glowA) * 255.0f)) << 24) | (glowRgb & 0xFFFFFFu));
                q.glowW = glowW;
                q.glowK = 1.0f;
            }
        font = keep;
    }

    // ---- widgets (WorldPanel.toggle2 / toggle / option / slider / roundBtn / pager)
    void toggle2(std::string const& id, float x, float y, float w, std::string const& label, bool on, std::function<void()> const& run, float a) {
        float const h  = 16;
        float       hv = hit(id, x, y, w, h);
        box(x, y, w, h, 6, hv, a);
        tip(id, label);
        float const ts = fit(label, w - 34, 0.68f);
        text(ellip(label, w - 34, ts), x + 7, y + 5 + (0.68f - ts) * 3.5f, ts, WHITE, 0.92f * a);
        float sx = x + w - 25, sy = y + 4;
        round(sx, sy, 19, 8, 4, on ? ACCENT : WHITE, on ? DEEP2 : WHITE, (on ? 0.95f : 0.16f) * a);
        disc(on ? sx + 15 : sx + 4, sy + 4, 3.2f, WHITE, a);
        if (clicked(id)) { run(); changed = true; }
    }
    void toggle(int row, std::string const& label, bool on, std::function<void()> const& run, float a) {
        toggle2("t" + std::to_string(row), 206, 47.0f + float(row) * 20, 160, label, on, run, a);
    }
    void option(std::string const& id, float x, float y, float w, float h, std::string const& label, bool sel, std::function<void()> const& run, float a) {
        float hv = hit(id, x, y, w, h);
        box(x, y, w, h, 6, hv, a, sel);
        tip(id, label);
        float const ts = fit(label, w - 12, 0.66f);
        text(ellip(label, w - 12, ts), x + 7, y + (h - 6) / 2 + (0.66f - ts) * 3.5f, ts, WHITE, (sel ? 1.0f : 0.8f + 0.2f * hv) * a);
        if (clicked(id)) { run(); changed = true; }
    }
    /// v in 0..1; returns the new 0..1 value (set by a click on the track; [BF] follows a held click).
    float slider(std::string const& id, std::string const& label, float y, float v, float a) {
        v = clamp01(v);
        float const x0 = 258, w = 366 - x0;
        claim(id, x0 - 4, y - 4, w + 8, 14);
        tip(id, label);
        float hvv = hv(id, (p.mHovered && p.mHot == id) || p.mActive == id);
        if (clicked(id)) p.mActive = id;
        if (p.mActive == id && in.down && p.mHovered) {
            float nv = clamp01((p.mHx - x0) / w);
            if (nv != v) { v = nv; changed = true; }
        }
        text(label, 206, y, 0.66f, WHITE, (0.7f + 0.3f * hvv) * a);
        round(x0, y + 1.5f, w, 4, 2, WHITE, WHITE, (0.12f + 0.06f * hvv) * a);
        round(x0, y + 1.5f, std::max(4.0f, w * v), 4, 2, ACCENT2, ACCENT, a);
        disc(x0 + w * v, y + 3.5f, 4.5f + hvv, WHITE, a);
        return v;
    }
    bool roundBtn(std::string const& id, float cx, float cy, float r, std::string const& icon, std::string const& fallback, float a) {
        float h = hit(id, cx - r, cy - r, 2 * r, 2 * r);
        disc(cx, cy, r, lerpRgb(BTN_IN, ACCENT, h), a);
        float const is = r * 1.05f;
        if (!image(icon, cx - is / 2, cy - is / 2, is, is, a, WHITE, true)) text(fallback, cx, cy - 3, 0.75f, WHITE, a, true);
        return clicked(id);
    }
    void pager(std::string const& id, float y, int page, int count, int& target, float a) {
        if (count <= 1) return;
        float hl = hit(id + "<", 320, y, 14, 12), hr = hit(id + ">", 352, y, 14, 12);
        box(320, y, 14, 12, 6, hl, a);
        box(352, y, 14, 12, 6, hr, a);
        text("\xE2\x80\xB9", 325, y + 2.5f, 0.75f, WHITE, a); // ‹
        text("\xE2\x80\xBA", 357, y + 2.5f, 0.75f, WHITE, a); // ›
        text(std::to_string(page + 1) + "/" + std::to_string(count), 336, y + 3, 0.6f, WHITE, 0.7f * a);
        if (clicked(id + "<")) target = (page + count - 1) % count;
        if (clicked(id + ">")) target = (page + 1) % count;
    }
};

// ---------------------------------------------------------------- frame
std::vector<PanelAction> Panel::frame(PanelInput const& in, Vec3 origin, Config& cfg, FontSet const& fonts, PanelAssets const& assets,
                                      PanelMedia const& media, std::vector<BfGlyphV1>& out) {
    if (!visible(in.nowMs)) {
        mHovered = false;
        return {};
    }
    mMedia = media;
    applyMenuColor(uint32_t(cfg.menuColor));
    float const age = float(in.nowMs - mBorn), ca = mClosing >= 0 ? float(in.nowMs - mClosing) : -1.0f;
    float t9, t10, t11, t12; // record flight, panel unfold, body fade, record content (WorldPanel.render)
    if (ca < 0) {
        t9  = inOut(clamp01(age / 900.0f));
        t10 = outCubic(clamp01((age - 820.0f) / 460.0f));
        t11 = outCubic(clamp01((age - 1100.0f) / 300.0f));
        t12 = inOut(clamp01((age - 1150.0f) / 400.0f));
    } else {
        t12 = 1 - inOut(clamp01(ca / 220.0f));
        t11 = 1 - clamp01(ca / 160.0f);
        t10 = 1 - inOut(clamp01((ca - 120.0f) / 300.0f));
        t9  = 1 - inOut(clamp01((ca - 380.0f) / 480.0f));
    }
    (void)t12;
    mSpin += (3.5f + 16.5f * std::exp(-age / 420.0f) + (ca >= 0 ? 10.0f * clamp01(ca / 600.0f) : 0.0f)) * in.dt;

    // aim (only once the panel has landed, and not while closing)
    mHovered = false;
    if (age >= 1200.0f && ca < 0)
        if (auto h = aimAt(in.eye, in.look)) { mHovered = true; mHx = (*h)[0]; mHy = (*h)[1]; }
    if (!in.down) mActive.clear();

    Ctx c{*this, in, fonts, assets, out};
    c.font  = fonts.get(assets.pixelFont);
    c.bodyA = t11;
    c.recA  = std::min(1.0f, (ca < 0 ? age : 900.0f - ca) / 150.0f);
    double const bob = std::sin(double(in.nowMs) / 1200.0) * 0.012 * t10;
    Vec3 const   R{mRx, 0, mRz}, U{0, 1, 0}, N{mNx, 0, mNz};
    Vec3 const   P = mPos + Vec3{0, bob, 0} - origin; // panel centre relative to the frame origin
    double const K = kPanelK;

    if (t10 > 0.01f) {
        // the panel unfolds sideways out of the record (pivot = local x -0.966 = px 98)
        double const sx = t10;
        c.frame(P + R * (K * (98.0 - 190.0 - 98.0 * sx)) + U * (K * 111.0), R * (K * sx), U * (-K));
        float const a21 = std::min(1.0f, t10 * 1.5f);
        for (int i = 6; i >= 1; --i) // neon purple glow around the glass
            c.round(62 - float(i) * 2.5f, -float(i) * 2.5f, 318 + float(i) * 5, 222 + float(i) * 5, 19 + float(i) * 2.5f, ACCENT, ACCENT, 0.07f * a21);
        c.glass(62, 0, 318, 222, 19, a21);
        c.round(150, 0.6f, 144, 1.6f, 0.8f, ACCENT, ACCENT2, 0.7f * a21);
        if (t11 > 0.01f) body(c, cfg, media);
    }

    // the record card: flies up from in front of the camera to the panel's left on an arc, tipping up as it lands
    if (c.recA > 0.01f) {
        Vec3 const fin   = P + R * -0.966 + Vec3{0, 0.0735, 0};
        Vec3 const start = in.eye - origin + in.look * 0.9 + in.up * -0.3;
        Vec3       pos   = start + (fin - start) * double(t9);
        pos.y += std::sin(3.14159265358979 * double(t9)) * 0.45;
        double const s  = 0.12 + 0.88 * outCubic(t9);
        double const th = -(1.0 - t9) * 70.0 * 3.14159265358979 / 180.0;
        Vec3 const   Ur = U * std::cos(th) + N * std::sin(th);
        c.frame(pos, R * (K * s), Ur * (-K * s));
        if (cfg.playerStyle == 1 || cfg.playerStyle == 2) player(c, media, cfg.playerStyle); // [BF] Glass / Neon
        else {
            for (int i = 4; i >= 1; --i)
                c.round(-84 - float(i) * 2.5f, -104 - float(i) * 2.5f, 168 + float(i) * 5, 222 + float(i) * 5, 19 + float(i) * 2.5f, ACCENT, ACCENT, 0.07f * c.recA);
            c.glass(-84, -104, 168, 222, 19, c.recA);
            record(c, media);
        }
    }

    // crosshair dot on the panel
    if (mHovered) {
        c.frame(P + R * (K * -190.0) + U * (K * 111.0), R * K, U * (-K));
        c.disc(mHx, mHy, 5.5f, ACCENT, 0.35f);
        c.disc(mHx, mHy, 2.2f, WHITE, 0.95f);
    }
    out.insert(out.end(), c.late.begin(), c.late.end());

    mHot = c.hotNow;
    if (c.changed) c.actions.push_back({PanelAction::Kind::SaveConfig, 0});
    return std::move(c.actions);
}

// ---------------------------------------------------------------- [BF] Glass / Neon player card
// Same controls in the same places as the classic card (card px = panel px - (98, 104)); everything else is the look.
//   Glass: frosted glass over the world (RF blurs what is behind it), the cover's colours glowing through it and
//          around it, white type, white controls (Apple Music "now playing" feel).
//   Neon:  dark smoked glass inside a pink neon tube; the cover sits in a tube in the cover's own colour, which also
//          lights the progress bar and the small controls; the cover frame pulses while music plays.
void Panel::player(Ctx& c, PanelMedia const& np, int style) {
    float const  a      = c.recA;
    bool const   neon   = style == 2;
    double const t      = double(c.in.nowMs) / 1000.0;
    bool const   cover  = np.hasTrack && c.assets.cover >= 0;
    Font const*  bold   = c.fonts.get("outfit_bold");
    Font const*  reg    = c.fonts.get("outfit");
    uint32_t const acc  = neon ? (c.assets.coverAccent ? c.assets.coverAccent : 0x19E3FFu) : WHITE; // cover colour
    uint32_t const accC = lerpRgb(acc, WHITE, 0.62f);                                                // tube core
    // the card's tube is pink; when the cover's own colour is pink too, the tube goes electric blue so it stays two-tone
    uint32_t pink = 0xFF2ED6, pinkC = 0xFFD2F6;
    if (neon) {
        auto hueOf = [](uint32_t rgb) {
            float r = float((rgb >> 16) & 255), g = float((rgb >> 8) & 255), b = float(rgb & 255);
            float mx = std::max({r, g, b}), mn = std::min({r, g, b}), d = mx - mn;
            if (d < 1) return 0.0f;
            float h = mx == r ? std::fmod((g - b) / d + 6.0f, 6.0f) : mx == g ? (b - r) / d + 2.0f : (r - g) / d + 4.0f;
            return h * 60.0f;
        };
        float dh = std::fabs(hueOf(acc) - hueOf(pink));
        if (std::min(dh, 360.0f - dh) < 45.0f) { pink = 0x2E7BFF; pinkC = 0xD2E4FF; }
    }
    // the cover frame thumps on hard bass / loud hits only (PC audio); without that feed it just glows steadily
    float const    pulse = c.in.beatLive ? 0.2f + 0.8f * clamp01(c.in.beat) : 0.35f;
    float const    cs = 124, cx = -cs / 2, cy = -86;

    // ---- card
    if (!neon) { // exactly the client menu's glass (glass()), with its violet halo
        for (int i = 4; i >= 1; --i)
            c.round(-84 - float(i) * 2.5f, -104 - float(i) * 2.5f, 168 + float(i) * 5, 222 + float(i) * 5, 19 + float(i) * 2.5f, ACCENT, ACCENT, 0.07f * a);
        c.glass(-84, -104, 168, 222, 19, a);
    } else {
        for (int i = 6; i >= 1; --i) { // the tube's glow
            float const g = float(i) * 1.7f;
            c.round(-84 - g, -104 - g, 168 + 2 * g, 222 + 2 * g, 19 + g, pink, pink, (0.03f + 0.012f * float(7 - i)) * a);
        }
        c.glassEx(-84, -104, 168, 222, 19, 0x06040E, 0.62f, pinkC, 1.0f, pink, 0.45f, a); // smoked glass, the tube as its rim
    }

    // ---- source line
    std::string const src = np.sourceApp == "Browser" ? "YouTube" : np.sourceApp;
    if (!src.empty()) {
        std::string lab = "PLAYING FROM " + text::toUpper(src);
        c.textF(reg, lab, 0, -99, 0.4f, neon ? accC : WHITE, (neon ? 0.85f : 0.62f) * a, true, acc, neon ? 0.5f : 0.0f, 0.3f);
    }

    // ---- cover
    if (neon) {
        float const k = 0.5f + 0.5f * pulse;
        for (int i = 5; i >= 1; --i) {
            float const g = float(i) * 1.5f;
            c.round(cx - g, cy - g, cs + 2 * g, cs + 2 * g, 7 + g, acc, acc, (0.025f + 0.035f * k) * float(6 - i) * 0.5f * a);
        }
        c.round(cx - 0.9f, cy - 0.9f, cs + 1.8f, cs + 1.8f, 7.9f, accC, accC, (0.75f + 0.25f * k) * a);
    } else if (cover) {
        c.imageAt(c.assets.cover, UiRect{}, cx + 7, cy + 12, cs - 14, cs - 14, 0.8f * a, WHITE, false, 12, 0.1f); // glow under it
    }
    if (cover) c.imageAt(c.assets.cover, UiRect{}, cx, cy, cs, cs, a, WHITE, false, 7);
    else {
        c.round(cx, cy, cs, cs, 7, neon ? 0x1A1030 : 0x3A3354, neon ? 0x0C0818 : 0x231E38, (neon ? 1.0f : 0.6f) * a);
        c.image("icon.music", -10, cy + cs / 2 - 10, 20, 20, 0.7f * a, neon ? accC : WHITE, true);
    }

    // ---- title, artist
    std::string const title  = np.hasTrack ? np.title : "No music";
    std::string const artist = np.hasTrack ? np.artist : "";
    if (neon) {
        // a real neon sign: now and then the tube stutters
        double const ph      = std::fmod(t, 6.0);
        float const  flicker = (ph > 2.52 && ph < 2.6) || (ph > 4.66 && ph < 4.7) ? 0.6f : 1.0f;
        c.textF(bold, c.ellip(title, 150, 0.95f), 0, 44, 0.95f, 0xFFF0FC, flicker * a, true, pink, 0.95f * flicker, 0.42f);
        if (!artist.empty()) c.textF(reg, c.ellip(artist, 150, 0.66f), 0, 57.5f, 0.66f, accC, 0.95f * a, true, acc, 0.7f, 0.35f);
    } else {
        c.textF(bold, c.ellip(title, 112, 0.95f), cx, 44, 0.95f, WHITE, a);
        if (!artist.empty()) c.textF(reg, c.ellip(artist, 112, 0.68f), cx, 57.5f, 0.68f, WHITE, 0.7f * a);
        if (np.playing) // little live EQ beside the title
            for (int i = 0; i < 4; ++i) {
                float const h = 2.5f + 6.5f * (0.5f + 0.5f * float(std::sin(t * (5.0 + i * 1.7) + i * 1.3)));
                c.round(52 + float(i) * 2.8f, 54 - h, 1.8f, h, 0.6f, WHITE, WHITE, 0.85f * a);
            }
    }

    // ---- progress (same track as the classic card, so the seek hit-box stays)
    float const bw = 136, bx = -bw / 2, by = 70;
    float       pr = 0;
    int64_t     pos = 0;
    if (np.hasTrack && np.durationMs > 0) {
        pos = mActive == "seek" && mHovered ? int64_t(clamp01((mHx - 30) / 136) * float(np.durationMs)) : np.positionMs;
        pr  = clamp01(float(double(pos) / double(np.durationMs)));
    }
    if (neon) {
        c.round(bx, by, bw, 1.6f, 0.8f, acc, acc, 0.18f * a);
        if (pr > 0) {
            c.round(bx - 1.5f, by - 1.6f, std::max(3.0f, bw * pr) + 3, 4.8f, 2.4f, acc, acc, 0.22f * a); // glow
            c.round(bx, by, std::max(1.6f, bw * pr), 1.6f, 0.8f, accC, accC, a);
            c.disc(bx + bw * pr, by + 0.8f, 4.2f, acc, 0.3f * a);
            c.disc(bx + bw * pr, by + 0.8f, 2.1f, WHITE, a);
        }
    } else {
        c.round(bx, by, bw, 2, 1, WHITE, WHITE, 0.22f * a);
        if (pr > 0) c.round(bx, by, std::max(2.0f, bw * pr), 2, 1, WHITE, WHITE, 0.92f * a);
    }
    if (np.hasTrack) {
        uint32_t const tc = neon ? accC : WHITE;
        float const    ta = (neon ? 0.75f : 0.6f) * a;
        c.textF(reg, fmtTime(pos), bx, 75.5f, 0.5f, tc, ta);
        std::string d = "-" + fmtTime(std::max<int64_t>(0, np.durationMs - pos));
        Font const* keep = c.font;
        c.font           = reg ? reg : c.font;
        float const dw   = c.textW(d, 0.5f);
        c.font           = keep;
        c.textF(reg, d, bx + bw - dw, 75.5f, 0.5f, tc, ta);
    }

    // ---- controls (hit-boxes in panel px, like the classic buttons)
    float const y   = 103;
    auto        btn = [&](std::string const& id, float x, float r, std::string const& icon, std::string const& fb, bool big) {
        float const h = c.hit(id, 98 + x - r, 104 + y - r, 2 * r, 2 * r);
        float const is = r * (big ? 1.0f : 1.15f);
        uint32_t    ic = WHITE;
        if (neon && big) {
            c.disc(x, y, r + 4.5f, pink, (0.1f + 0.08f * h) * a);
            c.disc(x, y, r + 1.2f, pinkC, a);
            c.disc(x, y, r + 0.3f, 0x0B0614, a);
            c.disc(x, y, r + 0.3f, pink, (0.12f + 0.12f * h) * a);
            ic = 0xFFE6FB;
        } else if (neon) {
            c.disc(x, y, r + 2.5f, acc, 0.16f * h * a);
            ic = lerpRgb(WHITE, acc, 0.3f);
        } else if (big) {
            c.disc(x, y, r + 1.4f, WHITE, (0.24f + 0.1f * h) * a);
            c.disc(x, y, r + 0.7f, 0x2A2040, 0.55f * a);
            c.disc(x, y, r + 0.7f, WHITE, (0.14f + 0.12f * h) * a);
        } else {
            c.disc(x, y, r + 1, WHITE, 0.12f * h * a);
        }
        if (!c.image(icon, x - is / 2, y - is / 2, is, is, a, ic, true)) c.text(fb, x, y - 3, 0.75f, ic, a, true);
        return c.clicked(id);
    };
    if (btn("prev", -28, 8, "icon.prev", "<<", false)) c.actions.push_back({PanelAction::Kind::Prev, 0});
    if (btn("play", 0, 10, np.playing ? "icon.pause" : "icon.play", np.playing ? "||" : ">", true))
        c.actions.push_back({PanelAction::Kind::PlayPause, 0});
    if (btn("next", 28, 8, "icon.next", ">>", false)) c.actions.push_back({PanelAction::Kind::Next, 0});
    if (btn("repeat", 52, 6.5f, "icon.refresh", "R", false)) c.actions.push_back({PanelAction::Kind::Repeat, 0});
    if (np.repeat == 1) c.text("1", 55, y + 0.5f, 0.45f, neon ? accC : WHITE, a);
    else if (np.repeat == 2) c.disc(57, y + 4, 1.2f, neon ? accC : WHITE, a);
}

// ---------------------------------------------------------------- record card (left), centred on px (98, 104)
void Panel::record(Ctx& c, PanelMedia const& np) {
    float const a  = c.recA;
    float const cs = 124, cx = -cs / 2, cy = -86;
    if (np.hasTrack && c.assets.cover >= 0) {
        c.round(cx - 1.5f, cy - 1.5f, cs + 3, cs + 3, 9, ACCENT, EDGE2, 0.35f * a);
        c.imageAt(c.assets.cover, UiRect{}, cx, cy, cs, cs, a);
    } else {
        c.round(cx, cy, cs, cs, 10, EDGE2, NOCOVER, a);
        c.text("?", 0, cy + cs / 2 - 14, 3.0f, WHITE, 0.8f * a, true);
    }
    std::string const title  = np.hasTrack ? np.title : "No music";
    std::string const artist = np.hasTrack ? np.artist : "";
    c.text(c.ellip(title, 150, 0.85f), 0, 46, 0.85f, WHITE, a, true);
    if (!artist.empty()) c.text(c.ellip(artist, 150, 0.62f), 0, 59, 0.62f, GREY, 0.85f * a, true);

    float const bw = 136, bx = -bw / 2, by = 70;
    float       pr  = 0;
    int64_t     pos = 0;
    if (np.hasTrack && np.durationMs > 0) {
        pos = mActive == "seek" && mHovered ? int64_t(clamp01((mHx - 30) / 136) * float(np.durationMs)) : np.positionMs;
        pr  = clamp01(float(double(pos) / double(np.durationMs)));
    }
    c.round(bx, by, bw, 3, 1.5f, WHITE, WHITE, 0.18f * a);
    if (pr > 0) c.round(bx, by, std::max(3.0f, bw * pr), 3, 1.5f, GREEN, GREEN, a);
    if (np.hasTrack) {
        c.text(fmtTime(pos), bx, 75.5f, 0.5f, GREY, 0.8f * a);
        std::string d = fmtTime(np.durationMs);
        c.text(d, bx + bw - c.textW(d, 0.5f), 75.5f, 0.5f, GREY, 0.8f * a);
        std::string const src = np.sourceApp == "Browser" ? "YouTube" : np.sourceApp;
        if (!src.empty()) {
            float const       tw   = c.textW(src, 0.6f), x0 = -(tw + 15) / 2;
            std::string const logo = src == "Spotify" ? "logo.spotify" : src == "Apple Music" ? "logo.apple_music" : "logo.youtube";
            c.image(logo, x0 - 2, 82, 10, 10, a);
            c.text(src, x0 + 13, 84, 0.6f, WHITE, a);
        }
    }
}

// ---------------------------------------------------------------- body (player buttons, header, tabs, page)
void Panel::body(Ctx& c, Config& cfg, PanelMedia const& np) {
    float const a = c.bodyA;
    float const y = 207;
    if (cfg.playerStyle != 1 && cfg.playerStyle != 2) { // [BF] Glass / Neon draw their controls on the card (player())
        if (c.roundBtn("prev", 70, y, 8, "icon.prev", "<<", a)) c.actions.push_back({PanelAction::Kind::Prev, 0});
        if (c.roundBtn("play", 98, y, 10, np.playing ? "icon.pause" : "icon.play", np.playing ? "||" : ">", a))
            c.actions.push_back({PanelAction::Kind::PlayPause, 0});
        if (c.roundBtn("next", 126, y, 8, "icon.next", ">>", a)) c.actions.push_back({PanelAction::Kind::Next, 0});
        if (c.roundBtn("repeat", 150, y, 6.5f, "icon.refresh", "R", a)) c.actions.push_back({PanelAction::Kind::Repeat, 0});
        if (np.repeat == 1) c.text("1", 153, y + 0.5f, 0.45f, ACCENT2, a);
        else if (np.repeat == 2) c.disc(155, y + 4, 1.2f, ACCENT2, a);
    }
    c.hit("cover", 36, 18, 124, 124);
    if (c.clicked("cover")) c.actions.push_back({PanelAction::Kind::PlayPause, 0});
    c.hit("seek", 30, 169, 136, 10);
    if (c.clicked("seek") && np.hasTrack && np.durationMs > 0) {
        mActive = "seek";
        c.actions.push_back({PanelAction::Kind::Seek, int64_t(clamp01((mHx - 30) / 136) * float(np.durationMs))});
    }

    c.text("LyricsForge", 206, 10, 0.85f, WHITE, a); // the panel's name (credit to LyricsFlow by 374m stays in the notices)
    float hc = c.hit("x", 351, 6, 15, 15);
    c.disc(358.5f, 13.5f, 7.5f, lerpRgb(WHITE, CLOSE_R, hc), (0.08f + 0.55f * hc) * a);
    if (!c.image("icon.close", 355.5f, 10.5f, 6, 6, a, WHITE, true)) c.text("x", 355.5f, 10.5f, 0.7f, WHITE, a);
    if (c.clicked("x")) c.actions.push_back({PanelAction::Kind::Close, 0});
    std::string const nrm = "Normal";
    float const       nw  = c.textW(nrm, 0.62f) + 12;
    float             hn  = c.hit("nrm", 346 - nw, 6, nw, 15);
    c.round(346 - nw, 6, nw, 15, 7.5f, WHITE, WHITE, (0.07f + 0.12f * hn) * a);
    c.text(nrm, 352 - nw, 10.5f, 0.62f, WHITE, (0.8f + 0.2f * hn) * a);
    if (c.clicked("nrm")) c.actions.push_back({PanelAction::Kind::OpenFullMenu, 0});

    static char const* const tabs[] = {"Home", "Sky", "Lyrics", "Look", "FX", "More"};
    float const tw = (160.0f - 3.0f * 5) / 6;
    for (int i = 0; i < 6; ++i) {
        float       tx  = 206 + float(i) * (tw + 3);
        bool        sel = mPage == i || (i == 5 && (mPage == 6 || mPage == 7)); // FPS + Video screen sit under More
        std::string id  = "tab" + std::to_string(i);
        float       h   = c.hit(id, tx, 203, tw, 14);
        c.box(tx, 203, tw, 14, 7, h, a, sel);
        float       ts  = std::max(0.5f, std::min(0.62f, 0.62f * (tw - 5) / std::max(1.0f, c.textW(tabs[i], 0.62f)))); // shrink to fit
        std::string lab = c.ellip(tabs[i], tw - 4, ts);
        c.text(lab, tx + (tw - c.textW(lab, ts)) / 2, 207 + (0.62f - ts) * 3.5f, ts, WHITE, (sel ? 1.0f : 0.7f + 0.3f * h) * a);
        if (c.clicked(id) && !sel) { mPage = i; mPageTime = c.in.nowMs; }
    }

    c.pageA = a * outCubic(clamp01(float(c.in.nowMs - mPageTime) / 220.0f));
    switch (mPage) {
    case 0: home(c, cfg); break;
    case 1: skies(c, cfg); break;
    case 2: lyrics(c, cfg); break;
    case 3: look(c, cfg, c.fonts); break;
    case 4: fx(c, cfg); break;
    case 6: fps(c, cfg); break;
    case 7: screen(c, cfg); break;
    default: more(c, cfg); break;
    }
    if (c.clicked("nrm") || (mHovered && mHot == "nrm")) c.hint = hintFor("Normal");
    // the line under the panel's name: the song - or, while the pointer rests on a control, what that control does
    if (c.hint) {
        std::string const hs = c.hint;
        float const       ts = c.fit(hs, 158, 0.6f);
        c.text(c.ellip(hs, 158, ts), 206, 28, ts, WHITE, 0.95f * a);
    } else {
        std::string const line = np.hasTrack ? np.title + "  \xC2\xB7  " + np.artist : std::string("No music");
        c.image("icon.music", 206, 28, 5, 5, 0.75f * a, ACCENT2, true);
        c.text(c.ellip(line, 150, 0.62f), 214, 28, 0.62f, ACCENT2, 0.75f * a);
    }
}

// ---------------------------------------------------------------- pages
void Panel::skies(Ctx& c, Config& cfg) {
    float const a   = c.pageA;
    auto const& ord = skyOrder();
    bool const  on  = cfg.skyPreset != "off";
    c.toggle2("skon", 206, 45, 78, "Sky", on, [&] { cfg.skyPreset = on ? "off" : ord[0].id; }, a);
    // [BF] Random: the skies change by themselves (per song and on the big moments) instead of you picking one
    c.toggle2("skrnd", 288, 45, 78, "Random", cfg.skyShuffle, [&] {
        cfg.skyShuffle = !cfg.skyShuffle;
        if (cfg.skyShuffle && cfg.skyPreset == "off") cfg.skyPreset = ord[0].id; // random needs the sky on
    }, a);
    int const per = 6, pages = int((ord.size() + per - 1) / per);
    mSkyPage      = ((mSkyPage % pages) + pages) % pages;
    float const w = 48, h = 27;
    for (int i = 0; i < per; ++i) {
        size_t idx = size_t(mSkyPage * per + i);
        if (idx >= ord.size()) break;
        auto const& sp   = ord[idx];
        float       x    = 206 + float(i % 3) * (w + 8), y = 66 + float(i / 3) * (h + 13);
        bool        sel  = cfg.skyPreset == sp.id;
        std::string id   = std::string("sky") + sp.id;
        float       hv   = c.hit(id, x - 1, y - 1, w + 2, h + 12);
        float       lift = hv * 1.2f;
        if (sel) c.round(x - 2, y - 2 - lift, w + 4, h + 4, 6, ACCENT, ACCENT2, a);
        else if (hv > 0.01f) c.round(x - 1.5f, y - 1.5f - lift, w + 3, h + 3, 5.5f, WHITE, WHITE, 0.5f * hv * a);
        if (!c.image(std::string("sky.") + sp.id, x, y - lift, w, h, a)) c.round(x, y - lift, w, h, 4, sp.top, sp.horizon, a);
        c.text(c.ellip(sp.name, w, 0.56f), x + 1, y + h + 3, 0.56f, WHITE, (sel ? 1.0f : 0.75f + 0.25f * hv) * a);
        if (c.clicked(id)) { cfg.skyPreset = sp.id; cfg.skyShuffle = false; c.changed = true; } // picking one = your sky
    }
    c.pager("sk", 146, mSkyPage, pages, mSkyPage, a);
    cfg.skyStrength = 0.1f + 0.9f * c.slider("str", "Strength", 162, (cfg.skyStrength - 0.1f) / 0.9f, a);
    cfg.skySpeed    = 0.25f + 1.75f * c.slider("spd", "Speed", 178, (cfg.skySpeed - 0.25f) / 1.75f, a);
    cfg.skyPattern  = 0.2f + 1.3f * c.slider("pat", "Pattern", 194, (cfg.skyPattern - 0.2f) / 1.3f, a);
}

void Panel::lyrics(Ctx& c, Config& cfg) {
    float const a = c.pageA;
    c.toggle(0, "Lyrics in the sky", cfg.showLyrics, [&] { cfg.showLyrics = !cfg.showLyrics; }, a);
    bool const fl = cfg.lyricsStyle == LyricsStyle::Floating;
    c.toggle2("t1", 206, 67, 78, "Floating words", fl, [&] { cfg.lyricsStyle = fl ? LyricsStyle::Sky : LyricsStyle::Floating; }, a);
    c.toggle2("skfol", 288, 67, 78, "Follow view", cfg.skyFollow, [&] { cfg.skyFollow = !cfg.skyFollow; }, a); // LyricsFlow 1.0
    c.toggle2("beat", 206, 87, 78, "Beat pulse", cfg.beatGlow, [&] { cfg.beatGlow = !cfg.beatGlow; }, a);
    c.toggle2("notes", 288, 87, 78, "Music notes", cfg.musicNotes, [&] { cfg.musicNotes = !cfg.musicNotes; }, a);
    c.toggle2("smus", 206, 105, 78, "Sky reacts", cfg.fxSkyMusic, [&] { cfg.fxSkyMusic = !cfg.fxSkyMusic; }, a);
    c.toggle2("ugr", 288, 105, 78, "Underground", cfg.showUnderground, [&] { cfg.showUnderground = !cfg.showUnderground; }, a);
    c.toggle2("spread", 206, 123, 78, "Spread out", cfg.spreadOut, [&] { cfg.spreadOut = !cfg.spreadOut; }, a);
    c.toggle2("wline", 288, 123, 78, "Whole line", cfg.wholeLine, [&] { cfg.wholeLine = !cfg.wholeLine; }, a); // [BF] one row
    cfg.textOpacity = 0.2f + 0.8f * c.slider("lop", "Opacity", 145, (cfg.textOpacity - 0.2f) / 0.8f, a);
    cfg.lyricsScale = 0.4f + 2.1f * c.slider("lsz", "Size", 159, (cfg.lyricsScale - 0.4f) / 2.1f, a);
    // [BF] how far the floating words stand (Scene: 5..7.5 blocks x 0.4..2)
    cfg.lyricsDistance = 0.4f + 1.6f * c.slider("ldist", "Distance", 173, (std::clamp(cfg.lyricsDistance, 0.4f, 2.0f) - 0.4f) / 1.6f, a);
    offset(c, cfg, 187);
}

void Panel::offset(Ctx& c, Config& cfg, float y) {
    float const a = c.pageA;
    c.text("Lyrics timing", 206, y, 0.66f, WHITE, 0.85f * a);
    std::string v = (cfg.syncOffsetMs > 0 ? "+" : "") + std::to_string(cfg.syncOffsetMs) + " ms";
    c.text(v, 330 - c.textW(v, 0.66f) / 2, y, 0.66f, WHITE, a);
    float hl = c.hit("offl", 294, y - 4, 14, 14), hr = c.hit("offr", 352, y - 4, 14, 14);
    c.box(294, y - 4, 14, 14, 7, hl, a);
    c.box(352, y - 4, 14, 14, 7, hr, a);
    c.text("\xE2\x80\xB9", 299, y, 0.66f, WHITE, a);
    c.text("\xE2\x80\xBA", 357, y, 0.66f, WHITE, a);
    if (c.clicked("offl")) { cfg.syncOffsetMs = std::max(-2000, cfg.syncOffsetMs - 100); c.changed = true; }
    if (c.clicked("offr")) { cfg.syncOffsetMs = std::min(2000, cfg.syncOffsetMs + 100); c.changed = true; }
}

void Panel::look(Ctx& c, Config& cfg, FontSet const& fonts) {
    float const a = c.pageA;
    c.text("Text color", 206, 45, 0.62f, WHITE, 0.55f * a);
    auto const themes = allThemes();
    int const  n      = std::min<int>(int(themes.size()), 20);
    for (int i = 0; i < n; ++i) {
        auto const& th  = themes[size_t(i)];
        float       x   = 212 + float(i % 10) * 16, y = 60 + float(i / 10) * 15;
        bool        sel = !cfg.customTheme && cfg.singleColor == 0 && cfg.theme == th.id;
        std::string id  = "th" + std::string(th.id);
        float       hv  = c.hit(id, x - 6, y - 6, 12, 12);
        if (sel) { c.disc(x, y, 6.6f, WHITE, a); c.disc(x, y, 5.2f, BOTTOM, a); }
        float r = 4.6f + hv * 0.6f;
        c.disc(x, y, r, th.a & 0xFFFFFF, a);
        c.disc(x, y, r * 0.55f, th.main & 0xFFFFFF, a);
        if (c.clicked(id)) { cfg.theme = std::string(th.id); cfg.customTheme = false; cfg.singleColor = 0; c.changed = true; }
    }
    std::vector<Font const*> fl;
    for (auto const& f : fonts.all()) fl.push_back(&f);
    int const per = 6, pages = std::max(1, int((fl.size() + per - 1) / per));
    mFontPage     = ((mFontPage % pages) + pages) % pages;
    c.text("Font", 206, 86, 0.62f, WHITE, 0.55f * a);
    for (int i = 0; i < per; ++i) {
        size_t idx = size_t(mFontPage * per + i);
        if (idx >= fl.size()) break;
        Font const* f = fl[idx];
        c.option("f" + f->id, 206 + float(i % 2) * 82, 95 + float(i / 2) * 17, 78, 14, fontName(f->id), cfg.font == f->id, [&] { cfg.font = f->id; }, a);
    }
    c.pager("fp", 84, mFontPage, pages, mFontPage, a);
    c.toggle2("caps", 206, 148, 78, "Capitals", cfg.allCaps, [&] { cfg.allCaps = !cfg.allCaps; }, a);
    c.toggle2("glow", 288, 148, 78, "Glow", cfg.glow, [&] { cfg.glow = !cfg.glow; }, a);
    bool const typed = cfg.enterAnim == EnterAnim::Neon;
    c.toggle2("typed", 206, 167, 78, "Typed out", typed, [&] { cfg.enterAnim = typed ? EnterAnim::Word : EnterAnim::Neon; }, a);
    bool const threeD = cfg.twoColor && cfg.textStyle == TextStyle::Neon; // the blue/red offset look of the first fonts
    c.toggle2("twoc", 288, 167, 78, "3D colours", threeD, [&] {
        if (threeD) cfg.twoColor = false;
        else { cfg.twoColor = true; cfg.textStyle = TextStyle::Neon; }
    }, a);
    static char const* const sh[] = {"No shadow", "Soft", "Strong"};
    for (int i = 0; i < 3; ++i)
        c.option("sh" + std::to_string(i), 206 + float(i) * 54, 186, 50, 13, sh[i], cfg.textShadow == i, [&, i] { cfg.textShadow = i; }, a);
}

// [BF] The "Ground Drop" preset (reference video): plain white Minecraft text a few blocks ahead, letters fall one
// by one and lie on the blocks, still readable.
void applyGroundLook(Config& cfg) {
    static char const* const kLook = R"({"lyricsStyle":"FLOATING","font":"minecraft","theme":"minecraft","textStyle":"CLEAN",
        "textShadow":1,"twoColor":false,"glow":false,"varySizes":false,"arcLayout":false,"enterAnim":"WORD","exitAnim":"FALL",
        "maxLines":1,"fallingLetters":true,"letterLand":"FLAT","fallDelayMs":200,"gravity":16,"bounce":0.1,"friction":0.8,
        "spin":0.3,"letterLifetimeMs":6000,"letterFadeMs":1500,"lyricsDistance":0.65,"lyricsScale":0.75,"fxWave":false,
        "fxRainbow":false,"fxBeatShake":false,"wholeLine":true})";
    if (auto j = json::parse(kLook)) applyJson(cfg, *j);
}

// [BF] FX tab: how words come in and leave (incl. the falling-letter physics and the break-apart exits), plus
// effects that run while a line is up.
void Panel::fx(Ctx& c, Config& cfg) {
    float const a = c.pageA;
    c.pager("fxp", 43, mFxPage, 6, mFxPage, a); // 2: animated letters, 3: Director, 4: scenes, 5: cinema, 6: player
    if (mFxPage == 4) { cinema(c, cfg); return; }
    if (mFxPage == 5) { hudPage(c, cfg); return; }
    if (mFxPage == 1) { letterFx(c, cfg); return; }
    if (mFxPage == 2) { director(c, cfg); return; }
    if (mFxPage == 3) { scenes(c, cfg); return; }
    c.text("Words come in", 206, 45, 0.62f, WHITE, 0.55f * a);
    static std::pair<EnterAnim, char const*> const ins[] = {{EnterAnim::Word, "Pop"},   {EnterAnim::Fade, "Fade"}, {EnterAnim::Rise, "Rise"},
                                                            {EnterAnim::Drop, "Drop"},  {EnterAnim::Spin, "Spin"}, {EnterAnim::Zoom, "Zoom"},
                                                            {EnterAnim::Glitch, "Glitch"}, {EnterAnim::Neon, "Typed"}};
    for (int i = 0; i < 8; ++i) {
        auto [v, lab] = ins[i];
        c.option("fi" + std::to_string(i), 206 + float(i % 4) * 40.5f, 53 + float(i / 4) * 15, 38, 13, lab, cfg.enterAnim == v,
                 [&cfg, v = v] { cfg.enterAnim = v; }, a);
    }
    c.text("Words leave", 206, 86, 0.62f, WHITE, 0.55f * a);
    static std::pair<ExitAnim, char const*> const outs[] = {{ExitAnim::FloatUp, "Float up"}, {ExitAnim::Drift, "Drift"},     {ExitAnim::Fade, "Fade"},
                                                            {ExitAnim::Fall, "Fall"}, {ExitAnim::Shatter, "Shatter"}, {ExitAnim::Dissolve, "Dissolve"},
                                                            {ExitAnim::Explode, "Explode"},  {ExitAnim::Burn, "Burn"},       {ExitAnim::Glitch, "Glitch"},
                                                            {ExitAnim::Vortex, "Vortex"}};
    for (int i = 0; i < 10; ++i) {
        auto [v, lab] = outs[i];
        c.option("fo" + std::to_string(i), 206 + float(i % 4) * 40.5f, 94 + float(i / 4) * 15, 38, 13, lab, cfg.exitAnim == v,
                 [&cfg, v = v] {
                     cfg.exitAnim       = v;
                     cfg.fallingLetters = v == ExitAnim::Fall; // the old toggle follows the choice
                 },
                 a);
    }
    c.toggle2("fxw", 206, 142, 78, "Wave", cfg.fxWave, [&] { cfg.fxWave = !cfg.fxWave; }, a);
    c.toggle2("fxr", 288, 142, 78, "Rainbow", cfg.fxRainbow, [&] { cfg.fxRainbow = !cfg.fxRainbow; }, a);
    c.toggle2("fxs", 206, 160, 78, "Beat shake", cfg.fxBeatShake, [&] { cfg.fxBeatShake = !cfg.fxBeatShake; }, a);
    c.toggle2("fxl", 288, 160, 78, "Land flat", cfg.letterLand == LetterLand::Flat,
              [&] { cfg.letterLand = cfg.letterLand == LetterLand::Flat ? LetterLand::Tumble : LetterLand::Flat; }, a);
    if (cfg.exitAnim == ExitAnim::Fall) { // [BF] one click to the reference-video look (small white pixel text, low, close)
        bool const on = cfg.font == "minecraft" && !cfg.glow && cfg.maxLines == 1 && cfg.wholeLine && cfg.letterLand == LetterLand::Flat;
        c.toggle2("fxg", 206, 182, 160, "Ground look (video)", on, [&cfg] { applyGroundLook(cfg); }, a);
    } else
        cfg.fxIntensity = 0.2f + 1.8f * c.slider("fxi", "Break power", 186, (std::clamp(cfg.fxIntensity, 0.2f, 2.0f) - 0.2f) / 1.8f, a);
}

// [BF] FX page 2: animated letters (fire, water, ice ... drawn per letter by RF's glyph shader), their colour,
// rainbow, speed and strength.
void Panel::letterFx(Ctx& c, Config& cfg) {
    float const a = c.pageA;
    c.text("Animated letters", 206, 45, 0.62f, WHITE, 0.55f * a);
    static char const* const names[] = {"None", "Neon", "Fire", "Water", "Ice", "Electric", "Lava", "Glitch", "Galaxy", "Ink", "Holo"};
    for (int i = 0; i < 11; ++i)
        c.option("lx" + std::to_string(i), 206 + float(i % 4) * 40.5f, 56 + float(i / 4) * 15, 38, 13, names[i], cfg.letterFx == i,
                 [&cfg, i] { cfg.letterFx = i; }, a);
    c.text("Colour", 206, 104, 0.62f, WHITE, 0.55f * a);
    static uint32_t const cols[] = {0, 0xFFFFFF, 0xFF3B3B, 0xFF8A1E, 0xFFE03A, 0x3BFF6A, 0x2EE6FF, 0x3B6BFF, 0xA64BFF, 0xFF4FD8};
    for (int i = 0; i < 10; ++i) {
        float       x = 212 + float(i) * 16, y = 118;
        bool        sel = (cols[i] == 0 && cfg.letterFxColor == 0) || (cols[i] != 0 && (uint32_t(cfg.letterFxColor) & 0xFFFFFFu) == cols[i] && cfg.letterFxColor != 0);
        std::string id  = "lxc" + std::to_string(i);
        float       hv  = c.hit(id, x - 6, y - 6, 12, 12);
        if (sel) { c.disc(x, y, 6.6f, WHITE, a); c.disc(x, y, 5.2f, BOTTOM, a); }
        float r = 4.6f + hv * 0.6f;
        if (cols[i] == 0) { // "text colour": the theme's two colours
            auto const th = currentTheme(cfg);
            c.disc(x, y, r, th.a & 0xFFFFFF, a);
            c.disc(x, y, r * 0.55f, th.main & 0xFFFFFF, a);
        } else
            c.disc(x, y, r, cols[i], a);
        if (c.clicked(id)) { cfg.letterFxColor = cols[i] == 0 ? 0 : int32_t(0xFF000000u | cols[i]); c.changed = true; }
    }
    c.toggle2("lxr", 206, 128, 78, "Rainbow", cfg.fxRainbow, [&] { cfg.fxRainbow = !cfg.fxRainbow; }, a);
    cfg.letterFxSpeed = 0.25f + 2.75f * c.slider("lxs", "Speed", 152, (std::clamp(cfg.letterFxSpeed, 0.25f, 3.0f) - 0.25f) / 2.75f, a);
    cfg.letterFxIntensity =
        0.2f + 1.8f * c.slider("lxi", "Strength", 168, (std::clamp(cfg.letterFxIntensity, 0.2f, 2.0f) - 0.2f) / 1.8f, a);
    if (cfg.letterFx != 0 && cfg.font == "minecraft")
        c.text("Pixel font: pick another font to see it", 206, 184, 0.55f, ACCENT2, 0.8f * a);
}

// [BF] FX page 3: the Director (Conductor) - what reacts to the song, and how strongly
void Panel::director(Ctx& c, Config& cfg) {
    float const a = c.pageA;
    c.text("Director", 206, 45, 0.62f, WHITE, 0.55f * a);
    c.toggle2("dr", 206, 54, 78, "Director", cfg.director, [&] { cfg.director = !cfg.director; }, a);
    c.toggle2("tc", 288, 54, 78, "Title card", cfg.titleCard, [&] { cfg.titleCard = !cfg.titleCard; }, a);
    c.toggle2("hw", 206, 70, 78, "Hero words", cfg.heroWords, [&] { cfg.heroWords = !cfg.heroWords; }, a);
    c.toggle2("cg", 288, 70, 78, "Contrast", cfg.contrastGuard, [&] { cfg.contrastGuard = !cfg.contrastGuard; }, a);
    c.toggle2("cs", 206, 86, 78, "Sky writes", cfg.constellations, [&] { cfg.constellations = !cfg.constellations; }, a);
    c.toggle2("sm", 206, 102, 52, "Memory", cfg.songMemory, [&] { cfg.songMemory = !cfg.songMemory; }, a);
    c.toggle2("ac", 260, 102, 52, "Album", cfg.albumColors, [&] { cfg.albumColors = !cfg.albumColors; }, a);
    c.toggle2("at", 314, 102, 52, "Motes", cfg.atmosphere, [&] { cfg.atmosphere = !cfg.atmosphere; }, a);
    // [BF] the full-screen look (RF on D3D12): grade per scene, impact frames on drops, cinema bars in builds
    c.toggle2("gr", 206, 118, 52, "Grade", cfg.cinemaGrade, [&] { cfg.cinemaGrade = !cfg.cinemaGrade; }, a);
    c.toggle2("if", 260, 118, 52, "Impact", cfg.impactFrames, [&] { cfg.impactFrames = !cfg.impactFrames; }, a);
    c.toggle2("lb", 314, 118, 52, "Bars", cfg.letterbox, [&] { cfg.letterbox = !cfg.letterbox; }, a);
    c.toggle2("fb", 288, 86, 78, "FOV breath", cfg.fovBreath, [&] { cfg.fovBreath = !cfg.fovBreath; }, a);
    c.text("Reactivity", 206, 140, 0.62f, WHITE, 0.55f * a);
    static char const* const r[] = {"Soft", "Balanced", "Dynamic", "Cinema"};
    for (int i = 0; i < 4; ++i)
        c.option("rx" + std::to_string(i), 206 + float(i) * 40.5f, 148, 38, 13, r[i], cfg.reactivity == i, [&cfg, i] { cfg.reactivity = i; }, a);
    static char const* const tip[] = {"gentle: the lyrics stay the focus", "calm verses, full choruses",
                                      "big contrast between sections", "everything for the drop"};
    c.text(tip[std::clamp(cfg.reactivity, 0, 3)], 206, 166, 0.55f, ACCENT2, 0.8f * a);
    // [BF] lyric-video words, Showcase camera cuts, cover colour in the grade, end credits
    c.option("kw", 206, 177, 38, 13, "Words", cfg.kineticWords, [&] { cfg.kineticWords = !cfg.kineticWords; }, a);
    c.option("dc", 246.5f, 177, 38, 13, "Cuts", cfg.directorCuts, [&] { cfg.directorCuts = !cfg.directorCuts; }, a);
    c.option("st", 287, 177, 38, 13, "Tint", cfg.songTint, [&] { cfg.songTint = !cfg.songTint; }, a);
    c.option("so", 327.5f, 177, 38, 13, "Outro", cfg.songOutro, [&] { cfg.songOutro = !cfg.songOutro; }, a);
    // [LyricsForge] the sky lights the world: its colour on the ground, drops flood it, dark moments dim it
    c.toggle2("wl", 206, 193, 78, "Sky light", cfg.worldLight, [&] { cfg.worldLight = !cfg.worldLight; }, a);
    c.toggle2("pc", 288, 193, 78, "PvP calm", cfg.combatCalm, [&] { cfg.combatCalm = !cfg.combatCalm; }, a);
}

// [BF] FX page 4: Scene Studio - one tap sets the whole look (sky, letters, colours, motion, Director style)
void Panel::scenes(Ctx& c, Config& cfg) {
    float const a = c.pageA;
    c.text("Scenes", 206, 45, 0.62f, WHITE, 0.55f * a);
    auto const& all = builtinScenes();
    for (size_t i = 0; i < all.size() && i < 18; ++i) { // 2 columns x 9 rows
        auto const& s = all[i];
        c.option("sc" + std::to_string(i), 206 + float(i % 2) * 81, 52 + float(i / 2) * 11, 78, 10, s.name, cfg.scene == s.id,
                 [&cfg, &s] { applyScene(cfg, s); }, a);
    }
    c.toggle2("ss", 206, 153, 160, "Remember per song", cfg.songScenes, [&] { cfg.songScenes = !cfg.songScenes; }, a);
    std::string mood = "pick a scene: sky, letters and Director move together";
    if (auto s = findScene(cfg.scene)) mood = s->mood;
    c.text(mood, 206, 172, 0.52f, ACCENT2, 0.8f * a);
}

// [BF] FX page 5: Cinema - the newest touches, Showcase, tap-sync (fix a song's timing by clicking on each line) and
// placing the lyrics by hand
void Panel::cinema(Ctx& c, Config& cfg) {
    float const a = c.pageA;
    c.text("Cinema", 206, 45, 0.62f, WHITE, 0.55f * a);
    c.toggle2("rb", 206, 54, 78, "Ribbon", cfg.wordRibbon, [&] { cfg.wordRibbon = !cfg.wordRibbon; }, a);
    c.toggle2("mi", 288, 54, 78, "Impacts", cfg.materialImpacts, [&] { cfg.materialImpacts = !cfg.materialImpacts; }, a);
    c.toggle2("sd", 206, 70, 78, "Stereo drift", cfg.stereoDrift > 0.01f, [&] { cfg.stereoDrift = cfg.stereoDrift > 0.01f ? 0.0f : 0.5f; }, a);
    c.toggle2("sc", 288, 70, 78, "Showcase", cfg.showcase, [&] { cfg.showcase = !cfg.showcase; }, a);
    c.option("sn", 206, 87, 52, 14, "Snow", cfg.snowAnySky, [&] { cfg.snowAnySky = !cfg.snowAnySky; }, a);
    c.option("lo", 260, 87, 52, 14, "Lyrics", cfg.showLyrics, [&] { cfg.showLyrics = !cfg.showLyrics; }, a);
    c.option("in", 314, 87, 52, 14, "Beats", cfg.instrumentalFx, [&] { cfg.instrumentalFx = !cfg.instrumentalFx; }, a); // [BF] instrumentals
    // tap-sync
    auto const& m = mMedia;
    c.text("Tap sync", 206, 104, 0.62f, WHITE, 0.55f * a);
    if (!m.tapOn) {
        c.option("ts0", 206, 112, 160, 14, m.hasLyrics ? "Start tap sync" : "Tap sync (needs lyrics)", false, [&] {
            if (m.hasLyrics) c.actions.push_back({PanelAction::Kind::TapStart, 0});
        }, a);
        c.text("click TAP as each line starts", 206, 130, 0.5f, ACCENT2, 0.7f * a);
    } else {
        std::string const next = m.tapNext.empty() ? "(last line)" : m.tapNext;
        c.text("next: " + next.substr(0, std::min<size_t>(next.size(), 34)), 206, 112, 0.52f, ACCENT2, 0.85f * a);
        c.option("ts1", 206, 119, 160, 15, "TAP  (" + std::to_string(m.taps) + ")", true, [&] { c.actions.push_back({PanelAction::Kind::Tap, 0}); }, a);
        c.option("ts2", 206, 136, 52, 12, "Undo", false, [&] { c.actions.push_back({PanelAction::Kind::TapUndo, 0}); }, a);
        c.option("ts3", 260, 136, 52, 12, "Save", false, [&] { c.actions.push_back({PanelAction::Kind::TapSave, 0}); }, a);
        c.option("ts4", 314, 136, 52, 12, "Cancel", false, [&] { c.actions.push_back({PanelAction::Kind::TapCancel, 0}); }, a);
        // mark the song's moments while it plays: the Director hits exactly there from now on
        c.text("mark now (" + std::to_string(m.marks) + "):", 206, 153, 0.5f, ACCENT2, 0.8f * a);
        static char const* const mk[] = {"Build", "Drop", "Chorus", "Calm"};
        static char const kk[] = {'b', 'd', 'c', 'q'};
        for (int i = 0; i < 4; ++i)
            c.option("tm" + std::to_string(i), 206 + float(i) * 40.5f, 161, 38, 12, mk[i], false,
                     [&c, i] { c.actions.push_back({PanelAction::Kind::TapMark, int64_t(kk[i])}); }, a);
        return; // the place-lyrics block comes back after tap-sync
    }
    // place by hand (floating lyrics)
    c.text("Place lyrics", 206, 153, 0.62f, WHITE, 0.55f * a);
    c.option("pn0", 206, 161, 78, 13, "Pin here", cfg.pinned, [&] { c.actions.push_back({PanelAction::Kind::PinHere, 0}); }, a);
    c.option("pn1", 288, 161, 78, 13, "Unpin", false, [&] { cfg.pinned = false; }, a);
    if (cfg.pinned) {
        double const yr = cfg.pinYaw * kPi / 180.0;
        float const  fx = float(-std::sin(yr)), fz = float(std::cos(yr)); // the way you faced when pinning
        c.option("pn2", 206, 176, 38, 12, "Up", false, [&] { cfg.pinY += 0.25f; }, a);
        c.option("pn3", 246.5f, 176, 38, 12, "Down", false, [&] { cfg.pinY -= 0.25f; }, a);
        c.option("pn4", 287, 176, 38, 12, "Closer", false, [&] { cfg.pinX -= fx * 0.5f; cfg.pinZ -= fz * 0.5f; }, a);
        c.option("pn5", 327.5f, 176, 38, 12, "Farther", false, [&] { cfg.pinX += fx * 0.5f; cfg.pinZ += fz * 0.5f; }, a);
    } else if (cfg.lyricsStyle != LyricsStyle::Floating)
        c.text("pinning moves Floating lyrics", 206, 178, 0.5f, ACCENT2, 0.7f * a);
}

// [BF] FX page 6: the corner music player (LyricsFlow 2.2's Extra tab idea)
void Panel::hudPage(Ctx& c, Config& cfg) {
    float const a = c.pageA;
    c.text("Music player", 206, 45, 0.62f, WHITE, 0.55f * a);
    c.toggle2("hp", 206, 54, 78, "Show it", cfg.hudPlayer, [&] { cfg.hudPlayer = !cfg.hudPlayer; }, a);
    c.toggle2("hl", 288, 54, 78, "Lyrics in it", cfg.hudPlayerLyrics, [&] { cfg.hudPlayerLyrics = !cfg.hudPlayerLyrics; }, a);
    c.toggle2("hr", 206, 70, 78, "Rounded", cfg.hudRound, [&] { cfg.hudRound = !cfg.hudRound; }, a);
    c.toggle2("hc", 288, 70, 78, "Cover colour", cfg.hudColorFromCover, [&] { cfg.hudColorFromCover = !cfg.hudColorFromCover; }, a);
    c.text("Place", 206, 92, 0.62f, WHITE, 0.55f * a);
    static char const* const where[] = {"Top left", "Top right", "Low left", "Low right"};
    static float const wx[] = {0.01f, 0.99f, 0.01f, 0.99f}, wy[] = {0.12f, 0.12f, 0.62f, 0.62f};
    for (int i = 0; i < 4; ++i) {
        bool const sel = std::fabs(cfg.hudPlayerX - wx[i]) < 0.02f && std::fabs(cfg.hudPlayerY - wy[i]) < 0.02f;
        c.option("hw" + std::to_string(i), 206 + float(i % 2) * 82, 100 + float(i / 2) * 15, 78, 13, where[i], sel,
                 [&cfg, i] { cfg.hudPlayerX = wx[i]; cfg.hudPlayerY = wy[i]; }, a);
    }
    c.option("hu", 206, 133, 38, 12, "Up", false, [&] { cfg.hudPlayerY = std::max(0.0f, cfg.hudPlayerY - 0.04f); }, a);
    c.option("hd", 246.5f, 133, 38, 12, "Down", false, [&] { cfg.hudPlayerY = std::min(1.0f, cfg.hudPlayerY + 0.04f); }, a);
    c.option("hs", 287, 133, 38, 12, "Smaller", false, [&] { cfg.hudPlayerScale = std::max(0.5f, cfg.hudPlayerScale - 0.1f); }, a);
    c.option("hb", 327.5f, 133, 38, 12, "Bigger", false, [&] { cfg.hudPlayerScale = std::min(2.0f, cfg.hudPlayerScale + 0.1f); }, a);
    c.text("More", 206, 152, 0.62f, WHITE, 0.55f * a);
    c.option("tl", 206, 161, 52, 14, "Translate", cfg.translations, [&] { cfg.translations = !cfg.translations; }, a);
    c.option("pt", 260, 161, 52, 14, "Portals", cfg.portals, [&] { cfg.portals = !cfg.portals; }, a);
    c.option("sl", 314, 161, 52, 14, "Framing", cfg.shotLanguage, [&] { cfg.shotLanguage = !cfg.shotLanguage; }, a);
    // [BF] Clip mode: OBS (Replay Buffer running) or NVIDIA saves the big moment - LyricsForge presses the save hotkey
    c.option("cm", 206, 178, 160, 14, cfg.clipMode ? "Clip mode: on (saves a replay)" : "Clip mode: off", cfg.clipMode,
             [&] { cfg.clipMode = !cfg.clipMode; }, a);
}

// [BF] The 4th tab: LyricsFlow 2.1's performance settings (Profiles, quality, Auto FPS, FPS boost) laid out with the
// WorldPanel widgets. (2.1 has Cosmetics here: hats / death animations are not in the Bedrock port.)
void Panel::fps(Ctx& c, Config& cfg) {
    float const a = c.pageA;
    c.text("Profile", 206, 45, 0.62f, WHITE, 0.55f * a);
    c.option("pf0", 206, 54, 78, 14, "Chill", cfg.profile == 0, [&] { applyProfile(cfg, 0); }, a);
    c.option("pf1", 288, 54, 78, 14, "PvP", cfg.profile == 1, [&] { applyProfile(cfg, 1); }, a);
    c.text("Graphics (lyrics & sky)", 206, 75, 0.62f, WHITE, 0.55f * a);
    static char const* const q[] = {"Fast", "Balanced", "Pretty"};
    for (int i = 0; i < 3; ++i)
        c.option("q" + std::to_string(i), 206 + float(i) * 54, 84, 50, 13, q[i], cfg.quality == i, [&, i] { cfg.quality = i; }, a);
    c.toggle2("auto", 206, 103, 160, "Automatic FPS", cfg.autoPerf, [&] { cfg.autoPerf = !cfg.autoPerf; }, a);
    float tv = c.slider("tgt", cfg.targetFps > 0 ? "Target " + std::to_string(cfg.targetFps) : std::string("Target auto"), 126,
                        float(cfg.targetFps) / 240.0f, a);
    cfg.targetFps = int(std::lround(tv * 240.0f / 5.0f)) * 5;
    if (cfg.targetFps > 0 && cfg.targetFps < 30) cfg.targetFps = 0; // the low end of the track = auto
    // (the Java mod's "FPS boost (game, next start)" switch did nothing in this port: removed, release audit 2026-12-30)
    std::string st = !cfg.autoPerf ? "Auto off"
                   : c.in.perfLevel > 0 ? "Auto is saving: level " + std::to_string(c.in.perfLevel) + " of 6"
                                        : std::string("All on - FPS are fine");
    c.text(st, 206, 165, 0.6f, ACCENT2, 0.85f * a);
    char b[64];
    std::snprintf(b, sizeof b, "FPS %d  \xC2\xB7  Mod %.2f ms", c.in.fps, c.in.modMs);
    c.text(b, 206, 177, 0.56f, WHITE, 0.6f * a);
}

// [BF] Cinema home: the first thing you see. Scene cards with a living preview, one Intensity dial, the big switches,
// "Save as my scene". The small toggles live behind Advanced (the FX tab).
void Panel::home(Ctx& c, Config& cfg) {
    float const a = c.pageA;
    std::vector<StudioScene const*> all;
    for (auto const& s : builtinScenes()) all.push_back(&s);
    if (mMedia.userScenes)
        for (auto const& s : *mMedia.userScenes) all.push_back(&s);
    c.text("Scenes", 206, 45, 0.62f, WHITE, 0.55f * a);
    c.option("hauto", 250, 42, 66, 12, cfg.autoScene ? "Auto: on" : "Auto: off", cfg.autoScene, [&] { cfg.autoScene = !cfg.autoScene; }, a);
    int const per = 6, pages = std::max(1, int((all.size() + per - 1) / per));
    mHomePage = ((mHomePage % pages) + pages) % pages;
    auto const& ord = skyOrder();
    auto skyInfo = [&](std::string const& id) -> SkyPresetInfo const* {
        for (auto const& sp : ord) if (id == sp.id) return &sp;
        return nullptr;
    };
    float const w = 50, h = 28, t = float(c.in.nowMs) / 1000.0f;
    for (int i = 0; i < per; ++i) {
        size_t idx = size_t(mHomePage * per + i);
        if (idx >= all.size()) break;
        StudioScene const& s = *all[idx];
        float const x = 206 + float(i % 3) * (w + 5), y = 58 + float(i / 3) * (h + 12);
        bool const  sel = cfg.scene == s.id;
        std::string const id = "hs" + s.id;
        float const hv = c.hit(id, x - 1, y - 1, w + 2, h + 11), lift = hv * 1.2f;
        if (sel) c.round(x - 2, y - 2 - lift, w + 4, h + 4, 6, ACCENT, ACCENT2, a);
        else if (hv > 0.01f) c.round(x - 1.5f, y - 1.5f - lift, w + 3, h + 3, 5.5f, WHITE, WHITE, 0.5f * hv * a);
        // the living preview: the scene's sky (picture tile when there is one), light sweeping across it, the letter
        // colour pulsing with the music - the selected card plays its chorus look when the song is in one
        auto const* sp = skyInfo(s.sky);
        if (!sp || !c.image(std::string("sky.") + s.sky, x, y - lift, w, h, a))
            c.round(x, y - lift, w, h, 4, sp ? sp->top : 0x2A1F4A, sp ? sp->horizon : 0x6A4FB0, a);
        float const ph = std::fmod(t * 0.35f + float(idx) * 0.37f, 1.6f) - 0.3f; // a soft band of light drifting over
        if (ph > 0 && ph < 1) c.round(x + ph * (w - 10), y - lift + 2, 10, h - 4, 5, WHITE, WHITE, 0.10f * a * std::sin(ph * 3.14159f));
        uint32_t const col = s.fxColor ? uint32_t(s.fxColor) & 0xFFFFFF : (sp ? sp->horizon : ACCENT2);
        float const pulse = c.in.beatLive ? c.in.beat : 0.5f + 0.5f * std::sin(t * 2.0f + float(idx));
        c.disc(x + w - 7, y - lift + 7, 2.4f + 1.2f * pulse, col, (0.6f + 0.4f * pulse) * a);
        if (sel && mMedia.lifted) c.text("CHORUS", x + 3, y - lift + h - 8, 0.45f, WHITE, (0.6f + 0.4f * pulse) * a);
        c.text(c.ellip(s.name, w, 0.52f), x + 1, y + h + 2.5f, 0.52f, WHITE, (sel ? 1.0f : 0.72f + 0.28f * hv) * a);
        if (c.clicked(id)) { applyScene(cfg, s); c.changed = true; }
    }
    c.pager("hp", 42, mHomePage, pages, mHomePage, a);
    float const iv = c.slider("hint", "Intensity", 142, (std::clamp(cfg.intensity, 0.3f, 1.6f) - 0.3f) / 1.3f, a);
    cfg.intensity = 0.3f + 1.3f * iv;
    // lit pills (a toggle's switch leaves no room for the word at this width - seen in game)
    c.option("hsc", 206, 156, 52, 15, "Showcase", cfg.showcase, [&] { cfg.showcase = !cfg.showcase; }, a);
    c.option("hcl", 260, 156, 52, 15, "Chorus", cfg.chorusLooks, [&] { cfg.chorusLooks = !cfg.chorusLooks; }, a);
    c.option("hdm", 314, 156, 52, 15, "Drops", cfg.dropMoment, [&] { cfg.dropMoment = !cfg.dropMoment; }, a);
    c.option("hsv", 206, 175, 78, 14, "Save as my scene", false, [&] { c.actions.push_back({PanelAction::Kind::SaveScene, 0}); }, a);
    c.option("hadv", 288, 175, 78, 14, "Advanced \xE2\x80\xBA", false, [&] { mPage = 4; mFxPage = 0; mPageTime = c.in.nowMs; }, a);
    std::string mood = cfg.autoScene ? "Auto: each song gets a scene that fits it" : "pick a scene: the whole world changes with it";
    if (auto sc = findScene(cfg.scene, mMedia.userScenes ? *mMedia.userScenes : std::vector<StudioScene>{})) mood = sc->mood;
    c.text(c.ellip(mood, 160, 0.5f), 206, 193, 0.5f, ACCENT2, 0.8f * a);
}

void Panel::more(Ctx& c, Config& cfg) {
    float const a = c.pageA;
    // [BF] release audit 2026-12-30: Clock, FPS, Ping, Glass hotbar and Menu sounds were switches from the Java mod
    // that nothing in this port reads - they did nothing. Gone; clock / FPS / ping are Bedrock Forge HUD modules.
    c.toggle(0, "Top bar", cfg.showTopBar, [&] { cfg.showTopBar = !cfg.showTopBar; }, a);
    c.toggle2("m1", 206, 67, 78, "My picture", cfg.skyImage, [&] { cfg.skyImage = !cfg.skyImage; }, a); // [BF] moved here
    c.option("m4", 288, 67, 78, 16, "FPS & quality", false, [&] { mPage = 6; mPageTime = c.in.nowMs; }, a);
    c.option("m0", 206, 88, 78, 15, "Full menu", false, [&] { c.actions.push_back({PanelAction::Kind::OpenFullMenu, 0}); }, a);
    // [BF] your own lyrics for this song: written next to the config, opened in Notepad, picked up when you save
    c.option("m2", 288, 88, 78, 15, "Edit lyrics", false, [&] { c.actions.push_back({PanelAction::Kind::EditLyrics, 0}); }, a);
    // [LyricsForge] video screen page (a window from your PC playing in the world)
    c.option("m5", 206, 108, 160, 15, cfg.screenOn ? "Video screen (on)" : "Video screen", cfg.screenOn,
             [&] { mPage = 7; mPageTime = c.in.nowMs; c.actions.push_back({PanelAction::Kind::ScreenRefresh, 0}); }, a);
    // [BF] player card look (replaces a second "open the full menu" button)
    c.text("Player", 206, 134, 0.62f, WHITE, 0.6f * a);
    static char const* const ps[] = {"Classic", "Glass", "Neon"};
    for (int i = 0; i < 3; ++i)
        c.option("ps" + std::to_string(i), 238 + float(i) * 43, 130, 41, 15, ps[i], cfg.playerStyle == i, [&cfg, i] { cfg.playerStyle = i; }, a);
    c.text("Clock, FPS and ping: Bedrock Forge menu, HUD", 206, 150, 0.5f, ACCENT2, 0.7f * a);
    // LyricsFlow 1.0 "Menu color": twelve dots, the first = the default purple
    c.text("Menu", 206, 164, 0.62f, WHITE, 0.6f * a);
    auto const& mc = menuColors();
    for (size_t i = 0; i < mc.size(); ++i) {
        std::string const id = "mcol" + std::to_string(i);
        float const x = 240 + float(i) * 10.6f, y = 166;
        float const hv = c.hit(id, x - 5, y - 6, 10, 12);
        c.tip(id, "Menu color");
        bool const sel = (uint32_t(cfg.menuColor) & 0xFFFFFF) == mc[i];
        if (sel) c.disc(x, y, 5.0f, WHITE, 0.95f * a);
        c.disc(x, y, 3.6f + 0.6f * hv, mc[i] ? mc[i] : 0x9D7DFFu, a);
        if (c.clicked(id)) { cfg.menuColor = int(mc[i]); c.changed = true; }
    }
    c.option("m3", 288, 179, 78, 15, "Close", false, [&] { c.actions.push_back({PanelAction::Kind::Close, 0}); }, a);
}

// [LyricsForge] Video screen: pick a window (browser, video player, a whole monitor), where it stands, how big, Anime4K.
void Panel::screen(Ctx& c, Config& cfg) {
    float const a = c.pageA;
    c.toggle2("vs", 206, 45, 78, "Screen", cfg.screenOn, [&] {
        cfg.screenOn = !cfg.screenOn;
        if (cfg.screenOn) c.actions.push_back({PanelAction::Kind::ScreenHere, 0}); // switched on: in front of you
    }, a);
    c.toggle2("vsf", 288, 45, 78, "Fade in fights", cfg.screenCombatFade, [&] { cfg.screenCombatFade = !cfg.screenCombatFade; }, a);

    // window picker: < name > (click the name = next), the list is refreshed when the page opens / on Refresh
    c.text("Window", 206, 65, 0.62f, WHITE, 0.55f * a);
    auto const* src = mMedia.screenSources;
    int const   n   = src ? int(src->size()) : 0;
    int         cur = -1;
    for (int i = 0; i < n; ++i)
        if ((*src)[size_t(i)].first == cfg.screenWindow) { cur = i; break; }
    auto pick = [&cfg, src, n](int i) {
        if (n <= 0) return;
        i = ((i % n) + n) % n;
        cfg.screenWindow = (*src)[size_t(i)].first;
    };
    c.option("vs<", 206, 74, 16, 15, "\xE2\x80\xB9", false, [&] { pick(cur < 0 ? n - 1 : cur - 1); }, a);
    std::string const shown = !mMedia.screenSource.empty() ? mMedia.screenSource
                            : cur >= 0                     ? (*src)[size_t(cur)].second
                            : n > 0                        ? std::string("Pick a window \xE2\x80\xBA")
                                                           : std::string("No windows found");
    c.option("vsn", 224, 74, 124, 15, shown, false, [&] { pick(cur + 1); }, a);
    c.option("vs>", 350, 74, 16, 15, "\xE2\x80\xBA", false, [&] { pick(cur + 1); }, a);

    c.text("Place", 206, 95, 0.62f, WHITE, 0.55f * a);
    static char const* const where[] = {"Sky", "Pinned", "Beside"};
    for (int i = 0; i < 3; ++i)
        c.option("vp" + std::to_string(i), 234 + float(i) * 44, 92, 42, 13, where[i], cfg.screenPlace == i, [&cfg, i] { cfg.screenPlace = i; }, a);
    c.option("vh", 206, 109, 78, 14, "Put it here", false, [&] { c.actions.push_back({PanelAction::Kind::ScreenHere, 0}); }, a);
    c.option("vr", 288, 109, 78, 14, "Refresh list", false, [&] { c.actions.push_back({PanelAction::Kind::ScreenRefresh, 0}); }, a);

    cfg.screenSize    = 0.3f + 2.7f * c.slider("vsz", "Size", 131, (std::clamp(cfg.screenSize, 0.3f, 3.0f) - 0.3f) / 2.7f, a);
    cfg.screenOpacity = 0.1f + 0.9f * c.slider("vop", "Opacity", 146, (std::clamp(cfg.screenOpacity, 0.1f, 1.0f) - 0.1f) / 0.9f, a);

    c.text("Anime4K", 206, 165, 0.62f, WHITE, 0.55f * a);
    static char const* const up[] = {"Off", "Sharp", "Max"};
    for (int i = 0; i < 3; ++i)
        c.option("vu" + std::to_string(i), 250 + float(i) * 39, 162, 37, 13, up[i], cfg.screenUpscale == i, [&cfg, i] { cfg.screenUpscale = i; }, a);
    std::string const st = cfg.screenOn ? mMedia.screenStatus : std::string("off");
    c.text(c.ellip(st, 160, 0.55f), 206, 182, 0.55f, ACCENT2, 0.8f * a);
}

} // namespace bf::lyrics
