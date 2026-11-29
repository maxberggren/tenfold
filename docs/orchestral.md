# The orchestral kit

The Drums page's **orchestral** kit (the last kit: ← from house) is a film
score's percussion section, each instrument simulated as it is built
(`src/orchestral.h`, wired in `src/drums.h`), playing in a scoring stage of
its own. Research and sources: `docs/orchestral-research.md`.

| Row | Pads, left to right |
|---|---|
| near | **bass drum** (36" concert), **snare** (snares on), **snare off** (the same drum, snares thrown off), **shime** (shime-daiko) |
| second | **braam** (held: it sustains), **ka** (a bachi on a taiko's rim), **nagado** (chu-daiko), **o-daiko** |
| third | **timp lo**, **timp mid**, **timp hi** (32", 29", 23" pedal timpani), **toms** (three concert toms across the pad) |
| far | **crash** (struck with a stick), **sus cym** (suspended cymbal, yarn mallets), **bells** (tubular bells), **clash** (a pair of hand cymbals) |

## Playing it

- **Tap** a pad to strike it, as hard as you press. Harder is louder and
  brighter: the mallet's contact gets shorter as it lands faster.
- **Where on the pad**: toward the near edge a drum is struck nearer its
  middle (duller, boomier: on a timpani the note fades, on a taiko the boom
  grows), toward the far edge nearer the rim (thinner, brighter). The pad's
  middle is each instrument's usual spot: a quarter of the way in from a
  timpani's rim, a third of the way out on the bass drum, the middle of a
  taiko.
- **Hold** a drum or a cymbal and it **rolls**: a real mallet roll at the
  instrument's own speed (timpani 10–14 strokes a second, higher drums
  faster; bass drum 12; snare a buzz roll, three bounces a stroke; taiko
  11–20; suspended cymbal 12), alternating hands, each stroke a little apart
  in time, force and spot, all into the same ringing drum. Press harder to
  swell it; slide up to roll a little faster. The roll stops when you lift
  and the drum rings out.
- **Timpani glissando**: while a timpani rolls, slide sideways: the pedal
  follows, up to an octave either way (a fifth is the real drum's range).
  Every other instrument bends a little the same way (a hand pressing the
  head).
- **Braam**: the sub's pad. Hold it for as long as it should blare; it
  falls slowly while held and dies in about a second after. Slide to move
  it to another degree. A quick tap still sounds the whole shape (about a
  second). It sits on the key's root round C2.
- **In key**: the timpani on the key's root, fifth and octave (round A2–A3),
  a degree further each as a groove walks them; the toms on the triad; the
  bells round G4; the braam round C2. The drums of fixed pitch (bass drum,
  snare, taiko) stay as they are built; drag-tune them by semitones.
- **Twist** (a clicked finger's tone) is the mallet: softer felt or yarn to
  harder.
- **Grooves** (fingers landing together): a film score's ostinato. The bass
  drum and o-daiko on the downbeats, the nagado's don and the ka, the shime
  keeping the ji, the snare's march figure, the timpani on root and fifth,
  the cymbals marking the bar, the bells walking chord tones.

Demos: `docs/parts/drums/orchestral_cue.tf` (a timpani roll swelling into a
hit, the taiko ostinato, a cymbal swell into a second hit, bells) and
`docs/parts/drums/orchestral_rolls.tf` (each roll and articulation alone).

```bash
tenfold render docs/parts/drums/orchestral_cue.tf cue.wav --json
```

## The model

| Part | What it is |
|---|---|
| Heads | Ideal circular membranes: mode (m,n) at j_mn/(2πa)·√(T/σ), shape J_m(j_mn r/a)·cos mθ. Each drum has its real size and head: timpani 0.26 kg/m² Mylar on 32", 29", 23"; bass drum 36" Mylar both sides; snare 14" coated batter (0.36 kg/m²) and a 3 mil snare head (0.095); taiko thick cowhide (1.2–2.2 kg/m²). The tension is solved so the drum's principal mode lands on its note |
| Air loading | The air each mode pushes adds mass β_mn = χ·ρa/σ·j_mn^-p (χ = 5.8, p = 1.1, fitted once so a 26" timpani's (m,1) series lands on Rossing's 1 : 1.50 : 1.98 : 2.44 : 2.94; then the same for every drum). Light heads (timpani, bass drum) become nearly harmonic; heavy hide (taiko) stays near the ideal membrane's inharmonic ratios |
| Enclosed air | The kettle's (or the shell's) air stiffens the axisymmetric modes, ρc²/V·4πa²/j². With two heads, each (0,n) is a 2 × 2 eigenproblem: the pair splits, the lower moving both heads the same way (a dipole, long), the upper breathing (a monopole, short). The second head's own (1,1), (2,1), (3,1) ring at its tension |
| Damping | Head losses (Q 55–260) plus radiation, scaled by a multipole's efficiency (ka)^(2m+2)/(c_m + (ka)^(2m+2)): a timpani's (0,1) dies in 0.3 s, its (1,1) rings 2–4 s |
| Mallet | A half-sine force pulse carrying the stroke's impulse; its length is the mallet's contact time at ff (felt 2.1 ms, beater 8.5 ms, sticks 0.35–0.6 ms, bachi 1–1.6 ms) times (v/v_ff)^-1/5 (Hertz), times the tone knob. Velocity is mallet speed, 0.25–6 m/s |
| Strike point | Each mode driven by its shape at the spot (radius from the pad's y, angle per hand in a roll) |
| Tension glide | Every head mode × (1 + g·v²·E/E_max), E the head's modal energy: the o-daiko's ff boom starts ~5 % sharp and settles |
| Resonators | Complex one-pole resonators (z ← p·z + drive), poles re-placed at 3 kHz when the pitch moves (glide, pedal), so a moving pitch never clicks and a re-struck drum adds to modes already ringing |
| Snare wires | The snare head's motion (its modes' share), rectified past the wires' gap, gates a band of noise (1.8–5 kHz); the wires also damp the snare head to a third. Snares off: no wires, the head rings |
| Cymbals | 24 low plate modes (nearly evenly spaced, as a thin plate's) struck by the stick or mallet; past a threshold their energy feeds a bank of 36 high modes (1.1–13 kHz) through noise forcing (a stand-in for the wave-turbulence cascade), and leaves the low modes. Yarn mallets bloom over ~90 ms, a stick crash over ~35 ms. Clash cymbals: the second plate meets the first 4–10 ms later, with the trapped air's low whoosh |
| Tubular bells | Free-free tube modes, f ∝ β_n² (Timoshenko's small lowering of the high ones), modes 3–8 in close pairs (an out-of-round tube's beating); tuned so mode 4 is twice the strike note. Ring 5–10 s |
| Ka | Five short wooden modes of the rim and shell and, faint, the drum under them |
| Braam | As the cinema set's (risers.h): two saws a note on root, fifth and octave plus the root an octave down, through two low-passes that open with the swell (180 Hz → 3.5 kHz at ff), a tanh drive that blares |
| Rolls | A held roll's steps carry their interval in f[7]. The drum takes them as "keep rolling at this loudness, at this pitch": it plays its own strokes at its roll rate (or up to 1.6× faster if the page rolls faster), alternating hands (the weaker 4–10 % softer), ±8 % in time, the two mallets 0.56 rad apart on the head; the snare's each with three bounces 21 ms apart and falling. Grooves' steps are strokes |
| Polyphony | One drum per pad and note: struck again, it is struck again (no new voice, no click). Another note on the same pad is another drum; two ring, the older damped by a hand over 0.15 s. 20 voices and 3 braams |
| Hall | A scoring stage: 22 ms predelay, six early reflections a side (11–58 ms), four diffusing all-passes, an 8-line Hadamard FDN (41–98 ms lines, two slowly modulated) with T60 ≈ 2.3 s, highs damped. Every instrument sends to it (0.3–0.5); the kit's small room is off |

## Cost

The whole section struck at once, with four drums rolling and the hall,
costs about **[CPU]** of one core (`OrchestralTests::realtimeBudget`); one
drum voice is about **[VOICE]**.

## Open points

[filled in after the critique rounds]
