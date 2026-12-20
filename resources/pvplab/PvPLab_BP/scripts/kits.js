// Kits that match Hive BedWars gear tiers (and a MidF kit). Same kit for you and the bot, so only skill differs.
import { ItemStack, EquipmentSlot, EntityComponentTypes } from "@minecraft/server";

const ARMOR = {
    leather: ["leather_helmet", "leather_chestplate", "leather_leggings", "leather_boots"],
    // which pieces each Hive tier really gives: TEST-ME (check the shop). Full sets here.
    chain:   ["chainmail_helmet", "chainmail_chestplate", "chainmail_leggings", "chainmail_boots"],
    iron:    ["iron_helmet", "iron_chestplate", "iron_leggings", "iron_boots"],
    full_diamond: ["diamond_helmet", "diamond_chestplate", "diamond_leggings", "diamond_boots"],
};

export const KITS = [
    { name: "BedWars early (stone sword, leather)", sword: "stone_sword", armor: "leather", blocks: 64, bow: false, gapples: 0 },
    { name: "BedWars mid (iron sword, chain)",      sword: "iron_sword",  armor: "chain",   blocks: 64, bow: true,  gapples: 1 },
    { name: "BedWars late (diamond sword, iron)",   sword: "diamond_sword", armor: "iron",  blocks: 64, bow: true,  gapples: 2 },
    { name: "MidF (diamond sword, full diamond)",   sword: "diamond_sword", armor: "full_diamond", blocks: 0, bow: false, gapples: 0 },
    { name: "Boxing (fists, no armor)",             sword: null, armor: null, blocks: 0, bow: false, gapples: 0 },
];

const SLOTS = [EquipmentSlot.Head, EquipmentSlot.Chest, EquipmentSlot.Legs, EquipmentSlot.Feet];

/** @param {import("@minecraft/server").Player} p  @param {number} idx */
export function giveKit(p, idx, keepMenu = true) {
    const k = KITS[idx] ?? KITS[0];
    const inv = p.getComponent(EntityComponentTypes.Inventory)?.container;
    const eq = p.getComponent(EntityComponentTypes.Equippable);
    if (!inv) return;
    inv.clearAll();
    if (k.sword) inv.setItem(0, new ItemStack(k.sword, 1));
    if (k.blocks) inv.setItem(1, new ItemStack("minecraft:white_wool", k.blocks));
    if (k.bow) { inv.setItem(2, new ItemStack("minecraft:bow", 1)); inv.setItem(9, new ItemStack("minecraft:arrow", 16)); }
    if (k.gapples) inv.setItem(4, new ItemStack("minecraft:golden_apple", k.gapples));
    if (keepMenu) inv.setItem(8, menuItem());
    if (eq) {
        const set = k.armor ? ARMOR[k.armor] : [null, null, null, null];
        for (let i = 0; i < 4; i++) {
            try { eq.setEquipment(SLOTS[i], set[i] ? new ItemStack(set[i], 1) : undefined); } catch { }
        }
    }
    try { p.selectedSlotIndex = 0; } catch { }
    p.addEffect("saturation", 20 * 60 * 60, { amplifier: 10, showParticles: false });   // no hunger: sprint is never blocked
}

export function menuItem() {
    const it = new ItemStack("minecraft:compass", 1);
    it.nameTag = "§ePvP Lab";
    it.setLore(["§7Use: open the PvP Lab menu"]);
    return it;
}
