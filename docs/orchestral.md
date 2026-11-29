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
| Modes | Every zero of J_0 … J_15 below 36, found by bisection at init: 40 modes on the timpani and bass drum, 48 on the taiko, 56–64 on the stick drums (to about 8× the pitch) |
| Damping | Head losses (Q 55–620) plus radiation, scaled by a multipole's efficiency (ka)^(2m+2)/(2·((2m+1)!!)²·8 + (ka)^(2m+2)) while it is small against the wavelength; past that the head's waves are still slower than sound (100–200 m/s), so the efficiency falls to (c_m/c)²/2. A timpani's (0,1) dies in 0.3 s, its (1,1) rings 2.3–4 s; the (m,1) above it a quarter shorter each step up (the kettle) |
| Mallet | A half-sine force pulse carrying the stroke's impulse; its length is the mallet's contact time at ff (felt 2.1 ms, beater 8.5 ms, sticks 0.35–0.6 ms, bachi 1–1.6 ms) times (v/v_ff)^-1/5 (Hertz), times the tone knob. Velocity is mallet speed, 0.05 + 5.95·v² m/s (about 25 dB from p to ff); felt and yarn stiffen steeply, contact ∝ v^-0.45, wood and plastic v^-0.2; felt clicks only when it lands hard |
| Strike point | Each mode driven by its shape at the spot (radius from the pad's y, angle per hand in a roll) |
| Tension glide | Every head mode × (1 + g·A²), A² the strokes' squared amplitude fading as the principal mode's energy does: the o-daiko's ff boom starts about 1 semitone sharp and settles over 0.7 s |
| Resonators | Complex one-pole resonators (z ← p·z + drive), poles re-placed at 3 kHz when the pitch moves (glide, pedal), so a moving pitch never clicks and a re-struck drum adds to modes already ringing |
| Snare wires | The snare head's motion (its modes' share), rectified past the wires' gap, gates a band of noise (0.7–7 kHz, centred on 3 kHz, 30 ms release); the wires also damp the snare head (to 0.4 of its ring) and, through the air, the batter (0.65). Snares off: no wires, the head rings |
| Cymbals | 24 low plate modes (nearly evenly spaced, as a thin plate's) and 128 high modes (0.45–17 kHz, tilted bright). The stick strikes both (its tip rings the high ones about as √v); the low modes' energy also feeds the high ones through noise forcing, with a soft knee (quadratic below a threshold, linear above: a stand-in for the wave-turbulence cascade), and leaves the low modes. A stick crash peaks at once; a yarn mallet blooms over about 60 ms. Rings 5–10 s. Clash cymbals: the second plate meets the first 4–10 ms later, with the trapped air's low whoosh; the pair's lowest mode damped by the hands |
| Tubular bells | Free-free tube modes, f ∝ β_n² (Timoshenko's small lowering of the high ones), modes 3–8 in close pairs (an out-of-round tube's beating); tuned so mode 4 is twice the strike note. Ring 5–10 s |
| Ka | Five short wooden modes of the rim and shell and, faint, the drum under them |
| Braam | As the cinema set's (risers.h): two saws a note on root, fifth and octave (and the root an octave down when the root is above 60 Hz), through two low-passes that open with the swell (180 Hz → 3.5 kHz at ff) and a tanh drive that blares; the root in both channels, the fifth and octave pairs spread ±0.6 |
| Rolls | A held roll's steps carry their interval in f[7]. The drum takes them as "keep rolling at this loudness, at this pitch": it plays its own strokes at its roll rate (or up to 1.6× faster if the page rolls faster), alternating hands (the weaker 4–10 % softer), ±8 % in time, the two mallets 0.56 rad apart on the head, each stroke at 0.2 + 0.6 of the step's velocity (lighter than a struck note, a pp roll still a roll); the snare's each with three bounces 21 ms apart and falling. Grooves' steps are strokes |
| Polyphony | One drum per pad and note: struck again, it is struck again (no new voice, no click). Another note on the same pad is another drum; two ring, the older damped by a hand over 0.15 s. 20 voices and 3 braams |
| Hall | A scoring stage: 14 ms predelay, twelve early reflections a side thinning to 80 ms, four diffusing all-passes (their output also fills the moment before the tail), an 8-line Hadamard FDN (23–75 ms lines, two slowly modulated) with T60 ≈ 2.3 s, highs damped, its lows mono below 120 Hz. Every instrument sends to it (0.5–0.6), about as much hall as direct sound, as the back of an orchestra is heard; the kit's small room is off |

## Cost

The whole section struck at once, with four drums rolling and the hall,
costs about **2.2 %** of one core on this machine (`OrchestralTests::realtimeBudget`).
One voice, measured alone at the app's flags: a timpani about 0.24 %, a
snare, taiko or tom 0.07–0.1 %, a cymbal 0.22 %, the bells 0.05 %, the braam
0.29 %; the hall 0.4 %. The CLI renders the demo cue 30× faster than real
time.

## Open points

Three critique rounds judged renders and analysis against the real
instruments (stroke rates, mode ratios, decay times, spectra, the hall's
impulse response). Fixed along the way: rolls on a reused voice, a sparse
and dark cymbal wash, a stick crash that swelled, heads that stopped at 3×
their pitch, a hissing snare, compressed dynamics, a taiko glide that
vanished, short timpani, a hall with a slap and a gap, a flat bell, a mono
braam with a 27 Hz sub, a soft clash's 200 Hz tone, a subsonic push, the
hall's out-of-phase lows. Still open after the third:

- **Suspended cymbal**: a single soft-mallet stroke still blooms rather
  than speaks (its peak comes a few hundred ms after the stroke), and a
  swell roll rises most of its way in its first second, then plateaus.
  The cascade is a noise-forced stand-in for the plate's real nonlinear
  coupling; a von Kármán plate (as in gong.h) would do it properly, at
  many times the cost.
- **Nagado**: its ff pitch drop is over in about 100 ms (it follows the
  principal mode's energy, which a hide head loses fast); a real one takes
  200–300 ms.
- **Concert tom**: its partials (245, 343 Hz …) still read partly as a
  series; the pitch is clearer than it was, not as clear as a real tom's.
- **Ka**: more stick than rim (the wood's ring is short).
- **Timpani**: the low drum's fifth now dies before the note, but the
  pickup of the high (m,1) is a mic tilt, not a radiation model.
- **Not modelled**: muffling (a hand on the head), the snare's rimshot and
  the timpani's sympathetic ringing of the other drums; cymbal chokes.
