// The coach: watches YOUR fight and tells you what happened. It never plays for you.
// Measures: who hit first in each exchange, hit selects, jump-reset timing (from your real jump key press),
// knockback you actually took, combo lengths, the distance you hit from, swing accuracy, drill reps.
// Sends a compact line to the action bar, and JSON events to the Bedrock Forge "PvP Coach" HUD (chat lines that
// start with PVPLAB| are hidden by the client).
import { system } from "@minecraft/server";
import { cfg, loadStats, saveStats } from "./config.js";
import { Trainer, LADDER } from "./trainer.js";

const EX_GAP = 20;       // ticks without hits = a new exchange
const HS_WINDOW = 8;     // countering within this many ticks of their opener = a hit select
const JR_WATCH = 8;      // ticks of knockback travel we measure after each hit you take

export class Coach {
    /** @param {import("@minecraft/server").Player} player */
    constructor(player) {
        this.p = player;
        this.stats = loadStats(player);
        this.stats.sessions++;
        this.resetRound();
        this.lastJump = -999;
        this.pending = [];        // hits you took, being measured for knockback / JR
        this.baseline = [];       // knockback travel on hits where you didn't jump (your personal baseline)
        this.feed = [];           // recent coach messages
        this.drill = null;        // { kind, rep, ok, of, best }
        this.lastHud = 0;
        this.tr = new Trainer(this);   // follow-along cues, sounds, fading guidance, drill levels
        this.onSetDone = null;
        this.bench = false;            // true during the benchmark: no cues, no sounds, no level changes         // (kind, pct) => void, set by main.js (routine / next set)
    }

    resetRound() {
        this.r = { dealt: 0, taken: 0, swings: 0, connects: 0, combo: 0, theirCombo: 0, bestCombo: 0, exchanges: 0, firstHits: 0,
                   hs: 0, hsTry: 0, jrClean: 0, jrTry: 0, spacing: [], lastHitT: -999, exFirst: null, exStartT: 0, exHsOpen: false,
                   youUp: 0, botUp: 0, youDown: 0, botDown: 0, landOrder: null, takenCtx: null, lowNoteAt: -999, lastYouHitT: -999, events: [] };
    }

    send(obj) {
        if (!cfg().bfHud) return;   // only when the Bedrock Forge PvP Coach HUD is there to hide + draw these lines
        try { this.p.sendMessage("PVPLAB|" + JSON.stringify(obj)); } catch { }
    }
    say(text, kind = "info") {
        this.feed.push(text); if (this.feed.length > 4) this.feed.shift();
        this.send({ e: "note", text, kind });
    }

    onJumpPress(t) { this.lastJump = t; }
    onSwing() { this.r.swings++; this.stats.swings++; }
    onConnect() { this.r.connects++; }

    // a damaging melee hit between you and the bot
    onHit(byYou, t, dist, bot) {
        const r = this.r;
        let youAir = false, dyYou = 0;
        try { youAir = !this.p.isOnGround; if (bot) dyYou = this.p.location.y - bot.location.y; } catch { }
        r.events.push([t, byYou ? 1 : 0]); if (r.events.length > 60) r.events.shift();
        if (byYou) r.botUp = t; else r.youUp = t;   // the one hit goes up: we watch who lands first
        // exchange bookkeeping
        if (t - r.lastHitT > EX_GAP) {
            if (r.exHsOpen && r.exFirst === "bot") { this.tr.record("hs", false); if (this.drill?.kind === "hs") { this.say("They opened and you never countered", "bad"); this.drillRep(false); } }
            r.exchanges++; this.stats.exchanges++;
            r.exFirst = byYou ? "you" : "bot"; r.exStartT = t;
            if (byYou) { r.firstHits++; this.stats.firstHits++; }
            r.exHsOpen = !byYou;        // they opened: a hit select is possible if you counter fast
            if (!byYou) this.tr.onTheyOpened();
            this.send({ e: "ex", first: r.exFirst });
        } else if (byYou && r.exHsOpen && r.exFirst === "bot") {
            r.exHsOpen = false;
            const dt = t - r.exStartT;
            r.hsTry++; this.stats.hsTried++;
            if (dt <= HS_WINDOW) { r.hs++; this.stats.hsGood++; this.say(`Hit select! countered in ${dt} ticks (${dt * 50} ms)`, "good"); }
            else this.say(`They opened and you countered late (${dt * 50} ms). Counter within ${HS_WINDOW * 50} ms`, "bad");
            this.tr.record("hs", dt <= HS_WINDOW);
            if (this.drill?.kind === "hs") this.drillRep(dt <= HS_WINDOW);
        }
        r.lastHitT = t;

        if (byYou) {
            r.lastYouHitT = t;
            r.dealt++; this.stats.hitsDealt++;
            r.combo++; r.theirCombo = 0;
            if (r.combo > r.bestCombo) r.bestCombo = r.combo;
            if (r.combo > this.stats.bestCombo) this.stats.bestCombo = r.combo;
            if (dyYou < -0.2 && dyYou > -1.65 && t - r.lowNoteAt > 200) { r.lowNoteAt = t; this.say(`Low ground: you hit from ${(-dyYou).toFixed(1)} lower, you keep full reach and they lose some`, "good"); }
            const reach = Math.max(0, dist - 0.3);   // eye to their hitbox, roughly
            r.spacing.push(reach); this.stats.spacedHits++;
            if (reach >= 2.4 && reach <= 3.05) this.stats.inBand++;
            if (r.combo >= 3) this.send({ e: "combo", n: r.combo });
            this.tr.onYouHit(reach, r.combo);
            this.tr.hitZone(t);
        } else {
            this.endCombo("hit");
            r.theirCombo++;
            r.taken++; this.stats.hitsTaken++;
            if (r.theirCombo === 1) r.takenCtx = { youAir, dist, dyYou, t, dj: this.lastJump - t, land: r.landOrder, hitRecently: t - r.lastYouHitT < 15 };
            // (not in drills where taking hits IS the exercise: "try a hit select" in the jump-reset drill confused - 2026-12-21)
            const takeHitsDrill = this.drill?.kind === "jr" || this.drill?.kind === "strafe";
            if (r.theirCombo === 2 && r.takenCtx && !takeHitsDrill) this.say("Comboed: " + this.why(r.takenCtx), "bad");
        }
        this.send({ e: "hit", by: byYou ? "you" : "bot", combo: r.combo, their: r.theirCombo, reach: +(Math.max(0, dist - 0.3)).toFixed(2), t });
    }

    // your combo is over (they hit you, or you lost them for over a second)
    endCombo(why) {
        const r = this.r;
        if (r.combo >= 2) { this.stats.comboSum += r.combo; this.stats.combos++; this.say(`Combo of ${r.combo} ended${why === "gap" ? " (lost them)" : ""}`, r.combo >= 4 ? "good" : "info"); }
        if (r.combo >= 2 || (r.combo === 1 && this.drill?.kind === "combo")) {
            this.tr.record("combo", r.combo >= 3);
            if (this.drill?.kind === "combo") this.drillRep(r.combo >= 3, r.combo);
        }
        r.combo = 0;
    }

    // you took a hit: start measuring how far it moved you and whether you jumped on time
    onTaken(t, attackerLoc) {
        const p = this.p.location;
        const dx = p.x - attackerLoc.x, dz = p.z - attackerLoc.z, len = Math.hypot(dx, dz) || 1;
        let grounded = true;
        try { grounded = this.p.isOnGround; } catch { }
        this.pending.push({ t0: t, x0: p.x, z0: p.z, ux: dx / len, uz: dz / len, grounded, peak: p.y, y0: p.y });
    }

    // the most likely reason a combo started on you (docs 01 §9: airborne, pushed, elevation, late)
    why(c) {
        if (c.youAir && c.dj >= -6 && c.dj <= -1) return "you jumped too early and got hit in the air";
        if (c.youAir) return "you were still in the air when they hit";
        if (c.dyYou > 0.3) return `you were ${c.dyYou.toFixed(1)} higher, so they out-reach you`;
        if (c.dist - 0.3 < 1.8) return `you were too close (${(c.dist - 0.3).toFixed(1)}) when they hit`;
        if (c.land === "bot") return "they landed first after the trade, so their next hit came first";
        if (!c.hitRecently) return "they opened and you didn't counter. Try a hit select";
        return "they won the timing. Vary your rhythm and strafe";
    }

    // who touches the ground first after a trade decides the next hit (hit-select mechanics)
    trackLanding(t, bot) {
        const r = this.r;
        try {
            if (r.youUp && t > r.youUp + 2 && this.p.isOnGround) { r.youDown = t; r.youUp = 0; }
            if (r.botUp && bot && t > r.botUp + 2 && bot.isOnGround) { r.botDown = t; r.botUp = 0; }
        } catch { }
        if (r.youDown && r.botDown) {
            const d = r.botDown - r.youDown;
            if (Math.abs(r.youDown - r.botDown) <= 20 && d !== 0) {
                r.landOrder = d > 0 ? "you" : "bot";
                this.say(d > 0 ? `You landed ${d} tick${d > 1 ? "s" : ""} first: your window to sprint or jump reset` : `They landed ${-d} tick${d < -1 ? "s" : ""} first: their window`, d > 0 ? "good" : "info");
                this.send({ e: "land", first: r.landOrder, ticks: Math.abs(d) });
            }
            r.youDown = 0; r.botDown = 0;
        }
    }

    tick(t, bot, botObj) {
        const botLoc = bot ? bot.location : null;
        this.tr.tick(t, bot, botObj);
        if (this.r.combo > 0 && t - this.r.lastYouHitT > 25) this.endCombo("gap");
        this.trackLanding(t, bot);
        // knockback / jump-reset measurement
        const keep = [];
        for (const h of this.pending) {
            const p = this.p.location;
            if (p.y > h.peak) h.peak = p.y;
            if (t - h.t0 < JR_WATCH) { keep.push(h); continue; }
            const travel = (p.x - h.x0) * h.ux + (p.z - h.z0) * h.uz;   // blocks pushed away from the attacker
            const dj = this.lastJump - h.t0;                              // jump press relative to the hit, in ticks
            let q;
            if (!h.grounded) q = (dj >= -6 && dj <= -1) ? "early" : "air";
            else if (dj >= -1 && dj <= 1) q = "clean";
            else if (dj >= 2 && dj <= 5) q = "late";
            else if (dj >= -4 && dj <= -2) q = "early";
            else q = "none";
            if (q === "none") { this.baseline.push(travel); if (this.baseline.length > 15) this.baseline.shift(); }
            const base = this.baseline.length ? [...this.baseline].sort((a, b) => a - b)[Math.floor(this.baseline.length / 2)] : null;
            const tried = q !== "none" && q !== "air";
            if (tried) { this.r.jrTry++; this.stats.jrTried++; }
            if (q === "clean") { this.r.jrClean++; this.stats.jrClean++; }
            const saved = base !== null ? base - travel : null;
            const lift = h.peak - h.y0;
            const msg = {
                clean: `Clean jump reset${saved !== null ? `, ${saved.toFixed(1)} blocks less knockback than usual` : ""}`,
                late: `Jump reset late by ${dj} tick${dj > 1 ? "s" : ""} (${dj * 50} ms): jump a beat earlier, predict their swing`,
                early: `Jump reset early by ${-dj} tick${dj < -1 ? "s" : ""}: you were already in the air when hit, so it re-lifted you (easy to combo). Jump ON the hit`,
                air: cfg().bfHud ? null : `Hit while airborne: pushed ${travel.toFixed(1)} blocks`,   // (the BF panel has its own line for this)
                none: null,
            }[q];
            if (msg) this.say(msg, q === "clean" ? "good" : "bad");
            this.send({ e: "kb", q, travel: +travel.toFixed(2), base: base !== null ? +base.toFixed(2) : null, lift: +lift.toFixed(2), dj });
            if (q !== "air") this.tr.record("jr", q === "clean");
            if (this.drill?.kind === "jr") this.drillRep(q === "clean");
        }
        this.pending = keep;

        // live HUD line every 4 ticks
        if (t - this.lastHud >= 5 && botLoc) {
            this.lastHud = t;
            const p = this.p.location;
            const dist = Math.hypot(p.x - botLoc.x, p.z - botLoc.z);
            const reach = Math.max(0, dist - 0.3);
            const band = reach < 1.8 ? "§ctoo close" : reach <= 3.0 ? "§ain range" : "§7out of range";
            this.send({ e: "live", reach: +reach.toFixed(2), combo: this.r.combo, their: this.r.theirCombo });
            if (cfg().actionbar) {
                const last = this.feed.length ? this.feed[this.feed.length - 1] : "";
                const dr = this.drill ? ` §8| §b${this.drill.label} §a${this.drill.ok} good§b · ${this.drill.rep}${this.drill.of ? "/" + this.drill.of : ""}` : "";
                const todo = this.drill?.short ? `§e>> ${this.drill.short.toUpperCase()} <<\n` : "";
                try { this.p.onScreenDisplay.setActionBar(`${todo}§fRange §e${reach.toFixed(1)} ${band}§f  Combo §e${this.r.combo}${dr}\n§7${last}`); } catch { }
            }
        }
    }

    startDrill(kind, label, of = 20, how = "", short = "") {
        this.drill = { kind, label, rep: 0, ok: 0, of, best: 0, how, short };
        this.send({ e: "drill", kind, label, rep: 0, ok: 0, of, how });
        this.say(`Drill: ${label}. ${of ? of + " reps." : ""}`);
    }
    drillRep(ok, value = 0) {
        const d = this.drill; if (!d) return;
        d.rep++; if (ok) d.ok++; if (value > d.best) d.best = value;
        this.send({ e: "drill", kind: d.kind, label: d.label, rep: d.rep, ok: d.ok, of: d.of, best: d.best, how: d.how });
        if (d.of && d.rep >= d.of) {
            const pct = Math.round(100 * d.ok / d.rep);
            this.p.sendMessage(`§b[PvP Lab] ${d.label} done: §e${d.ok}/${d.rep}§b (${pct}%)${d.best ? `, best ${d.best}` : ""}`);
            const ds = this.stats.drills[d.kind] ?? { runs: 0, bestPct: 0, lastPct: 0 };
            ds.runs++; ds.lastPct = pct; ds.bestPct = Math.max(ds.bestPct, pct);
            this.stats.drills[d.kind] = ds; saveStats(this.p, this.stats);
            d.rep = 0; d.ok = 0; d.best = 0;
            const before = this.tr.drillLevel(d.kind);
            const after = LADDER[d.kind] && !this.bench ? this.tr.onSetDone(d.kind, pct) : before;   // benchmark never moves levels
            this.send({ e: "set", kind: d.kind, pct, level: after, prev: before });
            if (this.onSetDone) this.onSetDone(d.kind, pct, after !== before);
        }
    }

    // end of a round: a readable report in chat + the HUD summary
    roundEnd(won) {
        const r = this.r, s = this.stats;
        s.fights++; if (won) s.wins++;
        const swings = Math.max(r.swings, r.connects);   // some clicks fire no swing event (138% seen in game)
        const acc = swings ? Math.min(100, Math.round(100 * r.connects / swings)) : 0;
        const sp = r.spacing.length ? (r.spacing.reduce((a, b) => a + b, 0) / r.spacing.length) : 0;
        const inBand = r.spacing.length ? Math.round(100 * r.spacing.filter((x) => x >= 2.4 && x <= 3.05).length / r.spacing.length) : 0;
        const lines = [
            `§${won ? "a" : "c"}[PvP Lab] Round ${won ? "won" : "lost"}§7: hits §f${r.dealt}§7 dealt / §f${r.taken}§7 taken, best combo §f${r.bestCombo}`,
            `§7First hit in §f${r.firstHits}/${r.exchanges}§7 exchanges · hit selects §f${r.hs}/${r.hsTry}§7 · jump resets §f${r.jrClean}/${r.jrTry}§7 clean`,
            `§7Swing accuracy §f${acc}%§7 · average reach §f${sp.toFixed(2)}§7 (outspacing band 2.4–3.0: §f${inBand}%§7)`,
            `§e${this.tip()}`,
        ];
        // the BF panel shows the numbers as a card: chat only gets the one thing to work on
        for (const l of cfg().bfHud ? lines.slice(-1) : lines) this.p.sendMessage(l);
        this.send({ e: "round", won, tl: r.events.map(([tt, y]) => [tt - (r.events[0]?.[0] ?? tt), y]), dealt: r.dealt, taken: r.taken, best: r.bestCombo, first: r.firstHits, ex: r.exchanges, hs: r.hs, hsTry: r.hsTry, jr: r.jrClean, jrTry: r.jrTry, acc, reach: +sp.toFixed(2), inBand });
        saveStats(this.p, s);
        this.resetRound();
    }

    // one concrete thing to work on, picked from this round's weakest number (docs 12 priorities)
    tip() {
        const r = this.r;
        if (r.dealt === 0) return "Tip: you never landed a hit. Get them on your crosshair first, then swing at the green box.";
        const acc = r.swings ? Math.min(1, r.connects / Math.max(r.swings, r.connects)) : 1;
        if (r.swings > 10 && acc < 0.45) return "Tip: aim at your own eye line (their neck) and track them up when they get knocked up.";
        if (r.exchanges >= 3 && r.firstHits / r.exchanges < 0.3 && r.hsTry < 2) return "Tip: you keep losing the opener. Try hit selecting: take their first hit, counter instantly.";
        if (r.jrTry >= 3 && r.jrClean / r.jrTry < 0.3) return "Tip: your jump resets are off-beat. Don't react; jump about 0.5 s after their previous hit.";
        if (r.bestCombo < 3 && r.dealt >= 6) return "Tip: combos break early. After each hit, ease off W for a moment so you land back at 2.5–3 blocks.";
        const sp = r.spacing.length ? r.spacing.reduce((a, b) => a + b, 0) / r.spacing.length : 3;
        if (sp < 2.0) return "Tip: you're fighting too close. Hit from the edge of your reach so they can't hit back.";
        if (r.taken > r.dealt) return "Tip: they out-hit you. Hold W only until you're in range, strafe, and hit first.";
        return "Tip: good round. Next: try the same fight against a harder bot.";
    }
}
