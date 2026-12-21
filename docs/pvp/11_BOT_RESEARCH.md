# PvP bot research (2026-12-21)

Why: Fernando's first real session - "it's nothing like Hive KB ... I can't even combo them and pick them up in-air
like in the Hive or swim.gg. Bots need major research and rework."

## What the servers do

| Server | Bots | What is known |
|---|---|---|
| Zeqa | Yes, "Bot duels" | Easy: low CPS, poor game sense, **cannot strafe or style**. Medium: like an average player. Hard: good CPS, better than average, "often accused of reach". Custom (elite rank): you set its reach and whether it strafes. A rare hidden hardest bot ("ethaniccc bot"). Source: Zeqa wiki. |
| swim.gg | No fight bots found | Its engine (SwimCore, open source, PocketMine) only has "a basic follow bot"; fight bots are listed as in progress. Swim's value for us is its knockback/combo feel, not bots. |
| Hive | No public practice bots | Combat is server knockback + 10-tick hurt time; numbers are not published. |
| Amixi Practice (Zeqa-like map) | Easy/Medium/Hard/Hacker/"Player" bot | Easy and Medium use normal reach; its Medium-like bot has 2-block reach. Ships "Hive" and "CubeCraft" KB presets. |

## Bedrock combat facts the bots must respect

- No attack cooldown; after a hit the target is immune for **10 ticks (0.5 s)**. Clicking faster does not add damage, it
  only makes sure you hit on the first tick they can be hit again. Knockback during that time is ignored.
- A hit on an **airborne** target in Bedrock sends it **further up** (minecraft.wiki). That is what makes "picking them up"
  possible. Practice-server combo mods re-set the upward speed on every air hit and stop adding height past a cap, so the
  target hovers while you keep landing hits.
- Sprint knockback in Bedrock only checks whether the attacker is **sprinting at that moment**; there is no Java-style
  sprint reset needed between hits (Galaxite PvP guide).
- Server knockback add-ons ("Hive KB") all work the same way: cancel or reduce vanilla knockback and apply their own
  horizontal/vertical push from the Script API. Hive's exact numbers are not public; every add-on says to tune by feel.

## How good practice bots are built (Java plugins, Bedrock add-ons)

- A state machine: idle -> engage (get to range) -> attack, with retreat/defend states.
- Difficulty is a set of chances and speeds per technique (crit/combo/strafe %, reaction multiplier), not more damage or
  more health. "Health and damage are the same at every level - no cheating bots."
- Techniques as separate toggles: strafe, W-tap, S-tap, crits, reach, aggression, retreat.
- When the target is knocked up, the bot holds its ground under the target and keeps hitting instead of jittering or
  jumping.

## What changed in the lab because of this

1. Knocked-back bots let go of their controls until they land (they used to walk into you mid-knockback and kill every combo).
2. Server knockback replaces vanilla (Hive-like default). Air hits re-lift the target (0.40 up) up to ~2.6 blocks,
   then only hover, so combos keep them up.
3. A bot comboing you runs straight at you and swings the tick your hurt time ends, instead of clicking at random.
4. Easy bots don't strafe (Zeqa easy).

## Still open (needs Fernando in game)

- Tune the Hive-like numbers by feel against Hive (Rules -> Knockback -> Custom), then bake them in.
- A "Custom bot" like Zeqa's (reach, strafe on/off, CPS) in the menu.
