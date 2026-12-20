# 17 · Conclusions, new ideas, and the Bedrock Forge "PvP Lab" plan

## Conclusions
1. **Bedrock PvP is a timing and geometry game on a 50 ms clock.** Most popular advice is either right for the wrong reason (JR on hit 2, low ground) or wrong (feet aim gives reach, CPS multiples).
2. **The core loop for Novak:** aim at your eye line, keep 2.5–3.0 spacing, hit select, then layer JR on predictable hits. Raising CPS past 12 is the lowest-value thing he could train.
3. **Hive is its own system.** There are no crits, knockback is custom and vertical-leaning, there's an item-switch delay, and the rules are strict. The 12 [TEST-ME] items in 10 are where real knowledge can be gained, and most of them can be measured in one weekend with a friend in a custom server.
4. **Decisions beat mechanics in BedWars.** The transcripts' best fights were won on HP leads and bow pickups, not combos.

## New ideas (not in the brief)
- **"Elevation tax" as a teachable stat:** 0.18 < h < 1.62 is the band where being lower is pure advantage. Bridges, slabs and stairs all create it.
- **Rhythm reading:** hits come in about 10-tick beats. Opponents' JRs are predictions of *your* beat, so **varying your rhythm** is a defensive skill (JR bait) and nobody teaches it as basic.
- **Ping maths for JR:** the JR cue arrives with the knockback, so JR is always a prediction. Players on high ping should lean on HS and strafes rather than JR.
- **The bots as a lab:** Hive's own bot changelog is a description of good fundamentals ("sprint into their hits, ease off after landing one, push in after landing, back off after taking one"). Copy it.

## Bedrock Forge "PvP Lab": how this becomes a client feature

### Hard boundary: Hive rules (02)
On Hive, only the allowed list is OK: CPS counter, armor HUD, hitbox viewer (not through walls), toggle sprint/sneak, FOV, fullbright, cosmetics, resource packs, Auto GG. **Anything that reads the fight for you (distance numbers, combo counters, JR indicators, opponent overlays) is not on the list, so we treat it as banned on Hive.** Freelook is explicitly banned. So PvP Lab has two modes:

| Mode | Where | Features |
|---|---|---|
| **Hive-safe** (automatic on Hive / featured servers) | Hive, Hive custom servers | Only allowed modules: CPS counter (with a steadiness readout), armor HUD, hitbox viewer, toggle sprint. **Freelook, World FX extras and every analytics module are hard-disabled.** There's a "Competitive profile" for performance (13) |
| **Lab** | Local worlds, our own BDS/LeviLamina test server, servers that allow it | Everything below |

### Lab features (proposed, in order)
1. **Tick logger:** your position, velocity, input keys, swing/hit events and hurt events every tick, exported to CSV. This runs the T1–T12 tests (10) on local servers.
2. **Trainer bots** (Bedrock Forge MobAI / LeviLamina server side): a *metronome swinger* (hits every N ticks, for JR drills), *HS bot*, *strafing bot*, *runner bot* (chase drills), *jump-in bot*, configurable knockback presets (vanilla / PocketMine-style / "Hive-like" once T1–T3 have measured it).
3. **Lab HUD:** distance to target, spacing band colour (green 2.5–3.0), combo counter, JR result (displacement after the hit vs baseline), first-hit marker, elevation-tax readout.
4. **Drill runner:** the ladder from 12 as scripted drills with pass bars, logging results to a sheet per session.
5. **Replay review:** a timeline from the tick log, synced to OBS recordings (the `Videos\Studio` tooling we already have), with automatic markers: first contact, combo start/end, failed JR.
6. **Stats export** for the training sheet: first-hit %, combo lengths, JR %, hits dealt vs received.

### Build order
1 (logger) → 3 (HUD) → 2 (bots) → 4 → 5 → 6. Steps 1 and 3 work in single-player right away. Bots need the LeviLamina server side we already use for MobAI.

### Next step
If you want it, I'll draft `docs/pvp/PVPLAB_SPEC.md` and do the tick logger first, in local worlds only, so T1–T4 can run.
