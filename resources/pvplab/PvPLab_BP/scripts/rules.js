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
    });

    world.afterEvents.entityHurt.subscribe((e) => {
        if (e.damageSource.cause !== EntityDamageCause.entityAttack) return;
        const victim = e.hurtEntity, att = e.damageSource.damagingEntity;
        if (!victim.hasTag("pvplab") || !att) return;
        const c = cfg(), t = system.currentTick;
        lastDamaged.set(victim.id, t);
        if (c.kbPreset === 1) {
            const dx = victim.location.x - att.location.x, dz = victim.location.z - att.location.z;
            const len = Math.hypot(dx, dz) || 1;
            try { victim.applyKnockback({ x: (dx / len) * c.kbH, z: (dz / len) * c.kbH }, c.kbV); } catch { }
        }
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
