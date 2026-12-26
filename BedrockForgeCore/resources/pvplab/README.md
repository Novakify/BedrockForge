# PvP Lab (practice world)

Bots + drills + a coach for Bedrock PvP practice, set up like Hive BedWars. Local worlds only.
Research behind it: `docs/pvp/` (start at 00_INDEX.md).

## Install
1. Copy `PvPLab_BP` into `com.mojang/development_behavior_packs`. With LeviLauncher that is inside the version folder:
   `...\levilauncher.exe\versions\1.26.51.01\Minecraft Bedrock\Users\Shared\games\com.mojang` (worlds: the
   `Users\<your id>` folder next to `Shared`). Restart the game after adding the pack or world: it lists them at start.
2. Use the ready-made world: unzip `PvPLab.mcworld` into `Users/<you>/games/com.mojang/minecraftWorlds/pvplab_world`
   (flat, survival, Normal, cheats on, Beta APIs on, pack attached). `install.sh` does steps 1-2 plus the DLL, with
   backups. If the game won't open that world, make one by hand: **Flat**, **Cheats on**, Experiments: **Beta APIs**
   on, Behavior packs: add **PvP Lab**.
3. Join. Arenas are built in the sky automatically; you get the **PvP Lab** compass (slot 9).
4. In Bedrock Forge, turn on **PvP Coach** (Combat) for the HUD, and switch the lab's action bar text off in Rules.

## How to train with it (the short version)
Take the **Benchmark** first (menu, 2nd button, ~8 min): the same fixed test every time, no cues, no sounds, so its
score is the honest number. Retake it once a week; the progress report charts it and the result names your weakest
skill to focus on. Then do the **Daily routine** once a day (compass, top button, ~12 min): aim, jump reset, hit select, combo, strafe, then a
3-round fight. Every skill starts with **follow-along cues**; once you hit 80% over 20 reps the cue fades, then turns
off, so the timing ends up in your hands and not on the screen. If you slip under 60% the cue comes back for a while.
Passing a drill set (80%+) levels the drill up (faster / less regular bots, up to level 5).

### The cues (all fade on their own; Rules > Follow-along cues = Off / Auto / Always)
- **Jump reset**: a count-in on the bot's real swing rhythm, *tick . . tick . . TOCK*: jump on the TOCK. The HUD beat
  bar fills to the same moment and flashes JUMP.
- **Hit select**: when their opener lands you get **NOW** + a ping: counter straight away.
- **Spacing**: hit them from too close and you get **BACK (tap S)**; otherwise a small **W-tap** prompt after your hit
  (stops showing once you W-tap 80% of the time on your own; the client reads your W/S keys for this).
- **Strafe**: standing in a straight line in range for a second shows **< STRAFE >**.
- **Aim + sweet spot**: the lab reads their real hitbox from the game (0.6 x 1.8 standing, shorter when sneaking) and
  outlines the sweet-spot box inside it (on the side facing you), which moves with the fight:
  level ground = **neck/head**, they're in the air = **legs/feet**, you're in the air = **head** (the closest part of
  their box to your eye = the most reach). Aim % = crosshair on the hitbox, Sweet % = on the sweet spot. Every hit shows
  which part you hit, next to the crosshair: green + a bell ping when it was the sweet spot, orange with where to aim
  when it wasn't. The outline fades with the cue once your Sweet % holds at 80%.
- **Sounds**: a soft chime for right, a low note for wrong, rising notes through a combo, a fanfare when a cue fades.

## What's in it
- Arenas: flat duel pad, walled MidF box, 1-wide and 3-wide bridge lanes, mini BedWars (2 islands + mid).
- Kits: BedWars early/mid/late, MidF, boxing. You and the bot always get the same kit.
- Rules (Hive-like, all adjustable): no crits, 10-tick hurt immunity without knockback inside it, hotbar switch delay,
  vanilla or custom knockback, void deaths.
- Bots (GameTest simulated players, same reach and knockback as you): Balanced, High-CPS straightliner, Heavy strafer,
  Jump resetter, Hit selector, Defensive; difficulties Easy/Normal/Hard/Elite.
- Drills (sets of 20, graded, 5 levels each): jump reset, hit select, combo 3+, aim, strafe (make a tracking bot miss),
  chase.
- Coach: who hit first each exchange, hit selects, jump-reset timing from your real jump key (clean / early / late, in
  ticks), knockback you took vs your usual, combo lengths and *why* you got comboed, who landed first after a trade,
  low-ground hits, reach you hit from, swing accuracy, W-tap % and strafe balance from your keys, a hit timeline and a
  tip per round, lifetime stats, skill % per skill.
- Knockback test (menu): measures what one hit does (no input / jump / sprint-jump) with the current rules.

## Progress report
The PvP Coach module saves every session to `BedrockForgeCore/logs/pvplab/<date>.jsonl` (module setting "Save session
log"). Make the chart page with:
`python report.py "<...>\mods\BedrockForgeCore\logs\pvplab"`  → `progress.html` in that folder.

## Commands
`/scriptevent pvplab:menu` · `pvplab:routine` · `pvplab:bench` · `pvplab:drill jr|hs|combo|aim|strafe|chase` · `pvplab:stop` ·
`pvplab:kbtest` · `pvplab:build`
