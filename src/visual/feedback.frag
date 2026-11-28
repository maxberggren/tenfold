#version 440
// The feedback buffer: last frame, zoomed, turned, warped and faded, under
// this frame's world, with the 2D marks drawn in so they leave trails too.
// In FLOW (world 5), echoes drift softly side-to-side instead of zooming out
// of the centre, keeping the sculptural ribbons crisp and painterly.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 res;    // width, height, time, beat
    vec4 drums;  // kick, snare, hat, perc
    vec4 drums2; // sub, snares counted, kicks counted, master
    vec4 bass;   // level, pitch, filter, envelope
    vec4 chord;  // hue, change flash, level, tones
    vec4 lead;   // level, pitch, brightness, bend
    vec4 arp;    // envelope, pitch, flash, rate
    vec4 atmos;  // level, swell, halo, tone
    vec4 fx;     // build, drop, sweep, wash
    vec4 vocal;  // level, pitch, clarity, loops
    vec4 morph0; // world, fold, symmetry, seed
    vec4 morph1; // yaw, pitch, roll, zoom
    vec4 morph2; // distance flown, warp, hue turn, chaos
    vec4 morph3; // steps, glow, pressure, fingers
    vec4 roll;   // roll speed (radians a frame), trails, markers, crt
    vec4 f0;     // fingers: x, y (0..1, y up), pressure, alive
    vec4 f1;
    vec4 f2;
    vec4 f3;
    vec4 f4;
    vec4 f5;
    vec4 f6;
    vec4 f7;
    vec4 f8;
    vec4 f9;
    vec4 n0;     // notes, newest first: age (s), pitch, velocity, kind (0 arp, 1 lead)
    vec4 n1;
    vec4 n2;
    vec4 n3;
    vec4 debug;  // x: 3 leaves the echoes out, 4 draws them alone (TENFOLD_VISUAL_STAGE); y: the fingers drawn
    vec4 fh0;    // each finger's turn of the colour wheel from the chord's: f0..f3
    vec4 fh1;    // f4..f7
    vec4 fh2;    // f8, f9
} ubuf;
layout(binding = 1) uniform sampler2D scene;
layout(binding = 2) uniform sampler2D prev;
layout(binding = 3) uniform sampler2D wave;

#define PI 3.14159265
#define TAU 6.2831853
#define K_WORLDS 6.0
#define C_DRUMS vec3(1.0, 0.54, 0.12)
#define C_LEAD vec3(1.0, 0.69, 0.0)
#define C_ARP vec3(0.22, 1.0, 0.53)
#define C_ATMOS vec3(0.66, 0.55, 1.0)
#define C_VOCAL vec3(1.0, 0.48, 0.72)
#define C_BASS vec3(1.0, 0.31, 0.85)

mat2 rot(float a) {
    float c = cos(a), s = sin(a);
    return mat2(c, s, -s, c);
}

float hash1(float n) { return fract(sin(n) * 43758.5453); }

vec3 palette(float t) {
    float h = ubuf.chord.x + ubuf.morph2.z;
    return 0.5 + 0.5 * cos(TAU * (vec3(0.0, 0.33, 0.67) + t + h));
}

// One finger's whirlpool on the point q (screen units, centred).
vec2 swirl(vec2 q, vec4 f, float aspect, float sense) {
    if (f.w <= 0.0) return q;
    vec2 c = (f.xy - 0.5) * vec2(aspect, 1.0);
    vec2 d = q - c;
    float r2 = dot(d, d);
    float s = f.w * (0.25 + f.z) * 0.075 * exp(-r2 * 10.0);
    return c + rot(s * sense) * d * (1.0 - s * 0.22);
}

float fingerGlow(vec2 p, vec4 f, float aspect) {
    if (f.w <= 0.0) return 0.0;
    vec2 c = (f.xy - 0.5) * vec2(aspect, 1.0);
    vec2 d = p - c;
    float r = length(d);
    return f.w * (0.3 + f.z) * exp(-abs(r - 0.018) * 260.0);
}

void main() {
    vec2 uv = qt_TexCoord0;
    float aspect = ubuf.res.x / max(ubuf.res.y, 1.0);
    float time = ubuf.res.z;
    vec2 p = (uv - 0.5) * vec2(aspect, -1.0);

    float w = ubuf.morph0.x;
    int w0 = int(floor(w));
    int w1 = int(mod(floor(w) + 1.0, K_WORLDS));
    float wu = smoothstep(0.0, 1.0, fract(w));
    float flowW = (w0 == 5 ? (1.0 - wu) : 0.0) + (w1 == 5 ? wu : 0.0);

    vec2 q = p;
    float kick = ubuf.drums.x;
    // Standard worlds zoom out of the centre; FLOW drifts smoothly side-to-side.
    float zoomAmt = (0.005 + 0.015 * ubuf.morph1.w * ubuf.morph1.w + 0.016 * kick + 0.015 * ubuf.fx.x) * (1.0 - flowW);
    q *= 1.0 - zoomAmt;
    q.x += 0.004 * flowW;
    q = rot((ubuf.roll.x + 0.006 * ubuf.drums2.x) * (1.0 - 0.8 * flowW)) * q;
    q = swirl(q, ubuf.f0, aspect, 1.0);
    q = swirl(q, ubuf.f1, aspect, -1.0);
    q = swirl(q, ubuf.f2, aspect, 1.0);
    q = swirl(q, ubuf.f3, aspect, -1.0);
    q = swirl(q, ubuf.f4, aspect, 1.0);
    q = swirl(q, ubuf.f5, aspect, -1.0);
    q = swirl(q, ubuf.f6, aspect, 1.0);
    q = swirl(q, ubuf.f7, aspect, -1.0);
    q = swirl(q, ubuf.f8, aspect, 1.0);
    q = swirl(q, ubuf.f9, aspect, -1.0);
    float warp = ubuf.morph2.y;
    q += (0.0015 + 0.009 * warp) * (1.0 - 0.65 * flowW) *
         vec2(sin(q.y * 9.0 + time * 1.1 + ubuf.morph0.w), cos(q.x * 7.0 - time * 0.9));
    vec2 puv = q / vec2(aspect, -1.0) + 0.5;
    vec3 old = texture(prev, puv).rgb;
    float keep = mix(0.55, 0.88, ubuf.roll.y) + 0.04 * ubuf.fx.w;
    keep *= 1.0 - 0.7 * smoothstep(0.75, 0.95, ubuf.fx.y);
    old = max(old * clamp(keep, 0.0, 0.93) - 0.004, 0.0);

    vec4 sceneNow = texture(scene, uv);
    vec3 now = sceneNow.rgb;
    float echoes = sceneNow.a;
    float lum = dot(now, vec3(0.3, 0.5, 0.2));
    vec3 col = vec3(0.0);

    float r = length(p);
    // Vocal: a ring whose edge is the microphone's waveform.
    float va = atan(p.y, p.x);
    float wv = texture(wave, vec2(fract(va / TAU + 0.5), 0.25)).r * 2.0 - 1.0;
    float vr = 0.14 + 0.2 * ubuf.vocal.x + wv * 0.1 * ubuf.vocal.x;
    col += C_VOCAL * ubuf.vocal.x * exp(-abs(r - vr) * 140.0) * 1.1 * (1.0 - 0.5 * flowW);
    col += C_VOCAL * ubuf.vocal.x * ubuf.vocal.z * exp(-r * r * 40.0) * 0.25 * (1.0 - 0.5 * flowW);

    // The fingers, drawn into the flow so their paths trail.
    // Each in the chord's colour, turned as far round the wheel as the
    // player set that finger (visual.h, Settings::fingerHues).
    vec3 fg = palette(0.6 + ubuf.fh0.x) * fingerGlow(p, ubuf.f0, aspect) +
              palette(0.6 + ubuf.fh0.y) * fingerGlow(p, ubuf.f1, aspect) +
              palette(0.6 + ubuf.fh0.z) * fingerGlow(p, ubuf.f2, aspect) +
              palette(0.6 + ubuf.fh0.w) * fingerGlow(p, ubuf.f3, aspect) +
              palette(0.6 + ubuf.fh1.x) * fingerGlow(p, ubuf.f4, aspect) +
              palette(0.6 + ubuf.fh1.y) * fingerGlow(p, ubuf.f5, aspect) +
              palette(0.6 + ubuf.fh1.z) * fingerGlow(p, ubuf.f6, aspect) +
              palette(0.6 + ubuf.fh1.w) * fingerGlow(p, ubuf.f7, aspect) +
              palette(0.6 + ubuf.fh2.x) * fingerGlow(p, ubuf.f8, aspect) +
              palette(0.6 + ubuf.fh2.y) * fingerGlow(p, ubuf.f9, aspect);
    col += fg * ubuf.roll.z * ubuf.debug.y;

    now += col;
    // Standard worlds fill dark space with glowing echoes; FLOW stays razor-clean
    // at default trails and adds silky laminar persistence only when trails are pushed up.
    vec3 stdMix = max(now, old * (1.0 - smoothstep(0.03, 0.35, lum)) * echoes);
    vec3 flowMix = mix(now, old, smoothstep(0.55, 1.0, ubuf.roll.y) * 0.45);
    col = mix(stdMix, flowMix, flowW);
    if (ubuf.debug.x == 3.0) col = now;
    if (ubuf.debug.x == 4.0) col = old;
    fragColor = vec4(min(col, vec3(8.0)), 1.0) * ubuf.qt_Opacity;
}
