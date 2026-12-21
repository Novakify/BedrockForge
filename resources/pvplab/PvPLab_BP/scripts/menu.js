// The PvP Lab menu (compass item or /scriptevent pvplab:menu)
import { ActionFormData, ModalFormData } from "@minecraft/server-ui";
import { cfg, saveCfg } from "./config.js";
import { ARENAS } from "./arena.js";
import { KITS } from "./kits.js";
import { KB_PRESETS } from "./rules.js";
import { BOT_TYPES, DIFFS } from "./bots.js";
import { SKILLS, LADDER } from "./trainer.js";

/** @param {import("@minecraft/server").Player} p  @param {any} api  (functions from main.js) */
export async function openMenu(p, api) {
    const c = cfg();
    const f = new ActionFormData().title("§lPvP Lab").body(
        `§7Arena: §f${ARENAS[c.arena].name}\n§7Kit: §f${KITS[c.kit].name}\n§7Knockback: §f${KB_PRESETS[c.kbPreset]?.name ?? "vanilla"}§7, i-frames §f${c.iframes}§7 ticks, crits §f${c.noCrits ? "off" : "on"}`)
        .button("§lDaily routine§r (12 min)").button("Benchmark: weekly test (8 min)").button("Fight a bot").button("Drills").button("Arena & kit").button("Combat rules (Hive-like)")
        .button("Measure knockback (test)").button("My stats").button("Stop / lobby").button("Rebuild arenas");
    if (api.inRoutine()) f.button("§eSkip this routine step");
    const r = await f.show(p);
    if (r.canceled || r.selection === undefined) return;
    switch (r.selection) {
        case 10: return api.skip(p);
        case 0: return api.routine(p);
        case 1: return api.bench(p);
        case 2: return fightMenu(p, api);
        case 3: return drillMenu(p, api);
        case 4: return arenaMenu(p);
        case 5: return rulesMenu(p);
        case 6: return api.kbTest(p);
        case 7: return statsMenu(p, api);
        case 8: return api.stop(p, true);
        case 9: return api.rebuild(p);
    }
}

async function fightMenu(p, api) {
    const fighters = BOT_TYPES.map((b, i) => ({ b, i })).filter((x) => !x.b.drill);
    const f = new ModalFormData().title("Fight a bot")
        .dropdown("Opponent type", fighters.map((x) => x.b.name), { defaultValueIndex: 0 })
        .dropdown("Difficulty", DIFFS.map((d) => d.name), { defaultValueIndex: 2 });
    const r = await f.show(p);
    if (r.canceled || !r.formValues) return;
    api.start(p, fighters[Number(r.formValues[0])].i, Number(r.formValues[1]), null);
}

async function drillMenu(p, api) {
    const tr = api.levels(p);
    const row = (kind, name, skill) => {
        const lv = LADDER[kind] ? `  §8L${tr.drillLevel(kind)}/${LADDER[kind].length}` : "";
        const sk = skill ? tr.skill(skill) : null;
        const cue = sk && sk.h.length ? `  §8${Math.round(tr.acc(skill) * 100)}%${tr.level(skill) === 0 ? " · no cue" : ""}` : "";
        return name + lv + cue;
    };
    const list = [
        ["jr", "Jump reset: jump on their swing", "jr"],
        ["hs", "Hit select: take theirs, counter NOW", "hs"],
        ["combo", "Combo: 3+ hits on a strafing bag", "combo"],
        ["aim", "Aim: crosshair on the sweet spot", "sweet"],
        ["strafe", "Strafe: make a tracking bot miss", "strafe"],
        ["chase", "Chase: catch a runner", null],
    ];
    const f = new ActionFormData().title("Drills").body("§7Sets of 20. Pass a set with 80%+ to level up the drill. Cues (sounds, markers, prompts) fade out on their own once you're consistent.");
    for (const [k, n, sk] of list) f.button(row(k, n, sk));
    const r = await f.show(p);
    if (r.canceled || r.selection === undefined) return;
    api.drill(p, list[r.selection][0]);
}

async function arenaMenu(p) {
    const c = cfg();
    const f = new ModalFormData().title("Arena & kit")
        .dropdown("Arena", ARENAS.map((a) => a.name), { defaultValueIndex: c.arena })
        .dropdown("Kit (you and the bot get the same)", KITS.map((k) => k.name), { defaultValueIndex: c.kit })
        .slider("Rounds per match", 1, 15, { defaultValue: c.rounds, valueStep: 1 });
    const r = await f.show(p);
    if (r.canceled || !r.formValues) return;
    c.arena = Number(r.formValues[0]); c.kit = Number(r.formValues[1]); c.rounds = Number(r.formValues[2]);
    saveCfg();
    p.sendMessage("§a[PvP Lab] Saved. Start a fight or drill to use it.");
}

async function rulesMenu(p) {
    const c = cfg();
    const f = new ModalFormData().title("Combat rules")
        .slider("Hurt immunity (ticks, vanilla 10)", 4, 14, { defaultValue: c.iframes, valueStep: 1 })
        .toggle("Knockback during immunity (vanilla Bedrock behaviour)", { defaultValue: c.iframeKB })
        .toggle("No critical hits (Hive)", { defaultValue: c.noCrits })
        .slider("Hotbar switch delay (ticks)", 0, 4, { defaultValue: c.switchDelay, valueStep: 1 })
        .dropdown("Knockback", KB_PRESETS.map((k) => k.name), { defaultValueIndex: c.kbPreset })
        .slider("Custom: horizontal push (x100, 45 = Hive-like)", 0, 120, { defaultValue: Math.round(c.kbH * 100), valueStep: 1 })
        .slider("Custom: vertical lift (x100)", 10, 80, { defaultValue: Math.round(c.kbV * 100), valueStep: 1 })
        .slider("Custom: extra push on a sprint hit (x100)", 0, 40, { defaultValue: Math.round(c.kbSprint * 100), valueStep: 1 })
        .slider("Custom: lift when already in the air (x100)", 0, 60, { defaultValue: Math.round(c.kbAir * 100), valueStep: 1 })
        .toggle("Coach text on the action bar (off if you use the Bedrock Forge PvP Coach HUD)", { defaultValue: c.actionbar })
        .toggle("Send to the Bedrock Forge PvP Coach HUD (turn off if PVPLAB| lines show in chat)", { defaultValue: c.bfHud })
        .dropdown("Follow-along cues", ["Off (test yourself)", "Auto: fade out as I get consistent", "Always on"], { defaultValueIndex: c.guide })
        .toggle("Sounds (right/wrong, jump-reset count-in)", { defaultValue: c.sounds });
    const r = await f.show(p);
    if (r.canceled || !r.formValues) return;
    const v = r.formValues;
    c.iframes = Number(v[0]); c.iframeKB = !!v[1]; c.noCrits = !!v[2]; c.switchDelay = Number(v[3]);
    c.kbPreset = Number(v[4]); c.kbH = Number(v[5]) / 100; c.kbV = Number(v[6]) / 100; c.kbSprint = Number(v[7]) / 100; c.kbAir = Number(v[8]) / 100;
    c.actionbar = !!v[9]; c.bfHud = !!v[10]; c.guide = Number(v[11]); c.sounds = !!v[12];
    saveCfg();
    p.sendMessage("§a[PvP Lab] Rules saved.");
}

async function statsMenu(p, api) {
    const tr = api.levels(p);
    const s = tr.c.stats;
    const pct = (a, b) => (b ? Math.round((100 * a) / b) + "%" : "-");
    const drills = Object.entries(s.drills ?? {}).map(([k, d]) => `§7${k}: best §f${d.bestPct}%§7, last §f${d.lastPct}%§7 (${d.runs} runs)`).join("\n") || "§7none yet";
    const body = [
        `§7Fights §f${s.fights}§7, won §f${pct(s.wins, s.fights)}`,
        `§7Hits dealt / taken §f${s.hitsDealt} / ${s.hitsTaken}`,
        `§7First hit §f${pct(s.firstHits, s.exchanges)}§7 of exchanges`,
        `§7Hit selects §f${s.hsGood}/${s.hsTried}`,
        `§7Jump resets clean §f${s.jrClean}/${s.jrTried}`,
        `§7Best combo §f${s.bestCombo}§7, average §f${s.combos ? (s.comboSum / s.combos).toFixed(1) : "-"}`,
        `§7Hits from the outspacing band (2.4–3.0) §f${pct(s.inBand, s.spacedHits)}`,
        `§7Swings §f${s.swings}`,
        "", "§lDrills§r", drills,
        "", "§lSkills (last 20 reps)§r",
        ...Object.entries(SKILLS).map(([k, n]) => { const sk = tr.skill(k); return `§7${n}: §f${sk.h.length ? Math.round(tr.acc(k) * 100) + "%" : "-"}§7  cue ${["off", "faint", "full"][tr.level(k)]}`; }),
        "", "§lLevels§r", Object.keys(LADDER).map((k) => `§7${k} §fL${tr.drillLevel(k)}`).join("§7 · "),
        `§7Benchmark: §f${s.bench?.length ? s.bench[s.bench.length - 1].total + "/100" : "not taken yet"}§7${s.bench?.length > 1 ? ` (first ${s.bench[0].total}, best ${Math.max(...s.bench.map((b) => b.total))})` : ""}`,
        `§7Daily routine streak §f${s.routine?.streak ?? 0}§7 days (${s.routine?.runs ?? 0} runs)`,
    ].join("\n");
    await new ActionFormData().title("My PvP Lab stats").body(body).button("OK").show(p);
}
