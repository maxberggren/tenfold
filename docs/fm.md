# FM: the six-operator engine, FM EP and FM bass

The Chords page's **FM EP** and the Bass page's **FM** run on tenfold's own
six-operator FM engine, `src/fm.h`. It was written in a clean room from a
behavioural specification, [docs/fm-cleanroom-spec.md](fm-cleanroom-spec.md),
and plays two patches designed for tenfold: **Glass Tine**, the e-piano, and
**Knuckle**, the slap bass. The engine and both patches are MIT licensed
like the rest of tenfold. How they were made is set out in the clean-room
statement at the end.

## Playing them

### On Chords (FM EP, slot 21)

- **Pressure, and how fast the finger lands**, is the touch:
  - **light**: round, almost sine-like tines, with a slow shimmer between
    two bodies a few cents apart;
  - **firm**: the bark comes in, the tone colour moving far more than the
    loudness;
  - **hard**: a glassy bell and a hammer tick on top. They die within a
    few hundred milliseconds and the note settles back to its round body.

  Notes start a few cents sharp and settle within about 200 ms, as struck
  tines do. Higher notes decay sooner.
- **The twist and `- +`** are the brilliance: how hard the modulators
  drive the bark, the bell and the tick. Moving up the row adds a little.
- **Lifting** lets the keys go: the dampers take about a third of a second.
- **Changing chord**: a note that moves strikes its new key while the old
  one is let go. A note that stays rings on. The same key struck again
  carries on from where it was, as a tine struck again does.
- **The gate's rhythms** strike the chord on every hit.

Demo: [docs/parts/chords/fm-ep.tf](parts/chords/fm-ep.tf), a ballad going
from light to hard chords (`build/tenfold render docs/parts/chords/fm-ep.tf out.wav`).

### On Bass (FM, slot 17)

- **Pressure** is the slap. Under about half pressure the note is a round
  thump with a little growl. Above it the pop opens, and the hardest
  presses add a short metallic clank. An accent or the pad's click slaps
  at full strength. The fundamental changes much less than the pop does.
- **Height (tone), the twist (BRILL) and the grit** are the brilliance: the pop's
  and the growl's drive.
- **A second finger slides**: fingered legato. The pitch moves, and the
  envelopes go on without a new pop.
- **Lifting** stops the note dead, in about 40 ms, without a click.
- **Roll, wobble, filter and bend** work as on the other bass sounds. The
  wobble moves the brilliance on the tempo.

Demo: [docs/parts/bass/fm.tf](parts/bass/fm.tf), a funk groove alternating
slapped and thumbed notes.

## The engine

`src/fm.h` is header-only and real-time safe. After `init()` it does no
allocation, locking or I/O. In the spec's own words, it is a DX7-class
engine:

| Part | What it does | Spec |
|---|---|---|
| Operators | Six sine operators. A modulator's output is added to the phase before the sine (phase modulation), same sample, OP6 first and OP1 last. A full-scale modulator swings ±4π rad. 32-bit phase, 4096-point sine table with linear interpolation (worst error −130 dB) | §1, §2.3, §2.4 |
| Algorithms | All 32, from the spec's table, as constant data. Each algorithm's routing is compiled into its own loop. A compile-time check confirms that only higher-numbered operators modulate and that the carrier counts match. Carriers are compensated by an exact 1/N | §2 |
| Feedback | One loop per algorithm, including the cross loops of algorithms 4 and 6. The input is the average of the source's last two outputs, which stops the loop hunting. β = π/2 at level 7, halving per step, against the operator's own output | §4 |
| Frequency | Ratio mode: 0.5, then 1 to 31, fine adds 1 % of the coarse value per step. Fixed mode: 1, 10, 100 or 1000 Hz × 10^(fine/100). Detune ±7, ±1.75 cents at middle C, shrinking up the keyboard. Fixed operators follow the pitch EG, LFO and bends but not the key | §1.3–1.5 |
| Envelopes | 4 rates and 4 levels per operator, on a dB scale (0.75 dB a level step, down to −96 dB at 0). Falls are linear in dB at 0.533·2^(R/6) dB/s, 3 minutes over the full range at R = 0. Rises are an exponential approach in dB and run faster than falls. Key-off goes to L4 at R4 from wherever the envelope is; a re-strike goes to L1 from where it is. Updated every ≈ 6 kHz tick, ramped per sample | §3.1–3.3 |
| Levels | Output level, keyboard level scaling (four curves, −LIN at depth 99 = 22 dB/octave), velocity sensitivity 0–7 (amplitude ∝ v² at 7, at most +4 dB), keyboard rate scaling 0–7 (×5 in speed over the keyboard), LFO amplitude modulation: all summed in dB, then converted once | §3.4–3.7 |
| Pitch EG, LFO | Pitch EG ±4 octaves (levels square-law about 50, so small offsets are a few cents a step). LFO with six waves, 0.06–50 Hz, a delay with a fade-in, key sync at 90°, PMS 0–7 (±1 octave at 7), AMS 0–3 (42 dB peak to peak at 3) | §5 |
| Voices | `Pool<N>`. A note takes, in order: its own still-sounding voice (it carries on), a free voice, the one let go longest ago, the one struck longest ago. A stolen voice is not cut: its next 2 ms are rendered into a tail buffer, fading out, and the new note starts clean. Silent voices cost nothing | §6 |
| Output | **Clean** (default): the operators run at twice the host rate, and a 35-tap halfband (−81 dB stopband) brings them down. **Vintage** (optional): the operators run at the hardware's 49,096 Hz with no band-limiting, and a cubic interpolator reads them at the host rate. Either way, a 16 kHz fourth-order low-pass follows, as the hardware's output filter. An optional DAC grain quantises each voice to the hardware's sign + 11-bit mantissa + 2-bit exponent | §7 |
| Pages | `fm::Key` is one Chords note: three voices, so a struck key's last note can ring out under the next. `fm::EpRig` is the output stage on the EP's bus. `fm::Bass` is one mono voice with its output stage, plucked, slid and released by the page | |

### Clean or vintage

The hardware has no anti-aliasing at 49,096 Hz. Bright, high FM notes fold
back as inharmonic grit (§7.2). The spec asks for a clean mode with
aliasing under −60 dB (§9.4.4), so the default runs the operators at twice
the host rate. The vintage mode reproduces the hardware's folding; the
tests measure it (1:1 at full index):

| MIDI | Clean | Vintage (49,096 Hz) |
|---|---|---|
| 60 | < −100 dB | −66 dB |
| 72 | < −100 dB | −47 dB |
| 84 | < −100 dB | −27 dB |
| 96 | < −100 dB | −23 dB |

The 1,096 Hz between the hardware's rate and 48 kHz only moves where the
aliases land. What is audible is that they are there at all. Both patches
use clean mode: the blind critics in the A/B rounds counted aliasing and
noise against a sound, and the vintage path's grit sounds like a fault on
a modern mix. The DAC grain (−66 dB under the signal) is left off for the
same reason.

### CPU

Measured by `FmTests::cpuFitsTheBudget` on this machine (aarch64), at 48 kHz:

| Case | ns a voice a sample | Share of a core |
|---|---|---|
| Clean, 16 voices × 6 operators sounding | 41 | 3.2 % (spec: ≤ 5 %) |
| Clean, one voice | 44 | 0.21 % (spec: ≤ 0.5 %) |
| Vintage, 16 voices | 24 | 1.8 % |
| FM EP key as played (1–2 voices, bells and tick skipped once silent) | 61 a key | |
| FM bass as played (one voice + output filter) | 60 | |

The old engine ran at about 20 ns a voice a sample, without
oversampling. Clean mode costs twice that, because it computes twice the
samples. The vintage path, which computes at about the host's rate, costs
about the same as the old engine. An operator at zero for a whole control
tick is skipped.

## Choices of ours

Where the spec marks a value **[ours]** we kept its proposal, with these
exceptions and additions:

1. **Attack offset 9 dB, not 6** (§3.3). With 6 dB, a rise over the last
   decibel or so under the top was slower than a fall at the same rate,
   against test 9.2.3 ("rising time < falling time for any distance"). With
   9 dB, a rise beats a fall over every distance, and R1 = 0 still takes
   40 s from silence.
2. **Pitch EG: an exponential approach, not a constant speed** (§5.1). At
   a constant speed in octaves, a drop of a few cents finishes in a few ms
   at any rate, so the "slow pitch fall of a plucked string" at R ≈ 30–60
   could not be had. τ = 4.3 s · 2^(−R/6): the full 8-octave sweep at R = 0
   still takes about 40 s to land within a cent, R = 35 settles a small
   drop in about 200 ms, and R = 99 is a jump.
3. **Key-off eases in over 3 ms.** A fast release from a held level
   otherwise has a corner, and the bass's 40 ms release splashed a tick of
   high frequencies at −70 dBFS there. A blind critic flagged it in round 2.
4. **The LFO is per voice**, restarted at key-on when synced (the spec has
   one shared per patch). The patches don't use it.
5. **The DAC rounds to nearest.** The hardware truncates, which only adds
   DC.
6. **Velocity at the pages is squared** before it reaches the engine. A
   page's touch spans about 0.4–1 of velocity. Under the spec's law
   (amplitude ∝ v² at sensitivity 7) that is only 16 dB of modulator
   level, too little to go from a pure tine to full bark. Squared, it is
   32 dB. The engine's own law is untouched.
7. **No DC block in the output stage.** Its slow tail turned the bass's
   quick release into a thump. The Chords bus is high-passed at 70 Hz and
   the studio master has its own DC block.
8. **Events take effect at the next 8-sample chunk** (≤ 0.17 ms at
   48 kHz). The pool renders a control tick at a time.
9. **Test 9.4.2 (the carrier null at index 2.405) is measured at
   carrier:modulator 1:3.** At 1:1 the −2nd sideband folds onto the
   carrier (J0 − J2), so there is no null there. The spec's own 9.4.3
   (J1 + J3 against J0 − J2 = −3.1 dB at index 1) already counts that fold,
   and the test checks it at 1:1.
10. **Carrier compensation sits in each carrier's level**, before its
    output feeds back, as on the die. A carrier with feedback in a
    six-carrier algorithm therefore gets a sixth of the feedback depth.

## The patches

Both patches were designed from §8's descriptions and the spec's laws. We
reasoned from the instruments and checked by analysis: spectrograms,
brightness against velocity, decay times. They were then tuned through
three blind critique rounds. Neither comes from any cartridge or patch
list.

### Glass Tine (FM EP)

Algorithm 21: OP3 → OP1 and OP2; OP6 → OP4 and OP5. Four carriers.

- **The body**: OP1 and OP2, both at 1:1, detuned −6 and +6 (±1.5 cents),
  OP2 9 dB lower. The two beat at about 0.5 Hz at A4, 6–8 dB deep: a slow
  shimmer rather than a tremolo. Their decay is two-stage: about −8 dB
  over the first two seconds, then about 6 dB/s, faster up the keyboard.
- **The bark**: OP3, at 1:1, with feedback level 5, drives both bodies.
  Its velocity sensitivity is 7, so its index runs from about 0.2 at the
  lightest touch to about 9 at the hardest. It falls over the first second.
  Keyboard scaling (−EXP to the right of C4) keeps the treble from
  rasping.
- **The bell and the glass**: OP4 and OP5 sit at 6.24× and 17.5×, a
  cantilever tine's second and third modes (6.27 and 17.55 for a uniform
  beam). Both are fully velocity-sensitive. They die within about a
  second, sooner up the keyboard, and are cut away to the right of C4.
- **The tick**: OP6, at 1:1, strikes both tine modes with a burst of
  index. It falls 20 dB within a few milliseconds and then fades. At a
  hard touch the result is a knock of inharmonic clusters; at a light one
  it is nothing.
- **The pitch**: the pitch EG starts the note about 8 cents sharp and
  settles it at R2 = 35 (about 200 ms).

| Op | Role | Ratio | Rates R1–R4 | Levels L1–L4 | OL | Vel | RS | Scaling | Bri |
|---|---|---|---|---|---|---|---|---|---|
| 1 | body | 1.00, det −6 | 96 14 18 52 | 99 88 0 0 | 99 | 1 | 3 | | |
| 2 | body (chorus) | 1.00, det +6 | 96 14 18 52 | 99 88 0 0 | 88 | 1 | 3 | | |
| 3 | bark (FB 5) | 1.00 | 96 26 17 52 | 99 86 70 0 | 90 | 7 | 3 | R −EXP 40 from C4 | 12 |
| 4 | bell | 6.24 | 97 33 99 60 | 99 0 0 0 | 91 | 7 | 5 | R −LIN 30 | 6 |
| 5 | glass | 17.51 | 98 40 99 70 | 99 0 0 0 | 78 | 7 | 5 | R −EXP 60 | 6 |
| 6 | strike | 1.00 | 98 66 30 60 | 99 56 0 0 | 76 | 7 | 4 | | 8 |

Pitch EG: rates 99 35 99 99, levels 52 50 50 50. Key sync on. The page's
gain is 0.93, which matches the old FM EP's loudness within 0.5 dB.

### Knuckle (FM bass)

Algorithm 16: OP2 → OP1; OP4 → OP3 → OP1; OP6 → OP5 → OP1; feedback on
OP6. One carrier.

- **The body**: OP1 at 1:1. It reaches full level in about 1 ms and falls
  to −7 dB over a quarter second, then on to about −21 dB. Velocity
  sensitivity 3 lets the low end move little.
- **The pop**: OP3 at 1:1, driven by OP4 at 3×, so it is itself a rich
  modulator. Velocity sensitivity 7. A hard note opens wide, to the top of
  the spectrum for a bass, and closes to the body within about 150 ms. A
  soft note never opens.
- **The clank**: OP2 at a fixed 1.58 kHz, a burst a few milliseconds long
  straight into the carrier. It puts a comb of the note's harmonics
  around 1.6 kHz, the same at every pitch. That keeps the click in the
  upper mids across the range instead of turning shrill up the neck.
  Velocity sensitivity 7: only hard notes reach it.
- **The growl**: OP5 at 1:1, driven by OP6 (whose feedback roughens it),
  adds a gentle ladder of low harmonics under the whole note. Every index
  stays low enough in the sustain that the fundamental leads.
  Keyboard scaling to the right of E2 takes the edge off the high notes.
- **The release**: every operator lets go at R4 = 66, which is about
  40 ms, eased in.

| Op | Role | Ratio | Rates R1–R4 | Levels L1–L4 | OL | Vel | RS | Scaling | Bri |
|---|---|---|---|---|---|---|---|---|---|
| 1 | body | 1.00 | 92 34 23 66 | 99 90 72 0 | 99 | 3 | 2 | | |
| 2 | clank | fixed 1585 Hz | 97 66 99 80 | 99 0 0 0 | 80 | 7 | 0 | | 6 |
| 3 | pop | 1.00 | 98 45 30 66 | 99 66 55 0 | 90 | 7 | 3 | R −LIN 30 from E2 | 12 |
| 4 | pop's modulator | 3.00 | 98 50 30 66 | 99 60 40 0 | 84 | 5 | 3 | | |
| 5 | growl | 1.00 | 95 35 25 66 | 99 92 86 0 | 72 | 3 | 2 | R −LIN 20 from E2 | 6 |
| 6 | growl's modulator (FB 7) | 1.00 | 95 99 99 66 | 99 99 99 0 | 82 | 1 | 0 | | |

The page's level is 0.33, which matches the old FM bass's loudness within
0.5 dB on the demo groove.

## As good as the old engine? Three blind rounds

The reference renders of the removed engine were played against the same
phrases on the new one: the two demos, plus a chord and a bass note each
played soft then hard. Each round, a critic agent got the WAV pairs
unlabelled and shuffled A/B. It had no access to the code, and a fresh
critic was used for rounds 2 and 3. It judged realism against §8,
velocity, attack, decay and chorus, and clicks and aliasing.

| Round | FM EP | FM bass | What changed afterwards |
|---|---|---|---|
| 1 | **old better** (65 %): the new one's tone colour barely followed the touch on the page (brightness +4.5 dB soft→hard against the old one's +30 dB), soft notes were too bright, and no onset pitch drop could be measured. The new one won on chorus (slow, 6–12 dB) and on how fast the bell dies | **new better** (60 %): a solid fundamental, a fast upper-mid pop, louder hard notes, a tight release | Squared velocity at the pages; bell and glass fully velocity-sensitive; the pitch EG made exponential so the drop lasts; bass pop lengthened, clank tamed |
| 2 | **new better** (medium-high): bell burst then near-pure tone, slow 0.4 Hz chorus 6–8 dB deep, 7–11 cents of struck pitch settling, +25 dB of brightness for +5 dB of level, no noise floor (the old one has one at −94 dBFS) | **new better** (high): pop +19 dB with velocity while the low end holds, the pop collapsing within 0.2 s; but a tick at each release, and no growl in the body | Release eased in; a growl branch; the clank moved to its own operator at 1.6 kHz; a stronger bark at the top and a sharper, shorter tick |
| 3 | **new better** (75 %), both pairs: an inharmonic, glassy attack that loses 20 dB in 250–300 ms while the body falls at 2–3 dB/s; attack brightness 5× from soft to hard over 3.3 dB of level; a 0.4 Hz chorus 4–9 dB deep on every note; no hiss (the old one has a floor 74–84 dB under the signal) | **new better** (80 %), both pairs: the pop at 2.4–3.3 kHz falling 20 dB in 35–45 ms; +4.8 dB louder hard; −40 dB 64 ms after the key, so the line stays dry; no clicks. The old one's sustained buzz is still more growl than ours | (the last round) |

The demo renders, old against new, are in the task's scratch area (see the
report). They aren't checked in.

## Tests

`tests/fm_tests.cpp` (FmTests) checks the spec's §9 targets:

- **Pitch:** the INIT voice, ratios, fixed frequencies, detune, the pitch
  EG's ends, vibrato depth, and LFO speed and delay.
- **Envelope times:** 3 minutes and 40 s at rate 0, a rise always faster
  than a fall, rate 99's ≤ 5 ms and ≤ 1 ms, dB-linear decays, key-off and
  re-strike without a jump, and rate scaling's ×4–6.
- **Levels:** levels, scaling, velocity, AM depth, and carrier
  compensation.
- **Spectra:** spurs under −100 dBFS, the Bessel null and sideband ratio,
  and clean-mode aliasing under −60 dB (vintage measured).
- **Algorithms:** every algorithm's routing, operator by operator.
- **Feedback and timing:** same-sample modulation, feedback only where
  listed, a pure sine at feedback 0, and no hunting at 7.
- **Voices:** 16 voices with a click-free 17th, and no NaN, denormals or
  leftover cost.
- **CPU.**
- **The patches:** the EP's bark against velocity, its decay across the
  keyboard and its shimmer; the bass's pop against velocity and its dead
  stop; re-strikes without clicks.
- **The pages:** the saved slots (FM EP = 21, FM = 17) and their reopening,
  and velocity on the pages.

## Open points

- **From the last critique round.** The EP's onset pitch drop is subtle
  (about 3 cents measured on chords); it could scale with velocity
  (5–15 cents). The bass's body is close to a pure sine after the pop.
  The critic would like a little more growl, and on hard notes the low
  end dips 2–3 dB under the pop.

- **CPU.** Clean mode is about twice the old engine's per voice. The
  operator loop could be vectorised over a control tick (a polynomial
  sine instead of the table) for every algorithm except 4 and 6, whose
  cross feedback runs sample by sample.
- **Unused panel features.** Controllers (mod wheel, aftertouch, breath)
  and portamento modes are not wired to any page. The engine has
  portamento (a glide rate in `Voice::setPitch`). The Bass page glides by
  itself.
- **Fixed-frequency operators follow the pitch EG, LFO and bends.** The
  spec marks this as its inference [§1.4], to be confirmed by ear.
- **The atmos page's "City pop" texture** has its own small two-operator
  electric piano (`src/atmos.cpp`). It is independent of this engine and
  was not touched.

## Clean-room statement

The engine and patches were written from
[docs/fm-cleanroom-spec.md](fm-cleanroom-spec.md) alone, a behavioural
specification compiled from hardware documentation, die-level
reverse-engineering, patents and papers. Its sources are listed in
[docs/fm-cleanroom-sources.md](fm-cleanroom-sources.md). No source on that
list was opened during stage 2: the spec's statements, with their tags,
were the whole technical input.

- **No emulator code** was read: not MSFA or Dexed, nor any other FM
  synthesiser's source, nor any write-up reproducing their code or tables.
  The engine removed in commit 1959303 (`src/dx7.h` and its tests, docs
  and demos) was not looked at, in this or any other worktree.
- **No Yamaha patch data** was used: no cartridge, sysex, patch list or
  parameter dump. Both patches are designed here, as described above.
- **The reference renders of the old engine** (WAVs only) were used for
  two things. One was blind A/B judgement. The other was broad
  comparisons: overall loudness, brightness against velocity, decay rates,
  and whether a pitch drop or chorus was there, read from spectrograms and
  band energies. Nothing was fitted to them sample by sample or by
  spectral matching.
- **Other files read:** tenfold's own code that the engine plugs into
  (`src/chords.h`, `src/bass.h`, `tests/*`, `docs/PARTS.md`, the README)
  and the two reference note scripts (`fm-ep.tf`, `fm.tf`, tenfold's own
  demo phrases). No web pages were opened.
- **General knowledge:** standard DSP and acoustics. That covers FM and
  Bessel functions, halfband and Kaiser filter design, Butterworth
  biquads, Catmull-Rom interpolation, and the modes of a cantilever beam
  (1 : 6.27 : 17.55), which give the EP's bell ratios.
