// Practice arenas, built from code in the sky (y = 120) so falling off = void, like Hive islands.
// Original layouts (not copies of Hive maps): a flat duel pad, a walled MidF box, bridge lanes and a mini BedWars layout.
import { world, system, BlockVolume } from "@minecraft/server";

export const Y = 120;

// Each arena: where it is, where you and the bot start, and how to build it.
export const ARENAS = [
    { id: "duel",   name: "Duel pad (flat, open edges)", you: [0, Y + 1, 34], bot: [0, Y + 1, 46],
      build: (d) => { fill(d, [-12, Y, 28], [12, Y, 52], "minecraft:smooth_stone"); stripe(d, 0, 28, 52); } },
    { id: "midf",   name: "MidF box (walled)", you: [0, Y + 1, 80], bot: [0, Y + 1, 92],
      inner: { x0: -11, x1: 11, z0: 75, z1: 97 },   // 4 blocks clear of every wall (drills hold here)
      build: (d) => {
          fill(d, [-15, Y, 71], [15, Y, 101], "minecraft:polished_andesite");
          wall(d, -16, 70, 16, 102, "minecraft:glass", 4);
      } },
    { id: "bridge1", name: "Bridge lane (1 wide)", you: [40, Y + 1, -14], bot: [40, Y + 1, 14],
      build: (d) => { fill(d, [40, Y, -20], [40, Y, 20], "minecraft:sandstone"); fill(d, [38, Y, -24], [42, Y, -20], "minecraft:sandstone"); fill(d, [38, Y, 20], [42, Y, 24], "minecraft:sandstone"); } },
    { id: "bridge3", name: "Bridge lane (3 wide)", you: [56, Y + 1, -14], bot: [56, Y + 1, 14],
      build: (d) => { fill(d, [55, Y, -20], [57, Y, 20], "minecraft:sandstone"); } },
    { id: "bedwars", name: "Mini BedWars (2 islands + mid)", you: [90, Y + 1, -24], bot: [90, Y + 1, 64],
      build: (d) => {
          island(d, 90, -28, "minecraft:blue_wool");
          island(d, 90, 68, "minecraft:red_wool");
          fill(d, [84, Y, 14], [96, Y, 26], "minecraft:end_stone");            // mid
          fill(d, [87, Y + 1, 17], [87, Y + 2, 17], "minecraft:end_stone");    // a few pillars to use as terrain
          fill(d, [93, Y + 1, 23], [93, Y + 1, 23], "minecraft:end_stone");
          fill(d, [90, Y, -22], [90, Y, 13], "minecraft:white_wool");          // bridges (1 wide, like a rush)
          fill(d, [90, Y, 27], [90, Y, 62], "minecraft:white_wool");
      } },
];

export const LOBBY = [0, Y + 1, 0];

function fill(dim, a, b, block) {
    try { dim.fillBlocks(new BlockVolume({ x: a[0], y: a[1], z: a[2] }, { x: b[0], y: b[1], z: b[2] }), block); }
    catch (e) { console.warn(`[PvPLab] fill failed ${a} ${b}: ${e}`); }
}
function wall(dim, x0, z0, x1, z1, block, h) {
    fill(dim, [x0, Y, z0], [x1, Y + h, z0], block);
    fill(dim, [x0, Y, z1], [x1, Y + h, z1], block);
    fill(dim, [x0, Y, z0], [x0, Y + h, z1], block);
    fill(dim, [x1, Y, z0], [x1, Y + h, z1], block);
}
function stripe(dim, x, z0, z1) { fill(dim, [x, Y, z0], [x, Y, z1], "minecraft:white_concrete"); }  // a centre line: helps you read distance
function island(dim, cx, cz, wool) {
    fill(dim, [cx - 5, Y, cz - 5], [cx + 5, Y, cz + 5], "minecraft:grass_block");
    fill(dim, [cx - 1, Y + 1, cz - 1], [cx + 1, Y + 1, cz - 1], wool);          // a "bed" marker
}

// Build the lobby + every arena once. Chunks must be loaded: we keep a ticking area over the build zone.
export function buildAll(player) {
    const dim = player.dimension;
    try { dim.runCommand("tickingarea add -20 100 -40 110 140 110 pvplab true"); } catch { }
    for (const cmd of ["gamerule keepinventory true", "gamerule doimmediaterespawn true", "gamerule dodaylightcycle false",
                       "gamerule doweathercycle false", "time set noon", "gamerule domobspawning false", "gamerule showcoordinates true"]) {
        try { dim.runCommand(cmd); } catch { }
    }
    player.teleport({ x: LOBBY[0] + 0.5, y: LOBBY[1] + 1, z: LOBBY[2] + 0.5 });
    player.sendMessage("§7[PvP Lab] Building arenas...");
    system.runTimeout(() => {
        fill(dim, [-4, Y, -4], [4, Y, 4], "minecraft:quartz_block");
        for (const a of ARENAS) a.build(dim);
        world.setDynamicProperty("pvplab:built", 2);
        player.sendMessage("§a[PvP Lab] Arenas ready. Use the §ePvP Lab§a compass (or §e/scriptevent pvplab:menu§a).");
    }, 60);
}
