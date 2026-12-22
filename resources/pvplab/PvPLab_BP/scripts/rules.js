// Hive-like combat rules on top of vanilla Bedrock: i-frames without knockback, no crits, a hotbar-switch delay,
// optional custom knockback, void deaths. Every value is in config.js so you can match what you feel on Hive.
import { world, system, EntityDamageCause } from "@minecraft/server";
import { cfg } from "./config.js";
import { Y } from "./arena.js";

const SWORD_DMG = { wooden_sword: 5, golden_sword: 5, stone_sword: 6, copper_sword: 6, iron_sword: 7, diamond_sword: 8, netherite_sword: 9 };
const lastDamaged = new Map();   // entity id -> tick it last took melee damage
const lastSwitch = new Map();    // player id -> tick of the last hotbar change

export function heldBase(attacker) {
    try {
        const it = attacker.getComponent("minecraft:inventory")?.container?.getItem(attacker.selectedSlotIndex);
        if (!it) return 1;
        const id = it.typeId.replace("minecraft:", "");
        return SWORD_DMG[id] ?? 1;
    } catch { return 1; }
}

// Knockback presets. Hive doesn't publish its numbers; these are tuned by feel like the Hive-KB add-ons do (they all
// cancel vanilla and apply their own push), and Fernando fine-tunes them in Rules -> Knockback.
// h = horizontal push, v = vertical lift, sprint = extra horizontal when the attacker sprint-hits (what W-tapping
// resets), air = vertical lift on a target that is already in the air (keeps a combo "picked up" instead of
// slamming them down or launching them).
export const KB_PRESETS = [
    { name: "Vanilla Bedrock" },
    // Bot-on-bot (kbtest): vanilla 2.07 blocks / +1.15 / 10 ticks; h 0.9 v 0.42 with velocity cleared first 1.92 / +1.25 / 11.
    // On the REAL player (Fernando's session log 2026-12-21 18:39) h 0.45 only pushed ~0.9 blocks and jr 0 let him walk
    // forward (-0.54): on a client the push replaces vanilla's, on a bot it added to it. So: clear first, one h for both.
    // jr / airH / sprint here are NOT measured yet with the cleared push - run kbtest.
    { name: "Hive-like (server KB)", h: 0.90, v: 0.42, sprint: 0.12, air: 0.36, airH: 0.8, cap: 1.2, jr: 0.5 },
    { name: "Combo-friendly (easier to keep them up)", h: 0.72, v: 0.42, sprint: 0.08, air: 0.38, airH: 0.7, cap: 1.2, jr: 0.5 },
    { name: "Custom (sliders)" },
];
export function kbValues(c) {
    if (!c.kbPreset) return null;
    if (c.kbPreset === 3) return { h: c.kbH, v: c.kbV, sprint: c.kbSprint, air: c.kbAir, airH: 0.8, cap: 1.2, jr: 0.5 };
    return KB_PRESETS[c.kbPreset] ?? KB_PRESETS[1];
}
// last tick each entity pressed jump (players: the jump button; bots and tests call noteJump themselves)
const lastJump = new Map();
export function noteJump(en) { try { lastJump.set(en.id, system.currentTick); } catch { } }
const botReach = new Map();   // simulated player id -> farthest edge distance it may hit from (its difficulty)
export function setBotReach(id, r) { botReach.set(id, r); }
const pendingHit = new Map();   // victim id -> { air, sprint } as the hit saw it

// blocks between an entity's feet and the ground under it (0 on the ground, 5 = nothing found)
function heightAboveGround(en) {
    try {
        const l = en.location;
        for (let d = 0; d < 5; d++) {
            const b = en.dimension.getBlock({ x: Math.floor(l.x), y: Math.floor(l.y - d - 0.01), z: Math.floor(l.z) });
            if (b && !b.isAir) return Math.max(0, l.y - Math.floor(l.y - d - 0.01) - 1);
        }
    } catch { }
    return 5;
}

// Server-style push. The vanilla hit (damage + hurt time) lands on its own tick - re-applying the damage a tick late
// (first version) moved the hurt timer and made every other hit of a 10-tick combo miss (measured 2026-12-21:
// heights 0/0.8/0/0.8/0, 3 of 5 hits). Only the push is replaced, the tick after: applyKnockback SETS the velocity.
// at = what the hit saw on its own tick (grounded? sprinting?), t = that tick.
function serverPush(victim, att, kb, at, t) {
    const dx = victim.location.x - att.location.x, dz = victim.location.z - att.location.z;
    const len = Math.hypot(dx, dz) || 1;
    // JUMP RESET: on the ground when hit and jumped within a tick or two of it -> much less push, the jump is the lift
    const j = lastJump.get(victim.id);
    const jumped = !at.air && j !== undefined && j >= t - 2 && j <= t + 1;
    const h = (kb.h + (at.sprint ? kb.sprint : 0)) * (jumped ? kb.jr ?? 0.5 : 1) * (at.air ? kb.airH ?? 1 : 1);
    // Bedrock: a hit on someone in the air sends them further up. Practice servers re-set that lift every hit (the
    // combo keeps them up) and stop adding height past a cap, so a long combo hovers instead of launching them away.
    let lift = jumped ? 0.42 : at.air ? kb.air : kb.v;
    if (at.air && kb.cap && heightAboveGround(victim) > kb.cap) lift = 0.12;
    // bots keep vanilla's sideways speed under ours unless it's cleared; players refuse this call and replace it anyway
    try { victim.clearVelocity(); } catch { }
    try { victim.applyKnockback({ x: (dx / len) * h, z: (dz / len) * h }, lift); } catch { }
}

export function installRules(onHit) {
    world.afterEvents.playerButtonInput.subscribe((e) => { if (e.button === "Jump" && e.newButtonState === "Pressed") noteJump(e.player); });
    world.afterEvents.playerHotbarSelectedSlotChange.subscribe((e) => lastSwitch.set(e.player.id, system.currentTick));

    world.beforeEvents.entityHurt.subscribe((e) => {
        if (e.damageSource.cause !== EntityDamageCause.entityAttack) return;
        const victim = e.hurtEntity, att = e.damageSource.damagingEntity;
        if (!victim.hasTag("pvplab") || !att) return;
        const c = cfg(), t = system.currentTick;
        // a bot can't land a hit from beyond its difficulty's reach (0.1 slack: both moved since it decided to swing)
        const br = botReach.get(att.id);
        if (br !== undefined) {
            const d = Math.hypot(victim.location.x - att.location.x, victim.location.z - att.location.z) - 0.3;
            if (d > br + 0.1) { e.cancel = true; return; }
        }
        // hotbar switch delay: an attack right after changing slot doesn't count
        const sw = lastSwitch.get(att.id);
        if (sw !== undefined && t - sw < c.switchDelay) { e.cancel = true; return; }
        // i-frames: no damage AND no knockback inside the window (PocketMine-style). iframeKB=true = vanilla behaviour
        const last = lastDamaged.get(victim.id);
        if (last !== undefined && t - last < c.iframes && !c.iframeKB) { e.cancel = true; return; }
        // no crits: cut a falling-hit bonus back to the weapon's base damage
        if (c.noCrits && att.typeId === "minecraft:player") {
            const base = heldBase(att);
            let strength = false;
            try { strength = !!att.getEffect("strength"); } catch { }
            if (!strength && e.damage > base + 0.01) e.damage = base;
        }
        // server-style knockback: remember what the hit sees now (grounded? sprinting?) for the push after it
        if (kbValues(c)) {
            const at = { air: false, sprint: false };
            try { at.air = !victim.isOnGround; } catch { }
            try { at.sprint = !!att.isSprinting; } catch { }
            pendingHit.set(victim.id, at);
        }
    });

    world.afterEvents.entityHurt.subscribe((e) => {
        if (e.damageSource.cause !== EntityDamageCause.entityAttack) return;
        const victim = e.hurtEntity, att = e.damageSource.damagingEntity;
        if (!victim.hasTag("pvplab") || !att) return;
        const t = system.currentTick;
        lastDamaged.set(victim.id, t);
        const kb = kbValues(cfg()), at = pendingHit.get(victim.id);
        pendingHit.delete(victim.id);
        if (kb && at) system.run(() => { if (victim.isValid && att.isValid) serverPush(victim, att, kb, at, t); });
        onHit(att, victim, t);
    });
}

// Falling below the arena = void death (like Hive islands)
export function voidCheck(entities) {
    const floor = Y - cfg().voidDepth;
    for (const en of entities) {
        try { if (en.isValid && en.location.y < floor) en.kill(); } catch { }
    }
}
