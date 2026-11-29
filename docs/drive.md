# DRIVE: the high-gain rhythm guitar

Chords' DRIVE (`src/drive.h`, wired in `src/chords.h`) is the overdriven
rhythm guitar of hard rock, metal and grunge: power chords and palm-muted
chugs, double-tracked into a wall. It is simulated as it is built and
recorded:
- steel strings, picked hard near the bridge;
- a bridge humbucker;
- a boosted three-stage tube preamp;
- a push-pull power amp;
- a closed 4x12;
- a noise gate.

Every stroke is played twice, by two "takes", one panned hard left and
one hard right. The numbers behind it, and their sources, are in
`docs/drive-research.md`.

Hear it: `tenfold render docs/parts/chords/drive.tf drive.wav`.

## Playing it

- **Choosing it:** DRIVE is the last Chords sound. One ← from PAD wraps
  round to it.
- **The 5 row** (the bottom row) plays a bare power chord: root, fifth and
  octave, the root on a low string (E2 to D♯3 in the middle register).
  It plays at full gain. Through the gain the three notes merge into one
  heavy chord with a phantom octave under the root (see *Why power
  chords*).
- **The other rows** play E-shape barre chords: root, fifth and octave at
  the bottom, and the third and the colour above that octave, with the
  fifth again on top:
  - sus: R 5 8 4 5;
  - triad: R 5 8 3 5;
  - add9: R 5 3 5 9;
  - seventh: R 5 ♭7 3 5.

  For these the guitar's volume knob is rolled back: to 0.8 for sus,
  0.66 for triads, 0.6 for add9 and sevenths. That means less gain and
  less mud, the way players clean up for chords.
- **↑ ↓** move the shapes up or down the neck, 3.5 semitones a step.
- **The gate** (the top rail, or Shift+← →) strums the chord on its hits:
  down on the accents, alternating down and up between them. The gate's
  length is where the palm sits:
  - a full-length gate rings open;
  - the default (0.55) is half muted;
  - a short gate (low on the rail) is full palm mute: chugs, and the
    fretting hand stops each one dead at the gate's end.

  The accents ring a little more open than the hits between them
  (chug-chug-*BLANG*). HOLD, the default gate, lets the chord ring and
  sustain.
- **Pressure** is the pick: harder is a stronger, brighter stroke and a
  little more gain. Through the gain the level barely moves, but the
  attack and the grind do.
- **Y within the row, twist and - / +** sweep the amp's tone, from dark and
  woolly (bass up, treble and presence down) to bright and scooped.
- **Changing chord** frets the new shape and strums it. Strings the new
  shape leaves out are damped, not left ringing into the amp.
- **Lifting** the finger damps all the strings in about 35 ms, and the gate
  shuts. All that is left is the studio's room.

## The model

| Part | What it is | Set from |
|---|---|---|
| String | One waveguide per string: 3rd-order Lagrange fractional delay, a one-pole loss fitted exactly to the T60 of the fundamental and of 3 kHz, one stiffness allpass, with its phase delay compensated so the pitch stays within 2 cents. The per-string decays and inharmonicity come from `cleanguitar::stringSpec` (the same steel set), with 0.85 of the open fundamental T60 | [FR98], [JS83], [VV06] |
| Pick | The triangle pluck's harmonics sin(nπβ)/n², β ≈ 0.105–0.125 (nearer the bridge with harder strokes and with the palm down), low-passed by the pick (1.4 kHz soft … 6.6 kHz hard, darker under the palm). Synthesised as it is injected, one phasor per harmonic, band-limited to 7.5 kHz. A pick-scrape transient (noise at 2.6/3.6 kHz, 1.2 ms). A tension bloom of 1 to 6 cents settling in 40 ms | [FR98], [TV00] |
| Re-pick | The pick first catches the ringing string: over ~1 ms the old vibration falls to 18 % (6 % with the palm down), and the new pluck enters a moment later. No click, no pile-up | **inf** |
| Palm mute | The loss filter is refitted towards a 0.2 s fundamental and a 16 ms treble T60, the pick moves 35 % nearer the bridge and darkens | **inf** from recordings |
| Pickup | Bridge humbucker: coils 32 and 50 mm from the saddle, two spatial combs summed (series), read as velocity (+6 dB/oct, EMF ∝ v) and normalised so the low strings' larger swing partly makes up their lower EMF. Then the coil + cable RLC: a 2.4 kHz low-pass, Q 1.6 | [JUN], [ZOL], [LEM] |
| Volume knob | Audio taper k²(0.3 + 0.7k) before the amp. 1 for power chords, 0.6–0.8 for the full chords | [LEM] |
| Boost | Tube-Screamer-like EQ in front: 110 Hz high-pass, +7.5 dB at 760 Hz (Q 0.6), 6 kHz tone low-pass | [YEH09] |
| Preamp | Three 12AX7 stages at 4× oversampling. Asymmetric transfer: clips at +1 with a rational tanh (grid conduction), at −1.6 more softly (cutoff); bias points 0.18/0.30/0.24; inverting. Interstage: 30 Hz / 140 Hz / 40 Hz high-passes (the 140 Hz cap is the "tight" one), 12 / 7.6 / 6.8 kHz Miller low-passes. Stage 2 has grid blocking: conduction drags its bias down (2 ms attack, 80 ms recovery). Gains 0.5, 1.5 + 11·gain, 2.6 | [PY09], [YEH09] |
| Tone stack | Bass shelf at 110 Hz (+2.5 → 0 dB), mid dip at 500 Hz (−1 → −4.5 dB), treble shelf at 2.4 kHz (−6 → +3.5 dB), all from the tone control | [YS06] |
| Power amp | Presence shelf at 4.2 kHz (−2.5 → +2 dB), resonance at 98 Hz (+2.5 dB), push-pull symmetric clipping with 22 % supply sag (25 ms / 180 ms) | [PY09] |
| Oversampling | 4×, 8th-order Butterworth at 20 kHz each way | [PY09] |
| Cab | Closed 4x12, V30-type, close mic: HP 72 Hz, +4 dB at 112 Hz, −2.5 dB at 420 Hz, +4.5 dB at 2.35 kHz, −5 dB notch at 3.4 kHz, +3 dB at 4.5 kHz, a 4th-order low-pass at 5.6 kHz and a 2nd-order one at 8 kHz | [CEL] (landmarks), **inf** (exact Qs) |
| Gate | Keyed from the guitar (the RLC's output): open above −58 dB re a hard strum, 0.4 ms attack, 25 ms hold, 30 ms release. A faint first-stage hiss is there and is gated | [MYN17] |
| Takes | Take B's stroke lands 1.5–10 ms off take A's, either one first, and sweeps the strings at ±12 % of take A's speed. Each take's guitar is tuned up to ±2.2 cents differently, picks ±7 % harder or softer and ±0.08 brighter. Take B's amp is a little different: mid hump at 820 Hz, mid dip at 560 Hz, cab peaks at 2.65 and 4.8 kHz, 6 % less gain, tone +0.04. Panned hard left and right | [MYN17] |

### Why power chords

Through a nonlinearity, every pair of notes makes sum and difference tones.
Root, fifth and octave are (very nearly) 2 : 3 : 4, so every product falls
on the harmonic series of the note an octave under the root. The chord
gains a phantom sub-octave and grows heavier, and nothing clashes. An
equal-tempered major third is 14 cents sharp of 5 : 4, so its products
land between the notes and beat: mud, worst low in the chord.

`DriveTests::powerChordsStayClearOfIntermodulationMud` measures this on the
model. It counts the share of the amp's output (100 Hz–5 kHz) that lies on
no chord note's harmonic and off the root's sub-octave grid:

| Chord, through one amp | Dissonant intermodulation |
|---|---|
| A5 power chord, full gain | ≈ 0.1 % |
| A major, E shape, full gain | ≈ 6 % |
| A major, close voicing, full gain | ≈ 8 % |
| A major, E shape, knob at 0.66 (DRIVE's triad row) | ≈ 3 % |
| A major, clean (knob nearly off) | 0 % |

That is why the 5 row is the bare power chord and why the full-chord rows
roll the knob back.

## Measured

From `bin/test DriveTests` (numbers printed by the tests):

<!-- filled in below -->

## Open points

<!-- filled in after the critique rounds -->
