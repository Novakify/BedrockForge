// Renderer Foundation - full-screen post effects on the swapchain image (driven by Bedrock Forge shaderpacks).
// Compiled offline to DXIL by tools/gen_postfx.py -> src/PostFxShaders.h.
//
// Effects follow the Java packs they come from:
//   bloom  - Hysteria / Photon: 6 downsampled tiles, gaussian blurred, averaged and mixed into the scene
//   CA     - Cursed Fog final.fsh (r/b offset by distance from centre) or Insanity final.glsl (4 taps toward centre)
//   CAS    - AMD FidelityFX Contrast Adaptive Sharpening (Hysteria CAS_INTENSITY)
//   motion - Cursed Fog composite4.fsh MotionBlur(): 9 samples along the camera velocity. Bedrock gives no depth
//            buffer here, so the velocity comes from the camera rotation only (turning), not from walking.

cbuffer Params : register(b0) {
    float4 p0;   // xy = 1/target size, z = bloom mix, w = bloom tile count
    float4 p1;   // x = ca, y = ca style, z = cas, w = motion blur strength
    float4 p2;   // x = frame, y = aspect (w/h), z = tan(fovy/2), w = flags (1 = linearize sRGB)
    float4 m0;   // rows of the previous-from-current camera rotation (3x3)
    float4 m1;
    float4 m2;
    float4 d0;   // LyricsForge Director: xyz = grade tint, w = grade amount
    float4 d1;   // x = saturation, y = contrast, z = vignette, w = impact flash
    float4 d2;   // xyz = flash colour, w = letterbox (fraction of the height, top and bottom)
    float4 d3;   // x = Showcase soft focus 0..1 (lens-style: sharp middle, blurred edges; no depth buffer here)
                 // y = world saturation, z = world exposure, w = sky keep (share of the world light above the horizon)
    float4 d4;   // xyz = world tint (the sky's colour on the world), w = world amount
    float4 d5;   // x = camera pitch (radians, + = looking down), y = Cyberspace's TV start-up: 1 + seconds since it came on (0 = not playing)
    float4 d6;   // xyz = the tube's phosphor tint (Cyberspace's colour, linear)
};

Texture2D t0 : register(t0);
Texture2D t1 : register(t1);
Texture2D t2 : register(t2);
Texture2D t3 : register(t3);
Texture2D t4 : register(t4);
Texture2D t5 : register(t5);
Texture2D t6 : register(t6);
Texture2D t7 : register(t7);
SamplerState sLinear : register(s0);

struct V2P { float4 pos : SV_Position; float2 uv : TEXCOORD0; };

V2P VSMain(uint id : SV_VertexID) {
    V2P o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.uv  = uv;
    o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}

float3 toLinear(float3 c) { c = saturate(c); return lerp(c / 12.92, pow((c + 0.055) / 1.055, 2.4), step(0.04045, c)); }
float3 toSrgb(float3 c) {
    c = max(c, 0.0);
    return saturate(1.055 * pow(c, 1.0 / 2.4) - 0.055) * step(0.0031308, c) + (12.92 * c) * step(c, 0.0031308);
}
float3 lin(float3 c) { return p2.w > 0.5 ? toLinear(c) : c; }

// ---- bloom: downsample (13 taps, Jimenez 2014) ----
float4 PSDownFirst(V2P i) : SV_Target {
    float2 px = p0.xy;  // texel of the SOURCE
    float3 a = lin(t0.SampleLevel(sLinear, i.uv + px * float2(-2, -2), 0).rgb);
    float3 b = lin(t0.SampleLevel(sLinear, i.uv + px * float2( 0, -2), 0).rgb);
    float3 c = lin(t0.SampleLevel(sLinear, i.uv + px * float2( 2, -2), 0).rgb);
    float3 d = lin(t0.SampleLevel(sLinear, i.uv + px * float2(-2,  0), 0).rgb);
    float3 e = lin(t0.SampleLevel(sLinear, i.uv, 0).rgb);
    float3 f = lin(t0.SampleLevel(sLinear, i.uv + px * float2( 2,  0), 0).rgb);
    float3 g = lin(t0.SampleLevel(sLinear, i.uv + px * float2(-2,  2), 0).rgb);
    float3 h = lin(t0.SampleLevel(sLinear, i.uv + px * float2( 0,  2), 0).rgb);
    float3 k = lin(t0.SampleLevel(sLinear, i.uv + px * float2( 2,  2), 0).rgb);
    float3 l = lin(t0.SampleLevel(sLinear, i.uv + px * float2(-1, -1), 0).rgb);
    float3 m = lin(t0.SampleLevel(sLinear, i.uv + px * float2( 1, -1), 0).rgb);
    float3 n = lin(t0.SampleLevel(sLinear, i.uv + px * float2(-1,  1), 0).rgb);
    float3 o = lin(t0.SampleLevel(sLinear, i.uv + px * float2( 1,  1), 0).rgb);
    float3 r = e * 0.125 + (a + c + g + k) * 0.03125 + (b + d + f + h) * 0.0625 + (l + m + n + o) * 0.125;
    return float4(r, 1.0);
}
float4 PSDown(V2P i) : SV_Target {
    float2 px = p0.xy;
    float3 a = t0.SampleLevel(sLinear, i.uv + px * float2(-2, -2), 0).rgb;
    float3 b = t0.SampleLevel(sLinear, i.uv + px * float2( 0, -2), 0).rgb;
    float3 c = t0.SampleLevel(sLinear, i.uv + px * float2( 2, -2), 0).rgb;
    float3 d = t0.SampleLevel(sLinear, i.uv + px * float2(-2,  0), 0).rgb;
    float3 e = t0.SampleLevel(sLinear, i.uv, 0).rgb;
    float3 f = t0.SampleLevel(sLinear, i.uv + px * float2( 2,  0), 0).rgb;
    float3 g = t0.SampleLevel(sLinear, i.uv + px * float2(-2,  2), 0).rgb;
    float3 h = t0.SampleLevel(sLinear, i.uv + px * float2( 0,  2), 0).rgb;
    float3 k = t0.SampleLevel(sLinear, i.uv + px * float2( 2,  2), 0).rgb;
    float3 l = t0.SampleLevel(sLinear, i.uv + px * float2(-1, -1), 0).rgb;
    float3 m = t0.SampleLevel(sLinear, i.uv + px * float2( 1, -1), 0).rgb;
    float3 n = t0.SampleLevel(sLinear, i.uv + px * float2(-1,  1), 0).rgb;
    float3 o = t0.SampleLevel(sLinear, i.uv + px * float2( 1,  1), 0).rgb;
    float3 r = e * 0.125 + (a + c + g + k) * 0.03125 + (b + d + f + h) * 0.0625 + (l + m + n + o) * 0.125;
    return float4(r, 1.0);
}

// ---- bloom: separable gaussian (Hysteria gaussian0/1: 9 taps via linear sampling) ----
static const float gw[3] = {0.2270270270, 0.3162162162, 0.0702702703};
static const float go[3] = {0.0, 1.3846153846, 3.2307692308};
float4 PSBlur(V2P i) : SV_Target {
    float2 dir = p0.xy;  // texel * axis
    float3 c = t0.SampleLevel(sLinear, i.uv, 0).rgb * gw[0];
    [unroll] for (int k = 1; k < 3; ++k) {
        c += t0.SampleLevel(sLinear, i.uv + dir * go[k], 0).rgb * gw[k];
        c += t0.SampleLevel(sLinear, i.uv - dir * go[k], 0).rgb * gw[k];
    }
    return float4(c, 1.0);
}

// ---- composite ----
float3 scene(float2 uv) { return lin(t0.SampleLevel(sLinear, uv, 0).rgb); }

float3 sceneCA(float2 uv) {
    float ca = p1.x;
    if (ca <= 0.0) return scene(uv);
    if (p1.y < 0.5) {
        // Cursed Fog: centeredCoord = (uv - .5) * .925 + .5; red at uv + (ab,ab)*d, blue at uv - (ab,ab)*d (GL uv, y up)
        float d = length((uv - 0.5) * 0.925);
        float2 o = float2(ca, -ca) * d;   // D3D uv has y down
        return float3(scene(uv + o).r, scene(uv).g, scene(uv - o).b);
    }
    // Insanity: caScale = (1/aspect, 1); four taps pulled toward / pushed from the centre
    float2 s = float2(1.0 / p2.y, 1.0);
    float3 c = scene(uv) * float3(0.0, 1.0, 0.0);
    c += scene(lerp(uv, 0.5, s * -ca)).rgb * float3(1.0, 0.0, 0.0);
    c += scene(lerp(uv, 0.5, s * -ca * 0.5)).rgb * float3(0.5, 0.5, 0.0);
    c += scene(lerp(uv, 0.5, s * ca * 0.5)).rgb * float3(0.0, 0.5, 0.5);
    c += scene(lerp(uv, 0.5, s * ca)).rgb * float3(0.0, 0.0, 1.0);
    return c / float3(1.5, 2.0, 1.5);
}

// AMD FidelityFX CAS (reference single-pass form, no scaling)
float3 cas(float2 uv, float sharp) {
    float2 px = p0.xy;
    float3 a = scene(uv + px * float2(-1, -1)), b = scene(uv + px * float2(0, -1)), c = scene(uv + px * float2(1, -1));
    float3 d = scene(uv + px * float2(-1,  0)), e = scene(uv),                      f = scene(uv + px * float2(1,  0));
    float3 g = scene(uv + px * float2(-1,  1)), h = scene(uv + px * float2(0,  1)), k = scene(uv + px * float2(1,  1));
    float3 mn = min(min(min(d, e), min(f, b)), h);
    float3 mn2 = min(mn, min(min(a, c), min(g, k)));
    mn += mn2;
    float3 mx = max(max(max(d, e), max(f, b)), h);
    float3 mx2 = max(mx, max(max(a, c), max(g, k)));
    mx += mx2;
    float3 amp = saturate(min(mn, 2.0 - mx) / max(mx, 1e-5));
    amp = sqrt(amp);
    float peak = -1.0 / lerp(8.0, 5.0, saturate(sharp));
    float3 w = amp * peak;
    float3 rcpW = 1.0 / (1.0 + 4.0 * w);
    return saturate((b * w + d * w + f * w + h * w + e) * rcpW);
}

// LyricsForge Director look, in display space (after bloom). Neutral constants (1,1,1,0 / 1,1,0,0 / -,0) = no-op.
// LyricsForge world light: the sky's colour and brightness fall on the world. There is no depth buffer here, so the
// horizon line decides: below it is ground, above it the sky (and trees, hills) get skyKeep of it; very bright
// pixels (the sky itself, highlights) keep more of themselves. Neutral (tint 1, amount 0, exposure 1, sat 1) = no-op.
float3 worldLight(float3 c, float2 uv) {
    if (d4.w <= 0.0 && abs(d3.z - 1.0) < 0.002 && abs(d3.y - 1.0) < 0.002) return c;
    float2 n  = uv * 2.0 - 1.0;
    float3 r  = float3(n.x * p2.y * p2.z, -n.y * p2.z, 1.0);
    float  up = (r.y * cos(d5.x) - r.z * sin(d5.x)) * rsqrt(dot(r, r));
    float  below = smoothstep(0.05, -0.12, up);
    float  l  = dot(c, float3(0.2126, 0.7152, 0.0722));
    float  w  = lerp(d3.w, 1.0, below) * (1.0 - 0.45 * smoothstep(0.62, 0.95, l) * (1.0 - below));
    float3 lit = c * lerp(float3(1.0, 1.0, 1.0), d4.xyz, saturate(d4.w)) * d3.z;
    float  ll = dot(lit, float3(0.2126, 0.7152, 0.0722));
    // sky light: a multiply alone can't make orange sand look purple under a purple sky (it only goes darker red), so
    // shadows and midtones are also recoloured toward the sky's hue at the same brightness - like ambient skylight
    float3 hue  = d4.xyz / max(dot(d4.xyz, float3(0.2126, 0.7152, 0.0722)), 0.05);
    float  dev  = max(abs(hue.r - 1.0), max(abs(hue.g - 1.0), abs(hue.b - 1.0)));
    float  amb  = saturate(d4.w) * 0.85 * (0.45 + 0.55 * (1.0 - smoothstep(0.12, 0.85, ll))) * smoothstep(0.02, 0.15, dev);
    lit = lerp(lit, ll * hue, min(amb, 0.42));   // light, not a filter: the ground keeps more than half its own colour
    ll  = dot(lit, float3(0.2126, 0.7152, 0.0722));
    lit = max(lerp(ll.xxx, lit, d3.y), 0.0);
    return lerp(c, saturate(lit), w);
}

float3 directorGrade(float3 c, float2 uv) {
    c = worldLight(c, uv);
    c = lerp(c, saturate(c * d0.xyz), d0.w);
    float l = dot(c, float3(0.2126, 0.7152, 0.0722));
    c = max(lerp(l.xxx, c, d1.x), 0.0);
    c = (c - 0.5) * d1.y + 0.5;
    float2 q = uv - 0.5;
    q.x *= p2.y;
    float v = smoothstep(0.4, 1.2, length(q));
    c *= 1.0 - d1.z * v;
    c += d2.xyz * d1.w * (1.0 - 0.4 * v);
    if (d2.w > 0.0) {
        float e  = min(uv.y, 1.0 - uv.y);
        float px = p0.y * 1.5;
        c *= lerp(0.08, 1.0, smoothstep(d2.w - px, d2.w + px, e));
    }
    return saturate(c);
}

float ign(float2 p) { return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715)))); }

// ---- Cyberspace's start-up: the set switches OFF and comes back ON (World FX, shaders/worldfx_atmos.hlsl cyTv -
// the same 1.5 s, drawn here on the finished frame so the hand and the HUD go into the line and the dark with the
// world; they used to stay on screen through the blackout, because the world pass runs before they are drawn).
//   0.00 - 0.16  off: picture -> line        0.45 - 0.58  on: dot -> line
//   0.16 - 0.28  line -> dot                 0.58 - 0.95  line -> picture
//   0.28 - 0.45  the dot fades, dark         0.95 - 1.50  settles
static float  gTvGain = 1.0, gTvScan = 0.0, gTvRoll = 0.0, gTvBlack = 0.0;
static float3 gTvOver = float3(0, 0, 0);
float2 tvUv(float2 uv) {
    float a = d5.y - 1.0;
    [branch] if (d5.y >= 1.0 && a < 1.5) {
        float2 size = 1.0 / p0.xy, px = uv * size, h = size * 0.5, d = px - h, r = px;
        float3 phos = float3(0.9, 0.95, 1.0) + d6.rgb * 0.6;
        float  lw = size.y * 0.0022;                                 // the line's half thickness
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
            float dt = exp(-dot(d, d) / pow(size.y * 0.010, 2.0)) * u * exp(-max(a - 0.28, 0.0) * 16.0);
            gTvOver = phos * (ln * 1.8 + dt * 2.2 + exp(-length(d) / (size.y * 0.05)) * 0.25 * dt);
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
            gTvRoll = exp(-pow((px.y / size.y - (u * 1.4 - 0.2)) / 0.07, 2.0)) * 0.10 * (1.0 - u);
            r.y = clamp(px.y + sin(a * 46.0) * size.y * 0.0035 * k, 0.5, size.y - 0.5);
        }
        uv = r / size;
    }
    return uv;
}
float3 tvOut(float3 o, float2 px) {   // o: the finished pixel (as it is shown)
    float h = 1.0 / p0.y;
    if (gTvBlack > 0.5) o = 0;
    o *= gTvGain * (1.0 - gTvScan * (0.5 + 0.5 * sin(px.y * 3.14159265 * 2.0 / max(3.0, h / 360.0))));
    return o + gTvOver + gTvRoll;
}

float4 PSComposite(V2P i) : SV_Target {
    float2 uv = tvUv(i.uv);
    float3 col;
    float mb = p1.w;
    if (mb > 0.0) {
        // Cursed Fog MotionBlur(): currentPosition - previousPosition in NDC, velocity/(1+|v|)*strength*0.02,
        // start at uv - v*(3.5 + dither), 9 samples stepping +v
        float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
        float tany = p2.z, tanx = tany * p2.y;
        float3 d  = float3(ndc.x * tanx, ndc.y * tany, 1.0);
        float3 dp = float3(dot(m0.xyz, d), dot(m1.xyz, d), dot(m2.xyz, d));
        float2 prev = dp.z > 1e-3 ? float2(dp.x / dp.z / tanx, dp.y / dp.z / tany) : ndc;
        float2 v = ndc - prev;
        v = v / (1.0 + length(v)) * mb * 0.02;
        v.y = -v.y;  // NDC y up -> uv y down
        float dither = ign(i.pos.xy + p2.x * 5.588238);
        float2 c = uv - v * (3.5 + dither);
        float2 lim = 2.0 * p0.xy;
        col = 0.0;
        [loop] for (int k = 0; k < 9; ++k, c += v) col += sceneCA(clamp(c, lim, 1.0 - lim));
        col /= 9.0;
    } else if (p1.z > 0.0) {
        col = cas(uv, p1.z);
    } else {
        col = sceneCA(uv);
    }
    if (d3.x > 0.0) { // LyricsForge Showcase focus: mix toward the blurred tiles away from the middle
        float2 q = uv - float2(0.5, 0.47);
        q.x *= p2.y * 0.8;
        float k = smoothstep(0.18, 0.62, length(q)) * d3.x;
        float3 soft = t3.SampleLevel(sLinear, uv, 0).rgb * 0.6 + t4.SampleLevel(sLinear, uv, 0).rgb * 0.4;
        col = lerp(col, soft, k);
    }
    if (p0.z > 0.0) {
        // Hysteria get_bloom(): average of the tiles (radius 1 -> equal weights), scene = mix(scene, bloom, 0.12*I)
        int n = clamp(int(p0.w), 1, 6);
        float3 b = t2.SampleLevel(sLinear, uv, 0).rgb;
        if (n > 1) b += t3.SampleLevel(sLinear, uv, 0).rgb;
        if (n > 2) b += t4.SampleLevel(sLinear, uv, 0).rgb;
        if (n > 3) b += t5.SampleLevel(sLinear, uv, 0).rgb;
        if (n > 4) b += t6.SampleLevel(sLinear, uv, 0).rgb;
        if (n > 5) b += t7.SampleLevel(sLinear, uv, 0).rgb;
        b /= float(n);
        // [LyricsForge] was lerp(col, b, mix): every dark pixel was pulled toward the screen-wide blur, so a burst of bright
        // letters lifted the whole dark floor at once (strobing on fast songs at night). Now the glow only lifts a pixel
        // where the blur itself is bright (near the light), and highlights still soften toward it as before.
        float3 dlt = b - col;
        float  bl  = dot(b, float3(0.2126, 0.7152, 0.0722));
        col += (max(dlt, 0.0) * smoothstep(0.30, 0.80, bl) + min(dlt, 0.0)) * p0.z;
    }
    float3 o = p2.w > 0.5 ? toSrgb(col) : saturate(col);
    o = directorGrade(o, i.uv);
    [branch] if (d5.y >= 1.0 && d5.y - 1.0 < 1.5) o = tvOut(o, i.pos.xy);
    return float4(o, 1.0);
}
