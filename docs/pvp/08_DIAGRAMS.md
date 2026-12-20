# 08 · Diagrams

## Reach geometry
![reach](img/reach_geometry.svg)
Aim along your own eye line for the full 3.0 blocks. Aiming at the feet on flat ground loses about 0.47 blocks. If they're on a block above you, they lose reach to you while you keep yours (05 §3).

## Hit-select timeline
![timeline](img/trade_timeline.svg)

## Combo lock: the four locks (01 §9)
```
  (1) AIRBORNE ~11 ticks   ──┐
  (2) PUSHED 1.5–3 blocks  ──┤   if you re-hit every ~10 ticks from 2.5–3.0 blocks,
  (3) ABOVE YOU (reach tax)──┤   all four stay true, so they can't hit back
  (4) SEES YOU ~1 RTT LATE ──┘
  Break any one: land early (block/wall) · close distance (projectile/pearl/you over-ran) · make them miss (air-strafe)
```

## Spacing band
```
 you ●───────────[ 2.0 ]──────[ 2.5 ═══ SWEET SPOT ═══ 3.0 ]──────── whiff ▶
            they can counter        you reach, they're at the edge      too far: combo lost
```

## Fight state machine (decision cycle)
```
NEUTRAL ──approach + strafe──▶ FIRST CONTACT
   ▲                               │
   │          ┌──── you hit first ─┴─ they hit first ───┐
   │          ▼                                          ▼
   │     HOLD COMBO ◀── hit-select / JR on hit 2 ── LOSING TRADE
   │     (space 2.5–3, track low)                (JR, air-strafe, block-under, projectile)
   │          │ combo breaks                             │ escaped
   └── reset/disengage ◀─────────────── REASSESS (HP, gear, void, 3rd party) ──▶ FINISH
```

*(Want this as an editable whiteboard? It's easy to move into one later.)*
