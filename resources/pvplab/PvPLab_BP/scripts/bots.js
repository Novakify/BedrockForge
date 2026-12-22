// Practice bots: GameTest simulated players driven by a small "fighter brain".
// A bot is a real player body: it takes vanilla player knockback, and its attack() raycasts from its own eye,
// so it has the same 3-block reach as you. No cheating bots; skill comes from aim lag, aim error, click rate and timing.
import { system, GameMode } from "@minecraft/server";
import { spawnSimulatedPlayer } from "@minecraft/server-gametest";
import { giveKit } from "./kits.js";
import { cfg } from "./config.js";
import { noteJump, setBotReach } from "./rules.js";

export const BOT_TYPES = [
    // fighters (07_OPPONENT_COUNTERPLAY.md)
    { id: "balanced",  name: "Balanced (Hive-bot style)",          cps: [9, 12],  strafe: "mix",   jr: 0.45, hs: 0.30, wtap: true,  stap: true,  retreat: 0 },
    { id: "straight",  name: "High-CPS straightliner",              cps: [13, 16], strafe: "none",  jr: 0.10, hs: 0.0,  wtap: false, stap: false, retreat: 0 },
    { id: "strafer",   name: "Heavy strafer",                       cps: [9, 11],  strafe: "wide",  jr: 0.20, hs: 0.10, wtap: true,  stap: false, retreat: 0 },
    { id: "jumper",    name: "Jump resetter",                       cps: [10, 12], strafe: "short", jr: 0.85, hs: 0.10, wtap: true,  stap: false, retreat: 0 },
    { id: "selector",  name: "Hit selector",                        cps: [10, 12], strafe: "short", jr: 0.40, hs: 1.0,  wtap: true,  stap: true,  retreat: 0 },
    { id: "defensive", name: "Defensive (backs off, re-engages)",   cps: [9, 12],  strafe: "mix",   jr: 0.35, hs: 0.30, wtap: true,  stap: true,  retreat: 8 },
    // drill bots (12_ROADMAP_AND_TRAINING.md)
    { id: "metronome", name: "DRILL Jump reset: metronome swinger", drill: "jr" },
    { id: "firsthit",  name: "DRILL Hit select: always hits first", drill: "hs" },
    { id: "bag",       name: "DRILL Combo: strafing punching bag",  drill: "combo" },
    { id: "runner",    name: "DRILL Chase: runner",                 drill: "chase" },
    { id: "aimbag",    name: "DRILL Aim: jumping strafer",          drill: "aim" },
    { id: "turret",    name: "DRILL Strafe: tracking swinger",      drill: "strafe" },
];

// reach = farthest it hits, eye to your hitbox (the coach's "reach" number). Fernando 2026-12-21: "the bot has way too
// much reach" - it swung from up to 3.3 and landed hits at 3.05 (past vanilla's 3.0). Now it only swings inside its
// reach, and rules.js rejects any bot hit landed farther out.
export const DIFFS = [
    { name: "Easy",   aimLag: 6, aimErr: 0.35, cpsAdd: -3, jrMul: 0.4, react: 6, reactJR: 0.0, reach: 2.5, noStrafe: true },   // like Zeqa's easy bot: low CPS, no strafing
    { name: "Normal", aimLag: 4, aimErr: 0.22, cpsAdd: -1, jrMul: 0.8, react: 4, reactJR: 0.0, reach: 2.7 },
    { name: "Hard",   aimLag: 3, aimErr: 0.14, cpsAdd: 0,  jrMul: 1.0, react: 3, reactJR: 0.15, reach: 2.85 },
    { name: "Elite",  aimLag: 2, aimErr: 0.08, cpsAdd: 1,  jrMul: 1.1, react: 2, reactJR: 0.45, reach: 3.0 },
];

const rnd = (a, b) => a + Math.random() * (b - a);
const irnd = (a, b) => Math.floor(rnd(a, b + 1));

export class Bot {
    /** @param {import("@minecraft/server").Player} player */
    constructor(player, typeIdx, diffIdx, at, opts = {}) {
        this.type = BOT_TYPES[typeIdx] ?? BOT_TYPES[0];
        this.diff = DIFFS[diffIdx] ?? DIFFS[1];
        this.target = player;
        this.start = at;
        this.box = opts.box ?? null;                    // drills: the area you have to be in (away from the walls)
        this.metroPeriod = opts.metroPeriod ?? 12;      // JR drill: ticks between swings
        this.metroJitter = opts.metroJitter ?? 0;       // JR drill: random +- ticks (0 = steady beat)
        this.fast = !!opts.fast;                        // top drill level: quicker strafes / swings
        this.onSwing = opts.onSwing ?? null;            // (hit:boolean) => void, for the strafe drill
        this.swings = 0; this.misses = 0;
        const name = "Bot " + (this.type.drill ? ({ jr: "Metronome", hs: "Opener", combo: "Bag", aim: "Jumper", strafe: "Turret", chase: "Runner" }[this.type.drill] ?? "Drill")
                                                : this.type.name.split(" ")[0].replace(/[^A-Za-z]/g, ""));
        this.sim = spawnSimulatedPlayer({ dimension: player.dimension, x: at[0] + 0.5, y: at[1], z: at[2] + 0.5 }, name, GameMode.Survival);
        setBotReach(this.sim.id, this.diff.reach);
        this.sim.addTag("pvplab"); this.sim.addTag("pvplab_bot");
        giveKit(this.sim, cfg().kit, false);
        this.hist = [];            // target position history (for aim lag)
        this.nextClick = 0;
        this.strafe = 0; this.strafeUntil = 0;
        this.lastDealt = -999; this.lastTaken = -999; this.takenGaps = [];
        this.hsWait = false; this.hsHurtAt = -1;
        this.mode = "fight"; this.modeUntil = 0;
        this.cycle = 0;            // drill cycles (hit-select reps)
        this.dead = false;
    }

    /** ticks until this bot's next planned swing (its rhythm), or -1. Used for the jump-reset count-in. */
    swingDue(t) {
        if (this.dead || this.nextClick < t) return -1;
        const d = this.type.drill;
        if (d === "jr" || d === "strafe" || (!d && !this.hsWait && this.mode === "fight")) return this.nextClick - t;
        return -1;
    }

    get valid() { try { return this.sim.isValid; } catch { return false; } }

    remove() { try { this.sim.disconnect(); } catch { } }

    // --- events from main.js ---
    onDealt(t) { this.lastDealt = t; }
    onTaken(t) {
        if (this.lastTaken > 0 && t - this.lastTaken < 30) { this.takenGaps.push(t - this.lastTaken); if (this.takenGaps.length > 8) this.takenGaps.shift(); }
        this.lastTaken = t;
        if (this.hsWait) { this.hsWait = false; this.hsHurtAt = t; }
        // Elite bots sometimes jump on the hit itself (a perfect jump reset, faster than a human can react)
        if (!this.type.drill && Math.random() < this.diff.reactJR) { try { if (this.sim.isOnGround) { noteJump(this.sim); this.sim.jump(); } } catch { } }
    }

    // where the bot thinks you'll be: your position some ticks ago + aim error (a human-like delay)
    aimPoint() {
        const lag = Math.min(this.hist.length - 1, this.diff.aimLag);
        const p = this.hist[this.hist.length - 1 - Math.max(0, lag)] ?? this.target.location;
        const me = this.sim.location;
        const dy = p.y - me.y;
        // aim at the part of your hitbox closest to its eye (docs 05): feet if you're above, neck/chest if level
        const h = dy > 0.4 ? 0.25 : dy < -0.6 ? 1.6 : 1.3;
        const e = this.diff.aimErr;
        return { x: p.x + rnd(-e, e), y: p.y + h + rnd(-e, e), z: p.z + rnd(-e, e) };
    }

    tick(t) {
        if (!this.valid || this.dead) return;
        const sim = this.sim, tg = this.target;
        if (!tg?.isValid) return;
        this.hist.push(tg.location); if (this.hist.length > 12) this.hist.shift();
        const me = sim.location, you = tg.location;
        const dx = you.x - me.x, dz = you.z - me.z, dist = Math.hypot(dx, dz);
        const inReach = dist - 0.3 <= this.diff.reach;   // same measure as the coach's reach
        const near = this.diff.reach + 0.05;             // centre distance it closes to: just inside its reach
        // LOCKED ON (Fernando 2026-12-21: "it needs to be locked into my character and actively trying to hit me"):
        // it always faces where you are NOW, so its movement goes straight at you. The human aim lag / error is only
        // used on the tick it swings (below), so hits can still miss like a real player's.
        sim.lookAtLocation({ x: you.x, y: you.y + 1.3, z: you.z });

        // KNOCKED BACK: hands off. (Fernando 2026-12-21: "I can't even combo them and pick them up in the air".) It used
        // to keep pressing W at you every tick of the knockback, which ate its own knockback. Now it flies like a
        // player who just got hit: no input until it lands (or 12 ticks), then it comes back at you.
        let knocked = false;
        if (this.lastTaken > 0 && t - this.lastTaken < 12) {
            let air = true;
            try { air = !sim.isOnGround; } catch { }
            knocked = air || t - this.lastTaken < 3;
        }
        if (knocked && (this.type.drill === "combo" || this.type.drill === "aim" || this.type.drill === "chase")) {
            try { sim.isSprinting = false; sim.stopMoving(); } catch { }
            return;   // a combo target just flies; it doesn't swing back mid-air
        }

        const ty = this.type;
        let fwd = 1, side = 0, sprint = true, click = false, jump = false;

        switch (ty.drill) {
            case "jr": {          // stands its ground, swings on a beat when you're in reach
                fwd = dist > near ? 1 : dist < near - 0.7 ? -0.6 : 0; sprint = false;
                if (t >= this.nextClick && inReach) { click = true; this.nextClick = t + this.metroPeriod + (this.metroJitter ? irnd(-this.metroJitter, this.metroJitter) : 0); }
                break;
            }
            case "hs": {          // walks in strafing, ALWAYS takes the first hit, fights ~1.5 s, backs off, repeats
                if (this.mode === "fight" && t > this.modeUntil && this.modeUntil > 0) { this.mode = "reset"; this.modeUntil = t + 16; }
                if (this.mode === "reset") {          // a short step back (0.8 s) so the next exchange starts fresh
                    fwd = -1;
                    if (t > this.modeUntil || dist > 4.5) { this.mode = "approach"; }
                } else if (this.mode === "approach") {   // straight back in to open
                    side = 0;
                    if (inReach) { click = true; this.mode = "fight"; this.modeUntil = t + 30; this.cycle++; this.nextClick = t + irnd(9, 12); }
                } else {          // the short fight after the opener (holds spacing: it pressed into you in game)
                    side = this.strafeStep(t, "short"); fwd = dist > near ? 1 : dist < near - 0.7 ? -0.8 : 0;
                    if (t >= this.nextClick && inReach) { click = true; this.nextClick = t + irnd(9, 12); }
                }
                break;
            }
            case "combo": {       // comes to fighting range and waits there: you open and chain hits while it flies
                // (in game 2026-12-21 it hugged you at 1.5 blocks and swung every ~1.5 s even mid-combo: 13 hits on you
                // in one short set.) Now it only swings once you've left it alone for 2 s - it punishes a dropped
                // combo, never a good one.
                fwd = dist > near ? 1 : dist < near - 0.7 ? -0.5 : 0; side = this.strafeStep(t, "short") * 0.35;
                const comboing = this.lastTaken > 0 && t - this.lastTaken < 40;
                if (!comboing && t >= this.nextClick && inReach) { click = true; this.nextClick = t + irnd(40, 60); }
                break;
            }
            case "chase": {       // runs from you, turns to fight now and then
                if (this.mode !== "turn" && Math.random() < 0.01) { this.mode = "turn"; this.modeUntil = t + 25; }
                if (this.mode === "turn" && t > this.modeUntil) this.mode = "run";
                if (this.mode === "turn") { fwd = 1; if (t >= this.nextClick && inReach) { click = true; this.nextClick = t + irnd(8, 12); } }
                else { fwd = dist < 9 ? -1 : 0; side = this.strafeStep(t, "wide") * 0.7; sprint = true; }
                break;
            }
            case "strafe": {     // holds range and swings on a steady rhythm with human aim lag: strafe so it misses
                fwd = dist > near ? 1 : dist < near - 0.7 ? -0.6 : 0; sprint = false;
                if (t >= this.nextClick && inReach) { click = true; this.nextClick = t + (this.fast ? irnd(7, 9) : irnd(9, 12)); }
                break;
            }
            case "aim": {         // comes at you jumping a lot (track it up and down), swings now and then
                fwd = dist > near ? 1 : dist < near - 0.9 ? -0.5 : 0.3; side = this.strafeStep(t, "short") * 0.6;
                if (sim.isOnGround && Math.random() < 0.12) jump = true;
                if (t >= this.nextClick && inReach) { click = true; this.nextClick = t + irnd(18, 26); }
                break;
            }
            default: {            // fighters
                const hp = this.hp();
                if (ty.retreat && hp > 0 && hp < ty.retreat && this.mode === "fight") { this.mode = "retreat"; this.modeUntil = t + irnd(30, 60); }
                if (this.mode === "retreat") {
                    fwd = -1; side = this.strafeStep(t, "wide");
                    if (t > this.modeUntil) this.mode = "fight";
                    break;
                }
                // small sidesteps only (a heavy strafer a bit more): it stays on you instead of running around
                side = this.diff.noStrafe ? 0 : this.strafeStep(t, ty.strafe === "wide" ? "short" : ty.strafe) * (ty.strafe === "wide" ? 0.8 : 0.45);
                fwd = dist > near - 0.3 ? 1 : dist < 1.8 ? -0.4 : 0.2;   // always pressing; in range it keeps leaning in instead of stopping
                // spacing (docs 05 §4): sprint in, W-tap right after landing a hit, S-tap when too close
                if (ty.wtap && t - this.lastDealt <= 1) { fwd = 0; sprint = false; }
                if (ty.stap && dist < 1.7) fwd = -0.6;
                // hit select: decide at the start of an exchange whether to let you hit first
                if (dist > 4.5) { this.hsWait = Math.random() < ty.hs; this.hsInRange = 0; }
                if (this.hsWait && inReach && ++this.hsInRange > 12) this.hsWait = false;   // waits 0.6 s at most, then attacks
                // ITS COMBO: it just hit you and you're in the air. A good player runs straight under you and swings the tick
                // your 10-tick hurt time ends (earlier clicks do nothing on Bedrock), not at a random click rate.
                let youAir = false;
                try { youAir = !tg.isOnGround; } catch { }
                if (this.lastDealt > 0 && t - this.lastDealt < 16 && youAir) {
                    side = 0; fwd = dist > 1.6 ? 1 : 0;
                    const due = this.lastDealt + 10 + Math.max(0, this.diff.react - 2);
                    if (t >= due && t >= this.nextClick && inReach) { click = true; this.nextClick = t + 2; }
                    break;
                }
                const reacting = this.hsHurtAt > 0 && t - this.hsHurtAt < this.diff.react;
                if (!this.hsWait && !reacting && t >= this.nextClick && inReach) {
                    click = true;
                    const cps = rnd(ty.cps[0], ty.cps[1]) + this.diff.cpsAdd;
                    this.nextClick = t + Math.max(1, Math.round(rnd(0.7, 1.3) * 20 / Math.max(3, cps)));   // uneven human rhythm
                }
                // jump reset on your PREDICTED next hit (~ your last gap after your last hit), not on a reaction
                if (sim.isOnGround && this.lastTaken > 0 && dist < 3.6) {
                    const gap = this.takenGaps.length ? Math.round(this.takenGaps.reduce((a, b) => a + b, 0) / this.takenGaps.length) : 10;
                    if (t === this.lastTaken + gap && Math.random() < ty.jr * this.diff.jrMul) jump = true;
                }
            }
        }

        if (knocked) { fwd = 0; side = 0; jump = false; sprint = false; }   // fighters can still swing while flying, not steer
        // drills: never pin you against the wall (you can't be knocked back there: reps read 0 blocks, 2026-12-21).
        // Near a wall it stops coming and stops swinging until you walk back to the middle.
        const bx = this.box;
        if (bx && ty.drill !== "chase" && (you.x < bx.x0 || you.x > bx.x1 || you.z < bx.z0 || you.z > bx.z1)) {
            fwd = dist < 5 ? -0.6 : 0; side = 0; jump = false; click = false;
            if (t % 20 === 0) { try { tg.onScreenDisplay.setActionBar("§eWalk back to the middle"); } catch { } }
        }
        // don't walk off the platform unless knocked off
        const fx = dist > 0.01 ? dx / dist : 0, fz = dist > 0.01 ? dz / dist : 0;
        if (fwd > 0 && !this.groundAhead(me, fx, fz)) fwd = 0;
        if (fwd < 0 && !this.groundAhead(me, -fx, -fz)) fwd = 0;
        if (side !== 0 && (!this.groundAhead(me, -fz, fx) || !this.groundAhead(me, fz, -fx))) side = 0;   // either side is a drop: no strafing

        try {
            sim.isSprinting = sprint && fwd > 0.5;
            if (Math.abs(fwd) > 0.05 || Math.abs(side) > 0.05) sim.moveRelative(side, fwd, 1); else sim.stopMoving();
            if (jump && sim.isOnGround) { noteJump(sim); sim.jump(); }
            if (click) {
                sim.lookAtLocation(this.aimPoint());   // the swing uses the lagged, slightly-off aim
                const hit = !!sim.attack();
                this.swings++; if (!hit) this.misses++; this.lastSwingT = t;
                if (this.onSwing) this.onSwing(hit);
            }
        } catch { }
    }

    strafeStep(t, style) {
        if (style === "none") return 0;
        if (t >= this.strafeUntil) {
            const s = style === "mix" ? (Math.random() < 0.5 ? "short" : "wide") : style;
            let len = s === "wide" ? irnd(12, 30) : irnd(4, 10);
            if (this.fast) len = Math.max(3, Math.round(len * 0.6));
            this.strafe = Math.random() < 0.15 ? 0 : (this.strafe >= 0 ? -1 : 1) * (Math.random() < 0.8 ? 1 : -1);
            this.strafeUntil = t + len;
        }
        return this.strafe;
    }

    groundAhead(me, mx, mz) {
        const len = Math.hypot(mx, mz);
        if (len < 0.01) return true;
        const x = Math.floor(me.x + (mx / len) * 1.2), z = Math.floor(me.z + (mz / len) * 1.2);
        try {
            for (let dy = 1; dy <= 3; dy++) {
                const b = this.sim.dimension.getBlock({ x, y: Math.floor(me.y) - dy, z });
                if (b && !b.isAir) return true;
            }
        } catch { return true; }
        return false;
    }

    hp() { try { return this.sim.getComponent("minecraft:health")?.currentValue ?? 20; } catch { return 20; } }

    resetTo(at) {
        try {
            this.dead = false;
            this.sim.teleport({ x: at[0] + 0.5, y: at[1], z: at[2] + 0.5 });
            this.sim.getComponent("minecraft:health")?.resetToMaxValue();
            giveKit(this.sim, cfg().kit, false);
            this.mode = this.type.drill === "hs" ? "approach" : "fight"; this.modeUntil = 0;
            this.lastDealt = this.lastTaken = -999; this.takenGaps = []; this.hsWait = false; this.hsHurtAt = -1;
        } catch { }
    }
}
