# FM: a Yamaha DX7, its electric piano and its bass

Two sounds share one engine, `src/dx7.h`. That engine is a DX7 voice run by the DX7's own arithmetic:

- **FM EP**, the last sound on the Chords page. The DX7 plays its factory voice
  E.PIANO 1 (ROM1A 11, algorithm 5): the FM Rhodes of a thousand 80s
  ballads.
- **FM**, the last sound on the Bass page. The DX7 plays its factory voice
  BASS 1 (ROM1A 15, algorithm 16): a punchy FM slap and synth bass of the
  Lately Bass / Solid Bass kind.

The numbers, and where each comes from, are in
[fm-research.md](fm-research.md).

## Playing FM EP (Chords)

- **How hard the chord lands** is the DX7's key velocity, with pressing
  harder adding to it. Velocity on a DX7 is modulation index:
  - soft: a round, almost sine-like electric piano, the tine a faint
    shimmer;
  - hard: the bark (harmonics 2–8 from the 1:1 stacks) and the bell (the
    14:1 tine's sidebands at 13 and 15 times the note) ring out, then fall
    away within a fraction of a second while the body rings on.

  It gets a little louder too. Mostly it gets brighter, as the real one
  does.
- **Holding** keeps the keys down. The note decays through the DX7's
  envelopes, straight lines in dB, faster up the keyboard, for many
  seconds. The three carriers, detuned +3/0/−7 steps, beat slowly against
  each other: the DX7 EP's chorus, with no chorus unit.
- **Letting go** is the keys let up. The release rates take the chord away
  in a few hundred milliseconds.
- **The gate patterns** (Shift+← →) play the chord rhythmically, each hit
  a strike and each gap a release, as a keyboardist comps.
- **Sliding to another chord** strikes the new keys on fresh voices while
  the old notes finish their release under them, as the DX7's voice
  rotation does, so nothing clicks.
- **Twist, − +, and the height in the row** turn the brilliance: every
  modulator's output level up or down by up to 10 steps (7.5 dB of
  index), as a player editing the patch would. The carriers are left alone.
- **The voicing** spreads the chord with the root an octave down in the
  left hand. Notes are struck a few milliseconds apart, bottom to top,
  with the melody note a little firmer.

## Playing FM (Bass)

- **A light or medium press** plays a round, hollow synth bass: the
  half-ratio carrier under its 1:1 body modulator.
- **A hard press, or an accent,** slaps. The 5:1 clank (OP4→OP3) has
  velocity sensitivity 5, so it comes up by 20–25 dB and is gone within a
  quarter of a second. (The cartridge's 9:1 feedback stack, OP6→OP5, is
  scaled away below C#4: silent at the bottom (0.004 rad at 41 Hz). It
  creeps in an octave up (0.2 rad at 165 Hz, 0.7 at 220 Hz) as a faint
  metallic pop, on a DX7 as here.)
- **Holding** sustains (OP1's level 3). **Letting go** stops it dead: the
  release, with rate scaling 7, is about 17–30 dB down in 50 ms and
  35–60 dB in 100 ms, faster up the neck.
- **Another note while one is held** is fingered legato, the DX7 in mono
  mode: the pitch moves and the envelopes go on, so no new slap.
- **− + and the twist** (BRILL) turn the brilliance. Grit pushes it up,
  and the wobble moves it on the tempo. The DJ filter, octave, roll and
  bend rows work as on every bass sound.

## The model

`dx7::Voice` is one DX7 voice. It keeps no table of samples, and nothing
in it is a filter imitating FM:

- **Operators**: six sines (a 4096-point table, interpolated), phase
  modulated in the order the chip computes them, OP6 first. They are
  routed by the 32 algorithms as MSFA encodes them, and summed on the
  carriers.
- **Feedback**: the operator's last two outputs, averaged and scaled by
  2^−(9 − fb), go back into its own phase. The averaging is the DX7's.
- **Frequencies**: ratio (coarse 0 = 0.5), fine, and the detune curve
  measured from a DX7. The patch's master tune centres the detuned
  carriers' beating on the note (`Patch::centreCents`, +4 cents for
  E.PIANO 1, the same on every key, as the DX7's master tune knob is). That
  moves all operators together, so every beat between them is untouched.
- **Voice rotation**: `dx7::Key`, four voices a key. A key struck while
  its last note still sounds gets a voice that has finished (or the
  quietest), and the last note finishes its release beside it, as the DX7
  in poly mode does. A chord changed after a short gap keeps the old
  chord's tails at their own pitches. A key-synced bass note starts from
  phase zero and silence whenever its voice's carriers are 60 dB down,
  which four voices make every note of a sixteenth-note line.
- **Envelopes**: a port of MSFA's envelope generator. Q24 log levels,
  `qrate = R·41/64 + rate scaling`, increments of `(4 + q%4) << q/4`
  (ticked every 16 samples and rescaled from MSFA's 44.1 kHz/64-sample
  timing), the attack's jump and exponential approach, release from any
  stage, and a re-strike that climbs from the current level.
- **Scalings**: output level through the chip's table (0.75 dB a step).
  Keyboard level scaling around the break point, keyboard rate scaling,
  and key velocity through the DX7's 64-entry table into every operator's
  level.
- **Key sync**: BASS 1 resets its oscillators to phase zero on every note,
  but only when the voice is quiet. Re-struck while ringing, the phases run
  on, so there is no click. E.PIANO 1 has key sync off.
- **DAC**: the output is quantised as the DX7's DAC and scaler do it
  (`dacQuantize`): sign, 11 bits, and a 2-bit exponent. Then a 2-pole
  output low-pass at 12 kHz and a DC block. On the Chords page every FM EP
  note goes through one shared DAC (`EpRig`, one DX7). The bass has its
  own.

**Cost**: one voice is about 20 ns a sample on this machine, about 0.1 %
of a core in real time. A six-note FM EP chord through the whole studio
is about 3.6 % of an 8 ms block (`Dx7Tests::aVoiceCostsLittle`).

**Wiring**:
- Chords: `StyleDef::FmEpOsc`, `Bus::FmDac`, `ChordVoice::Note::fm`.
  Notes are struck by `strumOnHits`; they are excluded from the generic
  filter and gain-by-velocity because the DX7 sets both itself.
- Bass: `Recipe::dx7`, `renderFmBass`, `fmbPluck`, `fmbPost`, after the
  P-Bass's pattern.

Saved songs store indices. FM EP is Chords sound 21 and FM is Bass sound
17, both appended at the end.

**Tests**: `tests/dx7_tests.cpp` (`bin/test Dx7Tests`). They cover:
- the ROM data and the scalings against MSFA;
- the envelope rates in dB/s, the attack, keyboard rate scaling, release;
- velocity as index, the tine's decay, brilliance;
- pitch across the keyboard;
- the chorus (against the same voice with the detune removed) and the
  feedback;
- the DAC's steps and noise;
- NaN and denormals at three sample rates;
- re-strike clicks;
- both pages' articulations;
- saved indices and save/reopen by name;
- CPU.

## Critique

Three critique rounds judged renders and analysis against the real
instrument. Rounds 1 and 2 found and fixed:
- velocity that could not reach 127;
- a shared DAC that clipped big chords;
- levels on the master limiter;
- no DX7 voice rotation (stale key sync on fast bass lines, chord tails cut
  or re-pitched);
- a step-based master tune;
- clamped operator frequencies;
- a velocity jump on the bass;
- wrong notes on BASS 1's operators.

Round 3 found nothing major left: "E.PIANO 1 by its bark-and-bell strike,
BASS 1 by its hollow, round body that slaps when hit hard". Its two minor
points (release figures, a peak quoted) are corrected here.

Showcase renders: `docs/parts/chords/fm-ep.tf` and `docs/parts/bass/fm.tf`.

## Open points

- **The TX81Z's own Lately Bass** (4 operators, a non-sine wave on one
  operator) is not modelled. The FM bass is the DX7's own factory FM bass,
  whose numbers are exact.
- **Internal rate**: the engine runs at the host rate, not the DX7's
  49.096 kHz. Aliasing of the very top tine sidebands is therefore close
  to the DX7's, but not identical.
- **The output filter** is a stand-in (2-pole, 12 kHz). The DX7's
  analogue output stage is not quantified in the sources at hand.
- **Not modelled**: the pitch EG and LFO. Both are flat or zero in these
  two patches.
- **The DX7's 16-voice pool** is not modelled as one pool. Each chord note
  (and the bass) has four voices that rotate. A fifth strike within the
  others' releases re-uses the quietest from its current level, without key
  sync.
