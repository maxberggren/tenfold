#version 440
// The world: six raymarched signed-distance worlds, morphing into each other
// as `world` slides between them.
//
//   0 city       a canyon of towers, one lane per part each side of the
//                road, as tall as its part is loud, its windows lit by its
//                notes: the arrangement as a skyline
//   1 tunnel     a twisting tube of hashed panels (the classic demo tunnel,
//                carved rather than textured)
//   2 crystal    a field of kaleidoscopic IFS crystals (Knighty's KIFS:
//                abs-folds and rotations, the rotations from the chord)
//   3 sponge     the halls of an endless Menger sponge, leaning and staggered
//   4 lattice    a twisted gyroid lattice, opened round the flight path
//   5 flow       layered, laminated sculptural ribbons building and flowing
//                from side to side under painterly studio light
//
// Two worlds blend by mixing their distances (a morph, not a crossfade).
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 res;    // width, height (pixels), time (s), beat
    vec4 drums;  // kick, snare, hat, perc (envelopes)
    vec4 drums2; // sub (808), snares counted, kicks counted, master level
    vec4 bass;   // level, pitch, filter, envelope
    vec4 chord;  // hue, change flash, level, tones
    vec4 lead;   // level, pitch, brightness, bend
    vec4 arp;    // envelope, pitch, note flash, notes a second
    vec4 atmos;  // level, swell, halo, tone
    vec4 fx;     // build, drop flash, sweep, wash
    vec4 vocal;  // level, pitch, clarity, loops
    vec4 levels0; // drums, bass, chords, lead levels
    vec4 levels1; // arp, atmos, fx, vocal levels
    vec4 morph0; // world, fold, symmetry, seed
    vec4 morph1; // yaw, pitch, roll, zoom
    vec4 morph2; // distance flown, warp (inversion), hue turn, chaos
    vec4 morph3; // march steps, glow, flight speed (units a second), fingers down
    vec4 n0;     // notes, newest first: age (s), pitch, velocity, kind (0 arp, 1 lead)
    vec4 n1;
    vec4 n2;
    vec4 n3;
    vec4 f0;     // first four fingers: x, y (0..1, y up), pressure, alive
    vec4 f1;
    vec4 f2;
    vec4 f3;
    vec4 fh0;    // first four fingers' colour turns
    vec4 pal;    // persistent colour offsets from swatches 1..4 (backdrop, shadows, midtones, highlights)
} ubuf;

#define PI 3.14159265
#define TAU 6.2831853
#define K_WORLDS 6.0

mat2 rot(float a) {
    float c = cos(a), s = sin(a);
    return mat2(c, s, -s, c);
}

float hash1(float n) { return fract(sin(n) * 43758.5453); }
float hash2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float hash3(vec3 p) { return fract(sin(dot(p, vec3(127.1, 311.7, 74.7))) * 43758.5453); }

// Smooth minimum for organic sculptural unions.
float smin(float a, float b, float k, out float h) {
    h = clamp(0.5 + 0.5 * (b - a) / k, 0.0, 1.0);
    return mix(b, a, h) - k * h * (1.0 - h);
}

// Perceptually balanced hue rotation around the neutral grey axis.
vec3 hueShift(vec3 col, float turns) {
    float a = turns * TAU;
    vec3 k = vec3(0.57735);
    float c = cos(a), s = sin(a);
    return clamp(col * c + cross(k, col) * s + k * dot(k, col) * (1.0 - c), 0.0, 1.5);
}

// Inigo Quilez's cosine palette, turned by the chord's hue: t near 0 is the
// chord's colour, t = 0.5 its complement.
vec3 palette(float t) {
    float h = ubuf.chord.x + ubuf.morph2.z;
    return 0.5 + 0.5 * cos(TAU * (vec3(0.0, 0.33, 0.67) + t + h));
}

// The parts' own phosphors (the page colours).
#define C_DRUMS vec3(1.0, 0.54, 0.12)
#define C_BASS vec3(1.0, 0.31, 0.85)
#define C_CHORDS vec3(0.18, 0.9, 1.0)
#define C_LEAD vec3(1.0, 0.69, 0.0)
#define C_ARP vec3(0.22, 1.0, 0.53)
#define C_ATMOS vec3(0.66, 0.55, 1.0)
#define C_FX vec3(1.0, 0.25, 0.21)
#define C_VOCAL vec3(1.0, 0.48, 0.72)

float level(float lane) {
    if (lane < 0.5) return ubuf.levels0.x;
    if (lane < 1.5) return ubuf.levels0.y;
    if (lane < 2.5) return ubuf.levels0.z;
    if (lane < 3.5) return ubuf.levels0.w;
    if (lane < 4.5) return ubuf.levels1.x;
    if (lane < 5.5) return ubuf.levels1.y;
    if (lane < 6.5) return ubuf.levels1.z;
    return ubuf.levels1.w;
}

vec3 laneColour(float lane) {
    if (lane < 0.5) return C_DRUMS;
    if (lane < 1.5) return C_BASS;
    if (lane < 2.5) return C_CHORDS;
    if (lane < 3.5) return C_LEAD;
    if (lane < 4.5) return C_ARP;
    if (lane < 5.5) return C_ATMOS;
    if (lane < 6.5) return C_FX;
    return C_VOCAL;
}

// The kaleidoscope: space folded round the flight axis into n wedges.
vec3 kaleido(vec3 p) {
    float s = ubuf.morph0.z;
    if (s < 0.05) return p;
    float n = s < 0.3 ? 3.0 : s < 0.5 ? 4.0 : s < 0.7 ? 6.0 : s < 0.9 ? 8.0 : 12.0;
    float a = atan(p.y, p.x);
    float seg = TAU / n;
    a = mod(a + seg * 0.5, seg) - seg * 0.5;
    a = abs(a);
    float r = length(p.xy);
    return vec3(r * cos(a), r * sin(a), p.z);
}

// --- the worlds -----------------------------------------------------------------
// Each returns a distance, and in trap a number 0..1 that shades the hit.

float city(vec3 p, out float trap) {
    float seed = ubuf.morph0.w;
    vec2 id = floor(p.xz);
    vec2 f = fract(p.xz) - 0.5;
    // Lanes out from the road: one per part, both sides.
    float lane = clamp(floor(abs(p.x)) - 1.0, 0.0, 7.0);
    float road = step(abs(p.x), 1.0);
    float lv = level(lane);
    float h = 0.15 + 1.4 * ubuf.morph0.y * hash2(id + floor(seed * 2.0)) + 2.2 * lv;
    // The bass lifts the whole skyline; the kick ripples down the street.
    h += 0.9 * ubuf.bass.w + 0.25 * ubuf.drums.x * sin(id.y * 0.8 - ubuf.res.z * 4.0);
    h *= 1.0 - road;
    vec2 b = abs(f) - vec2(0.38);
    float box2 = length(max(b, 0.0)) + min(max(b.x, b.y), 0.0);
    float floorY = -1.6;
    float ceilY = 1.6 + 0.8 * ubuf.morph0.y;
    float lower = max(box2, p.y - (floorY + h));
    float upper = max(box2, (ceilY - h * 0.6) - p.y);
    float d = min(lower, upper);
    d = min(d, p.y - floorY + 0.02);
    d = min(d, ceilY + 0.6 - p.y);
    // Never step past the cell: the next one may be taller.
    vec2 edge = 0.5 - abs(f);
    d = min(d, max(min(edge.x, edge.y), 0.0) + 0.05);
    trap = (lane + 0.5) / 8.0;
    return d;
}

float tunnel(vec3 p, out float trap) {
    float seed = ubuf.morph0.w;
    p.xy = rot(p.z * (0.06 + 0.05 * sin(seed))) * p.xy;
    float r = length(p.xy);
    float a = atan(p.y, p.x);
    float R = 2.4;
    // Panels on the wall: cells round and along the tube, each pushed in by
    // its own hash, more and deeper as the hand folds.
    float n = 10.0 + floor(ubuf.morph0.y * 14.0);
    vec2 cell = vec2(a / TAU * n, p.z * 0.9);
    vec2 id = floor(cell);
    vec2 f = fract(cell) - 0.5;
    float h = hash2(id + floor(seed * 3.0));
    // Hats gently breathe the panels deeper.
    float inset = 0.12 + (0.55 * ubuf.morph0.y + 0.2 * ubuf.drums.z) * h;
    float panel = smoothstep(0.42, 0.36, max(abs(f.x), abs(f.y)));
    trap = h;
    return (R - r - inset * panel) * 0.6;
}

float crystal(vec3 p, out float trap) {
    float seed = ubuf.morph0.w;
    p.z = mod(p.z, 6.0) - 3.0;
    p.xy = mod(p.xy, 6.0) - 3.0;
    p *= 0.42;
    float a1 = 0.45 * sin(ubuf.chord.x * TAU + seed * 0.31);
    float a2 = 0.3 * sin(seed * 0.17 + ubuf.morph0.y * 2.0);
    mat2 r1 = rot(a1);
    mat2 r2 = rot(a2);
    float sc = 1.9 + 0.5 * ubuf.morph0.y;
    vec3 off = vec3(1.0, 0.8 + 0.3 * sin(seed), 0.6);
    float s = 1.0;
    float t = 0.0;
    for (int i = 0; i < 3; i++) {
        p = abs(p);
        if (p.x < p.y) p.xy = p.yx;
        if (p.x < p.z) p.xz = p.zx;
        if (p.y < p.z) p.yz = p.zy;
        p.xy = r1 * p.xy;
        p.yz = r2 * p.yz;
        p = p * sc - off * (sc - 1.0);
        s *= sc;
        t += length(p) * 0.05;
    }
    trap = fract(t);
    float oct = (abs(p.x) + abs(p.y) + abs(p.z) - 1.6) * 0.57735;
    return oct / s / 0.42;
}

float sponge(vec3 p, out float trap) {
    float seed = ubuf.morph0.w;
    float k = 0.32;
    p *= k;
    float d = -1.0;
    float s = 1.0;
    float t = 0.0;
    mat2 r = rot(0.12 * sin(seed * 0.9));
    for (int m = 0; m < 4; m++) {
        vec3 a = mod(p * s + vec3(0.0, 0.0, (0.3 * ubuf.morph0.y + 0.2 * ubuf.bass.w) * float(m)), 2.0) - 1.0;
        s *= 3.0;
        vec3 q = abs(1.0 - 3.0 * abs(a));
        float da = max(q.x, q.y), db = max(q.y, q.z), dc = max(q.z, q.x);
        float c = (min(da, min(db, dc)) - 1.0) / s;
        if (c > d) {
            d = c;
            t = float(m) / 3.0;
        }
        p.xy = r * p.xy;
    }
    trap = t;
    return d / k;
}

float lattice(vec3 p, out float trap) {
    float seed = ubuf.morph0.w;
    p.xy = rot(p.z * (0.12 + 0.1 * ubuf.morph0.y) + seed) * p.xy;
    float sc = 1.1 + 1.6 * ubuf.morph0.y + 0.2 * sin(seed * 1.3);
    vec3 q = p * sc;
    float g = abs(dot(sin(q), cos(q.yzx))) - 0.18;
    trap = fract(dot(floor(q / PI), vec3(0.13, 0.27, 0.41)));
    return g / sc * 0.6;
}

// One sculptural laminated ribbon sweeping from side to side.
float flowRibbon(vec3 q, float idx, float drift, float seed, float fold, float warp, float twist, float swell,
                 float melody, out float localTrap) {
    float sPhase = seed * (0.67 + 0.39 * idx) + idx * 2.17;
    // Side-to-side currents at parallax speeds so layers weave past each other.
    float speed = idx < 0.5 ? 0.88 : (idx < 1.5 ? -0.58 : 0.42);
    float u = q.x * (0.78 + 0.16 * idx) + drift * speed + sPhase;

    // Sweeping 3D spline centerline across the viewport.
    float ampY = (0.78 + 0.48 * warp + 0.22 * swell) * (1.0 - 0.1 * idx);
    float cy = ampY * sin(u * (0.58 + 0.16 * sin(sPhase)) + sin(u * 0.26 + sPhase) * (0.85 + 0.9 * warp)) +
               0.36 * cos(u * 1.08 - sPhase * 0.7) * (0.45 + 0.55 * warp) + (idx - 1.0) * 0.46 + melody * (1.0 - 0.3 * idx);
    float cz = (idx - 1.0) * 1.12 + (0.72 + 0.36 * warp) * cos(u * (0.44 + 0.15 * cos(sPhase)) + sPhase * 0.55) +
               0.28 * sin(u * 0.88 + idx * 1.8);

    vec2 d = q.yz - vec2(cy, cz);
    // Helical ribbon roll along the horizontal sweep.
    float rollA = u * (0.48 + 0.62 * fold) + twist * (0.75 + 0.2 * idx) + sin(u * 0.42 + sPhase) * (1.05 + 0.75 * warp);
    vec2 lr = rot(rollA) * d;

    // Cupped, billowing sculptural cross-section that pinches and widens along the curve.
    vec2 cr = lr;
    cr.y -= (0.18 + 0.26 * fold) * cr.x * cr.x;
    float breath = 0.78 + 0.34 * sin(u * 0.76 + sPhase * 1.3) + 0.16 * cos(u * 1.45 - sPhase) + 0.14 * swell;
    float halfW = (0.64 + 0.38 * fold) * breath;
    float thick = (0.13 + 0.08 * (1.0 - fold) + 0.04 * swell) * breath;

    // Rhythmic scalloped flutes along the sculptural crest.
    float ang = atan(cr.y, cr.x);
    float lobes = 3.0 + floor(3.0 * fract(seed * 0.37 + idx * 0.31));
    float flutes = (0.032 + 0.065 * fold) * sin(ang * lobes + u * 1.35 + sPhase);
    vec2 b = abs(cr) - vec2(halfW, thick);
    float sd = length(max(b, 0.0)) + min(max(b.x, b.y), 0.0) - 0.115 + flutes;

    // Fine laminated slit-scan slices stepped along the sweep direction:
    // silky, closely stacked sculptural laminae catching key & shadow light.
    float sliceFreq = 26.0 + 28.0 * fold + 6.0 * sin(seed * 0.53 + idx);
    float sWave = u * sliceFreq + cr.x * (2.6 + 3.0 * warp) + 0.45 * cr.y;
    float lam = sin(sWave) + 0.24 * sin(2.0 * sWave - 0.5);
    float lamDepth = (0.0085 + 0.013 * fold) * smoothstep(0.0, 0.45, breath);
    sd -= lamDepth * lam;

    localTrap = clamp(0.5 + 0.34 * (cr.x / max(halfW, 0.2)) + 0.16 * lam + 0.08 * idx, 0.0, 1.0);
    return sd;
}

// Finger sculpting helper: bends and swells the flowing sculpture under each active finger.
vec3 fingerSculpt(vec3 q, vec4 f, float aspect) {
    if (f.w <= 0.001) return q;
    vec2 fc = (f.xy - 0.5) * vec2(aspect, 1.0) * 4.8;
    vec2 d = q.xy - fc;
    float r2 = dot(d, d) + q.z * q.z * 0.35;
    float w = f.w * (0.35 + 0.85 * f.z) * exp(-r2 * 0.45);
    q.xy -= d * 0.22 * w;
    q.yz = rot(w * 0.65) * q.yz;
    q.z -= 0.45 * w;
    return q;
}

float flowWorld(vec3 p, out float trap) {
    // Camera-relative studio frame so it glides smoothly side to side instead of rushing at the lens.
    vec3 r = p - vec3(0.0, 0.0, ubuf.morph2.x);
    r = kaleido(r);
    float aspect = ubuf.res.x / max(ubuf.res.y, 1.0);
    float zScale = exp2(-ubuf.morph1.w * 0.55);
    vec3 q = vec3(r.x, r.y, r.z - 5.45) * zScale;

    // Live tactile sculpting with the first four fingers.
    q = fingerSculpt(q, ubuf.f0, aspect);
    q = fingerSculpt(q, ubuf.f1, aspect);
    q = fingerSculpt(q, ubuf.f2, aspect);
    q = fingerSculpt(q, ubuf.f3, aspect);

    float drift = ubuf.morph2.x * 0.42;
    float seed = ubuf.morph0.w;
    float fold = ubuf.morph0.y;
    float warp = ubuf.morph2.y;
    float twist = ubuf.morph1.z;
    float swell = 0.16 * ubuf.bass.w + 0.09 * ubuf.drums.x + 0.14 * ubuf.atmos.y;
    float melody = 0.22 * ubuf.lead.x * sin(q.x * 1.9 + ubuf.lead.y * 6.0) +
                   0.14 * ubuf.vocal.x * cos(q.x * 2.4 - ubuf.vocal.y * 5.0);

    float t0, t1, t2;
    float d0 = flowRibbon(q, 0.0, drift, seed, fold, warp, twist, swell, melody, t0);
    float d1 = flowRibbon(q, 1.0, drift, seed, fold, warp, twist, swell, melody, t1);
    float d2 = flowRibbon(q, 2.0, drift, seed, fold, warp, twist, swell, melody, t2);

    float h01, h12;
    float d = smin(d0, d1, 0.34, h01);
    float t = mix(t1, t0, h01);
    d = smin(d, d2, 0.38, h12);
    trap = mix(t2, t, h12);
    return (d / zScale) * mix(0.46, 0.32, fold);
}

float world(int w, vec3 p, out float trap) {
    if (w == 0) return city(p, trap);
    if (w == 1) return tunnel(p, trap);
    if (w == 2) return crystal(p, trap);
    if (w == 3) return sponge(p, trap);
    return lattice(p, trap);
}

// --- space, bent ------------------------------------------------------------------

// Bends space; returns how much it stretched there, so the march steps short.
float bend(inout vec3 q) {
    float stretch = 1.0;
    // The roll twists space along the path, not just the camera.
    q.xy = rot(q.z * 0.05 * clamp(ubuf.morph1.z, -3.0, 3.0)) * q.xy;
    stretch *= 1.0 / (1.0 + 0.1 * abs(clamp(ubuf.morph1.z, -3.0, 3.0)));
    // Gentle musical breathing instead of harsh jumps.
    q.xy *= 1.0 + 0.18 * ubuf.drums.x * ubuf.drums.x;
    float slab = floor(q.z * 1.3);
    float jump = step(0.65, hash1(slab + ubuf.drums2.y * 7.31));
    q.xy += jump * ubuf.drums.y * 0.09 * (vec2(hash1(slab * 3.1), hash1(slab * 5.7)) - 0.5);
    // Two fingers' pinch scales the world itself.
    float s = exp2(-ubuf.morph1.w);
    q *= s;
    stretch /= s;
    // Four fingers' warp: space inverted in a sphere a few steps ahead.
    float w = smoothstep(0.3, 1.0, ubuf.morph2.y);
    if (w > 0.002) {
        vec3 c = vec3(0.0, 0.0, ubuf.morph2.x * s + 3.5);
        vec3 dq = q - c;
        float r2 = max(dot(dq, dq), 0.05);
        float R2 = 6.0;
        q = mix(q, c + dq * (R2 / r2), w);
        stretch *= mix(1.0, min(r2 / R2, R2 / r2), w) * 0.75;
    }
    // The bass swells space smoothly.
    float f = 0.7 + 2.2 * ubuf.bass.y;
    q += 0.14 * (ubuf.bass.w + ubuf.drums2.x) * sin(q.zxy * f + ubuf.res.z * 1.4);
    return stretch;
}

float map(vec3 p, out float trap) {
    float w = ubuf.morph0.x;
    int w0 = int(floor(w));
    int w1 = int(mod(floor(w) + 1.0, K_WORLDS));
    float u = smoothstep(0.0, 1.0, fract(w));
    float flowW = (w0 == 5 ? (1.0 - u) : 0.0) + (w1 == 5 ? u : 0.0);

    float d0 = 0.0, t0 = 0.0;
    float d1 = 0.0, t1 = 0.0;
    bool needStd = (w0 < 5) || (u > 0.002 && w1 < 5);
    vec3 q = p;
    float stretch = 1.0;
    if (needStd) {
        q = kaleido(p);
        stretch = bend(q);
    }
    if (w0 == 5) {
        d0 = flowWorld(p, t0);
    } else {
        d0 = world(w0, q, t0) * stretch * (1.0 - 0.14 * ubuf.drums.y);
    }
    if (u > 0.002) {
        if (w1 == 5) {
            d1 = flowWorld(p, t1);
        } else {
            d1 = world(w1, q, t1) * stretch * (1.0 - 0.14 * ubuf.drums.y);
        }
        d0 = mix(d0, d1, u);
        t0 = mix(t0, t1, u);
    }
    trap = t0;
    // Keep the flight path open in tunnel worlds, but let FLOW sweep right across the centre.
    float hole = mix(0.55 - length(p.xy), -10.0, flowW);
    return max(d0, hole);
}

vec3 normalAt(vec3 p) {
    vec2 e = vec2(0.0025, -0.0025);
    float t;
    return normalize(e.xyy * map(p + e.xyy, t) + e.yyx * map(p + e.yyx, t) + e.yxy * map(p + e.yxy, t) +
                     e.xxx * map(p + e.xxx, t));
}

// Five steps out along the normal: how buried the point is.
float occlusion(vec3 p, vec3 n) {
    float o = 0.0, w = 1.0, t;
    for (int i = 1; i <= 5; i++) {
        float h = 0.07 * float(i);
        o += w * (h - map(p + n * h, t));
        w *= 0.6;
    }
    return clamp(1.0 - 2.6 * o, 0.0, 1.0);
}

// Soft 3D studio light cast by a finger in its own palette colour.
vec3 fingerLight(vec3 p, vec3 n, vec3 ro, vec4 f, float fh, float aspect, float strength) {
    if (f.w <= 0.001) return vec3(0.0);
    vec3 lpos = ro + vec3((f.xy - 0.5) * vec2(aspect, 1.0) * 4.2, 2.2);
    vec3 ld = lpos - p;
    float d2 = dot(ld, ld);
    float diff = 0.35 + 0.65 * max(dot(n, normalize(ld)), 0.0);
    vec3 col = palette(0.6 + fh);
    return col * diff * f.w * (0.45 + 0.9 * f.z) * strength / (1.0 + 0.32 * d2);
}

// The lead's ribbon: where it crosses the plane at depth z.
vec2 ribbon(float z, float time) {
    float swing = 0.5 + 1.6 * ubuf.lead.y;
    return vec2(swing * sin(z * (0.3 + 0.4 * ubuf.lead.y) + time * 0.6) + (ubuf.lead.y - 0.5) * 1.6,
                (ubuf.lead.y - 0.5) * 2.4 + (0.15 + 0.4 * abs(ubuf.lead.w)) * sin(z * 1.4 + time * 1.8));
}

// An arp note's orb: placed ahead when it played, then left behind as the
// camera flies on (age seconds at its speed).
vec3 orb(vec4 n, float camZ) {
    float x = (n.y - 0.5) * 3.2;
    float y = 0.9 * sin(n.y * 23.0 + n.z * 7.0);
    return vec3(x, y, camZ + 4.0 - n.x * ubuf.morph3.z);
}

float orbOn(vec4 n) { return n.w < 0.5 ? n.z * max(0.0, 1.0 - n.x / 1.6) : 0.0; }

void main() {
    vec2 uv = qt_TexCoord0;
    float aspect = ubuf.res.x / max(ubuf.res.y, 1.0);
    vec2 sp = (uv - 0.5) * vec2(aspect, -1.0);
    float time = ubuf.res.z;

    float w = ubuf.morph0.x;
    int w0 = int(floor(w));
    int w1 = int(mod(floor(w) + 1.0, K_WORLDS));
    float wu = smoothstep(0.0, 1.0, fract(w));
    float flowW = (w0 == 5 ? (1.0 - wu) : 0.0) + (w1 == 5 ? wu : 0.0);
    float cityW = (w0 == 0 ? (1.0 - wu) : 0.0) + (w1 == 0 ? wu : 0.0);
    float crystalW = (w0 == 2 ? (1.0 - wu) : 0.0) + (w1 == 2 ? wu : 0.0);
    float spongeW = (w0 == 3 ? (1.0 - wu) : 0.0) + (w1 == 3 ? wu : 0.0);

    // Smooth camera: gentle kick breathing and smooth build sway (no jittery random shake).
    float kick = ubuf.drums.x;
    float build = ubuf.fx.x;
    vec3 ro = vec3(0.0, 0.0, ubuf.morph2.x);
    vec2 sway = build * build * 0.015 * (1.0 - 0.7 * flowW) * vec2(sin(time * 7.3), cos(time * 5.9));
    float fov = 1.15 - (0.16 * kick - 0.18 * build) * (1.0 - 0.75 * flowW) + 0.18 * flowW;
    vec3 rd = normalize(vec3(sp + sway, fov));
    rd.xy = rot(ubuf.morph1.z * (1.0 - 0.65 * flowW)) * rd.xy;
    rd.yz = rot(ubuf.morph1.y * 0.55) * rd.yz;
    rd.xz = rot(ubuf.morph1.x * 0.7) * rd.xz;

    vec3 leadPos = vec3(ribbon(ro.z + 3.0, time), ro.z + 3.0);
    vec3 o0 = orb(ubuf.n0, ro.z), o1 = orb(ubuf.n1, ro.z), o2 = orb(ubuf.n2, ro.z), o3 = orb(ubuf.n3, ro.z);
    float e0 = orbOn(ubuf.n0), e1 = orbOn(ubuf.n1), e2 = orbOn(ubuf.n2), e3 = orbOn(ubuf.n3);

    float focus = 1.0 + 2.4 * (1.0 - ubuf.lead.x);
    float bubble = smoothstep(0.3, 1.0, ubuf.morph2.y) * (1.0 - flowW);
    vec3 bubbleC = vec3(0.0, 0.0, ro.z + 3.5 * exp2(ubuf.morph1.w));
    vec3 hue = palette(0.17 * ubuf.morph0.x + ubuf.pal.x);
    vec3 complement = mix(palette(0.17 * ubuf.morph0.x + 0.42 + ubuf.pal.y), vec3(0.75), 0.45);

    float t = 0.05;
    float glow = 0.0;
    vec3 emit = vec3(0.0);
    float trap = 0.0;
    bool hit = false;
    int steps = int(ubuf.morph3.x);
    float maxDist = mix(40.0, 14.0, flowW);
    for (int i = 0; i < 160; i++) {
        if (i >= steps) break;
        vec3 p = ro + rd * t;
        float d = map(p, trap);
        if (flowW < 0.99) {
            glow += exp(-max(d, 0.0) * 65.0) * 0.005 * (1.0 - flowW);
            vec2 wob = 0.18 * vec2(sin(p.z * (2.0 + 6.0 * ubuf.vocal.y) + time * 2.5), cos(p.z * 1.7 + time * 1.8));
            float fil = length(p.xy - wob) - 0.01 - 0.05 * ubuf.vocal.x;
            emit += C_VOCAL * ubuf.vocal.x * exp(-max(fil, 0.0) * 30.0) * 0.18 * focus * (1.0 - flowW);
            emit += C_ARP * (e0 * exp(-length(p - o0) * 22.0) + e1 * exp(-length(p - o1) * 22.0) +
                             e2 * exp(-length(p - o2) * 22.0) + e3 * exp(-length(p - o3) * 22.0)) * 1.6 * focus * (1.0 - flowW);
            emit += complement * bubble * exp(-length(p - bubbleC) * 3.0) * 0.04;
        }
        if (d < 0.0018 * t) {
            hit = true;
            break;
        }
        t += d;
        if (t > maxDist) break;
    }

    float harmony = clamp(ubuf.levels0.y + ubuf.levels0.z + ubuf.levels1.y + 0.6 * ubuf.levels0.w + 0.5 * ubuf.levels1.x +
                          ubuf.levels1.w, 0.0, 1.0);
    float ambient = 0.28 + 0.72 * harmony;

    // Painterly studio palette for FLOW (vermilion / royal indigo / warm apricot / porcelain cream
    // at default A-minor + hue 0). Global hue (2-finger sideways / H) rotates all four together,
    // while swatches 1..4 (pal.xyzw) and 4-finger horizontal split colour each zone independently.
    float flowHue = ubuf.morph2.z + (ubuf.chord.x - 0.25) * 0.22;
    float bgHue = flowHue + ubuf.pal.x;
    vec3 bgTop = hueShift(vec3(0.42, 0.09, 0.08), bgHue);
    vec3 bgLow = hueShift(vec3(0.98, 0.23, 0.15), bgHue);
    float bgGrad = smoothstep(-0.55, 0.55, -sp.y + 0.14 * sin(sp.x * 1.1 + time * 0.15));
    float bgGlow = exp(-dot(sp - vec2(0.0, -0.18), sp - vec2(0.0, -0.18)) * 1.0);
    vec3 flowBg = mix(bgTop, bgLow, clamp(bgGrad * 0.78 + bgGlow * 0.34, 0.0, 1.0));

    vec3 fogColStd = complement * 0.015 * ambient + C_ATMOS * (0.04 * ubuf.atmos.x + 0.18 * ubuf.atmos.y);
    vec3 fogCol = mix(fogColStd, flowBg, flowW);

    vec3 col = fogCol;
    if (hit) {
        vec3 p = ro + rd * t;
        vec3 n = normalAt(p);
        float ao = occlusion(p, n);

        // --- Standard worlds (0..4) shading ---
        vec3 stdCol = vec3(0.0);
        if (flowW < 0.999) {
            vec3 base = mix(hue * hue, hue, 0.5) * (0.1 + 0.16 * trap);
            float lane = clamp(floor(abs(p.x)) - 1.0, 0.0, 7.0);
            float side = 1.0 - abs(n.y);
            float inLane = cityW * step(1.0, abs(p.x));
            vec3 l1 = normalize(ro + vec3(0.0, 0.6, 0.0) - p);
            vec3 l3 = normalize(vec3(0.4, 0.8, 0.3));
            vec3 refl = reflect(rd, n);
            float dif = max(dot(n, l1), 0.0);
            float dif3 = max(dot(n, l3), 0.0);
            float spec = pow(max(dot(refl, l1), 0.0), 32.0);
            float fres = pow(1.0 - max(dot(n, -rd), 0.0), 4.0);
            float fall = exp(-t * 0.05);
            stdCol = base * (0.08 * ao * ao + (1.2 * dif + 0.45 * dif3) * ao) * ambient * fall;
            float shade = ao * fall;
            stdCol += complement * complement * 0.05 * (1.0 - ao) * ambient;
            stdCol += hue * spec * (0.25 + 1.8 * crystalW) * ambient * shade;
            stdCol += complement * fres * crystalW * 0.75 * ambient;
            stdCol += complement * fres * (0.32 * ambient + 0.6 * ubuf.chord.y) * ao;
            stdCol += C_LEAD * fres * 0.25 * ubuf.lead.x * ao;
            stdCol = mix(stdCol, complement * complement * 0.3 * ambient * ao, spongeW * step(0.6, trap));
            vec3 ld = leadPos - p;
            stdCol += C_LEAD * max(dot(n, normalize(ld)), 0.0) / (1.0 + 2.0 * dot(ld, ld)) * ubuf.lead.x *
                      (2.6 + 3.2 * ubuf.lead.z);
            vec3 a0 = o0 - p, a1 = o1 - p, a2 = o2 - p, a3 = o3 - p;
            stdCol += C_ARP * (e0 * max(dot(n, normalize(a0)), 0.0) / (0.05 + 12.0 * dot(a0, a0)) +
                               e1 * max(dot(n, normalize(a1)), 0.0) / (0.05 + 12.0 * dot(a1, a1)) +
                               e2 * max(dot(n, normalize(a2)), 0.0) / (0.05 + 12.0 * dot(a2, a2)) +
                               e3 * max(dot(n, normalize(a3)), 0.0) / (0.05 + 12.0 * dot(a3, a3))) * 1.3;
            // Direct coloured studio lighting from the first four fingers.
            stdCol += (fingerLight(p, n, ro, ubuf.f0, ubuf.fh0.x, aspect, 0.55) +
                       fingerLight(p, n, ro, ubuf.f1, ubuf.fh0.y, aspect, 0.45) +
                       fingerLight(p, n, ro, ubuf.f2, ubuf.fh0.z, aspect, 0.35) +
                       fingerLight(p, n, ro, ubuf.f3, ubuf.fh0.w, aspect, 0.3)) * ao;
            // City windows and road streaks.
            vec2 win = fract(vec2(p.z * 6.0 + p.x * 6.0, p.y * 5.0));
            float lit = step(0.35, win.x) * step(0.4, win.y) * step(0.45, hash3(floor(p * vec3(6.0, 5.0, 6.0))));
            stdCol += laneColour(lane) * lit * side * (0.04 + 1.8 * level(lane) * level(lane)) * inLane;
            float roadW = cityW * step(abs(p.x), 1.0) * step(0.9, n.y);
            float streak = smoothstep(0.75, 1.0, fract(p.z * 0.35 + time * 3.0 + hash1(floor(p.x * 4.0)) * 0.6));
            stdCol += vec3(1.0, 0.85, 0.7) * streak * step(0.86, abs(fract(p.x * 2.0) - 0.5) * 2.0 + 0.6) * roadW *
                      (0.08 + 1.5 * ubuf.drums.z);
            // Soft edge sheen on hats (replaces 30 Hz random sparkle strobe).
            stdCol += complement * ubuf.drums.z * fres * 0.35 * exp(-t * 0.12);
            stdCol += vec3(1.0, 0.55, 0.25) * exp(-(p.y + 1.6) * 2.5) * 0.12 * cityW * (0.4 + ambient);
            float fog = 1.0 - exp(-t * (0.04 + 0.08 * ubuf.atmos.x));
            stdCol = mix(stdCol, fogColStd, fog);
        }

        // --- FLOW world (5) painterly tri-tone sculptural studio shading ---
        vec3 flowCol = flowBg;
        if (flowW > 0.001) {
            float shHue = flowHue + ubuf.pal.y;
            float midHue = flowHue + ubuf.pal.z;
            float hiHue = flowHue + ubuf.pal.w;
            vec3 shadowDeep = hueShift(vec3(0.14, 0.06, 0.52), shHue);
            vec3 shadowViolet = hueShift(vec3(0.42, 0.16, 0.90), shHue);
            vec3 warmMid = hueShift(vec3(0.98, 0.45, 0.30), midHue);
            // Highlight stays porcelain cream at default pal.w == 0, and takes on
            // a luminous tinted sheen as swatch 4 turns round the wheel.
            float hiTint = smoothstep(0.0, 0.08, min(ubuf.pal.w, 1.0 - ubuf.pal.w));
            vec3 creamHi = mix(hueShift(vec3(1.0, 0.91, 0.85), flowHue),
                               hueShift(vec3(1.0, 0.70, 0.54), hiHue), 0.78 * hiTint);

            vec3 keyDir = normalize(vec3(0.50, 0.72, -0.48));
            vec3 fillDir = normalize(vec3(-0.78, -0.32, -0.54));

            // Wrapped diffuse for soft, velvety porcelain/clay forms.
            float keyN = clamp((dot(n, keyDir) + 0.36) / 1.36, 0.0, 1.0);
            float fillN = clamp((dot(n, fillDir) + 0.42) / 1.42, 0.0, 1.0);
            float fres = pow(1.0 - max(dot(n, -rd), 0.0), 2.3);
            vec3 halfV = normalize(keyDir - rd);
            float satin = pow(max(dot(n, halfV), 0.0), 14.0);

            // Painterly four-stop studio ramp: deep indigo -> electric violet -> warm coral-apricot -> porcelain cream.
            float tone = clamp(keyN * (0.56 + 0.44 * ao) + 0.16 * (trap - 0.5) + 0.06 * ubuf.drums.x, 0.0, 1.0);
            vec3 surf = mix(shadowDeep, shadowViolet, smoothstep(0.0, 0.38, tone + 0.22 * fillN));
            surf = mix(surf, warmMid, smoothstep(0.30, 0.68, tone));
            surf = mix(surf, creamHi, smoothstep(0.68, 0.96, tone));

            // Velvety rim & satin highlight catching the laminated edges.
            surf += mix(shadowViolet, warmMid, keyN) * fres * 0.36 * (0.6 + 0.4 * ao);
            surf += creamHi * satin * 0.20 * ao;
            // Subtle musical warmth from lead/chords/atmos without strobing.
            surf += warmMid * 0.08 * ubuf.lead.x * fres;
            surf += shadowViolet * 0.08 * ubuf.atmos.y * (1.0 - keyN);
            // Direct coloured studio light from fingers 1..4 so every touch paints the sculpture.
            surf += (fingerLight(p, n, ro, ubuf.f0, ubuf.fh0.x, aspect, 0.85) +
                     fingerLight(p, n, ro, ubuf.f1, ubuf.fh0.y, aspect, 0.72) +
                     fingerLight(p, n, ro, ubuf.f2, ubuf.fh0.z, aspect, 0.58) +
                     fingerLight(p, n, ro, ubuf.f3, ubuf.fh0.w, aspect, 0.48)) * (0.45 + 0.55 * ao);

            // Gentle depth haze into the studio backdrop.
            float haze = 1.0 - exp(-max(t - 5.8, 0.0) * (0.10 + 0.08 * ubuf.atmos.x));
            flowCol = mix(surf, flowBg, clamp(haze * 0.68, 0.0, 0.72));
        }

        col = mix(stdCol, flowCol, flowW);
    }

    // Calmer edge neon for worlds 0..4 (none in FLOW).
    if (flowW < 0.999) {
        col += glow * (hue * (0.38 + 0.9 * ubuf.chord.y) * ambient + C_DRUMS * 5.5 * kick * kick * exp(-t * 0.06) +
                       vec3(0.45) * ubuf.morph3.y) * (1.0 - flowW);
        // Lead ribbon (kept subtle in FLOW so it doesn't clutter the sculpture).
        if (ubuf.lead.x > 0.01) {
            float tEnd = hit ? t : 40.0;
            float best = 1e9;
            vec3 a = vec3(ribbon(ro.z + 0.8, time), ro.z + 0.8);
            for (int k = 1; k <= 32; k++) {
                float z = ro.z + 0.8 + float(k) * 0.45;
                vec3 b = vec3(ribbon(z, time), z);
                vec3 ab = b - a, ao2 = ro - a;
                float dd = dot(ab, ab), e = dot(ab, rd), f = dot(ab, ao2), g = dot(rd, ao2);
                float den = dd - e * e;
                float sv = den > 1e-6 ? clamp((f - e * g) / den, 0.0, 1.0) : 0.0;
                float tv = clamp(dot(a + ab * sv - ro, rd), 0.0, tEnd);
                sv = clamp(dot(ro + rd * tv - a, ab) / dd, 0.0, 1.0);
                best = min(best, length(ro + rd * tv - (a + ab * sv)));
                a = b;
            }
            float wRib = 0.012 + 0.025 * ubuf.lead.x;
            vec3 leadC = mix(vec3(1.0, 0.4, 0.05), vec3(1.0, 0.9, 0.6), ubuf.lead.y);
            vec3 ribbonL = (vec3(1.0) * 4.5 * exp(-best * best / (wRib * wRib * 0.25)) +
                            leadC * 1.6 * exp(-best * best / (wRib * wRib * 9.0))) * ubuf.lead.x * (1.0 + 0.6 * ubuf.lead.z) *
                           (1.0 - flowW);
            col += ribbonL;
            emit += ribbonL;
        }
        col += emit;
        col += glow * vec3(1.0) * 3.5 * build * build * (1.0 - flowW);
    }

    float own = clamp(dot(emit, vec3(0.4)) * 3.0, 0.0, 1.0);
    fragColor = vec4(col, 1.0 - own) * ubuf.qt_Opacity;
}
