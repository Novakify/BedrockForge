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
    { name: "Hive-like (server KB)", h: 0.36, v: 0.36, sprint: 0.10, air: 0.40, cap: 2.6 },
    { name: "Combo-friendly (easier to keep them up)", h: 0.30, v: 0.34, sprint: 0.06, air: 0.40, cap: 2.2 },
    { name: "Custom (sliders)" },
];
export function kbValues(c) {
    if (!c.kbPreset) return null;
    if (c.kbPreset === 3) return { h: c.kbH, v: c.kbV, sprint: c.kbSprint, air: c.kbAir, cap: 2.6 };
    return KB_PRESETS[c.kbPreset] ?? KB_PRESETS[1];
}
const serverHit = new Map();   // victim id -> attacker of the hit we re-applied (so its hurt event still counts)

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

// one server-style hit: the damage without vanilla's knockback, then our own push from the attacker
function applyServerHit(victim, att, dmg, kb) {
    let wasAir = false, sprinting = false;
    try { wasAir = !victim.isOnGround; } catch { }
    try { sprinting = !!att.isSprinting; } catch { }
    const dx = victim.location.x - att.location.x, dz = victim.location.z - att.location.z;
    const len = Math.hypot(dx, dz) || 1;
    const h = kb.h + (sprinting ? kb.sprint : 0);
    serverHit.set(victim.id, att);
    try { victim.applyDamage(dmg, { cause: EntityDamageCause.entityAttack }); } catch { }   // no damagingEntity = no vanilla knockback
    serverHit.delete(victim.id);
    try { victim.clearVelocity?.(); } catch { }   // (players may refuse it: then the push still replaces the lift)
    // Bedrock: a hit on someone in the air sends them further up. Practice servers re-set that lift every hit (the
    // combo keeps them up) and stop adding height past a cap, so a long combo hovers instead of launching them away.
    let lift = wasAir ? kb.air : kb.v;
    if (wasAir && kb.cap && heightAboveGround(victim) > kb.cap) lift = 0.12;
    try { victim.applyKnockback({ x: (dx / len) * h, z: (dz / len) * h }, lift); } catch { }
}

export function installRules(onHit) {
    world.afterEvents.playerHotbarSelectedSlotChange.subscribe((e) => lastSwitch.set(e.player.id, system.currentTick));

    world.beforeEvents.entityHurt.subscribe((e) => {
        if (e.damageSource.cause !== EntityDamageCause.entityAttack) return;
        const victim = e.hurtEntity, att = e.damageSource.damagingEntity;
        if (!victim.hasTag("pvplab") || !att) return;
        const c = cfg(), t = system.currentTick;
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
        // server-style knockback: cancel the vanilla hit (and its push), re-apply the damage and our own push
        const kb = kbValues(c);
        if (kb) {
            const dmg = e.damage;
            e.cancel = true;
            system.run(() => { if (victim.isValid && att.isValid) applyServerHit(victim, att, dmg, kb); });
        }
    });

    world.afterEvents.entityHurt.subscribe((e) => {
        if (e.damageSource.cause !== EntityDamageCause.entityAttack) return;
        const victim = e.hurtEntity;
        const att = e.damageSource.damagingEntity ?? serverHit.get(victim.id);
        if (!victim.hasTag("pvplab") || !att) return;
        const t = system.currentTick;
        lastDamaged.set(victim.id, t);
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
