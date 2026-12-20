# 09 · Myth vs fact

| Claim | Verdict | Why |
|---|---|---|
| "Aim at their feet for more reach" | **[MYTH] on flat ground** | Eye-to-hitbox geometry: feet aim gives 2.53 vs 3.00 horizontal. Low aim helps tracking when they're rising or above you (05) |
| "Higher CPS = more damage" | **[MYTH]** | Damage is capped by the ~10-tick immunity window. More CPS only lands the next hit sooner (10 → 16 CPS is about 19 ms) |
| "Higher CPS = less knockback taken / more given" | **[OUTDATED / server-dependent]** | Vanilla Bedrock applies knockback during i-frames, so it's partly true there. PocketMine servers don't. Hive staff (2020): "this really isn't how it works" |
| "Click in multiples of 2 / exactly 12 butterfly or 14 jitter CPS so your hits register" | **[MYTH]** | Immunity is a timer. Evenly spaced clicks matter, the number doesn't |
| "Never jump reset on the first hit" | **[FACT, with a better reason]** | The first hit's timing can't be predicted; the second hit comes about 0.5 s later, so it can. Reacting to hit 1 is impossible (01, 03 §1) |
| "A JR cancels knockback" | **Partly** | It cuts horizontal knockback (sprint-jump +0.2 toward them, about half), but you're still airborne. Mistimed JRs make things worse |
| "Counter-strafing (A/D) = a jump reset without jumping" (Mousery) | **[THEORY], mechanically different** | A/D taps change your angle and their aim, not the knockback physics. The results can look similar: you avoid their pickup. [TEST-ME] |
| "Sprint-resetting adds knockback on Hive" | **[TEST-ME]** | That's a Java mechanic. On Hive it's unproven and disputed. It definitely controls spacing |
| "Crits / jump-crits" | **[MYTH] on Hive** | Hive has no crits. Jumping only changes knockback and spacing |
| "Strafing right is better because brains prefer A" | **[THEORY]** | Habit asymmetry is real but personal. Measure yours; don't assume |
| "Low ground wins" | **[FACT]** within limits | Asymmetric reach: you keep 3.0, the higher player loses about 0.1–0.3 (05 §3) |
| "Whoever hits the ground first gets the combo" | **[FACT]** (direction), timing [TEST-ME] | Being grounded gives you acceleration and a JR while they're still airborne (01 §9) |
| "Hive BedWars knockback changed from Treasure Wars" | **[MYTH]** | Staff, twice (2024, 2026): the code is identical |
| "Snowballs are the only way to combo on Hive" | **[MYTH]** | They were the easiest. Bows and fireballs, plus HS/JR, start combos in BedWars |
| "Double clicking is allowed if your mouse does it" | **Grey area** | Rules ban *enabling* double-click and debounce below 10 ms. Stock hardware isn't policed, but high CPS can get you kicked. Don't depend on it |
| "Toggle sprint / CPS counter / hitbox viewer = cheating" | **[MYTH]** | All explicitly allowed (support.playhive.com, Jul 2026) |
| "Freelook is fine, it's only visual" | **[MYTH] on Hive** | Explicitly banned (freelook / 360 perspective) |
| "FOV 90 / sensitivity X is the best" | **Preference** | Disable dynamic FOV (zoom changes your aim). Keep sensitivity in a range where one arm sweep turns about 180° |
| "On high ping, straightline and spam; on low ping, strafe and time" | **[THEORY]**, plausible | Your aim lags on high ping, so strafing hurts you more. Spamming covers uncertain arrival times. Untested |
| "You can't jump reset while airborne" | **[FACT]** | You need to be on the ground to jump |
