# 15 · Bibliography  ·  16 · Creators and resources

Read on 2026-12-20. "Rel." is reliability: H = high, M = medium, L = low.

## Primary and official
| Source | Date | Used for | Rel. |
|---|---|---|---|
| PocketMine-MP source, `src/entity/Living.php` (knockBack, attackTime, damage modifiers), `src/player/Player.php` (attackEntity, crits, reach check), `src/entity/Human.php` (size 1.8 × 0.6, eye 1.62). https://github.com/pmmp/PocketMine-MP (commit 6a7cc02) | Jul 2026 | Knockback formula, i-frames, crits, hitbox | H (open-source copy of vanilla Bedrock, not Hive) |
| Minecraft Wiki, Knockback (mechanic) (stored copy) https://wiki.ronlab.site/content/minecraftwiki_en_all_maxi_2025-11/Knockback_(mechanic) | Nov 2025 | Bedrock airborne / i-frame knockback differences, resistance | H |
| Minecraft Wiki, Interaction range https://wiki.ronlab.site/content/minecraftwiki_en_all_maxi_2025-11/Reach | Nov 2025 | 3-block entity reach, touch 6 | H |
| Minecraft Wiki, Tutorial: PvP (Bedrock) https://wiki.ronlab.site/content/minecraftwiki_en_all_maxi_2025-11/Tutorial%3APvP_(Bedrock_Edition) | Nov 2025 | Term definitions, sword damage | M–H |
| Mojang MC-272128 (jump reset), https://bugs-legacy.mojang.com/browse/MC-272128 | 2024 (1.20.6) | JR = "vertical instead of horizontal knockback", also affects Bedrock | M |
| Mojang MCPE-189080, MCPE-232704, MCPE-142933, BDS-18632, BDS-3051 (server-authoritative movement docs) | 2023–2026 | Vanilla knockback during i-frames, prediction and correction, rubber-banding | M |
| Hive: Allowed and denied modifications https://support.playhive.com/allowed-and-denied-mods/ | updated 6 Jul 2026 | Rules, debounce 10 ms, freelook banned | H |
| Hive: Custom servers https://support.playhive.com/custom-servers/ · Hive Ultimate https://support.playhive.com/ultimate | 2026 | Practice labs | H |
| Hive changelog, BedWars Season 5 https://updates.playhive.com/changelog/bedwars-season-5 | 4 Sep 2026 | Items, bounties, gapple nerf | H |
| Hive changelog, Custom Server Bots Update 1 / 3 https://updates.playhive.com/changelog/bedwars-custom-server-bots-update-1 · …-update-3 | 25 & 28 Sep 2026 | Item-switch delay "just like players", how good movement looks | H |
| Hive changelog, Mid-Season Mini Patch https://updates.playhive.com/changelog/bedwars-mid-season-mini-patch | 4 Apr 2025 | Speed II | H |
| Hive blog, BedWars Season 4 https://playhive.com/2025/12/20/bedwars-season-4/ | 20 Dec 2025 | Item history | H |

## Hive forums (staff and player)
| Thread | Date | Point | Rel. |
|---|---|---|---|
| Fix Hive's PVP Physics https://forum.playhive.com/t/fix-hives-pvp-physics/25166 | 14 Nov 2020 | Staff: "quite far from vanilla", vertical-leaning knockback | H (staff) / M |
| Bedwars Competitive/Faster Paced https://forum.playhive.com/t/bedwars-competitive-faster-paced/86725 | about mid-2024 | Staff: no BedWars knockback changes | H |
| Change BedWars knockback to old TW https://forum.playhive.com/t/change-bedwars-knockback-to-be-exactly-the-same-as-the-old-t/102795 | about Mar 2026 | Staff: knockback code identical | H |
| CPS is an unfair advantage https://forum.playhive.com/t/cps-is-an-unfair-advantage/13806 | 10 Jul 2020 | "This really isn't how it works" (CPS→knockback claim closed) | M |
| Can hive fix their kb… sprint resetting https://forum.playhive.com/t/can-hive-fix-there-kb-legit-no-knockback-when-sprint-resetting/43003 | 20 Jun 2021 | Claim that sprint reset does nothing | L |
| Adding crits to the hive https://forum.playhive.com/t/adding-crits-to-the-hive/92723 · Solution to autoclickers https://forum.playhive.com/t/solution-to-autoclickers/32306 | 2021–2024 | Hive removed crits | M |
| Add snowballs to bedwars https://forum.playhive.com/t/add-snowballs-to-bedwars/86646 | 2024 | Snowballs as combo starters; bows replace them in BW; i-frame claim | L–M |
| Add a double clicking report option https://forum.playhive.com/t/add-a-double-clicking-report-option/68188 | 2022 | Staff: enabling double-click is banned | H |
| The Fireball Problem https://forum.playhive.com/t/the-fireball-problem-in-bedwars/96028 · A potential fix for the KB Dory https://forum.playhive.com/t/a-potential-fix-for-the-knockback-dory/96168 | 2025 | No pearl cooldown; Dory = KB II | L–M |

## Community analysis
| Source | Date | Point | Rel. |
|---|---|---|---|
| r/CompetitiveMinecraft "A quick guide to jump resetting" (mirror) https://lr.eu.psf.lt/r/CompetitiveMinecraft/comments/1bttlyg/ | Apr 2024 | JR trades horizontal for vertical knockback; risks; KB direction (Java-centric) | M |
| Physics constants (azalea, go-mc docs) https://docs.rs/azalea-physics · https://beta.pkg.go.dev/github.com/Edouard127/go-mc | 2023–2026 | Gravity 0.08, drag 0.98, jump 0.42, friction 0.546 (Java physics, Bedrock assumed similar) | M–H |
| CubeCraft: butterfly CPS and CPS cap (15) https://www.cubecraft.net/goto/post?id=1687649 | 2026 | Other servers' clicking rules | M |

## Novak's supplied material
- Four YouTube tutorial transcripts (Mousery / unnamed "half a million views" creator, a Hive creator with a Blueberry promo, Master Bed Wars + Derf High). Reviewed in 18.
- "Minecraft Bedrock PvP: Independent Research" (ChatGPT, 20 Dec 2026). Cross-referenced in 19.

## 16 · Creators, videos and servers to study
**Leads from the supplied research** (not watched or verified by me; the chapter times are the creators' own):
- Zalorn, *The REAL Way To Jump Reset* (2022): 0:55 HS, 1:52 aim, 3:33 JR variants
- CxffeeMxngo, *How to ACTUALLY Jump Reset* (2022) and an HS tutorial
- Jorisimo, *3 MCPE PvP Techniques You Didn't Know About* (Nov 2025): 0:27 block-jump reset, 2:18 hard HS, 3:42 JR baiting
- Icynutella, *How to MASTER Minecraft Bedrock PvP* (Mar 2025)
- Mousery, *The ONLY Bedrock PvP Tutorial You Need* (Nov 2025). This looks like transcript 1
- ZaidenVoid, *How to Combo Lock in Minecraft Bedrock Edition*
- ItzDannK, *So I Got Tier Tested…* (May 2025), midfight at 3:36
- Derf High (MidF chasing), featured in the Master Bed Wars video

**How to watch them:** use raw, unedited duels with a keystroke overlay, at 0.25× speed. Note the approach distance, the hit order, when space is pressed relative to the hurt flash, and the spacing after each hit. Montages are good for motivation but you learn little from them.

**Servers:** The Hive (custom servers and bots; the real target), Zeqa (zeqa.net : 19132; MidF, boxing, sumo, ranked), and a local world or Bedrock Forge lab for physics tests.
