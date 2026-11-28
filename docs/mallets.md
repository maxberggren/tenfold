# The mallets: vibraphone, glockenspiel, celesta, music box

Four tuned metal idiophones, each simulated as it is built (`src/mallets.h`):

- **vibes** (Arp, and **VIBES** on Chords): the jazz vibraphone. Aluminium
  bars tuned 1 : 4 : 10, a tube under each, the motor's discs turning in
  the tubes (the tremolo), and the damper pedal.
- **glock** (Arp): the orchestral glockenspiel. Steel bars, hard mallets,
  very bright, ringing for seconds.
- **celesta** (Arp): steel plates over wooden resonator boxes, struck by
  felt hammers: round and sweet.
- **music box** (Arp): a wind-up comb. Steel tines plucked by the pins of a
  cylinder, with the pin's tick, the box's resonance and the damper's buzz.

The research behind the numbers is in `docs/mallets-research.md`.

## Playing them

### On the Arp page

They are the last four sounds (← from the first one, or the browser).

- **Where they sound.** Each plays in its own instrument's range, as its
  part is written: the vibes as played (F3–F6), the glockenspiel two
  octaves up (G5–C8), the celesta and the music box an octave up (C4–C8,
  C4–E7). A note outside the range folds back into it by octaves.
- **Colour** (tone pad, across): the mallet. Vibes from soft yarn to hard
  cord; glock from plastic to brass; celesta from thick to thin felt. On
  the music box it is the box: across the pad the comb on its own, then
  the box, then the box set on a wooden table (warmer, fuller).
- **Press** on the tone pad, and the accents, strike harder: louder *and*
  brighter (a faster mallet's contact is shorter).
- **The gate is the pedal** (vibes and celesta). A short gate brings the
  dampers down as each note lets go (staccato); a longer gate is half
  pedal, a slower damping; past nine tenths of a step the pedal stays down
  and everything rings together. The glock and the music box have no
  dampers: they always ring out.
- **Vibes: the motor.** A press on the tone pad switches it (MOTOR /
  STILL). The twist sets its speed, from a slow ballad wobble (about
  1.2 Hz) to a fast shimmer (10 Hz); about 3.5 Hz to begin with. Every note
  pulses together: one shaft turns all the discs. STILL leaves the discs
  open.
- **A bar struck again** is the same bar: the new stroke adds to what
  still rings (no cut, no doubling). On the music box the damper meets the
  ringing tine first and buzzes for a few milliseconds, as a real comb's
  does.

### On the Chords page (VIBES)

The last sound (← from the first). Four mallets on the chord's own notes
(no doublings), struck a few milliseconds apart.

- **Holding** a chord is the pedal down: it rings on, the low bars for many
  seconds. **Lifting** is the pedal up: the damper bar stops it in about
  0.15 s.
- **Walking** to the next chord strikes its new notes; the bars it leaves
  are damped as it does (a quick lift of the pedal at the change), so
  changes ring clean. Common notes are struck again, ringing on.
- **Pressure** is the stroke (louder and brighter), the **height** within
  the row the mallets (soft yarn low, hard cord high).
- **Twist** is the motor: fully down it is off (discs open), from there up
  the tremolo runs from 1.2 to 10 Hz (about 4 Hz in the middle).
- The rhythm patterns restrike the chord on each hit, with the dampers on
  between hits.

## The model

| Part | What it is |
|---|---|
| Modes | One complex resonator per mode (a phasor r·e^{iω} each sample): exact in frequency, stable in single precision, starting as a sine from zero so a stroke never clicks. Vibes 1 : 4 : 10 : 16.6 plus a weak torsional mode at 2.92; glock 1 : 2.71 : 5.15 : 8.43 : 12.3 (Timoshenko-corrected free–free beam); celesta 1 : 2.76 : 5.40 : 8.93 (thin plates, Euler); music box 1 : 6.267 : 17.55 : 34.39 (clamped–free beam), with ±0.6 % scatter on the overtones. Modes above 0.42 of the sample rate are left out, faded in over the last 6 % so none steps in or out across the range |
| Decay (T60, **inf**) | Vibes fundamental 16 s·(175 Hz/f)^0.62 (3–18 s), modes 2–4 at 30, 10, 4 % of it. Glock 6.5 s·(1047 Hz/f)^0.5 (2.2–9 s), overtones 42, 20, 9, 4.5 %. Celesta 2.6 s·(523 Hz/f)^0.6 (0.8–4.5 s), overtones 30, 12, 6 %. Music box 3.6 s·(523 Hz/f)^0.5 (1.3–6.5 s), the 6.27 mode 11 %, the next 3.5 % |
| Stroke | An impulse into each mode, weighted by the half-sine contact pulse's spectral envelope 1/√(1 + (2fτc)⁴), taken relative to the fundamental's (keeping a fifth of its roll-off on it). τc: vibes 1.1 → 0.25 ms (yarn → cord), glock 0.45 → 0.09 ms (plastic → brass), both ∝ v^−0.2 (Hertz); celesta 2.2 → 0.8 ms ∝ v^−0.4 (felt stiffens steeply). Each overtone ±1 dB from stroke to stroke; signs alternate with the mode shape. The vibes' strike point is random between near the centre and near the end, which sets mode 2's share (nil at the centre) |
| Contact noise | A band of noise lasting about half a millisecond: the vibes' mallet (2.5 kHz), the glock's brass (7 kHz, louder with harder mallets), the music box pin's tick (5.2 kHz); the celesta's action a low thud through a 260 Hz resonance |
| Vibes tube | A closed tube on the fundamental, Q = 25: a second resonator driven by the bar's first mode (input scaled by 1 − r, so it follows at unity once filled, in tens of ms). The bar radiates its own fundamental at 0.45 (a dipole), the tube at 1.6 |
| Vibes motor | The tube's output times 0.14 + 0.86·cos²(π·phase): the disc shuts the tube twice a shaft turn. Closing detunes the tube by up to 0.3 % (its phase, and so the radiated pitch, wobbles a few cents). The phase comes from the studio's clock on the Arp and from one shaft on Chords, so every note pulses together |
| Dampers | Felt against the bar: each mode's pole radius brought down to a decay of τ/(1 + 0.8k) (upper modes faster), never lengthening a decay. Arp: τ = 0.09 + 3.2·g² s for a gate share g < 0.9, no damping above. Chords: τ = 0.16 s on release, 0.11 s for a bar left at a chord change |
| Celesta box | A resonator on the fundamental, Q = 12, at 1.4 against the plate's own 0.6 |
| Music box | Release excitation (the pin lets go of the tine's static bend, τc 0.06 ms), per-mode levels 1, 0.46, 0.2, 0.09. A three-mode box (520 Hz Q 3, 1180 Hz Q 4, 2600 Hz Q 5), more of it and less of the bare comb as the colour rises. A restruck tine's old swing moves to a "ghost" set of modes, damped in 6 ms, heard through a one-sided contact (the damper spring hit by one swing direction): a rectified, buzzy chatter |
| Hand-over | A bar struck again on the Arp: the new voice takes the old one's modes, tube or box and filter state (`Bar::absorb`), and the old one stops. The sum is exactly the old ring plus the new stroke (tested to 10⁻⁴) |
| Settling | Every 64 samples the bar's energy is checked; under −90 dB it is cleared and stops costing. Nothing on the audio thread allocates or locks |

### Cost

About **0.03 % of real time per voice** (a bar with tube and motor), measured
by `MalletsTests::cpuPerVoice` (32 bars, one second) on this machine; the
Arp's voices and the Chords note slots carry one each (Chords two, one
damping), so a full Arp (its voice cap) costs well under 1 %.

## Tests

`tests/mallets_tests.cpp`: saved indices, mode ratios against beam theory,
tuning within a cent, decay times per instrument, hardness and speed
brightening, the motor's tremolo (depth, rate, one shaft), dampers (and no
click when they land), the music box's damper chatter, no NaN or denormal
and bars that fall silent, the hand-over's exactness and click-free
restrikes on the page, the gate as pedal, and levels beside the marimba,
felt piano and brass.

## Open points

See the end of the task report; carried here as they stand:

- Weighted low tines (lead blobs) of a real music box, which pull their
  overtones down from 6.27, are not modelled: every tine is a uniform
  cantilever.
- The vibes' motor phase on the Arp is per note (from the studio clock at
  the stroke); a twist moved while notes ring changes the speed of new
  notes only, so old and new can drift apart until the old ones die.
- No mallet dampening (a mallet laid on a ringing bar), dead strokes or
  bowed vibes; no pedal flutter beyond the chord-change damping on Chords.
- The celesta's box and the vibes' tube are tuned exactly; real ones are
  a few cents off and slightly detuned by temperature.
- Decay times and contact times are estimates (see the research doc's
  **inf** marks), set by ear and by analysis against what the literature
  says qualitatively.
