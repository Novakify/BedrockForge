// Renderer Foundation - World FX: Haze + Mist, drawn on the world's own targets right after the World FX pass (or on
// their own with any other sky: vanilla, LyricsForge), before glass / water / the hand / the HUD. Original code for
// Renderer Foundation (by Novak).
//
// Reference: the Purxiy client's "Haze" and "Mist" (Reina0613 / OwlStorm / 1j01 - their code is locked; their settings
// and their descriptions were the brief, the light model is ours):
//   Haze  "a soft haze of colour over the world around you": colour, strength, height above the ground, a clear space
//         around you, drift, a glow toward the sun and moon, players and mobs keep their colours
//   Mist  "soft autumn mist that hangs low in the world": density, height, clear space, banks that roll by, warm sun
//         rays through it, players and mobs show clearly through it
//
// Both are integrals along the view ray, not a screen tint:
//   * haze: exponential height fog, solved in closed form (no march): thick at the ground, thinning above it; the
//     colour drifts slowly between the palette's two colours across the world (low-frequency noise in world space)
//   * mist: a thin low layer with banks in it - a short jittered march (6-12 taps, by distance) through 3D value noise
//     that rolls with the wind; forward scattering lights it toward the sun, and beams cut through it
// Everything in linear light; the clear radius fades in softly so there is never a visible wall.
cbuffer C : register(b0) {
    float4 c0;  // xyz = camera forward, w = tan(fovx/2)
    float4 c1;  // xyz = camera right,   w = tan(fovy/2)
    float4 c2;  // xyz = camera up,      w = time (s)
    float4 c3;  // x = flags (1 BGRA, 2 haze on, 4 mist on, 8 haze spares creatures, 16 mist spares creatures, 32 the particles are drawn by PSWorldFxAtmosSoft, 64 puddles without the screen-space mirror, 128 (one-draw storm) puddles mirror the half-size picture of the frame, 256 Cyberspace's TV start-up is drawn at Present (PostFx: hand + HUD included), not here), y = ground (world y), z = quality 0..1, w = frame seed
    float4 c4;  // xy = target size, z = scene row pitch (bytes), w = depth row pitch (bytes)
    float4 c5;  // xyz = camera position (world, wrapped for noise), w = time of day (0 noon .. 1)
    float4 c6;  // haze colour A (linear), w = strength
    float4 c7;  // haze colour B (linear), w = height (blocks)
    float4 c8;  // haze: x = clear radius, y = drift, z = glow, w = which half PSWorldFxWxOne draws (2 the sky's pixels, 3 the world's)
    float4 c9;  // mist colour (linear), w = density
    float4 c10; // mist: x = height, y = clear radius, z = drift, w = rays
};
cbuffer A : register(b1) {   // the things that move by themselves (from Bedrock Forge): upright cylinders, camera-relative
    float4 aInfo;
    float4 aPos[24];
    float4 aDim[24];
    // Ambience (Purxiy "glowing particles drifting through the world around you"), appended after the blur's layout
    float4 amb0;   // rgb = colour A (linear), w = amount 0..2 (0 = off)
    float4 amb1;   // rgb = colour B (linear), w = size
    float4 amb2;   // x = glow, y = speed, z = twinkle, w = range (blocks)
    float4 amb3;   // x = style (0 motes, 1 stardust, 2 petals, 3 snow), y = 1: near ones melt into bokeh, z = 1: they swirl aside, w = daylight share
    // hit / jump effects (Bedrock Forge BF_GetFxEvents): camera-relative position, w = age (s)
    float4 evP[16];
    float4 evK[16];  // x = kind (1 jump, 2 hit, 3 crit, 4 landing), y = a (landing: fall speed), z = seed
    float4 fx0;      // jump circles: rgb, w = size (0 = off)
    float4 fx1;      // x = jump duration, y = jump glow, z = splash size (0 = off), w = splash duration
    float4 fx2;      // splash colour A, w = splash glow
    float4 fx3;      // splash colour B, w = ripple glow (0 = off)
    float4 fx4;      // ripple colour, w = ripple duration
    float4 fx5;      // x = ripple ring, y = crit stars, z = shockwave size (0 = off), w = shockwave glow
    float4 fx6;      // shockwave colour, w = events
    // cosmetics around you (Purxiy trail / aura / halo): your feet and your path, camera-relative
    float4 pl;       // xyz = your feet, w = yaw (radians); pl.w < -50: unknown
    float4 trP[32];  // the trail: xyz = a point of your path, w = age (s), newest first
    float4 cs0;      // trail colour, w = duration (s) (0 = off)
    float4 cs1;      // x = width, y = glow, z = style (0 line, 1 path, 2 helix, 3 stardust), w = points
    float4 au0;      // aura colour, w = size (0 = off)
    float4 au1;      // x = speed, y = glow, z = style (0 orbit, 1 fireflies, 2 spiral, 3 constellation), w = 1: you see it first person
    float4 ha0;      // halo colour, w = size (0 = off)
    float4 ha1;      // x = glow, y = height above the head, z = design (0 seraph, 1 sigil, 2 crown, 3 stardust, 4 eclipse, 5 fallen), w = 1: first person
    // Chroma (Purxiy): the world waits in grey, colour blooms where you walk
    float4 chP[48];  // where you have been: xyz camera-relative, w = age (s)
    float4 ch0;      // rgb = the tone the world waits in (linear), w = how much colour it keeps (-1 = Chroma off)
    float4 ch1;      // x = brush (blocks), y = memory (s), z = 1: living things keep their colour, w = points
    // Radiance (Purxiy): glowing outlines on players / mobs / items
    float4 rad0;     // rgb = colour (linear), w = width (px)
    float4 rad1;     // x = glow, y = fill, z = flow speed, w = 1: on
    // Weather (Purxiy): glassy rain, soft snow, embers
    float4 wx0;      // x = mode (0 rain, 1 snow, 2 fire), y = intensity, z = wind, w = size
    float4 wx1;      // x = range (blocks), z = thunderstorm amount 0..1 (it comes and goes gradually), w = 1: on
    // Bokeh (Purxiy): sharp where you look, creamy light behind
    float4 bk0;      // x = focus mode (0 auto, 1 distance, 2 tilt-shift), y = focus distance, z = sharp band 0..1, w = blur (0 = off)
    float4 bk1;      // x = highlights, y = 1: nearer than the focus blurs too, z = fringe, w = -
    // Place Animation (Purxiy): light on a block as it is placed / broken (events kind 5 / 6)
    float4 pa0;      // rgb = colour (linear), w = duration (s) (0 = off)
    float4 pa1;      // x = glow, y = 1: broken blocks too
    float4 trB;      // the trail's bounding sphere: xyz centre (camera-relative), w = radius (0 = none)
    float4 wxL;      // lightning: x = flash 0..1, y = bolt azimuth (rad), z = near 0..1, w = bolt age (s) (-1 = none)
    // [Purxiy] Block Outline: the block you aim at (glided), Wings, Cape (Bedrock Forge 2026-11-17)
    float4 bo0;      // rgb colour (linear), w = line width px (0 = off)
    float4 bo1;      // xyz the block's low corner (camera-relative), w = glow
    float4 bo2;      // x = fill, y = style (0 glow, 1 clean, 2 corners), z = the face you look at (0..5, -1 none)
    float4 wg0;      // wings colour (linear), w = size (0 = off)
    float4 wg1;      // x = design (0 seraph, 1 butterfly, 2 prism), y = glow, z = flap, w = sign: first person too, |w| - 1 = s since they came on
    float4 cp0;      // cape colour (linear), w = glow (0 = off)
    float4 cp1;      // second colour, w = design (0 silk, 1 aurora, 2 starfield)
    float4 cp2;      // x = sway, y = your speed (0..1.6), z = 1: in the air
    // [Purxiy] Cyberspace / Cute World (Bedrock Forge 2026-11-17): whole-world looks
    float4 cy0;      // Cyberspace: rgb accent (linear), w = reality 0..1 (how far the world turns digital; 0 = off -> -1)
    float4 cy1;      // x = glow, y = circuits, z = scan interval (s), w = sign: data sky on / off, |w| - 1 = seconds since Cyberspace came on
    float4 cu0;      // Cute World: rgb blush / heart colour (linear), w = softness (-1 = off)
    float4 cu1;      // x = hearts amount, y = sparkles, z = pastel strength, w = 1: on
    float4 ink[24];  // Gold Ink puddles: xyz the hit (camera-relative), w = age + seed * 100000 (seed 0..999)
    float4 inkInfo;  // x = how many, y = how long they stay (s), z = colour mode (0 single, 1 gradient, 2 neon mix, 3 dark)
    float4 inkD[24]; // xy = the way each puddle was thrown (xz, from you to the one hit)
    float4 pl2;      // your head: x = yaw (radians), y = pitch (radians, + = looking down), z = 1: known
};
ByteAddressBuffer gScene : register(t0);
ByteAddressBuffer gDepth : register(t1);

int2   clampPx(int2 p) { return clamp(p, int2(0, 0), int2(c4.xy) - 1); }
// (performance, 2026-12-30) a half-size picture of this very frame, drawn by PSWorldFxLow from the game's colour
// target (in the downsample draw itself t6 is that target) - what the one-draw storm knows of the frame under it
Texture2D<float4> gLow : register(t6);
SamplerState      gLin : register(s0);
float  rawDepth(int2 p) { p = clampPx(p); return float(gDepth.Load(uint(p.y) * uint(c4.w) + uint(p.x) * 4u) & 0xFFFFFFu) / 16777215.0; }
static int2 gPx;   // the pixel being shaded (for effects that read the scene under them)
static float2 gPxF;  // the same as floats (its ddx tells a coarse shading rate)
static const float CY_ON = 0.80;      // Cyberspace's start-up (cyTv): the tube is back on (it opens 0.58 - 0.95); from here the digital front walks out from you
float3 sceneAt(int2 p) {
    p = clampPx(p);
    uint  v = gScene.Load(uint(p.y) * uint(c4.z) + uint(p.x) * 4u);
    float3 c = float3(v & 255u, (v >> 8) & 255u, (v >> 16) & 255u) / 255.0;
    return (uint(c3.x) & 1u) != 0u ? c.bgr : c;
}
float viewZ(float d) { return 0.025 / max(1.0 - d, 1e-7); }
bool  isSky(float d) { return d >= 0.99999; }
float ign(float2 p) { return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715)))); }
float hash13(float3 p) { p = frac(p * 0.1031); p += dot(p, p.zyx + 31.32); return frac((p.x + p.y) * p.z); }
float vnoise3(float3 p) {
    float3 i = floor(p), f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = lerp(lerp(hash13(i), hash13(i + float3(1, 0, 0)), f.x), lerp(hash13(i + float3(0, 1, 0)), hash13(i + float3(1, 1, 0)), f.x), f.y);
    float b = lerp(lerp(hash13(i + float3(0, 0, 1)), hash13(i + float3(1, 0, 1)), f.x), lerp(hash13(i + float3(0, 1, 1)), hash13(i + float3(1, 1, 1)), f.x), f.y);
    return lerp(a, b, f.z);
}
float fbm2(float3 p) { return vnoise3(p); }   // (one octave: the second cost as much as the rest of the mist and was not seen)
float hash12b(float2 p) { float3 q = frac(float3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return frac((q.x + q.y) * q.z); }
float vnoise2(float2 p) {
    float2 i = floor(p), f = frac(p); f = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(hash12b(i), hash12b(i + float2(1, 0)), f.x), lerp(hash12b(i + float2(0, 1)), hash12b(i + float2(1, 1)), f.x), f.y);
}

// 1 = open world, 0 = inside a player / mob / item box
float stillWorld(float3 q) {
    float k = 1.0;
    int   n = min(int(aInfo.x), 24);
    [loop] for (int i = 0; i < n; ++i) {
        float3 d = q - aPos[i].xyz;
        if (d.y < -0.2 || d.y > aDim[i].x + 0.1) continue;
        k = min(k, smoothstep(aPos[i].w - 0.05, aPos[i].w + 0.10, length(d.xz)));
    }
    return k;
}

struct VSOut { float4 pos : SV_Position; };

// optical depth of exponential height fog exp(-(y - g) / H) from the camera along rd for t blocks (closed form)
float hazeDepth(float camY, float3 rd, float t, float g, float H) {
    float y0 = (camY - g) / H;
    float k  = rd.y * t / H;
    float e0 = exp(-max(y0, -8.0));
    return abs(k) < 1e-4 ? e0 * t : e0 * t * (1.0 - exp(-k)) / k;
}

float3 hash33(float3 p) {
    p = frac(p * float3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return frac((p.xxy + p.yxx) * p.zyx);
}
// Ambience: one light per 2-block cell (if the cell's dice say so), found by walking the view ray through the cells
// (a 3D DDA, at most ~28 cells). Snow and petals fall: the grid itself scrolls, so they never pop at a cell edge.
float3 ambience(float3 rd, float dist, float night, float t, float2 px) {
    float amount = amb0.w;
    if (amount <= 0.0) return 0;
    int    style = int(amb3.x + 0.5);
    float  C     = style == 1 ? 1.5 : 2.0;
    float  range = amb2.w;
    float  dayK  = lerp(amb3.w, 1.0, night);                     // how many stay out by day
    float  sp    = amb2.y;
    float3 scroll = style == 3 ? float3(0.25, 1.1, 0.10) * t * sp       // snow: falls, a little wind
                  : style == 2 ? float3(0.45, 0.55, 0.20) * t * sp      // petals: drift down and along
                  : float3(0.08, -0.05, 0.06) * t * sp;                // motes / stardust: a slow drift
    float3 o   = c5.xyz + scroll;                                  // the ray in the scrolled grid
    float  tMax = min(dist, range);
    float3 cell = floor(o / C);
    float3 stp  = sign(rd);
    float3 inv  = 1.0 / max(abs(rd), 1e-5);
    float3 nb   = (cell + max(stp, 0.0)) * C;
    float3 tNext = abs(nb - o) * inv;
    float3 tDel  = C * inv;
    float3 acc = 0;
    float  tt  = 0;
    [loop] for (int k = 0; k < 22 && tt < tMax; ++k) {
        float3 h = hash33(cell + 0.37);
        if (h.x < amount * 0.5 * dayK) {
            float3 m  = (cell + 0.32 + 0.36 * hash33(cell * 1.71 + 4.1)) * C;
            float  ph = h.y * 6.2831;
            m += float3(sin(t * 0.7 * sp + ph), sin(t * 0.5 * sp + ph * 1.3) * 0.6, cos(t * 0.6 * sp + ph)) * 0.12 * C * (style >= 2 ? 0.6 : 1.0);
            // a particle is only seen by rays that pass through its cell: its glow must be gone before the cell wall,
            // or every particle sits in a faint see-through box (seen in game)
            float3 lo = m - cell * C, hi = (cell + 1.0) * C - m;
            float  margin = min(min(min(lo.x, hi.x), min(lo.y, hi.y)), min(min(lo.z, hi.z), 1e3));
            float3 rel = m - o;                                       // camera-relative
            if (amb3.z > 0.5) {                                       // they swirl aside as you move through them
                float r0 = length(rel);
                float push = min(0.9 * exp(-r0 * r0 * 0.6), 0.5 * margin);
                rel += normalize(rel + 1e-4) * push;
                margin -= push;
            }
            float tp = dot(rel, rd);
            if (tp > 0.25 && tp < tMax) {
                float  dd   = length(rel - rd * tp);
                float  size = amb1.w * (style == 1 ? 0.035 : style == 3 ? 0.07 : style == 2 ? 0.10 : 0.075) * (0.6 + 0.8 * h.z) * (1.0 + tp * 0.035);   // (seen in game at 4K: the first sizes read as dust; far ones grow a little so they stay visible)
                float  coc  = amb3.y > 0.5 ? max(0.0, 2.2 - tp) * 0.03 : 0.0;   // near ones: a soft round bokeh
                float  r    = size + coc;
                float  core = exp(-dd * dd / (r * r));
                float  halo = amb2.x * exp(-dd / (r * 4.0)) * 0.22 * smoothstep(0.8, 3.5, tp);   // close ones: no big fog ball
                float  tw   = 1.0 - amb2.z * (0.5 + 0.5 * sin(t * (2.0 + 3.0 * h.y) + ph * 3.0));   // twinkle / breathe
                float  fade = smoothstep(tMax, tMax * 0.65, tp) * (r > size ? size * size / (r * r) * 1.6 + 0.12 : 1.0);
                float3 cc   = lerp(amb0.rgb, amb1.rgb, h.z);
                if (style == 3) cc = lerp(float3(0.85, 0.90, 1.0), cc, 0.25);   // snow stays white
                float  win  = smoothstep(margin, margin * 0.45, dd);          // zero at the cell wall: no box
                win *= smoothstep(0.3, 1.3, tp);                              // one brushing the lens fades instead of filling the view
                // (2026-11-19, "the particles aren't as shiny"): a white-hot heart in every light, and each style its own
                // shape - stardust flashes four-point stars, petals are turning ovals with a lit edge, snow catches glints
                float3 v   = rel - rd * tp;
                float3 ax  = normalize(cross(rd, float3(0, 1, 0)) + float3(1e-4, 0, 0)), ay = cross(ax, rd);
                float  x   = dot(v, ax) / r, y = dot(v, ay) / r;
                float  hotC = exp(-dd * dd / (r * r * 0.16));
                float  shape = core;
                if (style == 1) {                                             // stardust: star spikes, flashing in turn
                    float fl = pow(saturate(sin(t * (1.3 + h.y) + ph * 5.0)), 5.0);
                    shape += (exp(-abs(x) * 0.5 - y * y * 9.0) + exp(-abs(y) * 0.5 - x * x * 9.0)) * (0.25 + 1.2 * fl);
                } else if (style == 2) {                                      // petals: a turning oval, lit along one side
                    float  ang = t * (0.8 + h.x) * sp + ph;
                    float2 q   = float2(cos(ang) * x + sin(ang) * y, -sin(ang) * x + cos(ang) * y) * float2(0.75, 1.5 + 0.8 * abs(sin(ang * 0.7)));
                    float  e   = dot(q, q);
                    shape = smoothstep(1.3, 0.7, e) * (0.75 + 0.5 * saturate(q.x)) + exp(-e * 0.8) * 0.2;
                    hotC *= 0.4;
                } else if (style == 3) {                                      // snow: a soft flake that catches glints
                    float g = pow(saturate(sin(t * 4.0 + ph * 7.0)), 12.0);
                    shape += g * (exp(-abs(x) * 0.8 - y * y * 12.0) + exp(-abs(y) * 0.8 - x * x * 12.0)) * 0.8;
                }
                // (release audit: by day every light burned to a white blob over the sky - heavy-handed. In daylight the white heart and
                //  the halo step back so the light keeps its colour; at night it is as it was.)
                acc += (cc * (shape * 2.2 + halo * lerp(0.8, 1.6, night)) + float3(1.0, 0.98, 0.95) * hotC * lerp(0.55, 1.6, night)) * tw * fade * win * lerp(0.62, 1.0, night);
            }
        }
        // the next cell along the ray
        if (tNext.x < tNext.y && tNext.x < tNext.z) { tt = tNext.x; tNext.x += tDel.x; cell.x += stp.x; }
        else if (tNext.y < tNext.z) { tt = tNext.y; tNext.y += tDel.y; cell.y += stp.y; }
        else { tt = tNext.z; tNext.z += tDel.z; cell.z += stp.z; }
    }
    return acc;
}

// Jump Circles, Hit Splash, Ripple, Shockwave: light painted onto whatever surface is there (the pixel's own world
// point from the depth buffer), so rings follow steps and slopes instead of floating on a flat disc.
// Gold Ink puddles (round 3, Fernando: "every hit leaves its own puddle, they stack and stay, different colours, very
// vibrant, glowing neon"). One per hit from RF's own list; each picks a neon colour from its seed (the module's two
// colours are two of them), lands a little off the hit point so repeated hits spread out, and glows - a hot core, a
// bright rim, a halo on the ground round it - fading only at the very end of its life.
float3 inkNeon(float s) {
    int i = int(frac(sin(s * 91.7 + 3.1) * 43758.5453) * 7.0);
    return i == 0 ? fx2.rgb : i == 1 ? fx3.rgb : i == 2 ? float3(1.0, 0.10, 0.62) : i == 3 ? float3(0.05, 0.85, 1.0)
         : i == 4 ? float3(0.45, 1.0, 0.10) : i == 5 ? float3(0.62, 0.20, 1.0) : float3(1.0, 0.45, 0.02);
}
float3 inkPuddles(float3 P, float upN, float t) {
    int n = min(int(inkInfo.x + 0.5), 24);
    if (n <= 0 || fx1.z <= 0.0 || upN < 0.6) return 0;
    float3 L = 0;
    float life = max(inkInfo.y, 1.0);
    float topAge = 1e9, topA = 0.0; float3 topC = 0, haloL = 0;
    [loop] for (int i = 0; i < n; ++i) {
        float age = frac(ink[i].w / 100.0) * 100.0, seed = floor(ink[i].w / 100.0) / 1000.0;
        float3 c = ink[i].xyz;
        float3 dv = P - c;
        if (dv.y > 0.3 || dv.y < -2.6) continue;
        // (round 5, from Fernando's own clips of the Purxiy Hit Splash, frame by frame: a STARBURST under the one hit -
        //  a white-hot core fading into the colour, 9-13 long tapering fingers each ending in a round bulb, splats flung
        //  2-4 blocks out mostly one way, specks, and a soft glow over the whole patch. Every hit lays another; they stay.)
        float Sz = fx1.z * (0.9 + 0.35 * frac(seed * 3.7));
        float2 dirT = normalize(inkD[i].xy + float2(1e-4, 0));
        float2 sideT = float2(-dirT.y, dirT.x);
        float2 q = dv.xz - (float2(frac(seed * 31.0), frac(seed * 57.0)) - 0.5) * 0.5 * fx1.z;   // a little off each time
        float rq = length(q);
        if (rq > 4.5 * Sz) continue;
        float an = atan2(q.y, q.x);
        // (round 6, Fernando: "too star-like, the same pattern reused". Every splatter is its own now: a lumpy core of
        //  2-3 merged blobs, 5-14 fingers at random angles - some clumped, some stubby, some long - each wobbling, some
        //  forking, ending in a drop; flung splats are elongated irregular drops, not stars.)
        float  H0 = hash12b(float2(seed * 977.0, 3.1));
        float dm = 9.0;
        [unroll] for (int ck = 0; ck < 3; ++ck) {
            float h1 = hash12b(float2(seed * 977.0, 10.0 + float(ck))), h2 = hash12b(float2(seed * 977.0, 20.0 + float(ck)));
            float2 cc = (float2(h1, h2) - 0.5) * 0.55 * Sz * step(0.5, float(ck));
            float  rcc = Sz * (0.32 + 0.22 * hash12b(float2(seed * 977.0, 30.0 + float(ck)))) * (ck == 0 ? 1.0 : 0.75);
            float  aq = atan2(q.y - cc.y, q.x - cc.x);
            float  dc = length(q - cc) - rcc * (1.0 + 0.10 * sin(aq * 3.0 + h1 * 30.0) + 0.06 * sin(aq * 7.0 + h2 * 20.0));
            float  hh = saturate(0.5 + 0.5 * (dm - dc) / 0.12);
            dm = lerp(dm, dc, hh) - 0.12 * hh * (1.0 - hh);
        }
        int   nF = 5 + int(H0 * 10.0);
        float fing = 9.0, tipD = 9.0;
        [loop] for (int fk = 0; fk < nF; ++fk) {
            float ff = float(fk);
            float ha = hash12b(float2(seed * 977.0, 40.0 + ff)), hl = hash12b(float2(seed * 977.0, 60.0 + ff)), hw = hash12b(float2(seed * 977.0, 80.0 + ff));
            float fa = ha * 6.2831853;                                         // anywhere round - clumps and gaps
            float2 fd = float2(cos(fa), sin(fa));
            float Lf = Sz * (0.45 + 2.4 * hl * hl) * (0.75 + 0.5 * saturate(dot(fd, dirT) + 0.6));
            float hh = saturate(dot(q, fd) / Lf);
            float w = Sz * (0.09 + 0.18 * hw) * pow(1.0 - hh, 0.7 + 0.8 * hl) + Sz * 0.025;
            float bend = Sz * (0.25 * (hw - 0.5)) * hh * hh + Sz * 0.04 * sin(hh * 9.0 + ha * 40.0) * hh;
            float2 nrm2 = float2(-fd.y, fd.x);
            float2 cl = fd * hh * Lf + nrm2 * bend;
            fing = min(fing, length(q - cl) - w);
            float2 tip = fd * Lf + nrm2 * Sz * (0.25 * (hw - 0.5) + 0.04 * sin(9.0 + ha * 40.0));
            tipD = min(tipD, length(q - tip) - Sz * (0.04 + 0.08 * hw) * step(0.3, hl));
            if (hw > 0.6) {                                                   // a fork off this finger
                float2 fd2 = normalize(fd + nrm2 * (hw - 0.8) * 2.5);
                float2 o2 = fd * Lf * 0.45 + nrm2 * bend * 0.45;
                float  L2 = Lf * 0.45;
                float  h3 = saturate(dot(q - o2, fd2) / L2);
                fing = min(fing, length(q - o2 - fd2 * h3 * L2) - Sz * 0.05 * (1.0 - h3) - Sz * 0.012);
            }
        }
        float hhm = saturate(0.5 + 0.5 * (dm - fing) / 0.08);
        dm = lerp(dm, fing, hhm) - 0.08 * hhm * (1.0 - hhm);
        dm = min(dm, tipD);
        // splats flung out (mostly along the hit): elongated irregular drops
        float spl = 9.0;
        int nS = 3 + int(hash12b(float2(seed * 977.0, 5.0)) * 6.0);
        [loop] for (int sk = 0; sk < nS; ++sk) {
            float h1 = hash12b(float2(seed * 977.0, 100.0 + float(sk))), h2 = hash12b(float2(seed * 977.0, 120.0 + float(sk))), h3 = hash12b(float2(seed * 977.0, 140.0 + float(sk)));
            float sa = (h1 - 0.5) * 3.0;
            float2 sdir = dirT * cos(sa) + sideT * sin(sa);
            float2 sp = sdir * Sz * (1.5 + 2.4 * h2);
            float2 sq = q - sp;
            float2 sl = float2(dot(sq, sdir), dot(sq, float2(-sdir.y, sdir.x)));
            float  sr = Sz * (0.07 + 0.13 * h3);
            float  wob = 1.0 + 0.18 * sin(atan2(sl.y, sl.x) * 3.0 + h2 * 20.0) + 0.1 * sin(atan2(sl.y, sl.x) * 5.0 + h3 * 30.0);
            spl = min(spl, length(sl * float2(0.45 + 0.35 * h3, 1.0)) - sr * wob);   // stretched along its flight
        }
        float specks = 0.0;
        [unroll] for (int d = 0; d < 20; ++d) {   // (round 7: more fine droplets, like the clip)
            float h1 = hash12b(float2(seed * 977.0, 200.0 + float(d))), h2 = hash12b(float2(seed * 977.0, 220.0 + float(d)));
            float2 dp = float2(cos(h1 * 6.2831853), sin(h1 * 6.2831853)) * Sz * (0.8 + 2.8 * h2);
            float  sr = Sz * (0.018 + 0.04 * frac(h1 * 7.3 + h2 * 3.1));
            specks = max(specks, 1.0 - smoothstep(sr * 0.7, sr, length(q - dp)));
        }
        float blob  = 1.0 - smoothstep(-0.01, 0.015, dm);
        float splat = 1.0 - smoothstep(-0.01, 0.015, spl);
        float ink   = max(max(blob, splat), specks);
        float inner = pow(saturate(1.0 - rq / (0.55 * Sz)), 2.0);   // (round 7: white-hot only right at the heart - the rest keeps its colour)   // white-hot at the core and the splats' hearts
        float halo  = exp(-max(min(dm, spl), 0.0) / (0.06 * Sz)) * (1.0 - ink);   // (Fernando: no mist round it - only a tight glow hugging the ink)
        float rim   = exp(-pow(min(dm, spl) / (0.035 * Sz), 2.0));
        float gloss = 0.0;
        // colour mode
        int   mode = int(inkInfo.z + 0.5);
        float3 col = mode == 0 ? fx2.rgb : mode == 1 ? lerp(fx2.rgb, fx3.rgb, saturate(rq / (2.5 * Sz) + 0.3 * sin(seed * 20.0))) : mode == 2 ? inkNeon(seed) : fx2.rgb;
        float3 hot = lerp(col, float3(1.0, 1.0, 1.0), 0.75);
        float  fade = smoothstep(life, life * 0.75, age);
        float  pop  = 1.0 + 1.0 * exp(-age * 5.0);
        float  pulse = 0.92 + 0.08 * sin(t * 2.0 + seed * 40.0);
        float  crk = 0.0;
        float3 body = mode == 3 ? col * 0.10 + hot * inner * 0.35 : lerp(col, hot, inner) * (0.75 + 0.9 * inner);
        float3 oInk = body * (0.55 + 0.35 * fx2.w) + (mode == 3 ? col * 1.6 : lerp(col, hot, 0.4) * 0.45) * rim * ink;
        float3 oHalo = col * halo * (0.55 + 0.6 * fx2.w);
        float  k = pop * pulse * fade * smoothstep(0.0, 1.1, 2.6 + dv.y);
        if (ink > 0.02 && age < topAge) { topAge = age; topC = oInk * k; topA = ink; }   // the newest lies on top
        haloL += oHalo * k * 0.5;                                                        // the glows add up as they stack
    }
    L = lerp(min(haloL, 1.2), topC, topA);
    return L;
}
// the ripple's neon outline: where the body's edge meets what is behind it (a depth jump), near a fresh hit
float3 rippleEdge(int2 px, float3 P, float zc) {
    int n = min(int(fx6.w), 16);
    float3 L = 0;
    [loop] for (int i = 0; i < n; ++i) {
        int kind = int(evK[i].x + 0.5);
        if (kind != 2 && kind != 3) continue;
        float age = evP[i].w;
        if (age > 0.45) continue;
        float3 dv = P - evP[i].xyz;
        if (length(dv.xz) > 0.8 || dv.y < -1.7 || dv.y > 1.0) continue;
        float w = max(2.0, 3.0 * c4.y / 1080.0);
        float edge = 0.0;
        [unroll] for (int k = 0; k < 4; ++k) {
            int2 o = k == 0 ? int2(1, 0) : k == 1 ? int2(-1, 0) : k == 2 ? int2(0, 1) : int2(0, -1);
            float zz = viewZ(rawDepth(px + o * int(w)));
            edge = max(edge, zz > zc + 0.5 ? 1.0 : 0.0);
        }
        float env = smoothstep(0.0, 0.04, age) * (1.0 - smoothstep(0.25, 0.45, age));
        float flick = 0.8 + 0.2 * sin(age * 70.0 + dv.y * 20.0);
        L += lerp(fx4.rgb, float3(1.0, 1.0, 1.0), 0.35) * edge * env * flick * 1.6 * fx3.w;
    }
    return L;
}
float3 worldEvents(float3 P, bool sky, float t, float upN, float3 rd) {   // upN: how much the surface here faces up (1 = floor)
    int n = min(int(fx6.w), 16);
    if (n <= 0 || sky) return 0;
    float3 L = 0;
    [loop] for (int i = 0; i < n; ++i) {
        float3 c = evP[i].xyz; float age = evP[i].w; int kind = int(evK[i].x + 0.5); float seed = evK[i].z;
        float3 dv = P - c;
        if (kind == 1 && fx0.w > 0.0) {                        // jump: one ring spreading from your feet
            // (Purxiy reference, videos 1 / 5: a THIN neon ring flat on the ground where you took off - creamy white
            //  core, the colour glowing out from it, the hue drifting round the ring (cooler on one side, warmer on
            //  the other), shooting out with a hard ease-out to ~1.3 blocks, then fading.)
            float u = age / max(fx1.x, 0.05);
            if (u < 1.0 && abs(dv.y) < 0.6) {
                float r = length(dv.xz), an = atan2(dv.z, dv.x);
                float R = fx0.w * 1.3 * (1.0 - pow(1.0 - saturate(u * 1.6), 4.0));
                float w = 0.022 + 0.02 * u;
                float core = exp(-pow((r - R) / (w * 0.45), 2.0));
                float glow = exp(-pow((r - R) / (w * 2.2), 2.0)) * 0.55 + fx1.y * 0.18 * exp(-abs(r - R) / (w * 6.0));
                float3 warm = lerp(fx0.rgb, float3(1.0, 0.72, 0.62), 0.35), cool = lerp(fx0.rgb, float3(0.70, 0.72, 1.0), 0.35);
                float3 cc = lerp(cool, warm, 0.5 + 0.5 * sin(an + seed * 6.3 + age * 1.5));
                cc = lerp(cc, r > R ? warm : cool, 0.3);                  // a warmer outer edge, a lavender inner one
                float fade = pow(1.0 - u, 1.1) * smoothstep(0.6, 0.2, abs(dv.y));
                L += (float3(1.0, 0.96, 0.93) * core * 1.6 + cc * glow * 2.0) * fade;
            }
        } else if ((kind == 2 || kind == 3) && (fx1.z > 0.0 || fx3.w > 0.0)) {
            // (in game 2026-11-19: the ink was painted on everything standing in its column - the player you hit, walls,
            //  fences - and read as a bug. It lies on floors only now: surfaces that face up.)
            // (the ink on the ground is its own list now: inkPuddles(), drawn for as long as a puddle stays)
            if (fx1.z > 0.0 && age < 0.45) {   // (Purxiy clip: bright liquid streaks shoot from the blow down to the ground, where the starburst lands)
                float dist0 = length(P);
                int   mode = int(inkInfo.z + 0.5);
                float3 sc = mode == 2 ? inkNeon(seed) : fx2.rgb;
                [unroll] for (int k = 0; k < 8; ++k) {
                    float fk = float(k), h1 = frac(seed * 13.7 + fk * 0.618), h2 = frac(seed * 7.1 + fk * 0.371);
                    float a = h1 * 6.2831853;
                    float3 land = c + float3(cos(a) * (0.6 + 1.2 * h2), -1.25, sin(a) * (0.6 + 1.2 * h2)) * float3(fx1.z, 1.0, fx1.z);
                    float u = saturate(age / (0.18 + 0.08 * h2));
                    float3 hd = lerp(c, land, u * u);                               // falls, faster as it goes
                    float3 ab = (c - land) * 0.35 * (1.0 - u * 0.6);
                    float d1 = dot(rd, ab), d2 = dot(ab, ab), e1 = dot(rd, hd), e2 = dot(ab, hd);
                    float den = d2 - d1 * d1;
                    float uu = den > 1e-6 ? saturate((d1 * e1 - e2) / den) : 0.0;
                    float3 cp = hd + ab * uu;
                    float tz = dot(cp, rd);
                    if (tz < 0.2 || tz > dist0 + 0.05) continue;
                    float dd = length(rd * tz - cp);
                    float fadeS = 1.0 - smoothstep(0.25, 0.45, age);
                    L += lerp(sc, float3(1.0, 1.0, 1.0), 0.6 * (1.0 - uu)) * (exp(-pow(dd / 0.018, 2.0)) * 2.0 + exp(-dd / 0.06) * 0.3) * (1.0 - uu) * fadeS;
                }
            }
            // on the one you hit (Fernando 2026-11-19: "hit the player too, just look better"): no ink smeared on them -
            // a white-hot point where the blow lands, a wave of the splash colours running over the body from it, and a
            // few short rays fanning out across it. Gone in under half a second; a critical lands harder.
            if (fx1.z > 0.0 && upN < 0.6) {
                float u2 = age / 0.42;
                float r3 = length(dv), Sz = fx1.z;
                if (u2 < 1.0 && r3 < 1.1 * Sz) {
                    float R    = 0.85 * Sz * (1.0 - pow(1.0 - u2, 3.0));
                    float wave = exp(-pow((r3 - R) / (0.07 * Sz), 2.0)) * (1.0 - u2);
                    float core = exp(-r3 * r3 / (0.02 * Sz * Sz)) * exp(-age * 18.0);
                    float an   = atan2(dv.y, dot(dv.xz, normalize(float2(-rd.z, rd.x) + 1e-5)));   // round the blow, as you see it
                    float rays = pow(0.5 + 0.5 * cos(an * 7.0 + seed * 40.0), 18.0) * exp(-r3 / (0.45 * Sz)) * exp(-age * 9.0);
                    float3 cc  = lerp(fx2.rgb, fx3.rgb, saturate(r3 / (0.8 * Sz)));
                    L += (cc * (wave * 1.0 + rays * 0.9) + float3(1.0, 0.97, 0.92) * core * 0.9) * (0.5 + fx2.w) * (kind == 3 ? 1.6 : 1.0);
                }
                // (Purxiy reference, video 5: ~100-150 ms after the blow the whole target washes pink-white, then
                //  clears) - the body's box round the hit point
                float2 bxz = dv.xz;
                if (length(bxz) < 0.5 * Sz && dv.y > -1.45 && dv.y < 0.75) {
                    float wash = exp(-pow((age - 0.12) / 0.07, 2.0));
                    L += fx2.rgb * wash * 0.0;   // (round 7: the whole-body white wash was the ugly white flash - gone)
                }
            }
            if (fx3.w > 0.0) {
                // RIPPLE, round 2 (Fernando: "should look more like the reference" - video 3, 142.9-144.9 s @30 fps):
                //  0-60 ms   a white-hot impact ORB at the blow with a fresnel rim and a gold bloom
                //  30-250 ms it opens into a CRESCENT SHELL - the half of a sphere facing away from you, a thick bright
                //            leading rim, a translucent gold inside - growing to ~1.6 blocks and sweeping over the body
                //  to 450 ms the body glows in the colour, a shimmer running over it, then clears
                float u = age / max(fx4.w, 0.05);
                float3 cA = fx4.rgb, cW = float3(1.0, 0.98, 0.94);
                float3 cIn = lerp(cA, cW, 0.45);
                float3 away = c - pl.xyz; away.y = 0.0; away = length(away) > 1e-3 ? normalize(away) : rd;
                float3 Lr = 0;
                float  dist0 = length(P);
                // the orb
                if (age < 0.12) {
                    float ro = 0.11 * (1.0 + age * 3.0);
                    float b0 = dot(c, rd), dd = length(rd * b0 - c);
                    if (b0 - ro < dist0 + 0.05) {
                        float fr = dd / ro;
                        float body = saturate(1.0 - fr * fr) , rim = exp(-pow((fr - 0.92) / 0.10, 2.0));
                        float k = (1.0 - smoothstep(0.06, 0.12, age));
                        Lr += (cW * (body * 2.2 + rim * 2.6) + cA * exp(-fr * 2.2) * 0.8) * k * step(fr, 2.2);
                    }
                }
                // RIPPLE round 5 (Fernando 2026-11-20 + Purxiy clip 4, 64-68 s: "more fluid, perfectly over the skin and
                // armor"). The one you hit turns to glowing glass in the colour: the body itself (its own pixels - the
                // skin / armour texture still reads through) washes in the colour, thin bright rings run out over its
                // surface from the blow, a glassy sheen slides down it, then it all eases out. Only pixels of that body:
                // inside the tight box of the actor the blow landed on, never the ground, never what is behind it.
                [branch] if (dot(dv, dv) < 6.0 && age < 0.62) {   // (perf audit: only pixels near the blow, only while it lives)
                    int   ai = -1; float bd = 1e9;
                    [loop] for (int j = 0; j < min(int(aInfo.x), 24); ++j) {      // the body the blow landed on
                        float3 dj = c - aPos[j].xyz;
                        float  hj = clamp(fmod(aDim[j].w, 1000.0), 0.5, 3.0);
                        float  dd2 = length(dj.xz) + max(0.0, dj.y - hj - 0.3) + max(0.0, -dj.y);
                        if (dd2 < bd) { bd = dd2; ai = j; }
                    }
                    float  hB = ai >= 0 ? clamp(fmod(aDim[ai].w, 1000.0), 0.5, 3.0) : 1.8;
                    float3 db = ai >= 0 ? P - aPos[ai].xyz : dv + float3(0, 1.3, 0);
                    float  rB = ai >= 0 && bd < 1.0 ? aPos[ai].w - (aDim[ai].w > 999.0 ? 0.45 : 0.2) + 0.16 : 0.45;
                    bool   onBody = max(abs(db.x), abs(db.z)) < rB && db.y > 0.16 && db.y < hB + 0.38 && (ai < 0 || bd < 1.0);
                    float  lifeR = 0.62;
                    if (onBody && age < lifeR) {
                        float  u = age / lifeR;
                        float3 sc = sceneAt(gPx); sc *= sc;
                        float  lum = dot(sc, float3(0.3, 0.55, 0.15));
                        float  r3 = length(dv);
                        float  inA = smoothstep(0.0, 0.05, age), outA = 1.0 - smoothstep(0.35, 1.0, u);
                        float  env = inA * outA;
                        // the glass: the colour over the body, brighter where the texture is bright (it keeps its detail)
                        float3 glass = cA * (0.12 + 2.4 * sqrt(lum)) + cIn * 0.06;
                        // rings running out from the blow over the surface: three, thin and bright, easing out
                        float  rings = 0.0;
                        [unroll] for (int rk = 0; rk < 3; ++rk) {
                            float ua = saturate((age - 0.05 * rk) / 0.42);
                            float Rr = 1.6 * (1.0 - pow(1.0 - ua, 2.6));
                            rings += exp(-pow((r3 - Rr) / (0.022 + 0.03 * ua), 2.0)) * (1.0 - ua) * step(0.001, ua) * (1.0 - 0.25 * rk);
                        }
                        // the sheen: a soft diagonal band of light sliding down the body
                        float  sh = db.y - hB * (1.25 - 1.6 * u) + 0.35 * dot(normalize(db.xz + 1e-4), float2(rd.z, -rd.x));
                        float  sheen = exp(-sh * sh / 0.03) * 0.8;
                        // a quick white flash where the blow landed
                        float  hot = exp(-r3 * r3 / 0.03) * exp(-age * 14.0);
                        Lr += (glass * (0.55 + 0.45 * (1.0 - u)) + cW * (rings * 0.9 + sheen * 0.5 + hot * 1.5) + cA * rings * 1.3) * env;
                    }
                }
                // sparks bursting off the body - kept within about a block
                if (age < 0.4) {
                    float dist0b = length(P);
                    float3 rg2 = normalize(cross(rd, float3(0, 1, 0)) + 1e-5), up2 = cross(rg2, rd);
                    [unroll] for (int k = 0; k < 6; ++k) {
                        float fk = float(k), h1 = frac(seed * 9.1 + fk * 0.618), h2 = frac(seed * 4.7 + fk * 0.37);
                        float a = h1 * 6.2831853;
                        float3 dirS = normalize(rg2 * cos(a) + up2 * sin(a) + away * 0.6);
                        float sp = 2.6 + 2.0 * h2;
                        float3 hd = c + dirS * sp * age * (1.0 - age * 1.2);
                        float3 ab = -dirS * 0.18;
                        float d1 = dot(rd, ab), d2 = dot(ab, ab), e1 = dot(rd, hd), e2 = dot(ab, hd);
                        float den = d2 - d1 * d1;
                        float uu = den > 1e-6 ? saturate((d1 * e1 - e2) / den) : 0.0;
                        float3 cp = hd + ab * uu;
                        float tz = dot(cp, rd);
                        if (tz < 0.2 || tz > dist0b + 0.05) continue;
                        float dd = length(rd * tz - cp);
                        Lr += lerp(cA, cW, 0.6 - 0.5 * uu) * exp(-pow(dd / 0.012, 2.0)) * (1.0 - uu) * 2.0 * (1.0 - age / 0.4);
                    }
                }
                if (fx5.x > 0.5 && dv.y < 0.2 && dv.y > -2.4 && upN > 0.6 && age < 0.35) {   // a small, tight impact at the feet (round 4: the big floor rings distracted in PvP)
                    float uf = age / 0.35;
                    float r = length(dv.xz), R2 = 0.85 * (1.0 - pow(1.0 - uf, 3.0));
                    float an2 = atan2(dv.z, dv.x);
                    float rays = pow(saturate(cos(an2 * 9.0 + seed * 30.0)), 10.0) * smoothstep(R2 + 0.25, R2, r) * smoothstep(0.1, R2, r);
                    Lr += (cA * exp(-pow((r - R2) / 0.035, 2.0)) * 1.2 + cW * exp(-pow((r - R2) / 0.012, 2.0)) + cA * rays * 0.8
                           + cA * exp(-r * r / 0.05) * 0.6 * (1.0 - uf)) * pow(1.0 - uf, 1.4);
                }
                if (kind == 3 && fx5.y > 0.5) Lr *= 1.5;
                L += Lr * fx3.w * 1.2;
            }
        } else if ((kind == 5 || (kind == 6 && pa1.y > 0.5)) && pa0.w > 0.0) {   // a block placed / broken: light on its faces
            float u = age / pa0.w;
            if (u < 1.0) {
                float3 q3 = dv - 0.5;                                   // from the block's middle
                float  box = max(max(abs(q3.x), abs(q3.y)), abs(q3.z));
                if (box < 0.56) {
                    float edge = smoothstep(0.38, 0.5, max(max(min(abs(q3.x), abs(q3.y)), min(abs(q3.y), abs(q3.z))), min(abs(q3.x), abs(q3.z))));
                    float k = kind == 5 ? (1.0 - u) * (0.35 + 0.65 * edge) * (1.0 + 1.5 * exp(-age * 18.0))
                                        : smoothstep(0.0, 0.15, u) * (1.0 - u) * edge;   // breaking: the edges flare as it goes
                    L += pa0.rgb * k * (0.5 + pa1.x * 1.3);
                }
            }
        } else if (kind == 4 && fx5.z > 0.0) {                    // landing: a wave runs out through the ground
            // (Purxiy reference, videos 0 / 5: the wave follows the VOXEL GRID - the top face of each ground block the front
            //  passes gets a faint fill and its four edges light up as glowing outlines, a jagged ring of lit blocks
            //  racing out at ~12 blocks/s and fading behind, ~0.55 s.)
            float u = age / 0.6;
            if (u < 1.0 && abs(dv.y) < 0.8 && upN > 0.6) {
                float s  = saturate(evK[i].y / 1.2);
                float3 wp = c5.xyz + P;
                float2 f  = frac(wp.xz);
                float2 bc = floor(wp.xz) + 0.5 - (c5.xz + c.xz);       // this block's centre, from the landing
                float  rb = length(bc);
                float  Rmax = fx5.z * (4.0 + 4.0 * s);
                float  R1 = Rmax * (1.0 - pow(1.0 - u, 1.6));
                float  lit  = exp(-pow((rb - R1) / 0.65, 2.0)) + 0.35 * exp(-pow((rb - R1 * 0.55) / 0.7, 2.0));   // the front + an echo
                lit *= step(rb, Rmax + 0.5);
                float  e  = min(min(f.x, 1.0 - f.x), min(f.y, 1.0 - f.y));
                float  aa = 0.006 * length(P) + 0.004;
                float  core = 1.0 - smoothstep(0.012, 0.012 + aa, e);
                float  glow = exp(-e / 0.06);
                float3 cW = lerp(fx6.rgb, float3(1.0, 0.97, 0.94), 0.65);
                float  fade = pow(1.0 - u, 1.3) * (0.6 + 0.8 * s) * smoothstep(0.8, 0.3, abs(dv.y));
                L += (fx6.rgb * (0.22 + glow * (0.9 + fx5.w * 0.8)) + cW * core * 1.8) * lit * fade;
            }
        }
        // critical hits: 4-point stars burst out from the blow and twinkle away (Purxiy crit stars), drawn in the air
        // along your view ray, hidden behind what is nearer
        if (kind == 3 && fx5.y > 0.5 && age < 0.55) {
            float  dist = length(P);
            float3 rgt = normalize(cross(rd, float3(0, 1, 0)) + 1e-5), upv = cross(rgt, rd);
            float  u = age / 0.55;
            [unroll] for (int k = 0; k < 6; ++k) {
                float  a  = seed * 37.0 + float(k) * 1.047 + 0.4 * sin(seed * 9.0 + float(k) * 3.0);
                float  rr = (0.35 + 0.25 * frac(seed * 13.0 + float(k) * 0.71)) * (1.0 - pow(1.0 - u, 2.5)) * 1.4;
                float3 sp = c + float3(0, 0.15, 0) + (rgt * cos(a) + upv * sin(a)) * rr;
                float  tz = dot(sp, rd);
                if (tz < 0.2 || tz > dist + 0.05) continue;
                float3 off = rd * tz - sp;
                float  sx = dot(off, rgt), sy = dot(off, upv);
                float  sz = (0.20 + 0.10 * frac(seed * 5.0 + float(k))) * (1.0 - u * 0.5);
                float  st = exp(-abs(sx) / (sz * 0.08)) * exp(-abs(sy) / sz) + exp(-abs(sy) / (sz * 0.08)) * exp(-abs(sx) / sz);
                st += exp(-(sx * sx + sy * sy) / (sz * sz * 0.03)) * 1.5 + exp(-(sx * sx + sy * sy) / (sz * sz * 0.5)) * 0.35;
                float  tw = 0.6 + 0.4 * sin(age * 40.0 + float(k) * 2.0);
                L += lerp(fx2.rgb, float3(1.0, 0.98, 0.9), 0.55) * st * tw * pow(1.0 - u, 1.2) * 2.2;
            }
        }
    }
    return L;
}

// ---- cosmetics: trail on the ground behind you, an aura of lights around you, a halo over your head
float segDist2(float2 p, float2 a, float2 b, out float h) {
    float2 pa = p - a, ba = b - a;
    h = saturate(dot(pa, ba) / max(dot(ba, ba), 1e-5));
    float2 d = pa - ba * h;
    return dot(d, d);
}
// ---- Aura "Ascension" (Fernando 2026-11-17: an ascended-warrior aura - original, no characters / names / assets): a
// golden flame shell hugging your silhouette that licks upward to a pointed crown above the head, a hot rim at its
// edge, blue-white arcs of electricity snapping on and off around the body, golden motes rising through it, and its
// light on the ground at your feet. Traced in the plane facing the camera through your body's axis (like the halo),
// depth-tested against the world. au0.w = size, au1.x = speed, au1.y = glow.
float ascFbm(float2 p) { return vnoise2(p) * 0.6 + vnoise2(p * 2.07 + 13.1) * 0.3 + vnoise2(p * 4.13 + 7.7) * 0.1; }
float3 ascension(float3 P, float3 rd, float dist, bool sky, float t, bool fp) {
    float3 L = 0;
    float  S = au0.w, spd = max(au1.x, 0.05), glow = au1.y;
    float3 gold = float3(1.00, 0.72, 0.08), hot = float3(1.00, 0.90, 0.45), ember = float3(1.00, 0.55, 0.10);
    float3 volt = float3(0.62, 0.84, 1.00);
    // its light on the ground round your feet (pulses with the flames)
    if (!sky) {
        float2 g = P.xz - pl.xz;
        float  gy = abs(P.y - pl.y);
        float  fl = 0.85 + 0.15 * sin(t * 9.0 * spd) * sin(t * 13.7 * spd + 1.3);
        L += gold * 0.32 * (0.4 + glow) * exp(-dot(g, g) / (1.6 * S * S)) * smoothstep(0.5, 0.0, gy) * fl;
    }
    if (fp) return L;   // from your own eyes: only its light on the ground (the shell would fill the screen)
    // the closest approach of the view ray to your axis (feet - 0.1 .. 3.3 above them)
    // (Fernando 2026-11-20, Hive: "the energy cuts off when trying to go beyond that box - make the radius bigger"
    //  + a big dim gold wedge over the sky looking up at it.) The traced column now grows with the size (the crown at
    //  size 2 reached 3.75 blocks and was cut at 3.5), its width covers the longest tongues, and a view ray running
    //  nearly along the column (looking steeply up / down at it: the camera-facing plane degenerates and smeared the
    //  flame over the whole sky) fades it out instead.
    float  colH = 3.0 + 1.4 * S;
    float3 A = pl.xyz + float3(0, -0.1, 0), v = float3(0, colH, 0);
    float  b = dot(rd, v), c = dot(v, v), d = dot(rd, -A), e = dot(v, -A);
    float  den = c - b * b;
    if (den < 1e-5) return L;
    float  hu = (e - b * d) / den;                     // along the axis (unclamped)
    // (in game 2026-11-18: a thin gold beam ran from the crown up into the sky - rays passing above your head were
    //  clamped onto the top of the axis, so the crown drew along a line forever. Above the crown / below the feet: none)
    if (hu > 1.06 || hu < -0.04) return L;
    float  h  = saturate(hu);
    float  sc = max(b * h - d, 0.0);                   // along the ray
    float3 Q  = A + v * h, Pr = rd * sc;
    float3 right = cross(float3(0, 1, 0), rd);
    right = dot(right, right) > 1e-4 ? normalize(right) : float3(1, 0, 0);
    float  x  = dot(Pr - Q, right);                    // across (signed), in blocks
    float  y  = hu * colH - 0.1;                       // height above your feet (the crown fades out past the top)
    float  ax = abs(x);
    float  bodyW = 0.30 + 0.26 * S;
    if (ax > 3.2 * bodyW + 0.9 || sc < 0.2) return L;  // nowhere near: done
    float  steep = smoothstep(0.80, 0.55, abs(rd.y));   // along the column: no flat smear
    if (steep <= 0.0) return L;
    // depth: a wall in front hides it; your own body in front lets the front sheet of flame show (fainter)
    if (dist < sc - 1.2) return L;
    float front = (dist < sc - 0.25 ? 0.45 : 1.0) * steep;
    // ---- the flame shell (tuned on an offline preview, 6 passes: no hairline rims, no hard bands, no box at the crown).
    //      f = how far inside the flame (in body widths, > 0 inside): the body's outline grown out, a dome tapering to
    //      a crown, its edge torn into tongues that stream upward (mirrored left / right: no seam down the middle)
    float body = 0.30 + 0.26 * S, top = 2.05 + 0.85 * S;
    float prof = y < 1.7 ? body * (0.82 + 0.18 * saturate((y + 0.1) / 0.9)) : body * pow(saturate((top - y) / (top - 1.7)), 0.75);
    float up   = saturate((y - 0.6) / 1.6);
    float n1   = ascFbm(float2(ax * 2.2 + 3.0 + 0.15 * sin(y * 1.3), y * 1.6 - t * 3.4 * spd));
    float spike = pow(saturate(n1 - 0.45), 1.5) * (0.9 + 1.6 * up);
    float env  = saturate((top + 0.25 - y) / 0.55);
    float R    = (prof + body * (0.35 * (n1 - 0.5) + spike * 1.1)) * env;
    float f    = (R - ax) / body - (1.0 - env);                                // above the crown: well outside
    float ct   = saturate(1.0 - ax / (body * 1.1)) * saturate((y - 1.7) / 0.4) * saturate((top + 0.55 - y) / 0.55);
    float cn   = saturate(ascFbm(float2(x * 5.0, y * 1.1 - t * 4.2 * spd)) - 0.48) * 2.6;
    f = max(f, cn * ct * 2.6 - 0.45);                                            // crown tongues shooting up
    float lowF = saturate((y + 0.15) / 0.45);                                    // it rises from your feet
    if (f > -1.0) {
        float streak = pow(saturate(ascFbm(float2(x * 6.5, y * 0.75 - t * 5.0 * spd)) * 1.4 - 0.35), 2.0);   // licks streaming up
        float dens   = pow(saturate((f + 0.10) / 0.45), 1.2) * (0.30 + 0.70 * streak);
        float edge   = exp(-pow((f - 0.02) / 0.14, 2.0));
        float halo   = f < 0.0 ? exp(f / 0.14) : 0.0;
        float core   = saturate((f - 0.35) / 0.6);
        float flick  = 0.85 + 0.15 * sin(t * 23.0 * spd + y * 4.0) * sin(t * 17.0 * spd + x * 7.0);
        float3 col   = gold * (dens * 1.05 + edge * 0.55) + hot * (edge * 0.45 + core * dens * 0.35) + lerp(gold, ember, 0.5) * halo * 0.22 * (0.3 + glow);
        L += col * flick * lowF * front * (0.8 + 0.5 * glow);
    }
    // ---- rising golden motes
    {
        float2 m  = float2(x, y + t * 1.1 * spd) * float2(5.0, 3.0);
        float2 mi = floor(m), mf = frac(m) - 0.5;
        float  hs = hash12b(mi);
        if (hs > 0.86 && ax < body * 1.6 && y > 0.0 && y < top) {
            float2 o = (float2(hash12b(mi + 3.1), hash12b(mi + 7.3)) - 0.5) * 0.6;
            float  k = exp(-dot(mf - o, mf - o) * 160.0) * (0.6 + 0.4 * sin(t * 8.0 + hs * 40.0));
            k *= smoothstep(top, top * 0.75, y) * smoothstep(0.0, 0.15, y);  // they fade out as they rise (no flat cut at the top)
            L += hot * k * 1.3 * front;
        }
    }
    // ---- electricity: up to three arcs snap on and off round the body, each a jagged bolt along the flame's edge
    [unroll] for (int k = 0; k < 3; ++k) {
        float ep   = t * (2.3 + 0.9 * float(k)) * spd + float(k) * 0.37;
        float ei   = floor(ep), life = frac(ep);
        float sd   = hash12b(float2(ei, float(k) * 7.1));
        if (life > 0.45 || sd < 0.15) continue;                               // off much of the time: a crackle, not a light
        float on   = step(0.35, frac(sin(t * 61.0 + sd * 90.0) * 43758.5));    // it flickers while it lives
        float sgn  = hash12b(float2(sd, 2.2)) > 0.5 ? 1.0 : -1.0;
        float y0   = 0.25 + 1.6 * hash12b(float2(sd, 5.5));
        float len  = 0.55 + 0.6 * hash12b(float2(sd, 9.9));
        float best = 1e9;
        float2 pa  = float2(sgn * body * (0.75 + 0.35 * hash12b(float2(sd, 1.3))), y0);
        [unroll] for (int j = 1; j <= 6; ++j) {
            float  fj = float(j) / 6.0;
            float2 pb = float2(sgn * body * (0.65 + 0.55 * hash12b(float2(sd + fj, 3.7))), y0 + len * fj + 0.12 * (hash12b(float2(sd, fj * 9.0)) - 0.5));
            pb.x += (hash12b(float2(fj * 13.0, sd)) - 0.5) * 0.22;
            float hh;
            best = min(best, segDist2(float2(x, y), pa, pb, hh));
            pa = pb;
        }
        float dd = sqrt(best), w = 0.014 + 0.007 * S;
        float fade = 1.0 - life / 0.45;
        L += (hot * exp(-dd * dd / (w * w)) * 2.6 + volt * exp(-dd / (w * 5.0)) * 0.9 * (0.4 + glow)) * on * fade * front;
    }
    return L;
}
float3 cosmetics(float3 P, float3 rd, float dist, bool sky, float t) {
    float3 L = 0;
    if (pl.w < -50.0) return L;
    bool const fp = length(pl.xyz + float3(0, 1.62, 0)) < 0.6;   // the camera is in your head: first person
    // trail: a glowing ribbon painted on the ground along your path (surfaces near the path's height)
    int n = min(int(cs1.w), 32);
    float3 tbd = P - trB.xyz;
    [branch] if (cs0.w > 0.0 && n > 1 && !sky && dot(tbd, tbd) < trB.w * trB.w) {   // audit: only near the path
        float best = 1e9, bestAge = 0.0, bestY = 0.0, side = 0.0;
        [loop] for (int i = 0; i + 1 < n; ++i) {
            float h;
            float d2 = segDist2(P.xz, trP[i].xz, trP[i + 1].xz, h);
            if (d2 < best) {
                best = d2; bestAge = lerp(trP[i].w, trP[i + 1].w, h); bestY = lerp(trP[i].y, trP[i + 1].y, h);
                float2 dir = trP[i].xz - trP[i + 1].xz;              // which side of the path this point is on (signed)
                side = (dir.x * (P.z - trP[i].z) - dir.y * (P.x - trP[i].x)) / max(length(dir), 1e-4);
            }
        }
        float u = bestAge / max(cs0.w, 0.05);
        if (u < 1.0 && abs(P.y - bestY) < 0.6) {
            // (Fernando 2026-11-19: next to Purxiy the trail "pales". It was one soft line. Now: a white-hot core over the
            //  colour, light flowing back along it, a soft taper at the tail - and each style its own shape.)
            int    st   = int(cs1.z + 0.5);
            float  w    = 0.10 * cs1.x, d = sqrt(best);
            float  life = pow(1.0 - u, 1.2) * smoothstep(0.0, 0.04, bestAge + 0.01);
            float  flow = 0.75 + 0.25 * sin(bestAge * 18.0 - t * 6.0);   // light running back along the path
            float3 col  = lerp(cs0.rgb, float3(1.0, 0.97, 0.94), 0.35 * exp(-bestAge * 3.0));   // fresh end burns whiter
            float  k = 0.0, coreW = 0.0;
            if (st == 1) {                                                // path: a wide glowing band with lit edges
                float W2 = w * 2.4;
                float band = smoothstep(W2, W2 * 0.7, d);
                float edge = exp(-pow((d - W2 * 0.82) / (w * 0.22), 2.0));
                float chev = 0.5 + 0.5 * sin(bestAge * 30.0 - t * 9.0 + abs(side) * 8.0);   // chevrons rolling back
                k = band * (0.25 + 0.25 * chev) + edge * 1.2;
                coreW = exp(-pow(d / (w * 0.35), 2.0)) * 0.5;
            } else if (st == 2) {                                         // helix: two strands twisting round the path
                float ph = bestAge * 14.0 - t * 2.0;
                float o1 = sin(ph) * w * 1.6, o2 = -o1;
                float s1 = exp(-pow((side - o1) / (w * 0.32), 2.0)), s2 = exp(-pow((side - o2) / (w * 0.32), 2.0));
                float front = 0.6 + 0.4 * cos(ph);                         // the strand passing over glows brighter
                float near = smoothstep(w * 2.6, w * 1.9, d);             // only beside the path (not on past its ends)
                s1 *= near; s2 *= near;
                k = s1 * front + s2 * (1.6 - front) * 0.8 + cs1.y * 0.15 * exp(-d / (w * 2.5));
                coreW = (s1 * front + s2 * (1.6 - front) * 0.8) * 0.45;
            } else if (st == 3) {                                         // stardust: twinkling sparks in a faint line
                float2 cell = floor(P.xz * 9.0);
                float  rnd  = frac(sin(dot(cell, float2(12.9898, 78.233))) * 43758.5453);
                float  tw   = pow(saturate(sin(t * 5.0 + rnd * 40.0)), 4.0);
                float2 sp   = (cell + 0.5 + (float2(frac(rnd * 13.7), frac(rnd * 71.3)) - 0.5) * 0.5) / 9.0;   // a round spark in its cell
                float  rr   = length(P.xz - sp) * 9.0;
                float  spark = step(0.72, rnd) * smoothstep(w * 2.2, w * 0.6, d) * exp(-rr * rr * 18.0) * (0.8 + 2.6 * tw);
                k = spark * 1.6 + exp(-pow(d / w, 2.0)) * 0.25;
                coreW = spark * tw * 0.8;
            } else {                                                      // line: a bright ribbon
                k = exp(-pow(d / w, 2.0)) + cs1.y * 0.35 * exp(-d / (w * 3.0));
                coreW = exp(-pow(d / (w * 0.35), 2.0));
            }
            float keep = life * flow * smoothstep(0.6, 0.15, abs(P.y - bestY));
            L += (col * k * 1.5 + float3(1.0, 0.98, 0.95) * coreW * 1.2) * keep;
        }
    }
    // aura / halo are lights in the air: closest approach of the view ray to each (depth-tested against the world)
    [branch] if (au0.w > 0.0 && int(au1.z + 0.5) == 4) L += ascension(P, rd, dist, sky, t, fp && au1.w < 0.5);   // Ascension
    else [branch] if (au0.w > 0.0 && (!fp || au1.w > 0.5)) {
        // (Fernando 2026-11-19: next to Purxiy the auras "pale" - Orbit / Fireflies / Spiral / Constellation were the same
        //  few soft dots. Now every light is a white-hot core in a coloured glow with a comet tail along its path, and
        //  each style has its own structure: Orbit rides a faint ring, Spiral is a double helix, Constellation's stars
        //  are joined by thin lines and flash a four-point spike.)
        int   style = int(au1.z + 0.5);
        int   N     = style == 1 ? 9 : style == 2 ? 2 : style == 3 ? 7 : 6;
        float sz    = au0.w;
        float3 c    = pl.xyz + float3(0, 1.0, 0);
        float  rb   = 0.75 * sz * 1.2 + 1.0 + 0.2 * sz;              // audit: the ray must pass the aura's sphere at all
        float  tc   = dot(c, rd);
        float3 cp   = c - rd * tc;
        if (dot(cp, cp) > rb * rb || tc < -rb) N = 0;
        float3 white = float3(1.0, 0.98, 0.95);
        float3 prevStar = 0; float3 firstStar = 0;
        [loop] for (int i = 0; i < N; ++i) {
            float fi = float(i);
            float tw = 0.78 + 0.22 * sin(t * 3.0 + fi * 2.1);
            float3 head = 0;
            [loop] for (int k = 0; k < (style == 2 ? 22 : 8); ++k) {                      // k = 0: the light; 1..7: its comet tail, back along its path
                float tk = t - float(k) * (style == 2 ? 0.018 : 0.075) / max(au1.x, 0.3);   // the spiral's tail packs tighter: a ribbon, not beads
                float ph = fi / float(N) * 6.2831 + tk * 0.9 * au1.x;
                float r = 0.75 * sz, yy = 0.0;
                if (style == 1) {                                       // fireflies: wander, blink
                    ph = fi * 2.4 + tk * 0.4 * au1.x * (0.6 + frac(fi * 0.37));
                    r *= 0.6 + 0.6 * frac(fi * 0.71);
                    yy = 0.8 * sin(tk * 0.7 * au1.x + fi * 1.7);
                } else if (style == 2) {                                // spiral (Purxiy ref, video 3): comets on a rising helix
                    float cid = fmod(fi, 2.0);                           // two comets, half a turn apart
                    float u = frac(tk * 0.22 * au1.x + cid * 0.5);
                    ph = tk * 6.2831 * 0.55 * au1.x + cid * 3.1416;
                    yy = u * 2.2 - 1.1;
                    r *= 0.85 + 0.15 * sin(u * 3.1416);
                } else if (style == 3) {                                // constellation: fixed stars, the sky slowly turning
                    ph = fi * 2.399 + tk * 0.12 * au1.x;
                    r *= 0.75 + 0.35 * frac(fi * 0.618);
                    yy = (frac(fi * 0.381) - 0.5) * 1.6;
                } else yy = 0.18 * sin(ph * 2.0) + 0.1 * sin(pl.w + ph); // orbit: a tilted ring
                float3 q = c + float3(cos(ph) * r, yy, sin(ph) * r);
                if (k == 0) head = q;
                if (style == 3 && k > 0) break;                          // stars don't streak
                float tp = dot(q, rd);
                if (tp < 0.2 || tp > dist + 0.3) continue;
                float d = length(q - rd * tp);
                float kn = float(k) / (style == 2 ? 22.0 : 8.0);           // 0 head .. 1 end of the tail
                float s = 0.048 * sz * (k == 0 ? 1.0 : 0.85 - 0.64 * kn);   // tapers, never below ~0.2
                float fade = k == 0 ? 1.0 : 0.7 * pow(1.0 - float(k) / (style == 2 ? 22.0 : 8.0), 1.3);
                float blink = style == 1 ? smoothstep(-0.2, 0.6, sin(t * 1.7 + fi * 4.1)) : 1.0;
                float core = exp(-d * d / (s * s * 0.25));               // white-hot centre
                float glow = exp(-d * d / (s * s)) * 1.6 + au1.y * 0.30 * exp(-d / (s * 4.0));
                L += (white * core * 2.4 * (k == 0 ? 1.0 : 0.35) + au0.rgb * glow * 1.4) * fade * tw * blink;
                if (style == 3 && k == 0) {                              // a four-point spike on each star, flashing in turn
                    float3 v = q - rd * tp;
                    float3 ax = normalize(cross(rd, float3(0, 1, 0)) + 1e-5), ay = cross(ax, rd);
                    float  x = dot(v, ax) / s, y = dot(v, ay) / s;   // spikes ~6 radii long
                    float  flash = pow(saturate(sin(t * 0.9 + fi * 1.3)), 6.0);
                    L += (white + au0.rgb) * (exp(-abs(x) * 0.35 - y * y * 6.0) + exp(-abs(y) * 0.35 - x * x * 6.0)) * 0.6 * (0.35 + flash) * tw;
                }
            }
            if (style == 3 && i > 0) {                                   // the lines of the constellation (star to star)
                float3 a = prevStar, b = head, ab = b - a;
                float3 w0 = -a;                                          // ray from the eye (origin) along rd vs segment a..b
                float  bb = dot(rd, ab), cc2 = dot(ab, ab), dd = dot(rd, w0), ee = dot(ab, w0);
                float  den = cc2 - bb * bb;
                float  sc = den > 1e-6 ? saturate((ee - bb * dd) / den) : 0.0;   // (Sunday: the segment's parameter)
                float3 pS = a + ab * sc;
                float  tp = dot(pS, rd);
                if (tp > 0.2 && tp < dist + 0.3) {
                    float d = length(pS - rd * tp), lw = 0.011 * sz;
                    L += (au0.rgb * 1.4 + white * 0.25) * exp(-d * d / (lw * lw)) * (0.6 + 0.4 * sin(t * 1.3 + fi));
                }
            }
            if (i == 0) firstStar = head;
            prevStar = head;
        }
        [branch] if (style == 0 && N > 0) {                              // orbit: the faint ring the lights ride on
            float3 nrm = normalize(float3(0.1 * cos(pl.w), 1, 0.1 * sin(pl.w)));
            float  den = dot(rd, nrm);
            if (abs(den) > 1e-3) {
                float tp = dot(c, nrm) / den;
                if (tp > 0.2 && tp < dist + 0.3) {
                    float3 hp = rd * tp - c;
                    float rr = length(hp - nrm * dot(hp, nrm)), R = 0.75 * sz, w = 0.008 * sz;
                    L += au0.rgb * (exp(-pow((rr - R) / w, 2.0)) * 0.6 + 0.12 * exp(-abs(rr - R) / (w * 6.0)));
                }
            }
        }
    }
    [branch] if (ha0.w > 0.0 && (!fp || ha1.w > 0.5)) {
        // (2026-11-19, against the Purxiy videos: their halos are real glowing TUBES - a white-hot core, the colour round
        //  it and a wide bloom - not a flat line; Seraph has plasma tendrils crawling inside and round it; the Crown halo
        //  floats over the head: a cream ring with eight thin spikes standing up, pearl beads on the tips that flash
        //  star glints, a warm bloom, a slow spin and a gentle bob.) Ray-marched (a torus + spikes), only for the pixels
        //  whose view ray passes near it.
        int   dz   = int(ha1.z + 0.5);
        bool  crown = dz == 2;
        float S    = ha0.w;
        float bob  = 0.025 * sin(t * 1.6) * S;
        // (Novak 2026-12-30: "when i look all the way down my head clips thru and it looks weird ... no matter the size
        //  or distance from the head".) The ring hung over the FEET at a fixed height; the head turns about the neck,
        //  so looking down swung the skull forward and up into the ring's own height at the front. The ring now rides
        //  over the top of the head, wherever the head has turned to, and stays level.
        float3 hd  = float3(0, 0.25, 0);                                  // neck -> middle of the head
        if (pl2.z > 0.5) {
            float sp = sin(pl2.y), cpz = cos(pl2.y);
            hd = float3(-sin(pl2.x) * sp, cpz, cos(pl2.x) * sp) * 0.25;
        }
        float  lift = (crown ? 0.58 : 0.60) + 0.15 * (ha1.y - 1.0) + bob;  // above the head's middle (level head: 2.2 over the feet, as before)
        lift += 0.16 * (1.0 - hd.y / 0.25);                               // head down / up: its corners stand higher than its top did
        float3 hc  = pl.xyz + float3(0, 1.35, 0) + hd + float3(0, lift, 0);
        float R    = (crown ? 0.40 : 0.33) * S;                         // ring radius
        float rt   = (crown ? 0.042 : dz == 0 ? 0.034 : 0.024) * S;     // tube radius
        float tilt = dz == 5 ? 0.38 : dz == 2 ? 0.04 : 0.10;
        float3 nrm = normalize(float3(tilt * sin(pl.w + 0.4 * sin(t * 0.7)), 1, tilt * cos(pl.w + 0.4 * sin(t * 0.7))));
        float3 ax  = normalize(cross(nrm, float3(0, 0, 1)) + float3(1e-4, 0, 0)), az = cross(ax, nrm);
        float spin = t * (crown ? 0.17 : 0.35) + pl.w;                 // ~10 deg/s for the crown
        float tc   = dot(hc, rd);
        float3 cp  = hc - rd * tc;
        float  reach = R + 0.32 * S;
        [branch] if (dot(cp, cp) < reach * reach && tc > 0.2) {
            float t0 = max(tc - reach, 0.2), t1 = min(tc + reach, dist + 0.3);
            float tt = t0, dmin = 1e9, hit = -1.0, tipG = 0.0;
            float3 hp = 0;
            [loop] for (int k = 0; k < 40 && tt < t1; ++k) {
                float3 q  = rd * tt - hc;
                float3 lq = float3(dot(q, ax), dot(q, nrm), dot(q, az));     // halo space: y up the ring's axis
                float  rr = length(lq.xz);
                float  d  = length(float2(rr - R, lq.y)) - rt;              // the torus
                if (crown) {                                                // eight spikes standing on the ring
                    float an = atan2(lq.z, lq.x) - spin;
                    float sec = 6.2831853 / 8.0;
                    float am = (frac(an / sec + 0.5) - 0.5) * sec;
                    float2 cpos = float2(cos(an - am + spin), sin(an - am + spin)) * R;   // nearest spike's foot (back in the ring's frame)
                    float  H = (0.20 + 0.06 * step(0.5, frac((an - am) / sec * 0.5 + 0.25))) * S;   // alternating heights
                    float  yy = lq.y - rt * 0.4;
                    float  u = saturate(yy / H);
                    float  ds = length(lq.xz - cpos) - rt * 0.85 * (1.0 - u);
                    ds = max(ds, max(-yy, yy - H));
                    d = min(d, ds * 0.8);
                    float3 tip = float3(cpos.x, rt * 0.4 + H, cpos.y);
                    tipG = max(tipG, exp(-dot(lq - tip, lq - tip) / (0.00035 * S * S)));
                }
                dmin = min(dmin, d);
                if (d < 0.0015 * S) { hit = tt; hp = lq; break; }
                tt += max(d * 0.9, 0.004 * S);
            }
            float3 hot = float3(1.0, 0.98, 0.95);
            float3 col = ha0.rgb;
            float  glowW = (crown ? 0.055 : 0.06) * S * (0.6 + 0.6 * ha1.x);
            float  bloom = exp(-max(dmin, 0.0) / glowW) * smoothstep(reach, reach * 0.75, length(cp));   // fades out well inside the march window: no disc edge
            float3 Lh = 0;
            if (hit > 0.0) {
                float rr  = length(hp.xz);
                float2 tq = float2(rr - R, hp.y);                           // across the tube
                float  ct = 1.0 - saturate(length(tq) / max(rt, 1e-4));      // 1 at the tube's middle line
                if (crown) {
                    float3 cream = float3(1.0, 0.95, 0.80);
                    float  shade = 0.75 + 0.25 * saturate(hp.y / max(rt, 1e-4) + 0.5);
                    Lh = cream * (0.9 + 0.5 * ct) * shade + col * 0.25;
                } else {
                    // white core, the colour on the inner side, a cooler fringe outside (Seraph: pink in, lavender out)
                    float inner = saturate(-tq.x / max(rt, 1e-4)), outer = saturate(tq.x / max(rt, 1e-4));
                    float3 inC = lerp(col, float3(1.0, 0.78, 0.98), 0.45), outC = lerp(col, float3(0.72, 0.62, 1.0), 0.35);
                    Lh = hot * (1.2 + 0.8 * ct) + inC * inner * 0.8 + outC * outer * 0.6;
                    if (dz == 1) Lh *= 0.35 + 0.65 * step(0.45, frac((atan2(hp.z, hp.x) + t * 0.5) * 1.9099));   // sigil: broken
                    if (dz == 5) Lh *= step(0.24, frac(atan2(hp.z, hp.x) * 0.15915 + 0.1)) * (0.75 + 0.25 * sin(t * 9.0 + atan2(hp.z, hp.x) * 3.0));   // fallen
                    if (dz == 3) Lh *= 0.25 + 1.5 * pow(0.5 + 0.5 * cos((atan2(hp.z, hp.x) + t * 0.4) * 10.0), 18.0);   // stardust: beads of light
                    if (dz == 4) Lh *= 0.35 + 0.75 * smoothstep(-1.0, 1.0, sin(atan2(hp.z, hp.x) - t));            // eclipse: light sweeping round
                }
            }
            float3 glowC = crown ? lerp(float3(1.0, 0.85, 0.40), col, 0.3) : col;
            Lh += glowC * bloom * (crown ? 0.9 : 0.75) * (0.5 + 0.7 * ha1.x) * (hit > 0.0 ? 0.35 : 1.0);
            if (crown) {   // pearl beads on the tips, flashing four-point glints in turn
                Lh += hot * tipG * 2.0;
                float3 q0 = rd * tc - hc;
                float  an0 = atan2(dot(q0, az), dot(q0, ax)) - spin;
                float  flash = pow(saturate(sin(t * 2.3 + floor(an0 / 0.785398) * 1.7)), 12.0);
                float2 sp = float2(dot(cp, ax), dot(cp, nrm));
                Lh += hot * tipG * flash * 3.0;
            }
            [branch] if (dz == 0) {   // Seraph: plasma tendrils crawling in the ring's plane and out past it
                float den = dot(rd, nrm);
                if (abs(den) > 1e-3) {
                    float tp = dot(hc, nrm) / den;
                    if (tp > 0.2 && tp < dist + 0.3) {
                        float3 pq = rd * tp - hc;
                        float  rho = length(pq - nrm * dot(pq, nrm)) / R, th = atan2(dot(pq, az), dot(pq, ax));
                        float  tend = 0.0;
                        [unroll] for (int j = 0; j < 4; ++j) {
                            float fj = float(j);
                            float rj = 0.55 + 0.28 * sin(3.0 * th + t * (1.3 + 0.3 * fj) + fj * 1.7) + 0.12 * sin(5.0 * th - t * 2.1 + fj * 2.3)
                                     + 0.04 * sin(17.0 * th + t * 9.0 + fj);   // crawling, with a fine flicker
                            float arc = smoothstep(0.2, 0.6, sin(th * (1.0 + fj * 0.5) + t * 0.8 + fj * 2.0));   // pieces, not whole loops
                            tend += (exp(-pow((rho - rj) / 0.012, 2.0)) * 0.9 + exp(-pow((rho - rj) / 0.06, 2.0)) * 0.45) * arc;   // a bright thread in a soft wisp
                        }
                        float outA = exp(-pow((rho - 1.0 - 0.35 * (0.5 + 0.5 * sin(th * 2.0 + t * 1.7))) / 0.02, 2.0))
                                   * smoothstep(0.75, 1.0, sin(th * 3.0 - t * 1.1)) * step(1.0, rho);   // arcs leaving the ring
                        Lh += (hot * 0.45 + col * 1.2) * saturate(tend + outA) * smoothstep(1.6, 1.2, rho) + col * 0.18 * smoothstep(1.0, 0.2, rho);   // + the violet haze filling the ring
                    }
                }
            }
            // (audit 2026-11-19, Fernando: "all the other halos need a major quality audit" - Sigil, Stardust, Eclipse and
            //  Fallen were the same plain ring with a different dash. Each now has its own piece, in the ring's plane.)
            [branch] if (dz == 1 || dz == 3 || dz == 4 || dz == 5) {
                float den = dot(rd, nrm);
                if (abs(den) > 1e-3) {
                    float tp = dot(hc, nrm) / den;
                    if (tp > 0.2 && tp < dist + 0.3) {
                        float3 pq = rd * tp - hc;
                        float  rho = length(pq - nrm * dot(pq, nrm)) / R, th = atan2(dot(pq, az), dot(pq, ax));
                        float  pxs = 0.004 * tp / R + 0.004;                    // a pixel, in ring units
                        if (dz == 1) {          // SIGIL: an inner rune ring turning the other way, glyphs, a dashed outer ring
                            float th2 = th + t * 0.6, seg = frac(th2 * 1.909859), su = (seg - 0.5) * 6.2831853 / 12.0 * 0.78;
                            float ring2 = exp(-pow((rho - 0.70) / (0.010 + pxs), 2.0)) + exp(-pow((rho - 0.92) / (0.008 + pxs), 2.0));
                            float tick = exp(-pow(su / (0.012 + pxs), 2.0)) * smoothstep(0.035, 0.0, abs(rho - 0.81) - 0.06);
                            float dia  = 1.0 - smoothstep(0.035, 0.035 + pxs * 2.0, abs(su - 0.11) * 1.4 + abs(rho - 0.81));
                            float seg3 = frac((th - t * 0.25) * 4.7746);       // 30 dashes outside
                            float outer = exp(-pow((rho - 1.18) / (0.010 + pxs), 2.0)) * step(0.35, seg3);
                            Lh += (hot * 0.6 + col * 1.1) * saturate(ring2 * 0.8 + tick + dia * 0.9 + outer * 0.7) * (0.8 + 0.2 * sin(t * 3.0 + th * 2.0));
                            Lh += col * 0.12 * smoothstep(0.95, 0.6, rho);
                        } else if (dz == 3) {   // STARDUST: a band of fine dust glittering round the ring
                            float2 g = float2(th * 9.5493 * 2.0, rho * 14.0);
                            float2 gi = floor(g), gf = frac(g) - 0.5;
                            float  hs = frac(sin(dot(gi, float2(127.1, 311.7))) * 43758.5453);
                            float  tw = pow(saturate(sin(t * 3.0 + hs * 40.0)), 6.0);
                            float  dust = step(0.6, hs) * exp(-dot(gf, gf) / 0.02) * tw;
                            float  band = exp(-pow((rho - 1.0) / 0.22, 2.0));
                            Lh += (hot * 0.8 + col) * dust * band * 1.4 + col * band * 0.10;
                        } else if (dz == 4) {   // ECLIPSE: corona rays streaming off the ring, a diamond-ring flare going round
                            float rays = pow(0.5 + 0.5 * sin(th * 23.0 + 2.0 * sin(th * 7.0 + t * 0.3)), 4.0) * (0.6 + 0.4 * sin(th * 11.0 - t * 0.5));
                            float out1 = step(1.0, rho) * exp(-(rho - 1.0) * (3.5 - 1.5 * rays));
                            float dm = atan2(sin(th - t * 0.8), cos(th - t * 0.8));
                            float flare = exp(-(dm * dm) / 0.01) * exp(-pow((rho - 1.0) / 0.06, 2.0)) * 2.5
                                        + exp(-(dm * dm) / 0.0008) * exp(-abs(rho - 1.0) / 0.5) * 0.8 + exp(-pow((rho - 1.0) / 0.5, 2.0) - dm * dm / 0.3) * 0.25 * step(abs(dm), 0.6);
                            Lh += col * out1 * (0.35 + 0.9 * rays) + hot * flare;
                        } else {                // FALLEN: cracked, shards drifting off the breaks, embers dripping
                            float brk = frac(th * 0.15915 + 0.1);                // the gap is at brk < 0.24
                            float near = exp(-pow((brk - 0.24) / 0.03, 2.0)) + exp(-pow((brk - 0.0) / 0.03, 2.0)) + exp(-pow((brk - 1.0) / 0.03, 2.0));
                            Lh += col * near * exp(-pow((rho - 1.0) / 0.15, 2.0)) * 0.5;   // the broken ends smoulder
                        }
                    }
                }
                if (dz == 5) {   // shards hanging in the gap, embers falling from the broken ends (billboards)
                    [unroll] for (int j = 0; j < 7; ++j) {
                        float fj = float(j);
                        float a  = (-0.1 + (j < 3 ? 0.04 + 0.07 * fj : (fj < 5.0 ? 0.0 : 0.24))) * 6.2831853;
                        float3 P0 = hc + (ax * cos(a) + az * sin(a)) * R;
                        float3 pp;
                        float  sz2, br;
                        if (j < 3) { pp = P0 - float3(0, 0.05 + 0.04 * fj, 0) * S + nrm * (0.03 * sin(t * 1.3 + fj * 2.0)) + (ax * cos(a) + az * sin(a)) * 0.05 * sin(t * 0.9 + fj); sz2 = 0.028; br = 2.0; }
                        else { float u = frac(t * 0.55 + fj * 0.37); pp = P0 - float3(0, u * 0.9 * S, 0); sz2 = 0.016 * (1.0 - 0.6 * u); br = 2.4 * (1.0 - u); }
                        float tz = dot(pp, rd);
                        if (tz < 0.2 || tz > dist + 0.05) continue;
                        float dd = length(rd * tz - pp);
                        Lh += (j < 3 ? (hot * 0.5 + col) : lerp(col, float3(1.0, 0.45, 0.25), 0.5)) * (exp(-pow(dd / (sz2 * S), 2.0)) * br + exp(-dd / (sz2 * S * 3.0)) * 0.25 * br);
                    }
                }
                if (dz == 3) {   // four-point stars orbiting the ring, twinkling
                    [unroll] for (int j = 0; j < 6; ++j) {
                        float fj = float(j), a = fj * 1.0472 + t * (0.5 + 0.12 * fj);
                        float3 pp = hc + (ax * cos(a) + az * sin(a)) * R * (1.08 + 0.12 * sin(t * 0.7 + fj * 2.0)) + nrm * 0.06 * S * sin(t * 1.1 + fj * 1.7);
                        float tz = dot(pp, rd);
                        if (tz < 0.2 || tz > dist + 0.05) continue;
                        float3 off = rd * tz - pp;
                        float3 rg = normalize(cross(rd, float3(0, 1, 0)) + 1e-5), uv2 = cross(rg, rd);
                        float sx = dot(off, rg), sy = dot(off, uv2), sz3 = 0.06 * S;
                        float tw = 0.4 + 0.6 * pow(saturate(sin(t * 2.6 + fj * 1.9)), 3.0);
                        float st = exp(-abs(sx) / (sz3 * 0.07)) * exp(-abs(sy) / sz3) + exp(-abs(sy) / (sz3 * 0.07)) * exp(-abs(sx) / sz3)
                                 + exp(-(sx * sx + sy * sy) / (sz3 * sz3 * 0.03)) * 1.5;
                        Lh += (hot * 0.7 + col * 0.6) * st * tw * 1.2;
                    }
                }
            }
            L += Lh;
        }
    }
    return L;
}

float lum3(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }
float3 chroma(float3 c, float3 P, bool sky, float spareC) {
    // Round 5 (Fernando 2026-12-29, on the round-4 capture: "too different now, super foggy, nothing like the original
    // idea"). Round 4 fixed the wait-then-pop but threw the look away: a soft gradient edge with noise and added light
    // read as fog. The original idea stays - the colour comes back BLOCK BY BLOCK, every block either grey or in colour,
    // the patch edge a staircase of blocks - and only the timing is new:
    //   * point 0 is you, this very frame, so the patch moves with you and the next block turns the moment you near it
    //   * a block eases in over the ~quarter second the front takes to cross it (no pop), with a short rich flash
    //   * the points you leave behind are born under your own disc and swell to the full brush in 1.5 s: the wave that
    //     keeps rolling out behind you
    //   * no haze: the waiting grey keeps the picture's own contrast (the lift that milked it out is nearly gone)
    // chP[i].w = floor(grow * 1000) + fade * 0.999  (grow 0 just born .. 1 full size; fade 1 fresh .. 0 forgotten)
    float keep = max(1.0 - spareC, ch0.w);                         // living things keep their colour
    int   n = min(int(ch1.w), 48);
    float B = ch1.x;                                               // the brush: a patch's full radius, in blocks
    float const R2 = (B + 3.5) * (B + 3.5);
    float3 wq  = P + c5.xyz;
    float3 blk = sky ? wq : floor(wq + normalize(P) * 0.02) + 0.5;      // the block this pixel belongs to
    float3 Pb  = blk - c5.xyz;
    float  jit = sky ? 0.0 : (frac(sin(dot(blk, float3(12.9898, 78.233, 37.719))) * 43758.5453) - 0.5) * 0.5;   // an uneven edge
    float sumE = 0.0, sumA = 0.0;
    [loop] for (int i = 0; i < n; ++i) {
        float3 d = Pb - chP[i].xyz;
        if (dot(d, d) > R2) continue;
        float  g    = floor(chP[i].w) * 0.001;
        float  fade = frac(chP[i].w) / 0.999;
        float  ge   = 1.0 - (1.0 - g) * (1.0 - g) * (1.0 - g);          // swells fast, settles slowly
        float  rr   = B * (i == 0 ? 0.55 : 0.55 + 0.45 * ge) * (0.15 + 0.85 * fade) - (1.0 - fade) * 1.5;
        float  r    = length(float2(d.x, d.z)) + max(abs(d.y) - 3.0, 0.0) * 0.6;
        float  e    = exp(min(3.0 * (rr - r), 30.0));                    // one shape: a smooth union of the discs
        sumE += e;
        sumA += e * (1.0 - g);
    }
    float f     = sumE > 0.0 ? log(sumE) / 3.0 + jit : -50.0;            // this BLOCK's depth inside the colour, in blocks
    float kb    = smoothstep(-0.5, 0.5, f);                              // the block eases in as the front crosses it
    float k     = max(keep, kb);
    float fresh = sumE > 0.0 ? saturate(sumA / sumE) : 0.0;
    float flash = (kb * (1.0 - kb) * 4.0 + 0.5 * exp(-max(f, 0.0) * 1.1) * kb * fresh) * (1.0 - keep);   // turning now / just turned
    float  lc   = lum3(c);
    float3 grey = (0.03 + 0.97 * lc) * ch0.rgb / max(lum3(ch0.rgb), 0.05);        // the waiting world, in the chosen tint
    float3 rich = max(lerp(lc.xxx, c, 1.18), 0.0);                                // colour back, a touch richer than life
    float3 o    = lerp(grey, rich, saturate(k));
    float3 vivid = max(lerp(lc.xxx, c, 2.1), 0.0) * 1.18 + 0.015;                 // the blocks turning: saturated and lit
    return lerp(o, vivid, saturate(flash) * 0.6);
}
// Radiance, round 3 (Fernando 2026-11-20: "v2 looks super ugly - it should look like a lighter version of our
// Ascension aura, not as crazy but very similar, colour customisable, glow"). Every nearby player / mob wears a soft
// flame aura in the Radiance colour: the Ascension shell (body outline grown out, tongues streaming up, a hot rim)
// at about half the strength, no crown spikes or electricity, a few rising motes, a faint glow on the ground.
float3 radFlame(float3 B, float Hh, float3 rd, float dist, float t, float3 col, float seed, float hw) {
    float3 L = 0;
    float  body = max(0.24 + 0.14 * Hh, hw * 1.15);   // (mobs: as wide as they are - a pig is wider than it is tall)
    float3 v = float3(0, Hh + 0.9, 0), A = B;
    float  b = dot(rd, v), c = dot(v, v), d = dot(rd, -A), e = dot(v, -A);
    float  den = c - b * b;
    if (den < 1e-5) return L;
    float  hu = (e - b * d) / den;
    if (hu > 1.02 || hu < -0.03) return L;
    float  h = saturate(hu);
    float  sc = max(b * h - d, 0.0);
    float3 Q = A + v * h, Pr = rd * sc;
    float3 right = cross(float3(0, 1, 0), rd);
    right = dot(right, right) > 1e-4 ? normalize(right) : float3(1, 0, 0);
    float  x = dot(Pr - Q, right), ax = abs(x);
    float  y = hu * (Hh + 0.9);
    if (ax > body * 2.6 + 0.3 || sc < 0.3) return L;
    float  steep = smoothstep(0.80, 0.55, abs(rd.y));
    if (steep <= 0.0 || dist < sc - 1.0) return L;
    float  front = (dist < sc - 0.2 ? 0.5 : 1.0) * steep;
    float  spd = max(rad1.z, 0.2);
    float  top = Hh + 0.85;
    float  prof = y < Hh * 0.85 ? body * (0.85 + 0.15 * saturate((y + 0.1) / 0.8)) : body * pow(saturate((top - y) / (top - Hh * 0.85)), 0.8);
    float  n1 = ascFbm(float2(ax * 2.4 + 3.0 + seed, y * 1.7 - t * 3.0 * spd));
    float  up = saturate((y - 0.5) / 1.4);
    float  R = (prof + body * (0.35 * (n1 - 0.5) + pow(saturate(n1 - 0.45), 1.4) * 1.6 * up)) * saturate((top + 0.5 - y) / 0.6);
    float  f = (R - ax) / body;
    float  lowF = saturate((y + 0.1) / 0.4) * smoothstep(top, top - 0.6, y);   // (no hairline point at the top)
    if (f > -1.2) {
        float streak = pow(saturate(ascFbm(float2(x * 6.0 + seed, y * 0.8 - t * 4.2 * spd)) * 1.4 - 0.35), 2.0);
        float dens = pow(saturate((f + 0.10) / 0.5), 1.3) * (0.10 + 0.90 * streak);
        float edge = exp(-pow((f - 0.02) / 0.15, 2.0));
        float halo = f < 0.0 ? exp(f / 0.30) : 1.0;
        float3 hot = lerp(col, float3(1, 1, 1), 0.30);
        L += (col * (dens * 0.40 + edge * 0.40) + hot * edge * 0.30 + col * halo * 0.16 * (0.4 + rad1.x)) * lowF * front * (0.45 + 0.30 * rad1.x);
    }
    {   // a few motes rising through it
        float2 m = float2(x, y + t * 0.9 * spd) * float2(5.0, 3.0);
        float2 mi = floor(m + seed * 17.0), mf = frac(m) - 0.5;
        float  hs = hash12b(mi);
        if (hs > 0.90 && ax < body * 1.5 && y > 0.0 && y < top) {
            float2 o = (float2(hash12b(mi + 3.1), hash12b(mi + 7.3)) - 0.5) * 0.6;
            L += lerp(col, 1.0, 0.6) * exp(-dot(mf - o, mf - o) * 160.0) * smoothstep(top, top * 0.7, y) * 0.9 * front;
        }
    }
    return L;
}
// Radiance round 4 (Purxiy clip 2, 11-16 s: "glowing outlines on hands, items and mobs" - a crisp light edge hugging
// the silhouette and a soft glow spilling out round it, the body itself faintly lit; + Fernando: "like a lighter
// Ascension") - the outline glow is the look, and soft flame licks rise through the glow (radFlame at low strength).
float3 posAt(int2 p);
float radIn(int2 q, int ai, float zMax) {   // 1 if pixel q is on actor ai and no farther than zMax
    float d = rawDepth(q);
    if (isSky(d)) return 0.0;
    float3 w = posAt(q);
    if (dot(w, w) > zMax * zMax) return 0.0;
    float3 dd = w - aPos[ai].xyz;
    float  hh = clamp(fmod(aDim[ai].w, 1000.0), 0.3, 3.0);
    float  hw = aPos[ai].w - (aDim[ai].w > 999.0 ? 0.45 : 0.2) + 0.14;   // the real half width (+ armour / limbs)
    return (dd.y > 0.13 && dd.y < hh + 0.35 && max(abs(dd.x), abs(dd.z)) < hw) ? 1.0 : 0.0;   // its box, like the game's
}
float3 radiance(int2 p, float3 P, float zc) {
    int n = min(int(aInfo.x), 24);
    float3 rdv = normalize(P);
    float  dist = length(P);
    float3 L = 0;
    float  t = c2.w;
    float  sc = max(rad0.w, 1.0) * c4.y / 1080.0;
    [loop] for (int i = 0; i < n; ++i) {
        float  Hh = clamp(fmod(aDim[i].w, 1000.0), 0.5, 3.0);
        float3 cc = aPos[i].xyz + float3(0, 0.1 + Hh * 0.5, 0);
        if (length(cc.xz) < 0.7 && cc.y > -2.2 && cc.y < 0.2) continue;   // you, from your own eyes
        {   // (in game 2026-11-20: a villager walked into the camera and its fire filled the screen) - the camera inside / at
            //  a body: no aura for it
            float3 cd = -aPos[i].xyz;
            float  hwC = aPos[i].w - (aDim[i].w > 999.0 ? 0.45 : 0.2) + 0.7;
            if (max(abs(cd.x), abs(cd.z)) < hwC && cd.y > -0.5 && cd.y < Hh + 1.2) continue;
        }
        float  tc = dot(cc, rdv);
        if (tc < 0.5 || tc > 64.0) continue;   // (perf audit: no outline work past 64 blocks)
        float3 off = rdv * tc - cc;
        float  pxPerBlock = c4.y / max(tc, 0.5) * 0.9;                    // rough screen size of a block there
        float  reach = 0.8;                                               // the flames reach, in blocks
        if (pxPerBlock * Hh < 10.0) continue;                                // (perf audit 2: specks too small to outline)
        if (abs(off.y) > Hh * 0.5 + 0.4 + reach || length(off.xz) > 0.55 + reach) continue;
        // (round 6, Fernando: "it literally looks like fluid flames - super fluid glow, realistic fire flames, like a
        //  calmer Ascension, not pixelated") Outside the body: how far this pixel is from the silhouette (searched on
        //  12 rays x 8 rings, ring radii dithered per pixel so there are no bands), and whether the body is BELOW it.
        //  Flames: a field of rising noise (advected upward in block units) decides how far the fire reaches here -
        //  tall licking tongues over the head and shoulders, a thinner sheet up the sides - white-hot at the skin,
        //  the colour through the body of the flame, fading at the tips. Smooth everywhere.
        // the fire itself: the smooth Ascension-style flame shell, rising tongues (analytic - no pixel steps)
        bool onB = radIn(p, i, dist + 0.01) > 0.5;
        float hwI = aPos[i].w - (aDim[i].w > 999.0 ? 0.45 : 0.2);
        L += radFlame(aPos[i].xyz + float3(0, 0.1, 0), Hh, rdv, dist, t, rad0.rgb, float(i) * 1.37, hwI) * (1.35 + 0.45 * rad1.x) * (onB ? 0.2 : 1.0);
        // and where the fire meets the body: a white-hot rim hugging the real silhouette (fine rings, a few px)
        if (onB) continue;
        float dmin = 1e3;
        float edgePx = 7.0 * sc;
        [unroll] for (int k = 0; k < 12; ++k) {
            float a = float(k) * 0.5235988 + 0.26;
            float2 dir = float2(cos(a), sin(a));
            [unroll] for (int r = 0; r < 4; ++r) {
                float rr = edgePx * (0.25 + 0.25 * float(r));
                if (rr >= dmin) break;
                if (radIn(p + int2(dir * rr), i, dist - 0.15) > 0.5) { dmin = rr; break; }
            }
        }
        if (dmin > 999.0) continue;
        float3 hot = lerp(rad0.rgb, float3(1, 1, 1), 0.8);
        float  core = exp(-pow(dmin / (0.45 * edgePx), 2.0));
        L += hot * core * (0.9 + 0.5 * rad1.x) + rad0.rgb * exp(-dmin / edgePx) * 0.45;
    }
    return L;
}
// weather: drops / flakes / embers in 1.5-block cells along the view ray (a DDA like the ambience), depth-tested
// weather (audit 2: the 3D cell walk cost 1.9 ms and still read as a few stray streaks): rain / snow / embers on
// cylinders around you at four distances. Each cylinder is cut into thin columns; each column carries drops that fall
// (or rise) through it. A drop is drawn only if that cylinder is nearer than the world at this pixel, so it is
// depth-correct. Four layers make the depth; the near layer is sparse and big, the far ones dense and fine. ~0.3 ms.
static const float LAVA_C = 4.0;
void lavaCellLife(float2 cid, float t, out float2 ctr, out float age, out float per, out float rmax) {
    float h = hash12b(cid + 7.1), h2 = hash12b(cid + 3.3), h3 = hash12b(cid + 9.9);
    per  = 13.0 + 6.0 * h;
    age  = frac(t / per + h) * per;                  // 0 = it just landed
    ctr  = (cid + 0.2 + 0.6 * float2(h2, h3)) * LAVA_C;
    rmax = 0.9 + 1.3 * h3;
}
// the molten drops that make the puddles (lavaCover): each falls in the last 0.8 s before its cell's puddle lands - a
// white-hot head, an orange body, a long glowing tail of heat above it
float3 lavaDrops(float3 rd, float dist, float t) {
    float3 L = 0;
    float  gy = c5.y + pl.y;                                             // the ground: your feet
    float2 ci = floor(c5.xz / LAVA_C);
    [loop] for (int k = 0; k < 25; ++k) {
        float2 cid = ci + float2(k % 5 - 2, k / 5 - 2), ctr; float age, per, rmax;
        lavaCellLife(cid, t, ctr, age, per, rmax);
        float tl = per - age;                                            // seconds until it lands
        if (tl > 0.8) continue;
        float u = 1.0 - tl / 0.8;                                        // 0 high up .. 1 landing
        float3 head = float3(ctr.x, gy + 22.0 * (1.0 - u * u), ctr.y) - c5.xyz;
        float3 tail = head + float3(0, 3.0 + 3.0 * u, 0);
        float3 ab = tail - head;
        float d1 = dot(rd, ab), d2 = dot(ab, ab), e1 = dot(rd, head), e2 = dot(ab, head);
        float den = d2 - d1 * d1;
        float uu = den > 1e-6 ? saturate((d1 * e1 - e2) / den) : 0.0;
        float3 cp = head + ab * uu;
        float tz = dot(cp, rd);
        if (tz < 0.3 || tz > dist + 0.05) continue;
        float dd = length(rd * tz - cp);
        float w = lerp(0.16, 0.03, uu);
        float3 cc = lerp(float3(1.0, 0.85, 0.5), float3(0.9, 0.18, 0.02), sqrt(uu));
        L += cc * (exp(-pow(dd / w, 2.0)) * (2.5 - 2.0 * uu) + exp(-dd / (w * 4.0)) * 0.35 * (1.0 - uu));
    }
    return L;
}
// Weather, rebuilt for the release audit (2026-12-29: "almost nothing visible on a clear sky" - the rain was a few hair
// lines of added light that a bright sky swallowed, the snow drew as upright capsules).
//   * rain and snow are things in the air that COVER what is behind them, so they come back as a veil (rgb premultiplied
//     tone, a = cover) that is laid over the frame, not as light added to it: pale streaks read against a noon sky, a
//     dark hill and a night sky alike. Embers stay light (the returned colour).
//   * six shells round you (1.6 .. 26 blocks), each cut into columns of equal WORLD width, so a flake is as wide as it
//     is tall and streaks keep one thickness; nothing is thinner than ~1.3 shaded pixels (no crawling dashes at the
//     coarse shading rate).
//   * rain: long fast streaks with a bright head, each its own speed / length / lean, the far shells closing into a
//     grey curtain. snow: round soft flakes that sway as they sink, the nearest ones big and out of focus.
float wxPxAng() { return 2.0 * c0.w / c4.x * max(abs(ddx(gPxF.x)), 1.0); }   // the angle one shaded pixel covers
float3 weather(float3 rd, float dist, float t, float night, out float4 veil) {
    veil = 0;
    int   mode = int(wx0.x + 0.5);
    // Thunderstorm (mode 3, Fernando 2026-12-29: "a super hard thunderstorm - fast rain that shifts direction over
    // time, heavy wind that shifts direction over time"): the rain's shells, driven hard. The wind is a direction that
    // wanders round the compass and blows in gusts; every streak leans along it (so the rain slants one way in front
    // of you and the other way behind), falls nearly twice as fast, is longer and closer packed, and the gusts thicken
    // and thin it in waves. A lightning flash lights the rain itself.
    bool  storm = mode == 3;
    if (storm) mode = 0;
    // (Fernando on the first capture: "too heavy, moving really unnatural - like a loop someone is winding forward
    //  and backward". The lean followed the gusts, so every streak swung about eye level like a wiper, and the gusts
    //  switched whole columns on and off. Now the wind only turns slowly (a full swing takes minutes), the lean does
    //  not follow the gusts at all, and a gust only makes the rain a little denser and brighter, smoothly.)
    float windA = t * 0.010 + 0.8 * sin(t * 0.0071);                                  // where the wind comes from (radians)
    float gust  = 0.80 + 0.20 * sin(t * 0.21 + 1.5 * sin(t * 0.083));                 // 0.6 .. 1
    float lh   = length(rd.xz);
    if (lh < 1e-3) return 0;
    float3 L = 0;
    float  ang = atan2(rd.z, rd.x);
    float  slope = rd.y / lh;                                    // height per block of horizontal distance
    [branch] if (mode < 2) {
        float  pxA  = wxPxAng();
        float  inten = wx0.y, size = wx0.w, reach = wx1.x / 24.0;
        // (rain: a touch of Minecraft's own rain blue, and a little chunkier, so it reads as the game's rain made better)
        float3 tone = mode == 0 ? lerp(float3(0.66, 0.76, 0.97), float3(0.24, 0.30, 0.46), night)
                                : lerp(float3(0.97, 0.98, 1.00), float3(0.50, 0.56, 0.70), night);
        if (storm) { inten *= 0.62; tone = lerp(tone, float3(0.50, 0.60, 0.86), 0.55) * 0.85 + float3(0.75, 0.82, 1.0) * wxL.x * 0.7; }
        float  dens = clamp(sqrt(max(inten, 0.05)), 0.6, 1.7);   // more of it: closer columns, not only fuller ones
        float  R = (mode == 0 ? 1.6 : 1.5) * reach;
        [loop] for (int k = 0; k < 6; ++k, R *= 1.75) {
            if (R / lh > dist) break;                            // the world is nearer: this shell (and the farther ones) is hidden
            float fk   = float(k);
            float y    = slope * R;                              // the height of the ray where it meets this shell
            float gap  = (mode == 0 ? 0.26 + 0.07 * fk : 0.22 + 0.08 * fk) / dens;   // blocks between columns
            float cols = floor(6.2831853 * R / gap);
            float colW = 6.2831853 * R / cols;
            float lean = wx0.z * (mode == 0 ? 0.16 : 0.30);       // the wind leans the fall
            if (storm) lean = min(wx0.z, 1.0) * 0.42 * sin(windA - ang);   // along the wind: one way ahead of you, the other behind
            float u    = (ang + lean * y / R + fk * 1.618) / 6.2831853 * cols;
            float c    = floor(u), fu = frac(u) - 0.5;
            float h    = frac(sin(c * 12.9898 + fk * 78.233) * 43758.5453);
            float h2   = frac(h * 91.17 + 0.31), h3 = frac(h * 37.73 + 0.57);
            float a    = 0.0;
            [branch] if (mode == 0) {
                // (performance, 2026-12-30: the same drop, worked out in the order that lets most pixels leave early -
                //  a column that carries no drop, or a pixel more than 3.5 widths from its drop's line (the streak is
                //  under 0.0005 % there), does none of the rest. The rain's draw cost ~0.38 ms at 4K before this.)
                float carry  = step(h3, saturate(0.36 * inten + 0.08 * fk));       // how many columns carry a drop
                [branch] if (carry > 0.0 && abs(fu) < 0.5) {
                float per = (2.6 + 3.2 * h) * (storm ? 0.7 : 1.0);                        // blocks between one drop and the next in this column
                float sp  = (storm ? 22.0 : 15.0) * (0.8 + 0.45 * h2);
                float yy  = (y + t * sp) / per + h3;
                float ph  = frac(yy) * per;                        // 0 at the drop's head, growing up its tail
                // (Fernando on capture 3: "the trajectory still looks fake, like a perfect trajectory". Every streak was
                //  the same ruled line. Now each DROP is its own: a little off its column's centre, tilted a few degrees
                //  its own way on top of the wind's lean, its own length, some of them short dashes.)
                float hd  = frac(sin((c + floor(yy) * 7.31) * 12.9898 + fk * 78.233) * 43758.5453);
                float hd2 = frac(hd * 57.31 + 0.19), hd3 = frac(hd * 23.17 + 0.71);
                float len = (0.55 + 0.75 * h2) * size * (1.0 + 0.12 * fk) * (storm ? 1.35 : 1.0) * (hd3 < 0.22 ? 0.35 : 0.65 + 0.7 * hd2);
                // (release audit: the longest drops of the nearest shell, 2.4 blocks long 1.6 blocks from your eye,
                //  crossed half the screen: the near shells are capped.)
                len = min(len, (1.5 + 0.5 * fk) * size);
                // (2026-12-30, seen again in the puddle capture: one hard white line ~12 degrees tall across the view. A
                //  block-length cap is still a long line for a shell 1.6 - 5 blocks away, so the cap is also an angle:
                //  no drop is taller than ~9 degrees of view, whichever shell it falls in.)
                len = min(len, 0.16 * R);
                float wA  = max(0.0019 * size / (1.0 + 0.35 * fk), 1.3 * pxA);   // half width, as an angle
                float tilt = ((hd - 0.5) * 0.16 + (h - 0.5) * 0.10) * (storm ? 1.5 : 1.0);   // sideways blocks per block of fall
                float fo  = fu - (hd2 - 0.5) * 0.42;
                float dx  = (fo * colW + tilt * (ph - 0.5 * len)) / R;
                [branch] if (abs(dx) < 3.5 * wA && ph < len) {
                float across = exp(-dx * dx / (wA * wA)) * smoothstep(0.5, 0.40, abs(fu));
                float along  = smoothstep(0.0, 0.05 * len, ph) * pow(saturate(1.0 - ph / len), 1.6);
                a = across * along * (k == 0 ? 0.26 : k == 1 ? 0.34 : k == 2 ? 0.40 : 0.46) * (0.7 + 0.5 * h) * (0.6 + 0.7 * hd3) * (storm ? gust : 1.0);
                }
                }
            } else {
                float per = (1.1 + 0.9 * h) / dens;
                float sp  = 1.05 * (0.7 + 0.6 * h2);
                float yy  = (y + t * sp) / per + h3;
                float ph  = (frac(yy) - 0.5) * per;                // blocks above / below the flake
                float sw  = 0.20 * sin(t * (0.5 + 0.6 * h2) + h * 40.0 + floor(yy) * 2.4);   // it sways inside its column
                float dx  = (fu - sw) * colW;
                float rad = max(size * (0.010 + 0.019 * h2) * (k == 0 ? 1.7 : k == 1 ? 1.25 : 1.0), 1.3 * pxA * R);   // real flakes, about three times life size
                float r2  = (dx * dx + ph * ph) / (rad * rad);
                float flake = k == 0 ? smoothstep(1.3, 0.2, r2) * 0.42      // the nearest: a soft out-of-focus disc
                                     : exp(-r2 * 1.3);
                float carry = step(frac(h3 + floor(yy) * 0.618), saturate(0.40 * inten + 0.04 * fk));
                a = flake * carry * smoothstep(0.5, 0.40, abs(fu - sw)) * (0.92 - 0.06 * fk) * (0.55 + 0.45 * h);
            }
            [branch] if (a > 0.0) {
                a *= smoothstep(0.0, 0.6, dist - R / lh);          // it sinks into a wall softly, not with a cut
                veil.rgb += (1.0 - veil.a) * tone * a;
                veil.a   += (1.0 - veil.a) * a;
            }
        }
        // the air itself: rain greys the distance into a curtain, snow whitens it a little
        float murk = (1.0 - exp(-min(dist, 90.0) * 0.011 * inten)) * (mode == 0 ? (storm ? 0.26 : 0.20) : 0.12);
        float3 mt  = mode == 0 ? lerp(float3(0.66, 0.71, 0.78), float3(0.07, 0.085, 0.12), night)
                               : lerp(float3(0.90, 0.92, 0.96), float3(0.12, 0.14, 0.19), night);
        if (storm) mt = float3(0.060, 0.072, 0.095) * lerp(1.0, 0.5, night) + float3(0.55, 0.62, 0.85) * wxL.x * 0.5;   // a dark curtain, lit by the flash
        veil.rgb += (1.0 - veil.a) * mt * murk;
        veil.a   += (1.0 - veil.a) * murk;
        return 0;
    }
    [unroll] for (int k = 0; k < 4; ++k) {
        float R = float(k == 0 ? 2.5 : k == 1 ? 5.0 : k == 2 ? 10.0 : 20.0) * (wx1.x / 24.0);
        if (R / lh > dist) break;                                // the world is nearer: this layer (and the farther ones) is hidden
        float y = slope * R;                                     // the height of the ray where it meets this cylinder
        float cols = 300.0 * (0.45 + 0.55 * float(k)) * wx0.y;   // (rain and snow have their own shells above: this loop is the embers)
        float wa = ang + wx0.z * (mode == 0 ? 0.12 : 0.05) * y / R; // wind leans them
        float u  = wa / 6.2831853 * cols;
        float c  = floor(u), fu = frac(u) - 0.5;
        float h  = frac(sin(c * 12.9898 + float(k) * 78.233) * 43758.5453);
        float h2 = frac(h * 91.17 + 0.31);
        // (Purxiy reference, weather Fire: falling ember STREAKS - motion-blurred orange lines of mixed length with a hot
        //  head - plus faint sparks, not rising dots)
        // (release audit: they were 0.07-block specks drifting UP tail first, one column in fourteen - a clear day showed
        //  nothing. Now they fall, head first, as streaks you can read.)
        float sp = 3.0;
        float per = 3.5;
        float yy = y + t * sp * (0.85 + 0.3 * h2) + h * per;
        float ph = frac(yy / per) * per;                          // where in its drop period this ray is
        float width = (mode == 0 ? 0.08 : mode == 1 ? 0.30 : 0.05) * wx0.w / (1.0 + float(k) * 0.4);
        float len   = 0.30 * wx0.w * (1.2 - 0.15 * float(k));
        float across = exp(-pow(fu / width, 2.0)) * smoothstep(0.5, 0.36, abs(fu));   // zero at the column edge (no seams)
        float along  = mode == 0 ? smoothstep(0.0, 0.25, ph) * smoothstep(len, len * 0.6, ph)
                     : mode == 1 ? exp(-pow((ph - len) / max(len * 0.7, 0.02), 2.0))
                                 : smoothstep(len, len * 0.9, ph) * pow(saturate(1.0 - ph / len), 1.4) * smoothstep(0.0, 0.03, ph);   // head at the bottom, tail fading up
        float head   = mode == 2 ? exp(-pow((ph - len * 0.05) / (len * 0.07), 2.0)) : 0.0;
        if (h2 > 0.55 * wx0.y + 0.15) { along = 0; head = 0; }       // not every column carries one
        float fade = 1.0 - float(k) * 0.18;
        [branch] if (mode == 2) {
            if (k > 2) continue;                                       // (the far shell stays empty: the drops are the show)
            float fl = 0.75 + 0.25 * sin(t * 9.0 + h * 40.0);
            float3 ec = lerp(float3(0.85, 0.12, 0.02), float3(1.0, 0.55, 0.12), pow(saturate(1.0 - ph / len), 2.0));
            float  glow = exp(-pow(fu / (width * 3.5), 2.0)) * smoothstep(0.5, 0.3, abs(fu));
            L += (ec * (across * along * 1.6 + glow * along * 0.45) + float3(1.0, 0.85, 0.55) * across * head * 1.6) * fade * fl;
            // sparks: tiny dim dots in the empty columns, drifting slower
            float sph = frac((y + t * 1.3 + h * 13.0) / 3.0) * 3.0;
            float spk = exp(-pow(fu / (width * 0.6), 2.0)) * exp(-pow((sph - 1.5) / 0.035, 2.0)) * step(0.75, h);
            L += float3(1.0, 0.45, 0.12) * spk * fade * 0.8 * (0.5 + 0.5 * sin(t * 13.0 + h * 70.0));
            continue;
        }
        float3 cc = mode == 0 ? lerp(float3(0.62, 0.70, 0.84), float3(0.20, 0.24, 0.36), night)
                  : mode == 1 ? float3(0.92, 0.95, 1.0) * lerp(1.0, 0.35, night)
                              : float3(1.0, 0.42, 0.10) * (1.3 + 0.7 * sin(t * 7.0 + h * 40.0));
        L += cc * across * along * fade * (mode == 0 ? 0.30 : mode == 1 ? 0.75 : 1.1);
    }
    [branch] if (mode == 2) L += lavaDrops(rd, dist, t);
    return L;
}

// Bokeh: a disc gather from the scene copy, radius from how far the pixel is from the focus; bright taps weigh more
// bokeh (audit: the blur read too weak, max 14 px at 4K, and sharp near edges bled halos into the blur behind them).
// Now ~22 px at blur 0.5, and a nearer sample only counts if its own blur reaches this pixel (gather-as-scatter).
float3 posAt(int2 p);
float bokehCoc(float z, float zf, int mode, int2 p) {
    if (mode == 2) return smoothstep(bk0.z * 0.5, 0.5, abs(float(p.y) / c4.y - 0.55));   // tilt-shift: a sharp band across the screen
    // (Purxiy "Bokeh - real depth of field", Fernando's clips: the subject you look at razor sharp, everything behind
    //  it melting into soft discs of light - a real camera lens.) Sharp from just in front of the focus to a bit past
    //  it ("how much stays sharp" widens it), then the blur grows with depth to full by ~2.5x the focus distance.
    //  The focus itself locks onto the player / mob you are looking at (see bokeh()), not whatever the crosshair grazes.
    float zA = zf * (1.25 + 1.5 * bk0.z) + 0.6;
    float far = smoothstep(zA, zA + max(zf * 1.6, 3.0), z);
    float nearB = bk1.y > 0.5 ? smoothstep(zf * 0.6, zf * 0.25, z) * 0.7 : 0.0;
    return max(far, nearB);
}
float3 bokeh(int2 p, float z, bool sky) {
    int mode = int(bk0.x + 0.5);
    float zf = bk0.y;
    if (mode != 1) {   // auto: the nearest thing round the crosshair (5 taps, so a thin gap does not throw it to the sky)...
        float2 cc = c4.xy * 0.5, sp = c4.xy * float2(0.035, 0.03);
        zf = viewZ(rawDepth(int2(cc)));
        zf = min(zf, viewZ(rawDepth(int2(cc + float2(sp.x, 0))))); zf = min(zf, viewZ(rawDepth(int2(cc - float2(sp.x, 0)))));
        zf = min(zf, viewZ(rawDepth(int2(cc + float2(0, sp.y))))); zf = min(zf, viewZ(rawDepth(int2(cc - float2(0, sp.y)))));
        // ...and a player / mob near the middle of the view wins: the subject stays in focus
        float3 fwd = normalize(posAt(int2(cc)));
        [loop] for (int i = 0; i < min(int(aInfo.x), 24); ++i) {
            float3 ac = aPos[i].xyz + float3(0, 1.0, 0);
            float  da = length(ac);
            if (da > 1.2 && dot(ac / da, fwd) > 0.975) zf = min(zf, da);
        }
        zf = clamp(zf, 1.5, 300.0);
    }
    float zz = sky ? 1e4 : z;
    float Rmax = bk0.w * 34.0 * c4.y / 2160.0;   // audit 2: 44 px + 16 taps cost 3-4.7 ms at 4K
    float R = bokehCoc(zz, zf, mode, p) * Rmax;
    float3 own = sceneAt(p); own *= own;
    if (R < 0.75) return own;
    float3 acc = own; float ws = 1.0;
    float ga = ign(float2(p)) * 6.2831;
    // the sky is smooth already: a light 5-tap blur there; the world 10 taps with the depth test
    int   N  = sky ? 5 : 10;
    float iN = 1.0 / float(N);
    [loop] for (int k = 0; k < N; ++k) {
        float r = sqrt((float(k) + 0.5) * iN) * R, a = ga + float(k) * 2.39996;
        int2  q = p + int2(cos(a) * r, sin(a) * r);
        float3 c = sceneAt(q); c *= c;
        float w = 1.0 + bk1.x * 6.0 * smoothstep(0.55, 0.95, lum3(c));
        [branch] if (!sky) {
            float dS = rawDepth(q);
            float zS = isSky(dS) ? 1e4 : viewZ(dS);
            if (zS < zz - 0.5) w *= saturate(bokehCoc(zS, zf, mode, q) * Rmax - r + 1.0);   // a nearer, sharper thing does not smear back here
        }
        acc += c * w; ws += w;
    }
    float3 o = acc / ws;
    float coc = R / max(Rmax, 1e-3);
    return o + float3(0.55, 0.42, 0.95) * bk1.z * 0.04 * coc * smoothstep(0.4, 0.9, lum3(o));   // a faint lilac fringe
}



// ---- [Purxiy] Block Outline: the 12 edges of the block you aim at, as depth-tested lines of light; the face you look at
// lit faintly. Only pixels whose ray passes the block's sphere do any work.
float segRayDist(float3 rd, float3 A, float3 B, out float tRay) {   // closest approach of the view ray (from the camera) to AB
    float3 u = B - A, w0 = -A;
    float  b = dot(rd, u), c = dot(u, u), d = dot(rd, w0), e = dot(u, w0);
    float  D = max(c - b * b, 1e-6);
    float  tc = saturate((e - b * d) / D);                   // a = dot(rd, rd) = 1
    tRay = b * tc - d;
    return length(w0 + rd * tRay - u * tc);
}
float3 blockOutline(float3 rd, float3 P, float dist, bool sky) {
    if (bo0.w <= 0.0) return 0;
    float3 lo = bo1.xyz - 0.002, hi = bo1.xyz + 1.002, cen = bo1.xyz + 0.5;
    float  tc = dot(cen, rd);
    float3 cp = cen - rd * tc;
    if (dot(cp, cp) > 1.2 || tc < -1.0) return 0;
    float  pxRad = c4.y / (2.0 * c1.w);                          // screen px per radian
    int    style = int(bo2.y + 0.5);
    float3 L = 0;
    [unroll] for (int k = 0; k < 12; ++k) {
        // edges: 4 along x, 4 along y, 4 along z
        int ax = k / 4, j = k % 4;
        float3 A = lo, B = lo;
        float2 o = float2(j & 1, j >> 1);
        if (ax == 0) { A = float3(lo.x, lerp(lo.y, hi.y, o.x), lerp(lo.z, hi.z, o.y)); B = float3(hi.x, A.y, A.z); }
        else if (ax == 1) { A = float3(lerp(lo.x, hi.x, o.x), lo.y, lerp(lo.z, hi.z, o.y)); B = float3(A.x, hi.y, A.z); }
        else { A = float3(lerp(lo.x, hi.x, o.x), lerp(lo.y, hi.y, o.y), lo.z); B = float3(A.x, A.y, hi.z); }
        float t;
        float dd = segRayDist(rd, A, B, t);
        if (t < 0.05 || (!sky && t > dist + 0.04)) continue;       // behind the camera / hidden by the world
        float px = dd / max(t, 1e-3) * pxRad;                      // distance from the lnK in screen px
        float w  = bo0.w * 0.5;
        float lnK = 1.0 - smoothstep(w - 0.6, w + 0.6, px);
        if (style == 2) {                                          // corners: only the ends of each edge
            float3 q = rd * t;
            float  along = dot(q - A, normalize(B - A));
            lnK *= step(abs(along - 0.5), 0.5) * (1.0 - step(0.2, min(along, 1.0 - along)));
        }
        float glowK = style == 1 ? 0.0 : bo1.w;
        float cm = 1.0;
        if (style == 2) {   // corners: the glow too stays at the corners
            float3 q2 = rd * t;
            float  al = dot(q2 - A, normalize(B - A));
            cm = 1.0 - smoothstep(0.16, 0.24, min(al, 1.0 - al));
        }
        L += bo0.rgb * (lnK * 1.25 + glowK * 0.45 * exp(-px / (3.0 + 6.0 * bo1.w)) * cm);
    }
    // the face you look at, faintly filled (a soft inner glow toward its edges)
    if (!sky && bo2.z >= 0.0 && bo2.x > 0.0) {
        float3 q = P - bo1.xyz;                                    // in the block, 0..1
        if (all(q > -0.01) && all(q < 1.01)) {
            int f = int(bo2.z + 0.5);
            float on = f == 0 ? step(q.y, 0.01) : f == 1 ? step(0.99, q.y) : f == 2 ? step(q.z, 0.01) : f == 3 ? step(0.99, q.z) : f == 4 ? step(q.x, 0.01) : step(0.99, q.x);
            float2 uv = f < 2 ? q.xz : f < 4 ? q.xy : q.zy;
            float  e  = min(min(uv.x, 1.0 - uv.x), min(uv.y, 1.0 - uv.y));
            L += bo0.rgb * on * bo2.x * (0.35 + 0.65 * exp(-e * 9.0));
        }
    }
    return L;
}

// ---- [Purxiy] Wings + Cape: shapes in the air behind you, traced as planes (like the halo); `over` = a translucent
// layer they lay over the world (rgb, a), the return value is light added on top
float sdSeg(float2 p, float2 a, float2 b) { float2 pa = p - a, ba = b - a; return length(pa - ba * saturate(dot(pa, ba) / dot(ba, ba))); }
float3 wingsCape(float3 rd, float dist, float t, inout float4 over, inout float capeT) {
    float3 L = 0;
    if (pl.w < -50.0) return L;
    bool  fp  = length(pl.xyz + float3(0, 1.62, 0)) < 0.9;   // (wider: sneaking / swimming moved the eye)
    float yaw = pl.w;
    float3 fwd  = float3(-sin(yaw), 0, cos(yaw));
    float3 side = float3(cos(yaw), 0, sin(yaw));
    float3 up   = float3(0, 1, 0);
    // -------- wings
    [branch] if (wg0.w > 0.0 && !fp) {   // (Fernando: never in first person - one wing showed at the edge of the view)
        int   design = int(wg1.x + 0.5);
        float S = wg0.w;
        // (Purxiy reference, video 1: the wings pop in folded down the back, then sweep up and out with an overshoot in
        //  ~0.45 s; after that a slow flap - spread, a raised V, spread - about one beat a second and a bit)
        float age  = abs(wg1.w) - 1.0;
        float open = 1.0 - exp(-age * 7.0) * cos(age * 11.0);   // 0 folded .. 1 open, overshooting a little past it
        float beat = sin(t * 4.8 * (0.85 + 0.6 * cp2.z));
        float flap = wg1.z * (0.10 + 0.12 * cp2.z) * beat;
        float elev = wg1.z * (0.16 + 0.10 * cp2.z) * (0.5 + 0.5 * beat);       // the raised V on the up-beat
        float3 A0 = pl.xyz + up * 1.38 - fwd * 0.20;
        // (Novak 2026-12-30: "the wings, they just clip out" looking straight down.) The wings were two flat sheets
        // standing exactly upright behind the back: seen from above they were edge-on - two thin lines. They lean
        // back now (a little always, like real wings; further the higher the camera stands over you), so from above
        // you look down onto their faces.
        float3 wSee = normalize(-(pl.xyz + up * 1.4));               // from the wing roots to the camera
        float  wLean = 0.30 + 0.75 * saturate(wSee.y) * saturate(wSee.y);
        float3 wUp = normalize(up * cos(wLean) - fwd * sin(wLean));
        [unroll] for (int sgn = -1; sgn <= 1; sgn += 2) {
            float fold = 0.22 + flap;                              // how far back the wing sweeps from the side (radians)
            float3 wOpen = normalize(side * float(sgn) * cos(fold) * cos(elev) - fwd * sin(fold) * cos(elev) + wUp * sin(elev));
            float3 wShut = normalize(-up * 0.85 + side * float(sgn) * 0.25 - fwd * 0.45);   // folded: hanging down the back
            float3 w = normalize(lerp(wShut, wOpen, open));
            float3 A = A0 + side * float(sgn) * 0.10;
            float3 X = normalize(lerp(side * float(sgn), wUp, saturate(open)));   // the wing plane's second axis (up when open)
            float3 n = normalize(cross(w, X));
            float3 vax = normalize(cross(n, w));
            if (dot(vax, X) < 0.0) vax = -vax;
            float den = dot(rd, n);
            if (abs(den) < 1e-4) continue;
            float tp = dot(A, n) / den;
            if (tp < 0.2 || tp > dist + 0.05) continue;
            float3 h = rd * tp - A;
            float u = dot(h, w) / S, v = dot(h, vax) / S;           // u: out along the wing, v: up (in the wing's own plane)
            if (u < 0.0 || u > (design == 0 ? 2.1 : 1.45) || (design == 0 && (v > 0.8 || v < -1.3))) continue;
            float inside = 0.0, rim = 0.0, pat = 0.0;
            float4 bfly = 0;
            if (design == 1) {                                     // butterfly: a big upper lobe, a smaller lower one
                // (in game 2026-11-19: both lobes ended on a straight vertical line at the back - "cut off". They now
                //  narrow into the shoulder: the height is squeezed toward the root, so each lobe is a teardrop)
                float pin = lerp(0.16, 1.0, smoothstep(0.0, 0.42, u));
                float2 pv = float2(u, v / pin);
                float d1 = length((pv - float2(0.55, 0.38)) / float2(0.62, 0.48)) - 1.0;
                float d2 = length((pv - float2(0.42, -0.30)) / float2(0.42, 0.36)) - 1.0;
                float ang = atan2(v, u);
                float d  = min(d1, d2) * pin + 0.012 * (0.5 + 0.5 * sin(ang * 22.0));     // (audit: scalloped edge, not a bubble)
                inside = 1.0 - smoothstep(-0.02, 0.02, d);
                rim    = exp(-abs(d) * 30.0);
                // wing anatomy: veins fanning from the root, a dark margin band with white spots, cells between the veins
                float vf   = frac(ang * 2.8648 + 0.5 * u);                                   // ~9 veins across the fan
                float vein = exp(-pow((vf - 0.5) / (0.035 + 0.02 * u), 2.0)) * smoothstep(0.1, 0.3, u);
                float band = smoothstep(-0.16, -0.06, d);                                     // the margin
                float spf  = frac(ang * 5.73);
                float spot = exp(-pow((spf - 0.5) / 0.16, 2.0) - pow((d + 0.09) / 0.025, 2.0));
                bfly = float4(vein, band, spot, 1.0);
                pat = 0.5 + 0.5 * smoothstep(0.1, 0.9, u);
            } else if (design == 0) {                              // seraph: three tiers of layered feathers (Purxiy reference)
                // primaries (long, at the outer half), secondaries under the arm, small coverts on top: the topmost
                // tier that covers this point is the one drawn; each feather is lighter at its root, a touch of lilac
                // toward the tip, with a dark line where it overlaps the next one
                float2 p = float2(u, v);
                float2 a0 = float2(0.0, 0.02), a1 = float2(0.42, 0.44), a2 = float2(1.08, 0.40);
                float dArm = min(sdSeg(p, a0, a1) - 0.10, sdSeg(p, a1, a2) - 0.075);
                float best = 9.0, sepK = 0.0, shaftK = 0.0, alongK = 0.0, tierK = 0.0;
                [unroll] for (int tier = 2; tier >= 0; --tier) {      // primaries first, so higher tiers win
                    int   N  = tier == 2 ? 11 : tier == 1 ? 13 : 15;
                    float d1 = 9.0, d2 = 9.0, axq = 9.0, hq = 0.0;
                    [loop] for (int k = 0; k < N; ++k) {
                        float tk = float(k) / float(N - 1);
                        float tt = tier == 2 ? lerp(0.40, 1.0, tk) : tier == 1 ? lerp(0.04, 0.80, tk) : lerp(0.06, 0.92, tk);
                        float2 B = tt < 0.39 ? lerp(a0, a1, tt / 0.39) : lerp(a1, a2, (tt - 0.39) / 0.61);
                        float an = radians(tier == 2 ? lerp(-95.0, -28.0, tk * tk) : tier == 1 ? lerp(-100.0, -55.0, tk) : lerp(-105.0, -70.0, tk));
                        float Ln = tier == 2 ? lerp(0.55, 0.98, pow(tk, 0.6)) : tier == 1 ? lerp(0.30, 0.50, tk) : lerp(0.13, 0.24, tk);
                        Ln *= 1.0 + 0.03 * sin(t * 1.3 + tt * 9.0 + float(tier));
                        float2 E = B + float2(cos(an), sin(an)) * Ln;
                        float r = (tier == 2 ? 0.075 : tier == 1 ? 0.065 : 0.055);
                        float2 pa = p - B, ba = E - B;
                        float hh = saturate(dot(pa, ba) / dot(ba, ba));
                        float dk = length(pa - ba * hh) - r * (1.0 - 0.75 * pow(hh, 3.0));   // a pointed, rounded tip
                        if (dk < d1) { d2 = d1; d1 = dk; axq = length(pa - ba * hh) / max(r, 1e-3); hq = hh; } else d2 = min(d2, dk);
                    }
                    if (d1 < 0.0) {                                      // a higher tier covers this point: it is the one seen
                        best = d1; tierK = float(tier);
                        sepK = exp(-pow((d2 - d1) / 0.008, 2.0)); shaftK = exp(-pow(axq / 0.12, 2.0)); alongK = hq;
                    } else if (best > 0.0) best = min(best, d1);
                    else sepK = max(sepK, exp(-pow(d1 / 0.010, 2.0)) * 0.8);   // a higher tier's edge lying over this feather
                }
                float d = min(dArm, best);
                inside = 1.0 - smoothstep(-0.010, 0.010, d);
                rim    = exp(-abs(d) * 60.0) * 0.5;
                // matte feathers: lighter toward the root and on the upper tiers, soft lilac at the tips
                pat = (0.62 + 0.18 * tierK - 0.30 * alongK * alongK) - 0.45 * sepK + 0.18 * shaftK + 0.3 * step(dArm, best);
            } else {                                               // prism: a long wing, cut into crystal facets
                float top = 0.14 + 0.30 * pow(sin(3.14159 * saturate(u / 1.25)), 0.6) + 0.16 * u;      // the arm of the wing, swept up
                // (in game 2026-11-19: the wing was widest at its tip and ended on a straight cut. It now swells to
                //  two thirds of its length and closes to a point at the tip)
                float span = (0.20 + 0.40 * pow(saturate(u / 0.85), 0.8)) * (1.0 - smoothstep(0.80, 1.30, u));
                float bot = top - span + 0.045 * abs(sin(u * 13.0)) * saturate(span * 6.0);
                float d   = max(max(v - top, bot - v), u - 1.30);
                inside = 1.0 - smoothstep(-0.015, 0.015, d);
                rim    = exp(-abs(d) * 34.0);
                float2 g = float2(u * 6.0 + v * 3.2, v * 6.5 - u * 1.4);
                float2 gi = floor(g), gf = frac(g);
                float tri = step(gf.x, gf.y);
                float hh = frac(sin(dot(gi + tri * 7.31, float2(12.9898, 78.233))) * 43758.5453);
                float edgeF = min(min(gf.x, gf.y), min(1.0 - max(gf.x, gf.y), abs(gf.x - gf.y)));
                pat = 0.25 + 0.75 * hh + 0.9 * exp(-edgeF * 40.0);
            }
            if (inside <= 0.0 && rim <= 0.01) continue;
            float root = smoothstep(0.04, 0.22, u);                 // they grow out of the back, no hard seam on it
            inside *= root; rim *= root;
            float3 c = lerp(wg0.rgb, float3(1.0, 0.97, 1.0), saturate(v * 1.6 + 0.1) * 0.45);   // whiter toward the top edge
            if (design == 2) c = lerp(wg0.rgb, float3(0.75, 0.9, 1.0), pat * 0.6) * (0.85 + 0.3 * pat);
            float glow = wg1.y;
            if (design == 0) {                                     // seraph: matte feathers (no glow in the reference), a faint edge light
                c = lerp(wg0.rgb, float3(1.0, 0.97, 1.0), saturate(pat - 0.30) * 0.85);
                L += c * (rim * (0.10 + 0.30 * glow) + inside * pat * (0.04 + 0.10 * glow));
            } else if (design == 1) {                              // butterfly: iridescent membrane, veins, dark spotted margin
                float irid = 0.5 + 0.5 * sin(u * 5.0 + v * 3.0 + t * 0.9 + dot(rd, n) * 7.0);
                float3 mem = lerp(wg0.rgb, lerp(float3(0.45, 0.85, 1.0), float3(1.0, 0.55, 0.95), irid), 0.45);
                mem *= 0.55 + 0.6 * pat;
                float3 marg = wg0.rgb * 0.12 + float3(0.02, 0.015, 0.04);
                c = lerp(mem, marg, bfly.y * 0.85);
                c = lerp(c, wg0.rgb * 0.25, bfly.x * (1.0 - bfly.y) * 0.6);                 // veins: darker lines
                c += float3(1.0, 0.98, 1.0) * bfly.z * 0.9;                                    // white spots in the margin
                L += c * inside * (0.25 + 0.35 * glow) + wg0.rgb * rim * (0.35 + 0.5 * glow) + mem * irid * inside * 0.15 * glow;
            } else
                L += c * (rim * (0.9 + glow) + inside * (0.08 + 0.30 * pat) * (0.6 + glow));
            float a = inside * (design == 2 ? 0.30 : design == 0 ? 0.85 * saturate(0.35 + pat) : 0.62);   // seraph: nearly solid feathers; butterfly: a real membrane
            over.rgb = lerp(over.rgb, c * 0.6 + 0.08, a * (1.0 - over.a));
            over.a = over.a + a * (1.0 - over.a);
        }
    }
    // -------- cape: hangs from the shoulders, swings back as you run, ripples
    [branch] if (cp0.w > 0.0 && !fp) {
        int   design = int(cp1.w + 0.5);
        // (in game 2026-11-17: it clipped through the armour and the body. A chestplate stands ~0.19 out from the body's
        // centre, the cape hung from 0.17 at ~6 degrees - so it now hangs from behind the armour and always clears the
        // legs; turning (cp2.w: how fast the body turns, 0..1) lifts it out like real cloth instead of cutting through)
        float th = 0.17 + 0.55 * saturate(cp2.y) * cp2.x + 0.35 * cp2.z * cp2.x + 0.30 * saturate(cp2.w) * cp2.x + 0.04 * sin(t * 1.7) * cp2.x;
        // (Novak 2026-12-30: "its not away from the body enough where the body starts clipping thru the cape".) Running,
        // a leg swings ~0.45 back behind the hip and the arms swing back past the shoulder blades: whatever the Sway
        // setting says, the cloth stands at least clear of that (speed cp2.y: 0 still .. 1 sprint), and it hangs from a
        // little further behind the back.
        th = max(th, 0.20 + 0.42 * saturate(cp2.y));
        float3 C0 = pl.xyz + up * 1.42 - fwd * 0.275;
        float3 D  = normalize(-up * cos(th) - fwd * sin(th));
        float3 n  = normalize(cross(side, D));
        float den = dot(rd, n);
        if (abs(den) > 1e-4) {
            float tp = dot(C0, n) / den;
            if (tp > 0.2 && tp < dist + 0.03) {
                float3 h = rd * tp - C0;
                float s = dot(h, side), l = dot(h, D);
                float hw = 0.31 + 0.06 * l;
                float bottom = 1.02 + 0.05 * sin(s * 11.0 + t * 3.0);
                float d = max(abs(s) - hw, max(-l, l - bottom));
                float inside = 1.0 - smoothstep(-0.01, 0.01, d);
                if (inside > 0.5) capeT = min(capeT, tp);   // [ATMOS_DEPTH] the cloth is solid: later draws (glass armour) go behind it
                if (inside > 0.0) {
                    float wave = sin(l * 7.0 - t * (3.0 + 4.0 * cp2.y)) * 0.5 + 0.5;
                    float shade = 0.55 + 0.45 * wave;                // the folds catch the light
                    float3 c;
                    float3 add = 0;
                    if (design == 1) {                               // aurora: two colours flowing down in bands
                        float b = 0.5 + 0.5 * sin(l * 5.0 + s * 4.0 - t * 1.6 + 2.0 * sin(s * 3.0 + t * 0.7));
                        float b2 = 0.5 + 0.5 * sin(l * 9.0 - s * 6.0 - t * 2.3);
                        c = lerp(cp0.rgb * 0.45, float3(0.05, 0.08, 0.12), 0.35) + lerp(cp0.rgb, float3(0.35, 0.95, 0.75), b * b2) * 0.35;
                        add = lerp(cp0.rgb, float3(0.35, 0.95, 0.75), b) * cp0.w * 0.45 * pow(b * (0.6 + 0.4 * b2), 3.0);
                    } else if (design == 2) {                        // starfield: night cloth with stars
                        c = lerp(float3(0.02, 0.02, 0.05), cp0.rgb * 0.15, l);
                        float2 g = float2(s, l) * 18.0;
                        float2 ci = floor(g), cf = frac(g) - 0.5;
                        float hs = frac(sin(dot(ci, float2(127.1, 311.7))) * 43758.5453);
                        float st = step(0.82, hs) * exp(-dot(cf, cf) * 40.0) * (0.6 + 0.4 * sin(t * 3.0 + hs * 30.0));
                        add = cp1.rgb * st * 1.6;
                    } else {                                         // silk: the colour fades darker down the cape, a sheen moves down it
                        c = lerp(cp0.rgb, cp0.rgb * 0.35, l) * 0.8;
                        add = cp1.rgb * 0.25 * cp0.w * exp(-pow((l - frac(t * 0.25) * 1.4 + 0.2) / 0.08, 2.0));
                    }
                    float edge = exp(-abs(d) * 50.0);
                    c *= shade;
                    over.rgb = lerp(over.rgb, c, inside * (1.0 - over.a));
                    over.a = over.a + inside * (1.0 - over.a);
                    L += (add + cp0.rgb * edge * cp0.w * 0.8) * inside;
                }
            }
        }
    }
    return L;
}

// ---- rain extras: wet ground (darker, a sky sheen, puddles with ripple rings) and lightning (a flash + a bolt)
float3 posAt(int2 p) {
    float  d = rawDepth(p);
    float2 ndc = float2(p.x / c4.x * 2.0 - 1.0, 1.0 - p.y / c4.y * 2.0);
    float3 ray = c0.xyz + c1.xyz * (ndc.x * c0.w) + c2.xyz * (ndc.y * c1.w);
    return ray * viewZ(d);
}
// Fire weather ground (Purxiy reference, weather Fire): the ground turns to cracked cooling lava - dark crust plates
// split by glowing orange-yellow veins that throb, with molten pools where the crust is thin.
float2 lavaCell(float2 p) {                                  // x = distance to the nearest cell edge, y = the cell's random
    float2 ip = floor(p), fp = frac(p);
    float d1 = 9.0, d2 = 9.0, id = 0.0;
    [unroll] for (int j = -1; j <= 1; ++j) [unroll] for (int i = -1; i <= 1; ++i) {
        float2 g = float2(i, j);
        float  h = hash12b(ip + g);
        float2 o = float2(h, frac(h * 47.13 + 0.37)) * 0.8 + 0.1;
        float  d = length(g + o - fp);
        if (d < d1) { d2 = d1; d1 = d; id = h; } else if (d < d2) d2 = d;
    }
    return float2(d2 - d1, id);
}
// Living lava (Fernando: "it shouldn't just cut and put the lava somewhere else - drops should fall, splash onto the
// ground and make a puddle, and it should fade out"). The ground is cut into 4-block cells; each cell runs its own
// cycle: a molten drop falls (lavaDrops in weather()), lands, splashes, the puddle spreads out in ~1.5 s, glows, cools
// darker and fades, then the cell waits for its next drop. Period 13-19 s, out of step from cell to cell.
float lavaCover(float2 xz, float t, out float heat, out float splash) {
    float2 ci = floor(xz / LAVA_C);
    float cov = 0.0; heat = 0.0; splash = 0.0;
    [unroll] for (int j = -1; j <= 1; ++j) [unroll] for (int i = -1; i <= 1; ++i) {
        float2 cid = ci + float2(i, j), ctr; float age, per, rmax;
        lavaCellLife(cid, t, ctr, age, per, rmax);
        if (age > per - 2.6) continue;                                   // waiting for its next drop
        float2 d2 = xz - ctr; float r = length(d2);
        float R = rmax * (1.0 - exp(-age * 2.4));
        float an = atan2(d2.y, d2.x);
        float edge = R * (1.0 + 0.22 * (vnoise2(float2(an * 1.6, cid.x * 3.1 + cid.y) + 4.0) - 0.5) * 2.0 + 0.12 * sin(an * 5.0 + cid.y));
        float alive = 1.0 - smoothstep(per - 5.0, per - 2.7, age);      // cools and fades
        float c = smoothstep(edge + 0.05, edge - 0.08, r) * alive;
        if (c > cov) { cov = c; heat = 1.0 - 0.75 * smoothstep(5.0, per - 3.0, age); }
        // the splash: a bright ring of spatter thrown out as it lands
        float ua = age / 0.45;
        if (ua < 1.0) {
            float Rs = 0.3 + 1.6 * rmax * (1.0 - pow(1.0 - ua, 2.0));
            float sp = pow(saturate(cos(an * 13.0 + cid.x * 7.0)), 6.0);
            splash = max(splash, (exp(-pow((r - Rs) / 0.10, 2.0)) * (0.5 + sp) + exp(-r * r / 0.2) * 0.8) * (1.0 - ua));
        }
    }
    return cov;
}
float3 lavaGround(float3 L, int2 px, float3 P, float3 rd, float dist, float t) {
    // (Fernando 2026-11-19: v1 "super ugly, pale" - a regular turtle-shell web of big plates and thin veins. The
    //  reference is the other way round: the ground is mostly GLOWING orange magma, broken by small irregular black
    //  crust flakes, hot yellow where it is thinnest, and the light of it climbs the walls.)
    if (dist > wx1.x * 3.0) return L;
    float3 n = cross(posAt(px + int2(3, 0)) - posAt(px - int2(3, 0)), posAt(px + int2(0, 3)) - posAt(px - int2(0, 3)));
    float nl = length(n);
    if (nl < 1e-6) return L;
    n /= nl; if (dot(n, rd) > 0.0) n = -n;
    float3 wp = c5.xyz + P;
    float  kd = wx1.y * smoothstep(wx1.x * 3.0, wx1.x * 1.5, dist);
    float up = smoothstep(0.75, 0.93, n.y);
    // the glow of the ground on walls / bodies near it (height above your feet)
    float hgt = max(wp.y - (c5.y + pl.y), 0.0);
    float3 bounce = float3(1.0, 0.38, 0.08) * exp(-hgt * 0.55) * (1.0 - up);
    float3 o = L * (0.90 + bounce * 1.6) * float3(1.0, 0.90, 0.86);      // the scene warms a touch
    if (up <= 0.0) return lerp(L, o, kd);
    // (round 4, the deep pass - full-res frames of video 2 at 11 s: inside each patch the lava is a connected WEB of
    //  thin bright orange veins, like a marbled crack network, over dark red-black cells that warm toward the veins;
    //  big irregular patches cover about half the street; between them the road is simply the road.)
    float  lheat, lsplash;
    float  cover = lavaCover(wp.xz, t, lheat, lsplash);
    float  aa = 0.003 * dist + 0.008;
    float  tf = t * 0.06;                                                // the web creeps
    float2 uv = wp.xz * 2.6;
    float2 w1 = float2(vnoise2(uv * 0.55 + tf), vnoise2(uv * 0.55 + 5.2 - tf)) * 1.4;
    float  n1 = vnoise2(uv + w1) * 0.62 + vnoise2(uv * 2.15 + w1 * 1.6 + 3.0) * 0.38;
    float  r1 = abs(n1 - 0.5);                                           // ridge: 0 on a vein
    float  n2 = vnoise2(uv * 2.6 + w1 * 2.0 + 11.0);
    float  r2 = abs(n2 - 0.5);
    float  vein  = 1.0 - smoothstep(0.012, 0.040 + aa, r1);
    float  vein2 = (1.0 - smoothstep(0.010, 0.030 + aa, r2)) * 0.6;     // finer veins between
    float  heat = (0.80 + 0.20 * sin(t * 1.4 + vnoise2(wp.xz * 0.9 + t * 0.15) * 6.0)) * (0.35 + 0.65 * lheat);
    float  vv = max(vein, vein2);
    float3 cell = lerp(float3(0.035, 0.008, 0.005), float3(0.30, 0.04, 0.008), exp(-min(r1, r2 * 1.3) * 11.0) * 0.8);   // dark, warming to the veins
    float3 vc = lerp(float3(0.95, 0.30, 0.02), float3(1.0, 0.58, 0.16), pow(vv, 4.0));                                  // orange, a yellow core
    float3 lava = lerp(cell, vc * (1.2 + 0.6 * heat), vv) * (0.85 + 0.25 * heat);
    // the patch edge: the web frays out rather than ending on a clean line
    float3 cooled = lerp(cell * 0.6, lava, lheat);                          // a cooling puddle's veins dim to dull red
    float3 g = lerp(o, cooled, cover) + float3(1.0, 0.55, 0.15) * lsplash * 1.4;
    return lerp(L, lerp(o, g, up), kd);
}
// The puddle as "L * wm + wa" (performance, 2026-12-29): the wet ground never changes the pixel by more than a
// darkening and a light of its own (the sky's colour, or the mirror image, glossed over it; the rings), so the blend
// can lay it over the frame without the frame being copied.
//   mirror false: no mirror image at all - the ground turns glossy toward the sky's own colour (under a storm the
//                 near-black deck, lit by a flash)
//   mirror true:  the mirror image is looked up in the half-size picture of the frame (gLow) instead of a full copy:
//                 the same march as wetGround, the same far look-up - blocks, players and the sky stand in the water
void wetLite(int2 px, float3 P, float3 rd, float dist, float t, float night, bool mirror, out float3 wm, out float3 wa) {
    wm = 1.0; wa = 0.0;
    if (dist > wx1.x * 3.0) return;
    float3 n = cross(posAt(px + int2(3, 0)) - posAt(px - int2(3, 0)), posAt(px + int2(0, 3)) - posAt(px - int2(0, 3)));
    float nl = length(n);
    if (nl < 1e-6) return;
    n /= nl; if (dot(n, rd) > 0.0) n = -n;
    float up = smoothstep(0.75, 0.93, n.y);
    if (up <= 0.0) return;
    float3 wp = c5.xyz + P;
    float puddle = smoothstep(0.48, 0.72, vnoise2(wp.xz * 0.42 + 3.1));
    float wetK = wx1.y * up * smoothstep(wx1.x * 3.0, wx1.x * 1.5, dist);
    float3 skyC = lerp(float3(0.42, 0.48, 0.62), float3(0.03, 0.035, 0.06), night);
    // (2027-01-01: looking down, the mirror image is above the screen and the puddles showed this plain daylight colour
    //  instead: flat light grey under a black storm. Under a storm the sky IS its near-black deck, for both puddles.)
    if (wx0.x > 2.5) skyC = lerp(skyC, float3(0.62, 0.66, 0.72) * 0.05, saturate(wx1.z * 1.2));
    [branch] if (mirror) {
        float3 r = reflect(rd, n);
        bool   hitNear = false; float3 nearC = 0;
        [branch] if (wetK > 0.02) {
            float s = 0.15;
            [loop] for (int k = 0; k < 16; ++k) {
                float3 q = P + n * 0.02 + r * s;
                float  qz = dot(q, c0.xyz);
                if (qz < 0.3) break;
                float2 nd = float2(dot(q, c1.xyz) / (qz * c0.w), dot(q, c2.xyz) / (qz * c1.w));
                if (abs(nd.x) > 1.0 || abs(nd.y) > 1.0) break;
                float2 uv = float2(nd.x * 0.5 + 0.5, 0.5 - nd.y * 0.5);
                float  sz = viewZ(rawDepth(int2(uv * c4.xy)));
                if (qz > sz + 0.02 && qz < sz + 0.6 + s * 0.15) {           // passed behind a surface (not far behind it)
                    float3 sc = gLow.SampleLevel(gLin, clamp(uv, 1.0 / c4.xy, 1.0 - 1.0 / c4.xy), 0.0).rgb; nearC = sc * sc;
                    float  e = min(min(nd.x + 1.0, 1.0 - nd.x), min(nd.y + 1.0, 1.0 - nd.y));
                    nearC *= smoothstep(0.0, 0.12, e);
                    hitNear = true;
                    break;
                }
                s *= 1.32;
            }
        }
        float3 fp = P + r * 220.0;
        float  fz = dot(fp, c0.xyz);
        if (fz > 0.5) {
            float2 nd = float2(dot(fp, c1.xyz) / (fz * c0.w), dot(fp, c2.xyz) / (fz * c1.w));
            float2 uv = float2(nd.x * 0.5 + 0.5, 0.5 - nd.y * 0.5);
            float  edge = smoothstep(0.0, 0.08, min(min(uv.x, 1.0 - uv.x), min(uv.y, 1.0 - uv.y)));
            if (edge > 0.0) { float3 sc = gLow.SampleLevel(gLin, clamp(uv, 1.0 / c4.xy, 1.0 - 1.0 / c4.xy), 0.0).rgb; skyC = lerp(skyC, sc * sc, edge); }
        }
        if (hitNear) skyC = nearC;
    }
    skyC += float3(0.7, 0.75, 0.95) * wxL.x * 0.6;
    float fres = 0.04 + 0.96 * pow(1.0 - saturate(dot(-rd, n)), 5.0);
    float dark = lerp(1.0, 0.55, wetK * (0.55 + 0.45 * puddle));
    float mir  = saturate(wetK * (fres * (0.5 + 0.5 * puddle) + 0.62 * puddle));
    float2 g = wp.xz * 1.7; float2 cl = floor(g), f = frac(g) - 0.5;
    float h = frac(sin(dot(cl, float2(12.9898, 78.233))) * 43758.5453);
    float ph = frac(t * (0.9 + 0.5 * h) * wx0.y + h);
    float ring = exp(-pow((length(f - (h - 0.5) * 0.3) - ph * 0.42) / 0.03, 2.0)) * (1.0 - ph);
    wm = dark * (1.0 - mir);
    wa = skyC * mir + (skyC + 0.04) * ring * puddle * wetK * 0.9;
}
float3 wetGround(float3 L, int2 px, float3 P, float3 rd, float dist, float t, float night) {
    if (dist > wx1.x * 3.0) return L;
    if ((uint(c3.x) & 64u) != 0u) { float3 wm, wa; wetLite(px, P, rd, dist, t, night, false, wm, wa); return L * wm + wa; }
    // (centred 3 px differences: the 1 px step on 24-bit depth gave noisy normals - most of the ground did not count
    //  as facing up, so it never got wet)
    float3 n = cross(posAt(px + int2(3, 0)) - posAt(px - int2(3, 0)), posAt(px + int2(0, 3)) - posAt(px - int2(0, 3)));
    float nl = length(n);
    if (nl < 1e-6) return L;
    n /= nl; if (dot(n, rd) > 0.0) n = -n;
    float up = smoothstep(0.75, 0.93, n.y);
    if (up <= 0.0) return L;
    float3 wp = c5.xyz + P;
    float puddle = smoothstep(0.48, 0.72, vnoise2(wp.xz * 0.42 + 3.1));
    float wetK = wx1.y * up * smoothstep(wx1.x * 3.0, wx1.x * 1.5, dist);
    float3 skyC = lerp(float3(0.42, 0.48, 0.62), float3(0.03, 0.035, 0.06), night);
    // (2027-01-01: looking down, the mirror image is above the screen and the puddles showed this plain daylight colour
    //  instead: flat light grey under a black storm. Under a storm the sky IS its near-black deck, for both puddles.)
    if (wx0.x > 2.5) skyC = lerp(skyC, float3(0.62, 0.66, 0.72) * 0.05, saturate(wx1.z * 1.2));
    // audit: the reflection is the real scene - where the mirrored ray points far away, looked up on screen (the sky,
    // distant hills); a fixed grey-blue read milky at sunset. Off screen: the grey-blue.
    float3 r = reflect(rd, n);
    // (Purxiy reference, videos 1 / 3: rain turns the ground into a dark mirror that shows the player, flowers and blocks
    //  standing on it - not just the sky.) March the mirrored ray across the screen (16 steps, growing): the first
    //  place it passes behind what is drawn there is what the puddle shows.
    bool   hitNear = false; float3 nearC = 0;
    [branch] if (wetK > 0.02) {
        float s = 0.15;
        [loop] for (int k = 0; k < 16; ++k) {
            float3 q = P + n * 0.02 + r * s;
            float  qz = dot(q, c0.xyz);
            if (qz < 0.3) break;
            float2 nd = float2(dot(q, c1.xyz) / (qz * c0.w), dot(q, c2.xyz) / (qz * c1.w));
            if (abs(nd.x) > 1.0 || abs(nd.y) > 1.0) break;
            int2   sp = int2((nd.x * 0.5 + 0.5) * c4.x, (0.5 - nd.y * 0.5) * c4.y);
            float  sz = viewZ(rawDepth(sp));
            if (qz > sz + 0.02 && qz < sz + 0.6 + s * 0.15) {           // passed behind a surface (not far behind it)
                float3 sc = sceneAt(sp); nearC = sc * sc;
                float  e = min(min(nd.x + 1.0, 1.0 - nd.x), min(nd.y + 1.0, 1.0 - nd.y));
                nearC *= smoothstep(0.0, 0.12, e);
                hitNear = true;
                break;
            }
            s *= 1.32;
        }
    }
    float3 fp = P + r * 220.0;
    float  fz = dot(fp, c0.xyz);
    if (fz > 0.5) {
        float2 nd = float2(dot(fp, c1.xyz) / (fz * c0.w), dot(fp, c2.xyz) / (fz * c1.w));
        float2 sp = float2((nd.x * 0.5 + 0.5) * c4.x, (0.5 - nd.y * 0.5) * c4.y);
        float  edge = smoothstep(0.0, 0.08, min(min(sp.x / c4.x, 1.0 - sp.x / c4.x), min(sp.y / c4.y, 1.0 - sp.y / c4.y)));
        if (edge > 0.0) { float3 sc = sceneAt(int2(sp)); skyC = lerp(skyC, sc * sc, edge); }
    }
    if (hitNear) skyC = nearC;
    skyC += float3(0.7, 0.75, 0.95) * wxL.x * 0.6;
    float fres = 0.04 + 0.96 * pow(1.0 - saturate(dot(-rd, n)), 5.0);
    L *= lerp(1.0, 0.55, wetK * (0.55 + 0.45 * puddle));                      // wet things are darker
    L = lerp(L, skyC, saturate(wetK * (fres * (0.5 + 0.5 * puddle) + 0.62 * puddle)));   // and glossy; puddles mirror (glass-clear)
    // ripples in the puddles: a ring per 0.6-block cell, each on its own beat
    float2 g = wp.xz * 1.7; float2 cl = floor(g), f = frac(g) - 0.5;
    float h = frac(sin(dot(cl, float2(12.9898, 78.233))) * 43758.5453);
    float ph = frac(t * (0.9 + 0.5 * h) * wx0.y + h);
    float ring = exp(-pow((length(f - (h - 0.5) * 0.3) - ph * 0.42) / 0.03, 2.0)) * (1.0 - ph);
    L += (skyC + 0.04) * ring * puddle * wetK * 0.9;
    return L;
}
// the bolt: a jagged trunk from the cloud to the horizon with two forks, a white core in a wide glow; it strikes, dims
// and strikes again (a return stroke) inside 0.4 s
float boltLine(float a, float hy, float seed, float w) {
    float jag = (0.050 * sin(hy * 37.0 + seed * 7.0) + 0.028 * sin(hy * 91.0 + seed * 3.0) + 0.011 * sin(hy * 240.0 + seed) + 0.005 * sin(hy * 610.0 + seed * 5.0)) * (0.80 - hy) * 2.2;
    float d = abs(a - jag);
    return exp(-pow(d / w, 2.0)) * 4.0 + exp(-d / (w * 6.0)) * 0.6 + exp(-d / (w * 30.0)) * 0.14;
}
float boltShape(float3 rd) {
    if (rd.y <= 0.0 || rd.y >= 0.80) return 0.0;
    float a = atan2(rd.z, rd.x) - wxL.y;
    a = a - 6.2831853 * floor(a / 6.2831853 + 0.5);                        // -pi..pi around the bolt
    if (abs(a) > 0.5) return 0.0;
    float hy = rd.y, w = 0.0030 * (0.7 + wxL.z);
    float b = boltLine(a, hy, wxL.y, w) * smoothstep(0.80, 0.62, hy);
    float h1 = 0.46 + 0.10 * sin(wxL.y * 5.0), h2 = 0.30 + 0.08 * sin(wxL.y * 9.0);   // where the forks leave the trunk
    if (hy < h1) b += boltLine(a - (h1 - hy) * 0.55, hy, wxL.y + 3.0, w * 0.6) * smoothstep(h1 - 0.30, h1 - 0.12, hy) * 0.6;
    if (hy < h2) b += boltLine(a + (h2 - hy) * 0.70, hy, wxL.y + 8.0, w * 0.5) * smoothstep(h2 - 0.22, h2 - 0.08, hy) * 0.45;
    return b;
}
float boltLife() {   // how bright the bolt is now: the strike, a dip, the return stroke, gone
    float a = wxL.w;
    if (a < 0.0 || a > 0.42) return 0.0;
    return saturate(exp(-a * 14.0) + 0.9 * exp(-pow((a - 0.20) / 0.035, 2.0)) + 0.35 * exp(-pow((a - 0.33) / 0.03, 2.0)));
}
float3 lightning(float3 L, float3 rd, bool sky) {
    if (wxL.x <= 0.0 && (wxL.w < 0.0 || wxL.w > 0.42)) return L;
    L += float3(0.70, 0.76, 1.0) * wxL.x * (sky ? 0.55 * saturate(rd.y + 0.35) : 0.18) * (0.5 + 0.5 * wxL.z);
    [branch] if (sky) L += float3(0.86, 0.90, 1.0) * boltShape(rd) * boltLife();
    return L;
}
// Thunderstorm, the light (Fernando 2026-12-29: "I'd like the lighting and everything to change the actual in-game
// lighting too ... lightning that basically causes a whole screen / world impact frame").
//   * the storm takes the daylight away: the world dims and cools to steel blue, the sky is a near-black slate deck
//     (the cloud shapes still faintly there), the distance sinks into the murk
//   * a flash puts the light back for a moment, and more: the dimmed world jumps brighter than day, blue-white
//   * the strike itself is an impact frame, two beats: first the sky burns white and the whole world is a black cut-out
//     against it (the bolt black too), then the negative - a dark sky, the world chalk-white, the bolt white
float3 stormGrade(float3 L, bool sky, float dist, float3 rd, float night) {
    float k = saturate(0.45 + 0.4 * wx0.y) * wx1.z;   // (wx1.z: the storm's amount - it comes in and leaves gradually)
    float lc = lum3(L);
    float3 steel = float3(0.52, 0.60, 0.74);
    float F = wxL.x * (wxL.z < 0.6 ? 0.10 + 0.45 * wxL.z : 0.55 + 0.45 * wxL.z) * wx1.z * wx1.z;   // a far strike only glows
    if (sky) {
        // (Fernando: "I want the sky to barely be visible, really cloudy" - with the Storm living sky under it, its
        //  moving cloud is all that is left: grey shapes in the dark, no colour of the sky's own)
        float3 grey = float3(0.62, 0.66, 0.72);
        float3 deck = grey * (0.012 + 0.20 * lc * lc + 0.05 * lc) + grey * 0.03 * exp(-max(rd.y, 0.0) * 6.0);
        deck *= 1.0 + 16.0 * F * saturate(rd.y + 0.5);                                  // the whole deck lights up, white
        L = lerp(L, deck, min(0.985 * k / 0.85, 0.985));
        return L + float3(0.86, 0.90, 1.0) * boltShape(rd) * boltLife() * (wxL.z < 0.6 ? 0.55 : 1.5);
    }
    float3 g = lerp(L, lc * steel, 0.45 * k) * lerp(1.0, 0.40, k);                     // dim, cool
    // ("make the flashes a little more intense, monochrome-wise") the flash takes the colour out as it lights:
    // a hard white light on a grey world, with more contrast
    float gl = lum3(g);
    g = lerp(g, gl.xxx * float3(0.96, 0.98, 1.0), saturate(F * 2.2));
    g = g * (1.0 + 12.0 * F) * lerp(1.0, smoothstep(0.0, 0.5, gl * (1.0 + 12.0 * F)) * 1.25 + 0.15, saturate(F * 1.5));
    return lerp(g, float3(0.60, 0.64, 0.70) * (0.045 + 0.9 * F), (1.0 - exp(-dist * 0.018 * k)) * 0.8);
}
float3 stormImpact(float3 L, bool sky, float dist, float3 rd) {
    float a = wxL.w;
    // (Fernando: "if the lightning is far away don't give it an impact frame, when it looks close do")
    if (a < 0.0 || a >= 0.15 || wxL.z < 0.6 || wx1.z < 0.6) return L;
    float b = saturate(boltShape(rd));
    // pure black and white, both beats (no tint at all), each held a touch longer so it lands
    if (a < 0.065) return sky ? (1.0 - b).xxx : (0.10 * saturate((dist - 40.0) / 60.0)).xxx;
    float w = 0.62 + 0.38 * smoothstep(0.02, 0.22, lum3(L));
    return sky ? (0.0 + b).xxx : w.xxx;
}

// ---- [Purxiy] Cyberspace: the world as light, wires and data. Every block edge a glowing line, circuit traces with nodes
// across the faces, a scan pulse rolling out from you, a dark data sky. Original code.
float cyHash(float3 p) { return frac(sin(dot(p, float3(127.1, 311.7, 74.7))) * 43758.5453); }
float3 cyberspace(float3 L, int2 px, float3 P, float3 rd, float dist, bool sky, float t) {
    float3 acc = cy0.rgb;
    float reality = saturate(cy0.w);
    float lumW = dot(L, float3(0.2126, 0.7152, 0.0722));
    if (sky) {   // the data sky: deep and dark, a faint horizon line, columns of light falling slowly
        float3 c = lerp(acc * 0.06, float3(0.005, 0.006, 0.012), saturate(rd.y * 1.5 + 0.2));
        c += acc * exp(-abs(rd.y) * 40.0) * 0.3;
        if (cy1.w > 0.0) {
            float an = atan2(rd.z, rd.x) * 110.0;
            float col = floor(an), fc = frac(an);
            float h = frac(sin(col * 12.9898) * 43758.5453);
            float y = frac(rd.y * 3.0 + t * (0.15 + 0.3 * h) + h);
            float wcol = abs(fc - 0.5) * 2.0;                       // 0 in the column's middle .. 1 at its edge
            c += acc * step(0.72, h) * (1.0 - smoothstep(0.10, 0.25, wcol)) * pow(y, 10.0) * 1.3 * saturate(rd.y * 3.0 + 0.3);
        }
        // the grid dome (Purxiy reference: big glowing lines of latitude and longitude over the sky)
        float2 sg = float2(atan2(rd.z, rd.x), asin(clamp(rd.y, -1.0, 1.0))) * (12.0 / 3.14159);
        float2 sd = abs(frac(sg) - 0.5);
        float2 saa2 = max(fwidth(sg), 1e-4);
        float dome = max(1.0 - smoothstep(0.5, 1.6, (0.5 - sd.x) / saa2.x), 1.0 - smoothstep(0.5, 1.6, (0.5 - sd.y) / saa2.y));
        float domeG = exp(-min(0.5 - sd.x, 0.5 - sd.y) * 14.0) * 0.08;
        c += (acc * 0.9 + 0.15) * (dome * 0.8 + domeG) * saturate(rd.y * 4.0 + 0.2) * cy1.x;
        float3 ghost = acc * lumW * 0.55 + lumW * 0.06;          // what shows through: the clouds as faint accent ghosts, never their own hue
        c += ghost * 0.08;
        float ageS = abs(cy1.w) - 1.0;
        return lerp(L, lerp(ghost, c, reality), saturate((ageS - 5.0) / 2.5));   // the sky turns once the slow front has rolled out (Fernando: the take-over must be slow)
    }
    // (audit vs Purxiy: 1 px depth normals were noisy - blocks crawled with dots. Centred 3 px differences.)
    float3 n = cross(posAt(px + int2(3, 0)) - posAt(px - int2(3, 0)), posAt(px + int2(0, 3)) - posAt(px - int2(0, 3)));
    n = normalize(n + 1e-6); if (dot(n, rd) > 0.0) n = -n;
    float3 an = abs(n);
    float3 wp = c5.xyz + P + n * 0.002;
    float2 uv = an.x > an.y && an.x > an.z ? wp.zy : (an.y > an.z ? wp.xz : wp.xy);
    float2 f = frac(uv), cell = floor(uv);
    // (pixel footprint from the distance and the angle, not fwidth: screen derivatives jumped between faces and the
    //  ground shimmered with dotted rows)
    float  fp = dist * 2.0 * c1.w / c4.y / sqrt(max(abs(dot(n, rd)), 0.12));
    float2 aa = float2(fp, fp);
    // block edges: a crisp line with a soft glow
    float2 e2 = min(f, 1.0 - f) / aa;
    float edge = 1.0 - smoothstep(0.5, 1.3, min(e2.x, e2.y));
    float far = smoothstep(1.4, 0.25, max(aa.x, aa.y) * 4.0);                   // 1 near .. 0 where a block is a few px
    float edgeGlow = exp(-min(min(f.x, 1.0 - f.x), min(f.y, 1.0 - f.y)) * 22.0) * 0.18 * far;
    edge *= 0.45 + 0.55 * far;
    // circuit board, round 3 (Fernando: "right direction, not there yet" - looked at all the footage: video 3 at
    //  123-125 s and video 4. Their faces are NOT a dense maze: a few traces per face, each a straight run that turns
    //  one right angle and ends in a hollow via ring, a dimmer gold than the edges; floors mostly plain.)
    float3 fid = float3(cell, floor(dot(wp, an)));
    float h1 = cyHash(fid);
    float  px1 = max(aa.x, aa.y);                                          // a pixel, in block units
    float  lw = 0.006 + px1 * 0.45;                                         // trace half width
    int    nT = an.y > 0.7 ? (h1 < 0.55 ? 0 : 1) : 1 + int(h1 * 2.99);     // floors: sparse
    float  dT = 9.0, dV = 9.0;
    [loop] for (int k = 0; k < nT; ++k) {
        float hk = cyHash(fid + float3(k * 7.1, 1.3, k * 3.7)), hk2 = cyHash(fid + float3(2.9, k * 5.3, 4.1));
        float rot = floor(frac(hk * 13.7) * 4.0);
        float2 q = f - 0.5;
        q = rot < 1.0 ? q : rot < 2.0 ? float2(-q.y, q.x) : rot < 3.0 ? -q : float2(q.y, -q.x);
        q += 0.5;
        float y0 = 0.2 + 0.2 * floor(hk * 4.0);                            // lanes at 0.2 .. 0.8
        float x1 = 0.30 + 0.45 * hk2;
        float y1 = clamp(y0 + (hk2 > 0.5 ? 1.0 : -1.0) * (0.15 + 0.2 * frac(hk2 * 7.0)), 0.1, 0.9);
        float x0 = frac(hk * 31.0) < 0.35 ? 0.12 : -0.01;                   // from the edge, or from a via of its own
        float dA = length(q - float2(clamp(q.x, x0, x1), y0));
        float dB = length(q - float2(x1, clamp(q.y, min(y0, y1), max(y0, y1))));
        dT = min(dT, min(dA, dB));
        dV = min(dV, abs(length(q - float2(x1, y1)) - 0.055));
        if (x0 > 0.0) dV = min(dV, abs(length(q - float2(x0, y0)) - 0.055));
        dT = max(dT, -(length(q - float2(x1, y1)) - 0.055));                // the via is hollow: the trace stops at its ring
    }
    float circuits = max(1.0 - smoothstep(lw, lw + px1, dT), 1.0 - smoothstep(lw, lw + px1, dV)) * cy1.y;
    // (round 4, Fernando: "looks way better but still kinda plain") detail between the traces: a faint quarter grid
    // on every face, a few faces lit as glowing panels that breathe, and soft bands of light climbing the walls
    float2 f4 = frac(uv * 4.0);
    float  sub = (1.0 - smoothstep(0.5, 1.4, min(min(f4.x, 1.0 - f4.x), min(f4.y, 1.0 - f4.y)) / (aa.x * 4.0))) * far * 0.22;
    float  h2p = cyHash(fid + 5.31);
    float  panel = h2p < 0.06 ? (0.35 + 0.65 * pow(0.5 + 0.5 * sin(t * (1.2 + 3.0 * h2p) + h2p * 60.0), 3.0)) : 0.0;
    panel *= smoothstep(0.0, 0.12, min(min(f.x, 1.0 - f.x), min(f.y, 1.0 - f.y))) * 0.30;   // inset from the edges
    float  climb = an.y < 0.5 ? exp(-pow((frac(wp.y * 0.25 - t * 0.35 + h1 * 0.3) - 0.5) / 0.05, 2.0)) * 0.35 * far : 0.0;
    circuits *= smoothstep(0.08, 0.03, px1);                                // too far to resolve: leave the face plain
    // light packets: bright comets with short tails running along the block edges of the ground
    float packets = 0.0;
    [branch] if (an.y > 0.7 && cy1.x > 0.0) {
        [unroll] for (int ax = 0; ax < 2; ++ax) {
            float lineC = ax == 0 ? wp.z : wp.x, run = ax == 0 ? wp.x : wp.z;
            float ln = floor(lineC + 0.5);
            float hl = frac(sin(ln * 91.7 + float(ax) * 13.1) * 43758.5453);
            float dl = abs(lineC - ln);
            float sp = (6.0 + 8.0 * hl) * (hl > 0.5 ? 1.0 : -1.0);
            float ph = frac((run - t * sp) / 40.0 + hl) * 40.0;                         // one packet per 40 blocks of line
            float tail = ph < 6.0 ? exp(-ph * 0.6) : 0.0;
            packets += step(0.45, hl) * tail * exp(-dl * 40.0) * (1.0 + 3.0 * exp(-ph * 6.0));
        }
    }
    // the scan: a ring rolling out from you every few seconds
    float per = max(cy1.z, 1.0);
    float rr = length(P.xz);
    float front = frac(t / per) * 60.0;
    float scan = exp(-pow((rr - front) / 1.2, 2.0)) * (1.0 - front / 60.0);
    float pulse = 0.55 + 0.45 * sin(t * 2.0 + h1 * 6.28);
    float fog = exp(-dist * 0.012);
    float3 base = acc * (0.012 + 0.06 * lumW) + lumW * 0.025;            // the world, near black (Purxiy: #1a1020-ish)
    float3 lc = lerp(acc, float3(1.0, 1.0, 1.0), 0.45);                    // white-hot line cores, the accent in the glow
    float3 lines = lc * (edge * (0.9 + 1.5 * scan) * cy1.x * 1.5) + acc * (edgeGlow * cy1.x + circuits * pulse * 0.65 * cy1.x + scan * 0.35)
                 + acc * (sub + panel + climb) * cy1.x
                 + (float3(1.0, 1.0, 1.0) * 0.6 + acc) * packets * cy1.x;
    float3 dig = base + lines * fog + acc * scan * 0.12;
    // you become a hologram (Purxiy reference: the player goes dark with bright lavender scanlines drifting up)
    float3 rp = P - pl.xyz;
    [branch] if (length(rp.xz) < 0.62 && rp.y > (an.y > 0.7 ? 0.12 : -0.05) && rp.y < 2.0) {   // (not the ground under your feet)
        float sl = frac(rp.y * 9.0 - t * 0.6);
        float stripe = smoothstep(0.0, 0.12, sl) * smoothstep(0.42, 0.25, sl);
        dig = L * 0.18 + acc * 0.05 + (acc * 0.6 + 0.35) * stripe * (0.6 + 0.4 * lumW);
    }
    // (Purxiy reference, video 3: switching on, a bright wavefront dome sweeps out from you and the world turns digital
    //  behind it - ~250 ms to the horizon, a white-hot front with the accent glowing behind it)
    float tot = abs(cy1.w) - 1.0;
    float age = tot - CY_ON;                                              // (the tube shows the digital world from CY_ON)
    // (the old 0.1 s flash of the whole circuit world with an RGB split is gone: it showed the digital world, took it
    //  away again and then let the front bring it back - the wrong order. The tube comes on showing the world as it
    //  is, and then the front walks out from you.)
    if (age < 0.0) return L;
    // (Fernando 2026-11-20: "the part where the world slowly goes cyber should be a lot slower") the front walks out
    // from you and speeds up: ~3 blocks in the first half second, 25 by 1.5 s, the horizon by ~4 s. Behind it the world
    // does not switch at once: for a block or two it is half real, half wireframe, flickering in cell by cell.
    float R = 1.0 + 3.0 * age + 2.2 * age * age;   // ~16 blocks at 2 s, ~48 at 4 s, the horizon by ~7 s
    float d3 = length(P);
    float band = 2.0 + 0.06 * R;                                          // the transition zone behind the front
    float cellK = cyHash(floor(c5.xyz + P) + 0.37);                        // blocks flip one by one, not as a smooth wipe
    float inside = saturate((R - d3) / band - cellK * 0.8 + 0.4);
    inside = inside * inside * (3.0 - 2.0 * inside);
    float flick = step(0.5, frac(t * 23.0 + cellK * 7.0)) * step(inside, 0.95) * step(0.05, inside);   // the flip flickers
    inside = saturate(inside + flick * 0.35);
    float frontW = exp(-pow((d3 - R) / (0.5 + 0.02 * R), 2.0)) * (1.0 - smoothstep(7.0, 9.0, age));
    float wake = exp(-max(R - d3, 0.0) / (1.5 + 0.05 * R)) * step(d3, R) * (1.0 - smoothstep(7.0, 9.0, age));   // the lines glow hot just behind it
    float3 o = lerp(L, dig + lines * fog * wake * 0.8, reality * inside);
    return o + (float3(1.0, 0.98, 0.95) * 0.55 + acc * 1.2) * frontW;
}

// Cyberspace extras (round 3, from video 3 at 121.5-125 s): data packets - small glowing cubes flying in straight
// lines through the air with comet tails - and the switch-on sequence: an RGB split glitch, a CRT collapse to one bright
// line, a white flash, then the wavefront dome (in cyberspace()).
float3 cyPackets(float3 rd, float dist, float t) {
    float3 acc = cy0.rgb, hot = lerp(acc, float3(1.0, 1.0, 1.0), 0.7);
    float3 L = 0;
    float3 cam = c5.xyz;
    float2 base = floor(cam.xz / 12.0 - 0.5);                        // the 4x4 cells round you
    [loop] for (int k = 0; k < 16; ++k) {
        float2 cid = base + float2(k % 4 - 1, k / 4 - 1);
        float  h1 = frac(sin(dot(cid, float2(127.1, 311.7))) * 43758.5453);
        float  h2 = frac(h1 * 71.3 + 0.17), h3 = frac(h1 * 13.9 + 0.71);
        if (h3 > 0.8 * cy1.x + 0.2) continue;
        bool   axX = h2 > 0.5;
        float  sp = (7.0 + 6.0 * h1) * (frac(h1 * 5.0) > 0.5 ? 1.0 : -1.0);
        float  s = frac(t * sp / 12.0 + h2) * 12.0;                         // where along its cell
        float  y = cam.y + pl.y + 0.5 + floor(h3 * 5.0) * 0.9;            // heights above your feet
        float3 head = float3((cid.x + (axX ? s / 12.0 : h1)) * 12.0, y, (cid.y + (axX ? h2 : s / 12.0)) * 12.0) - cam;
        float3 dir = axX ? float3(sign(sp), 0, 0) : float3(0, 0, sign(sp));
        float  fade = smoothstep(0.0, 1.0, s) * smoothstep(12.0, 11.0, s);  // no pop at the cell's ends
        float3 mid = head - dir * 0.7;                                      // (perf: a cheap reject before the segment maths)
        float  tm = dot(mid, rd);
        if (tm < 0.0 || dot(rd * tm - mid, rd * tm - mid) > 1.2) continue;
        // the tail: a segment behind the head; the head: a little glowing cube (a soft box)
        float3 a = head, b = head - dir * 1.4;
        float3 ab = b - a;
        // closest points between the view ray and the segment
        float d1 = dot(rd, ab), d2 = dot(ab, ab), e1 = dot(rd, a), e2 = dot(ab, a);
        float den = d2 - d1 * d1;
        float u = den > 1e-5 ? saturate((d1 * e1 - e2) / den) : 0.0;
        float tz = dot(a + ab * u, rd);
        if (tz < 0.3 || tz > dist + 0.05) continue;
        float dd = length(rd * tz - (a + ab * u));
        float tail = exp(-pow(dd / 0.022, 2.0)) * (1.0 - u) * (1.0 - u) + exp(-dd / 0.08) * 0.25 * (1.0 - u);
        float th = dot(head, rd);
        float3 hq = abs(rd * th - head);
        float box = max(max(hq.x, hq.y), hq.z);
        float cube = (1.0 - smoothstep(0.06, 0.075, box)) * step(0.3, th) * step(th, dist + 0.05);
        float bloom = exp(-length(rd * th - head) / 0.12) * 0.5 * step(0.3, th) * step(th, dist + 0.05);
        L += (hot * (tail * 1.4 + cube * 1.6) + acc * bloom) * fade;
    }
    return L;
}
// Cyberspace's start-up, as an old tube TV (Fernando 2026-12-29: "the idea is there, like turning on an old-school TV,
// but the order is wrong and it looks too fast, wrongly timed, or both". It was: RGB split, the picture collapsing to
// a line, a flash - all inside 0.3 s, and a set collapses to a line when it is switched OFF.) Now, 1.5 s, in a set's own
// order: the real world switches OFF (the picture squeezes to a bright line, the line to a dot, the dot dies away in
// the dark) and the set comes back ON (a dot, a line racing across, the line opening into the picture - too bright
// at first, with scan lines - and the picture settling, one roll bar passing down). Then, from CY_ON, the digital
// front walks out from you and the world turns (the slow take-over, as before).
//   0.00 - 0.16  off: picture -> line        0.45 - 0.58  on: dot -> line
//   0.16 - 0.28  line -> dot                 0.58 - 0.95  line -> picture (the world again, on a tube)
//   0.28 - 0.45  the dot fades, dark         0.95 - 1.50  settles
static float  gTvGain = 1.0, gTvScan = 0.0, gTvRoll = 0.0;
static float3 gTvOver = float3(0, 0, 0);
static float  gTvBlack = 0.0;
float2 cyTv(float2 px) {              // where on the frame this pixel of the tube looks
    float2 r = px;
    float a = abs(cy1.w) - 1.0;
    // (release audit 2026-12-30: the hand and the hotbar stayed on screen through the blackout - they are drawn after
    //  this pass. The start-up is drawn on the finished frame now, shaders/postfx.hlsl tvUv / tvOut; this copy only
    //  runs when the post pass is not there to do it.)
    [branch] if (cy0.w > 0.0 && a < 1.5 && (uint(c3.x) & 256u) == 0u) {
        float2 h = c4.xy * 0.5;
        float2 d = px - h;
        float3 phos = float3(0.9, 0.95, 1.0) + cy0.rgb * 0.6;
        float  lw = c4.y * 0.0022;                                   // the line's half thickness
        if (a < 0.16) {                                              // off: the picture squeezes to a line, brighter as it goes
            float u = a / 0.16, sc = lerp(1.0, 0.004, u * u * (3.0 - 2.0 * u));
            float y = d.y / sc;
            if (abs(y) > h.y) gTvBlack = 1.0;
            gTvGain = 1.0 + 1.6 * u;
            gTvOver = phos * exp(-pow(d.y / lw, 2.0)) * u * 0.8;
            r.y = h.y + clamp(y, -h.y + 0.5, h.y - 0.5);
        } else if (a < 0.45) {                                       // the line draws in to a dot, the dot glows on and dies
            gTvBlack = 1.0;
            float u = saturate((a - 0.16) / 0.12);
            float hw = lerp(1.0, 0.006, u * u * (3.0 - 2.0 * u)) * h.x;
            float ln = exp(-pow(d.y / lw, 2.0)) * smoothstep(hw, hw * 0.8, abs(d.x)) * (1.0 - u);
            float dt = exp(-dot(d, d) / pow(c4.y * 0.010, 2.0)) * u * exp(-max(a - 0.28, 0.0) * 16.0);
            gTvOver = phos * (ln * 1.8 + dt * 2.2 + exp(-length(d) / (c4.y * 0.05)) * 0.25 * dt);
        } else if (a < 0.58) {                                       // on: a dot, then the line races out to both sides
            gTvBlack = 1.0;
            float u = (a - 0.45) / 0.13, e = 1.0 - (1.0 - u) * (1.0 - u);
            float hw = lerp(0.006, 1.02, e) * h.x;
            float ln = exp(-pow(d.y / (lw * (1.0 + u)), 2.0)) * smoothstep(hw, hw * 0.85, abs(d.x));
            gTvOver = phos * (ln * 2.2 + exp(-abs(d.y) / (lw * 14.0)) * 0.25 * smoothstep(hw, hw * 0.5, abs(d.x)));
        } else if (a < 0.95) {                                       // the line opens into the picture
            float u = (a - 0.58) / 0.37, e = 1.0 - pow(1.0 - u, 3.0), sc = lerp(0.004, 1.0, e);
            float y = d.y / sc;
            if (abs(y) > h.y) gTvBlack = 1.0;
            gTvGain = lerp(2.1, 1.25, e);
            gTvScan = 0.30 * (1.0 - 0.5 * e);
            gTvOver = phos * exp(-pow(d.y / (lw * 1.5), 2.0)) * (1.0 - e) * 1.2;
            r.y = h.y + clamp(y, -h.y + 0.5, h.y - 0.5);
        } else {                                                     // settles: the brightness comes down, a last shiver, one roll bar
            float u = (a - 0.95) / 0.55, k = (1.0 - u) * (1.0 - u);
            gTvGain = 1.0 + 0.25 * k;
            gTvScan = 0.15 * k;
            gTvRoll = exp(-pow((px.y / c4.y - (u * 1.4 - 0.2)) / 0.07, 2.0)) * 0.10 * (1.0 - u);
            r.y = clamp(px.y + sin(a * 46.0) * c4.y * 0.0035 * k, 0.5, c4.y - 0.5);
        }
    }
    return r;
}
float3 cyTvOut(float3 o, float2 pxScreen) {   // o: the finished pixel (gamma)
    if (gTvBlack > 0.5) o = 0;
    o *= gTvGain * (1.0 - gTvScan * (0.5 + 0.5 * sin(pxScreen.y * 3.14159265 * 2.0 / max(3.0, c4.y / 360.0))));
    return o + gTvOver + gTvRoll;
}

// [Cute World] kawaii faces (Fernando: "make it doable in Hive" ... "at least 10 faces at random, and they change when
// they're hit - startled, shy or mad"). BF sends each nearby player's / mob's head yaw, real height, which face is
// theirs (0-11, from its id) and a reaction while it is just hurt. Drawn on the front face of the head in face units
// (x right, y up, -1..1). 12 faces: 0 sparkle + w, 1 happy ^^ + D, 2 wink + tongue, 3 >< + o, 4 heart eyes, 5 star
// eyes, 6 sleepy, 7 uwu, 8 teary sparkle, 9 dot eyes + :3, 10 OwO, 11 smug. Reactions: 1 startled O_O + sweat drop,
// 2 shy (eyes aside, big blush, wavy mouth), 3 mad (brows, >< , fang, anger mark).
float kwSeg(float2 p, float2 a, float2 b) { float2 pa = p - a, ba = b - a; float h = saturate(dot(pa, ba) / dot(ba, ba)); return length(pa - ba * h); }
float kwArc(float2 p, float2 c, float r, float up) {          // an arc of a circle: up = 1 the top half (^), -1 the bottom (u)
    float2 q = p - c; float d = abs(length(q) - r);
    return q.y * up > -0.25 * r ? d : 9.0;
}
float kwHeart(float2 p) { p.y -= 0.05; p.x = abs(p.x); float d = length(p - float2(0.06, 0.05)) - 0.075; return min(d, max(-p.y - 0.12 + p.x * 1.1, 0.0) + (p.y < 0.05 ? max(p.x - 0.13 - p.y * 0.9, 0.0) : 9.0)); }
float kwStar(float2 p, float r) { float a = atan2(p.x, p.y), k = 6.2831853 / 5.0; a = fmod(a + 7.0 * k, k) - k * 0.5; float l = length(p); return l * cos(a) * 0.0 + (l - r * (0.55 + 0.45 * pow(abs(cos(a * 2.5)), 6.0))); }
static float gKwAA = 0.01;   // half a screen pixel, in face units (set per face): edges soften by exactly that much
void kwPaint(inout float3 c, float d, float w, float3 col) { float e = max(w * 0.15, gKwAA); c = lerp(c, col, 1.0 - smoothstep(w * 0.85 - e, w * 0.85 + e, d)); }
void kwSparkleEye(inout float3 c, float2 q, float s, float2 look, float lid) {
    float2 eq = q / float2(0.24, 0.34) / s;
    float r = length(eq);
    if (r > 1.15) return;
    float3 iris = lerp(lerp(float3(0.10, 0.06, 0.30), cu0.rgb, 0.35), float3(0.55, 0.85, 1.0), saturate(-q.y * 2.0 + 0.3));
    float3 ec = r > 0.92 ? float3(0.06, 0.03, 0.10) : iris;
    if (q.y > 0.22 * s && r > 0.8) ec = float3(0.03, 0.02, 0.06);
    float pr = length((q - look) / float2(0.10, 0.15) / s);
    ec = lerp(ec, float3(0.04, 0.02, 0.10), smoothstep(1.0, 0.85, pr));
    float h1 = length(q - look - float2(-0.07, 0.11) * s) / (0.07 * s), h2 = length(q - look - float2(0.06, -0.13) * s) / (0.035 * s);
    ec = lerp(ec, float3(1.0, 1.0, 1.0), max(smoothstep(1.0, 0.8, h1), smoothstep(1.0, 0.75, h2)));
    float a = smoothstep(1.12, 1.0, r) * (q.y < (1.0 - lid) * 0.34 * s ? 1.0 : 0.0);   // lid: the top part closed
    c = lerp(c, ec, a);
    if (lid > 0.01) kwPaint(c, abs(q.y - (1.0 - lid) * 0.34 * s) + max(abs(q.x) - 0.24 * s, 0.0), 0.03, float3(0.06, 0.03, 0.10));
}
// ---- round 2 (Fernando's references: thick top lashes with a flick, layered irises, big highlights, striped blush,
// spiral / blank panic eyes, waterfall tears, chibi rage with red marks, a pout with an anger mark). Original faces in
// those anime styles - no characters.
float kwTop(float x) { return 0.30 * sqrt(saturate(1.0 - (x / 0.23) * (x / 0.23))); }
// an anime eye at q (eye units), side -1 left / +1 right (the outer corner), s scale, iris colour, lid 0 open .. 1 shut,
// look: iris offset, star: a 4-point sparkle, tear: a wet glossy rim
void animeEye(inout float3 c, float2 q, float side, float s, float3 irisC, float lid, float2 look, float star, float tear) {
    q /= s;
    float3 ink = float3(0.09, 0.03, 0.07);
    float topY = lerp(0.30, -0.04, lid);
    float r = length(q / float2(0.23, 0.30));
    if (r < 1.0 && q.y < topY) {
        float3 col = float3(0.98, 0.97, 1.0);
        float2 iq = (q - look) / float2(0.175, 0.26);
        float ir = length(iq);
        if (ir < 1.0) {
            float3 ic = lerp(irisC * 0.22, irisC, smoothstep(0.65, -0.25, iq.y));                       // dark at the top
            ic = lerp(ic, lerp(irisC, float3(1.0, 1.0, 1.0), 0.5), smoothstep(-0.35, -0.85, iq.y) * smoothstep(1.0, 0.65, ir));   // light lower crescent
            ic = lerp(ic, irisC * 0.12, smoothstep(0.82, 1.0, ir));                                   // dark rim
            float pr = length((q - look - float2(0.0, 0.03)) / float2(0.075, 0.13));
            ic = lerp(ic, float3(0.04, 0.02, 0.06), smoothstep(1.0, 0.8, pr));
            col = ic;
        }
        float h1 = length(q - look - float2(-0.065, 0.10)) / 0.07, h2 = length(q - look - float2(0.07, -0.13)) / 0.032;
        col = lerp(col, float3(1.0, 1.0, 1.0), max(smoothstep(1.0, 0.82, h1), smoothstep(1.0, 0.7, h2)));
        if (star > 0.5) {
            float2 sq = q - look - float2(0.035, -0.01);
            float st = min(abs(sq.x) * 7.0 + abs(sq.y) * 1.3, abs(sq.y) * 7.0 + abs(sq.x) * 1.3);
            col = lerp(col, float3(1.0, 0.88, 0.96), smoothstep(0.30, 0.18, st));
        }
        if (tear > 0.0) col = lerp(col, float3(0.78, 0.93, 1.0), tear * smoothstep(0.7, 0.97, r) * smoothstep(-0.05, -0.5, q.y));
        c = lerp(c, col, smoothstep(1.0, 0.95, r));
        if (q.y < 0.0) kwPaint(c, abs(r - 1.0) * 0.2, 0.010, ink * 1.4);                            // thin lower line
    }
    // the top lash: a thick band riding the lid, a flick at the outer corner, a fine crease above
    float lx = clamp(q.x, -0.24, 0.24);
    float ly = min(kwTop(lx), topY);
    if (abs(q.x) < 0.25) kwPaint(c, abs(q.y - ly - 0.012) - 0.026 * (1.0 - 0.4 * abs(q.x) / 0.25), 0.01, ink);
    float ey = min(kwTop(0.205), topY);
    kwPaint(c, kwSeg(q, float2(side * 0.20, ey), float2(side * 0.33, ey + 0.08)) - 0.018, 0.008, ink);
    if (lid < 0.3) kwPaint(c, abs(length((q - float2(0.0, -0.06)) / float2(0.27, 0.43)) - 1.0) * 0.27 + max(-q.y + 0.25, 0.0) * 9.0, 0.007, ink * 1.8);
}
void kwBrow(inout float3 c, float2 f, float tilt, float y) {          // tilt > 0: angry (inner end down), < 0: worried
    [unroll] for (int e = -1; e <= 1; e += 2) {
        float2 a = float2(float(e) * 0.70, y + tilt * 0.10), b = float2(float(e) * 0.18, y - tilt * 0.10);
        kwPaint(c, kwSeg(f, a, b) - 0.02, 0.012, float3(0.09, 0.03, 0.07));
    }
}
void kwBlush(inout float3 c, float2 f, float k, int style) {           // 0 strokes, 1 stripes, 2 white ticks
    [unroll] for (int b = -1; b <= 1; b += 2) {
        float2 bq = float2(f.x - float(b) * 0.55, f.y + 0.40) / float2(0.25, 0.13);
        c = lerp(c, float3(1.0, 0.48, 0.60), exp(-dot(bq, bq) * 1.3) * k);
        float2 lq = f - float2(float(b) * 0.55, -0.40);
        if (style == 1 && abs(lq.x) < 0.17 && abs(lq.y) < 0.07) c = lerp(c, float3(0.85, 0.25, 0.35), 0.6 * step(0.5, frac(lq.y * 30.0)));
        [unroll] for (int l = 0; l < 3; ++l) {
            float2 sq = lq - float2((float(l) - 1.0) * 0.08, 0.0);
            if (style == 0) kwPaint(c, abs(sq.x + sq.y * 0.5) + max(abs(sq.y) - 0.055, 0.0), 0.016, float3(0.80, 0.25, 0.35));
            if (style == 2 && l < 2) kwPaint(c, abs(sq.x + 0.04) + max(abs(sq.y) - 0.05, 0.0), 0.014, float3(1.0, 1.0, 1.0));
        }
    }
}
void kwOpenMouth(inout float3 c, float2 m, float w, float h, float wob) {   // a big open mouth: dark inside, pink tongue
    float an = atan2(m.y, m.x);
    float d = length(m / float2(w, h)) - 1.0 + wob * sin(an * 9.0 + c2.w * 30.0) * 0.12;
    if (d < 0.0) c = lerp(float3(0.30, 0.04, 0.08), float3(1.0, 0.55, 0.62), smoothstep(-0.25 * h, -0.55 * h, m.y));
    kwPaint(c, abs(d) * min(w, h), 0.012, float3(0.09, 0.03, 0.07));
}
void kwTears(inout float3 c, float2 f, float t) {                      // waterfall tears
    [unroll] for (int e = -1; e <= 1; e += 2) {
        float x0 = float(e) * 0.42 + float(e) * 0.06;
        float yy = f.y + 0.22;
        if (yy > 0.0 || yy < -0.85) continue;
        float x = x0 + 0.035 * sin(yy * 18.0 + t * 9.0);
        float d = abs(f.x - x) - (0.055 + 0.02 * sin(yy * 30.0 - t * 14.0));
        if (d < 0.0) c = lerp(float3(0.60, 0.82, 1.0), float3(0.95, 0.99, 1.0), smoothstep(-0.03, -0.0, d) * 0.0 + 0.5 + 0.5 * sin(yy * 40.0 - t * 20.0));
        kwPaint(c, abs(d), 0.008, float3(0.35, 0.55, 0.85));
    }
}
float3 kawaiiFaceCombat(float3 c, float2 f, int combat, float2 L, float2 R, float2 m, float3 ink, float t) {
    int cf = combat - 1;
    if (cf == 0 || cf == 1) {                                           // STARTLED
        kwBlush(c, f, 0.6, 0);
        if (cf == 0) {                                                  // spiral eyes, wobbly scream
            [unroll] for (int e = 0; e < 2; ++e) {
                float2 q = e == 0 ? L : R; float r = length(q);
                if (r < 0.24) { float a = atan2(q.y, q.x) / 6.2831853; float sp = frac(r * 10.0 - a - t * 3.0); c = lerp(float3(1.0, 1.0, 1.0), ink, smoothstep(0.30, 0.18, abs(sp - 0.5))); }
                kwPaint(c, abs(r - 0.24), 0.02, ink);
            }
            kwOpenMouth(c, m + float2(0.0, -0.02), 0.20, 0.13, 1.0);
            [unroll] for (int s2 = -1; s2 <= 1; s2 += 2) { float2 w = f - float2(float(s2) * 0.88, 0.0); kwPaint(c, abs(w.x - 0.03 * sin(w.y * 40.0)) + max(abs(w.y) - 0.2, 0.0), 0.012, ink); }   // shake lines
        } else {                                                        // blank white O_O, a sweat drop
            [unroll] for (int e = 0; e < 2; ++e) { float2 q = e == 0 ? L : R; kwPaint(c, length(q) - 0.25, 0.02, float3(1.0, 1.0, 1.0)); kwPaint(c, abs(length(q) - 0.25), 0.022, ink); }
            kwOpenMouth(c, m, 0.15, 0.11, 0.0);
            float2 sd = f - float2(-0.80, 0.55);
            kwPaint(c, length(sd / float2(1.0, 1.5)) - 0.08 + max(sd.y, 0.0) * 0.7, 0.012, float3(0.6, 0.85, 1.0));
        }
        return c;
    }
    if (cf == 2 || cf == 3) {                                           // SHY / TEARY
        kwBlush(c, f, 0.9, 0);
        kwBrow(c, f, -0.8, 0.46);
        if (cf == 2) {                                                  // trembling teary pout
            animeEye(c, L, -1.0, 1.0, float3(0.20, 0.25, 0.55), 0.1, float2(0.0, -0.03), 0.0, 1.0);
            animeEye(c, R,  1.0, 1.0, float3(0.20, 0.25, 0.55), 0.1, float2(0.0, -0.03), 0.0, 1.0);
            kwPaint(c, kwArc(m, float2(0.0, -0.09), 0.10, 1.0), 0.016, ink);
        } else {                                                        // waterfall crying
            [unroll] for (int e = 0; e < 2; ++e) kwPaint(c, abs((e == 0 ? L : R).y + 0.02 * cos((e == 0 ? L : R).x * 14.0)) + max(abs((e == 0 ? L : R).x) - 0.22, 0.0), 0.04, ink);
            kwTears(c, f, t);
            kwPaint(c, abs(m.y - 0.03 * sin(m.x * 45.0)) + max(abs(m.x) - 0.15, 0.0), 0.016, ink);
        }
        return c;
    }
    if (cf == 4) {                                                      // glare, pout, anger mark
        kwBrow(c, f, 1.0, 0.46);
        animeEye(c, L, -1.0, 0.95, float3(0.55, 0.15, 0.15), 0.35, 0, 0.0, 0.0);
        animeEye(c, R,  1.0, 0.95, float3(0.55, 0.15, 0.15), 0.35, 0, 0.0, 0.0);
        kwBlush(c, f, 0.6, 0);
        kwPaint(c, min(kwArc(m - float2(0.0, 0.045), 0, 0.045, -1.0), kwArc(m - float2(0.0, -0.045), 0, 0.045, -1.0)) + (m.x < -0.01 ? 9.0 : 0.0), 0.016, ink);
        float2 am = f - float2(0.68, 0.70);
        kwPaint(c, min(min(kwArc(am, float2(0.08, 0.08), 0.07, -1.0), kwArc(am, float2(-0.08, 0.08), 0.07, -1.0)), min(kwArc(am, float2(0.08, -0.08), 0.07, 1.0), kwArc(am, float2(-0.08, -0.08), 0.07, 1.0))), 0.028, float3(0.92, 0.12, 0.2));
        return c;
    }
    if (cf == 5) {                                                      // > < shouting, fang, a puff of steam
        kwBlush(c, f, 0.8, 1); kwBrow(c, f, 1.0, 0.50);
        kwPaint(c, min(kwSeg(L, float2(-0.18, 0.12), float2(0.14, 0.0)), kwSeg(L, float2(0.14, 0.0), float2(-0.18, -0.12))), 0.045, ink);
        kwPaint(c, min(kwSeg(R, float2(0.18, 0.12), float2(-0.14, 0.0)), kwSeg(R, float2(-0.14, 0.0), float2(0.18, -0.12))), 0.045, ink);
        kwOpenMouth(c, m + float2(0.0, 0.02), 0.20, 0.14, 0.0);
        [unroll] for (int k = 0; k < 3; ++k) { float2 sp = f - float2(0.78 + 0.08 * sin(t * 5.0 + float(k)), 0.55 + frac(t * 1.5 + float(k) / 3.0) * 0.4); kwPaint(c, abs(length(sp) - 0.06), 0.015, float3(0.95, 0.95, 1.0)); }
        return c;
    }
    if (cf == 6) {                                                      // x_x knocked out
        kwBlush(c, f, 0.5, 0);
        [unroll] for (int e = 0; e < 2; ++e) { float2 q = e == 0 ? L : R; kwPaint(c, min(kwSeg(q, float2(-0.15, 0.15), float2(0.15, -0.15)), kwSeg(q, float2(-0.15, -0.15), float2(0.15, 0.15))), 0.045, ink); }
        kwPaint(c, abs(m.y - 0.02 * sin(m.x * 50.0)) + max(abs(m.x) - 0.14, 0.0), 0.016, ink);
        [unroll] for (int k = 0; k < 3; ++k) { float a = t * 3.0 + float(k) * 2.094; float2 sp = f - float2(cos(a) * 0.55, 0.78 + sin(a) * 0.10); kwPaint(c, kwStar(sp, 0.08), 0.01, float3(1.0, 0.85, 0.3)); }
        return c;
    }
    if (cf == 7) {                                                      // nervous: shrunk pupils, wobbly smile, sweat
        kwBlush(c, f, 0.5, 0); kwBrow(c, f, -0.6, 0.48);
        [unroll] for (int e = 0; e < 2; ++e) { float2 q = e == 0 ? L : R; kwPaint(c, length(q / float2(0.85, 1.0)) - 0.22, 0.02, float3(1.0, 1.0, 1.0)); kwPaint(c, abs(length(q / float2(0.85, 1.0)) - 0.22), 0.02, ink); kwPaint(c, length(q - float2(0.03 * sin(t * 30.0), 0.0)) - 0.035, 0.01, ink); }
        kwPaint(c, abs(m.y - 0.04 * sin(m.x * 38.0)) + max(abs(m.x) - 0.18, 0.0), 0.016, ink);
        [unroll] for (int k = 0; k < 2; ++k) { float2 sd = f - float2(-0.78 + 0.12 * float(k), 0.60 - 0.18 * float(k)); kwPaint(c, length(sd / float2(1.0, 1.5)) - 0.07 + max(sd.y, 0.0) * 0.7, 0.012, float3(0.6, 0.85, 1.0)); }
        return c;
    }
    if (cf == 8) {                                                      // starstruck: huge sparkly eyes, open mouth, sparkles round
        kwBlush(c, f, 0.8, 2);
        animeEye(c, L, -1.0, 1.15, float3(0.75, 0.35, 0.95), 0.0, 0, 1.0, 0.6); animeEye(c, R, 1.0, 1.15, float3(0.75, 0.35, 0.95), 0.0, 0, 1.0, 0.6);
        kwOpenMouth(c, m + float2(0.0, 0.01), 0.12, 0.12, 0.0);
        [unroll] for (int k = 0; k < 4; ++k) { float2 sp = f - float2((k < 2 ? -0.82 : 0.82), 0.55 - 0.35 * float(k & 1)); float tw = 0.7 + 0.3 * sin(t * 8.0 + float(k) * 2.0); float st = min(abs(sp.x) * 6.0 + abs(sp.y) * 1.2, abs(sp.y) * 6.0 + abs(sp.x) * 1.2); kwPaint(c, st - 0.35 * tw, 0.05, float3(1.0, 0.95, 0.6)); }
        return c;
    }
    if (cf == 9) {                                                      // gritted teeth
        kwBlush(c, f, 0.6, 1); kwBrow(c, f, 1.0, 0.48);
        animeEye(c, L, -1.0, 0.9, float3(0.75, 0.2, 0.1), 0.45, 0, 0.0, 0.0); animeEye(c, R, 1.0, 0.9, float3(0.75, 0.2, 0.1), 0.45, 0, 0.0, 0.0);
        float2 tq = m / float2(0.20, 0.07); float d = max(abs(tq.x), abs(tq.y)) - 1.0;
        if (d < 0.0) c = float3(1.0, 1.0, 1.0);
        kwPaint(c, abs(d) * 0.07, 0.008, ink);
        if (d < 0.0) { kwPaint(c, abs(m.y), 0.006, ink); kwPaint(c, abs(frac(m.x / 0.05) - 0.5) * 0.05, 0.004, ink); }
        return c;
    }
    if (cf == 10) {                                                     // wailing: shut eyes, big crying mouth, waterfall
        kwBlush(c, f, 0.9, 1); kwBrow(c, f, -0.9, 0.48);
        kwPaint(c, kwArc(L, float2(0, 0.10), 0.16, -1.0), 0.035, ink); kwPaint(c, kwArc(R, float2(0, 0.10), 0.16, -1.0), 0.035, ink);
        kwTears(c, f, t);
        kwOpenMouth(c, m + float2(0.0, 0.0), 0.18, 0.15, 0.5);
        return c;
    }
    {                                                                   // 11: puffed cheeks pout
        kwBrow(c, f, 0.8, 0.48);
        [unroll] for (int b = -1; b <= 1; b += 2) { float2 pq = (f - float2(float(b) * 0.45, -0.40)) / float2(0.30, 0.22); c = lerp(c, float3(1.0, 0.55, 0.65), smoothstep(1.0, 0.7, length(pq)) * 0.8); kwPaint(c, abs(length(pq) - 1.0) * 0.22, 0.01, float3(0.75, 0.3, 0.4)); }
        animeEye(c, L, -1.0, 0.9, float3(0.3, 0.55, 0.9), 0.3, float2(0.04, 0.0), 0.0, 0.3); animeEye(c, R, 1.0, 0.9, float3(0.3, 0.55, 0.9), 0.3, float2(0.04, 0.0), 0.0, 0.3);
        kwPaint(c, length(m / float2(1.0, 1.2)) - 0.035, 0.01, float3(0.75, 0.2, 0.3));
        return c;
    }
}
float3 kawaiiFaceNormal(float3 c, float2 f, int face, float2 L, float2 R, float2 m, float3 ink, float t) {
    float3 irisCols[6] = { float3(0.25, 0.45, 0.95), float3(0.55, 0.30, 0.12), float3(0.85, 0.45, 0.10), float3(0.60, 0.12, 0.15), float3(0.18, 0.22, 0.60), float3(0.55, 0.25, 0.85) };
    float3 ic = irisCols[face % 6];
    if (face == 0) {        // gentle: soft smile
        kwBlush(c, f, 0.75, 0); animeEye(c, L, -1.0, 1.0, ic, 0.12, 0, 1.0, 0.0); animeEye(c, R, 1.0, 1.0, ic, 0.12, 0, 1.0, 0.0);
        kwPaint(c, kwArc(m, float2(0.0, 0.07), 0.09, -1.0), 0.013, ink);
    } else if (face == 1) { // excited: star sparkle, big open mouth, white ticks
        kwBlush(c, f, 0.6, 2); animeEye(c, L, -1.0, 1.05, ic, 0.0, 0, 1.0, 0.0); animeEye(c, R, 1.0, 1.05, ic, 0.0, 0, 1.0, 0.0);
        kwBrow(c, f, -0.15, 0.50); kwOpenMouth(c, m + float2(0.0, 0.02), 0.20, 0.15, 0.0);
    } else if (face == 2) { // happy tongue, striped blush
        kwBlush(c, f, 0.7, 1); animeEye(c, L, -1.0, 1.0, ic, 0.0, float2(0.02, 0.0), 0.0, 0.0); animeEye(c, R, 1.0, 1.0, ic, 0.0, float2(-0.02, 0.0), 0.0, 0.0);
        { float d = max(length(m / float2(0.13, 0.15)) - 1.0, m.y - 0.01); if (d < 0.0) c = float3(1.0, 0.55, 0.62); kwPaint(c, abs(d) * 0.13, 0.010, ink); }
    } else if (face == 3) { // smug: half lids, brows in, little triangle mouth
        kwBlush(c, f, 0.6, 0); kwBrow(c, f, 0.9, 0.42);
        animeEye(c, L, -1.0, 1.0, ic, 0.38, 0, 0.0, 0.0); animeEye(c, R, 1.0, 1.0, ic, 0.38, 0, 0.0, 0.0);
        { float2 tq = m - float2(0.0, -0.01); float d = max(max(-tq.y - 0.04, tq.y * 0.6 + abs(tq.x) - 0.05), 0.0) + max(max(-tq.y - 0.04, tq.y * 0.6 + abs(tq.x) - 0.05), -1.0) * 0.0;
          float tri = max(-tq.y - 0.045, abs(tq.x) * 1.4 + tq.y - 0.05); if (tri < 0.0) c = float3(0.82, 0.30, 0.32); kwPaint(c, abs(tri), 0.008, ink); }
    } else if (face == 4) { // hopeful teary
        kwBlush(c, f, 0.7, 0); kwBrow(c, f, -0.7, 0.48);
        animeEye(c, L, -1.0, 1.08, ic, 0.0, float2(0.0, 0.02), 1.0, 0.8); animeEye(c, R, 1.0, 1.08, ic, 0.0, float2(0.0, 0.02), 1.0, 0.8);
        kwPaint(c, kwArc(m, float2(0.0, 0.04), 0.06, -1.0), 0.012, ink);
    } else if (face == 5) { // ^^ + w
        kwBlush(c, f, 0.75, 0);
        kwPaint(c, kwArc(L, float2(0, -0.08), 0.17, 1.0), 0.035, ink); kwPaint(c, kwArc(R, float2(0, -0.08), 0.17, 1.0), 0.035, ink);
        float ww = abs(abs(m.x) - 0.07); kwPaint(c, abs(m.y - (0.035 - ww * ww * 6.0)) + max(abs(m.x) - 0.15, 0.0), 0.018, ink);
    } else if (face == 6) { // tsundere: shut eyes, pout, brows in
        kwBlush(c, f, 0.85, 0); kwBrow(c, f, 0.6, 0.44);
        [unroll] for (int e = -1; e <= 1; e += 2) { float2 q = e == -1 ? L : R; kwPaint(c, kwArc(q, float2(0, 0.10), 0.18, -1.0), 0.03, ink); kwPaint(c, kwSeg(q, float2(float(e) * 0.17, 0.0), float2(float(e) * 0.26, 0.05)), 0.02, ink); }
        kwPaint(c, min(kwArc(m - float2(0.0, 0.045), 0, 0.045, -1.0), kwArc(m - float2(0.0, -0.045), 0, 0.045, -1.0)) + (m.x < -0.01 ? 9.0 : 0.0), 0.016, ink);
    } else if (face == 7) { // heart eyes
        kwBlush(c, f, 0.75, 1);
        kwPaint(c, kwHeart(L * 0.55), 0.02, float3(1.0, 0.25, 0.5)); kwPaint(c, kwHeart(R * 0.55), 0.02, float3(1.0, 0.25, 0.5));
        kwPaint(c, abs(kwHeart(L * 0.55)), 0.012, ink * 2.0); kwPaint(c, abs(kwHeart(R * 0.55)), 0.012, ink * 2.0);
        kwPaint(c, length(L * 0.55 - float2(-0.05, 0.08)) - 0.025, 0.01, float3(1.0, 1.0, 1.0)); kwPaint(c, length(R * 0.55 - float2(-0.05, 0.08)) - 0.025, 0.01, float3(1.0, 1.0, 1.0));
        kwOpenMouth(c, m + float2(0.0, 0.02), 0.12, 0.09, 0.0);
    } else if (face == 8) { // starry
        kwBlush(c, f, 0.6, 2);
        kwPaint(c, kwStar(L, 0.25), 0.02, float3(1.0, 0.85, 0.30)); kwPaint(c, kwStar(R, 0.25), 0.02, float3(1.0, 0.85, 0.30));
        kwPaint(c, abs(kwStar(L, 0.25)), 0.015, ink); kwPaint(c, abs(kwStar(R, 0.25)), 0.015, ink);
        kwOpenMouth(c, m + float2(0.0, 0.02), 0.17, 0.13, 0.0);
    } else if (face == 9) { // sleepy
        kwBlush(c, f, 0.6, 0);
        animeEye(c, L, -1.0, 1.0, ic, 0.8, 0, 0.0, 0.0); animeEye(c, R, 1.0, 1.0, ic, 0.8, 0, 0.0, 0.0);
        float2 z = f - float2(0.72, 0.68);
        kwPaint(c, min(min(kwSeg(z, float2(-0.07, 0.07), float2(0.07, 0.07)), kwSeg(z, float2(0.07, 0.07), float2(-0.07, -0.07))), kwSeg(z, float2(-0.07, -0.07), float2(0.07, -0.07))), 0.02, ink);
        kwPaint(c, abs(length(m / float2(1.0, 1.25)) - 0.04), 0.014, ink);
    } else if (face == 10) { // dot eyes :3
        kwBlush(c, f, 0.8, 0);
        kwPaint(c, length(L / float2(1.0, 1.4)) - 0.07, 0.015, ink); kwPaint(c, length(R / float2(1.0, 1.4)) - 0.07, 0.015, ink);
        kwPaint(c, length(L - float2(-0.02, 0.04)) - 0.02, 0.008, float3(1.0, 1.0, 1.0)); kwPaint(c, length(R - float2(-0.02, 0.04)) - 0.02, 0.008, float3(1.0, 1.0, 1.0));
        kwPaint(c, min(kwArc(m - float2(-0.05, 0.0), 0, 0.05, -1.0), kwArc(m - float2(0.05, 0.0), 0, 0.05, -1.0)), 0.018, ink);
    } else if (face == 11) { // wink + tongue
        kwBlush(c, f, 0.75, 1);
        animeEye(c, L, -1.0, 1.0, ic, 0.0, 0, 1.0, 0.0);
        kwPaint(c, kwArc(R, float2(0, -0.06), 0.17, 1.0), 0.03, ink);
        kwPaint(c, kwArc(m, float2(0, 0.06), 0.11, -1.0), 0.016, ink);
        { float2 tq = m - float2(0.05, -0.07); float d = length(tq / float2(1.0, 1.2)) - 0.055; if (d < 0.0 && tq.y < 0.04) c = float3(1.0, 0.50, 0.58); }
    } else if (face == 12) { // cat: sparkle eyes, :3, whiskers
        kwBlush(c, f, 0.7, 0); animeEye(c, L, -1.0, 1.0, float3(0.35, 0.75, 0.35), 0.0, 0, 1.0, 0.0); animeEye(c, R, 1.0, 1.0, float3(0.35, 0.75, 0.35), 0.0, 0, 1.0, 0.0);
        kwPaint(c, min(kwArc(m - float2(-0.05, 0.0), 0, 0.05, -1.0), kwArc(m - float2(0.05, 0.0), 0, 0.05, -1.0)), 0.016, ink);
        [unroll] for (int w2 = 0; w2 < 4; ++w2) { float sx = w2 < 2 ? -1.0 : 1.0; float dy = (float(w2 & 1) - 0.5) * 0.10; kwPaint(c, kwSeg(f, float2(sx * 0.60, -0.40 + dy), float2(sx * 0.92, -0.36 + dy * 2.0)), 0.012, ink); }
    } else if (face == 13) { // blep: dot eyes, tongue out
        kwBlush(c, f, 0.75, 0);
        kwPaint(c, length(L / float2(1.0, 1.3)) - 0.08, 0.015, ink); kwPaint(c, length(R / float2(1.0, 1.3)) - 0.08, 0.015, ink);
        kwPaint(c, length(L - float2(-0.025, 0.04)) - 0.022, 0.008, float3(1.0, 1.0, 1.0)); kwPaint(c, length(R - float2(-0.025, 0.04)) - 0.022, 0.008, float3(1.0, 1.0, 1.0));
        kwPaint(c, kwSeg(m, float2(-0.06, 0.03), float2(0.06, 0.03)), 0.012, ink);
        { float2 tq = m - float2(0.0, -0.03); float d = max(length(tq / float2(1.0, 1.3)) - 0.06, tq.y - 0.05); if (d < 0.0) c = float3(1.0, 0.5, 0.58); kwPaint(c, abs(d), 0.008, ink); }
    } else if (face == 14) { // flustered: eyes aside, big blush, tiny wavy mouth
        kwBlush(c, f, 1.0, 1); kwBrow(c, f, -0.5, 0.48);
        animeEye(c, L, -1.0, 1.0, float3(0.85, 0.35, 0.55), 0.15, float2(0.07, -0.04), 0.0, 0.4); animeEye(c, R, 1.0, 1.0, float3(0.85, 0.35, 0.55), 0.15, float2(0.07, -0.04), 0.0, 0.4);
        kwPaint(c, abs(m.y - 0.02 * sin(m.x * 60.0)) + max(abs(m.x) - 0.08, 0.0), 0.012, ink);
    } else if (face == 15) { // content: closed u u, soft smile
        kwBlush(c, f, 0.7, 0);
        kwPaint(c, kwArc(L, float2(0, 0.08), 0.16, -1.0), 0.03, ink); kwPaint(c, kwArc(R, float2(0, 0.08), 0.16, -1.0), 0.03, ink);
        kwPaint(c, kwArc(m, float2(0.0, 0.07), 0.09, -1.0), 0.014, ink);
    } else if (face == 16) { // amazed: sparkly eyes, little o
        kwBlush(c, f, 0.6, 2); animeEye(c, L, -1.0, 1.1, float3(0.2, 0.75, 0.85), 0.0, float2(0.0, 0.03), 1.0, 0.0); animeEye(c, R, 1.0, 1.1, float3(0.2, 0.75, 0.85), 0.0, float2(0.0, 0.03), 1.0, 0.0);
        kwPaint(c, abs(length(m / float2(1.0, 1.25)) - 0.05), 0.016, ink);
    } else if (face == 17) { // sly cat smirk with a fang
        kwBlush(c, f, 0.55, 0); kwBrow(c, f, 0.4, 0.46);
        animeEye(c, L, -1.0, 1.0, float3(0.95, 0.75, 0.15), 0.42, float2(-0.04, 0.0), 0.0, 0.0); animeEye(c, R, 1.0, 1.0, float3(0.95, 0.75, 0.15), 0.42, float2(-0.04, 0.0), 0.0, 0.0);
        kwPaint(c, kwArc(m - float2(0.04, 0.0), float2(0.0, 0.06), 0.09, -1.0), 0.014, ink);
        { float2 fq = m - float2(0.06, -0.025); float d = max(max(-fq.y - 0.045, fq.y), abs(fq.x) - 0.02 * (1.0 + fq.y / 0.045)); kwPaint(c, d, 0.004, float3(1.0, 1.0, 1.0)); }
    } else if (face == 18) { // tears of joy: ^^ with happy tears, big grin
        kwBlush(c, f, 0.8, 0);
        kwPaint(c, kwArc(L, float2(0, -0.08), 0.16, 1.0), 0.035, ink); kwPaint(c, kwArc(R, float2(0, -0.08), 0.16, 1.0), 0.035, ink);
        [unroll] for (int e = 0; e < 2; ++e) kwPaint(c, length(((e == 0 ? L : R) - float2(e == 0 ? -0.20 : 0.20, -0.14)) / float2(1.0, 1.4)) - 0.045, 0.01, float3(0.6, 0.88, 1.0));
        kwOpenMouth(c, m + float2(0.0, 0.03), 0.17, 0.12, 0.0);
    } else if (face == 19) { // wink with a heart
        kwBlush(c, f, 0.75, 0); animeEye(c, L, -1.0, 1.0, float3(0.95, 0.35, 0.55), 0.0, 0, 1.0, 0.0);
        kwPaint(c, kwArc(R, float2(0, -0.06), 0.17, 1.0), 0.03, ink);
        kwPaint(c, kwHeart((f - float2(0.78, 0.30)) * 2.6), 0.03, float3(1.0, 0.3, 0.55));
        kwPaint(c, kwArc(m, float2(0.0, 0.07), 0.09, -1.0), 0.014, ink);
    } else if (face == 20) { // derp: one big eye, one small, tongue
        kwBlush(c, f, 0.6, 0);
        animeEye(c, L, -1.0, 1.0, float3(0.45, 0.65, 0.25), 0.0, 0, 0.0, 0.0); animeEye(c, R, 1.0, 1.0, float3(0.45, 0.65, 0.25), 0.0, 0, 0.0, 0.0);
        kwPaint(c, kwArc(m, float2(0.0, 0.06), 0.10, -1.0), 0.014, ink);
        { float2 tq = m - float2(-0.05, -0.07); float d = length(tq / float2(1.0, 1.3)) - 0.05; if (d < 0.0 && tq.y < 0.04) c = float3(1.0, 0.50, 0.58); }
    } else {                 // 21: kissy - closed eyes, 3 lips, a heart floating
        kwBlush(c, f, 0.85, 1);
        kwPaint(c, kwArc(L, float2(0, 0.08), 0.15, -1.0), 0.03, ink); kwPaint(c, kwArc(R, float2(0, 0.08), 0.15, -1.0), 0.03, ink);
        kwPaint(c, min(kwArc(m - float2(0.0, 0.04), 0, 0.04, -1.0), kwArc(m - float2(0.0, -0.04), 0, 0.04, -1.0)) + (m.x < -0.01 ? 9.0 : 0.0), 0.016, float3(0.75, 0.15, 0.3));
        float hy = frac(t * 0.6); kwPaint(c, kwHeart((f - float2(0.35, -0.35 + hy * 0.9)) * 3.0), 0.05, lerp(float3(1.0, 0.3, 0.55), c, hy * hy));
    }
    return c;
}
float3 kawaiiFace(float3 c, float2 f, int face, int combat, float seed) {
    float3 ink = float3(0.09, 0.03, 0.07);
    float  t = c2.w;
    float2 L = float2(f.x + 0.43, f.y + 0.02) / 1.35, R = float2(f.x - 0.43, f.y + 0.02) / 1.35;   // big anime eyes
    float2 m = float2(f.x, f.y + 0.52) / 1.5;
    return combat > 0 ? kawaiiFaceCombat(c, f, combat, L, R, m, ink, t) : kawaiiFaceNormal(c, f, face, L, R, m, ink, t);
}
float3 cuteEyes(float3 o, float3 P) {
    int n = min(int(aInfo.x + 0.5), 24);
    [loop] for (int i = 0; i < n; ++i) {
        if (aDim[i].z < 0.5) continue;
        float code = aDim[i].z - 1.0;
        float fresh = code >= 9999.5 ? 1.0 : 0.0; code -= fresh * 10000.0;
        int   react = int(floor(code / 100.0 + 0.01)), face = int(fmod(code, 100.0) + 0.5) % 22;
        float realH = fmod(aDim[i].w, 1000.0);
        bool  player = aDim[i].w >= 999.0;
        // (in game: the head is not where the box says - a villager's / zombie's sticks up out of its box, a pig's
        //  is out in front of its body) - players and humanoid mobs: the head sits at the top; four-legged mobs: in
        //  front, at the top of the box
        bool  humanoid = player || (realH > 1.55 && realH < 2.3);
        float hs = humanoid ? 0.25 : clamp(realH * 0.28, 0.16, 0.28);
        float top = 0.1 + realH;
        // head yaw + pitch (packed by BF: yaw + 10 * (pitch deg + 90)); the head turns about the neck
        float pk = floor((aDim[i].y + 5.0) / 10.0);
        float yaw = aDim[i].y - pk * 10.0, pit = (pk - 90.0) * 0.01745329;
        float3 hf = float3(-sin(yaw), 0, cos(yaw)), side = float3(cos(yaw), 0, sin(yaw));
        float3 fwd = hf * cos(pit) - float3(0, sin(pit), 0);
        float3 upv = float3(0, cos(pit), 0) + hf * sin(pit);
        float3 hc0 = aPos[i].xyz + float3(0, top - (player ? 0.05 : humanoid ? 0.12 : hs), 0) + (humanoid ? 0.0 : max(aPos[i].w - 0.2, 0.2)) * hf;
        float3 neck = hc0 - float3(0, hs, 0);
        float3 hc = neck + upv * hs;
        float3 lp = P - hc;
        if (dot(lp, lp) > 0.6) continue;
        float z = dot(lp, fwd), x = dot(lp, side) / hs, y = dot(lp, upv) / hs;
        float zLo = humanoid ? 0.75 : 0.3, zHi = humanoid ? 1.45 : 2.2;   // (players: room for the hat layer and 3D-skin faces)
        if (z < hs * zLo || z > hs * zHi || abs(x) > 1.0 || abs(y) > 1.0) continue;   // only the front face
        if (fresh > 0.5) { float2 j = float2(sin(c2.w * 38.0), cos(c2.w * 29.0)) * 0.012; x += j.x; y += j.y; }   // a shake right after a hit   // a little shake
        // (quality pass, Fernando: "pixelated, low res") 4x rotated-grid supersampling of the face, edges softened by
        // the real pixel size: smooth up close and far away
        float fpx = length(P) * 2.0 * c1.w / c4.y / hs;           // one screen pixel, in face units
        gKwAA = fpx * 0.5;
        float3 accF = 0;
        [unroll] for (int ss = 0; ss < 4; ++ss) {
            float2 off = (ss == 0 ? float2(0.125, 0.375) : ss == 1 ? float2(-0.375, 0.125) : ss == 2 ? float2(0.375, -0.125) : float2(-0.125, -0.375)) * fpx;
            accF += kawaiiFace(o, float2(x, y) + off, face, react, float(i));
        }
        o = accF * 0.25;
    }
    return o;
}
// ---- [Purxiy] Cute World: a soft pastel world with drifting hearts and little sparkles. Original code.
float3 cuteWorld(float3 L, float3 P, float3 rd, float dist, bool sky, float t) {
    float soft = saturate(cu0.w);
    float lumC = dot(L, float3(0.2126, 0.7152, 0.0722));
    // Release audit 2026-12-29 (Fernando: "cheap, like nothing really changed"): the old grade mixed every colour 42%
    // toward its own grey plus a flat lift - a milky fog over the game, the opposite of cute. A candy grade keeps the
    // colours and makes them sweeter:
    //   * colours a little MORE saturated, not less; shadows fill with lilac instead of going grey; lights warm to pink-white
    //   * a soft-focus glow: bright parts of the picture bleed a little (six taps of the frame round the pixel)
    //   * candy air: distance melts into the blush colour, and the sky blushes toward the horizon
    float z = cu1.z;
    float3 g = max(lerp(lumC.xxx, L, 1.0 + 0.32 * z), 0.0);
    float3 lift = float3(0.085, 0.058, 0.120) * z;
    g = g + lift * (1.0 - saturate(g));                                   // shadows: lilac, never black
    g *= lerp(float3(1.0, 1.0, 1.0), float3(1.10, 1.00, 1.07), z);        // lights lean pink-white
    [branch] if (soft > 0.0) {
        float3 bl = 0; float rr = c4.y * 0.0075;
        float a0 = ign(float2(gPx)) * 1.0471976;
        [unroll] for (int b = 0; b < 6; ++b) {
            float a = a0 + float(b) * 1.0471976, rk = rr * (b % 2 == 0 ? 1.0 : 0.55);
            float3 sc = sceneAt(gPx + int2(cos(a) * rk, sin(a) * rk)); bl += sc * sc;
        }
        bl /= 6.0;
        g += bl * smoothstep(0.22, 0.85, lum3(bl)) * 0.30 * soft;          // the bleed of the bright parts
        g = lerp(g, bl * lerp(float3(1.0, 1.0, 1.0), float3(1.10, 1.00, 1.07), z) + lift, 0.10 * soft);   // and a breath of softness everywhere
    }
    float3 airC = lerp(cu0.rgb, float3(1.0, 0.90, 1.0), 0.5);
    if (sky) g = lerp(g, airC * (0.75 + 0.35 * lumC), 0.50 * z * exp(-max(rd.y, 0.0) * 3.2));
    else     g = lerp(g, airC * (0.50 + 0.55 * lumC), (1.0 - exp(-dist * 0.014)) * 0.42 * z);
    float3 o = lerp(L, g, z > 0.0 ? 1.0 : 0.0);
    [branch] if (!sky && cu1.w > 1.5) o = cuteEyes(o, P);
    // hearts drifting up in the air around you (a few per cell of a 3-block grid, depth-tested)
    float3 hl = 0;
    [unroll] for (int k = 1; k <= 4; ++k) {   // (2026-11-19: bigger, glossier, more of them - they were specks)
        float R = float(k) * 2.5;
        float tp = R;
        if (tp > dist) break;
        float3 q = rd * tp + c5.xyz;
        float3 cid = floor(q / 3.0);
        float h = cyHash(cid + float(k));
        if (h > cu1.x * 0.85) continue;
        float life = frac(t * 0.12 + h);                                  // 0..1 as it rises; it fades in and out (no pop at the top)
        float3 ctr = (cid + 0.5) * 3.0 + float3(0, life * 1.6 - 0.8, 0);   // drifts inside its own cell
        float3 d = rd * dot(ctr - c5.xyz, rd) - (ctr - c5.xyz);
        float dz = dot(ctr - c5.xyz, rd);
        if (dz < 0.3 || dz > dist) continue;
        float2 pl2 = float2(dot(d, normalize(cross(rd, float3(0, 1, 0)))), d.y) / (0.20 + 0.08 * h);
        pl2.y = pl2.y + 0.25;                                               // (was flipped: the hearts hung upside down)
        float hx = abs(pl2.x);
        float heart = pl2.y - sqrt(max(hx, 0.0)) * 0.55;                  // a classic heart curve
        float sd = length(float2(hx, heart)) - 0.75;
        float fill = 1.0 - smoothstep(-0.05, 0.08, sd);
        float halo = exp(-max(sd, 0.0) * 3.5) * (1.0 - fill) * 0.7;       // a soft glow around it
        float2 hp = pl2 - float2(-0.32, 0.62);
        float hi = exp(-dot(hp, hp) * 9.0) * fill + exp(-dot(hp - float2(0.12, -0.1), hp - float2(0.12, -0.1)) * 60.0) * fill * 1.5;   // candy gloss + a hard glint
        float edge = smoothstep(-0.32, 0.0, sd) * fill;                     // a deeper tone toward the outline
        float3 hc = lerp(cu0.rgb * (1.15 - 0.4 * edge), float3(1.0, 0.97, 0.99), saturate(0.4 * hi));
        float win = smoothstep(0.85, 0.55, length(d));                      // the glow ends well inside the cell: no box
        win *= smoothstep(0.0, 0.18, life) * smoothstep(1.0, 0.72, life);  // born and gone softly
        win *= smoothstep(1.35, 0.7, abs(dz - R));                         // as you move it fades instead of blinking out
        hl += (hc * fill * 1.0 + cu0.rgb * halo * 0.8) * win * (0.8 + 0.2 * sin(t * 2.0 + h * 20.0));
    }
    // sparkles on the ground / scenery near you
    if (!sky && cu1.y > 0.0 && dist < 24.0) {
        float3 wp = (c5.xyz + P) * 4.0;
        float3 ci = floor(wp);
        float hs = cyHash(ci);
        float tw = pow(saturate(sin(t * 3.0 + hs * 40.0)), 16.0);
        float3 fq = frac(wp) - 0.5;
        o += float3(1.0, 0.95, 1.0) * step(0.975 - 0.03 * cu1.y, hs) * tw * exp(-dot(fq, fq) * 22.0) * 2.2 * (1.0 - dist / 24.0);
    }
    return o + hl;
}

// ---- Mist along one pixel's ray: the light it adds (acc) and how much of what is behind it comes through (trans).
// (One function for the full pass and the one coarse draw below: the same mist either way.)
void mistTA(float3 rd, float dist, float camY, float t, float jit, float night, float3 LIT, float litK, float spare, bool spareIt, inout float3 acc, inout float trans) {
    float H = c10.x, clr = c10.y;
    float g = c3.y;
    float tMax = min(dist, 160.0);
    // the part of the ray inside the layer [g - 2, g + H * 1.4]
    float yTop = g + H * 1.4, yBot = g - 2.0;
    float tA = 0.0, tB = tMax;
    if (abs(rd.y) > 1e-4) {
        float t1 = (yTop - camY) / rd.y, t2 = (yBot - camY) / rd.y;
        tA = max(0.0, min(t1, t2)); tB = min(tMax, max(t1, t2));
    } else if (camY > yTop || camY < yBot) tB = -1.0;
    tA = max(tA, clr * 0.6);
    [branch] if (tB > tA) {
        int   N  = int(lerp(4.0, 9.0, saturate(c3.z) * saturate((tB - tA) / 40.0)));
        float st = (tB - tA) / float(N);
        float tt = tA + st * jit;
        float3 wind = float3(1.0, 0.0, 0.35) * (t * 0.35 * c10.z);
        float  mu   = dot(rd, LIT);
        float  phase = lerp(0.55, 1.0, night) + (1.0 - night) * (0.9 * pow(saturate(mu), 6.0) + 0.25 * pow(saturate(mu), 2.0));
        // beams: angular streaks around the sun's direction, slowly turning (cheap "light between the trees")
        float3 sx = normalize(cross(LIT, float3(0, 0, 1))), sy = cross(LIT, sx);
        float2 sp = float2(dot(rd, sx), dot(rd, sy));
        float  ang = atan2(sp.y, sp.x);
        float  beam = pow(0.5 + 0.5 * sin(ang * 23.0 + 1.7 * sin(ang * 7.0 + t * 0.05)), 3.0) * pow(0.5 + 0.5 * sin(ang * 11.0 - t * 0.04), 2.0);
        beam *= smoothstep(0.55, 0.95, mu) * (1.0 - night) * c10.w;
        float3 mc = c9.rgb * litK;
        [loop] for (int k = 0; k < N; ++k, tt += st) {
            float3 w  = rd * tt;                              // camera-relative sample
            float  y  = camY + w.y;
            float  hk = saturate(1.0 - (y - g) / H);          // thick at the ground, gone at H
            hk = hk * hk * smoothstep(yBot, g + 0.5, y);
            float3 wp = (c5.xyz + w) * float3(0.045, 0.11, 0.045) + wind * 0.045;
            float  bank = smoothstep(0.28, 0.78, fbm2(wp));     // banks and gaps
            float  dens = c9.w * 0.16 * hk * (0.25 + 0.75 * bank);
            dens *= smoothstep(clr * 0.6, clr * 1.4 + 0.5, tt);   // clear around you, soft edge
            float a = 1.0 - exp(-dens * st);
            float3 L = mc * phase + float3(1.0, 0.78, 0.52) * beam * 1.6;
            acc += trans * a * L;
            trans *= 1.0 - a;
            if (trans < 0.03) break;
        }
        float m = spareIt ? spare : 1.0;               // players and mobs show clearly through it
        acc *= m; trans = lerp(1.0, trans, m);
    }
}
// ---- Haze: what is behind it comes out as behind * hm + ha, per channel (closed form, no march).
void hazeMA(float3 rd, float dist, bool sky, float camY, float t, float night, float3 LIT, float litK, float spare, bool spareIt, out float3 hm, out float3 ha) {
    float H   = c7.w, clr = c8.x;
    float t0  = min(clr, dist);
    // (release audit 2026-12-29, Fernando: "like nothing really changed" - at the default strength a block 30 away
    //  took a quarter of the tint. The air is denser now, it carries more of its own colour, and the whole picture
    //  leans a little into the palette so the look is there even up close.)
    float od  = hazeDepth(camY + rd.y * t0, rd, max(dist - t0, 0.0), c3.y, H * 0.5) * (0.018 + 0.052 * c6.w);
    float fog = (1.0 - exp(-od)) * min(c6.w * 1.9, 1.0);
    fog = saturate(fog) * smoothstep(clr * 0.5, clr * 1.5 + 1.0, dist);
    // the colour drifts across the world between the palette's two colours
    float3 wp  = (c5.xyz + rd * min(dist, 80.0)) * 0.012 + float3(t * 0.010 * c8.y, 0.0, t * 0.006 * c8.y);
    float  mixk = smoothstep(0.25, 0.75, vnoise2(wp.xz + wp.y * 0.37));
    float3 hc  = lerp(c6.rgb, c7.rgb, mixk);
    hc *= lerp(1.0, 0.22, night);                                // dim at night
    float  mu  = dot(rd, LIT);
    hc += lerp(float3(1.0, 0.82, 0.62), float3(0.55, 0.62, 1.0), night) * pow(saturate(mu), 8.0) * c8.z * 0.6 * litK;   // glow toward the sun / moon
    if (sky) fog *= 0.85 * smoothstep(0.62, 0.0, rd.y);         // the sky: a wide band of colour up from the horizon
    float m = spareIt ? spare : 1.0;                     // players and mobs keep their colours
    fog *= m;
    float3 hn = hc / max(lum3(hc), 0.05);
    float3 lean = lerp(1.0, hn, 0.16 * min(c6.w * 2.0, 1.0) * m);                              // the whole picture leans into the palette
    // far things take the colour (behind * hc * 1.35), and the air itself holds it: half of each, by the fog
    hm = lean * ((1.0 - fog) + fog * hc * 0.675);
    ha = fog * hc * lerp(0.62, 0.07, night) * 0.5;
}

#if ATMOS_DEPTH
struct AtmosOut { float4 c : SV_Target; float dep : SV_Depth; };
AtmosOut PSWorldFxAtmos(VSOut i) {
#else
float4 PSWorldFxAtmos(VSOut i) : SV_Target {
#endif
    float2 pxScreen = i.pos.xy;
    float2 px   = cyTv(pxScreen);                           // (Cyberspace's start-up squeezes the picture like a tube)
    uint   fl   = uint(c3.x);
    float  d    = rawDepth(int2(px));
    bool   sky  = isSky(d);
    float2 ndc  = float2(px.x / c4.x * 2.0 - 1.0, 1.0 - px.y / c4.y * 2.0);
    float3 ray  = c0.xyz + c1.xyz * (ndc.x * c0.w) + c2.xyz * (ndc.y * c1.w);
    float  zc   = sky ? 0.0 : viewZ(d);
    float  dist = sky ? 600.0 : length(ray) * zc;           // sky: the haze out to the horizon
    float3 rd   = ray / length(ray);
    float3 q    = rd * dist;                                // camera-relative point
    float  camY = c5.y;
    float  t    = c2.w;
    float  jit  = ign(px + c3.w * 5.588238);
    // the sun from the game's time of day (c5.w: 0 noon, 0.25 sunset, 0.5 midnight, 0.75 sunrise); the moon opposite
    float3 SUN  = normalize(float3(-sin(c5.w * 6.2831853), cos(c5.w * 6.2831853), 0.12));
    float  night = smoothstep(-0.05, -0.25, SUN.y);
    float3 LIT  = SUN.y > -0.1 ? SUN : -SUN;                // the moon is opposite the sun
    float  litK = SUN.y > -0.1 ? 1.0 : 0.35;

    float3 col = sceneAt(int2(px)); col *= col;             // ~linear (gamma 2)
    // (Fernando 2026-11-19: "make the blocks look a little higher or lower, like an actual ripple shockwave".) The
    // landing wave lifts each ground block it passes - one height per block, up as the front arrives, a dip behind it,
    // then settling - drawn by moving that block's picture up / down on screen by the projected height.
    [branch] if (!sky && fx5.z > 0.0 && fx6.w > 0.5) {
        float hgt = 0.0;
        int nE = min(int(fx6.w), 16);
        [loop] for (int e = 0; e < nE; ++e) {
            if (int(evK[e].x + 0.5) != 4) continue;
            float u = evP[e].w / 0.75;
            if (u >= 1.0) continue;
            float3 dv = q - evP[e].xyz;
            if (abs(dv.y) > 1.2) continue;
            float2 bc = floor(c5.xz + q.xz + float2(0.0, 0.0)) + 0.5 - (c5.xz + evP[e].xz);
            float rb = length(bc), s = saturate(evK[e].y / 1.2);
            float R1 = fx5.z * (4.0 + 4.0 * s) * (1.0 - pow(1.0 - u, 1.6));
            float bump = exp(-pow((rb - R1) / 0.75, 2.0)) - 0.45 * exp(-pow((rb - R1 + 1.4) / 0.8, 2.0));
            hgt += bump * 0.30 * fx5.z * (0.6 + 0.6 * s) * pow(1.0 - u, 1.2) * step(rb, R1 + 1.5);
        }
        if (abs(hgt) > 1e-3) {
            float dyPx = hgt / max(zc * c1.w, 1e-3) * c4.y * 0.5 * dot(float3(0, 1, 0), c2.xyz);   // projected height, in pixels
            int2   sp = int2(px) + int2(0, int(round(dyPx)));
            float3 cs = sceneAt(sp); cs *= cs;
            col = cs * (1.0 + hgt * 1.6);                                    // raised catches the light, sunk falls in shade
            if (!isSky(rawDepth(sp))) q = posAt(sp);                          // the wave's outlines ride with the block

        }
    }
    [branch] if (bk0.w > 0.0) col = bokeh(int2(px), zc, sky);
    float3 acc = 0; float trans = 1.0;
    float  spare = 1.0;                                     // one actor test shared by the haze / mist and Chroma
    [branch] if (!sky && ((fl & 24u) != 0u || (ch0.w > -0.5 && ch1.z > 0.5))) spare = stillWorld(q);
    float spareC = ch1.z > 0.5 ? spare : 1.0;
    float3 outL = 0; bool drew = false;

    // ---- mist first (it is nearer the ground, in front of the haze behind it)
    [branch] if ((fl & 4u) != 0u && c9.w > 0.0) mistTA(rd, dist, camY, t, jit, night, LIT, litK, spare, (fl & 16u) != 0u, acc, trans);
    float3 ambL = 0;
    bool const softSplit = (fl & 32u) != 0u;   // the drifting lights and the falling weather have their own draw (PSWorldFxAtmosSoft)
    [branch] if (amb0.w > 0.0 && !softSplit) ambL = ambience(rd, sky ? 1e4 : dist, night, t, px);
    float3 nq  = cross(ddx(q), ddy(q));                       // the surface's facing, from the depth around this pixel
    float  upN = abs(nq.y) / max(length(nq), 1e-9);
    gPx = int2(px);
    [branch] if (fx6.w > 0.5) ambL += worldEvents(q, sky, t, upN, rd);
    // (rippleEdge outline retired in round 5: the body glows as glass instead)
    [branch] if (inkInfo.x > 0.5 && !sky) ambL += inkPuddles(q, upN, t);
    [branch] if (cs0.w > 0.0 || au0.w > 0.0 || ha0.w > 0.0) ambL += cosmetics(q, rd, sky ? 1e4 : dist, sky, t);
    float4 overC = 0;                                        // [Purxiy] wings / cape cloth over the world
    float capeT = 1e9;
    [branch] if (wg0.w > 0.0 || cp0.w > 0.0) ambL += wingsCape(rd, sky ? 1e4 : dist, t, overC, capeT);
    [branch] if (bo0.w > 0.0) ambL += blockOutline(rd, q, sky ? 1e4 : dist, sky);
    // ---- haze: everything the mist let through takes on the haze colour with distance (closed form)
    [branch] if ((fl & 2u) != 0u && c6.w > 0.0) {
        float3 hm, ha;
        hazeMA(rd, dist, sky, camY, t, night, LIT, litK, spare, (fl & 8u) != 0u, hm, ha);
        outL = (col * trans + acc) * hm + ha;
        drew = true;
    }
    // audit: Radiance alone only writes its outlines (it cost 0.85 ms at 4K writing every pixel with nobody near)
    // (with the particles in their own draw, weather only touches every pixel for its wet / lava ground and a lightning flash)
    bool const wxStorm = wx1.w > 0.5 && wx0.x > 2.5;
    bool const wxPost = wx1.w > 0.5 && (!softSplit || wxStorm || wx1.y > 0.0 || wxL.x > 0.0 || (wxL.w >= 0.0 && wxL.w <= 0.42));
    bool const post = ch0.w > -0.5 || wxPost || bk0.w > 0.0 || cy0.w > 0.0 || cu1.w > 0.5;
    float3 radL = 0;
    [branch] if (rad1.w > 0.5 && aInfo.x > 0.5) radL = radiance(int2(px), q, zc);   // (the sky too: the aura spills over it)   // outlines on players / mobs / items
    if (!drew && trans > 0.998 && dot(ambL, 1.0) < 0.002 && !post && dot(radL, 1.0) < 0.002 && overC.a < 0.002) discard;
    if (!drew) outL = col * trans + acc;
    outL = lerp(outL, overC.rgb, saturate(overC.a));
    [branch] if (ch0.w > -0.5) outL = chroma(outL, q, sky, spareC);       // the grey world, colour where you have walked
    outL += radL;
    [branch] if (cy0.w > 0.0 && abs(cy1.w) - 1.0 >= CY_ON) {
        float cyAge = abs(cy1.w) - 1.0;
        outL = cyberspace(outL, int2(px), q, rd, sky ? 1e4 : dist, sky, t);
        if (cyAge > 2.5) outL += cyPackets(rd, sky ? 1e4 : dist, t) * smoothstep(2.5, 6.0, cyAge);
    }
    [branch] if (cu1.w > 0.5) outL = cuteWorld(outL, q, rd, sky ? 1e4 : dist, sky, t);
    [branch] if (wx1.w > 0.5 && (wx0.x < 0.5 || wxStorm)) {             // rain / thunderstorm: wet ground, lightning
        [branch] if (!sky && wx1.y > 0.0) outL = wetGround(outL, int2(px), q, rd, dist, t, night);
        if (wxStorm) outL = stormGrade(outL, sky, sky ? 1e4 : dist, rd, night);
        else outL = lightning(outL, rd, sky);
    }
    [branch] if (wx1.w > 0.5 && wx0.x > 1.5 && wx0.x < 2.5 && wx1.y > 0.0) {
        if (!sky) outL = lavaGround(outL, int2(px), q, rd, dist, t);
        else outL = outL * float3(0.92, 0.88, 0.9) + float3(0.12, 0.025, 0.005) * exp(-max(rd.y, 0.0) * 12.0) * wx1.y;   // the sky glows red low down
    }
    [branch] if (wx1.w > 0.5 && !softSplit) {
        gPxF = px;
        float4 wv; float3 wl = weather(rd, sky ? 1e4 : dist, t, night, wv);
        float3 g = sqrt(max(outL, 0.0)) * (1.0 - wv.a) + wv.rgb;   // the veil is laid over the picture as it is shown (gamma 2)
        outL = g * g + wl;
    }
    [branch] if (wxStorm) outL = stormImpact(outL, sky, sky ? 1e4 : dist, rd);
    float3 o = sqrt(max(outL + ambL, 0.0)) + (ign(px.yx + 13.7) - 0.5) / 255.0;
    [branch] if (cy0.w > 0.0 && abs(cy1.w) - 1.0 < 1.5 && (uint(c3.x) & 256u) == 0u) o = cyTvOut(o, pxScreen);
#if ATMOS_DEPTH
    AtmosOut r;
    r.c = float4(o, 1.0);
    // the depth stays the scene's, except where the cape's cloth is in front: there it is the cloth's (viewZ inverted)
    r.dep = capeT < 1e8 ? saturate(1.0 - 0.025 * length(ray) / max(capeT, 0.05)) : d;
    return r;
#else
    return float4(o, 1.0);
#endif
}

// ---- The thunderstorm (and rain on wet ground) in ONE coarse draw, without a copy of the frame (performance, 2026-12-30).
// The storm's light used to be part of the full pass: copy the 4K frame, read it, rewrite every pixel, then the rain in
// a second draw (4K: 163 -> 124 FPS at Fernando's settings). Between lightning strikes that light is, per pixel, a
// darkening and tinting of what is there plus some grey of its own (the murk in the distance, the deck over the sky,
// the gloss of wet ground), and the rain is a veil over that:
//     out = frame * [m * (1 - veil.a)] + [a * (1 - veil.a) + veil.rgb]
// The blend does this by itself (dual-source: out = add + frame * mul), so the frame is never copied and the draw is
// shaded once per 2x2 pixels at 4K, as the rain always was - the frame's own detail stays pin sharp, because it is
// only multiplied.
//  * The grade also pulls colours toward grey by their luminance (the steel-blue storm world: sand turns grey, not
//    khaki). The blend cannot see the pixel, so the draw reads a half-size picture of this frame (PSWorldFxLow, drawn
//    just before) for the colour AROUND the pixel: m and a are the exact grade's line, per channel, through a darker
//    and a brighter shade of that colour (the frame is gamma 2, the grade works in linear light). A pixel of the
//    colour around it lands exactly where the full pass puts it; a darker or brighter shade of it too (no glow leaks
//    from a bright floor onto a dark block: black stays black); only a speck of another hue keeps a little of its own.
//  * So that coarse shading never smears the sky's deck over a tree's edge, the draw comes in two halves split by the
//    depth TEST (per pixel): the sky's pixels (c8.w = 2) and the world's (c8.w = 3); a world block of 2x2 pixels
//    takes its nearest depth.
//  * A lightning strike (flash, bolt, impact frame: brighter than the frame, monochrome) is drawn by the full pass for
//    its second and a half.
float3 wxLookAt(float3 c, bool sky, float3 fm, float3 fa, float3 wm, float3 wa, float dist, float3 rd, float night) {   // c: stored (gamma 2)
    float3 L = (c * c * fm + fa) * wm + wa;               // mist / haze first, then the wet ground: the full pass's order
    if (wx1.w > 0.5 && wx0.x > 2.5) L = stormGrade(L, sky, dist, rd, night);
    return sqrt(max(L, 0.0));
}
struct WxFreeOut { float4 add : SV_Target0; float4 mul : SV_Target1; };
WxFreeOut PSWorldFxWxOne(VSOut i) {
    float2 px   = i.pos.xy;
    bool   halfSky = c8.w > 1.5 && c8.w < 2.5;
    float  d    = 1.0;
    if (!halfSky) {
        d = rawDepth(int2(px));
        float cw = abs(ddx(px.x)), chh = abs(ddy(px.y));
        if (cw > 1.5 || chh > 1.5) {
            int2 b = int2(px) - int2(cw > 1.5 ? 1 : 0, chh > 1.5 ? 1 : 0);
            d = min(min(rawDepth(b), rawDepth(b + int2(1, 0))), min(rawDepth(b + int2(0, 1)), rawDepth(b + int2(1, 1))));
        }
    }
    bool   sky  = halfSky || isSky(d);
    float2 ndc  = float2(px.x / c4.x * 2.0 - 1.0, 1.0 - px.y / c4.y * 2.0);
    float3 ray  = c0.xyz + c1.xyz * (ndc.x * c0.w) + c2.xyz * (ndc.y * c1.w);
    float  dist = sky ? 1e4 : length(ray) * viewZ(d);
    float3 rd   = ray / length(ray);
    float3 q    = rd * (sky ? 600.0 : dist);
    float3 SUN  = normalize(float3(-sin(c5.w * 6.2831853), cos(c5.w * 6.2831853), 0.12));
    float  night = smoothstep(-0.05, -0.25, SUN.y);
    gPx = int2(px); gPxF = px;
    float3 wm = 1.0, wa = 0.0;
    [branch] if (!sky && wx1.w > 0.5 && wx1.y > 0.0) wetLite(int2(px), q, rd, dist, c2.w, night, (uint(c3.x) & 128u) != 0u, wm, wa);
    // [Mist / Haze in the same draw, 2026-12-30] both are, per pixel, "what is there times something, plus some light of
    // the air's own" - the same shape as the storm's light, so they ride in this draw too: no frame copy and one shader
    // run per 2x2 pixels at 4K (Mist alone: 165 -> 122 FPS through the full pass at Fernando's settings).
    uint   fl = uint(c3.x);
    float3 fm = 1.0, fa = 0.0;
    [branch] if (((fl & 4u) != 0u && c9.w > 0.0) || ((fl & 2u) != 0u && c6.w > 0.0)) {
        float  fd   = sky ? 600.0 : dist;                 // (the full pass's reach for the sky)
        float3 LIT  = SUN.y > -0.1 ? SUN : -SUN;
        float  litK = SUN.y > -0.1 ? 1.0 : 0.35;
        float  spare = 1.0;
        [branch] if (!sky && (fl & 24u) != 0u) spare = stillWorld(q);
        float  trans = 1.0;
        [branch] if ((fl & 4u) != 0u && c9.w > 0.0) mistTA(rd, fd, c5.y, c2.w, ign(px + c3.w * 5.588238), night, LIT, litK, spare, (fl & 16u) != 0u, fa, trans);
        fm = trans;
        [branch] if ((fl & 2u) != 0u && c6.w > 0.0) {
            float3 hm, ha;
            hazeMA(rd, fd, sky, c5.y, c2.w, night, LIT, litK, spare, (fl & 8u) != 0u, hm, ha);
            fm *= hm; fa = fa * hm + ha;
        }
    }
    bool const fog = any(abs(fm - 1.0) > 0.002) || dot(fa, 1.0) > 0.0005;
    float3 m = 1.0, a = 0.0;
    bool const look = (wx1.w > 0.5 && wx0.x > 2.5) || wm.x < 0.999 || dot(wa, 1.0) > 0.0005 || fog;
    [branch] if (look) {
        float2 uv = clamp(px / c4.xy, 2.5 / c4.xy, 1.0 - 2.5 / c4.xy);
        float3 cB = gLow.SampleLevel(gLin, uv, 0.0).rgb;                    // the frame around this pixel (stored values)
        cB = max(cB, 0.02);
        float3 c1 = cB * 0.70, c2 = min(cB * 1.30, 1.0);
        float3 g1 = wxLookAt(c1, sky, fm, fa, wm, wa, dist, rd, night);
        float3 g2 = wxLookAt(c2, sky, fm, fa, wm, wa, dist, rd, night);
        m = (g2 - g1) / max(c2 - c1, 1e-3);
        a = g1 - m * c1;
        float3 mo = g2 / max(c2, 1e-3);            // where the line would start below black: through black and the upper point
        m = lerp(m, mo, step(a, 0.0)); a = max(a, 0.0);
        // (the blend's factor stops at 1: where the haze's lean into its palette asks for more, the rest goes into the
        //  light added, so a pixel of the colour around it still lands exactly where the full pass puts it)
        float3 ms = saturate(m); a += (m - ms) * cB; m = ms;
    }
    float4 veil = 0;
    [branch] if (wx1.w > 0.5) weather(rd, dist, c2.w, night, veil);
    if (!look && veil.a < 0.002) discard;
    WxFreeOut o;
    o.add = float4(max(a * (1.0 - veil.a) + veil.rgb + (ign(px.yx + 13.7) - 0.5) / 255.0, 0.0), 0.0);
    o.mul = float4(m * (1.0 - veil.a), 1.0);
    return o;
}
// the half-size picture of the frame for the draw above: t6 = the game's colour target, each output pixel the average
// of its 2x2 pixels (one bilinear tap between them)
float4 PSWorldFxLow(VSOut i) : SV_Target {
    float2 uv = min(i.pos.xy * 2.0 / c4.xy, 1.0 - 0.5 / c4.xy);
    return float4(gLow.SampleLevel(gLin, uv, 0.0).rgb, 1.0);
}

// ---- the soft overlay: Ambience's drifting lights and Weather's falling rain / snow / embers, on their own.
// (Release audit 2026-12-29: at 4K the one full-rate pass cost 2.4 ms with Ambience and 3 ms with Weather - 165 FPS
//  down to 118 / 110 - because every pixel walked the particle grid AND rewrote the whole frame.) These are light
// added in the air: nothing here reshapes the picture under it. So they are drawn as a blended overlay that only
// touches pixels a particle reaches, and the draw may shade one sample per 2x2 pixels (variable rate shading): soft
// glows lose nothing to it and the world under them stays pin sharp, because the world is not redrawn - only the
// light is laid over it.
// The frame is stored in gamma 2 (c), the light adds in linear (c*c + A): the overlay writes the exact difference
// sqrt(c*c + A) - c for the pixel it reads, and the blend adds it. Rain and snow cover the frame instead: they come
// as a veil (premultiplied), so the blend is frame * (1 - a) + what the shader returns.
float4 PSWorldFxAtmosSoft(VSOut i) : SV_Target {
    float2 px   = i.pos.xy;
    float  d    = rawDepth(int2(px));
    bool   sky  = isSky(d);
    float2 ndc  = float2(px.x / c4.x * 2.0 - 1.0, 1.0 - px.y / c4.y * 2.0);
    float3 ray  = c0.xyz + c1.xyz * (ndc.x * c0.w) + c2.xyz * (ndc.y * c1.w);
    float  dist = sky ? 1e4 : length(ray) * viewZ(d);
    float3 rd   = ray / length(ray);
    float  t    = c2.w;
    float3 SUN  = normalize(float3(-sin(c5.w * 6.2831853), cos(c5.w * 6.2831853), 0.12));
    float  night = smoothstep(-0.05, -0.25, SUN.y);
    float3 A = 0; float4 veil = 0;
    gPxF = px;
    [branch] if (amb0.w > 0.0) A += ambience(rd, dist, night, t, px);
    [branch] if (wx1.w > 0.5)  A += weather(rd, dist, t, night, veil);
    if (dot(A, 1.0) <= 0.0 && veil.a < 0.002) discard;
    // (release audit: "faint blue on the negative impact beat" - the impact frame is pure black and white, and the rain
    //  laid over it afterwards brought its steel blue back. During the impact frame the rain is grey too.)
    if (wx0.x > 2.5 && wxL.w >= 0.0 && wxL.w < 0.15 && wxL.z >= 0.6 && wx1.z >= 0.6) veil.rgb = lum3(veil.rgb).xxx;
    float3 c  = sceneAt(int2(px));
    float3 v  = c * (1.0 - veil.a) + veil.rgb;                 // the frame under the veil (rain / snow cover it)
    float3 dl = sqrt(v * v + A) - c * (1.0 - veil.a);           // what the blend adds to frame * (1 - a)
    if (veil.a < 0.002 && max(dl.r, max(dl.g, dl.b)) < 0.4 / 255.0) discard;   // under half a step of the 8-bit frame: nothing to add
    return float4(dl + (ign(px.yx + 13.7) - 0.5) / 255.0, veil.a);
}
