// PvP Lab settings, saved in the world (dynamic property "pvplab:cfg").
// Every number that isn't known for Hive is marked TEST-ME (docs/pvp/10_OPEN_QUESTIONS_AND_TESTS.md).
import { world } from "@minecraft/server";

export const DEFAULTS = {
    // --- combat rules ("Hive-like" preset) ---
    iframes: 10,          // ticks of hurt-immunity after a damaging hit (vanilla 10)
    iframeKB: false,      // vanilla Bedrock knocks back during i-frames; PocketMine-style servers don't. Hive: TEST-ME
    noCrits: true,        // Hive has no critical hits (docs 02)
    switchDelay: 1,       // ticks after changing hotbar slot before an attack counts. Hive has one ("just like players"), length TEST-ME
    kbPreset: 1,          // rules.js KB_PRESETS: 0 vanilla, 1 Hive-like, 2 combo-friendly, 3 custom (below)
    kbH: 0.90,            // custom: horizontal push (replaces vanilla's)
    kbV: 0.42,            // custom: vertical lift
    kbSprint: 0.12,       // custom: extra horizontal on a sprint hit
    kbAir: 0.36,          // custom: lift when they're already in the air
    cfgVer: 6,
    voidDepth: 14,        // falling this far below the arena floor = void death
    // --- coach ---
    actionbar: false,     // the Bedrock Forge PvP Coach panel shows all of it (both at once repeated everything - 2026-12-21)
    bfHud: true,          // send coach events to the Bedrock Forge "PvP Coach" HUD (hidden chat lines). Off if you see PVPLAB| text in chat
    guide: 1,             // follow-along cues: 0 off, 1 auto (fade out as you get consistent), 2 always on
    sounds: true,         // right/wrong sounds + jump-reset count-in
    // --- session ---
    arena: 0,             // index into ARENAS
    kit: 3,               // index into KITS
    rounds: 5,
};

let cache = null;
export function cfg() {
    if (cache) return cache;
    cache = { ...DEFAULTS };
    try {
        const raw = world.getDynamicProperty("pvplab:cfg");
        if (typeof raw === "string") {
            const saved = JSON.parse(raw);
            // v1 saved "vanilla knockback" by default; Fernando 2026-12-21: "its nothing like hive kb" -> Hive-like
            if (!saved.cfgVer) delete saved.kbPreset;
            if ((saved.cfgVer ?? 0) < 6) { delete saved.kbH; delete saved.kbV; delete saved.kbSprint; delete saved.kbAir; }   // older numbers meant something else (0.45 was half of vanilla on a real player)
            if ((saved.cfgVer ?? 0) < 5) delete saved.actionbar;
            Object.assign(cache, saved, { cfgVer: DEFAULTS.cfgVer });
        }
    } catch { /* first run */ }
    return cache;
}
export function saveCfg() {
    try { world.setDynamicProperty("pvplab:cfg", JSON.stringify(cfg())); } catch { }
}

// Lifetime stats per player (dynamic property on the player)
export function loadStats(player) {
    const base = { sessions: 0, fights: 0, wins: 0, hitsDealt: 0, hitsTaken: 0, swings: 0, firstHits: 0, exchanges: 0,
             hsTried: 0, hsGood: 0, jrClean: 0, jrTried: 0, bestCombo: 0, comboSum: 0, combos: 0, inBand: 0, spacedHits: 0,
             drills: {}, skills: {}, levels: {}, routine: { streak: 0, lastDay: "", runs: 0, last: null } };
    try {
        const raw = player.getDynamicProperty("pvplab:stats");
        if (typeof raw === "string") return Object.assign(base, JSON.parse(raw));
    } catch { }
    return base;
}
export function saveStats(player, s) {
    try { player.setDynamicProperty("pvplab:stats", JSON.stringify(s)); } catch { }
}
