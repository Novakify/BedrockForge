// Cloud Sea terrain (RenderChunk): vanilla texture / tint / dither maths, Cloud Sea light.
// PASS_ALPHATEST / PASS_TRANSPARENT come from ShaderForge per pass.
// @uniform ViewPositionAndTime vec4
Texture2D    s_LightMapTextureTexture : register(t0);
SamplerState s_LightMapTextureSampler : register(s0);
Texture2D    s_MatTextureTexture      : register(t1);
SamplerState s_MatTextureSampler      : register(s1);
#if defined(FLAG_SEASONS_ON) && !defined(PASS_TRANSPARENT)
Texture2D    s_SeasonsTextureTexture  : register(t2);
SamplerState s_SeasonsTextureSampler  : register(s2);
#define CS_TINT(c) ((c).a * (((s_SeasonsTextureTexture.Sample(s_SeasonsTextureSampler, (c).xy).rgb * 2.0 - 1.0) * (c).b) + 1.0))
#define CS_SEASONS 1
#else
#define CS_TINT(c) ((c).rgb)
#define CS_SEASONS 0
#endif
#if (defined(PASS_ALPHATEST) || defined(PASS_TRANSPARENT)) && defined(FLAG_DITHERING_ON)
cbuffer FragmentUniforms : register(b1) {
    float4x4 u_view; float4 DitherParams2[3]; float4 DitherParams; float4 FogColor; float4 ViewPositionAndTime;
};
#else
cbuffer FragmentUniforms : register(b1) { float4 FogColor; float4 ViewPositionAndTime; };
#endif

// ---- living blocks ----------------------------------------------------------------------------------------------
// Obsidian is a window into the void: three layers of pixel stars deep inside the block slide with parallax as you
// move and twinkle; a faint violet nebula drifts behind them. The texture's bright streaks stay on top (the polished
// surface), the stars live in its dark body. Pixel-sized like the texture, so it reads as part of the art.
float3 csVoid(float2 f, float3 vt, float t) {   // f: 0..1 across the face, vt: the eye in face space (z out of the face)
    float3 acc = float3(0, 0, 0);
    float  inv = 1.0 / max(vt.z, 0.22);
    [unroll] for (int L = 0; L < 3; L++) {
        float  depth = 0.30 + 0.45 * float(L);
        float2 q  = f - vt.xy * inv * depth + float2(0.37, 0.71) * float(L);
        float2 cell = floor(q * 32.0);                                 // one texel of the 32x pack
        float  h  = csHash(cell + 17.0 * float(L));
        float  on = step(0.9935 - 0.002 * float(L), h);                 // a few, not glitter
        float  tw = 0.55 + 0.45 * sin(t * (0.9 + 2.3 * frac(h * 91.7)) + h * 60.0);
        float3 sc = lerp(float3(0.62, 0.45, 1.00), float3(1.00, 0.92, 0.95), frac(h * 13.1));
        acc += sc * on * tw * (1.0 - 0.30 * float(L)) * 1.1;
    }
    float2 qn = f - vt.xy * inv * 1.6;
    float  neb = csVN(qn * 3.0 + t * float2(0.015, 0.006)) * 0.6 + csVN(qn * 7.0 - t * 0.01) * 0.4;
    acc += float3(0.16, 0.04, 0.28) * smoothstep(0.50, 0.90, neb) * 0.35;
    return acc;
}

// value noise that repeats every `per` cells (so a field over chunk-local coordinates is seamless across chunks)
float csPVN(float2 p, float per) {
    float2 i0 = floor(p), f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float2 a = fmod(i0 + per * 64.0, per), b = fmod(i0 + 1.0 + per * 64.0, per);
    return lerp(lerp(csHash(a), csHash(float2(b.x, a.y)), f.x), lerp(csHash(float2(a.x, b.y)), csHash(b), f.x), f.y);
}
// water height: three octaves drifting with the wind; 16 blocks = 8, 20 and 40 cells (whole numbers: seamless)
float csRipple(float2 uv, float t) {
    return csPVN(uv * 0.5 + float2(t * 0.30, t * 0.18), 8.0) * 0.55
         + csPVN(uv * 1.25 - float2(t * 0.42, -t * 0.27), 20.0) * 0.30
         + csPVN(uv * 2.5 + float2(t * 0.65, t * 0.50), 40.0) * 0.15;
}

float4 main(PSIn i) : SV_Target {
    csBegin(csLuma(s_LightMapTextureTexture.SampleLevel(s_LightMapTextureSampler, float2(0.0, 1.0), 0.0).rgb), ViewPositionAndTime);
    float4 d = s_MatTextureTexture.Sample(s_MatTextureSampler, i.texcoord0);
#if defined(PASS_ALPHATEST)
    // cut-outs carrying a material id (leaves, plants, flowers, lamps: alpha 255 - 4 * id on their solid texels) keep
    // the same coverage as vanilla: the test is against half of that texel's own solid alpha
    float aId;
    {
        uint aw0, ah0;
        s_MatTextureTexture.GetDimensions(aw0, ah0);
        float a0 = s_MatTextureTexture.Load(int3(int2(floor(i.texcoord0 * float2(aw0, ah0))), 0)).a;
        aId = a0 > 0.5 ? a0 : 0.62;
    }
    bool kill = d.a < 0.5 * aId;
#if defined(FLAG_DITHERING_ON)
    if (i.texcoord2.x > 0.5)
        kill = kill || bfDitherKill(i.color3.xyz, ViewPositionAndTime.xyz, u_view[2].xyz, i.color1, DitherParams2[2], DitherParams);
#endif
    if (kill) discard;
    float3 tint = CS_TINT(i.color0);
    float3 c = d.rgb * tint;
    float  a = d.a;
#else
    float3 tint = CS_TINT(i.color0);
    float3 c = d.rgb * tint;
#if defined(PASS_TRANSPARENT)
    float  a = d.a * i.color0.a;
#else
    float  a = i.color0.a;
#endif
    if (!CS_SEASONS && i.texcoord2.y > 0.5) { c = lerp(d.rgb, c, d.a) * i.color0.a; a = 1.0; }
#if defined(PASS_TRANSPARENT) && defined(FLAG_DITHERING_ON)
    if (i.texcoord2.x > 0.5 && bfDitherKill(i.color3.xyz, ViewPositionAndTime.xyz, u_view[2].xyz, i.color1, DitherParams2[2], DitherParams)) a = 0.0;
#endif
#endif
    float3 wp  = i.texcoord3;                    // camera-relative: good for light and distance, NOT for patterns
    float3 cl  = i.color2.xyz;                   // chunk-local block position (0..16): patterns live here so they stay put
    float2 cUV = float2(cl.x, cl.z + 16.0 * cl.y);
    float3 cam = ViewPositionAndTime.xyz;
    float3 V   = normalize(cam - wp);
#if defined(PASS_TRANSPARENT)
    // ---- portals (the nether-portal texture: Hive's lobby portals): a window into somewhere else. Behind the face a
    //      tunnel of light falls away at real depth - sparks and ribbons on layers 0.4 .. 10 blocks deep that slide
    //      apart as you move (parallax: it reads as a hole, not a sticker) and stream toward the far end, where the
    //      atmosphere's own sky moves. A breath of the vanilla swirl stays on the glassy surface so it is still a portal.
    [branch] if (d.a > 0.55 && d.a < 0.97 && d.b > 0.42 && d.b > d.g * 1.7 && d.r > d.g * 1.25) {
        float3 pn = csNormal(wp, V, true);
        float3 r  = -V;
        float  cosI = max(dot(r, -pn), 0.10);
        float3 ta = normalize(abs(pn.y) > 0.5 ? cross(pn, float3(1, 0, 0)) : cross(pn, float3(0, 1, 0)));
        float3 tb = cross(pn, ta);
        float  T  = CS_TIME;
#if defined(CS_NOVAK)
        float3 cA = float3(0.10, 0.85, 1.00), cB = float3(1.00, 0.18, 0.80), cDeep = float3(0.05, 0.02, 0.14);
#else
        float3 cA = float3(1.00, 0.78, 0.42), cB = float3(1.00, 0.42, 0.62), cDeep = float3(0.16, 0.08, 0.20);
#endif
        // the far end: the sky, bent toward the face's axis (a lens), dimmed so the tunnel reads in front of it
        float3 col = csSkyMoving(normalize(lerp(r, -pn, 0.45))) * 0.30 + cDeep * 0.7;   // (seen on Hive: more sky read as a washed lavender - deeper now)
        float  flow = frac(T * 0.12);
        [loop] for (int k = 3; k >= 0; k--) {                 // far to near: nearer layers draw over farther ones
            float  lk = float(k) + 1.0 - flow;                 // each layer drifts toward you, then is reborn far away
            float  D  = 0.35 * pow(2.4, lk);
            float  wk = sin(3.14159 * saturate(lk / 4.0));     // fade in far, out near
            float3 q  = wp + r * (D / cosI);
            float2 uv = float2(dot(q, ta), dot(q, tb));
            float  li = floor(float(k) - flow + 8.0);          // the layer's identity (keeps its pattern as it moves)
            // ribbons: warped bands of light
            float  wv = csVN(uv * 0.45 + float2(T * 0.06, -T * 0.09) + li * 3.7);
            float  bnd = exp(-pow((frac(wv * 2.5 + uv.y * 0.08 + T * 0.04) - 0.5) * 6.0, 2.0));
            float3 rc = lerp(cA, cB, csVN(uv * 0.2 + li));
            col += rc * bnd * 0.27 * wk;
            // sparks
            float2 g  = uv * 2.2;
            float2 ce = floor(g);
            float  h  = csHash(ce + li * 17.0);
            float2 o  = float2(csHash(ce + 3.1 + li), csHash(ce + 7.7 + li)) - 0.5;
            float  dd = length(frac(g) - 0.5 - o * 0.7);
            float  rad = max(0.045, 1.2 * length(fwidth(g)));
            float  tw = 0.55 + 0.45 * sin(T * (1.7 + h * 3.0) + h * 40.0);
            col += lerp(cA, cB, frac(h * 5.3)) * exp(-dd * dd / (rad * rad)) * step(0.55, h) * tw * 2.3 * wk;
        }
        // the surface: thin glass with a trace of the vanilla swirl, and the sky's sheen at grazing angles
        float  Fp = 0.04 + 0.96 * pow(1.0 - saturate(dot(pn, V)), 5.0);
        col = lerp(col, csReflect(reflect(-V, pn)), Fp * 0.6);
        col += csLin(d.rgb) * cB * 0.10;
        col = csHaze(col, wp, cam, 0.0);
        return float4(csEnc(col), 0.94);
    }
#endif
#if defined(PASS_OPAQUE)
    float3 n   = csNormal(wp, V, true);
#else
    float3 n   = csNormal(wp, V, false);
#endif
    float2 lm  = i.texcoord1;                      // x = block light, y = sky light
    // ---- which material is this? (World FX Materials pack: alpha = 255 - 4 * id, read exactly from mip 0)
    uint aw, ah;
    s_MatTextureTexture.GetDimensions(aw, ah);
    float2 tx   = i.texcoord0 * float2(aw, ah);
    int2   ti   = int2(floor(tx));
    // the tile's real size: 1 / the world size of one texel (16 or 32). (Seen in game: the atlas here holds 16x tiles;
    // taking every tile as 32 put half the joints mid-"tile", so relief read across into the NEXT block's texture and
    // one side of those joints fell into a dark strip. Cloud Sea too since Nov 15: there the next tile's colour bled
    // into the joints as broken dashes on flat floors.)
    float3 dpT = ddx(i.texcoord3), dqT = ddy(i.texcoord3);
    float2 dtT = ddx(tx), duT = ddy(tx);
    float  dtD = dtT.x * duT.y - dtT.y * duT.x;
    float3 TT  = (dpT * duT.y - dqT * dtT.y) * (dtD != 0.0 ? 1.0 / dtD : 0.0);
    int    TS  = 1.0 / max(length(TT), 1e-4) > 24.0 ? 32 : 16;
    int2   tile = (ti / TS) * TS;                  // the pack's tiles (Faithful 32x, flipbook frames too)
    float4 t0   = s_MatTextureTexture.Load(int3(ti, 0));
#if defined(PASS_TRANSPARENT)
    int    mid  = 0;
#else
    int    mid  = int(round((1.0 - t0.a) * 255.0 / 4.0));
    if (mid > MAT_LAST) mid = 0;
#endif
    CsMat  m    = csMat(mid);
#if defined(PASS_OPAQUE)
    // the block's colour from its OWN tile: at grazing angles the game's filtered lookup takes a coarse mip whose texels
    // straddle the tile's edge, and the neighbouring atlas tile bled into every joint (Cloud Sea, Nov 15: faint broken
    // dashes along the joints of flat floors). The mip is capped at 2 and the lookup kept that far inside the tile.
    [branch] if (!(i.texcoord2.y > 0.5)) {
        float lodT = clamp(s_MatTextureTexture.CalculateLevelOfDetail(s_MatTextureSampler, i.texcoord0), 0.0, 2.0);
        float padT = 0.5 * exp2(lodT);
        float2 uvT = clamp(tx, float2(tile) + padT, float2(tile + TS) - padT) / float2(aw, ah);
        c = s_MatTextureTexture.SampleLevel(s_MatTextureSampler, uvT, lodT).rgb * tint;
    }
#endif
#if defined(CS_NOVAK)
    // Novak Glass: the sun stands higher (26 degrees, not 6.5), so the relief read from the texture's light/dark pattern
    // lights up on floors - a pack's darker border row turned into a dark strip beside every joint. Blocks sealed in
    // glass are smoother anyway: a third of the relief.
    m.bump *= 0.35;
#endif
#if !defined(PASS_TRANSPARENT)
    // carved blocks: real depth. A short march into the face (the texel's darkness = how deep it is cut), pixel-art
    // exact (whole texels, no smear), up to ~2.5 texels of shift; the cut walls fall into shade. Near blocks only.
    float pxShade = 1.0;
    [branch] if (mid == MAT_CARVED) {
        float tppP = max(fwidth(tx.x), fwidth(tx.y));
        float near = 1.0 - smoothstep(0.35, 0.8, tppP);
        if (near > 0.0) {
            float3 nP = csNormal(i.texcoord3, normalize(ViewPositionAndTime.xyz - i.texcoord3), true);
            float3 dpx = ddx(i.texcoord3), dpy = ddy(i.texcoord3);
            float2 dtx = ddx(tx), dty = ddy(tx);
            float  det = dtx.x * dty.y - dtx.y * dty.x;
            float3 Tp = (dpx * dty.y - dpy * dtx.y) * (det != 0.0 ? 1.0 / det : 0.0);
            float3 Bp = (dpy * dtx.x - dpx * dty.x) * (det != 0.0 ? 1.0 / det : 0.0);
            float3 aT = abs(Tp), aB = abs(Bp);
            Tp = aT.x >= max(aT.y, aT.z) ? float3(sign(Tp.x), 0, 0) : (aT.y >= aT.z ? float3(0, sign(Tp.y), 0) : float3(0, 0, sign(Tp.z)));
            Bp = aB.x >= max(aB.y, aB.z) ? float3(sign(Bp.x), 0, 0) : (aB.y >= aB.z ? float3(0, sign(Bp.y), 0) : float3(0, 0, sign(Bp.z)));
            float3 Vw = normalize(ViewPositionAndTime.xyz - i.texcoord3);
            float3 vt = float3(dot(Vw, Tp), dot(Vw, Bp), max(dot(Vw, nP), 0.25));
            float2 stepT = -vt.xy / vt.z * (2.6 / 6.0) * near;          // texels per layer
            float2 q = float2(ti - tile) + 0.5;
            // (seen in game: marching off the tile smeared its border ring into glowing seams between blocks - the
            //  march now fades out within 2 texels of the block's edge and never leaves the tile)
            float2 e2 = min(q, float(TS) - q);
            stepT *= saturate((min(e2.x, e2.y) - 1.0) / 2.0);
            float  layer = 0.0, hgt = 0.0;
            [unroll] for (int k = 0; k < 6; k++) {
                int2 tq = tile + int2(clamp(floor(q), 0.0, float(TS - 1)));
                hgt = 1.0 - csLuma(s_MatTextureTexture.Load(int3(tq, 0)).rgb) * 1.25;   // dark = deep
                if (layer >= hgt) break;
                float2 qn = q + stepT;
                if (any(qn < 0.5) || any(qn > float(TS) - 0.5)) break;
                q = qn; layer += 1.0 / 6.0;
            }
            int2 tn = tile + int2(clamp(floor(q), 0.0, float(TS - 1)));
            if (any(tn != ti)) {
                float4 tN = s_MatTextureTexture.Load(int3(tn, 0));
                c = tN.rgb * tint;
                ti = tn; t0 = float4(tN.rgb, t0.a);
            }
            pxShade = lerp(1.0, 0.72 + 0.28 * saturate(1.0 - layer * 1.4), near);   // the deeper it is cut, the less light
        }
    }
#endif
#if defined(CS_NOVAK) && defined(PASS_OPAQUE)
    // ---- Novak Glass, ordinary blocks: the block is a solid core sealed inside a clear glass cube. The core sits 1/16
    //      in from every edge and 2/16 behind the face, so as you move it slides behind the shell (whole texels: it
    //      stays pixel art). Red, green and blue bend by different amounts, so the core's edge splits into colour on
    //      the side you look past. Works on any pack (the tile size comes from the texel's size in the world).
    float3 ngIn = float3(1, 1, 1);   // per channel: 1 = the core shows here, 0 = the glass shell
    float  ngOn = 0.0, ngLine = 0.0, ngDbg = 0.0;
    float2 ngPc = float2(0, 0), ngVxy = float2(0, 0);         // the pixel on the face (-1..1), the view across it
    [branch] if (mid != MAT_GEM && mid != MAT_QUARTZ && mid != MAT_ICE && mid != MAT_LAMP && mid != MAT_CARVED) {
        float  tppN = max(fwidth(tx.x), fwidth(tx.y));
        float  nearN = 1.0 - smoothstep(0.45, 1.0, tppN);
        float3 VwN = normalize(ViewPositionAndTime.xyz - i.texcoord3);
        float3 nN = csNormal(i.texcoord3, VwN, true);
        [branch] if (nearN > 0.0 && csMax3(abs(nN)) > 0.98) {
            float3 dpx = ddx(i.texcoord3), dpy = ddy(i.texcoord3);
            float2 dtx = ddx(tx), dty = ddy(tx);
            float  det = dtx.x * dty.y - dtx.y * dty.x;
            float3 Tn = (dpx * dty.y - dpy * dtx.y) * (det != 0.0 ? 1.0 / det : 0.0);
            float3 Bn = (dpy * dtx.x - dpx * dty.x) * (det != 0.0 ? 1.0 / det : 0.0);
            float  S  = exp2(round(log2(clamp(1.0 / max(length(Tn), 1e-4), 8.0, 128.0))));
            float3 aT = abs(Tn), aB = abs(Bn);
            Tn = aT.x >= max(aT.y, aT.z) ? float3(sign(Tn.x), 0, 0) : (aT.y >= aT.z ? float3(0, sign(Tn.y), 0) : float3(0, 0, sign(Tn.z)));
            Bn = aB.x >= max(aB.y, aB.z) ? float3(sign(Bn.x), 0, 0) : (aB.y >= aB.z ? float3(0, sign(Bn.y), 0) : float3(0, 0, sign(Bn.z)));
            float3 vt = float3(dot(VwN, Tn), dot(VwN, Bn), dot(VwN, nN));
            float2 org = floor(tx / S) * S;
            float2 q = tx - org;                                   // texels inside the tile
            float  u = S / 16.0;                                   // 1/16 of a block, in texels
            // how far the view slides over the core: the ray bends into the glass (Snell), so even at a grazing look it
            // travels at most ~0.9 of the depth sideways. (Seen in game: with no bend the far side of every block grew
            // a band a third of a block wide.) Each colour bends a little differently: the fringe.
            float  sinV = min(length(vt.xy), 0.999);
            float2 dirV = -vt.xy / max(sinV, 1e-4);
            float3 sinG = sinV / float3(1.36, 1.50, 1.68);
            float3 tanG = sinG / sqrt(1.0 - sinG * sinG) * (1.3 * u) * nearN;   // the core sits 1.3/16 behind the face
            // the glass over the block is a thick lens (Fernando: like the glass armor's warp - the block must pop, not
            // sit under a dull flat pane). The core swells toward the middle of the face and squeezes at the rim; red,
            // green and blue swell by different amounts, so toward the rim its pixels split into colour. Whole texels
            // still: it stays pixel art.
            float2 pc = (q / S - 0.5) * 2.0;
            // (seen in game: a 20% swell was invisible from fighting distance. Now ~1.5x at the heart of the face, a
            //  square lens so the squeeze follows the block's rim, and the heart of the lens leans with your view - the
            //  block's face visibly rolls under the glass as you move past it.)
            float  rr = max(abs(pc.x), abs(pc.y));
            float3 lens = lerp(float3(0.62, 0.66, 0.70), float3(1.03, 1.00, 0.97), pow(rr, 2.5));
            lens = lerp(float3(1, 1, 1), lens, nearN);
            ngPc = pc; ngVxy = vt.xy;
            pc -= vt.xy * 0.22 * (1.0 - rr * rr) * nearN;
            float2 qR = floor((pc * lens.r * 0.5 + 0.5) * S + dirV * tanG.r) + 0.5, qG = floor((pc * lens.g * 0.5 + 0.5) * S + dirV * tanG.g) + 0.5, qB = floor((pc * lens.b * 0.5 + 0.5) * S + dirV * tanG.b) + 0.5;
            // the joint between two blocks is 2 texels on a 32x pack, 1 on a 16x one (a whole texel is the least there
            // is: there the core is set in on its low sides only). Seen in game: a 1/8-block joint read as bathroom grout.
            float  wLo = max(1.0, S / 32.0), wHi = S >= 32.0 ? S / 32.0 : 0.0;
            float inG = all(qG > wLo) && all(qG < S - wHi) ? 1.0 : 0.0;
            ngIn = float3(all(qR > wLo) && all(qR < S - wHi) ? 1.0 : 0.0, inG, all(qB > wLo) && all(qB < S - wHi) ? 1.0 : 0.0);
            ngLine = 1.0 - ngIn.g;                                  // the joint itself carries the light
            float2 qc = clamp(qG, wLo + 0.5, S - wHi - 0.5);       // shell pixels see the core's side wall: its edge texel
            int2 tn = int2(org) + int2(floor(qc));
            if (inG < 0.5) {
                // a shell pixel sees the core's side wall. Not the core's edge texel repeated across the gap (a pack's
                // darker border row smeared into a dark strip beside every joint): the block's own average colour.
                c = s_MatTextureTexture.SampleLevel(s_MatTextureSampler, (float2(org) + S * 0.5) / float2(aw, ah), 4.0).rgb * tint;
            } else {
                float4 tN = s_MatTextureTexture.Load(int3(tn, 0));
                // red and blue from their own bent texels: the colour split of the lens
                float rr = s_MatTextureTexture.Load(int3(int2(org) + int2(floor(clamp(qR, wLo + 0.5, S - wHi - 0.5))), 0)).r;
                float bb = s_MatTextureTexture.Load(int3(int2(org) + int2(floor(clamp(qB, wLo + 0.5, S - wHi - 0.5))), 0)).b;
                c = float3(rr, tN.g, bb) * tint;
                ti = tn; t0 = float4(c / max(tint, 1e-3), t0.a);
                ngDbg = 1.0;
            }
            ngOn = nearN;
            // (no shade on the joint: seen in game, any darkening there read as a dirty band beside every block)
        }
    }
#endif
    // obsidian: the polished streaks catch the sky, the dark body stays dark (the void lives there) - one even mirror
    // over the whole face read as a muddy haze in game
    if (mid == MAT_OBSIDIAN) m.refl *= 0.25 + 1.3 * smoothstep(0.08, 0.22, csLuma(t0.rgb));
    // texels get smaller than pixels far away: relief and glints fade out there instead of sparkling
    float  tpp  = max(fwidth(tx.x), fwidth(tx.y));
    float  fade = 1.0 - smoothstep(0.55, 1.25, tpp);
    // ---- relief: the texture's own light/dark pattern as a height map, one little facet per texel
    float3 nS = n;
    float  cav = 1.0;
    float3 glintN = n;
    float3 T = float3(0, 0, 0), B = float3(0, 0, 0);
    [branch] if ((m.bump > 0.0 || m.sparkle > 0.0) && fade > 0.0) {
        int2 lo = tile, hi = tile + TS - 1;
        float hC = csLuma(t0.rgb);
        float hL = csLuma(s_MatTextureTexture.Load(int3(clamp(ti - int2(1, 0), lo, hi), 0)).rgb);
        float hR = csLuma(s_MatTextureTexture.Load(int3(clamp(ti + int2(1, 0), lo, hi), 0)).rgb);
        float hU = csLuma(s_MatTextureTexture.Load(int3(clamp(ti - int2(0, 1), lo, hi), 0)).rgb);
        float hD = csLuma(s_MatTextureTexture.Load(int3(clamp(ti + int2(0, 1), lo, hi), 0)).rgb);
        // texture axes in the world: from derivatives, snapped to the block's axes (stable across a face)
        float3 dpx = ddx(wp), dpy = ddy(wp);
        float2 dtx = ddx(tx), dty = ddy(tx);
        float  det = dtx.x * dty.y - dtx.y * dty.x;
        T = (dpx * dty.y - dpy * dtx.y) * (det != 0.0 ? 1.0 / det : 0.0);   // world per texel along u
        B = (dpy * dtx.x - dpx * dty.x) * (det != 0.0 ? 1.0 / det : 0.0);   // world per texel along v
        T -= n * dot(T, n); B -= n * dot(B, n);
        float3 aT = abs(T), aB = abs(B);
        T = aT.x >= max(aT.y, aT.z) ? float3(sign(T.x), 0, 0) : (aT.y >= aT.z ? float3(0, sign(T.y), 0) : float3(0, 0, sign(T.z)));
        B = aB.x >= max(aB.y, aB.z) ? float3(sign(B.x), 0, 0) : (aB.y >= aB.z ? float3(0, sign(B.y), 0) : float3(0, 0, sign(B.z)));
        float2 g = float2(hR - hL, hD - hU) * 0.5;
        // no relief on a tile's outer 3 texels: the pack's darker border row read as a groove, and under the higher sun
        // one side of every joint fell into a dark strip (seen in game on end stone floors). Cloud Sea too (Nov 15):
        // under its low sun the other side of every joint caught the light - the bright broken dashes on flat floors
        { int2 ql = ti - tile; int e2 = min(min(ql.x, ql.y), min(TS - 1 - ql.x, TS - 1 - ql.y)); if (e2 < 3) g = 0.0; }
        nS  = normalize(n - (g.x * T + g.y * B) * (3.2 * m.bump * fade));
        float mean4 = (hL + hR + hU + hD) * 0.25;
        cav = saturate(1.0 - (mean4 - hC) * 3.0);    // a texel darker than its neighbours sits in a dip
        float3 hh = csHash3(float2(ti));
        glintN = normalize(n + (hh - 0.5) * 0.9);
        if (m.sparkle > 0.0 && mid == MAT_ORE) {      // ores: only the bright, coloured texels are crystals
            float chroma = csMax3(t0.rgb) - min(t0.r, min(t0.g, t0.b));
            m.sparkle *= smoothstep(0.18, 0.35, chroma);
            if (chroma > 0.25) { m.spec = 0.6; m.rough = 90.0; }
        }
    }
    // the far mip is sampled inside the texel's own tile: at a tile's edge it blended in the NEXT tile of the atlas
    // (Cloud Sea too, Nov 15: the orange-tan broken dashes along block joints on flat stone floors were the neighbouring
    //  atlas tile bleeding in)
    float2 meanUV = clamp(tx, float2(tile) + 4.0, float2(tile + TS) - 4.0) / float2(aw, ah);
    // calm the texture's pixel noise per material: pull toward the tile's average (its far mip)
#if defined(PASS_OPAQUE)
    float3 mean = s_MatTextureTexture.SampleLevel(s_MatTextureSampler, meanUV, 3.0).rgb * tint;
    c = lerp(mean, c, lerp(0.78, m.detail, step(0.5, float(mid))));
#endif
#if defined(PASS_OPAQUE) && !defined(CS_NOVAK)
    // ---- 16 CLOUD BLOCKS (Fernando, Nov 15: "all the blocks fluffy, dreamy and comfy like clouds; the blocks every Hive
    //      match is built from - wool, planks, stone, end stone, concrete - in high detail, the rest dreamy but still
    //      telling you what they are"). A cube can't be reshaped here, so the cloud is in how each face takes the light:
    //        the pillow  - every face bulges like a cushion: its normal leans out toward the block's edges, so a wall
    //                      or a floor reads as a quilt of soft puffs with gentle creases where they meet
    //        the billows - a slow field through the world (no seams between blocks) heaps each puff into lobes
    //        the colour  - the block's own colour stays (team wool is team wool); crests go toward cloud white, the
    //                      pack's pixel detail is kept on the main blocks and melts into the puff on the others
    //      and after the light (below): a lining where the puff is thin, the sun or the moon glowing inside the crests.
    float  cbOn = 0.0, cbNear = 0.0, cbEdge = 0.0, cbBil = 0.5, cbMain = 0.0;
    [branch] if (mid != MAT_LAMP && mid != MAT_GEM && mid != MAT_ICE && mid != MAT_OBSIDIAN && mid != MAT_METAL && csMax3(abs(n)) > 0.98 && !(i.texcoord2.y > 0.5)) {
        bool   main = mid == MAT_WOOL || mid == MAT_PLANKS || mid == MAT_CONCRETE || mid == MAT_STONE || mid == MAT_CUTSTONE || mid == MAT_ENDSTONE || mid == MAT_TERRACOTTA;
        float2 tanP = abs(n.x) > 0.5 ? cl.zy : (abs(n.y) > 0.5 ? cl.xz : cl.xy);   // on the block itself (was camera-relative: the cushions slid off the blocks as you ran)
        float3 ax = abs(n.x) > 0.5 ? float3(0, 0, 1) : float3(1, 0, 0);
        float3 ay = abs(n.y) > 0.5 ? float3(0, 0, 1) : float3(0, 1, 0);
        float2 pc = frac(tanP) * 2.0 - 1.0, ap = abs(pc);
        cbEdge = max(ap.x, ap.y);
        // (first try, seen in game: a smooth noise through the world only stained the faces with blotches - nothing
        //  read as a puff. A cloud is heaped from round lobes with creases between them: that is drawn now.)
        // the pillow: the whole face one broad cushion (gentle: a hard roll-off at the rim read as bevelled tiles)
        float  hP = (1.0 - ap.x * ap.x) * (1.0 - ap.y * ap.y);
        float2 gP = -pc * (1.0 - ap.yx * ap.yx) * 0.9;                        // its slope (down toward the rim)
        // the billows on it: soft round heaps that melt into each other (second try, seen in game: packed sphere caps
        // met in sharp creases - every face looked like cracked stone). Each material heaps differently.
        float2 lsc = mid == MAT_WOOL ? float2(2.25, 2.25) : (mid == MAT_PLANKS ? float2(1.0, 2.0) : (mid == MAT_CONCRETE ? float2(1.0, 1.0) : (main ? float2(1.5, 1.5) : float2(1.25, 1.25))));   // 16 * lsc whole: the heaps repeat every chunk, no seam at chunk borders
        if (mid == MAT_PLANKS && abs(n.y) > 0.5) lsc = lsc.yx;
        float2 lp = tanP * lsc;
        float2 lP = 16.0 * lsc;                                               // the lattice's period: one chunk
        float  lD = floor(dot(cl, abs(n)) + 0.5) * 7.31;                     // each face plane its own heaps   // (Fernando, Nov 15: running around the blocks looked trippy - nothing on a block moves now)
        float2 li = floor(lp), lf = frac(lp);
        float  dCam = length(cam - wp);
        float  nearK = 1.0 - smoothstep(4.0, 11.0, dCam);                     // (the crawl was here: lobes and arcs a few pixels wide, mid-distance)
        float  lobeK = (mid == MAT_CONCRETE ? 0.35 : (main ? 0.80 : 1.0)) * fade * nearK;
        // (release audit 2026-12-29: the nine-heap sum ran on EVERY opaque pixel of the frame - nine hashes and nine
        //  exp - though everything it feeds is multiplied by lobeK or cbNear, which are zero past 11 blocks or once a
        //  texel is under a pixel: most of the screen. The Cloud Sea blocks took the frame from 4.6 to 8.3 ms. The sum
        //  now runs only where a heap can be seen; the picture is the same.)
        float  hL = 0.67; float2 gL = float2(0.0, 0.0);   // 0.67: the heap field's own mean (what the far glow term would average to)
        [branch] if (lobeK > 0.0) {
            float  H = 0.0; float2 gH = float2(0.0, 0.0);
            [unroll] for (int ly = -1; ly <= 1; ly++) [unroll] for (int lx = -1; lx <= 1; lx++) {
                float2 o = float2(lx, ly);
                float2 lw = li + o; lw -= lP * floor(lw / lP);
                float3 h3 = csHash3(lw + lD);
                float2 r = lf - (o + 0.15 + 0.70 * h3.xy);                    // from the heap's middle to here
                float  ir = 1.0 / (0.16 + 0.20 * h3.z);                       // 1 / radius^2
                float  w = (0.55 + 0.45 * h3.z) * exp(-dot(r, r) * ir);
                H += w; gH += w * (-2.0 * ir) * r;
            }
            float  eH = exp(-1.9 * H);
            hL = 1.0 - eH;                                                    // heaps run together into plateaus, soft valleys between
            gL = 1.9 * eH * gH * lsc;
        }
        cbBil = lerp(hP, hL, 0.5);
        // the puff's own surface, and how the light of the hour falls over it: from above and from the sun's side
        float2 slope = gP * 0.30 * lerp(0.35, 1.0, nearK) + gL * 0.22 * lobeK;   // far off: a calm face, no grid of cushions
        float3 nPuff = normalize(n - ax * slope.x - ay * slope.y);
        float3 La = normalize(CS_SUN * 0.75 + float3(0.0, 0.75, 0.0));
        float  t  = saturate(0.5 + (dot(nPuff, La) - dot(n, La)) * 0.95 + (lerp(0.5, hL, lobeK) - 0.5) * 0.30);
        nS = normalize(nS + (nPuff - n) * 0.30);
        float keep = mid == MAT_PLANKS ? 0.66 : (mid == MAT_WOOL ? 0.55 : (mid == MAT_CONCRETE ? 0.32 : (main ? 0.56 : 0.22)));
        float3 cc = lerp(mean, c, keep);
        // a cloud is light: every block lifts toward pastel (third try, seen in game: stone and dark planks stayed
        // heavy and gloomy - soft cushions, not clouds). The hue stays, so team colours and materials still tell apart.
        // (dark blocks most of all: up close dark planks and stone read as smoke)
        cc = lerp(cc, float3(1.00, 0.97, 0.94) * (0.62 + 0.38 * csMax3(cc)), ((main ? 0.28 : 0.40) + 0.34 * (1.0 - csMax3(cc))) * lerp(1.0, 0.55, CS_NIGHT));   // (less at night: under the moon the pastel washed team colours together)
        // three tones, like a painted cloud: a lavender shade, the block's own colour, a warm white crest
        float3 shadeC = cc * lerp(float3(0.76, 0.74, 0.92), float3(0.72, 0.77, 0.95), CS_NIGHT);
        float3 crestC = lerp(cc, float3(1.00, 0.97, 0.92), main ? 0.26 : 0.42) * 1.10;
        c = lerp(shadeC, lerp(cc, crestC, smoothstep(0.48, 0.95, t)), smoothstep(0.05, 0.55, t));
        // the scallops: each heap gets a bright arc on the side the light comes from and a soft shade under its far side -
        // the drawn outline of a cumulus, which is what makes it read as cloud and not as a blur
        float2 L2 = normalize(float2(dot(La, ax), dot(La, ay)) + 1e-4);
        float2 gN = gL / max(length(gL), 1e-3);
        float  aHi = (hL - 0.60) / 0.085, aLo = (hL - 0.48) / 0.15;
        float  arcHi = exp(-aHi * aHi) * saturate(dot(-gN, L2) * 1.3) * lobeK * nearK;
        float  arcLo = exp(-aLo * aLo) * saturate(dot(gN, L2) * 1.3) * lobeK * nearK;
        c = lerp(c, shadeC, arcLo * 0.55);
        c += (crestC * 1.04 - c) * arcHi * 0.70;
        if (mid == MAT_WOOL) c *= 0.955 + 0.09 * csVN(tanP * 26.0) * fade;     // wool keeps a fine fuzz
        cbOn = 1.0; cbNear = nearK; cbMain = main ? 1.0 : 0.0;
    }
#endif
#if !defined(PASS_TRANSPARENT)
    c *= pxShade;
#endif
    float3 alb = csLin(c / csVanillaShade(n));
    if (mid == MAT_OBSIDIAN) alb *= 0.55;           // volcanic glass: dark in any light, its reflections and the void carry it
#if defined(PASS_ALPHATEST)
    float leaf = (CS_SEASONS || csMax3(tint) - min(tint.r, min(tint.g, tint.b)) > 0.04) ? 1.0 : 0.0;
#else
    float leaf = CS_SEASONS ? 1.0 : 0.0;
#endif
    float sunVis = smoothstep(0.78, 0.97, lm.y);
    float3 lit = csLight(alb, nS, n, sunVis, lm.y, leaf, V, m, cav, glintN, fade);
    // torches and lamps: warm, soft, and alive (a slow flame breathing, each light its own)
    float blk = pow(saturate(lm.x), 1.7);
    float flick = 0.90 + 0.10 * csVN(float2(CS_TIME * 2.3, dot(floor(cl * 0.25), float3(1.7, 9.1, 4.3))));
    lit += alb * float3(1.0, 0.62, 0.32) * blk * 1.4 * flick * (1.0 - 0.6 * saturate(lm.y));
    // ---- living blocks: the wind, light that breathes, depth (a per-block id and the gust come from the vertex
    //      shader in color2: x = gust 0..1, yz = chunk-local u, v - see _shared/RenderChunkWave.vertex.hlsli)
    float  gust;
    {   // gust fronts, travelling waves that repeat every 16 blocks (seamless across chunks; was worked out per vertex)
        const float kG = 6.2831853 / 16.0; float tG = CS_TIME;
        float sG = 0.50 * sin(kG * (cUV.x + cUV.y) - tG * 2.6) + 0.30 * sin(kG * (2.0 * cUV.x + cUV.y) - tG * 3.3 + 1.7) + 0.20 * sin(kG * (cUV.x - 2.0 * cUV.y) - tG * 1.9 + 4.1);
        gust = smoothstep(0.30, 0.95, sG * 0.5 + 0.5);
    }
    float2 bcell = floor(cUV - float2(n.x, n.z + 16.0 * n.y) * 0.5);   // this block, inside its subchunk
    float  bh = csHash(bcell * float2(1.31, 0.73) + 11.0);
    float  skyK = saturate(lm.y);
#if defined(PASS_OPAQUE) && !defined(CS_NOVAK)
    [branch] if (cbOn > 0.5) {
        // the sun by day, the moon at night (the same turn the weapons take): gold, rose at dusk, silver-blue
        float3 glowC = lerp(lerp(float3(1.00, 0.80, 0.46), float3(1.00, 0.50, 0.36), CS_DUSK), float3(0.46, 0.62, 1.00), CS_NIGHT);
        float  open  = skyK * skyK;
        float  toL   = 0.35;                                                  // (was the view toward the sun: the rims flared and dimmed as you turned - trippy)
        // the lining: the puff is thin at its rim, light comes through there (a soft bright band inside each block's edge)
        float  lining = pow(cbEdge, 4.0) * (1.0 - pow(cbEdge, 9.0)) * 0.6 * cbNear;
        lit += lerp(glowC, alb * 1.6, 0.35) * lining * (0.07 + 0.22 * toL) * open * lerp(1.0, 0.75, CS_NIGHT);
        // the light inside: the crests hold a glow
        lit += lerp(glowC, alb * 1.8, 0.45) * smoothstep(0.55, 0.95, cbBil) * 0.085 * open * cbNear;
        // night: every block keeps a breath of its own colour's light (seen in game: a wall in the moon's shade went one
        // blue-grey - red, blue and white wool could not be told apart)
        lit += alb * float3(0.92, 0.96, 1.10) * 0.20 * CS_NIGHT;
        // the crease where two puffs meet: a breath of lavender shade, never a dark line
        lit = lerp(lit, lit * lerp(float3(0.88, 0.85, 0.97), float3(0.82, 0.85, 0.99), CS_NIGHT), pow(cbEdge, 10.0) * 0.40 * cbNear);
    }
#endif
#if !defined(PASS_TRANSPARENT)
    // The Hive's own blocks (hive:red_oak_leaves, hive:small_dried_grass...) carry no material id (their art is the
    // server's): an untagged cut-out with a natural colour outdoors is taken for foliage
    float folk = 0.0;
#if defined(PASS_ALPHATEST)
    if (mid == 0) {
        float mx = csMax3(c), mn = min(c.r, min(c.g, c.b));
        folk = (mx - mn) / max(mx, 1e-3) > 0.22 && mx > 0.08 && skyK > 0.6 ? 1.0 : 0.0;
    }
#endif
    [branch] if (mid == MAT_LEAVES || mid == MAT_GRASS || mid == MAT_PLANT || (mid == 0 && (leaf > 0.5 || folk > 0.5))) {
        // a gust flips leaves and blades over: their pale undersides show, the wind visibly rolls across the island
        // (seen in game: a grey wash read as dead leaves - the gust is a lift of light, a touch toward sage, colour kept)
        float k = gust * skyK * skyK * (mid == MAT_GRASS ? 0.55 : 0.75);
        lit *= 1.0 + 0.22 * k;
        lit = lerp(lit, lit * float3(1.02, 1.04, 0.96) + csLuma(lit) * float3(0.03, 0.05, 0.04), k * 0.5);
        // single leaves catch the sun as they turn (each block, each texel its own rhythm; more inside a gust)
        [branch] if (mid != MAT_GRASS && fade > 0.0) {
            float h  = csHash(float2(ti) * 0.917 + bcell * 7.31);
            // (seen in game: 7% of texels read as gold noise, also inside the canopy - now a few, on the sunny outside)
            float on = step(0.975, h) * smoothstep(0.15, 0.45, dot(n, CS_SUN)) * smoothstep(0.92, 1.0, skyK);
            float fl = pow(saturate(sin(CS_TIME * (1.4 + 2.0 * frac(h * 13.7)) + h * 40.0)), 18.0) * (0.25 + 1.0 * gust);
            lit += CS_SUNC * float3(1.0, 0.92, 0.66) * 0.40 * fl * on * sunVis * fade * (1.0 - CS_NIGHT);
        }
        // grass: dew. A few blades hold a drop that winks as you move (cool white, more after the sun goes)
        [branch] if (mid == MAT_GRASS && n.y > 0.5 && fade > 0.0) {
            float h  = csHash(float2(ti) * 1.37 + bcell * 3.17);
            float on = step(0.982, h);
            float tw = pow(saturate(0.5 + 0.5 * sin(dot(V, float3(23.0, 17.0, 29.0)) + h * 90.0 + CS_TIME * 0.6)), 24.0);
            lit += lerp(float3(1.0, 0.95, 0.85), float3(0.75, 0.85, 1.15), CS_NIGHT) * on * tw * fade * skyK * lerp(0.35, 1.0, max(CS_DUSK, CS_NIGHT));
        }
    }
    [branch] if (mid == MAT_FLOWER) {
        // petals (the texels that aren't stem green) hold the light: backlit by day, a soft glow of their own after dusk
        float pet = smoothstep(0.04, 0.16, max(alb.r, alb.b) - alb.g) + smoothstep(0.55, 0.75, csLuma(alb)) * 0.6;
        pet = saturate(pet);
        float breath = 0.80 + 0.20 * sin(CS_TIME * 1.3 + bh * 6.28);
        lit += alb * CS_SUNC * pow(saturate(dot(-V, CS_SUN)), 4.0) * 0.9 * pet * sunVis;
        lit += alb * float3(1.0, 0.92, 1.05) * (0.05 + 0.55 * max(CS_DUSK, CS_NIGHT)) * pet * breath * lerp(0.5, 1.0, skyK);
    }
    [branch] if (mid == MAT_LAMP) {
        // lights breathe: a slow swell, and a flame's quick flutter on top (each lamp its own)
        float bright = smoothstep(0.30, 0.65, csLuma(c));
        float breath = 0.93 + 0.07 * sin(CS_TIME * 1.1 + bh * 6.28) + 0.06 * (csVN(float2(CS_TIME * 9.0, bh * 50.0)) - 0.5);
        lit = lit * (1.0 + 0.30 * bright * breath) + alb * float3(1.0, 0.80, 0.55) * 0.22 * bright * breath;
    }
    [branch] if (mid == MAT_SNOW && fade > 0.0) {
        // diamond dust: a few crystals flash when YOUR eye lines up with them (not only the sun's), each its own colour
        float3 hh = csHash3(float2(ti) * 1.11 + bcell * 5.7);
        float on = step(0.955, hh.x);
        float3 dR = normalize(hh - 0.5 + n * 1.1);
        float g2 = pow(saturate(dot(reflect(-V, n), dR)), 500.0);
        float3 fire = saturate(abs(frac(hh.y + float3(0.0, 0.333, 0.667)) * 6.0 - 3.0) - 1.0);
        lit += (0.55 + 0.9 * fire) * g2 * on * fade * 1.6 * lerp(0.35, 1.0, skyK);
        // snow in shade goes blue (the sky's light), in the sun it stays warm
        float sunlit = sunVis * saturate(dot(n, CS_SUN) * 5.0);
        lit = lerp(lit, lit * float3(0.84, 0.95, 1.22), (1.0 - sunlit) * 0.45 * (1.0 - CS_NIGHT));
    }
    [branch] if (mid == MAT_ICE && fade > 0.0 && dot(T, T) > 0.5) {
        // looking INTO ice: its own pattern twice more, deeper down, cold and dim, with trapped bubbles
        float2 f  = float2(ti - tile) / float(TS);
        float3 vt = float3(dot(V, T), dot(V, B), dot(V, n));
        float  inv = 1.0 / max(vt.z, 0.25);
        float3 deep = float3(0, 0, 0);
        [unroll] for (int L = 1; L <= 2; L++) {
            float2 q = frac(f - vt.xy * inv * (0.28 * float(L)));
            float3 tc = s_MatTextureTexture.Load(int3(tile + int2(q * float(TS)), 0)).rgb;
            deep += csLin(tc) * float3(0.45, 0.78, 1.10) * (L == 1 ? 0.55 : 0.35);
            float hb = csHash(floor(q * float(TS)) + 7.0 * float(L));
            deep += float3(0.75, 0.90, 1.0) * step(0.992, hb) * 0.9 * (1.0 / float(L));
        }
        float3 amb = lerp(float3(0.20, 0.19, 0.33), CS_SUNC * 0.35, 0.4) * lerp(0.15, 1.0, skyK);
        float  F = pow(1.0 - saturate(vt.z), 3.0);
        lit = lit * (0.62 + 0.38 * F) + deep * amb * 1.6 * (1.0 - F);
    }
#endif
#if defined(CS_NOVAK) && defined(PASS_OPAQUE)
    [branch] if (ngOn > 0.0) {
        float3 shell = (1.0 - ngIn) * ngOn;                        // per channel: where they disagree is the colour fringe
        float3 ambG = lerp(float3(0.20, 0.19, 0.33), CS_SUNC * 0.35, 0.4) * lerp(0.15, 1.0, skyK);
        // the glass round the core: each material has its own - wool is frosted (milky, soft), wood is amber, the rest
        // clear and cold
        bool   wood = mid == MAT_PLANKS || mid == MAT_LOG;
        float  clar = mid == MAT_WOOL ? 0.62 : (wood ? 0.46 : 0.50);
        float3 gt = wood ? float3(1.0, 0.78, 0.48) : (mid == MAT_WOOL ? float3(1.0, 0.98, 0.96) : float3(0.88, 0.95, 1.0));
        float3 glassC = lit * 1.03 + gt * (ambG * (mid == MAT_WOOL ? 0.70 : 0.50) + CS_SUNC * 0.05 * sunVis);   // glass is a little lighter than what it holds
        lit = lerp(lit, glassC, shell * clar);
        // the inner corner, where the shell meets the core: it catches the light by day and holds its own at night
        float3 hueG = alb / max(csMax3(alb), 1e-3);
        lit += ngLine * ngOn * lerp(float3(1, 1, 1), hueG, 0.35) * (ambG * 0.10 * (1.0 - CS_NIGHT) + 0.055 * CS_NIGHT);
        // the glass face over the whole block: the sky lies in it at grazing angles
        float  Fg = 0.02 + 0.98 * pow(1.0 - saturate(dot(n, V)), 5.0);
        float  kG = saturate(Fg * 0.60) * ngOn;
        lit = lit * (1.0 - kG) + csReflect(reflect(-V, n)) * lerp(0.30, 1.0, skyK) * kG;
        // thick glass: a bright bevel right at the rim (brightest on the side the light comes from), a soft dark
        // band just inside it (the glass is deep there), and a highlight that slides over the face as you move
        {
            float2 ap = abs(ngPc);
            float  e = 1.0 - max(ap.x, ap.y);                                   // 0 at the rim .. 1 at the centre
            float3 Tl = float3(0, 0, 0);
            float2 sunF = normalize(float2(dot(CS_SUN, cross(n, float3(0.0, 1.0, 0.0)) + float3(1e-3, 0, 0)), CS_SUN.y) + 1e-3);
            float  lightSide = saturate(dot(normalize(ngPc + 1e-3), sunF) * 0.5 + 0.5);
            // (seen on a real Hive map: a wide bright bevel on every block turned whole builds into a white wire grid -
            //  the rim is a hairline now, and it steps back with distance so only the blocks near you carry it)
            float  ngFar = lerp(1.0, 0.30, smoothstep(6.0, 22.0, length(wp - cam)));
            float  bevel = smoothstep(0.07, 0.02, e) * ngFar;
            float  inner = smoothstep(0.10, 0.20, e) * smoothstep(0.42, 0.20, e);
            float3 gl = lerp(float3(0.85, 0.93, 1.0), CS_SUNC, 0.4) * lerp(0.25, 1.0, skyK);
            lit *= 1.0 - 0.10 * inner * ngOn;
            lit += gl * bevel * (0.04 + 0.20 * lightSide) * ngOn * (1.0 - 0.5 * CS_NIGHT);   // (Fernando likes this rim: leave it)
            // the glint: two crisp diagonal bars (a wide one and a hairline), sliding across the face as you move
            // (seen in game: a soft blob read as a smudge)
            // (each block its own: where the bars sit, which way they lean, some blocks none - a wall of blocks must not look stamped)
            // (the id must not change inside a face: seen in game, the shared per-block hash runs in 16 bands up a wall and broke the bars into blotches)
            float  gx = floor(cUV.x - n.x * 0.5), gz = abs(n.y) > 0.5 ? floor(cUV.y - 8.0 * n.y) : 0.0;
            float  gh = csHash(float2(gx * 1.31 + dot(n, float3(1.0, 2.0, 3.0)) * 5.0, gz * 0.73 + 11.0 + dot(float2(tile), float2(0.013, 0.027))));
            float  gFlip = gh > 0.5 ? 1.0 : -1.0;
            float  dg = (ngPc.x * gFlip + ngPc.y) * 0.7071 + (frac(gh * 7.3) - 0.5) * 1.3 + dot(ngVxy, float2(0.9 * gFlip, 0.9));
            float  aw2 = max(fwidth(dg), 0.004);
            float  bar = smoothstep(-aw2, aw2, 0.085 - abs(dg)) + 0.8 * smoothstep(-aw2, aw2, 0.022 - abs(dg - 0.17));
            float  inF = smoothstep(0.07, 0.11, e);                              // inside the bevel only
            // the glint bars are off: seen in game, a painted-on light streak on every block read as fake
        }
    }
#endif
#if defined(CS_NOVAK) && !defined(PASS_TRANSPARENT)
    // ---- Novak Glass, real glass: gem blocks, ice and quartz are cast glass. You look INTO the block: the far inner
    //      walls and their edges show through the face and slide as you move, the sky comes in through the side walls
    //      tinted by the glass it crossed, and the inner edges split into colour (three bends, one per channel).
    [branch] if ((mid == MAT_GEM || mid == MAT_QUARTZ || mid == MAT_ICE) && fade > 0.0 && dot(T, T) > 0.5) {
        // face coordinates from the tile's own texels (the world position here is camera-relative: no block grid in it)
        float2 f  = (tx - float2(tile)) / float(TS);
        float3 vt = float3(dot(V, T), dot(V, B), dot(V, n));
        float  trans = mid == MAT_GEM ? 0.55 : (mid == MAT_ICE ? 0.40 : 0.22);
        float3 bodyC = csLin(s_MatTextureTexture.SampleLevel(s_MatTextureSampler, meanUV, 3.0).rgb * tint);
        float3 hue = bodyC / max(csMax3(bodyC), 1e-3);
        float4 ex = ngExit(f, vt, 0.66);
        float3 dw = normalize(-(vt.x * T + vt.y * B) * 0.66 - n * max(vt.z, 0.05));
        float3 ambN = lerp(float3(0.20, 0.19, 0.33), CS_SUNC * 0.35, 0.4) * lerp(0.15, 1.0, skyK);
        float  cellv = 0.86 + 0.28 * csHash(floor(ex.xy * 16.0) + bcell * 3.1 + 5.0);
        // the far wall: the glass's own colour, deeper the more glass the light crossed; a side wall lets some sky in
        float3 absorb = pow(hue, 0.8 + ex.w * (mid == MAT_QUARTZ ? 0.8 : 2.4));
        float3 back = bodyC * absorb * ambN * 2.6 * cellv;
        float3 through = ex.z < 0.995 ? lerp(back, csReflect(dw) * absorb * lerp(0.25, 1.0, skyK), 0.42) : back;
        float3 lines = float3(ngInnerEdge(ngExit(f, vt, 0.63).xyz), ngInnerEdge(ex.xyz), ngInnerEdge(ngExit(f, vt, 0.69).xyz));
        float3 inner = through + lines * lerp(float3(1, 1, 1), hue, 0.25) * (0.10 + 0.50 * skyK * (1.0 - 0.5 * CS_NIGHT) + 0.16 * CS_NIGHT);
        lit = lerp(lit, inner, trans * fade);
    }
#endif
#if !defined(PASS_TRANSPARENT)
    // obsidian: the void inside (strongest at night, never on the surface streaks)
    // obsidian's dark body under the golden light read grey-brown (dark x warm = mud): the light on it goes cold and
    // glassy, the polished streaks keep the sun's colour
    if (mid == MAT_OBSIDIAN) {
        float body0 = 1.0 - smoothstep(0.06, 0.16, csLuma(t0.rgb));
        lit = lerp(lit, csLuma(lit) * float3(0.70, 0.62, 1.10), 0.75 * body0);
    }
    [branch] if (mid == MAT_OBSIDIAN && fade > 0.0 && dot(T, T) > 0.5) {
        float2 f  = float2(ti - tile) / float(TS);
        float3 vt = float3(dot(V, T), dot(V, B), dot(V, n));
        float  body = 1.0 - smoothstep(0.06, 0.14, csLuma(t0.rgb));
        lit += csVoid(f, vt, CS_TIME) * body * fade * lerp(0.6, 1.0, max(CS_DUSK, CS_NIGHT)) * lerp(0.6, 1.0, lm.y);
    }
    // end stone: a few of its flecks are stars - they twinkle, more as the sky darkens
    [branch] if (mid == MAT_ENDSTONE && fade > 0.0) {
        float h = csHash(float2(ti) + 3.7);
        float on = step(0.975, h) * smoothstep(0.55, 0.75, csLuma(t0.rgb));
        float tw = pow(0.5 + 0.5 * sin(CS_TIME * (0.7 + 1.6 * frac(h * 37.0)) + h * 80.0), 6.0);
        lit += lerp(float3(1.0, 0.92, 0.70), float3(0.80, 0.86, 1.15), CS_NIGHT) * on * tw * fade * lerp(0.35, 1.1, max(CS_DUSK, CS_NIGHT)) * lm.y;
    }
#endif
#if defined(PASS_TRANSPARENT)
    // ---- glass, ice and water: they reflect the Cloud Sea (fresnel), and catch the sun
    {
        // water: the biome's water tint is in the vertex colour (stained glass keeps its colour in the texture). Every
        // face, not only the top: (Fernando, Nov 15: the side faces of a pool read as glass blocks - a bright white grid
        // round you under water)
        bool  waterAny = i.color0.b > i.color0.r + 0.06 && a < 0.99;
        bool  water = n.y > 0.9 && waterAny;
        // seen from INSIDE the water (the face points away from you): no sky in it, no glass - it is the same water you
        // are in, as deep as it is far (the World FX pass fogs everything behind it the same way: one body of water)
        // (the game draws a pool's faces toward you from inside as well, so the facing alone can't tell: the game's own
        //  fog says it - under water it is thick right next to you, which it never is in the open air)
        float  dCam = length(wp - cam);
        bool   camWet = i.color2.w > 0.10 && dCam < 40.0;
        [branch] if (waterAny && (dot(n, V) < 0.0 || camWet)) {
            float  dU = dCam;
            float  dayU = 1.0 - CS_NIGHT;
#if defined(CS_NOVAK)
            float3 deepU = float3(0.003, 0.020, 0.060), highU = float3(0.030, 0.150, 0.300);
#else
            float3 deepU = float3(0.006, 0.032, 0.045), highU = float3(0.050, 0.190, 0.230);
#endif
            deepU = lerp(deepU, float3(0.001, 0.004, 0.012), CS_NIGHT);
            highU = lerp(highU, float3(0.006, 0.020, 0.050), CS_NIGHT);
            float  upU = smoothstep(-0.6, 0.95, -V.y);
            float3 wc  = lerp(deepU, highU, upU * upU);
            float  aU  = 1.0 - exp(-dU * 0.080);
            // the surface overhead: a little of the light above comes through, moving with the waves
            [branch] if (abs(n.y) > 0.9 && wp.y > cam.y) {
                // the surface from below is the brightest thing under water: the light above comes through it, broken
                // into a moving web by the waves, brighter where you look straight up (Snell's window), a silver
                // mirror toward its edges (total internal reflection)
                float2 pU = cUV;
                float  rip = csRipple(pU, CS_TIME);
                float  web = pow(saturate(1.0 - abs(csRipple(pU * 1.7 + 3.1, CS_TIME * 1.3) - 0.5) * 3.2), 3.0);
                float  win = smoothstep(0.35, 0.90, -V.y);                  // inside the window: you see the sky through it
                float3 skyIn = lerp(float3(0.42, 0.62, 0.72), float3(0.06, 0.09, 0.16), CS_NIGHT);
                float3 mirror = highU * 1.4;
                float3 surf = lerp(mirror, skyIn, win) * (0.85 + 0.30 * rip) + skyIn * web * 0.35 * win;
                surf *= lerp(1.0, 0.35, CS_NIGHT) * max(dayU, 0.35);
                float  near = exp(-dU * 0.035);
                wc = lerp(wc, surf, near);
                aU = max(aU, 0.85);
            }
            return float4(csEnc(wc), aU);
        }
        float3 nw = n;
        float  waterCalm = 1.0;
        if (water) {
            // ripples: wind-driven little waves (three octaves, seamless across chunks), the sun breaks into a glittering
            // path on them
            float2 p0 = cUV;
            // (quality audit, Nov 15: far off and at a flat angle one pixel covers several ripples - the surface broke into
            //  scratchy white dashes and streaks. Where the ripples get smaller than a pixel they calm down to a smooth
            //  sheet with a soft sun path, as a real distant water surface does.)
            float  ppx = max(length(fwidth(p0)), 1e-4);                   // blocks per pixel
            float  calm = smoothstep(0.30, 0.05, ppx);
            float  e = max(0.06, ppx * 1.5);
            float  h0 = csRipple(p0, CS_TIME), hx = csRipple(p0 + float2(e, 0), CS_TIME), hz = csRipple(p0 + float2(0, e), CS_TIME);
            // (and at a flat angle a ripple's tilt throws the reflection far across the sky: the clouds in it chopped into dashes)
            float  amp = 0.55 * lerp(0.6, 1.0, gust) * lerp(0.12, 1.0, calm) * lerp(0.10, 1.0, smoothstep(0.06, 0.50, abs(V.y)));
            waterCalm = calm;
            nw = normalize(float3(-(hx - h0) / e * amp, 1.0, -(hz - h0) / e * amp));
        }
        float3 R    = reflect(-V, nw);
        float  ndv  = saturate(dot(nw, V));
        float  F    = (water ? 0.02 : 0.05) + (water ? 0.98 : 0.95) * pow(1.0 - ndv, 5.0);
        float3 refl = csReflect(R) * lerp(0.35, 1.0, lm.y);
        float3 glint = float3(1.6, 1.15, 0.75) * pow(saturate(dot(R, CS_SUN)), water ? lerp(120.0, 600.0, waterCalm) : 400.0) * (water ? lerp(0.9, 3.0, waterCalm) : 3.0) * sunVis;
#if defined(CS_NOVAK)
        glint *= lerp(1.0, 0.25, CS_NIGHT);   // the moon in glass: a glint, not a white square
#endif
        float  k    = saturate(F * (water ? 0.85 : 0.7));
        // straight-alpha blend: put the reflection in without darkening what is behind the glass
        float  aOut = a + k * (1.0 - a);
        lit  = (lit * a * (1.0 - k) + refl * k) / max(aOut, 1e-3) + glint / max(aOut, 0.05);
        a    = saturate(max(aOut, csLuma(glint) * 0.8));
#if defined(CS_NOVAK)
        // Novak Glass: a glass block is a solid cube, not a film - its far inner edges show through the face (colour
        // split), on full-block faces only (panes and slabs' cut faces are skipped)
        [branch] if (!waterAny && csMax3(abs(n)) > 0.98 && fade > 0.0) {
            // texture axes in the world (from derivatives) and the tile size (1 / world size of a texel: 16x or 32x packs)
            float3 dpx = ddx(wp), dpy = ddy(wp);
            float2 dtx = ddx(tx), dty = ddy(tx);
            float  det = dtx.x * dty.y - dtx.y * dty.x;
            float3 Tg = (dpx * dty.y - dpy * dtx.y) * (det != 0.0 ? 1.0 / det : 0.0);
            float3 Bg = (dpy * dtx.x - dpx * dty.x) * (det != 0.0 ? 1.0 / det : 0.0);
            float  S  = exp2(round(log2(clamp(1.0 / max(length(Tg), 1e-4), 8.0, 128.0))));
            float3 aT = abs(Tg), aB = abs(Bg);
            Tg = aT.x >= max(aT.y, aT.z) ? float3(sign(Tg.x), 0, 0) : (aT.y >= aT.z ? float3(0, sign(Tg.y), 0) : float3(0, 0, sign(Tg.z)));
            Bg = aB.x >= max(aB.y, aB.z) ? float3(sign(Bg.x), 0, 0) : (aB.y >= aB.z ? float3(0, sign(Bg.y), 0) : float3(0, 0, sign(Bg.z)));
            float2 f  = frac(tx / S);
            float3 vt = float3(dot(V, Tg), dot(V, Bg), abs(dot(V, n)));
            float3 gl = csLin(c);
            float3 hue = gl / max(csMax3(gl), 1e-3);
            float3 lines = float3(ngInnerEdge(ngExit(f, vt, 0.63).xyz), ngInnerEdge(ngExit(f, vt, 0.66).xyz), ngInnerEdge(ngExit(f, vt, 0.69).xyz));
            float3 Lc = lines * lerp(float3(1, 1, 1), hue, 0.4) * (0.06 + 0.42 * skyK * (1.0 - 0.5 * CS_NIGHT) + 0.14 * CS_NIGHT) * fade;
            float  a2 = saturate(max(a, csLuma(Lc)));
            lit = (lit * a + Lc) / max(a2, 0.05);
            a = a2;
        }
#endif
    }
#endif
#if defined(PASS_TRANSPARENT)
    lit = csHaze(lit, wp, cam, i.color2.w);
    return float4(csEnc(lit), a);
#else
#if defined(CS_NOVAK)
    // ---- Novak Glass at night: the islands become part of the neon city around them (Fernando, Nov 2026). As the
    //      city lights up (the same curve as its buildings) ordinary blocks go to cool steel and indigo, their sides
    //      catch two-tone street light - magenta from one side of the map, cyan from the other - and their tops go
    //      rain-slick, mirroring the city glow. Team colours (wool, concrete, terracotta, glazed) keep their colour
    //      exactly: you must always read the teams. Lights, flowers and glass keep theirs too.
    {
        float NK = smoothstep(0.45, 1.20, CS_PHASE) * lerp(0.35, 1.0, skyK);
        bool  team = mid == MAT_WOOL || mid == MAT_CONCRETE || mid == MAT_POWDER || mid == MAT_TERRACOTTA || mid == MAT_GLAZED;
        bool  keep = team || mid == MAT_LAMP || mid == MAT_FLOWER || mid == MAT_GEM || blk > 0.55;   // (anything giving light keeps its colour: seen in game, glowstone went lavender)
        [branch] if (NK > 0.001) {
            // Midnight city (Fernando, Nov 13): the sky is pitch black, and the islands shine like the lit city around
            // them - in their OWN colours (no steel shift, no tinted street light: seen in game, that read as a filter).
            // Every block is lit as if by the city's countless lights: bright, even, vibrant, the texture's own colour.
            float  dif = 0.70 + 0.30 * saturate(dot(n, normalize(float3(0.3, 0.8, 0.5))));
            float3 cityLit = alb * dif * (team ? 1.05 : 0.80);   // (audit: at 0.92 a plain floor was a flat bright slab under the black sky)
            lit = lerp(lit, max(lit, cityLit), NK);
            if (team) lit += alb * 0.10 * NK;                                                 // team colours read first
#if defined(PASS_OPAQUE)
            {   // the glass rim of every block glows in the block's own colour (near you; a hairline)
                float2 ap = abs(ngPc); float e = 1.0 - max(ap.x, ap.y);
                float3 own = alb / max(csMax3(alb), 1e-3);
                lit += lerp(float3(1.0, 1.0, 1.0), own, 0.6) * (smoothstep(0.05, 0.0, e) * 0.40 + exp(-e * 9.0) * 0.08) * NK * ngOn * lerp(1.0, 0.30, smoothstep(6.0, 22.0, length(wp - cam)));
            }
#endif
            [branch] if (n.y > 0.5) {                                                         // tops: a light sheen of the city's light
                float3 r  = reflect(-V, n);
                float  azR = atan2(r.z, r.x);
                float3 cityC = lerp(float3(1.00, 0.30, 0.75), float3(0.30, 0.70, 1.00), 0.5 + 0.5 * sin(azR * 1.3 + 2.0));
                float  Fw = 0.04 + 0.96 * pow(1.0 - saturate(dot(n, V)), 5.0);
                // (the sign streaks are gone: in game they were vertical coloured lines down the whole floor, lining up with the towers - Fernando, Nov 14)
                lit += cityC * 0.30 * Fw * NK * lerp(0.4, 1.0, skyK);
            }
        }
    }
#endif
    // the game's fog is NOT painted here: its amount goes out in alpha (opaque blocks ignore alpha) and the World FX
    // pass fades the block into whatever the Cloud Sea sky shows behind it (clouds or sky), so the render edge is soft
    lit = csHaze(lit, wp, cam, 0.0);
#if defined(NG_DEBUG) && NG_DEBUG == 2 && defined(CS_NOVAK) && defined(PASS_OPAQUE)
    if (ngOn > 0.0) lit = float3(saturate((1.0 - dot(nS, n)) * 40.0), csLuma(alb) * 1.4, ngIn.g < 0.5 ? 0.6 : 0.0);
#elif defined(NG_DEBUG) && defined(CS_NOVAK) && defined(PASS_OPAQUE)
    if (ngOn > 0.0) {
        float L = csLuma(lit);
        if (ngIn.g < 0.5) lit = float3(L, 0, L);
        else if (ngDbg > 0.5) lit = float3(0, L, 0);
        if (cav < 0.95) lit = lerp(lit, float3(0, 0, 1), 0.7);
    }
#endif
    return float4(csEnc(lit), 1.0 - i.color2.w);
#endif
}
