# 10 · Unresolved questions  ·  11 · Controlled test procedures

## 10. Open questions (by priority)
1. Hive's horizontal and vertical knockback per hit (vs vanilla 0.4 / 0.4).
2. Does a hit during i-frames add knockback on Hive?
3. Does attacker sprint state (W-tap / sprint reset) change outgoing knockback on Hive?
4. How wide is the jump-reset window on Hive, and is the mechanism the Java one (+0.2 sprint-jump)?
5. Hive's server reach tolerance and lag compensation.
6. How long is the item-switch delay?
7. Hive's damage values for swords and armour tiers.
8. Snowballs ignoring i-frames, and pearl cooldown (forum claims).
9. Whether block-under reset (03 §4 A) beats a plain air strafe.
10. Whether counter-strafing gives results comparable to a JR.
11. How Season 5 items (Lasso, Spring, Rocket Boots) interact with combos.
12. Sneak hitbox and eye height on the current Bedrock version.

## 11. How to test (legitimate only)
**Where:** a Hive custom server (`/cs`, BedWars, flat map, both players with the same kit) with a consenting friend or Hive bots. For pure vanilla physics, a local world. **Never** use packet tools, lag switches, macros or anticheat probing on public servers.

**General protocol**
- Record both players' screens at 60–120 fps with a key overlay (Bedrock Forge key log, 17). Note the version, map, kit, ping (natural only), fps and input device.
- **Alternate** the conditions you're comparing (A B A B…), never A×20 then B×20, so warm-up and fatigue even out.
- At least 20 reps per condition per session, across 2+ sessions and 2+ partners if possible.
- Measure **position, not feel**: Bedrock Forge can log your coordinates every tick (17). Otherwise use block markers on the floor and count blocks travelled in the recording.
- Report the median, the spread, and failures. Not highlight clips.

| Test | Setup | Measure | Expected if the theory holds |
|---|---|---|---|
| T1 Knockback baseline | A hits a standing B, one hit, B no input | B's horizontal and vertical displacement, airtime (ticks) | Hive values vs vanilla (0.4/0.4, about 11 ticks) |
| T2 Hits during i-frames | A double-clicks within 2 ticks vs single click | B's displacement | Same = no i-frame knockback (PocketMine-like); more = vanilla-like |
| T3 Sprint reset | A hits while sprinting / after a W-tap / standing still | B's displacement | Different = sprint knockback exists on Hive |
| T4 JR window | B taps space at −3…+3 ticks around the hit (key log timestamps) | B's displacement | A V-shaped curve; the bottom is the window |
| T5 JR sprint vs no sprint | B JRs facing A sprinting vs standing | B's displacement | Sprinting should save about 1.5 blocks if +0.2 applies |
| T6 Aim height | A hits B from 2.6–3.1 blocks aiming at head / chest / waist / feet | Hit rate per distance | Chest/neck reach the furthest; feet the shortest |
| T7 Elevation | B on +1 block, A below, both swinging at max range | Hit rate per player | A (lower) out-reaches B |
| T8 CPS bands | A at 6 / 10 / 14 CPS on a strafing bot | Damaging hits per 10 s, miss rate | A plateau after about 10 CPS |
| T9 Switch delay | Sword → blocks → sword, hit as soon as possible | Time to the first registered action (key log vs hurt sound) | Length of the delay |
| T10 Block-under reset | B gets combo'd and tries block-under vs air strafe | Combo length afterwards | Block-under is shorter? |
| T11 Strafe vs straightline | First-hit rate and damage trade | Per partner skill level | — |
| T12 Ping | A friend from another region (their natural ping) | Repeat T4 and T8 | The JR window shifts later; CPS matters more? |

Log the results in `docs/pvp/results/` (one CSV per test) so the guide can move from [TEST-ME] to [EXPERIMENTAL].
