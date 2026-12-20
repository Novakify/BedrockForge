# 05 · Aim, reach and spacing

![reach geometry](img/reach_geometry.svg)

## 1. How reach is measured
Reach is the distance from your **eye** (1.62 above your feet) to the point where your aim ray first **enters** the target's 0.6 × 1.8 hitbox. The survival limit is **3.0 blocks** [CONFIRMED-VANILLA]. Hive validates on the server with its own tolerance [TEST-ME].

Consequence: the longest *horizontal* reach comes from a ray that stays **horizontal**, so your crosshair sits at your own eye height on their front face.

## 2. Where to aim: the geometry

Same elevation, ray hitting their front face at height *a*:

| Aim height on target | Horizontal reach you get |
|---|---|
| 1.62 (their eyes / your eye level: chin or neck) | **3.00** |
| 0.9 (waist) | 2.91 |
| 0.0 (feet) | **2.53** |

**"Aim at the feet for more reach" is false for targets on your level** [MYTH]. Why does it *feel* true?
1. **Tracking:** a hit sends them up about 1.15 blocks. If you aim low, the rising hitbox passes up through your crosshair and you keep hitting it. If you aim high, they rise out of your crosshair.
2. **They're above you** (mid-combo, or they're on higher ground): their feet are the closest part of their box to your eye, so low aim *is* correct there.
3. **They're airborne and coming down:** lower-body aim meets them as they fall.

| Situation | Aim at | Why |
|---|---|---|
| Both grounded, neutral | **Neck / upper chest** (your eye line) | Maximum reach |
| Starting a combo (they just went up) | **Waist → follow upward** | They rise into your crosshair |
| Holding a combo (they're above you) | **Feet / lower legs**, the closest box edge | Their low edge is nearest your eye |
| You're airborne above them | **Head / upper chest** | Their top edge is nearest your eye |
| They're standing above you (block, stairs) | **Feet** | Same idea |
| They're below you | **Head** | Same idea |
| They're strafing | **Centre torso, lead slightly** in the direction they're moving | Biggest margin for error. You see them in the past (01 §1) |
| Narrow bridge | Neck height, and keep your crosshair **on the side away from the void** | So that a miss doesn't send you strafing toward the void |

**One rule:** aim at the part of their hitbox that's **closest to your eye**, and if they're moving vertically, aim slightly ahead of their path.

## 3. Elevation is an asymmetric reach advantage [DERIVED, High within the vanilla model]
Say you stand *h* blocks lower than the opponent.
- Your eye (1.62) sits inside their box's vertical span (h to h+1.8) whenever **h ≤ 1.62**, so you keep **all 3.0 blocks** of horizontal reach.
- Their eye (h+1.62) is above your box's top (1.8) whenever **h > 0.18**. They have to aim downward, which costs them reach:

| You are lower by | Your horizontal reach | Theirs |
|---|---|---|
| 0.25 | 3.00 | 3.00 |
| 0.5 | 3.00 | 2.98 |
| 1.0 | 3.00 | **2.89** |
| 1.5 | 3.00 | **2.69** |

That 0.1–0.3 block difference is about 1–2 ticks of sprint distance, which is often the difference between hitting and missing. This is why **low ground, hit selecting (you land first) and getting knocked up less (JR) all tend to win**. It's also why *towering* is good against rushers but bad at melee range. [PLAYER-OBS] agrees: the Mousery and Master Bed Wars transcripts both mention it.

## 4. Spacing
- **Optimal range while holding a combo: 2.5–3.0 blocks.** Inside your reach and at the edge of theirs. (This is a coaching target. Measure your own: 17's HUD can show distance.)
- Too close (< 2): they can hit you back even from an awkward angle.
- Too far (> 3): you whiff, they land, and the combo is lost.
- Each hit pushes them about 1.5–3 blocks. Your sprint covers about 0.28 blocks/tick (about 5.6 blocks/s), so over a 10-tick window you cover about 2.8 blocks. **On flat ground a sprint chase matches the knockback almost exactly.** You only need to tap off speed when they JR or hit a wall. [DERIVED] Med.
- Outspacing (wiki term): landing your first hit from right at 3.0 while they need 2.9.

## 5. Practising aim (legitimate)
- **Two-block drill** (transcript): stand 3 blocks from a 2-high pillar. Strafe A-D and keep your crosshair on the top block, then switch top ↔ bottom on a beat.
- **Rising tracking:** a bot or partner jumps repeatedly. Keep your crosshair on their waist through the whole arc.
- **Sensitivity:** pick a cm/360 (the distance your mouse moves for a full turn) where one wrist-plus-arm sweep covers 180°. Both creators run low sensitivity with high-ish DPI (800 DPI at 14–17 in-game). Change it in steps of 2 and stay on a setting for at least a week.
- Look at the **player, not the crosshair** (MidF tutorial transcript). Your peripheral vision handles the crosshair.
