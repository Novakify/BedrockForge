# 19 · Cross-reference: this package vs the ChatGPT "Independent Research" doc (20 Dec 2026)

Done last, as Novak asked, after the independent research was finished.

## Where we agree (ChatGPT's claim → our check)
| ChatGPT claim | Our result |
|---|---|
| Hitbox 0.6 × 1.8, eye 1.62, 3-block entity reach in Bedrock | ✓ Confirmed (PocketMine source, wiki) |
| Aim: equal height = upper chest/neck; airborne = waist and follow; above you = torso/legs; below you = upper body | ✓ Same table, and **05 adds the maths** (3.00 / 2.91 / 2.53) |
| Low-ground asymmetric reach advantage (a hypothesis there) | ✓ **Quantified here:** you keep 3.0, they drop to 2.89 at +1 block and 2.69 at +1.5 (05 §3). Promoted from hypothesis to [DERIVED] |
| Spacing "2.4–3.0 illustrative" | ✓ We use 2.5–3.0 and show why sprint speed about matches knockback over one window (05 §4) |
| W-tap on Hive: a spacing tool, knockback effect disputed | ✓ The same [TEST-ME] (03 §3, T3) |
| JR timing not established; test tap vs hold, sprint vs not | ✓ Same tests (T4, T5). **We add a mechanism** (sprint-jump +0.2 toward them, derived from the Java constant) and the **prediction argument** (you can't react inside 50 ms; hit 2 is predictable) |
| ~10-tick (0.5 s) invulnerability; CPS ≠ damaging hits | ✓ Confirmed. Note: their CPS table shows the *gap between clicks* (1/CPS). The number that matters is the *average wait after the window opens* (about half that): 10 → 16 CPS saves about 19 ms (01 §2) |
| Hive rules: no software click amplification, no enabling double-click, debounce ≥ 10 ms, macros banned, high CPS may get you kicked | ✓ Confirmed on the live page (updated 6 Jul 2026) |
| Staff (Jun 2024, Mar 2026): BedWars knockback = Treasure Wars code | ✓ **Verified:** "We didn't make any changes to the combat mechanics in BedWars, including knockback" and "knockback is exactly the same; absolutely nothing was changed" |
| Season 5 items (Lasso, Spring, Rocket Boots, Dynamite, Minecart, KB Dory, Antidote Orb) | ✓ Verified on the changelog (4 Sep 2026) |
| Hive custom-server bots, Sep 2026 improvements | ✓ Verified (Updates 1 and 3). "Mixed" difficulty and "Fill With Bots" not separately checked |
| Priority tiers: aim, spacing and combos at the top; CPS low | ✓ Same order (12) |
| Test protocol: private servers, natural ping only, alternate conditions, report distributions | ✓ Same (10 §11) |

## Where this package goes further or disagrees
| Topic | ChatGPT doc | This package |
|---|---|---|
| Crits | Not mentioned | **Hive has no crits** (forum plus our own client crit hooks). Jump-crit advice is wasted on Hive |
| Item switching | "Hotkey integration" only | **Hive's own changelog confirms an item-switch delay "just like players"**. Hotkey early |
| Freelook | Not mentioned | **Banned on Hive.** This directly constrains Bedrock Forge's freelook module (17) |
| Knockback model | No formula | PocketMine/vanilla formula (0.4 / 0.4, half your velocity kept) and **vanilla Bedrock knockback during i-frames vs PocketMine cold-hit-only**. That explains why "CPS = knockback" stories differ by server |
| Feet aim | Not addressed | **Debunked with numbers** (2.53 vs 3.00), plus why it feels right |
| Why "JR on hit 2" | Not explained | The predictability argument (03 §1) |
| Combo lock | Spacing task | The four locks: airborne about 11 ticks vs a 10-tick window, pushed away, elevation tax, seeing you late (01 §9) |
| Opponent types, BedWars phases, MidF definition | Brief or absent | Full sections 04, 06, 07 |
| Client integration | Not in scope | PvP Lab plan with a Hive-safe split (17) |

## Not verified here (kept as leads)
- Hive Replay Cinema commands and limits (`/queue replay`, `/replay`, `/recentreplays`, 30 days, 3 views a day). They look plausible. Check in game.
- The video chapter times (Zalorn, CxffeeMxngo, Jorisimo, ItzDannK) and the "Detailed Bedrock combo analysis" / "Hive vs Zeqa combo discussion" sources. They weren't linked in the copy we received, so they're listed in 16 as leads.
- Zeqa port 19132 (the standard Bedrock port; likely right).

## Bottom line
The two documents agree on every point they both cover. ChatGPT's is the more cautious handoff. This package turns several of its hypotheses into numbers (reach, elevation, CPS wait, airtime), corrects one framing (the CPS table), and adds Hive facts it missed: no crits, the switch delay, freelook banned, knockback-code continuity verified. Neither document has in-game Hive measurements yet. T1–T5 in 10 are the next real step.
