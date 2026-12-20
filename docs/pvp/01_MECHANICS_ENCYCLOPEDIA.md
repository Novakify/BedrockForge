# 01 · Bedrock combat mechanics encyclopedia

Scope: what the game engine actually does, from the vanilla baseline up to how it applies on servers. For Hive-specific behaviour see 02.

---

## 1. Time: ticks, frames and the network

| Fact | Value | Tag |
|---|---|---|
| Server simulation rate | 20 ticks/s, so 1 tick = **50 ms** | [CONFIRMED-VANILLA] High |
| Client frame rate | Whatever your PC renders (on an RTX 4060, often 150–400+ fps). Frames only interpolate between ticks | [CONFIRMED-VANILLA] High |
| Damage resolution | Once per server tick. Two clicks in the same 50 ms tick can't both deal damage | [DERIVED] High |

**What this means in a fight:** nothing in combat is finer than 50 ms on the server. Your 240 fps only helps you *see* and *aim*. The physics still moves in 50 ms steps.

### What you actually see
You see the opponent *in the past*. The delay is roughly half their ping (their movement reaching the server), plus half your ping (the server reaching you), plus the client's interpolation buffer (a few ticks). At 40 ms ping each, you are looking at them roughly 80–150 ms ago. [DERIVED] Med.

Bedrock clients pick attack targets **locally**: your client raycasts against where *it* draws the opponent, then tells the server "I hit entity X". The server (or its anticheat) decides whether to accept. This favours the attacker, and it's why you sometimes get hit by someone who already looked out of reach on your screen. [CONFIRMED-VANILLA] Med. (PocketMine-MP's open-source server accepts an attack if the target is within 8 blocks of the attacker's eye and roughly in front. Anything stricter is the anticheat's job. Hive's thresholds are private.)

Knockback reaches you as a velocity set by the server, applied when your client receives it. With server-authoritative movement, the server replays your inputs and sends corrections. That's the "rubber-band" on high ping. [CONFIRMED-VANILLA] High (BDS docs: `server-authoritative-movement`, `correct-player-movement`).

---

## 2. Damage, i-frames and effective hits per second

| Fact | Value | Tag |
|---|---|---|
| Hurt-immunity after taking damage | **10 ticks = 0.5 s** | [CONFIRMED-VANILLA] High |
| Hit during immunity | Vanilla: only deals the *difference* if the new hit is stronger. PocketMine copies this ("previous damage cooldown") | [CONFIRMED-VANILLA] High |
| Knockback during immunity | **Vanilla Bedrock applies knockback even during i-frames**, which makes more CPS give more knockback in vanilla. PocketMine-style servers only apply knockback on a "cold" hit (when immunity has ended) | [CONFIRMED-VANILLA] High (wiki + PMMP source) |
| Max damaging hits per second on one target | About **2** | [DERIVED] High |
| Java-style attack-speed cooldown | **None in Bedrock**: every click is a full-strength swing | [CONFIRMED-VANILLA] High |

### The CPS maths (the important bit)
Damage can land about every 10 ticks. After a window opens, how long until your next click arrives? If your clicks are evenly spaced, the average wait is half the gap between clicks:

| CPS | Average wait after the window opens |
|---|---|
| 8 | 62 ms |
| 10 | 50 ms |
| 12 | 42 ms |
| 14 | 36 ms |
| 16 | 31 ms |
| 20 | 25 ms |

Going from 10 to 16 CPS saves **about 19 ms on average, less than half a tick**. [DERIVED] High (vanilla-style servers).

High CPS only clearly helps in these cases:
- **Servers that apply knockback during i-frames** (vanilla Bedrock). There, more swings means more knockback. Hive staff said in 2020 that the "more CPS = less horizontal KB" theory "really isn't how it works". [CONFIRMED-HIVE] Low–Med (old post, no details).
- **Missed clicks.** More clicks gives your aim more chances while the hitbox crosses your crosshair. This is aim insurance, not damage.
- **Ping jitter.** More clicks smooth out when a hit arrives within the tick.

**Conclusion:** at 10–12 CPS you are not mechanically locked out of winning. A steady 10–12 CPS with good aim beats a 16 CPS that wrecks your tracking. This answers Novak's "15–16 down to 10–12" question directly. [DERIVED] High.

---

## 3. Knockback

### Vanilla / open-source formula (PocketMine `Living::knockBack`, mirrors vanilla Bedrock)
```
f = 1 / |(dx, dz)|                    # direction from attacker to victim
motion = current_motion / 2           # half your existing velocity is kept
motion.x += dx * f * 0.4
motion.z += dz * f * 0.4
motion.y += 0.4
motion.y  = min(motion.y, 0.4)        # vertical limit
```
- Default force is **0.4**, with a vertical cap of **0.4**. [CONFIRMED-VANILLA] High.
- **Half of your previous velocity is kept.** If you were sprinting at the attacker, part of that forward motion survives the hit. This is the mechanical basis for "run into the hit to take less KB" (the KB-direction trick). [DERIVED] High.
- In vanilla Bedrock, **airborne victims get the same knockback as grounded ones**. Java only pushes airborne targets horizontally. [CONFIRMED-VANILLA] High.
- Knockback resistance (Netherite, 10% per piece in modern vanilla) scales knockback down. [CONFIRMED-VANILLA] High.
- Bedrock shields still take knockback when blocking. Java shields don't. [CONFIRMED-VANILLA] High.
- Snowballs and eggs knock back players with no damage (Bedrock). [CONFIRMED-VANILLA] High.
- Knockback enchantment (I/II) adds horizontal force. Hive's **Knockback Dory = Knockback II, Nemo = Knockback I**. [PLAYER-OBS] Med.

### Hive knockback
Hive uses **custom knockback**. Players have described it since 2020 as "more vertical than horizontal". Staff say it is "quite far from vanilla" and that BedWars uses the same knockback code as Treasure Wars. See 02 for sources. Exact numbers are not public. [CONFIRMED-HIVE] High (it's custom). Numbers: [TEST-ME].

### How long a hit keeps you in the air (simulated, vanilla gravity)
| Vertical launch | Ticks airborne (flat ground) | Peak height |
|---|---|---|
| 0.42 (normal jump) | 12 (600 ms) | 1.25 blocks |
| 0.40 (KB cap) | 11 (550 ms) | 1.15 blocks |
| 0.36 | 10 (500 ms) | 0.96 blocks |
| 0.30 | 9 (450 ms) | 0.70 blocks |

**Key relationship:** with vanilla-like numbers, a knocked-up player is in the air for about 11 ticks, while the i-frame window is 10 ticks. The next hit therefore arrives **just before they land**, so they stay airborne and can't build sprint or jump. That's how combos lock. [DERIVED] Med (the exact Hive numbers decide how tight this is).

Horizontal: 0.4 of horizontal KB decaying at airborne drag (×0.91 per tick) carries you about **3.0 blocks** over 12 ticks. If 0.2 of that is cancelled at the moment of impact (see sprint-jump below), you travel about **1.5 blocks**. [DERIVED] Med.

---

## 4. Movement physics (shared base engine)

| Constant | Value | Tag |
|---|---|---|
| Gravity | 0.08 blocks/tick², then ×0.98 drag per tick | [CONFIRMED-VANILLA] High |
| Jump take-off speed | 0.42 blocks/tick | High |
| Ground slipperiness (normal blocks) | 0.6 × 0.91 = 0.546 momentum kept per tick | High |
| Air momentum kept | 0.91 per tick (horizontal) | High |
| Sprint-jump forward boost | +0.2 blocks/tick in the direction you face, applied on take-off | [CONFIRMED-VANILLA] Med–High (Java constant; Bedrock behaves the same in practice) |
| Sprint-jump speed | about 7.1 blocks/s | High |
| Speed effect | +20% per level; Slowness −15% per level | High |
| Can't start sprinting | When hungry (food ≤ 6), when blind, or when holding S | High |

**On the ground, momentum dies fast** (only 55% survives each tick). **In the air it lingers** (91% survives each tick). This is why you can't steer much while airborne, and why whoever lands first gets control of the fight back first. [DERIVED] High.

---

## 5. Bodies: hitboxes and eyes

| Thing | Value | Tag |
|---|---|---|
| Player hitbox (standing) | 0.6 wide × 1.8 tall | [CONFIRMED-VANILLA] High |
| Eye height (standing) | 1.62 | High |
| Sneaking | Shorter box and lower eye (about 1.5 tall / 1.27 eye). The exact Bedrock values vary by version | Med, [TEST-ME] |
| Skins and Figura models | Visual only. They don't change the hitbox | High |

---

## 6. Reach

| Input | Entity reach (survival) | Tag |
|---|---|---|
| Keyboard, mouse or controller | **3 blocks** | [CONFIRMED-VANILLA] High |
| Touch screen | Up to 6 blocks for interaction. This is a known cross-input mismatch; servers may restrict it | Med |

Reach is the distance from your **eye** to the nearest point where your aim ray enters the target's **hitbox**. All the aim advice in 05 follows from that one sentence.

---

## 7. Critical hits
- **Vanilla Bedrock:** a crit is a hit while falling, not sprinting, not in water and not blind. It deals ×1.5 damage and shows crit particles (PocketMine: the same rules). [CONFIRMED-VANILLA] High.
- **Hive: crits are disabled.** Players have reported this since 2021, and the Bedrock Forge crit-detection work also found no client crits on Hive (11-24). The usual reason given is lag from crit particles. [PLAYER-OBS] High. **Jump-crit spam is pointless on Hive.** Jumping into a hit only changes your knockback and spacing.

---

## 8. Damage and armour (vanilla baseline)
- Swords (Bedrock): wood 5, gold 5, stone 6, copper 6, iron 7, diamond 8, netherite 9 HP. [CONFIRMED-VANILLA] High.
- Armour: each armour point removes 4% of the damage (pre-1.9-style maths in Bedrock / PocketMine). Protection enchantments stack on top. [CONFIRMED-VANILLA] High.
- Hive BedWars armour and swords follow the shop tiers (02). Treat the exact numbers as [TEST-ME].

---

## 9. What happens in an exchange, tick by tick (vanilla-like model)

```
t=0      A and B sprint at each other, ~4.5 blocks apart, closing at ~11 blocks/s
t≈1–2    A enters 3-block reach on A's own screen and swings  → server: B hit, B gets 10-tick immunity
         B: vy=0.4 (up), horizontal 0.4 away from A + half of B's old (forward!) velocity
t≈2–3    B (on B's screen, ~ping later) sees the hit. B swings back. A is in range (B drifted ~1 block back
         but still closes because B's forward momentum was halved, not zeroed)  → A hit, A immune 10 ticks
t≈2–12   Both airborne about 11 ticks. B launched first, so B LANDS FIRST (about 1–2 ticks before A)
t≈12     B on the ground: B can sprint-jump forward/jump-reset; A still in the air, can't accelerate
t≈12–13  B's immunity ended at t≈11, A's at t≈12–13. Whoever is grounded AND in range when their
         target's immunity ends lands the next "cold" hit. That's usually B → B starts the combo
```

**This is "hit selecting" in physics form:** taking the first hit means you land first, and landing first means you control the next window. The trade-off: you took the first damage, and you have to be in range at the right moment. [DERIVED] Med. The direction of the effect is strongly supported by players. The exact tick margins depend on Hive's numbers.

### Why the comboed player can't hit back
1. They're airborne, so there's no ground acceleration and no sprint-jump to close distance.
2. Each hit pushes them about 1.5–3 blocks further away. The attacker sprints and lands back at about 2.5–3 blocks, inside the attacker's reach but at the edge of the victim's.
3. They're usually *above* the attacker. By §6 and 05, the higher player loses reach (an elevation tax), while the lower attacker keeps full reach.
4. Their screen shows the attacker about one RTT late, so their aim is chasing an old position.

All four stack. Breaking a combo means removing one: land (wall, block placed under you, letting them overshoot), close distance (projectile, pearl, them over-running you), or make them miss (strafe in the air, change elevation).
