// PvP Lab: Hive-style practice in a local world. Bots + drills + a coach that only gives feedback.
// Needs the world experiment "Beta APIs". Local worlds only (Hive and other servers never run this pack).
import { world, system } from "@minecraft/server";
import { spawnSimulatedPlayer } from "@minecraft/server-gametest";
import { GameMode } from "@minecraft/server";
import { cfg, saveCfg } from "./config.js";
import { ARENAS, LOBBY, Y, buildAll } from "./arena.js";
import { giveKit, menuItem } from "./kits.js";
import { installRules, voidCheck, KB_PRESETS, noteJump } from "./rules.js";
import { Bot, BOT_TYPES } from "./bots.js";
import { Coach } from "./coach.js";
import { openMenu } from "./menu.js";
import { ROUTINE, BENCH } from "./trainer.js";

/** @type {{player:any, bot:Bot|null, coach:Coach|null, arena:any, round:number, wins:number, losses:number, resetAt:number, pausedUntil:number, rounds:number, diffIdx:number}|null} */
let S = null;
const coaches = new Map();
/** daily routine / benchmark in progress: { steps, i, results: [{kind,label,pct}], bench } */
let R = null;

// which bot + settings each drill uses, at the player's current drill level (trainer.js LADDER)
// do = the one thing to do, shown big when the drill starts and kept on screen the whole set
// (Fernando 2026-12-21: "very hard to tell what I'm supposed to be doing, there's no indicator like 'Jump reset'")
const DRILLS = {
    jr:     { bot: "metronome", label: "Jump reset",           do: "Let it hit you. Press JUMP the instant you get hit", short: "JUMP the moment it hits you" },
    hs:     { bot: "firsthit",  label: "Hit select",           do: "Don't swing first. Let it hit you, then hit back fast", short: "WAIT for its hit, then hit back" },
    combo:  { bot: "bag",       label: "Combo 3+",             do: "Hold W, hit it again as it comes down. 3+ hits in a row", short: "Hold W, re-hit as it lands" },
    aim:    { bot: "aimbag",    label: "Aim: sweet spot",      do: "Hit the GREEN box on the bot, not just anywhere", short: "Hit the GREEN box" },
    strafe: { bot: "turret",    label: "Strafe: make it miss", do: "Don't attack. Strafe A / D so its swings miss you", short: "A / D strafe, make it miss" },
    chase:  { bot: "runner",    label: "Chase",                of: 0, do: "Sprint after it and land hits", short: "Sprint in and hit" },
};

function coachFor(p) {
    let c = coaches.get(p.id);
    if (!c) { c = new Coach(p); coaches.set(p.id, c); }
    return c;
}

// never heal (or teleport) someone who is dead: setting a dead player's health back to full made the server count
// them alive without a respawn, and the client hung on "Respawning..." for good (reproduced 2026-12-21 01:26 after
// a lost round; same hang as the night before after a drill death)
const isDead = (e) => { try { return (e.getComponent("minecraft:health")?.currentValue ?? 1) <= 0; } catch { return false; } };
const tp = (e, at, faceAt) => {
    if (isDead(e)) return;   // (see isDead below) - they respawn and the next reset places them
    try { e.teleport({ x: at[0] + 0.5, y: at[1], z: at[2] + 0.5 }, faceAt ? { facingLocation: { x: faceAt[0] + 0.5, y: faceAt[1] + 1.5, z: faceAt[2] + 0.5 } } : undefined); } catch { }
};
const heal = (e) => { try { if (!isDead(e)) e.getComponent("minecraft:health")?.resetToMaxValue(); } catch { } };

const api = {
    /** start a drill at your level. of = reps per set */
    drill(p, kind, of, fixed) {
        const d = DRILLS[kind]; if (!d) return;
        const coach = coachFor(p);
        const lv = fixed ?? coach.tr.levelParams(kind), level = coach.tr.drillLevel(kind);
        const ti = BOT_TYPES.findIndex((b) => b.id === d.bot);
        api.start(p, ti, lv.diff ?? 1, { kind, label: fixed ? `TEST: ${d.label}` : `${d.label} · L${level}`, do: d.do, short: d.short, of: of ?? d.of ?? 20, metroPeriod: lv.period, metroJitter: lv.jitter, fast: lv.fast });
    },
    routine(p) {
        coachFor(p).bench = false;
        R = { steps: ROUTINE, i: 0, results: [], bench: false };
        p.sendMessage("§b[PvP Lab] §lDaily routine§r§b: aim, jump reset, hit select, combo, strafe, then a 3-round fight. About 12 minutes. Cues fade as you get consistent.");
        routineStep(p);
    },
    /** the benchmark: same fixed test every time, no cues, no sounds, doesn't touch your levels. Do it once a week. */
    bench(p) {
        coachFor(p).bench = true;
        R = { steps: BENCH, i: 0, results: [], bench: true };
        p.sendMessage("§d[PvP Lab] §lBenchmark§r§d: the same test every time, no cues and no sounds, so your score shows what you can really do. About 8 minutes. Do it once a week.");
        routineStep(p);
    },
    start(p, typeIdx, diffIdx, drill, rounds) {
        api.stop(p, false);
        const c = cfg();
        // drills knock you back rep after rep: on the open duel pad that meant falling off every 3-4 hits (seen in game
        // 2026-12-21), so drills always run in the walled MidF box; fights use the arena you picked
        const arena = (drill?.kind ? ARENAS.find((x) => x.id === "midf") : null) ?? ARENAS[c.arena] ?? ARENAS[0];
        p.addTag("pvplab");
        tp(p, arena.you, arena.bot); heal(p); giveKit(p, c.kit, true);
        try { p.setSpawnPoint({ dimension: p.dimension, x: arena.you[0] + 0.5, y: arena.you[1], z: arena.you[2] + 0.5 }); } catch { }
        const coach = coachFor(p);
        coach.resetRound(); coach.drill = null;
        const bot = new Bot(p, typeIdx, diffIdx, arena.bot, { ...(drill ?? {}), box: drill?.kind ? arena.inner : null, onSwing: (hit) => { if (S?.coach) S.coach.tr.onBotSwing(hit); } });
        coach.onSetDone = (kind, pct, levelChanged) => onSetDone(p, kind, pct, levelChanged);
        tp(bot.sim, arena.bot, arena.you);
        S = { player: p, bot, coach, arena, round: 1, wins: 0, losses: 0, resetAt: 0, pausedUntil: system.currentTick + 40, rounds: rounds ?? c.rounds, diffIdx };
        if (drill) coach.startDrill(drill.kind, drill.label, drill.of ?? 20, drill.do, drill.short);
        else coach.send({ e: "drill", kind: "", label: "", rep: 0, ok: 0, of: 0, how: "" });   // clear the last drill's line
        p.sendMessage(`§a[PvP Lab] ${bot.type.name} (${bot.diff.name}) on ${arena.name}. Go in 2 s.`);
        if (drill?.do) {
            // with the BF panel on, its top bar carries the instruction the whole set: one place, not three
            if (!cfg().bfHud) p.sendMessage(`§e>> ${drill.label.toUpperCase()}: §f${drill.do}`);
            p.onScreenDisplay.setTitle(`§e${drill.label.replace(/ · L\d+$/, "").toUpperCase()}`, { fadeInDuration: 0, stayDuration: 50, fadeOutDuration: 10, ...(cfg().bfHud ? {} : { subtitle: `§f${drill.do}` }) });
        } else p.onScreenDisplay.setTitle("§e3", { fadeInDuration: 0, stayDuration: 15, fadeOutDuration: 5, subtitle: "§7PvP Lab" });
    },
    stop(p, toLobby) {
        if (S?.bot) S.bot.remove();
        if (toLobby) { try { coaches.get(p.id)?.send({ e: "drill", kind: "", label: "", rep: 0, ok: 0, of: 0, how: "" }); } catch { } }
        S = null;
        if (toLobby) { R = null; const c = coaches.get(p.id); if (c) c.bench = false; }
        if (toLobby) system.runTimeout(() => ensureMenuItem(p), 2);   // the compass back after Stop (it was missing in game)
        if (toLobby) { tp(p, LOBBY); p.removeTag("pvplab"); p.sendMessage("§7[PvP Lab] Stopped."); }
    },
    rebuild(p) { buildAll(p); },
    /** skip the current routine/benchmark step (counts as 0%) - a step you can't finish used to block the routine */
    skip(p) {
        if (!R) { p.sendMessage("§7[PvP Lab] No routine running."); return; }
        const step = R.steps[R.i];
        if (step) { R.results.push({ kind: step.kind, label: step.label + " (skipped)", pct: 0 }); R.i++; }
        p.sendMessage(`§e[PvP Lab] Skipped: ${step?.label ?? ""}`);
        routineStep(p);
    },
    inRoutine: () => !!R,
    levels: (p) => coachFor(p).tr,
    kbTest,
};

// a drill set finished: next routine step, or the next set (at the new level if it changed)
function onSetDone(p, kind, pct, levelChanged) {
    if (R) {
        const step = R.steps[R.i];
        if (step && step.kind === kind) {
            R.results.push({ kind, label: step.label, pct });
            R.i++;
            system.runTimeout(() => routineStep(p), 40);
        }
        return;
    }
    if (levelChanged) system.runTimeout(() => { if (S?.coach?.drill?.kind === kind) api.drill(p, kind); }, 40);
}

function routineStep(p) {
    if (!R) return;
    const step = R.steps[R.i];
    const coach = coachFor(p);
    if (!step) {
        if (R.bench) coach.tr.benchDone(R.results); else coach.tr.routineDone(R.results);
        R = null; api.stop(p, true); return;
    }
    const n = R.steps.length, what = R.bench ? "Test" : "Step";
    coach.send({ e: "routine", step: R.i + 1, of: n, label: (R.bench ? "TEST: " : "") + step.label });
    p.sendMessage(`§b[PvP Lab] ${what} ${R.i + 1} of ${n}: ${step.label}`);
    if (step.kind === "fight") {
        system.runTimeout(() => { try { p.onScreenDisplay.setTitle("§eFIGHT", { fadeInDuration: 0, stayDuration: 50, fadeOutDuration: 10, subtitle: "§fUse it all: first hit, jump reset, combo, strafe" }); } catch { } }, 45);
        const lv = step.fixed ? step.fixed.diff : Math.min(3, Math.max(0, coach.stats.levels.fight ?? 1));
        api.start(p, BOT_TYPES.findIndex((b) => b.id === "balanced"), lv, null, step.of);
    } else api.drill(p, step.kind, step.of, step.fixed);
}

function newRound(won) {
    if (!S) return;
    S.coach.roundEnd(won);
    if (won) S.wins++; else S.losses++;
    if (S.round >= S.rounds) {
        if (R && R.steps[R.i]?.kind === "fight") {      // routine/benchmark fight over: grade it (routine also adapts the fight level)
            const pct = Math.round(100 * S.wins / Math.max(1, S.wins + S.losses));
            const st = S.coach.stats, cur = st.levels.fight ?? 1;
            if (!R.bench) st.levels.fight = pct >= 66 ? Math.min(3, cur + 1) : pct < 34 ? Math.max(0, cur - 1) : cur;
            R.results.push({ kind: "fight", label: `Fight vs ${S.bot.diff.name}`, pct });
            R.i++;
            const p = S.player;
            system.runTimeout(() => routineStep(p), 60);
            S.resetAt = 0;
            return;
        }
        S.player.sendMessage(`§e[PvP Lab] Match over: §f${S.wins}-${S.losses}§e. Next match starts now (menu > Stop to quit).`);
        S.round = 0; S.wins = 0; S.losses = 0;
    }
    S.round++;
    S.resetAt = system.currentTick + 40;
}

// ---------- events ----------
installRules((att, victim, t) => {
    if (!S) return;
    const p = S.player, b = S.bot?.sim;
    if (!b) return;
    const d = Math.hypot(att.location.x - victim.location.x, att.location.z - victim.location.z);
    if (att.id === p.id && victim.id === b.id) { S.coach.onHit(true, t, d, b); S.bot.onTaken(t); }
    else if (att.id === b.id && victim.id === p.id) { S.coach.onHit(false, t, d, b); S.coach.onTaken(t, att.location); S.bot.onDealt(t); }
});

world.afterEvents.playerSwingStart.subscribe((e) => { if (S && e.player.id === S.player.id && String(e.swingSource) === "Attack") S.coach.onSwing(); });
world.afterEvents.entityHitEntity.subscribe((e) => { if (S && e.damagingEntity.id === S.player.id && S.bot && e.hitEntity.id === S.bot.sim.id) S.coach.onConnect(); });
world.afterEvents.playerButtonInput.subscribe((e) => {
    if (S && e.player.id === S.player.id && e.button === "Jump" && e.newButtonState === "Pressed") S.coach.onJumpPress(system.currentTick);
});

world.afterEvents.entityDie.subscribe((e) => {
    if (!S) return;
    if (S.bot && e.deadEntity.id === S.bot.sim.id) { S.bot.dead = true; newRound(true); }
    else if (e.deadEntity.id === S.player.id) newRound(false);
});

const isBot = (p) => { try { return p.hasTag("pvplab_bot") || (S?.bot && p.id === S.bot.sim.id) || /^Bot [A-Za-z]+(\(\d+\))?$/.test(p.name); } catch { return false; } };

// bots left over from an earlier script load (/reload, a crash): nobody drives them any more - out of the way
system.runTimeout(() => {
    for (const p of world.getPlayers({ tags: ["pvplab_bot"] })) {
        if (S?.bot && p.id === S.bot.sim.id) continue;
        try { p.runCommand("gamemode spectator @s"); p.teleport({ x: 0.5, y: 200, z: 0.5 }); } catch { }
    }
}, 20);

world.afterEvents.playerSpawn.subscribe((e) => {
    const p = e.player;
    if (isBot(p)) return;   // simulated players "join" too: never pull a bot to the lobby (seen in game 2026-12-21)
    if (e.initialSpawn) {
        // first join: the world spawn is high above nothing - put a floor under the lobby and stand on it right away
        // (seen in game 2026-12-21: "fell from a high place" on the very first join, which also emptied the hotbar)
        system.run(() => {
            try { p.dimension.runCommand(`fill -4 ${Y} -4 4 ${Y} 4 minecraft:quartz_block keep`); } catch { }
            try { p.addEffect("slow_falling", 200, { showParticles: false }); } catch { }
            tp(p, LOBBY);
        });
        system.runTimeout(() => {
            if (world.getDynamicProperty("pvplab:built") !== 2) buildAll(p);
            else tp(p, LOBBY);
            ensureMenuItem(p);
            p.sendMessage("§b[PvP Lab] Use the §ePvP Lab§b compass to start. Docs: Bedrock Forge docs/pvp.");
        }, 40);
    } else if (S && p.id === S.player.id) {
        system.runTimeout(() => { if (S) { tp(p, S.arena.you, S.arena.bot); giveKit(p, cfg().kit, true); } }, 1);
    }
});

world.afterEvents.itemUse.subscribe((e) => {
    if (e.itemStack.typeId === "minecraft:compass" && e.itemStack.nameTag === "§ePvP Lab") openMenu(e.source, api);
});

system.afterEvents.scriptEventReceive.subscribe((e) => {
    const p = /** @type {import("@minecraft/server").Player} */ (e.sourceEntity);
    if (!p || p.typeId !== "minecraft:player") return;
    if (e.id === "pvplab:menu") openMenu(p, api);
    else if (e.id === "pvplab:stop") api.stop(p, true);
    else if (e.id === "pvplab:kbtest") kbTest(p);
    else if (e.id === "pvplab:fight") {   // /scriptevent pvplab:fight <bot id> [0-3 difficulty] [rounds]
        const [id, d, r] = (e.message || "balanced").trim().split(/\s+/);
        const ti = BOT_TYPES.findIndex((b) => b.id === id);
        if (ti < 0) p.sendMessage("§c[PvP Lab] bots: " + BOT_TYPES.map((b) => b.id).join(", "));
        else api.start(p, ti, d === undefined ? 1 : +d, null, r === undefined ? undefined : +r);
    }
    else if (e.id === "pvplab:dummy") {   // a bot that stands still N blocks in front of you (hitbox overlay check); again = remove
        for (const d of world.getPlayers({ tags: ["pvplab_dummy"] })) { try { d.disconnect(); } catch { } }
        const n = parseFloat(e.message) || 0;
        if (n > 0) {
            const l = p.location, v = p.getViewDirection(), len = Math.hypot(v.x, v.z) || 1;
            const D = spawnSimulatedPlayer({ dimension: p.dimension, x: l.x + (v.x / len) * n, y: l.y, z: l.z + (v.z / len) * n }, "Bot Dummy", GameMode.Survival);
            D.addTag("pvplab"); D.addTag("pvplab_bot"); D.addTag("pvplab_dummy");
            system.runTimeout(() => { try { D.lookAtEntity(p); } catch { } }, 5);
            // keep the Bedrock Forge coach awake (it draws only while lab events arrive)
            const h = system.runInterval(() => {
                if (!D.isValid) { system.clearRun(h); return; }
                try { coachFor(p).send({ e: "ping" }); } catch { }
            }, 40);
        }
    }
    else if (e.id === "pvplab:kb") {   // /scriptevent pvplab:kb vanilla|hive|combo|<h> <v> [air] [sprint]   (tuning without the menu)
        const c = cfg(), a = (e.message || "").trim().split(/\s+/);
        const named = { vanilla: 0, hive: 1, combo: 2 };
        if (a[0] in named) c.kbPreset = named[a[0]];
        else if (a.length >= 2 && !isNaN(+a[0])) {
            c.kbPreset = 3; c.kbH = +a[0]; c.kbV = +a[1];
            if (a[2] !== undefined) c.kbAir = +a[2];
            if (a[3] !== undefined) c.kbSprint = +a[3];
        }
        saveCfg();
        p.sendMessage(`§b[PvP Lab] Knockback: ${KB_PRESETS[c.kbPreset].name}${c.kbPreset === 3 ? ` h ${c.kbH} v ${c.kbV} air ${c.kbAir} sprint ${c.kbSprint}` : ""}`);
    }
    else if (e.id === "pvplab:build") buildAll(p);
    else if (e.id === "pvplab:routine") api.routine(p);
    else if (e.id === "pvplab:skip") api.skip(p);
    else if (e.id === "pvplab:bench") api.bench(p);
    else if (e.id === "pvplab:drill") api.drill(p, (e.message || "jr").trim());
    else if (e.id === "pvplab:debug") {   // where is the bot, and does teleporting it work? (prints the real error)
        if (!S?.bot) { p.sendMessage("no bot"); return; }
        const b = S.bot.sim, l = b.location, a = S.arena.bot;
        p.sendMessage(`bot at ${l.x.toFixed(1)} ${l.y.toFixed(1)} ${l.z.toFixed(1)} valid=${S.bot.valid} dead=${S.bot.dead} target ${a.join(" ")}`);
        try { b.teleport({ x: a[0] + 0.5, y: a[1], z: a[2] + 0.5 }); p.sendMessage("plain teleport: ok"); } catch (err) { p.sendMessage("plain teleport: " + err); }
        try { b.teleport({ x: a[0] + 0.5, y: a[1], z: a[2] + 0.5 }, { facingLocation: { x: 0.5, y: 122, z: 34.5 } }); p.sendMessage("facing teleport: ok"); } catch (err) { p.sendMessage("facing teleport: " + err); }
        system.runTimeout(() => { const m = b.location; p.sendMessage(`after: ${m.x.toFixed(1)} ${m.y.toFixed(1)} ${m.z.toFixed(1)}`); }, 2);
    }
});

function ensureMenuItem(p) {
    try {
        const inv = p.getComponent("minecraft:inventory")?.container;
        if (!inv) return;
        for (let i = 0; i < inv.size; i++) { const it = inv.getItem(i); if (it?.nameTag === "§ePvP Lab") return; }
        inv.setItem(8, menuItem());
    } catch { }
}

// ---------- main loop (20 per second) ----------
system.runInterval(() => {
    if (!S) return;
    const t = system.currentTick;
    if (!S.player.isValid) { api.stop(S.player, false); return; }
    if (S.resetAt && t >= S.resetAt && isDead(S.player)) S.resetAt = t + 5;   // wait for the respawn
    if (S.resetAt && t >= S.resetAt) {
        S.resetAt = 0;
        const bot = S.bot;
        if (bot) {
            if (bot.dead) { try { bot.sim.respawn(); } catch { } }
            system.runTimeout(() => { if (S?.bot) { S.bot.resetTo(S.arena.bot); tp(S.bot.sim, S.arena.bot, S.arena.you); } }, 2);
        }
        tp(S.player, S.arena.you, S.arena.bot); heal(S.player); giveKit(S.player, cfg().kit, true);
        S.pausedUntil = t + 30;
        S.player.onScreenDisplay.setTitle(`§eRound ${S.round}`, { fadeInDuration: 0, stayDuration: 20, fadeOutDuration: 5, subtitle: `§7${S.wins} - ${S.losses}` });
    }
    const botOk = S.bot && S.bot.valid && !S.bot.dead;
    // in the start pause, keep the bot on its spot: a brand-new simulated player ignores its first teleports and
    // drops from the world spawn instead (seen in game 2026-12-21: bot falling at -5 110 7, "Range 30")
    if (botOk && t < S.pausedUntil && t % 4 === 0) {
        const l = S.bot.sim.location, a = S.arena.bot;
        if (Math.abs(l.x - a[0] - 0.5) > 0.6 || Math.abs(l.z - a[2] - 0.5) > 0.6 || Math.abs(l.y - a[1]) > 1.5) tp(S.bot.sim, a, S.arena.you);
    }
    if (t >= S.pausedUntil && botOk) S.bot.tick(t);
    // drills never kill you: the knockback still happens, the reps go on (a drill bot slew the AFK player and every
    // death restarted the set with "Round lost" spam - seen in game 2026-12-21)
    if (S.coach.drill && t % 5 === 0) { heal(S.player); if (botOk) heal(S.bot.sim); }   // drill bots stay up too (you kept killing them)
    S.coach.tick(t, botOk ? S.bot.sim : null, botOk ? S.bot : null);
    voidCheck(botOk ? [S.player, S.bot.sim] : [S.player]);
}, 1);

// ---------- combo test: A chases B and hits it every 10 ticks (the moment hurt time ends), 5 hits ----------
// Prints B's height above the floor at each hit and how far it travelled: a combo should keep it up, not launch it.
function comboTest(p, done) {
    const dim = p.dimension;
    const A = spawnSimulatedPlayer({ dimension: dim, x: 0.5, y: Y + 1, z: 37.5 }, "TestA", GameMode.Survival);
    const B = spawnSimulatedPlayer({ dimension: dim, x: 0.5, y: Y + 1, z: 40.0 }, "TestB", GameMode.Survival);
    for (const e of [A, B]) { e.addTag("pvplab"); e.addTag("pvplab_bot"); }
    system.runTimeout(() => {
        const z0 = B.location.z, hs = [];
        let k = 0, hits = 0, peak = 0;
        const h = system.runInterval(() => {
            k++;
            const l = B.location;
            peak = Math.max(peak, l.y - (Y + 1));
            // A keeps up like a player running in: 2.3 blocks behind B, on the floor, facing it
            try { A.teleport({ x: l.x, y: Y + 1, z: l.z - 2.3 }); A.lookAtEntity(B); } catch { }
            if (k % 10 === 1 && hits < 5) { hs.push((l.y - (Y + 1)).toFixed(2)); hits++; try { A.attackEntity(B); } catch { } }
            if (k >= 70) {
                system.clearRun(h);
                p.sendMessage(`§fcombo x5 (a hit every 10 ticks): §eheight at each hit ${hs.join(" / ")}§f, peak +${peak.toFixed(2)}, travelled ${(l.z - z0).toFixed(2)} blocks`);
                A.disconnect(); B.disconnect();
                system.runTimeout(done, 10);
            }
        }, 1);
    }, 20);
}

// ---------- the one that counts: a bot hits YOU ----------
// Bot-on-bot numbers were not what a real client felt (2.03 vs ~0.9 blocks, 2026-12-21), so kbtest ends with a real hit.
function youTest(p, done) {
    p.addTag("pvplab"); heal(p);
    tp(p, [0, Y + 1, 40], [0, Y + 1, 37]);
    p.sendMessage("§e[PvP Lab] Last part: a bot hits YOU 3 times. Hands off the keys.");
    const A = spawnSimulatedPlayer({ dimension: p.dimension, x: 0.5, y: Y + 1, z: 37.9 }, "TestA", GameMode.Survival);
    A.addTag("pvplab"); A.addTag("pvplab_bot");
    const res = [];
    const finish = () => {
        try { A.disconnect(); } catch { }
        if (!p.isValid) return;
        p.removeTag("pvplab");
        p.sendMessage(`§fa bot hits you: §epushed ${res.join(" / ")} blocks`);
        done();
    };
    const one = () => {
        if (!p.isValid || res.length >= 3) return finish();
        tp(p, [0, Y + 1, 40], [0, Y + 1, 37]);
        system.runTimeout(() => {
            if (!p.isValid) return finish();
            const z0 = p.location.z, y0 = p.location.y; let peak = y0, k = 0;
            try { A.lookAtEntity(p); A.attackEntity(p); } catch { }
            const h = system.runInterval(() => {
                if (!p.isValid) { system.clearRun(h); return finish(); }
                peak = Math.max(peak, p.location.y);
                if (++k < 30) return;
                system.clearRun(h);
                res.push(`${(p.location.z - z0).toFixed(2)} (+${(peak - y0).toFixed(2)})`);
                one();
            }, 1);
        }, 30);
    };
    system.runTimeout(one, 30);
}

// ---------- test T1: measure what one hit does (docs/pvp/10) ----------
// Two simulated players: A hits B. Three runs: B does nothing / B jumps on the hit tick / B sprint-jumps at A on the hit tick.
function kbTest(p) {
    const dim = p.dimension;
    const runs = [["no input", false, false], ["jump on the hit", true, false], ["sprint-jump toward A on the hit", true, true]];
    p.sendMessage(`§b[PvP Lab] Knockback test with current rules (${KB_PRESETS[cfg().kbPreset]?.name ?? "vanilla"}). Watch the duel pad.`);
    tp(p, [6, Y + 1, 40], [0, Y + 1, 40]);
    let i = 0;
    const next = () => {
        if (i >= runs.length) { comboTest(p, () => youTest(p, () => p.sendMessage("§b[PvP Lab] Test done. Copy these numbers into docs/pvp/results (T1/T5)."))); return; }
        const [label, jump, sprint] = runs[i++];
        const A = spawnSimulatedPlayer({ dimension: dim, x: 0.5, y: Y + 1, z: 37.5 }, "TestA", GameMode.Survival);
        const B = spawnSimulatedPlayer({ dimension: dim, x: 0.5, y: Y + 1, z: sprint ? 42.0 : 40.0 }, "TestB", GameMode.Survival);
        A.addTag("pvplab"); B.addTag("pvplab"); A.addTag("pvplab_bot"); B.addTag("pvplab_bot");   // the first-join handler must leave them be
        system.runTimeout(() => {
            try { A.lookAtEntity(B); B.lookAtEntity(A); } catch { }
            if (sprint) { try { B.isSprinting = true; B.moveRelative(0, 1, 1); } catch { } }
            system.runTimeout(() => {
                const z0 = B.location.z, y0 = B.location.y;
                let peak = y0, air = 0, left = false, landed = -1, k = 0;
                A.attackEntity(B);
                if (jump) { try { noteJump(B); B.jump(); } catch { } }
                const h = system.runInterval(() => {
                    k++;
                    const l = B.location;
                    if (l.y > peak) peak = l.y;
                    if (!B.isOnGround) { left = true; air++; } else if (left && landed < 0) landed = k;
                    if (k >= 24) {
                        system.clearRun(h);
                        try { B.stopMoving(); } catch { }
                        const travel = l.z - z0;
                        p.sendMessage(`§f${label}: §epushed ${travel.toFixed(2)} blocks§f, peak +${(peak - y0).toFixed(2)}, airborne ${air} ticks`);
                        A.disconnect(); B.disconnect();
                        system.runTimeout(next, 10);
                    }
                }, 1);
            }, sprint ? 6 : 2);
        }, 20);
    };
    next();
}
