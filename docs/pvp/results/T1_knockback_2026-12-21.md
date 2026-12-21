# T1 - what one hit does (measured in game, 2026-12-21)

PvP Lab `pvplab:kbtest`, Minecraft Bedrock 1.26.51 (LeviLauncher), local world, PvP Lab rules = vanilla knockback,
10-tick i-frames. Two GameTest simulated players on the duel pad: A hits B once with the MidF kit (diamond sword).
B's displacement along the hit axis over 24 ticks.

| Run | Pushed | Peak rise | Airborne |
|---|---|---|---|
| No input | 2.07 blocks | +1.15 | 10 ticks |
| Jump on the hit tick | 2.14 blocks | +1.25 | 11 ticks |
| Sprint-jump toward A on the hit | -4.67 blocks (toward A) | +1.25 | 11 ticks |

Reading it
- A plain jump on the hit does NOT shrink knockback (2.14 vs 2.07): the jump only adds height. The "jump reset" gain on
  Bedrock is the sprint-jump boost toward the attacker cancelling the push (docs/pvp/03 + 09: confirmed).
- Airborne 10-11 ticks matches the 0.4 launch estimate (docs/pvp/01: 11 ticks).
- The sprint-jump number includes B's 6-tick run-up before the hit, so it overstates the cancel; a clean T5 run needs B
  to start the sprint-jump on the hit tick from standing (next test).
- Peak rise is measured at the feet against the start height; treat it as relative between runs, not absolute.
