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

  The guitarist plays them the way players clean up for chords on a
  high-gain amp:
  - the guitar's volume knob is rolled back: to 0.8 for sus, 0.66 for
    triads, 0.6 for add9 and sevenths;
  - the amp is switched to its crunch channel: 0.68 of the gain for sus,
    0.5 for the others.

  That means less mud and more headroom, with the master turned up so the
  power amp carries the crunch.
- **↑ ↓** move the shapes up or down the neck, 3.5 semitones a step.
- **The gate** (the top rail, or Shift+← →) strums the chord on its hits:
  down on the accents, alternating down and up between them. The gate's
  length is where the palm sits:
  - a full-length gate rings open;
  - the default (0.55) is half muted;
  - a short gate (low on the rail) is full palm mute: legato chugs, each
    shaped by the palm alone, dying back 15–30 dB before the next.

  Strokes that are mostly open (accents, longer gates) are stabs: the
  fretting hand stops them dead at the gate's end. The accents ring a
  little more open than the hits between them (chug-chug-*BLANG*). HOLD,
  the default gate, lets the chord ring and sustain.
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
| String | One waveguide per string: 3rd-order Lagrange fractional delay, a one-pole loss fitted exactly to the T60 of the fundamental and of 3 kHz, one stiffness allpass, with its phase delay compensated, so the pitch stays within 0.15 cent from E2 to E5. The decays and inharmonicity come from `cleanguitar::stringSpec` (the same steel set), with the 3 kHz T60 × 1.7 (a solid body's treble rings over a second) | [FR98], [JS83], [VV06] |
| Pick | The triangle pluck's harmonics sin(nπβ)/n², β ≈ 0.105–0.125 (nearer the bridge with harder strokes and with the palm down), low-passed by the pick (1.4 kHz soft … 6.6 kHz hard, darker under the palm). Synthesised as it is injected, one phasor per harmonic, band-limited to 7.5 kHz. A pick-scrape transient (noise at 2.6/3.6 kHz, 0.6–1.2 ms, stronger on hard strokes). A tension bloom of 1 to 6 cents, rising over 2 ms and settling in 40 ms | [FR98], [TV00] |
| Re-pick | The pick first catches the ringing string: over ~1 ms the old vibration falls to 18 % (6 % with the palm down), and that holds for exactly the period it is still read. The new pluck enters a moment later. Another note on a ringing string: the fretting hand damps it (6 ms, ramped in over 1.2 ms) and the stroke lands at least 1.35 periods later on a fresh string | **inf** |
| Palm mute | The loss filter glides (2 ms) towards a 0.2 s fundamental and a 16 ms treble T60, and the pick moves 35 % nearer the bridge and darkens | **inf** from recordings |
| Pickup | Bridge humbucker: coils 32 and 50 mm from the saddle, two spatial combs summed (series), read as velocity (+6 dB/oct, EMF ∝ v), normalised so the low strings' larger swing partly makes up their lower EMF. The geometry glides when the fret changes. Then the coil + cable RLC: a low-pass at 2.2–2.4 kHz, Q 1.1–1.6 (lower and flatter as the knob comes back, with a treble bleed) | [JUN], [ZOL], [LEM] |
| Volume knob | Audio taper k²(0.3 + 0.7k) before the amp | [LEM] |
| Boost | Tube-Screamer-like EQ in front: high-pass 30 + 88·gain Hz, mid hump at 760 Hz (Q 0.6) of 2 + 6·gain dB, 6 kHz tone low-pass, level 1.3. On the crunch channel a bright cap across the gain control adds up to +6 dB above 3.7 kHz | [YEH09] |
| Preamp | Three 12AX7 stages at 4× oversampling. Asymmetric transfer: clips at +1 with a rational tanh (grid conduction), at −1.6 more softly (cutoff); bias points 0.18/0.30/0.24; inverting. Interstage: 30 Hz / 50 + 84·gain Hz / 40 Hz high-passes (the second is the "tight" cap), 12 / 11 / 11 kHz Miller low-passes. Stage 2 has grid blocking: conduction drags its bias down (2 ms attack, 80–220 ms recovery, slower on crunch). Gains 0.45 → 1.7, 1.5 → 12 (with gain²), 2.2 → 4.2 | [PY09], [YEH09] |
| Tone stack | Centred at 0.5: bass shelf at 110 Hz (+4 → 0 dB), mid dip at 500 Hz (−0.5 → −2.5 dB), treble shelf at 2.4 kHz (−2.5 → +3.5 dB) | [YS06] |
| Power amp | Presence shelf at 4.2 kHz (±2 dB), resonance at 98 Hz (+2.5 dB), master 0.45 on the lead channel and up to 0.8 on crunch, push-pull symmetric clipping with supply sag (0.35 deep, 0.55 on crunch; 8 ms / 180 ms) | [PY09] |
| Oversampling | 4×, 8th-order Butterworth at 20 kHz each way | [PY09] |
| Cab | Closed 4x12, V30-type, close mic: HP 72 Hz, +4 dB at 112 Hz, −1 dB at 420 Hz, +6 dB at 2.75 kHz (Q 1), −1.5 dB at 3.6 kHz, +3 dB at 4.6 kHz, a 4th-order low-pass at 6.8 kHz and a 2nd-order one at 11 kHz | [CEL] (landmarks), **inf** (exact Qs) |
| Gate | Keyed from the guitar (the RLC's output): opens at 1.2e-3, stays open down to 4e-4 (hysteresis), 0.4 ms attack, 25 ms hold, 180 ms release, exactly 0 once shut. The first tube's hiss is there and is gated | [MYN17] |
| Takes | Take B's stroke lands 0.2–3.5 ms off take A's (mostly within a ms or two, either one first), sweeping the strings at ±12 % of take A's speed. Each take's guitar is tuned up to ±2.2 cents differently, frets each stroke ±1.5 cents differently, and wanders slowly (1.6–2.6 cents at 0.1–0.35 Hz). It picks ±7 % harder or softer and ±0.08 brighter. Take B's amp is a little different: mid hump at 820 Hz, mid dip at 560 Hz, cab peaks at 3.0 and 4.9 kHz, 6 % less gain, tone +0.04. Panned hard left and right | [MYN17] |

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
| A5 power chord, full gain | 0.2 % |
| A major, E shape, full gain | 8.3 % |
| A major, close voicing, full gain | 9.6 % |
| A major, E shape, as the triad row plays it (knob 0.66, crunch channel) | 2.4 % |
| A major, clean (knob nearly off) | 0 % |

That is why the 5 row is the bare power chord, and why the full-chord rows
roll the knob back and switch to the crunch channel. On a high-gain amp the
knob alone barely helps: at full gain, a knob of 0.66 still leaves 8 %.

## Measured

From `bin/test DriveTests` (18 tests; the numbers are printed by the tests):

| What | Measured |
|---|---|
| Pitch, E2–E5, once the bloom has settled | within 0.15 cent |
| Open A2 / palm-muted A2, time to −30 dB | > 3 s / 75 ms; centroid 779 / 380 Hz |
| Pick 10 dB harder into the amp | +0.1 dB out (compressed); a held power chord loses 0.3 dB in 1.5 s |
| Sine through the amp, driven / whispered | H2 −15, H3 −14 dB / H2 −39, H3 −48 dB |
| E2 power chord at full gain | 0.4 % of the energy above 6.3 kHz, 0.004 % under 60 Hz, 34 % at 80–400 Hz |
| Gate | −108 dBFS 0.2 s after the damp, exactly 0 idle |
| Re-pick, palm re-pick, new fret | edges as sharp as a first stroke, no sharper (no clicks) |
| Level, held, p = 0.6 | DRIVE −20.3 dBFS, CLEAN −19.1, NYLON −19.0; triad row −19.9 vs power −20.4 over the first 0.5 s |
| Double-tracking | L/R correlation −0.03, balance +0.4 dB, strokes 0.2–3.5 ms apart, either side first |
| 8th chugs, short gate | 12 of 12 die back > 10 dB before the next (legato); centroid 1068 vs 1515 Hz open |
| CPU, one core | 2.4 % for a five-string chord (10 strings, both oversampled amps); 0.07 % per string-take, 1.7 % for the rig |

Renders: `docs/parts/chords/drive.tf` (the demo).

## Critique

Three rounds by a critic judging renders and measurements against the real
thing. The fixes from each round:
1. **Round 1.**
   - The cab and the Miller low-passes were opened up, and the tone control
     was centred.
   - A master volume was added.
   - The volume knob now loads the pickup.
   - The gate got hysteresis.
   - The take offsets were re-spread and a pitch wander was added.
   - Re-picks are now click-free.
2. **Round 2.**
   - The crunch channel was added, with the master up, a treble bleed and a
     bright cap.
   - Palm-muted chugs became legato.
   - Each stroke gets its own intonation.
   - The preamp gain is lower and the sag bites harder.
   - The mid scoop is shallower.
3. **Round 3.**
   - The crunch chords got a gentler bright cap, a lower floor, deeper sag
     and slower blocking recovery.
   - Longer treble decay on the strings gives crunch sustain at about
     4 dB/s.
   - The takes now sit 0.2–3.5 ms apart. Wider offsets made the two takes'
     lows lean out of phase on average; it was traced with a test that
     feeds both amps the same take.

## Open points

These were still open after the third and last critique round.

- **Picking dynamics barely change the level.** At full gain a harder pick
  changes the output by about 0 dB; real high-gain amps are heavily
  compressed too, but a little more give would be truer. Opening it up
  (less stage-3 gain and boost) cost the power chord its sustain, so it was
  left.
- **The full chords are honkier and less sustained than the power chords.**
  They peak around 2–2.5 kHz, are lighter under 250 Hz, and lose about
  4 dB/s against the power chord's 0.2 dB/s. They are much better than in
  round 2, but still sound like a smaller amp beside the power chords.
- **Held power chords can freeze slightly out of phase between the takes.**
  The chugs' low band is slightly positive (about +0.04), but a held chord
  keeps whatever phase its strokes landed on, and the slow wander only
  turns it slowly: −0.2 on the demo's held chords. The studio's master
  makes everything under 120 Hz mono, which limits the damage.
- **The attack's low thump arrives 12–16 ms after the onset.** The pluck is
  injected over one period of the string rather than as an initial
  displacement.
- **The voicings are fixed shapes in a fixed register.**
  - A D5 or C5 at the default register lands on D3/C3 (the open-string,
    drop-D chug needs ↓ ↓).
  - The barre shapes use five strings, not six (no high root).
  - There are no drop tunings or seven-string ranges.
- **Not modelled:** amp-speaker feedback (sustain at stage volume), pick
  harmonics and pinch squeals, string bends, slides, and the noise of the
  hand moving on the strings.
