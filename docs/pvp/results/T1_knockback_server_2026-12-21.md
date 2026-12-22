# T1 knockback, server-style presets (measured in game, 2026-12-21 ~01:15)

`/scriptevent pvplab:kbtest` (two simulated players on the duel pad; A hits B once; then a 5-hit combo, one hit every
10 ticks with A following 2.3 blocks behind).

| Rules | No input | Jump on the hit | 5-hit combo |
|---|---|---|---|
| Vanilla Bedrock | 2.07 blocks, peak +1.15, 10 ticks air | 2.14, +1.25, 11 | - |
| Hive-like v1 (h0.36 v0.36, damage re-applied) | 0.72, +0.96, 9 | 1.19, +1.57, 12 | heights 0/0.80/0/0.80/0 - every other hit missed |
| h0.9 v0.42, damage re-applied | 1.92, +1.25, 11 | 3.06, +1.84, 13 (jump stacked) | - |
| Vanilla hit kept, push replaced after (h0.9) | 2.99, +1.25, 11 | 1.68 | 0/0.50/1.26/2.03/2.80, peak 3.46, 21.4 blocks |
| h0.45, air 0.42/60%, cap 1.6 | 2.03, +1.25, 11 | 1.38 | 0/0.50/0.99/1.49/1.98, 11.2 blocks |
| **Final Hive-like**: h0.45 v0.42, air 0.36 at 35% sideways, cap 1.2, jump reset = vanilla push only | **2.03, +1.25, 11** | **1.07, +1.25, 11** | **0/0.50/0.44/0.39/0.33 (never lands), peak 1.46, 9.9 blocks** |

What we learned about the Script API on 1.26.51:
- `applyKnockback` SETS the vertical speed (a lift of 0 cancelled a jump) but the sideways part ADDS to what the
  entity already has (h 0.9 gave 2.99 blocks once vanilla's own push stayed in).
- Re-applying the damage a tick late (to cancel vanilla knockback) moves the 10-tick hurt timer, so a hit right at the
  end of hurt time then misses. Keep the vanilla hit; only replace the push.

Hive's own numbers are not published; this preset is tuned to the description (a bit less sideways, more lift than
vanilla, combos keep them up) and is adjustable in Rules -> Knockback -> Custom or `/scriptevent pvplab:kb <h> <v> [air] [sprint]`.

## Correction (same day, from Fernando's 18:39 session log)

Every number above is bot-on-bot and did NOT match a real player. On his client the "final" preset (h 0.45) pushed him
about 0.9 blocks on a plain hit (bots: 2.03) and a clean jump reset moved him forward (-0.54). On a client the scripted push replaces
vanilla's sideways speed; on a simulated player it added to it. With half of vanilla's knockback he never left the
bot's range, which also read as "the bot has way too much reach".

Changed: velocity is cleared before the push (bots now behave like the client), Hive-like is h 0.90 / jump reset x0.5 /
air hits x0.8, and bots have a hard reach limit (Easy 2.5, Normal 2.7, Hard 2.85, Elite 3.0).
**Not yet measured in game.** `pvplab:kbtest` now ends with a bot hitting YOU three times: that line is the one to tune by.
Still no measured Hive reference: Hive publishes no numbers.
