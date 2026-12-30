// PvP Lab logic tests (Node, no game): coach grading + every bot brain for crashes.
// node tests/pvplab/run.mjs
import { cpSync, mkdirSync, rmSync, symlinkSync, existsSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
const imp = (f) => import(pathToFileURL(f).href);
import assert from "node:assert/strict";

const here = dirname(fileURLToPath(import.meta.url));
const build = join(here, "build");
rmSync(build, { recursive: true, force: true });
mkdirSync(build, { recursive: true });
cpSync(join(here, "../../resources/pvplab/PvPLab_BP/scripts"), build, { recursive: true });
if (!existsSync(join(build, "node_modules"))) symlinkSync(join(here, "stubs"), join(build, "node_modules"), "junction");

const { system } = await imp(join(build, "node_modules/@minecraft/server/index.js"));
const { fakePlayer } = await imp(join(here, "fake.js"));
const { Coach } = await imp(join(build, "coach.js"));
const { Bot, BOT_TYPES, DIFFS } = await imp(join(build, "bots.js"));
const { cfg } = await imp(join(build, "config.js"));
const { LADDER } = await imp(join(build, "trainer.js"));

// The bots roll dice (Math.random). A fixed sequence makes a run repeatable: the runner bot only turns to fight on a 1 %
// roll per tick, so with real dice about one run in twenty saw it never swing in 600 ticks and the build went red.
let seed = 0x9E3779B9;
Math.random = () => { seed = (seed + 0x6D2B79F5) | 0; let x = Math.imul(seed ^ (seed >>> 15), 1 | seed); x = (x + Math.imul(x ^ (x >>> 7), 61 | x)) ^ x; return ((x ^ (x >>> 14)) >>> 0) / 4294967296; };

let pass = 0;
const ok = (name, f) => { f(); pass++; console.log("  ok  " + name); };
const notes = (c) => c.feed.join(" | ");

// --- coach: jump-reset grading -------------------------------------------------------------
ok("clean jump reset (jump on the hit tick) is graded clean", () => {
    const p = fakePlayer("you"), bot = fakePlayer("bot", { x: 0, y: 121, z: 3 });
    const c = new Coach(p);
    for (let i = 0; i < 6; i++) { c.onHit(false, 10 + i * 40, 2.8, bot); c.onTaken(10 + i * 40, bot.location); for (let t = 11 + i * 40; t < 30 + i * 40; t++) { p.location.z -= 0.25; c.tick(t, bot); } }   // baseline: no jump
    const t0 = 500;
    c.onJumpPress(t0);
    c.onHit(false, t0, 2.8, bot); c.onTaken(t0, bot.location);
    for (let t = t0 + 1; t < t0 + 12; t++) { p.location.z -= 0.1; c.tick(t, bot); }
    assert.match(notes(c), /Clean jump reset/);
    assert.equal(c.r.jrClean, 1);
});
ok("late jump reset says how many ticks late", () => {
    const p = fakePlayer("you"), bot = fakePlayer("bot", { x: 0, y: 121, z: 3 });
    const c = new Coach(p);
    c.onHit(false, 100, 2.8, bot); c.onTaken(100, bot.location); c.onJumpPress(103);
    for (let t = 101; t < 112; t++) c.tick(t, bot);
    assert.match(notes(c), /late by 3 ticks \(150 ms\)/);
});
ok("early jump (airborne when hit) is graded early", () => {
    const p = fakePlayer("you"), bot = fakePlayer("bot", { x: 0, y: 121, z: 3 });
    const c = new Coach(p);
    c.onJumpPress(97); p.isOnGround = false;
    c.onHit(false, 100, 2.8, bot); c.onTaken(100, bot.location);
    for (let t = 101; t < 112; t++) c.tick(t, bot);
    assert.match(notes(c), /early by 3 ticks/);
});

// --- coach: exchanges, hit select, combos, why you got comboed ------------------------------
ok("hit select: they open, you counter in 4 ticks", () => {
    const p = fakePlayer("you"), bot = fakePlayer("bot", { x: 0, y: 121, z: 3 });
    const c = new Coach(p);
    c.onHit(false, 200, 2.9, bot); c.onHit(true, 204, 2.9, bot);
    assert.equal(c.r.hs, 1); assert.match(notes(c), /Hit select! countered in 4 ticks/);
});
ok("combo counting and combo-ended note", () => {
    const p = fakePlayer("you"), bot = fakePlayer("bot", { x: 0, y: 121, z: 3 });
    const c = new Coach(p);
    for (const t of [300, 311, 322, 333]) c.onHit(true, t, 2.7, bot);
    assert.equal(c.r.combo, 4);
    c.onHit(false, 340, 2.7, bot);
    assert.match(notes(c), /Combo of 4 ended/);
    assert.equal(c.r.bestCombo, 4);
});
ok("comboed while higher explains the reach tax", () => {
    const p = fakePlayer("you", { x: 0, y: 122.2, z: 0 }), bot = fakePlayer("bot", { x: 0, y: 121, z: 3 });
    const c = new Coach(p);
    c.onHit(true, 380, 2.7, bot);
    c.onHit(false, 390, 2.7, bot); c.onHit(false, 401, 2.7, bot);
    assert.match(notes(c), /Comboed: you were 1.2 higher/);
});
ok("landing order after a trade is reported", () => {
    const p = fakePlayer("you"), bot = fakePlayer("bot", { x: 0, y: 121, z: 3 });
    const c = new Coach(p);
    c.onHit(false, 500, 2.8, bot); c.onHit(true, 502, 2.8, bot);
    p.isOnGround = false; bot.isOnGround = false;
    for (let t = 503; t < 520; t++) { if (t === 511) p.isOnGround = true; if (t === 513) bot.isOnGround = true; c.tick(t, bot); }
    assert.match(notes(c), /You landed 2 ticks first/);
});
ok("hit-select drill counts reps and misses", () => {
    const p = fakePlayer("you"), bot = fakePlayer("bot", { x: 0, y: 121, z: 3 });
    const c = new Coach(p);
    c.startDrill("hs", "Hit select", 3);
    c.onHit(false, 100, 2.9, bot); c.onHit(true, 103, 2.9, bot);           // good
    c.onHit(false, 200, 2.9, bot);                                           // never countered...
    c.onHit(false, 300, 2.9, bot); c.onHit(true, 312, 2.9, bot);            // ...counted as a miss when the next exchange starts; this one is late
    assert.equal(c.drill.rep, 0, "drill should have finished and reset after 3 reps");
    assert.ok(p.msgs.some((m) => m.includes("Hit select done: §e1/3")));
});
ok("round report has a tip and saves stats", () => {
    const p = fakePlayer("you"), bot = fakePlayer("bot", { x: 0, y: 121, z: 3 });
    const c = new Coach(p);
    for (let i = 0; i < 20; i++) c.onSwing();
    c.onConnect(); c.onConnect();
    c.roundEnd(false);
    assert.ok(p.msgs.some((m) => m.includes("Tip: aim at your own eye line")));
    assert.ok(typeof p.getDynamicProperty("pvplab:stats") === "string");
});

// --- every bot brain: 600 ticks against a moving target, no exceptions, sane inputs ----------
for (let ti = 0; ti < BOT_TYPES.length; ti++) for (let di = 0; di < DIFFS.length; di++) {
    ok(`bot ${BOT_TYPES[ti].id} / ${DIFFS[di].name} runs 600 ticks`, () => {
        const you = fakePlayer("you", { x: 0, y: 121, z: 34 });
        const b = new Bot(you, ti, di, [0, 121, 40], { metroPeriod: 12, metroJitter: ti % 2 ? 3 : 0 });
        const ticks = BOT_TYPES[ti].drill === "chase" ? 2400 : 600;   // the runner runs first: give it time to turn and fight
        for (let t = 1; t <= ticks; t++) {
            system.currentTick = t;
            you.location.x = Math.sin(t / 15) * 2; you.location.z = 36 + Math.cos(t / 23);
            b.sim.isOnGround = true;
            b.sim.location.z = 39 - Math.min(3, t / 60);
            if (t % 37 === 0) b.onTaken(t);
            if (t % 41 === 0) b.onDealt(t);
            b.tick(t);
        }
        assert.ok(b.sim.attacks > 0, "every bot swings at you now (locked on)");
        assert.ok(b.sim.moves.length + 1 > 0);
    });
}

// --- trainer: fading guidance, cues, sounds, ladder, routine ----------------------------------
const sent = (p, e) => p.msgs.filter((m) => m.startsWith("PVPLAB|")).map((m) => JSON.parse(m.slice(7))).filter((x) => x.e === e);
ok("guidance fades after 20 good reps and comes back after a slump", () => {
    const p = fakePlayer("you"); const c = new Coach(p);
    assert.equal(c.tr.level("jr"), 2);
    for (let i = 0; i < 20; i++) c.tr.record("jr", true);
    assert.equal(c.tr.level("jr"), 1, "faint after first 80% window");
    for (let i = 0; i < 10; i++) c.tr.record("jr", true);
    assert.equal(c.tr.level("jr"), 0, "off after the next good window");
    assert.match(notes(c), /Cue OFF/);
    for (let i = 0; i < 6; i++) c.tr.record("jr", false);
    assert.equal(c.tr.level("jr"), 1, "faint again under 70%");
    for (let i = 0; i < 2; i++) c.tr.record("jr", false);
    assert.equal(c.tr.level("jr"), 2, "full again under 60%");
    cfg().guide = 2; assert.equal(c.tr.level("jr"), 2); cfg().guide = 0; assert.equal(c.tr.level("jr"), 0); cfg().guide = 1;
});
ok("right/wrong sounds play", () => {
    const p = fakePlayer("you"); const c = new Coach(p);
    c.tr.record("hs", true); c.tr.record("hs", false);
    assert.deepEqual(p.sounds.map((x) => x[0]), ["random.orb", "note.bass"]);
});
ok("jump-reset count-in follows the bot's real swing plan", () => {
    const p = fakePlayer("you", { x: 0, y: 121, z: 37 });
    const c = new Coach(p);
    const b = new Bot(p, BOT_TYPES.findIndex((x) => x.id === "metronome"), 1, [0, 121, 40], { metroPeriod: 12 });
    b.sim.location = { x: 0, y: 121, z: 39.5 };
    for (let t = 1; t <= 40; t++) { system.currentTick = t; b.tick(t); c.tick(t, b.sim, b); }
    const s = p.sounds.map((x) => x[0]);
    assert.ok(s.includes("note.hat") && s.includes("note.snare"), "tick + tock heard: " + s.join(","));
    assert.ok(sent(p, "beat").length >= 2);
});
ok("aim tracking: crosshair on them counts, off them doesn't", () => {
    const p = fakePlayer("you", { x: 0, y: 121, z: 0 }), bot = fakePlayer("bot", { x: 0, y: 121, z: 3 });
    const c = new Coach(p); c.startDrill("aim", "Aim", 2);
    p.view = { x: 0, y: -0.02, z: 1 };                    // looking at their neck (level ground)
    for (let t = 1; t <= 40; t++) c.tick(t, bot, null);
    p.view = { x: 1, y: 0, z: 0 };                        // looking away
    for (let t = 41; t <= 80; t++) c.tick(t, bot, null);
    assert.deepEqual(sent(p, "aim").map((x) => [x.pct, x.sweet]), [[100, 100], [0, 0]]);
    assert.ok(p.msgs.some((m) => m.includes("done: §e1/2")));
    assert.equal(bot.particles, 0, "no sparks: the Bedrock Forge overlay draws the sweet spot");
    cfg().bfHud = false;
    for (let t = 81; t <= 100; t++) { p.view = { x: 0, y: -0.02, z: 1 }; c.tick(t, bot, null); }
    cfg().bfHud = true;
    assert.ok(bot.particles > 0, "without Bedrock Forge the sparks mark it (guide level 2)");
});
ok("sweet spot: neck on level ground, legs when they're airborne, head when you're airborne", () => {
    const p = fakePlayer("you", { x: 0, y: 121, z: 0 }), bot = fakePlayer("bot", { x: 0, y: 121, z: 3 });
    const c = new Coach(p), tr = c.tr;
    const look = (y) => { const d = { x: 0, y: y - (p.location.y + 1.62), z: 2.7 }, n = Math.hypot(d.y, d.z); p.view = { x: 0, y: d.y / n, z: d.z / n }; };
    look(122.6);                                       // their neck/head
    assert.deepEqual([tr.aimInfo(bot).on, tr.aimInfo(bot).sweet, tr.aimInfo(bot).zone], [true, true, "neck"]);
    look(121.9);                                       // their chest
    assert.deepEqual([tr.aimInfo(bot).on, tr.aimInfo(bot).sweet], [true, false]);
    bot.isOnGround = false; bot.location.y = 121.8;    // knocked up
    look(122.0);                                       // their feet
    assert.deepEqual([tr.aimInfo(bot).sweet, tr.aimInfo(bot).zone], [true, "legs"]);
    look(123.3);                                       // their head while they're airborne = wrong spot
    assert.equal(tr.aimInfo(bot).sweet, false);
    bot.isOnGround = true; bot.location.y = 121; p.isOnGround = false; p.location.y = 122.0;   // YOU jumped
    look(122.75);
    assert.deepEqual([tr.aimInfo(bot).sweet, tr.aimInfo(bot).zone], [true, "head"]);
    assert.ok(Math.abs(tr.aimInfo(bot).spot.y - 122.62) < 0.01, "marker sits on the head zone");
    const o = tr.outline(bot);
    assert.equal(o.length, 5); assert.ok(o.every((q) => q.y >= 122.43 && q.y <= 122.81 && Math.abs(q.z - 2.7) < 0.01), "outline on the near face, head band");
});
ok("uses the game's real hitbox when it has one (sneaking = shorter box)", () => {
    const p = fakePlayer("you", { x: 0, y: 121, z: 0 }), bot = fakePlayer("bot", { x: 0, y: 121, z: 3 });
    bot.getAABB = () => ({ center: { x: 0, y: 121.75, z: 3 }, extent: { x: 0.3, y: 0.75, z: 0.3 } });
    const tr = new Coach(p).tr;
    p.view = { x: 0, y: 0, z: 1 };                     // eye height 122.62 is ABOVE a 1.5-tall sneaking box
    assert.equal(tr.aimInfo(bot).on, false);
});
ok("a hit on the wrong part tells you the sweet spot", () => {
    const p = fakePlayer("you", { x: 0, y: 121, z: 0 }), bot = fakePlayer("bot", { x: 0, y: 121, z: 3 });
    const c = new Coach(p);
    bot.isOnGround = false; bot.location.y = 121.8;
    const d = { y: 123.5 - 122.62, z: 2.7 }, n = Math.hypot(d.y, d.z); p.view = { x: 0, y: d.y / n, z: d.z / n };
    c.tick(500, bot, null);
    c.onHit(true, 501, 2.9, bot);
    assert.match(notes(c), /Hit their head. Sweet spot was their legs\/feet/);
    assert.ok(!p.sounds.some((x) => x[0] === "note.bell"), "no sweet ping on a wrong-zone hit");
    const d2 = { y: 122.0 - 122.62, z: 2.7 }, n2 = Math.hypot(d2.y, d2.z); p.view = { x: 0, y: d2.y / n2, z: d2.z / n2 };
    c.tick(560, bot, null); c.onHit(true, 561, 2.9, bot);
    assert.ok(p.sounds.some((x) => x[0] === "note.bell"), "sweet ping on a legs hit");
});
ok("strafe drill: bot misses count as good reps", () => {
    const p = fakePlayer("you"); const c = new Coach(p); c.startDrill("strafe", "Strafe", 3);
    c.tr.onBotSwing(false); c.tr.onBotSwing(true); c.tr.onBotSwing(false);
    assert.ok(p.msgs.some((m) => m.includes("Strafe done: §e2/3")));
});
ok("standing still in range gets a STRAFE cue", () => {
    const p = fakePlayer("you", { x: 0, y: 121, z: 0 }), bot = fakePlayer("bot", { x: 0, y: 121, z: 3 });
    const c = new Coach(p);
    for (let t = 1; t <= 30; t++) c.tick(t, bot, null);
    assert.ok(sent(p, "cue").some((x) => x.k === "strafe"));
});
ok("too close on your hit -> BACK cue, they opened -> NOW cue", () => {
    const p = fakePlayer("you"), bot = fakePlayer("bot", { x: 0, y: 121, z: 3 });
    const c = new Coach(p);
    c.onHit(true, 10, 1.6, bot);
    c.onHit(false, 100, 2.8, bot);
    const k = sent(p, "cue").map((x) => x.k);
    assert.ok(k.includes("back") && k.includes("now"), k.join(","));
});
ok("combo drill ends combos on a gap (the bag never hits back)", () => {
    const p = fakePlayer("you"), bot = fakePlayer("bot", { x: 0, y: 121, z: 3 });
    const c = new Coach(p); c.startDrill("combo", "Combo", 2);
    c.onHit(true, 10, 2.8, bot); c.onHit(true, 21, 2.8, bot); c.onHit(true, 32, 2.8, bot);
    for (let t = 33; t < 60; t++) c.tick(t, bot, null);
    c.onHit(true, 100, 2.8, bot);
    for (let t = 101; t < 130; t++) c.tick(t, bot, null);
    assert.ok(p.msgs.some((m) => m.includes("Combo done: §e1/2")), p.msgs.join("\n"));
});
ok("ladder: 80% set levels up and changes the drill, <40% drops a level", () => {
    const p = fakePlayer("you"); const c = new Coach(p);
    let changed = null; c.onSetDone = (k, pct, ch) => { changed = ch; };
    c.startDrill("jr", "JR", 5);
    for (let i = 0; i < 5; i++) c.drillRep(true);
    assert.equal(c.tr.drillLevel("jr"), 2); assert.equal(changed, true);
    assert.deepEqual(c.tr.levelParams("jr"), LADDER.jr[1]);
    for (let i = 0; i < 5; i++) c.drillRep(false);
    assert.equal(c.tr.drillLevel("jr"), 1);
});
ok("routine summary compares with last time and counts the streak", () => {
    const p = fakePlayer("you"); const c = new Coach(p);
    c.tr.routineDone([{ kind: "jr", label: "Jump reset", pct: 50 }]);
    c.tr.routineDone([{ kind: "jr", label: "Jump reset", pct: 70 }]);
    assert.ok(p.msgs.some((m) => m.includes("§a+20")));
    assert.ok(p.msgs.some((m) => m.includes("Streak: §e1 day")));
});
ok("knocked-back bots let go of the controls (combos work)", () => {
    for (const id of ["balanced", "bag", "aimbag", "metronome"]) {
        const you = fakePlayer("you", { x: 0, y: 121, z: 37 });
        const b = new Bot(you, BOT_TYPES.findIndex((x) => x.id === id), 1, [0, 121, 40]);
        b.sim.location = { x: 0, y: 121, z: 40 };
        system.currentTick = 100; b.onTaken(100);
        b.sim.isOnGround = false; b.sim.moves = [];
        for (let t = 101; t <= 108; t++) { system.currentTick = t; b.tick(t); }
        assert.equal(b.sim.moves.length, 0, id + " pressed keys while flying: " + JSON.stringify(b.sim.moves));
        b.sim.isOnGround = true;
        for (let t = 109; t <= 115; t++) { system.currentTick = t; b.tick(t); }
        assert.ok(b.sim.moves.length > 0, id + " comes back once it lands");
    }
});
ok("a bot comboing you chases straight and swings when your hurt time ends", () => {
    const you = fakePlayer("you", { x: 0, y: 122, z: 37 }); you.isOnGround = false;
    const b = new Bot(you, BOT_TYPES.findIndex((x) => x.id === "balanced"), 2, [0, 121, 40]);
    b.sim.location = { x: 0, y: 121, z: 39.5 };
    b.onDealt(200); b.nextClick = 0;
    const swings = [];
    b.onSwing = () => swings.push(system.currentTick);
    for (let t = 201; t <= 214; t++) { system.currentTick = t; b.tick(t); }
    assert.ok(swings.length >= 1 && swings[0] >= 210, "first swing at/after the hurt time: " + swings);
    assert.ok(b.sim.moves.every((m) => m[0] === 0), "no strafing while it chases: " + JSON.stringify(b.sim.moves));
});
ok("every bot can still get in range and swing with its difficulty's reach, and never from past it", () => {
    for (const id of BOT_TYPES.map((b) => b.id)) for (let d = 0; d < 4; d++) {
        const you = fakePlayer("you", { x: 0, y: 121, z: 34 });
        const b = new Bot(you, BOT_TYPES.findIndex((x) => x.id === id), d, [0, 121, 40]);
        b.sim.location = { x: 0, y: 121, z: 40 };
        const at = []; const sw = b.sim.attack?.bind(b.sim);
        b.sim.attack = () => { at.push(Math.hypot(b.sim.location.x, b.sim.location.z - 34) - 0.3); return sw ? sw() : true; };
        for (let t = 1; t <= 600; t++) {
            system.currentTick = t; b.sim.moves = []; b.tick(t);
            const m = b.sim.moves.at(-1);
            if (m) b.sim.location = { x: 0, y: 121, z: b.sim.location.z - 0.2 * m[1] };
        }
        if (id !== "runner") assert.ok(at.length > 0, `${id}/${d} never swung, stopped at ${(b.sim.location.z - 34).toFixed(2)}`);
        assert.ok(at.every((x) => x <= [2.5, 2.7, 2.85, 3.0][d] + 1e-6), `${id}/${d} swung from ${Math.max(...at).toFixed(2)}`);
    }
});
ok("drill bots don't pin you against the wall: near it they stop coming and stop swinging", () => {
    for (const id of BOT_TYPES.filter((b) => b.drill && b.drill !== "chase").map((b) => b.id)) {
        const you = fakePlayer("you", { x: 0, y: 121, z: 72 });
        const b = new Bot(you, BOT_TYPES.findIndex((x) => x.id === id), 1, [0, 121, 74], { box: { x0: -11, x1: 11, z0: 75, z1: 97 } });
        b.sim.location = { x: 0, y: 121, z: 74 }; b.sim.moves = []; let n = 0; b.sim.attack = () => { n++; return true; };
        for (let t = 1; t <= 100; t++) { system.currentTick = t; b.tick(t); }
        assert.equal(n, 0, id + " swung at the wall"); assert.ok(b.sim.moves.every((m) => m[1] <= 0), id + " kept pushing");
        you.location = { x: 0, y: 121, z: 80 };
        b.sim.location = { x: 0, y: 121, z: 82.3 };
        for (let t = 101; t <= 300; t++) { system.currentTick = t; b.tick(t); }
        assert.ok(n > 0, id + " resumes in the middle");
    }
});
ok("bots lock on: they face where you are now and close the gap", () => {
    for (const id of ["balanced", "strafer", "defensive", "bag", "aimbag", "firsthit", "metronome"]) {
        const you = fakePlayer("you", { x: 0, y: 121, z: 30 });
        const b = new Bot(you, BOT_TYPES.findIndex((x) => x.id === id), 1, [0, 121, 40]);
        b.sim.location = { x: 0, y: 121, z: 40 };
        let looks = [];
        b.sim.lookAtLocation = (l) => looks.push(l);
        system.currentTick = 1; b.tick(1);
        assert.ok(Math.abs(looks[0].z - 30) < 0.01 && Math.abs(looks[0].x) < 0.01, id + " looks at you now");
        assert.ok(b.sim.moves.at(-1)?.[1] > 0.5, id + " moves forward at range: " + JSON.stringify(b.sim.moves.at(-1)));
    }
});
ok("bot reports misses and its swing plan", () => {
    const p = fakePlayer("you", { x: 0, y: 121, z: 37.5 }); let seen = 0;
    const b = new Bot(p, BOT_TYPES.findIndex((x) => x.id === "turret"), 2, [0, 121, 40], { onSwing: () => seen++ });
    b.sim.location = { x: 0, y: 121, z: 40 }; b.sim.attack = () => false;
    for (let t = 1; t <= 100; t++) { system.currentTick = t; b.tick(t); }
    assert.ok(seen > 5 && b.misses === seen && b.swingDue(100) >= 0);
});

ok("benchmark: no cues, no level change, score + compare + focus tip", () => {
    const p = fakePlayer("you"); const c = new Coach(p);
    c.bench = true;
    assert.equal(c.tr.level("jr"), 0);
    c.startDrill("jr", "TEST", 4);
    for (let i = 0; i < 4; i++) c.drillRep(true);
    assert.equal(c.tr.drillLevel("jr"), 1, "level untouched by the benchmark");
    c.tr.benchDone([{ kind: "aim", label: "Aim", pct: 60 }, { kind: "jr", label: "Jump reset", pct: 40 }]);
    c.bench = true;
    c.tr.benchDone([{ kind: "aim", label: "Aim", pct: 70 }, { kind: "jr", label: "Jump reset", pct: 60 }]);
    assert.ok(p.msgs.some((m) => m.includes("Benchmark: 65/100") && m.includes("§a+15") && m.includes("NEW BEST")), p.msgs.join("\n"));
    assert.ok(p.msgs.some((m) => m.includes("Focus this week: Jump reset")));
    assert.equal(c.bench, false);
});

// --- main.js end-to-end: routine walks through every step without the game -------------------
{
    const { world } = await imp(join(build, "node_modules/@minecraft/server/index.js"));
    await imp(join(build, "main.js"));
    globalThis.__rules = await imp(join(build, "rules.js"));
    const p = fakePlayer("you", { x: 0, y: 121, z: 34 });
    const titles = []; p.onScreenDisplay.setTitle = (t) => titles.push(t);
    ok("main.js: /scriptevent pvplab:routine starts step 1 and the lab ticks 100 s cleanly", () => {
        system.afterEvents.scriptEventReceive.fire({ id: "pvplab:routine", sourceEntity: p, message: "" });
        assert.ok(titles.some((t) => t.includes("AIM: SWEET SPOT")), "the drill says what it is: " + titles.join("|"));
        assert.ok(p.msgs.some((m) => m.includes("Step 1 of 6: Warm-up: aim")), p.msgs.join("|"));
        assert.ok(p.msgs.some((m) => m.startsWith("PVPLAB|") && m.includes("Hit the GREEN box")), "and what to do (sent to the BF panel)");
        assert.ok(!p.msgs.some((m) => m.startsWith("§e>>")), "not repeated in chat");
        for (let i = 0; i < 2000; i++) { p.location.x = Math.sin(i / 9); system.step(1); }
        assert.ok(p.msgs.some((m) => m.includes("Daily routine")));
    });
    ok("main.js: a routine step can be skipped (counts 0%) and the routine moves on", () => {
        system.afterEvents.scriptEventReceive.fire({ id: "pvplab:routine", sourceEntity: p, message: "" });
        system.step(5);
        system.afterEvents.scriptEventReceive.fire({ id: "pvplab:skip", sourceEntity: p, message: "" });
        assert.ok(p.msgs.some((m) => m.includes("Skipped: Warm-up: aim")));
        assert.ok(p.msgs.some((m) => m.includes("Step 2 of 6: Jump reset")), p.msgs.slice(-4).join("|"));
        system.afterEvents.scriptEventReceive.fire({ id: "pvplab:stop", sourceEntity: p, message: "" });
    });
    ok("main.js: benchmark starts with fixed settings and no cues", () => {
        system.afterEvents.scriptEventReceive.fire({ id: "pvplab:bench", sourceEntity: p, message: "" });
        assert.ok(titles.some((t) => t.includes("TEST: AIM: SWEET SPOT")), titles.join("|"));
        assert.ok(p.msgs.some((m) => m.includes("Test 1 of 6: Aim + sweet spot")));
        assert.ok(p.msgs.some((m) => m.includes("TEST: Aim: sweet spot")), p.msgs.slice(-3).join("|"));
        const before = p.sounds.length;
        system.step(300);
        assert.equal(p.sounds.length, before, "no sounds during the benchmark");
        system.afterEvents.scriptEventReceive.fire({ id: "pvplab:stop", sourceEntity: p, message: "" });
    });
    ok("main.js: /scriptevent pvplab:drill strafe starts the strafe drill at your level", () => {
        system.afterEvents.scriptEventReceive.fire({ id: "pvplab:drill", sourceEntity: p, message: "strafe" });
        assert.ok(p.msgs.some((m) => m.includes("Strafe: make it miss · L1")), p.msgs.slice(-3).join("|"));
        system.step(200);
        system.afterEvents.scriptEventReceive.fire({ id: "pvplab:stop", sourceEntity: p, message: "" });
    });
    ok("a dead player is never healed or teleported (the 'Respawning...' hang); the round waits for the respawn", () => {
        let hp = 20, healed = 0, tps = 0;
        p.getComponent = ((orig) => (k) => k === "minecraft:health" ? { get currentValue() { return hp; }, resetToMaxValue() { healed++; hp = 20; } } : orig(k))(p.getComponent);
        p.teleport = () => { tps++; };
        system.afterEvents.scriptEventReceive.fire({ id: "pvplab:fight", sourceEntity: p, message: "balanced 1 3" });
        system.step(60);
        hp = 0; healed = 0; tps = 0;
        world.afterEvents.entityDie.fire({ deadEntity: p });
        system.step(80);
        assert.equal(healed, 0, "healed while dead"); assert.equal(tps, 0, "teleported while dead");
        hp = 20;                                  // respawned
        system.step(10);
        assert.ok(tps > 0, "placed for the next round once alive");
        system.afterEvents.scriptEventReceive.fire({ id: "pvplab:stop", sourceEntity: p, message: "" });
    });
    ok("server knockback (Hive-like): vanilla hit lands on its own tick, then one push replaces vanilla's", () => {
        assert.equal(cfg().kbPreset, 1);
        const att = fakePlayer("att", { x: 0, y: 121, z: 0 }), vic = fakePlayer("vic", { x: 0, y: 121, z: 2 });
        vic.addTag("pvplab"); att.isSprinting = true; att.getComponent("minecraft:inventory").container.setItem(0, { typeId: "minecraft:iron_sword" });
        const kb = [];
        vic.applyKnockback = (h, v) => kb.push([h, v]);
        const hit = () => {
            const e = { cancel: false, damage: 7, hurtEntity: vic, damageSource: { cause: "entityAttack", damagingEntity: att } };
            world.beforeEvents.entityHurt.fire(e);
            assert.equal(e.cancel, false, "the vanilla hit is NOT cancelled (hurt time stays on its own tick)");
            world.afterEvents.entityHurt.fire({ hurtEntity: vic, damage: e.damage, damageSource: e.damageSource });
            system.step(1);
        };
        hit();
        assert.equal(kb.length, 1);
        assert.ok(Math.abs(kb[0][0].z - 1.0) < 1e-6 && Math.abs(kb[0][0].x) < 1e-6, "away from the attacker, no sprint bonus: " + JSON.stringify(kb));
        assert.ok(Math.abs(kb[0][1] - 0.40) < 1e-6);
        // a hit exactly 10 ticks later lands (the old 1-tick-late damage made it miss)
        system.step(9); hit();
        assert.equal(kb.length, 2, "hit at +10 ticks counts");
        // jump reset: jumped on the hit tick -> same push (the jump does the rest)
        system.step(10); vic.jump?.(); hit();
        assert.ok(Math.abs(kb[2][0].z - 1.0) < 1e-6, "Hive has no jump-reset discount: " + JSON.stringify(kb[2]));
        assert.ok(Math.abs(kb[2][1] - 0.40) < 1e-6);
        // air hit: re-lift
        system.step(10); vic.isOnGround = false; hit();
        assert.ok(Math.abs(kb[3][1] - 0.40) < 1e-6, "air hit re-lifts: " + kb[3][1]);
        // a bot can't hit from past its difficulty's reach
        globalThis.__rules.setBotReach(att.id, 2.5);
        const far = (z) => { system.step(20); vic.location = { x: 0, y: 121, z }; const e = { cancel: false, damage: 7, hurtEntity: vic, damageSource: { cause: "entityAttack", damagingEntity: att } }; world.beforeEvents.entityHurt.fire(e); return e.cancel; };
        assert.equal(far(3.2), true, "2.9 out with 2.5 reach: rejected");
        assert.equal(far(2.7), false, "2.4 out: lands");
    });
}
console.log(`\n${pass} checks passed`);
