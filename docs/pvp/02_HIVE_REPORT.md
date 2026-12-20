# 02 · The Hive: what we know about its combat

The Hive is a Bedrock Featured Server. Featured servers write their own combat and projectile physics, and staff have said Hive's PvP is "quite far from vanilla". Everything below is sorted by how sure we are.

## Confirmed by Hive (docs, changelogs, staff)

| Fact | Source | Notes |
|---|---|---|
| Custom PvP physics, "quite far from vanilla". Staff said in 2020 "no big changes planned" | Hive forum staff reply, 14 Nov 2020 | The knockback feel is deliberate |
| **BedWars uses the same knockback code as Treasure Wars.** "We didn't make any changes to the combat mechanics in BedWars, including knockback" (about mid-2024); "knockback is exactly the same; absolutely nothing was changed" (about Mar 2026) | Hive forum staff replies | Old Treasure Wars tutorials still apply to melee. They don't apply to items: snowballs were a TW item |
| Allowed client mods: resource packs (UI/animations), toggle sprint, toggle sneak, fullbright, FOV changers, hitbox viewers (not through walls), cosmetics, **CPS counters**, armor HUD, Auto GG. **Anything not on the list is assumed banned.** | support.playhive.com "Allowed and denied modifications", updated 6 Jul 2026 | This matters for the Bedrock Forge plan (17) |
| Denied: hacked clients, proxies, **autoclickers**, radars/minimaps, **gameplay macros**, downloaders, X-ray, **freelook / 360 perspective**, auto-loot, **auto/all sprint**, chat-on-kill | same | Freelook is banned. Bedrock Forge's freelook must stay off on Hive |
| **Mouse:** no software that raises click speed. That includes enabling double-click or lowering debounce **below 10 ms**. Hive doesn't police hardware, but the anticheat may kick for very high CPS | same | Butterfly and jitter clicking on a stock mouse are fine. A mouse that physically double-clicks is a grey area: report it, don't abuse it |
| Item switching: "Bots now need a moment after switching items before they can attack, place a block, drink or eat, **just like players**" | BedWars Custom Server Bots Update 3, 28 Sep 2026 | **Hive has an item-switch delay.** Hotkey early. Sword → blocks → sword can't happen instantly |
| Bot behaviour notes (the bots were tuned to play like real players): strafe side to side, "sprint into their hits and ease off after landing one", "push in after landing a hit, back off after taking one", knock you toward the void near edges, back away from lost fights, click "at a more human pace, with an uneven rhythm", sprint-jump and chain jumps, clutch with blocks | Bot updates 1 and 3, Sep 2026 | Hive's own description of good movement. Use the bots for drills (§Practice) |
| Gapple effects are reduced after eating more than 10 | Season 5, 4 Sep 2026 | |
| Bounties: a player on 2 final kills gets a bounty (killing them gives 25 XP, 16 diamonds, 8 emeralds; it lasts 4 min) | Season 5 | Changes who you should pick fights with |
| Season 5 items: **Dynamite** (sticks to blocks, remote detonator), **Minecart** (lays track over gaps), **Rocket Boots** (double jump, self-damage, cooldown), **Lasso** (traps a player on impact), **Potion Orb of Antidote**, **Spring** (launch pad). **Unvaulted: Knockback Dory.** Vaulted: Jetpack, Island Turret, Decoy Player | Season 5 changelog | The shop rotates every season. **Check the shop each season** |
| Team upgrades (S5): Houdini (halves lasso time), Dead Man's Hand (drops a boom box when you die) | Season 5 | Dead Man's Hand punishes finishing a fight standing on top of the body |
| Speed potion is Speed II (it used to be III) | Mid-season patch, Apr 2025 | |
| Custom servers: `/cs`. Regular players get small daily limits, Hive+ gets more, Ultimate is unlimited. BedWars custom settings include bots (Easy / Normal / Hard / Mixed) | support.playhive.com/custom-servers; bot changelogs | **Your main legit training lab** |

## Strongly reported by players (High)
- **No critical hits on Hive.** Reported repeatedly. Bedrock Forge's own client hooks saw no crit events on Hive (Nov 2026).
- **Knockback leans vertical** compared to other servers ("more vertical incline", "Hive does have horizontal KB, just less").
- **Projectile knockback starts combos.** Snowballs in Treasure Wars were the classic combo starter. In BedWars that role went to **bows and arrows** and fireballs. Snowballs in BedWars depend on the season; one claim says they ignore i-frames.
- **Hive ender pearls have no cooldown** (forum, 2024).
- **Fireballs** are strong in BedWars. The usual complaint is too much knockback and blowing up your own blocks.

## Unknowns to test (see 10)
1. Exact horizontal and vertical knockback, and whether a hit during i-frames adds knockback.
2. Whether **sprint state** adds outgoing knockback on Hive. A 2021 thread claims sprint-reset does nothing. Unconfirmed.
3. Server reach tolerance and how lag compensation works.
4. The length of the item-switch delay (one tick? more?).
5. Whether the jump-reset effect behaves like Java's (vertical velocity overwritten, plus the sprint-jump boost).
6. Whether hits during i-frames register visually (hurt flash) without any effect.

## Practice tools (all legitimate)
- **Hive custom server + bots.** Hard bots now take full knockback, strafe, clutch, fight back while knocked back, and click unevenly. Use them for repeatable drills: the same map, the same kit, as many reps as you want.
- **Hive Replay Cinema** (from the supplied research: `/queue replay`, `/replay`, `/recentreplays`; replays kept 30 days, 3 views a day for regular players). [TEST-ME] Use it for positioning review. Record locally (OBS) for exact input timing.
- **Zeqa** (zeqa.net), the biggest Bedrock practice server. Its MidF, boxing and sumo isolate mechanics well, but its knockback is not Hive's. Always re-check on Hive.
- **Local world / Bedrock Forge lab** (17) for physics experiments without any server rules.
