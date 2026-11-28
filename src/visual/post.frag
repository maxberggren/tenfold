#version 440
// The glass: what the feedback made, with its bloom, gentle filmic tone curve,
// optional CRT curve/scanlines, and calm musical breathing (no harsh strobing).
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 res;    // width, height, time, beat
    vec4 drums;  // kick, snare, hat, perc
    vec4 chord;  // hue, change flash, level, tones
    vec4 fx;     // build, drop, sweep, wash
    vec4 atmos;  // level, swell, halo, tone
    vec4 drums2; // sub, snares counted, kicks counted, master
    vec4 morph0; // world, fold, symmetry, seed
    vec4 morph2; // distance flown, warp, hue turn, chaos
    vec4 speed;  // x: how much the frame streaks with the flight speed
    vec4 roll;   // roll speed, trails, markers, crt (0 flat .. 1 a full CRT)
} ubuf;
layout(binding = 1) uniform sampler2D image;
layout(binding = 2) uniform sampler2D bloom;

#define TAU 6.2831853
#define K_WORLDS 6.0
vec3 palette(float t) {
    float h = ubuf.chord.x + ubuf.morph2.z;
    return 0.5 + 0.5 * cos(TAU * (vec3(0.0, 0.33, 0.67) + t + h));
}

float hash2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }

void main() {
    vec2 uv = qt_TexCoord0;
    float crt = ubuf.roll.w;
    float time = ubuf.res.z;
    vec2 d = uv - 0.5;

    float w = ubuf.morph0.x;
    int w0 = int(floor(w));
    int w1 = int(mod(floor(w) + 1.0, K_WORLDS));
    float wu = smoothstep(0.0, 1.0, fract(w));
    float flowW = (w0 == 5 ? (1.0 - wu) : 0.0) + (w1 == 5 ? wu : 0.0);
    float calm = 1.0 - 0.85 * flowW;

    // The tube's curve.
    uv = 0.5 + d * (1.0 + crt * 0.09 * dot(d, d));
    float inside = step(0.0, uv.x) * step(uv.x, 1.0) * step(0.0, uv.y) * step(uv.y, 1.0);

    // Subtle horizontal tear only on vigorous flicks/drops (suppressed in FLOW).
    float chaos = clamp(ubuf.morph2.w * 0.7 + ubuf.fx.y * 0.3, 0.0, 1.0) * calm;
    float row = floor(uv.y * 24.0);
    float tear = step(1.0 - chaos * 0.4, hash2(vec2(row, floor(time * 8.0))));
    uv.x += tear * (hash2(vec2(row * 1.7, floor(time * 6.0))) - 0.5) * 0.035 * chaos;

    // Gentle kick lens ripple (toned down so it breathes instead of flickering).
    float kick = ubuf.drums.x;
    float aspect = ubuf.res.x / max(ubuf.res.y, 1.0);
    vec2 pc = (uv - 0.5) * vec2(aspect, 1.0);
    float r = length(pc);
    float front = (1.0 - kick) * 0.9;
    float wave = exp(-abs(r - front) * 20.0) * kick * kick * calm;
    uv -= pc / max(r, 1e-3) * wave * 0.015 / vec2(aspect, 1.0);

    // Gentle snare drift.
    uv.x += step(0.76, fract(uv.y * 9.0 + ubuf.drums2.y * 0.37)) * ubuf.drums.y * ubuf.drums.y * 0.006 * calm;

    // Subtle chromatic fringes.
    vec2 off = d * (0.005 * ubuf.drums.y * ubuf.drums.y + 0.004 * ubuf.drums.x * ubuf.drums.x + 0.008 * chaos) * calm;
    vec3 col;
    col.r = texture(image, uv + off).r;
    col.g = texture(image, uv).g;
    col.b = texture(image, uv - off).b;
    vec3 b = texture(bloom, uv).rgb;
    col += b * mix(0.42 + 0.38 * ubuf.drums.x + 0.35 * ubuf.fx.x, 0.14 + 0.08 * ubuf.drums.x, flowW);

    // Atmosphere plasma (worlds 0..4 only; FLOW keeps its clean studio backdrop).
    if (flowW < 0.99) {
        float time2 = time * 0.3;
        float pl = sin(pc.x * 3.1 + time2) + sin(pc.y * 4.3 - time2 * 1.3) + sin((pc.x + pc.y) * 2.7 + time2 * 0.7) +
                   sin(length(pc + vec2(sin(time2 * 0.6), cos(time2 * 0.4))) * 5.0 - time2 * 2.0);
        float band = pow(0.5 + 0.5 * sin(pl * 2.3), 14.0);
        vec3 plasma = mix(vec3(0.66, 0.55, 1.0), palette(pl * 0.12), 0.5) * band;
        float lum = dot(col, vec3(0.3, 0.5, 0.2));
        col += plasma * (0.03 * ubuf.atmos.x + 0.42 * ubuf.atmos.y + 0.22 * ubuf.atmos.z) *
               (1.0 - clamp(lum * 3.0, 0.0, 1.0)) * (1.0 - flowW);
    }

    // Soft snare highlight & chord colour wash (non-strobing).
    float snare = ubuf.drums.y * ubuf.drums.y * calm;
    float bars = step(0.76, fract(uv.y * 9.0 + ubuf.drums2.y * 0.37));
    col += vec3(1.0, 0.97, 0.92) * snare * bars * 0.025;
    col += palette(0.0) * ubuf.chord.y * 0.07 * calm;

    // Gentle drop transition instead of blinding white flash / blackout.
    float drop = ubuf.fx.y;
    col *= 1.0 - 0.32 * smoothstep(0.6, 0.85, drop) * calm;

    // Speed streaking for forward-flying worlds only (never in side-to-side FLOW).
    vec2 toC = (uv - 0.5) * ubuf.speed.x * (1.0 - flowW);
    if (flowW < 0.99) {
        col += 0.2 * (texture(image, uv - toC * 0.01).rgb + texture(image, uv - toC * 0.02).rgb) +
               0.08 * texture(image, uv - toC * 0.03).rgb - 0.48 * texture(image, uv).rgb;
    }

    col = col / (1.0 + max(dot(col, vec3(0.33)) - 3.0, 0.0) * 0.3);

    // Filmic curve for dark neon worlds vs clean studio tone-mapping for painterly FLOW.
    vec3 stdMapped = max(col - 0.02, 0.0) * 1.45;
    stdMapped = stdMapped * (2.51 * stdMapped + 0.03) / (stdMapped * (2.43 * stdMapped + 0.59) + 0.14);
    stdMapped = mix(vec3(dot(stdMapped, vec3(0.3, 0.55, 0.15))), stdMapped, 1.2);
    stdMapped = mix(stdMapped, vec3(1.0), smoothstep(0.82, 1.0, drop) * 0.38);

    vec3 flowMapped = col / (1.0 + col * 0.22);
    flowMapped = mix(vec3(dot(flowMapped, vec3(0.3, 0.55, 0.15))), flowMapped, 1.08);
    flowMapped = mix(flowMapped, vec3(1.0, 0.95, 0.9), smoothstep(0.82, 1.0, drop) * 0.14);

    col = mix(stdMapped, flowMapped, flowW);

    // Scanlines (CRT only), soft vignette, subtle film grain (no hat-flicker burst).
    float y = qt_TexCoord0.y * ubuf.res.y;
    col *= 1.0 - crt * 0.18 * step(fract(y / 3.0), 0.34);
    col *= 1.0 - (mix(0.24, 0.14, flowW) + 0.28 * crt) * dot(d, d) * 1.5;
    col += (hash2(qt_TexCoord0 * ubuf.res.xy + fract(time * 7.13) * 91.0) - 0.5) * (0.008 + 0.018 * crt + 0.01 * ubuf.drums.z * calm);
    col *= inside;

    // Build tension: smooth breathing vignette & contrast lift (replaces 92% 16th-note strobe).
    float build = ubuf.fx.x;
    col = clamp((col - 0.5) * (1.0 + 0.4 * build * calm) + 0.5, 0.0, 1.0);
    col = mix(vec3(dot(col, vec3(0.3, 0.55, 0.15))), col, 1.0 + 0.35 * build * calm);
    col *= 1.0 - build * 0.7 * calm * dot(d, d);
    float breath = 0.5 + 0.5 * sin(ubuf.res.w * TAU * 2.0);
    col *= 1.0 - 0.14 * breath * smoothstep(0.55, 0.95, build) * calm;

    // Dither so smooth gradients never band.
    col += (hash2(qt_TexCoord0 * ubuf.res.xy + 17.0) - 0.5) / 128.0;
    fragColor = vec4(clamp(col, 0.0, 1.0), 1.0) * ubuf.qt_Opacity;
}
