# PvP Lab: Bedrock / Hive PvP research package

Started 2026-12-20 for Novak. This is a research project that will later feed a **PvP Lab** module in the Bedrock Forge client (see 17). It covers legitimate keyboard-and-mouse PvP only: no reach, aim assist, autoclicker or anticheat bypass.

## How to read the evidence tags

Every claim in this package carries one of these tags:

| Tag | Meaning |
|---|---|
| **[CONFIRMED-VANILLA]** | Vanilla Bedrock behaviour from Mojang data, the Minecraft Wiki, or open-source server code that copies vanilla |
| **[CONFIRMED-HIVE]** | The Hive's own docs, changelogs or staff posts |
| **[DERIVED]** | Worked out from confirmed numbers with maths or simulation. The maths is shown, but the input numbers may differ on Hive |
| **[EXPERIMENTAL]** | Shown by a controlled test (none run yet; see 11) |
| **[PLAYER-OBS]** | What experienced players consistently report |
| **[THEORY]** | A community explanation without proof |
| **[OUTDATED]** | Was true once, or true on another server or edition |
| **[MYTH]** | Contradicted by the mechanics or the evidence |
| **[TEST-ME]** | Needs a controlled test before we trust it |

Confidence levels: **High** (would bet on it), **Med** (likely, not proven on Hive), **Low** (plausible guess).

## Contents

| # | File | What it is |
|---|---|---|
| 01 | [01_MECHANICS_ENCYCLOPEDIA.md](01_MECHANICS_ENCYCLOPEDIA.md) | Ticks, i-frames, knockback maths, physics, networking, hitboxes |
| 02 | [02_HIVE_REPORT.md](02_HIVE_REPORT.md) | What's known about Hive combat, rules, items, practice tools |
| 03 | [03_TECHNIQUE_GUIDE.md](03_TECHNIQUE_GUIDE.md) | Every technique in the same template: definition, mechanics, execution, timing, pros and cons, counters, mistakes, drills, evidence, confidence |
| 04 | [04_MIDF_GUIDE.md](04_MIDF_GUIDE.md) | MidF (midfight) research |
| 05 | [05_AIM_REACH_SPACING.md](05_AIM_REACH_SPACING.md) | Reach geometry, where to aim, spacing |
| 06 | [06_BEDWARS_STRATEGY.md](06_BEDWARS_STRATEGY.md) | Fights in real BedWars games: rushes, bridges, bed defence, outnumbered fights |
| 07 | [07_OPPONENT_COUNTERPLAY.md](07_OPPONENT_COUNTERPLAY.md) | 15 opponent types and how to beat each |
| 08 | [08_DIAGRAMS.md](08_DIAGRAMS.md) | Diagrams (SVGs in `img/`) |
| 09 | [09_MYTH_VS_FACT.md](09_MYTH_VS_FACT.md) | Myth vs fact |
| 10 | [10_OPEN_QUESTIONS_AND_TESTS.md](10_OPEN_QUESTIONS_AND_TESTS.md) | Unresolved questions (10) and controlled test procedures (11) |
| 12 | [12_ROADMAP_AND_TRAINING.md](12_ROADMAP_AND_TRAINING.md) | Skill roadmap and personal training program with 7/30/90-day plans |
| 13 | [13_PERFORMANCE_AND_SETTINGS.md](13_PERFORMANCE_AND_SETTINGS.md) | Ping, FPS, mouse and Windows settings for an RTX 4060 PC: what helps and what's placebo |
| 14 | [14_CHEAT_SHEET.md](14_CHEAT_SHEET.md) | One-page reference to keep open while practising |
| 15 | [15_BIBLIOGRAPHY_AND_RESOURCES.md](15_BIBLIOGRAPHY_AND_RESOURCES.md) | Sources (15) and creators, videos and servers (16) |
| 17 | [17_CONCLUSIONS_AND_CLIENT_PLAN.md](17_CONCLUSIONS_AND_CLIENT_PLAN.md) | Conclusions, new ideas, and how this becomes a Bedrock Forge feature |
| 18 | [18_TRANSCRIPT_REVIEW.md](18_TRANSCRIPT_REVIEW.md) | Claim-by-claim review of the YouTube tutorial transcripts Novak supplied |
| 19 | [19_CROSS_REFERENCE.md](19_CROSS_REFERENCE.md) | Final pass: this package checked against the ChatGPT research doc |

## The five ideas everything else hangs on

1. **Damage runs on a clock, not on clicks.** A player can only be damaged about every 10 ticks (0.5 s). CPS only decides how soon after that window opens your next click lands. Going from 10 to 16 CPS saves about 19 ms on average, which is under half a tick. Aim, spacing and timing matter far more. (01 §2)
2. **You can't react to a hit fast enough to jump-reset it, so you predict it.** By the time your screen shows a hit, the moment to jump has passed. Good jump resets come from reading the opponent's hit rhythm. This is also the real reason behind the "jump on the 2nd hit" rule: the 2nd hit's timing is predictable from the 1st. (03 §1)
3. **Aiming at the feet does not give more reach on flat ground; it gives less.** Reach is measured from your eye. A ray aimed at the feet travels further (2.53 blocks of horizontal reach instead of 3.0). Low aim seems to help for other reasons: you track better while they are launched upwards, and their hitbox rises into your crosshair. (05)
4. **Low ground is a real geometric edge.** If you stand 0.2 to 1.6 blocks lower, you keep your full 3-block reach to them, while they lose reach to you (about 2.89 blocks of horizontal reach at one block of height difference). This explains why jump resets, hit selects and "low ground" all feel strong. (05 §3)
5. **Hive runs its own combat code.** Vanilla numbers are where to start, not the final answer. Hive has no critical hits, its own knockback, and a 10 ms debounce rule. Anything marked [TEST-ME] gets checked in a Hive custom server before we teach it as fact. (02)
