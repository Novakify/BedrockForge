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

const today = () => { try { return new Date().toISOString().slice(0, 10); } catch { return "day"; } };

export class Trainer {
    /** @param {any} coach */
    constructor(coach) {
        this.c = coach; this.p = coach.p;
        const s = coach.stats;
        s.skills ??= {}; s.levels ??= {}; s.routine ??= { streak: 0, lastDay: "", runs: 0, last: null };
        this.lastCountIn = -1;
        this.aimT = 0; this.aimOn = 0; this.aimRepT = 0; this.aimRepOn = 0; this.lastMarker = 0;
        this.lastLat = []; this.lastStrafeCue = -999;
        this.missCue = {};   // skill -> missed last rep (level-1 cues show only after a miss)
    }

    // ---------- fading guidance ----------
    skill(k) { return (this.c.stats.skills[k] ??= { h: "", lvl: 2 }); }
    level(k) {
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
        if (!cfg().sounds) return;
        const ids = { ok: ["random.orb", 1.4, 0.35], miss: ["note.bass", 0.7, 0.5], good: ["random.levelup", pitch, 0.4],
                      tick: ["note.hat", 1.6, 0.6], tock: ["note.snare", 1.2, 0.8], now: ["note.pling", 1.6, 0.7], combo: ["note.pling", pitch, 0.5] };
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
            const on = this.onTarget(sim);
            this.aimT++; if (on) this.aimOn++;
            this.aimRepT++; if (on) this.aimRepOn++;
            if (this.aimRepT >= 40) {           // one aim rep = 2 seconds of tracking in range
                const pct = this.aimRepOn / this.aimRepT;
                this.record("aim", pct >= 0.6);
                if (this.c.drill?.kind === "aim") this.c.drillRep(pct >= 0.6, Math.round(pct * 100));
                this.c.send({ e: "aim", pct: Math.round(pct * 100) });
                this.aimRepT = 0; this.aimRepOn = 0;
            }
            const lvl = this.level("aim");
            const every = lvl === 2 ? 3 : lvl === 1 ? 10 : 0;
            if (every && t - this.lastMarker >= every) {   // a small marker at their neck: where your crosshair should sit
                this.lastMarker = t;
                try { sim.dimension.spawnParticle("minecraft:villager_happy", { x: them.x, y: them.y + 1.45, z: them.z }); } catch { }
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

    onTarget(sim) {
        try {
            const o = this.p.getHeadLocation(), d = this.p.getViewDirection(), l = sim.location;
            const min = [l.x - 0.4, l.y, l.z - 0.4], max = [l.x + 0.4, l.y + 1.9, l.z + 0.4];
            const oo = [o.x, o.y, o.z], dd = [d.x, d.y, d.z];
            let t0 = 0, t1 = 4.5;
            for (let i = 0; i < 3; i++) {
                if (Math.abs(dd[i]) < 1e-6) { if (oo[i] < min[i] || oo[i] > max[i]) return false; continue; }
                let a = (min[i] - oo[i]) / dd[i], b = (max[i] - oo[i]) / dd[i];
                if (a > b) [a, b] = [b, a];
                t0 = Math.max(t0, a); t1 = Math.min(t1, b);
                if (t0 > t1) return false;
            }
            return true;
        } catch { return false; }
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
