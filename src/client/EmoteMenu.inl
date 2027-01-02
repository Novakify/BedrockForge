// Emote wheel + grid (included inside Menu.cpp's anonymous namespace; also compiled by tests/emotes with a software
// rasteriser). Like the Fortnite emote wheel: eight at a time with pages, sections on top, and a grid that shows
// them all. Every slot is a live figure of you doing the emote.
int     gEmoSec = 0;          // 0 all, 1 favourites, 2.. = the index file's sections
int     gEmoPage = 0;
bool    gEmoGrid = false;
int     gEmoHold = 0;         // the key that opened the wheel while it is still down: letting go picks what you point at
int64_t gEmoOpenMs = 0;
int     gEmoShown = -1;       // the emote dancing in the middle
int64_t gEmoShownMs = 0;

std::vector<int> emoItems() {
    std::vector<int> v;
    auto const& all = emotes::list();
    auto const& sec = emotes::sections();
    for (int i = 0; i < int(all.size()); ++i)
        if (gEmoSec == 0 || (gEmoSec == 1 && emotes::isFavorite(i)) ||
            (gEmoSec >= 2 && gEmoSec - 2 < int(sec.size()) && all[size_t(i)].section == sec[size_t(gEmoSec - 2)])) v.push_back(i);
    return v;
}
int emoPages(size_t n) { return std::max(1, int((n + 7) / 8)); }
void emoSection(int s) {
    int const n = 2 + int(emotes::sections().size());
    gEmoSec = (s % n + n) % n;
    gEmoPage = 0;
    resetScroll();
}
void emoTurn(int d) {
    int const n = emoPages(emoItems().size());
    int const was = gEmoPage;
    gEmoPage = ((gEmoPage + d) % n + n) % n;
    if (gEmoPage != was) uisound::play(6);
}
void emoPick(int i) {         // caller holds gMutex
    uisound::play(1);
    emotes::play(i);
    closeMenu();
}
void emoFavorite(int i) {
    bool const on = !emotes::isFavorite(i);
    emotes::setFavorite(i, on);
    uisound::play(on ? 2 : 3);
    toast(emotes::list()[size_t(i)].name + (on ? " added to Favorites" : " removed from Favorites"));
}

/// white text that reads over any block: a soft dark pill behind it
void emoName(Gfx& g, std::string const& s, float x, float y, float size, float a, float glow) {
    float const w = g.textW(s, size, true) + 22, h = size + 11;
    g.solid(x - w / 2, y - h / 2, w, h, h / 2, rgba(Rgb{8, 6, 16}, 0.62f), a, 5, true);
    g.text(s, x, y, size, rgba(kWhite, 1), a, true, 1, glow);
}

/// a live figure standing at (cx, foot), `tall` design px for a standing player
void emoFigure(Gfx& g, int emote, float cx, float foot, float tall, float yaw, bool fine, float alpha) {
    static std::vector<emotes::Quad> q;
    q.clear();
    double const t = double(nowMs() - gEmoOpenMs) / 1000.0;
    if (alpha <= 0.02f || !emotes::preview(emote, t, yaw, fine, q) || q.empty()) return;
    float mid = 0;
    for (auto const& e : q) mid += e.x;
    mid = mid / float(q.size()) * 0.7f;   // dances wander: mostly keep the dancer in the slot
    static std::vector<float> peak;       // the tallest each emote gets: a stretchy one is drawn smaller, always the same size
    if (peak.size() <= size_t(emote)) {
        size_t const had = peak.size();
        peak.resize(emotes::list().size(), 34.f);
        static std::vector<emotes::Quad> all;
        for (size_t i = had; i < peak.size(); ++i)
            for (int j = 0; j < 24; ++j) {
                all.clear();
                if (!emotes::preview(int(i), double(j) * 0.27, 0, false, all)) { peak.resize(i); i = peak.size(); break; } // still loading
                for (auto const& e : all) peak[i] = std::max(peak[i], -e.y);
            }
    }
    if (size_t(emote) < peak.size()) tall *= 34.f / peak[size_t(emote)];
    float const k = tall / 32.f, grow = 0.45f / std::max(g.px, 0.1f); // tiles overlap a hair so no seams show
    g.solid(cx - 17 * k, foot - 35 * k, 34 * k, 38 * k, 17 * k, rgba(kLilac, 0.42f), alpha, 15 * k, true); // a soft light behind: dark skins stand out
    g.solid(cx - 9.5f * k, foot - 2.2f * k, 19 * k, 4.4f * k, 2.2f * k, rgba(Rgb{0, 0, 0}, 0.55f), alpha, 2.2f * k, true);
    for (auto const& e : q) {
        BfGlyphV1 b{};
        g.place(b, cx + (e.x - mid) * k, foot + e.y * k, 0, 0);
        float const s = g.zs / kH;
        float rl = std::hypot(e.rx, e.ry) * k, ul = std::hypot(e.ux, e.uy) * k;
        if (rl < 0.01f || ul < 0.01f) continue;
        float const rk = k * (rl + grow) / rl * s, uk = k * (ul + grow) / ul * s;
        b.right[0] = e.rx * rk; b.right[1] = e.ry * rk;
        b.up[0] = e.ux * uk; b.up[1] = e.uy * uk;
        b.fill = b.fill2 = e.col;
        b.glowW = 1;
        b.alpha = alpha;
        b.flags |= BF_GLYPH_SOLID;
        g.top.push_back(b);
    }
}
void emoStar(Gfx& g, float cx, float cy, float r, float alpha) { // a small four-point sparkle = favourite
    g.icon("pin", cx, cy, r * 2, rgba(kLilac, 1), alpha);
}

void emoGeo(Gfx const& g, float& cx, float& cy, float& r1, float& r2) {
    cx = g.W / 2;
    cy = g.H / 2 + 2;
    r2 = std::min(std::min(g.W, g.H) * 0.385f, 300.0f);
    r1 = r2 * 0.50f;
}
float emoAngle(int slot) { return -90.0f + 45.0f * float(slot); }
int emoSlotAt(Gfx const& g, float x, float y) {
    float cx, cy, r1, r2;
    emoGeo(g, cx, cy, r1, r2);
    float const dx = x - cx, dy = y - cy, r = std::hypot(dx, dy);
    if (r < r1 * 0.45f || r > r2 + 26) return -1;       // generous: a flick in the direction is enough
    float const an = std::atan2(dy, dx) * 180.0f / 3.14159265f;
    return int(std::floor(std::fmod(an + 90.0f + 22.5f + 720.0f, 360.0f) / 45.0f)) % 8;
}

void emoTop(UiFrame& f, float y, float a) {             // the section pills
    auto& g = f.g;
    std::vector<std::string> names{"ALL", "FAVORITES"};
    for (auto const& s : emotes::sections()) { std::string u = s; for (auto& c : u) c = char(std::toupper(static_cast<unsigned char>(c))); names.push_back(u); }
    float full = -8;
    for (auto const& n : names) full += g.textW(n, 12.5f, true) + 34 + 8;
    float x = (g.W - full) / 2;
    for (int i = 0; i < int(names.size()); ++i) {
        float const w = g.textW(names[size_t(i)], 12.5f, true) + 34;
        bool const on = i == gEmoSec;
        pillGlass(g, x, y, w, 32, 16, on, a, f.over(x, y, w, 32) ? 1.0f : 0.0f);
        g.text(names[size_t(i)], x + w / 2, y + 16, 12.5f, rgba(kWhite, 1), a, true, 1, on ? 0.6f : 0.25f);
        f.hits.push_back({x, y, w, 32, [i](bool) { if (gEmoSec != i) uisound::play(6); emoSection(i); }});
        x += w + 8;
    }
}
void emoBottom(UiFrame& f, float y, float a) {          // all emotes / wheel, stop
    auto& g = f.g;
    std::string const sw = gEmoGrid ? "WHEEL  (Tab)" : "SHOW ALL  (Tab)";
    bool const stop = emotes::playing() >= 0;
    float const w1 = g.textW(sw, 12.5f, true) + 36, w2 = g.textW("STOP", 12.5f, true) + 36;
    float x = (g.W - w1 - (stop ? w2 + 8 : 0)) / 2;
    pillGlass(g, x, y, w1, 32, 16, false, a, f.over(x, y, w1, 32) ? 1.0f : 0.0f);
    g.text(sw, x + w1 / 2, y + 16, 12.5f, rgba(kWhite, 1), a, true, 1, 0.25f);
    f.hits.push_back({x, y, w1, 32, [](bool) { uisound::play(1); gEmoGrid = !gEmoGrid; resetScroll(); }});
    if (!stop) return;
    x += w1 + 8;
    pillGlass(g, x, y, w2, 32, 16, false, a, f.over(x, y, w2, 32) ? 1.0f : 0.0f);
    g.text("STOP", x + w2 / 2, y + 16, 12.5f, rgba(kWhite, 1), a, true, 1, 0.25f);
    f.hits.push_back({x, y, w2, 32, [](bool) { emotes::stop(); closeMenu(); }});
}
char const* emoEmptyText() { return emotes::list().empty() ? "No emotes found (resources/emotes)" : "Right click an emote to put it here"; }

void drawEmoteWheel(UiFrame& f, float t) {
    auto& g = f.g;
    float cx, cy, r1, r2;
    emoGeo(g, cx, cy, r1, r2);
    auto const items = emoItems();
    int const  pages = emoPages(items.size());
    gEmoPage = std::clamp(gEmoPage, 0, pages - 1);
    int const hotSlot = emoSlotAt(g, f.mx, f.my);
    auto itemAt = [&](int slot) { size_t const k = size_t(gEmoPage * 8 + slot); return slot >= 0 && k < items.size() ? items[k] : -1; };
    int const hot = itemAt(hotSlot);
    {   static int last = -1;
        if (hot != last) { if (hot >= 0) uisound::play(0); last = hot; } }
    float const a = std::min(1.0f, t * 2.5f), rm = (r1 + r2) / 2;
    for (int s = 0; s < 8; ++s) {
        int const   e = itemAt(s);
        bool const  on = e >= 0 && s == hotSlot;
        float const grow = (1.0f - t) * 26.0f - (on ? 7.0f : 0.0f);
        float const ar = emoAngle(s) * 3.14159265f / 180.0f;
        g.petal(cx, cy, r1 + std::max(grow, 0.0f), r2 - grow, emoAngle(s), 21.0f, on ? kAccent : e >= 0 ? kWhite : kDark, on ? 0.38f : 0.04f,
                on ? 0.5f : 0.16f, (e >= 0 ? 1.0f : 0.45f) * std::min(1.0f, t * 3));
        if (e < 0) continue;
        float const out = on ? 6.0f : 0.0f;
        float const x = cx + std::cos(ar) * (rm + out), y = cy + std::sin(ar) * (rm + out) - (s == 4 ? 9.0f : 0.0f);
        emoFigure(g, e, x, y + 30, on ? 78.0f : 68.0f, 0, false, a);
        auto const& name = emotes::list()[size_t(e)].name;
        emoName(g, g.ellip(name, 118, 12.5f, true), x, y + 46, 12.5f, a, on ? 0.6f : 0.3f);
        if (emotes::isFavorite(e)) emoStar(g, x + 36, y - 34, 6.5f, a);
        g.text(std::to_string(s + 1), cx + std::cos(ar) * (r2 - 13), cy + std::sin(ar) * (r2 - 13), 10.5f, rgba(kWhite, 0.55f), a, true, 1);
    }
    // the middle: the one you point at, big
    int const show = hot >= 0 ? hot : emotes::playing() >= 0 ? emotes::playing() : -1;
    if (show != gEmoShown) { gEmoShown = show; gEmoShownMs = nowMs(); }
    float const pop = ease(float(nowMs() - gEmoShownMs) / 160.0f);
    g.glass(cx - r1 * 0.90f, cy - r1 * 0.90f, r1 * 1.8f, r1 * 1.8f, r1 * 0.90f, kDark, 0.42f, 14, 9, 0.9f, 0.6f, 0.22f, a);
    if (show >= 0) {
        float const turn = 24.0f * std::sin(float(nowMs() % 100000) * 0.0011f);
        emoFigure(g, show, cx, cy + r1 * 0.44f, r1 * (0.92f + 0.10f * pop), turn, true, a);
        emoName(g, g.ellip(emotes::list()[size_t(show)].name, r1 * 1.3f, 16, true), cx, cy + r1 * 0.62f, 16, a, 0.5f);
    } else {
        g.text(items.empty() ? "EMPTY" : "PICK AN EMOTE", cx, cy - 8, 15, rgba(kWhite, 1), a, true, 1, 0.5f);
        if (items.empty()) g.text(g.ellip(emoEmptyText(), r1 * 1.55f, 10.5f), cx, cy + 14, 10.5f, rgba(kLilac, 0.8f), a, false, 1);
    }
    // pages
    if (pages > 1) {
        float const y = cy + r1 * 0.78f;
        for (int p = 0; p < pages; ++p) {
            float const x = cx + (float(p) - float(pages - 1) / 2) * 15;
            bool const on = p == gEmoPage;
            g.solid(x - (on ? 4.0f : 3.0f), y - (on ? 4.0f : 3.0f), on ? 8.0f : 6.0f, on ? 8.0f : 6.0f, on ? 4.0f : 3.0f, rgba(on ? kAccent : kWhite, on ? 1 : 0.45f), a, 0, true);
        }
        for (int d : {-1, 1}) { // the arrows beside the wheel
            float const x = cx + float(d) * (r2 + 48), w = 44;
            pillGlass(g, x - w / 2, cy - w / 2, w, w, w / 2, false, a, f.over(x - w / 2, cy - w / 2, w, w) ? 1.0f : 0.0f);
            g.text(d < 0 ? "<" : ">", x, cy, 20, rgba(kWhite, 1), a, true, 1, 0.4f);
            f.hits.push_back({x - w / 2, cy - w / 2, w, w, [d](bool) { emoTurn(d); }});
        }
    }
    emoTop(f, std::max(14.0f, cy - r2 - 58), a);
    emoBottom(f, std::min(g.H - 66, cy + r2 + 14), a);
}

void drawEmoteGrid(UiFrame& f, float t) {
    auto& g = f.g;
    auto const items = emoItems();
    float const a = std::min(1.0f, t * 2);
    float const w = std::min(940.0f, g.W - 40), h = std::min(600.0f, g.H - 110), x = (g.W - w) / 2, y = (g.H - h) / 2 - 8;
    g.glass(x, y, w, h, 24, kDark, 0.46f, 14, 9, 1, 0.7f, 0.18f, a);
    emoTop(f, y + 16, a);
    float const top = y + 62, bot = y + h - 16, gap = 12, left = x + 18, inner = w - 36;
    int const   cols = std::clamp(int((inner + gap) / 146.0f), 2, 6);
    float const cw = (inner - gap * float(cols - 1)) / float(cols), ch = 158;
    int const   rows = (int(items.size()) + cols - 1) / cols;
    gScroll = std::clamp(gScroll, 0.0f, std::max(0.0f, float(rows) * (ch + gap) - gap - (bot - top)));
    if (items.empty()) g.text(emoEmptyText(), g.W / 2, y + h / 2, 14, rgba(kLilac, 0.8f), a, false, 1);
    int hot = -1;
    {
        ClipBand band(f, top, bot);
        for (int k = 0; k < int(items.size()); ++k) {
            float const cxp = left + float(k % cols) * (cw + gap), cyp = top + float(k / cols) * (ch + gap) - gScrollAt;
            if (cyp + ch < top || cyp > bot) continue;
            int const  e = items[size_t(k)];
            bool const over = f.over(cxp, cyp, cw, ch) && f.my >= top && f.my < bot, on = emotes::playing() == e;
            if (over) hot = e;
            pillGlass(g, cxp, cyp, cw, ch, 16, on, a, over ? 1.0f : 0.0f);
            if (over && !on) g.glass(cxp, cyp, cw, ch, 16, kAccent, 0.20f, 9, 5, 0.3f, 0.9f, 0.45f, a);
            float const turn = over ? 24.0f * std::sin(float(nowMs() % 100000) * 0.0014f) : 0.0f;
            emoFigure(g, e, cxp + cw / 2, cyp + 120, over ? 98.0f : 88.0f, turn, over, a);
            g.text(g.ellip(emotes::list()[size_t(e)].name, cw - 20, 13, true), cxp + cw / 2, cyp + ch - 17, 13, rgba(kWhite, 1), a, true, 1, over ? 0.6f : 0.3f);
            if (emotes::isFavorite(e)) emoStar(g, cxp + cw - 17, cyp + 17, 7.5f, a);
            f.hits.push_back({cxp, cyp, cw, ch, [e](bool right) { if (right) emoFavorite(e); else emoPick(e); }});
        }
    }
    {   static int last = -1;
        if (hot != last) { if (hot >= 0) uisound::play(0); last = hot; } }
    emoBottom(f, std::min(g.H - 66, y + h + 10), a);
}

void drawEmotes(UiFrame& f, float t) {
    auto& g = f.g;
    if (lookOn("worldblur", true)) g.backdrop(g.W / 2, g.H / 2, 0, 1, 0.9f * t, 0.10f, 1.0f);
    if (gEmoGrid) drawEmoteGrid(f, t);
    else drawEmoteWheel(f, t);
    std::string const hint = !emotes::packOn() ? "Turn on the BF Cosmetics pack (0.2) in Global Resources, or your player won't dance"
                             : gEmoGrid        ? "CLICK TO DANCE  -  RIGHT CLICK = FAVORITE  -  SCROLL FOR MORE"
                                               : "CLICK OR 1-8 TO DANCE  -  RIGHT CLICK = FAVORITE  -  SCROLL = PAGE  -  Q / E = SECTION";
    float const hw = g.textW(hint, 11) + 28;
    g.solid(g.W / 2 - hw / 2, g.H - 29, hw, 24, 12, rgba(Rgb{8, 6, 16}, 0.55f), t, 6, true);
    g.text(hint, g.W / 2, g.H - 17, 11, rgba(emotes::packOn() ? kWhite : Rgb{255, 190, 90}, 0.95f), t, false, 1, 0.3f);
}
int emoHot(UiFrame const& f) {
    int const s = emoSlotAt(f.g, f.mx, f.my);
    auto const v = emoItems();
    size_t const k = size_t(gEmoPage * 8 + s);
    return s >= 0 && k < v.size() ? v[k] : -1;
}
/// a click that hit no button of the wheel
void emoWheelClick(UiFrame const& f, float x, float y, bool fav) {
    int const s = emoSlotAt(f.g, x, y);
    auto const v = emoItems();
    size_t const k = size_t(gEmoPage * 8 + s);
    if (s >= 0 && k < v.size()) { if (fav) emoFavorite(v[k]); else emoPick(v[k]); return; }
    float cx, cy, r1, r2;
    emoGeo(f.g, cx, cy, r1, r2);
    if (std::hypot(x - cx, y - cy) > r2 + 90) closeMenu();
}
/// keys while the emote view is up (Esc is the menu's)
void emoKey(int k) {
    if (k == 0x09) { uisound::play(1); gEmoGrid = !gEmoGrid; gEmoHold = 0; resetScroll(); return; }
    if (k == 'Q' || k == 'E') { uisound::play(6); emoSection(gEmoSec + (k == 'E' ? 1 : -1)); return; }
    if (!gEmoGrid && (k == 0x25 || k == 0x27)) { emoTurn(k == 0x27 ? 1 : -1); return; }
    if (!gEmoGrid && k >= '1' && k <= '8') {
        auto const v = emoItems();
        size_t const i = size_t(gEmoPage * 8 + k - '1');
        if (i < v.size()) emoPick(v[i]);
    }
}
