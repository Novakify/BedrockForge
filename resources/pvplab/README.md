# PvP Lab (practice world)

Bots + drills + a coach for Bedrock PvP practice, set up like Hive BedWars. Local worlds only.
Research behind it: `docs/pvp/` (start at 00_INDEX.md).

## Install
1. Copy `PvPLab_BP` into `com.mojang/development_behavior_packs`.
2. Create a world: **Flat** (any), **Cheats on**, Experiments: **Beta APIs** on. Behavior packs: add **PvP Lab**.
3. Join. Arenas are built in the sky automatically; you get the **PvP Lab** compass (slot 9).
4. In Bedrock Forge, turn on **PvP Coach** (Combat) for the HUD, and switch the lab's action bar text off in Rules.

## What's in it
- Arenas: flat duel pad, walled MidF box, 1-wide and 3-wide bridge lanes, mini BedWars (2 islands + mid).
- Kits: BedWars early/mid/late, MidF, boxing. You and the bot always get the same kit.
- Rules (Hive-like, all adjustable): no crits, 10-tick hurt immunity without knockback inside it, hotbar switch delay,
  vanilla or custom knockback, void deaths.
- Bots (GameTest simulated players, same reach and knockback as you): Balanced, High-CPS straightliner, Heavy strafer,
  Jump resetter, Hit selector, Defensive; difficulties Easy/Normal/Hard/Elite.
- Drills (20 reps, graded): jump reset (steady / uneven beat), hit select, combo 3+, chase, aim.
- Coach: who hit first each exchange, hit selects, jump-reset timing from your real jump key (clean / early / late, in
  ticks), knockback you actually took vs your usual, combo lengths, reach you hit from, swing accuracy, a tip per round,
  lifetime stats.
- Knockback test (menu): measures what one hit does (no input / jump / sprint-jump) with the current rules.

## Commands
`/scriptevent pvplab:menu` · `pvplab:stop` · `pvplab:kbtest` · `pvplab:build`
