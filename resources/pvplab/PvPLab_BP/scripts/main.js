// PvP Lab: Hive-style practice in a local world. Bots + drills + a coach that only gives feedback.
// Needs the world experiment "Beta APIs". Local worlds only (Hive and other servers never run this pack).
import { world, system } from "@minecraft/server";
import { spawnSimulatedPlayer } from "@minecraft/server-gametest";
import { GameMode } from "@minecraft/server";
import { cfg } from "./config.js";
import { ARENAS, LOBBY, Y, buildAll } from "./arena.js";
import { giveKit, menuItem } from "./kits.js";
import { installRules, voidCheck } from "./rules.js";
import { Bot } from "./bots.js";
import { Coach } from "./coach.js";
import { openMenu } from "./menu.js";

/** @type {{player:any, bot:Bot|null, coach:Coach|null, arena:any, round:number, wins:number, losses:number, resetAt:number, pausedUntil:number}|null} */
let S = null;
const coaches = new Map();

function coachFor(p) {
    let c = coaches.get(p.id);
    if (!c) { c = new Coach(p); coaches.set(p.id, c); }
    return c;
}

const tp = (e, at, faceAt) => {
    try { e.teleport({ x: at[0] + 0.5, y: at[1], z: at[2] + 0.5 }, faceAt ? { facingLocation: { x: faceAt[0] + 0.5, y: faceAt[1] + 1.5, z: faceAt[2] + 0.5 } } : undefined); } catch { }
};
const heal = (e) => { try { e.getComponent("minecraft:health")?.resetToMaxValue(); } catch { } };

const api = {
    start(p, typeIdx, diffIdx, drill) {
        api.stop(p, false);
        const c = cfg();
        const arena = ARENAS[c.arena] ?? ARENAS[0];
        p.addTag("pvplab");
        tp(p, arena.you, arena.bot); heal(p); giveKit(p, c.kit, true);
        try { p.setSpawnPoint({ dimension: p.dimension, x: arena.you[0] + 0.5, y: arena.you[1], z: arena.you[2] + 0.5 }); } catch { }
        const coach = coachFor(p);
        coach.resetRound(); coach.drill = null;
        const bot = new Bot(p, typeIdx, diffIdx, arena.bot, drill ?? {});
        tp(bot.sim, arena.bot, arena.you);
        S = { player: p, bot, coach, arena, round: 1, wins: 0, losses: 0, resetAt: 0, pausedUntil: system.currentTick + 40 };
        if (drill) coach.startDrill(drill.kind, drill.label, drill.of ?? 20);
        p.sendMessage(`§a[PvP Lab] ${bot.type.name} (${bot.diff.name}) on ${arena.name}. Go in 2 s.`);
        p.onScreenDisplay.setTitle("§e3", { fadeInDuration: 0, stayDuration: 15, fadeOutDuration: 5, subtitle: "§7PvP Lab" });
    },
    stop(p, toLobby) {
        if (S?.bot) S.bot.remove();
        S = null;
        if (toLobby) { tp(p, LOBBY); p.removeTag("pvplab"); p.sendMessage("§7[PvP Lab] Stopped."); }
    },
    rebuild(p) { buildAll(p); },
    kbTest,
};

function newRound(won) {
    if (!S) return;
    S.coach.roundEnd(won);
    if (won) S.wins++; else S.losses++;
    const c = cfg();
    if (S.round >= c.rounds) {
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
    if (att.id === p.id && victim.id === b.id) { S.coach.onHit(true, t, d); S.bot.onTaken(t); }
    else if (att.id === b.id && victim.id === p.id) { S.coach.onHit(false, t, d); S.coach.onTaken(t, att.location); S.bot.onDealt(t); }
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

world.afterEvents.playerSpawn.subscribe((e) => {
    const p = e.player;
    if (e.initialSpawn) {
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
    else if (e.id === "pvplab:build") buildAll(p);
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
    if (t >= S.pausedUntil && botOk) S.bot.tick(t);
    S.coach.tick(t, botOk ? S.bot.sim.location : null);
    voidCheck(botOk ? [S.player, S.bot.sim] : [S.player]);
}, 1);

// ---------- test T1: measure what one hit does (docs/pvp/10) ----------
// Two simulated players: A hits B. Three runs: B does nothing / B jumps on the hit tick / B sprint-jumps at A on the hit tick.
function kbTest(p) {
    const dim = p.dimension;
    const runs = [["no input", false, false], ["jump on the hit", true, false], ["sprint-jump toward A on the hit", true, true]];
    p.sendMessage(`§b[PvP Lab] Knockback test with current rules (${cfg().kbPreset ? `custom ${cfg().kbH}/${cfg().kbV}` : "vanilla"}). Watch the duel pad.`);
    tp(p, [6, Y + 1, 40], [0, Y + 1, 40]);
    let i = 0;
    const next = () => {
        if (i >= runs.length) { p.sendMessage("§b[PvP Lab] Test done. Copy these numbers into docs/pvp/results (T1/T5)."); return; }
        const [label, jump, sprint] = runs[i++];
        const A = spawnSimulatedPlayer({ dimension: dim, x: 0.5, y: Y + 1, z: 37.5 }, "TestA", GameMode.Survival);
        const B = spawnSimulatedPlayer({ dimension: dim, x: 0.5, y: Y + 1, z: sprint ? 42.0 : 40.0 }, "TestB", GameMode.Survival);
        A.addTag("pvplab"); B.addTag("pvplab");
        system.runTimeout(() => {
            try { A.lookAtEntity(B); B.lookAtEntity(A); } catch { }
            if (sprint) { try { B.isSprinting = true; B.moveRelative(0, 1, 1); } catch { } }
            system.runTimeout(() => {
                const z0 = B.location.z, y0 = B.location.y;
                let peak = y0, air = 0, left = false, landed = -1, k = 0;
                A.attackEntity(B);
                if (jump) { try { B.jump(); } catch { } }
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
