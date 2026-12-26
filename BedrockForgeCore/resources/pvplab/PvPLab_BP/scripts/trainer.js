// The trainer: follow-along cues that build muscle memory, then FADE OUT as you get consistent, so the skill ends up
// in your hands and not on the screen (the "guidance hypothesis": cues you lean on forever stop you learning).
//
//   guide level 2 = full cues (count-in clicks, aim marker, NOW/BACK/STRAFE prompts)
//   guide level 1 = faint cues (first click only, sparse marker, prompts only after a miss)
//   guide level 0 = no cues: you do it yourself; the coach still grades you
// Each skill fades on its own: 80%+ over your last 20 reps turns its cue off, under 60% brings it back.
// Plus: sounds for right/wrong (faster feedback than reading), drill levels that climb when you pass, and a
// daily routine that runs the whole set in order.
//
// Everything here exists only in the PvP Lab practice world, against practice bots. Nothing plays for you.
import { cfg, saveStats } from "./config.js";

const WINDOW = 20, FADE_AT = 0.8, BACK_AT = 0.6;

export const SKILLS = {
    jr:     "Jump reset",
    hs:     "Hit select",
    aim:    "Aim (crosshair on them)",
    sweet:  "Sweet spot (right part of the hitbox)",
    space:  "Spacing (hit from 2.4-3.0)",
    strafe: "Strafe (make them miss)",
    combo:  "Combo (3+ hits)",
};

// drill ladder: pass a set (80%+) to level up, fail badly (<40%) to drop a level. Level changes the drill itself.
export const LADDER = {
    jr:     [{ period: 14, jitter: 0, diff: 0 }, { period: 12, jitter: 0, diff: 1 }, { period: 12, jitter: 2, diff: 1 }, { period: 11, jitter: 3, diff: 2 }, { period: 10, jitter: 4, diff: 3 }],
    hs:     [{ diff: 0 }, { diff: 1 }, { diff: 2 }, { diff: 3 }, { diff: 3, fast: true }],
    combo:  [{ diff: 0 }, { diff: 1 }, { diff: 2 }, { diff: 3 }, { diff: 3, fast: true }],
    aim:    [{ diff: 0 }, { diff: 1 }, { diff: 2 }, { diff: 3 }, { diff: 3, fast: true }],
    strafe: [{ diff: 0 }, { diff: 1 }, { diff: 2 }, { diff: 3 }, { diff: 3, fast: true }],
};

// the daily routine: short focused sets in a fixed order, then a real fight to use it all
export const ROUTINE = [
    { kind: "aim",    label: "Warm-up: aim",        of: 10 },
    { kind: "jr",     label: "Jump reset",          of: 20 },
    { kind: "hs",     label: "Hit select",          of: 15 },
    { kind: "combo",  label: "Combo 3+",            of: 15 },
    { kind: "strafe", label: "Strafe: make it miss", of: 20 },
    { kind: "fight",  label: "Fight: use it all",   of: 3 },
];

// the benchmark: FIXED settings (never your ladder level), no cues, no sounds, so scores compare week to week
export const BENCH = [
    { kind: "aim",    label: "Aim + sweet spot",  of: 10, fixed: { diff: 1 } },
    { kind: "jr",     label: "Jump reset",        of: 15, fixed: { diff: 1, period: 12, jitter: 2 } },
    { kind: "hs",     label: "Hit select",        of: 10, fixed: { diff: 1 } },
    { kind: "combo",  label: "Combo 3+",          of: 10, fixed: { diff: 1 } },
    { kind: "strafe", label: "Strafe",            of: 15, fixed: { diff: 1 } },
    { kind: "fight",  label: "Fight (Normal bot)", of: 3,  fixed: { diff: 1 } },
];

const today = () => { try { return new Date().toISOString().slice(0, 10); } catch { return "day"; } };

export class Trainer {
    /** @param {any} coach */
    constructor(coach) {
        this.c = coach; this.p = coach.p;
        const s = coach.stats;
        s.skills ??= {}; s.levels ??= {}; s.routine ??= { streak: 0, lastDay: "", runs: 0, last: null };
        this.lastCountIn = -1;
        this.aimT = 0; this.aimOn = 0; this.aimRepT = 0; this.aimRepOn = 0; this.aimRepSweet = 0; this.lastMarker = 0;
        this.lastAim = null;     // latest crosshair read: { on, sweet, zone, frac }
        this.lastZoneNote = -999;
        this.lastLat = []; this.lastStrafeCue = -999;
        this.missCue = {};   // skill -> missed last rep (level-1 cues show only after a miss)
    }

    // ---------- fading guidance ----------
    skill(k) { return (this.c.stats.skills[k] ??= { h: "", lvl: 2 }); }
    level(k) {
        if (this.c.bench) return 0;     // benchmark: no help at all
        const g = cfg().guide;
        if (g === 0) return 0;
        if (g === 2) return 2;
        return this.skill(k).lvl;
    }
    acc(k) { const h = this.skill(k).h; return h.length ? [...h].filter((x) => x === "1").length / h.length : 0; }
    record(k, ok) {
        const s = this.skill(k);
        s.h = (s.h + (ok ? "1" : "0")).slice(-WINDOW);
        this.missCue[k] = !ok;
        const a = this.acc(k), was = s.lvl;
        if (s.h.length >= 10) {
            if (a >= FADE_AT && s.h.length >= WINDOW) s.lvl = Math.max(0, s.lvl - 1);
            else if (a < BACK_AT) s.lvl = 2;
            else if (s.lvl === 0 && a < FADE_AT - 0.1) s.lvl = 1;
        }
        if (s.lvl < was) { s.h = s.h.slice(-10);   // earn the next fade with fresh reps
            this.c.say(s.lvl === 0 ? `${SKILLS[k]}: ${Math.round(a * 100)}%. Cue OFF, do it from feel now` : `${SKILLS[k]}: ${Math.round(a * 100)}%. Cue fading`, "good");
            this.sound("good", 1.5);
        } else if (s.lvl > was) this.c.say(`${SKILLS[k]} slipped to ${Math.round(a * 100)}%. Cue back on for a bit`, "info");
        if (s.lvl !== was || s.h.length % 5 === 0) this.c.send({ e: "guide", k, lvl: this.level(k), acc: Math.round(a * 100), n: s.h.length });
        this.sound(ok ? "ok" : "miss");
    }

    // ---------- sound feedback (to you only) ----------
    sound(kind, pitch = 1) {
        if (!cfg().sounds || this.c.bench) return;
        const ids = { ok: ["random.orb", 1.4, 0.35], miss: ["note.bass", 0.7, 0.5], good: ["random.levelup", pitch, 0.4],
                      tick: ["note.hat", 1.6, 0.6], sweet: ["note.bell", 1.8, 0.45], tock: ["note.snare", 1.2, 0.8], now: ["note.pling", 1.6, 0.7], combo: ["note.pling", pitch, 0.5] };
        const [id, pi, vol] = ids[kind] ?? ids.ok;
        try { this.p.playSound(id, { pitch: kind === "good" || kind === "combo" ? pitch : pi, volume: vol }); } catch { }
    }

    // ---------- events from the coach ----------
    onYouHit(reach, combo) {
        this.record("space", reach >= 2.4 && reach <= 3.05);
        if (combo >= 2) this.sound("combo", Math.min(2, 0.8 + 0.15 * combo));
        const lvl = this.level("space");
        if (reach < 2.0 && (lvl === 2 || (lvl === 1 && this.missCue.space))) this.c.send({ e: "cue", k: "back", lvl });
        else if (lvl >= 1 && reach >= 2.0) this.c.send({ e: "cue", k: "wtap", lvl });   // ease off W so you stay at the edge of reach
    }
    onTheyOpened() {        // their opener landed: a hit select = counter right now
        const lvl = this.level("hs");
        if (lvl === 2 || (lvl === 1 && this.missCue.hs)) { this.c.send({ e: "cue", k: "now", lvl }); this.sound("now"); }
    }
    onBotSwing(hit) { if (this.c.drill?.kind === "strafe") { this.record("strafe", !hit); this.c.drillRep(!hit); } }

    // ---------- every tick ----------
    /** @param {number} t @param {any} sim @param {any} bot  (Bot from bots.js) */
    tick(t, sim, bot) {
        if (!sim) return;
        const me = this.p.location, them = sim.location;
        const dist = Math.hypot(me.x - them.x, me.z - them.z);

        // JR count-in: their next swing is planned (bots swing on a rhythm, like players do); you hear the beat and
        // jump ON it. Level 2: tick-tick-TOCK. Level 1: only the first tick. Level 0: silence.
        const due = bot?.swingDue?.(t) ?? -1;
        if (due >= 0 && dist < 3.6) {
            const lvl = this.level("jr");
            if (due === 6 && lvl >= 1) { this.sound("tick"); this.c.send({ e: "beat", due, lvl }); }
            if (due === 3 && lvl === 2) this.sound("tick");
        }
        if (bot && bot.lastSwingT === t && dist < 3.6 && this.level("jr") === 2 && (bot.type.drill === "jr" || !bot.type.drill)) this.sound("tock");   // the beat itself: jump NOW

        // aim: is your crosshair on their hitbox right now? (ray from your eye vs their box)
        if (dist < 4.5) {
            const aim = this.aimInfo(sim);
            const close = dist < 1.6;   // right up close the sparks fill the screen (seen in game): no outline there
            this.lastAim = aim;
            const on = aim.on;
            this.aimT++; if (on) this.aimOn++;
            this.aimRepT++; if (on) this.aimRepOn++; if (aim.sweet) this.aimRepSweet++;
            if (this.aimRepT >= 40) {           // one aim rep = 2 seconds of tracking in range
                const pct = this.aimRepOn / this.aimRepT, sw = this.aimRepSweet / this.aimRepT;
                this.record("aim", pct >= 0.6);
                this.record("sweet", sw >= 0.4);
                if (this.c.drill?.kind === "aim") this.c.drillRep(pct >= 0.6 && sw >= 0.4, Math.round(sw * 100));
                this.c.send({ e: "aim", pct: Math.round(pct * 100), sweet: Math.round(sw * 100), zone: aim.zone });
                this.aimRepT = 0; this.aimRepOn = 0; this.aimRepSweet = 0;
            }
            const lvl = Math.max(this.level("aim"), this.level("sweet"));
            // the sweet-spot box, outlined on the side facing you; it moves with the situation. Tiny sparks that live
            // ~0.2 s, redrawn every 2 ticks: a crisp outline that follows them (villager_happy lived 1 s+ and piled into
            // a green cloud that hid the opponent - seen in game 2026-12-21)
            // with Bedrock Forge connected its overlay draws the hitbox + sweet spot on screen: no sparks on top of it
            // (both at once cluttered the bot - seen 2026-12-21)
            const every = cfg().bfHud ? 0 : lvl === 2 ? 2 : lvl === 1 ? 6 : 0;
            if (every && !close && t - this.lastMarker >= every) {
                this.lastMarker = t;
                for (const pt of (lvl === 2 ? this.outline(sim) : [aim.spot])) { try { sim.dimension.spawnParticle("minecraft:electric_spark_particle", pt); } catch { } }
            }
        }

        // strafe: are you moving sideways relative to them while in range? Straight lines are easy to aim at.
        if (dist < 3.8) {
            const prev = this.lastLat.length ? this.lastLat[this.lastLat.length - 1] : null;
            this.lastLat.push({ x: me.x, z: me.z }); if (this.lastLat.length > 20) this.lastLat.shift();
            if (prev && this.lastLat.length >= 20) {
                const a = this.lastLat[0];
                const ux = (them.x - me.x) / (dist || 1), uz = (them.z - me.z) / (dist || 1);
                const lat = Math.abs((me.x - a.x) * -uz + (me.z - a.z) * ux);   // sideways movement over the last second
                const lvl = this.level("strafe");
                if (lat < 0.4 && t - this.lastStrafeCue > 40 && (lvl === 2 || (lvl === 1 && this.missCue.strafe))) {
                    this.lastStrafeCue = t; this.c.send({ e: "cue", k: "strafe", lvl });
                }
            }
        }
    }

    // Their real hitbox (the game's own collision box: 0.6 wide x 1.8 tall standing, shorter when sneaking) and the
    // SWEET SPOT inside it, which depends on who is in the air:
    //   level ground        -> neck / head   (top 28% of the box)
    //   THEY are in the air -> legs / feet   (bottom 35%: their feet come down toward your eye line)
    //   YOU are in the air  -> head          (top 20%: from above, the head is the closest part)
    // That's the closest part of their box to your eye, which is where you have the most reach (docs/pvp/05).
    box(sim) {
        try {
            const bb = sim.getAABB();
            if (bb?.extent?.y > 0.2) return { x0: bb.center.x - bb.extent.x, x1: bb.center.x + bb.extent.x, y0: bb.center.y - bb.extent.y, y1: bb.center.y + bb.extent.y, z0: bb.center.z - bb.extent.z, z1: bb.center.z + bb.extent.z };
        } catch { }
        const l = sim.location; let h = 1.8;
        try { if (sim.isSneaking) h = 1.5; } catch { }
        return { x0: l.x - 0.3, x1: l.x + 0.3, y0: l.y, y1: l.y + h, z0: l.z - 0.3, z1: l.z + 0.3 };
    }
    zone(sim) {
        let youAir = false, themAir = false, dy = 0;
        try { youAir = !this.p.isOnGround; themAir = !sim.isOnGround; dy = sim.location.y - this.p.location.y; } catch { }
        if ((themAir && !youAir) || dy >= 0.5) return { zone: "legs", lo: 0.0, hi: 0.35 };
        if ((youAir && !themAir) || dy <= -0.5) return { zone: "head", lo: 0.8, hi: 1.0 };
        return { zone: "neck", lo: 0.72, hi: 1.0 };
    }
    aimInfo(sim) {
        const b = this.box(sim), z = this.zone(sim), H = b.y1 - b.y0;
        const spot = { x: (b.x0 + b.x1) / 2, y: b.y0 + H * (z.lo + z.hi) / 2, z: (b.z0 + b.z1) / 2 };
        const res = { on: false, sweet: false, zone: z.zone, frac: -1, spot };
        try {
            const o = this.p.getHeadLocation(), d = this.p.getViewDirection();
            const oo = [o.x, o.y, o.z], dd = [d.x, d.y, d.z], mn = [b.x0, b.y0, b.z0], mx = [b.x1, b.y1, b.z1];
            let t0 = 0, t1 = 6;
            for (let i = 0; i < 3; i++) {
                if (Math.abs(dd[i]) < 1e-6) { if (oo[i] < mn[i] || oo[i] > mx[i]) return res; continue; }
                let a = (mn[i] - oo[i]) / dd[i], c = (mx[i] - oo[i]) / dd[i];
                if (a > c) [a, c] = [c, a];
                t0 = Math.max(t0, a); t1 = Math.min(t1, c);
                if (t0 > t1) return res;
            }
            res.on = true;
            res.frac = (o.y + d.y * t0 - b.y0) / H;          // where on their body your crosshair enters (0 feet .. 1 top of head)
            res.sweet = res.frac >= z.lo - 0.02 && res.frac <= z.hi + 0.02;
        } catch { }
        return res;
    }
    onTarget(sim) { return this.aimInfo(sim).on; }

    // corners + edge midpoints of the sweet-spot zone, on the face of their box that points at you
    outline(sim) {
        const b = this.box(sim), z = this.zone(sim), H = b.y1 - b.y0, me = this.p.location;
        const cx = (b.x0 + b.x1) / 2, cz = (b.z0 + b.z1) / 2;
        let ux = me.x - cx, uz = me.z - cz; const n = Math.hypot(ux, uz) || 1; ux /= n; uz /= n;
        const half = (b.x1 - b.x0) / 2, fx = cx + ux * half, fz = cz + uz * half;   // front face centre
        const sx = -uz * half, sz = ux * half;                                       // sideways along that face
        const ylo = b.y0 + H * z.lo, yhi = b.y0 + H * z.hi, ym = (ylo + yhi) / 2;
        const pts = [];
        for (const [k, y] of [[-1, ylo], [1, ylo], [-1, yhi], [1, yhi], [0, ym]]) pts.push({ x: fx + sx * k, y, z: fz + sz * k });
        return pts;
    }

    // you landed a hit: was it on the sweet spot for that situation?
    hitZone(t) {
        const a = this.lastAim;
        if (!a || !a.on) return;
        this.record("sweet", a.sweet);
        if (a.sweet) this.sound("sweet");   // its own bright ping: your hands learn "that spot = that sound"
        const part = a.frac < 0.35 ? "legs" : a.frac < 0.72 ? "body" : a.frac < 0.85 ? "neck" : "head";
        if (!a.sweet && t - this.lastZoneNote > 60) {
            this.lastZoneNote = t;
            const want = { legs: "their legs/feet (they're in the air)", head: "their head (you're above them)", neck: "neck/head (level ground)" }[a.zone];
            this.c.say(`Hit their ${part}. Sweet spot was ${want}`, "info");
        }
        this.c.send({ e: "zone", part, want: a.zone, sweet: a.sweet });
    }

    // ---------- drill ladder ----------
    drillLevel(kind) { return Math.min(this.c.stats.levels[kind] ?? 1, (LADDER[kind]?.length ?? 1)); }
    levelParams(kind) { return LADDER[kind]?.[this.drillLevel(kind) - 1] ?? { diff: 1 }; }
    /** a set finished: move the level. Returns the new level. */
    onSetDone(kind, pct) {
        const lv = this.c.stats.levels;
        const cur = this.drillLevel(kind), max = LADDER[kind]?.length ?? 1;
        let next = cur;
        if (pct >= 80 && cur < max) next = cur + 1;
        else if (pct < 40 && cur > 1) next = cur - 1;
        lv[kind] = next;
        if (next > cur) { this.c.say(`Level up! ${kind.toUpperCase()} level ${next}/${max}`, "good"); this.sound("good", 1.2); }
        else if (next < cur) this.c.say(`Dropping ${kind.toUpperCase()} to level ${next} to rebuild it`, "info");
        else if (pct >= 80) this.c.say(`${kind.toUpperCase()} maxed at level ${max}. Now carry it into fights`, "good");
        saveStats(this.p, this.c.stats);
        return next;
    }

    // ---------- benchmark ----------
    benchDone(results) {
        const s = this.c.stats; s.bench ??= [];
        const total = Math.round(results.reduce((a, x) => a + x.pct, 0) / Math.max(1, results.length));
        const prev = s.bench.length ? s.bench[s.bench.length - 1] : null;
        const best = s.bench.reduce((m, b) => Math.max(m, b.total), 0);
        s.bench.push({ day: today(), total, scores: Object.fromEntries(results.map((x) => [x.kind, x.pct])) });
        if (s.bench.length > 60) s.bench.shift();
        const lines = [`§d[PvP Lab] §lBenchmark: ${total}/100§r${prev ? `§7  (last ${prev.total}, ${total - prev.total >= 0 ? "§a+" : "§c"}${total - prev.total}§7)` : ""}${total > best && prev ? "  §6NEW BEST" : ""}`];
        let weakest = null;
        for (const x of results) {
            const was = prev?.scores?.[x.kind];
            lines.push(`§7${x.label}: §f${x.pct}${was !== undefined ? `§7 (${x.pct - was >= 0 ? "§a+" : "§c"}${x.pct - was}§7)` : ""}`);
            if (!weakest || x.pct < weakest.pct) weakest = x;
        }
        if (weakest) lines.push(`§eFocus this week: ${weakest.label} (your lowest). Its drill is in the menu.`);
        for (const l of lines) this.p.sendMessage(l);
        this.c.send({ e: "bench", total, prev: prev?.total ?? -1, scores: Object.fromEntries(results.map((x) => [x.kind, x.pct])) });
        this.c.bench = false;
        saveStats(this.p, s);
    }

    // ---------- daily routine ----------
    routineDone(results) {
        const r = this.c.stats.routine, d = today();
        if (r.lastDay !== d) {
            const y = (() => { try { const x = new Date(); x.setDate(x.getDate() - 1); return x.toISOString().slice(0, 10); } catch { return ""; } })();
            r.streak = r.lastDay === y ? r.streak + 1 : 1; r.lastDay = d;
        }
        r.runs++;
        const lines = ["§b[PvP Lab] §lDaily routine done§r§b. Streak: §e" + r.streak + " day" + (r.streak > 1 ? "s" : "")];
        for (const x of results) {
            const before = r.last?.find((y) => y.kind === x.kind);
            const delta = before ? x.pct - before.pct : null;
            lines.push(`§7${x.label}: §f${x.pct}%§7${delta !== null ? ` (${delta >= 0 ? "§a+" : "§c"}${delta}§7 vs last time)` : ""}  ${LADDER[x.kind] ? "level " + this.drillLevel(x.kind) : ""}`);
        }
        r.last = results;
        for (const l of lines) this.p.sendMessage(l);
        this.c.send({ e: "routine", done: true, streak: r.streak, results });
        saveStats(this.p, this.c.stats);
    }
}
