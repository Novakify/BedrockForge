# Hive knockback, measured (2026-12-21 23:00-23:59)

Source: `logs/pvplab/kb_ref.jsonl`, Fernando's own movement around 201 usable hits he took on Hive BedWars.

**Rule: every hit sets your velocity to 0.40 blocks/tick away from the attacker and 0.40 up.**
- Same on the ground and in the air. No sprint bonus (one tight cluster at 0.40), no carry-over of your own speed
  (slope -0.05), no height cap seen, nothing special for jump resets.
- Next hit can land 10 ticks later (most repeat hits came at 10-12).
- Lab units: `applyKnockback` h 1.0 = 0.40 blocks/tick, v 0.40 = 0.40.

Check in the lab with the "Hive (measured)" preset, same recorder, standing still, blocks pushed per tick:

| | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|---|---|---|---|---|---|---|---|---|
| Hive | 0.41 | 0.63 | 0.82 | 1.00 | 1.16 | 1.31 | 1.45 | 1.57 |
| Lab | 0.40 | 0.62 | 0.82 | 1.00 | 1.16 | 1.31 | 1.45 | 1.57 |

Rise is identical (0.40 / 0.71 / 0.94 / 1.09 / 1.15). Holding W into the attacker: Hive peaks at 0.70 back, lab 0.56-0.99
(mostly ~0.84): small position corrections in a local world. Full push hands-off 2.05 blocks.

Not measured: the knockback he GIVES on Hive (assumed the same rule), modes other than BedWars.
