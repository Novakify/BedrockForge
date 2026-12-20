# 03 · Technique guide

Every technique uses the same template: **Definition / Mechanics / Execution / Timing / Pros / Cons / Best use / Counters / Mistakes / Drills / Evidence / Confidence.** Physics references point to 01.

---

## 1. Jump resetting (JR)

**Definition.** Jumping on the tick a hit lands, so you get pushed back less and stay in the trade.

**Mechanics.**
1. When you jump from the ground, your vertical speed is *set* to 0.42 rather than added to. If the jump goes through on the same tick as the knockback, the jump replaces the knockback's vertical lift. That part changes little.
2. The part that matters is that a **sprint-jump adds +0.2 blocks/tick in the direction you face**. If you face your attacker, that cancels about half of the 0.4 backward horizontal push. Simulated airborne travel drops from about 3.0 to about 1.5 blocks. [DERIVED] Med.
3. Because about half your existing velocity survives a hit (01 §3), sprinting *into* the hit stacks with this. Mojang's tracker (MC-272128) describes the effect as "taking vertical knockback instead of horizontal" and says it also affects Bedrock. [CONFIRMED-VANILLA] Med.

So a JR mainly cuts horizontal knockback. It does **not** keep you lower. A failed or early JR can leave you *higher* and airborne, which is the worst place to be (see the Reddit guide and §Cons).

**Execution.**
- You have to be grounded, sprinting and facing the opponent while holding W. Holding space through the whole trade jumps on every landing ("jump spam"). Tapping space on a predicted hit is a clean JR.
- **You can't react to the hit.** Reaction time is 150–250 ms (3–5 ticks), and your screen already shows the hit late. So **predict it**:
  - The opponent's *second* hit arrives about one i-frame window (10 ticks) after the first, plus or minus their CPS jitter and ping. That's a rhythm you can anticipate.
  - The *first* hit of a trade depends on when they choose to swing. That's why "don't JR the first hit" is good advice. It isn't that the first hit is special. It's that its timing is unpredictable. [DERIVED] High. This is our explanation for the YouTubers' "2nd, 4th, 6th hit" rule.
- Practical cue: press space as you see their swing start while they're in range, or on the beat about 0.5 s after the last hit.

**Timing.** The window is about one server tick (50 ms) around the moment the knockback lands on *your* client. Ping shifts that moment later, but both the cue and the knockback arrive together, so your prediction has to lead it. Early (you're already airborne when hit): full airborne knockback, you fly. Late (you've taken the hit and drifted back): you jump from further away and lose the next hit.

**How to tell it worked.** You barely slid back. You land at about the same spot. The next hit is yours or a trade. The ChatGPT note: the FOV shake looks different. Optional Bedrock Forge HUD: measure your displacement over the 10 ticks after a hit (17).

**How to tell it failed.** You flew further and higher than usual. You're still airborne when their next hit comes.

**Recovering from a failed JR.** Don't JR again while airborne (you can't). Aim at their **lower** body because you're above them. Strafe in the air (A/D still steers a little). Prepare a block clutch if you're near the void. Next ground contact: sprint forward to get back into the trade.

**Pros.** Wins long trades on flat ground, stops combos from starting, and keeps you near the opponent and away from edges.
**Cons.** Mistimed JRs feed the opponent combos. Repeated JRs in a long trade leave you airborne more often, and airborne you take more knockback (Reddit guide: "use sparingly"). Predictable JR rhythms can be baited (§10).
**Best use.** The 2nd–3rd hit of an even trade. Narrow bridges where distance kills you. Against an opponent jumping down from above.
**Counters.** Hit-select it (delay your swing so they jump too early), JR-bait (fake the swing rhythm), aim low to keep tracking the hop.
**Mistakes.** Spamming space, JR-ing hit 1, JR-ing without sprint (losing the +0.2), not facing the opponent (the boost goes sideways).
**Drills.** (a) Hive bot, Hard, flat map: only JR on hit 2, 20 reps, count clean ones. (b) A partner swings on a metronome (2 Hz) while you JR on the beat. (c) Gradually shift to an irregular partner.
**Evidence.** Mojang MC-272128 (2024), r/CompetitiveMinecraft guide (2024), Minecraft Wiki PvP (Bedrock) definition, Novak's transcripts. **Confidence:** the mechanism is Med; the "predict, don't react" timing advice is High.

---

## 2. Hit selecting (HS)

**Definition.** Deliberately letting the opponent land the first hit (or the first hit of a new exchange), then counter-hitting right away, so that **you land first** and own the next window.

**Mechanics.** See 01 §9. The person hit first is launched first and lands first. Landing gives ground acceleration, a sprint-jump boost and a JR opportunity while they're still in the air. You also end up *lower* for a moment, which gives you the elevation reach edge (05 §3).

**Execution.**
1. Approach as if you're going to trade, at full sprint, strafing slightly (strafing makes their first hit land at an angle you've chosen).
2. Get to reach but **hold your click** until their hit lands. Listen for the hurt sound or watch for the red flash.
3. Counter-hit immediately, within 1–3 ticks of their hit (some guides say about 200 ms).
4. As you touch down, JR or sprint forward. Your landing is the start of the combo.

**Hit select vs just losing the first hit:** a hit select is (a) chosen, (b) at a range where your counter lands immediately, and (c) followed by a planned landing action. If you're out of range when they hit you, or you counter late, you've just lost the trade.

**Pros.** It's the most reliable way to turn a neutral exchange into a combo. It beats players who rush in on hit 1 (high-CPS straightliners).
**Cons.** You take damage first. If they also hit-select, you both stand in reach waiting, and whoever blinks first loses (the "first-hit standoff"). It's risky at low HP and next to the void. On high ping your counter arrives late.
**Best use.** Even health, flat ground, against aggressive or predictable openers.
**Counters.** Out-wait them (hit-select back), first-hit from slightly outside their counter range (outspacing), throw a projectile so they can't choose the moment.
**Mistakes.** Waiting too long (you eat a second hit), standing still while waiting (no momentum), doing it while lower on HP.
**Drills.** (a) A partner always swings first; you counter in under 150 ms, 3×20. (b) Mix: on a random call, you either first-hit or hit-select.
**Evidence.** Wiki PvP (Bedrock) definition ("touch the ground first"), all four transcripts, Derf's chasing segment. **Confidence:** High that it works; the exact timing margins are Med.

---

## 3. Movement taps: W-tap, S-tap, sprint-reset, A/D tap, sneak tap

**Java vs Bedrock.** In Java, sprint-reset (W-tap) matters for *outgoing knockback*, because a sprinting hit adds extra knockback and attacking clears your sprint. Much Bedrock advice was copied from Java. **On Hive, whether sprint state changes your outgoing knockback is unproven** (a 2021 forum post claims sprint-reset gives "no knockback"). What every tap definitely changes is **spacing**. [THEORY] for the knockback effect on Hive. [DERIVED] High for the spacing effect.

| Technique | How | What it definitely changes | When | Mistakes |
|---|---|---|---|---|
| **W-tap** | Release W for about 1–3 ticks right after your hit lands, then press again | Spacing: you stop chasing into their counter-range, then catch up as they land. Sprint state (possible knockback effect, [TEST-ME]) | Holding a combo where you'd otherwise run into them | Releasing too long, so you fall out of reach |
| **S-tap** | Tap S for 1–2 ticks after a hit | A hard stop: more separation than a W-tap (ground friction ×0.55 per tick) | Close-range combos and players who stand still | Overdoing it: you go backwards and they get a free approach |
| **Sprint-key reset** | Tap the sprint key or re-press W with toggle-sprint | Same as a W-tap, with less loss of distance | Hive allows toggle sprint (not auto-sprint) | Leaving toggle-sprint on in fights where you need fine spacing |
| **A/D tap** | Tap the side key after a hit | Your angle: the next hit lands from the side, and their counter-aim has to move | Combo maintenance against good aimers; setting up counter-strafe | Drifting sideways too far, so you fall out of reach |
| **Sneak tap** | A short sneak | A big slow-down (about 0.3× speed) and a lower eye | Almost never mid-trade. Useful at ledges and when clutching | Sneaking in a trade (you lose speed and reach) |

**Drills.** Hive bot, Hard: hold a 3-hit combo with only W-taps, then only S-taps, then only A/D taps. Count the longest combo each way. Record the speed of the run (17 HUD).
**Evidence.** Wiki definitions; transcripts; Hive staff silence on sprint knockback. **Confidence:** spacing value High, knockback value on Hive Low.

---

## 4. Block resetting and block-based movement

"Block reset" means different things to different people. We split it up:

| Variant | What players mean | Mechanics | Confidence |
|---|---|---|---|
| **A. Block-under reset** | When knocked up, place a block under yourself (or in front, at your feet) to **land early** | Landing ends the airborne state (01 §4): you get ground control and a JR/sprint-jump ticks sooner than the attacker expects. Breaks the "airborne 11 ticks vs 10-tick i-frame" lock | Med [TEST-ME] |
| **B. Block-jump reset** (Jorisimo, Nov 2025) | Place a block and jump onto it during a trade, JR-ing off the raised surface | You change elevation by +1, which costs reach geometry (05 §3), but you're grounded on the block and can JR | Low–Med [TEST-ME] |
| **C. Path block** | Place a block in the opponent's sprint line | They must jump (going airborne gives you a free hit) or detour (killing their sprint) | High |
| **D. Wall / head-hitter** | Place a block above their head, or a wall behind you | A ceiling shortens their jump and vertical knockback. A wall stops your own knockback (you can't be pushed off) | High (collision is vanilla) |
| **E. Clutch** | Place a block under you after you're knocked off an edge | Survival. Hive bots now do it too | High |

**Execution.** Hotkey blocks to a slot one finger away from your sword (for example slot 2 next to sword slot 1, or slot 4 under the ring finger). Pre-switch **before** you need it, because Hive has an item-switch delay before the next action (02). Look down about 70–80° and place on the near-side face.
**Timing.** Variant A: place in the first 2–4 ticks of the airborne arc, while you're still low. Variant C: place when they're about 2 blocks away and sprinting, so they have no time to react.
**Pros.** Stops combos without needing a projectile. Creates void kills. Takes away their sprint.
**Cons.** Switching items costs attack time (the delay). Placing while looking down loses track of the opponent. Bad blocks trap *you*.
**Counters.** Break the block (pickaxe), jump the path block into a hit, aim at them while they're looking down.
**Drills.** (a) Bot fight: after every hit you take, clutch-place under yourself. (b) Bridge: path-block a sprinting partner 20 times and count how often they jump.

---

## 5. Strafing family

| Pattern | Description | Use | Danger |
|---|---|---|---|
| Short strafe | Tap A or D for 2–4 ticks | Neutral approach, messing up their tracking | Too regular and it's predictable |
| Long strafe | Hold one side for 0.5 s or more | Circling a slower aimer | Mid-trade it kills your forward momentum (Master Bed Wars) |
| Circle strafe | Diagonal W+A or W+D around them | Keeping reach while staying off their crosshair line | Easy to read if you never switch |
| Irregular | Random lengths and switches | Your default for good aimers | Losing your own aim |
| Counter-strafe | Strafe **opposite** to them (some creators mean the same direction, see 18) | Opposite: crossing paths makes their aim move twice as fast. Same direction: you stay in front of them | It's a name clash, so learn both |
| Cut-off | Step into their strafe line | Bodies collide and they lose speed | Running into their hit |
| Straightline | Pure W | When they run away, against high-ping players | Easy to aim at |
| Zigzag approach | A-D-A on the way in | Opening the fight | Slower approach |
| Fake switch | Start a direction change and cancel it | Baiting their pre-aim | Costs time |
| Mirror | Copy their strafe | Keeps your crosshair stable on them | Passive |
| Retreat and re-engage | Back out, turn, come back | Resetting a lost trade, timing their gap | Gives up the initiative |

**Choosing a strafe:** good aimer → irregular or opposite strafe. High-ping opponent → straightline (they can't track micro-strafes on their delayed screen anyway). Near the void → strafe *away* from the edge-side. When you already have a combo → minimal strafing and match their speed. Escaping → strafe while airborne to drag their aim, then get to ground.
**Predictable habits:** most right-handed players favour A (pinky pressure), from Mousery's transcript. [PLAYER-OBS] Low–Med. Track yours with the Bedrock Forge key-log (17).
**Drill.** The two-block aim drill from the transcript (place a block, strafe A-D, keep the crosshair on the top block, then switch between two blocks) plus fighting Hive bots that strafe.

---

## 6. Combos: start, hold, escape

### Starting a combo
1. Hit select (§2), 2. JR on hit 2 (§1), 3. projectile pickup (§9), 4. counter-strafe angle win (§5), 5. path-block (§4), 6. low ground (05 §3), 7. a third-party player hitting them.

### Holding a combo
The rule: **after every hit, land back at 2.5–3.0 blocks.** That's inside your reach and at the edge of theirs. [Recommendation]
- If they fly far (long horizontal knockback, or they ran) → **sprint** and stay on W.
- If they fly short (they JR'd, or they're against a wall) → **W-tap or S-tap** so you don't run into their counter.
- Track their **vertical** position: aim at the lower body while they rise, then follow them down. Don't aim at their head, because they rise out of your crosshair.
- Hit them **just as their immunity ends** (about every 10 ticks). Clicking evenly at 10+ CPS covers this automatically.
- Danny's rule (Mousery transcript): if they hold S, sprint to stay close; if they hold W, W-tap to stay far.
- **Derf's re-pickup:** when they're about to drop out of the combo (running), *stop hitting* so they land, then re-hit as they land, while you're spaced. They turn to fight back and find themselves outspaced. Mix up the timing because they'll learn it.

### Why long combos last
The four locks from 01 §9: airborne + pushed away + elevation tax + seeing you late. Top players keep all four going by matching speed. That's not a reaction; they read the knockback arc.

### Breaking or escaping a combo
| Option | How | When |
|---|---|---|
| Land early | Block under yourself (§4 A), aim to fall onto lower terrain | Building nearby |
| Air strafe | Hold A or D in the air to drift across their aim line | Always (it's free) |
| Turn and hit back in the air | Aim **down** at their upper body as you fall | When they run too close |
| Projectile | Throw/shoot at them as they come | When you have bows/fireballs/snowballs |
| Wall | Get pushed into a wall to stop the horizontal knockback | On islands and in bases |
| Gapple disengage | Break line of sight, then eat | Low HP, when they're wary |

**Spotting a reversal coming:** they land before your next hit, they JR'd (short knockback), they turned their camera back toward you in the air, they reached a wall, or a block appeared under them.

### Variants
Straightline (pure chase), strafe combo (you strafe to keep the angle), midair combo (both of you airborne, which favours the lower player), corner/wall combo (short knockback, so S-tap a lot), bridge combo (keep them in a line, aim for the void), elevation combo (they're above you; aim at their feet). Against high-CPS players: spacing matters more, because they swing into range every tick. Against low-knockback players (Netherite or a resistance kit): stay closer and expect counters.

---

## 7. Clicking

| Method | Typical CPS | Aim cost | Hive status |
|---|---|---|---|
| Normal (one finger) | 6–9 | Lowest | Allowed |
| Jitter (tensed arm) | 10–14 | High: tension shakes your aim | Allowed |
| Butterfly (two fingers alternating) | 12–20 depending on the mouse | Medium | Allowed **as long as** the mouse isn't set to double-click. Software debounce below 10 ms is banned |
| Drag | 20–50+ in bursts | Not for melee | It relies on switch bounce. **Assume it's banned on Hive** (it amounts to double-clicking) |
| Time clicking (clicks on the i-frame beat, about 2 Hz plus a few extras) | 4–8 deliberate clicks | Lowest. The cleanest aim | Allowed |

**What the maths says (01 §2):** past about 10 CPS, the extra speed buys almost nothing in damage. Your clicks need to be (a) **even**, (b) **on target**, and (c) able to continue while you hotkey and strafe.
- **Recommendation for Novak:** a steady **10–12 CPS butterfly or relaxed jitter**, or time clicking with filler clicks. Check your mouse for a hardware double-click problem: if it registers clicks you didn't make, it's chattering. Raise the debounce in its software (allowed) or replace the switch. **Never** lower debounce below 10 ms.
- The "click in multiples of 2" and "12 butterfly / 14 jitter" CPS rules from the Master Bed Wars transcript **are not real mechanics**. The i-frame window is a timer, and click counts don't sync to it. What helps is steadiness. [MYTH]
- Old "high ping should spam, low ping should time" advice: [THEORY]. Plausible, because spamming covers uncertainty about when your click arrives, but untested.
- **Drills:** a CPS counter (allowed on Hive) for steadiness: hold 10 CPS ±1 for 10 s while strafing. Then the same while tracking a jumping bot.

---

## 8. Blocks, traps and terrain (BedWars)

| Technique | Execution | Situation | Counter | Chain into |
|---|---|---|---|---|
| Path block | One block placed in their sprint line about 2 blocks out | They're rushing in straight | Jump-hit or go around | A free hit while they're airborne → combo |
| Forced jump | A block they must step onto | Bridge fights | They break it | Low-ground reach edge |
| Head hitter | A block 2 above them / a ceiling | They're towering or jump-hitting | Move off it | Short knockback → S-tap combo |
| Wall behind you | A block at your back near the void | Defending an edge | Knock you sideways | You can trade without risk of falling |
| Retreat cut | Blocks behind a fleeing player | They're chasing a gen or base | Pearl or tower | Cornered → trade at full HP |
| Bridge trap | A gap plus 2 blocks above (Pika trick: they jump the gap into a ceiling) | They're sprint-jumping across your bridge | Look before jumping | Void kill |
| Tower fight | Tower up and hit downward | A gear disadvantage near cover | Projectiles | Elevation (the higher player is *worse* at melee range, 05 §3, but safe from rushers) |
| Use the terrain | Pillars and slabs that already exist instead of new blocks | Always first | — | Cheaper and faster than placing |
| Confined spaces | Indoors, the ceiling limits vertical knockback, so trades get grounded and even | You're out-combo'd in the open | Take it outside | Even trades favour better gear and health |

**Rule:** a block placement only counts if **the next exchange is better for you**. Measure that, not whether it looked cool.

---

## 9. Projectiles and utility (Hive BedWars, the item pool rotates)

| Item | Combat use | Notes |
|---|---|---|
| **Bow** | Pre-combo: a hit before melee range starts the knockback arc, then you chase. "Pre-bow" before engaging. Finishing someone fleeing to the void | It's the BedWars replacement for TW snowballs (forum) |
| **Fireball** | Huge knockback. Bridge snipes, launching yourself, breaking up a 2v1 | Damages your blocks and you |
| **Knockback Dory** (Knockback II, one use) | Void kills, ending a combo by pushing them away | Back in Season 5 |
| **Snowball** (when available) | Combo starter, interrupts a combo | Possibly ignores i-frames (forum) [TEST-ME] |
| **Boom boxes** (normal / frozen / poison / KB, by mode) | Frozen = slowness, which **stops all combos** (transcript: placed one so neither could combo) | Varies by mode |
| **Ender pearl** | Escape and engage | No cooldown on Hive (forum) [TEST-ME] |
| **Golden apple** | Absorption plus regen | Effects are reduced after eating more than 10 (S5). Disengage first; Hive bots do this too |
| **Lasso / Spring / Rocket Boots / Dynamite / Minecart / Antidote Orb** (S5) | Lasso = stop a runner; Spring = vertical escape or bait; Rocket Boots = an air jump to recover (self-damage); Dynamite = area denial; Antidote = strip their speed/strength | New, untested. See 10 |
| Swords / axes / pickaxe | Sword is your main weapon. The axe is not a better sword in Bedrock (no Java cooldown). Pickaxe for breaking traps | Check Hive's damage values [TEST-ME] |

**Projectile → melee combo:** throw or shoot when they're at 4–6 blocks. Sprint as it lands. Your first melee hit lands while they're still in the air from the projectile. **Hotbar layout (suggested):** 1 sword · 2 blocks · 3 bow · 4 pickaxe · 5 gapple · 6 fireball/utility · 7 pearl · 8 spare blocks · 9 axe/spare. Keep the fight items on 1–3 so they need no hand movement.

---

## 10. Advanced: baits and chains

- **JR bait** (Jorisimo): fake your swing rhythm. Wait an extra 2–3 ticks past the normal 0.5 s beat, so their predicted JR goes off early and they jump into your hit fully airborne. Counter: vary your own JR timing.
- **Hard hit select** (Jorisimo): close in aggressively at an angle so their first-hit aim has to move a long way, then hit-select. [TEST-ME]
- **Strafe into the hit select** (all creators): a sideways approach means their hit pushes you at an angle and you land in a better spot. Approach angle matters more than the strafe itself.
- **KB direction** (Reddit): run into them right before their first hit. Half your forward velocity survives, so you take less knockback. Good on side-on bridge fights.
- **Last-hit JR:** JR on the second-to-last hit of a close-HP trade, to try to land the final hit.
- **Projectile pickup / re-combo:** a projectile to restart a broken combo.
- **Hit-and-disengage:** take a good exchange and back off before their pickup. Best when you're ahead on HP (game sense > combo).
- **Momentum reset** (Mousery): break and re-enter a trade to reset sprint and spacing. Good against jump resetters, bad against constant S-tappers.
