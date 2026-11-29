# The Yamaha DX7, E.PIANO 1 and the FM bass: the instrument, in numbers for a model

Compiled 2026-11-29. Bracketed tags such as [MSFA] point to the source list
at the bottom.

Each value is marked by where it comes from:
- **rom**: the factory voice data itself (ROM1A, as dumped to sysex and
  converted to JSON in [DXP]).
- **hw**: the hardware, from Yamaha's service manual or die-level
  reverse engineering [SVC][KS].
- **msfa**: measured from a DX7 and implemented in MSFA / Dexed [MSFA].
- **pub**: stated in another published source.
- **calc**: my arithmetic on the above.
- **inf**: my inference, with nothing published on it.

**What is modelled is the synthesiser, not a Rhodes.** The DX7 is the
physical instrument here. Its "physics" is its chips: the EGS (envelope
generator) and OPS (operator) ICs, the DAC and the analogue output stage.
E.PIANO 1 is a patch, its voice data a set of numbers. A listener who knows
the instrument knows that patch, so tenfold plays the patch's own numbers
through the chips' own arithmetic. Nothing is re-voiced to taste.

---

## 0. Numbers for the model (summary table)

| Quantity | Value | Tag | Source |
|---|---|---|---|
| Synthesis | 6 sine operators a voice, phase modulation, 32 algorithms; 16 voices | hw | [SVC], [KS] |
| Internal rate | 49.096 kHz (a 786 kHz digital clock, 16 slots) | hw / calc | [KS] |
| DAC | BA9221 12-bit (sign + 11 bits), behind a scaler of ÷1, ÷2, ÷4, ÷8 set by 2 exponent bits from the OPS: a small float | hw | [KS], [SVC] |
| Output level step | 0.75 dB a step of output level (OL 0–99 → 0–127 on the chip scale; under 20, a table) | msfa | [MSFA] env.cc |
| EG level step | `scaleoutlevel(L) >> 1`, so effectively 0.75 dB per two steps | msfa | [MSFA] |
| EG rate | qrate = R·41/64 + rate scaling; increment (4 + qrate mod 4) · 2^(qrate/4); decay linear in dB | msfa | [MSFA] env.cc |
| Attack shape | jumps to level 1716/4096 of the log scale at once (about −50 dB of full), then closes on the target by (17 − level) × increment: fast at first, slowing near the top | msfa | [MSFA] env.cc |
| Re-trigger | a key struck again starts stage 1 from the envelope's current level | msfa / inf | [MSFA] `keydown` |
| Velocity | 64-entry table, ((sens · (table − 239) + 7) >> 3) << 4 microsteps added to output level; sens 7: +5.3 dB at 127, −10.5 dB at 64, −31.6 dB at 20 | msfa / calc | [MSFA] dx7note.cc |
| Keyboard rate scaling | x = clamp(note/3 − 7, 0, 31); qrate += sens·x/8 (sens 0–7) | msfa | [MSFA] |
| Keyboard level scaling | group = (note − bp − 17 ± 1)/3; linear: group·depth·329/4096 steps; exponential: a 33-entry table | msfa | [MSFA] |
| Feedback | input = (y[n−1] + y[n−2]) / 2^(9 − fb), the two-sample average stops the loop hunting | msfa | [MSFA] fm_op_kernel.cc |
| Modulation depth | an operator's output Q24 at 2^(level − 14); level 99 with no velocity offset is 2.0 cycles of phase, i.e. a peak index of 4π ≈ 12.6 rad | msfa / calc | [MSFA] |
| Detune | Δlog₂f = 0.0209·e^(−0.396·log₂f)/7 · log₂f · det; ≈ 1.2 c a step at C4, 1.8 c at E2, 0.6 c at D6 | msfa | [MSFA] dx7note.cc |
| Coarse 0 | ratio 0.5 | rom / hw | [SVC] |
| E.PIANO 1 | ROM1A 11, algorithm 5, feedback 6, key sync off, LFO depths 0, pitch EG flat | rom | [DXP] |
| BASS 1 | ROM1A 15, algorithm 16, feedback 7, key sync on, transpose C2 | rom | [DXP] |

### E.PIANO 1, operator by operator (rom [DXP])

| OP | role (alg 5) | ratio | det | OL | vel | KRS | R1–R4 | L1–L4 | level scaling |
|---|---|---|---|---|---|---|---|---|---|
| 1 | carrier | 1.00 | +3 | 99 | 2 | 3 | 96 25 25 67 | 99 75 0 0 | — |
| 2 | → OP1 | **14.00** | 0 | 58 | **7** | 3 | 95 50 35 78 | 99 75 0 0 | — |
| 3 | carrier | 1.00 | 0 | 99 | 2 | 3 | 95 20 20 50 | 99 95 0 0 | — |
| 4 | → OP3 | 1.00 | 0 | 89 | 6 | 3 | 95 29 20 50 | 99 95 0 0 | — |
| 5 | carrier | 1.00 | −7 | 99 | 0 | 3 | 95 20 20 50 | 99 95 0 0 | — |
| 6 | → OP5, feedback 6 | 1.00 | +7 | 79 | 6 | 3 | 95 29 20 50 | 99 95 0 0 | D3, right −LIN 19 |

### BASS 1 (rom [DXP])

| OP | role (alg 16) | ratio | OL | vel | KRS | R1–R4 | L1–L4 | level scaling |
|---|---|---|---|---|---|---|---|---|
| 1 | the carrier | 0.5 | 99 | 0 | 7 | 95 62 17 58 | 99 95 32 0 | A2: left +LIN 57, right −LIN 14 |
| 2 | → OP1 | 0.5 | 80 | 0 | 7 | 99 20 0 0 | 99 0 0 0 | — |
| 3 | → OP1 | 0.5 | 99 | 3 | 6 | 88 96 32 30 | 79 65 0 0 | — |
| 4 | → OP3 | **5** | 93 | 5 | 5 | 90 42 7 55 | 90 30 0 0 | — |
| 5 | → OP1 | 0.5 | 62 | 3 | 7 | 99 0 0 0 | 99 0 0 0 | C#4: left −LIN 75 |
| 6 | → OP5, feedback 7 | **9** | 85 | 7 | 1 | 94 56 24 55 | 93 28 0 0 | — |

---

## 1. What the DX7 is

The DX7 (1983) makes every sound from sine waves. An *operator* is a sine
oscillator with its own envelope generator. Its output either goes to the
output (a *carrier*) or is added to the phase of another operator (a
*modulator*). Chowning's FM [CH73] is in practice phase modulation: the
modulator's output is added to the carrier's phase, not to its frequency.
A modulator at frequency ratio r and peak deviation I (the index, in
radians) gives the carrier sidebands at f·(1 ± k·r), with amplitudes set by
Bessel functions J_k(I). So the index sets brightness, and the index is the
modulator's output level. Because each operator's level has its own
envelope, the spectrum changes over time.

The chips [KS]:
- the **OPS** computes the operators. It has no multipliers: it works in
  logarithms, a log-sine ROM plus an exponential ROM.
- the **EGS** computes the envelopes and level scalings in the same log
  domain.

That is why everything about a DX7's level is in steps of dB, and why its
envelopes are straight lines in dB.

### Algorithm 5
Three independent two-operator stacks, 2→1, 4→3, 6→5. OP6 has
self-feedback. OP1, 3 and 5 are carriers. Each stack is a simple FM pair,
and the three are summed.

### Algorithm 16
One carrier, OP1, with three modulating branches: OP2 alone, OP4→OP3, and
OP6→OP5 with feedback on OP6. All of them feed OP1's phase.

---

## 2. The E.PIANO 1 sound, from its numbers

**The tine and the bell.** OP2 runs at 14 times the note and modulates
OP1. That puts sidebands at 13f and 15f, then 27f and 29f, a cluster high
above the note: the metallic "ding" of a struck tine (rom; calc).

OP2 has the patch's highest velocity sensitivity (7) and a low output
level (58):
- played softly, the tine is barely there;
- played hard, it rings out.

Its envelope (R2 50, R3 35) takes the ding away in a few hundred
milliseconds, about 130 dB/s down to L2 at C4 (calc from [MSFA]). The body
rings on far longer.

**The bark.** OP4 modulates OP3 at 1:1 with a fairly high level (89) and
velocity sensitivity 6. At 1:1, FM gives every harmonic, so a hard strike
fills in harmonics 2–8: the nasal, barking "Rhodes driven hard" quality.
Its stage-2 rate of 29 against the carrier's 20 makes the bark fade faster
than the note.

**The warm stack.** OP6 (feedback 6) modulates OP5 at 1:1:
- OP6 keyboard-scales down above D3 (−LIN 19), so high notes are purer;
- OP5's velocity sensitivity of 0 gives the note a floor that does not
  vanish when played softly.

**The chorus.** The carriers are detuned OP1 +3, OP3 0, OP5 −7. With the
detune curve measured from a DX7 (about 1.2 cents a step at C4) [MSFA],
the three fundamentals sit within about 12 cents of each other. They beat
at a fraction of a hertz to about a hertz. The held note's level swells and
sinks slowly: the DX7 EP's characteristic shimmer, with no chorus unit.

OP6 (+7) against OP5 (−7) also moves the warm stack's modulation phase,
which colours the beating (calc).

**Decay.** The carriers' rates 20–25 with key scaling 3 give a straight-line
decay of about 4–8 dB/s at C4 and twice that two octaves up (calc). A held
note sounds for well over 10 s, as a Rhodes does.

The release rates 50–67 take a let-go note away in a few hundred
milliseconds, with more at the top of the keyboard:
- OP1 (R4 67): ≈ 780 dB/s at C4;
- OP3/OP5 (R4 50): ≈ 130 dB/s, so the last of the note lingers ~0.5 s.

**Velocity.** The carriers (sens 2, 2, 0) change level by only a few dB
over the velocity range. The modulators (7, 6, 6) change by up to 37 dB.
A DX7 electric piano gets louder mainly by getting brighter. This is the
"velocity-to-modulation-index" response that made it so expressive next
to analogue synths (pub; rom; calc).

**Stereo.** The DX7 is mono. The typical record sound adds an external
chorus or a stereo spread (pub). tenfold keeps the DX7 mono at heart and
places notes slightly across the stereo field by pitch (inf, a
mixing choice).

## 3. The FM slap bass

The "Lately Bass" is a TX81Z preset (1987, 4 operators, 8 waveforms). It is
named after Stevie Wonder's "Lately", where it was not used: the name is
Yamaha's. It became one of the most-used bass sounds of the late 80s and
90s (pub [PN][GS]). Its DX100 cousin "Solid Bass" is described as nearly
identical: a two-operator core whose modulator level and envelope do the
punch, plus one operator using a non-sine waveform (pub [GS][PN]).

I could not retrieve the TX81Z factory bank's numbers here. The DX7's own
factory FM bass, ROM1A BASS 1, is the same idea on six operators, and its
data is exact. So the Bass page plays BASS 1 (rom):
- **the body.** OP1, the carrier, runs at ratio 0.5: an octave below the
  key, which the cartridge transposes down another octave (C2).
- **the body.** OP2 at 0.5 modulates the carrier 1:1 with about 2.4 rad
  of index. With R2 20 and rate scaling 7 it falls only a few dB a second,
  so it is the tone's body, not a transient (calc).
- **the clank.** OP4 (5:1) drives OP3. It gives the hollow, nasal
  attack.
- **the "pop" that isn't there.** OP6 (9:1, feedback 7) drives OP5, but
  OP5's level scaling (left depth 75 below C#4) takes it far down: an index
  of 0.004 rad at 41 Hz, 0.08 at 110 Hz, 0.23 at 165 Hz and 0.66 at 220 Hz
  (calc, at velocity 127). At the bottom of the bass it is silent; an
  octave up it adds a faint pop.
- **velocity.** OP4 has velocity sensitivity 5: hit hard and the clank comes
  up 20–25 dB, the slap. OP3, which it drives, adds 3 more (calc).
- **sustain and stop.** OP1 sustains at L3 32 while the key is held, and
  rate scaling 7 makes the high notes shorter. Let go, R4 58 with scaling
  7 takes it about 17–30 dB down in 50 ms and 35–60 dB in 100 ms, faster up the neck (calc; measured).
- **key sync.** On, so every note starts its oscillators at phase zero.
  That is part of why FM basses punch identically every time (hw/pub).

---

## 4. The DX7's quirks that are its colour

- **Exponential envelopes in rate/level stages.** Decays are straight in
  dB; attacks jump and then close exponentially; level 1 to level 4 with
  rates 1 to 4; a sustain at L3 while held [MSFA].
- **Re-strike from the current level.** Envelopes never reset to zero on a
  new key [MSFA].
- **12-bit floating DAC.** Within the top 18 dB of full scale, the
  quantisation error rides on the signal, about 66 dB under it. Below an
  eighth of full scale it is a fixed fine floor of 1/16384 (no dither).
  Quiet tails turn grainy rather than hissy, the DX7's "digital" sheen
  [KS] (calc).
- **Feedback averaging.** The two-sample average gives a stable
  sawtooth-like spectrum up to feedback 6. Feedback 7 starts to turn
  noisy and gritty [MSFA].
- **Detune that is not constant in cents.** Large at the bottom, small at
  the top [MSFA].
- **49.096 kHz.** At the top of the keyboard the 14:1 tine's sidebands pass
  Nyquist and fold back. A DX7 does this too; tenfold runs at the host rate
  (48 kHz), close to it (hw; inf).
- **Output filtering.** After the DAC, the sample-and-hold and the
  analogue output stage roll off the top. The service manual's filter is
  not quantified in what I could read. A 2-pole low-pass at 12 kHz is my
  stand-in (inf).

---

## 5. Playing technique

**The DX7 EP in the 80s ballad and pop.** Sustained chords with the sustain
pedal, voiced in the middle register. They are played medium-soft so the
tine just chimes, and harder at climaxes, where the bark and bell come
up. Comping uses short chords struck on the beat, released between. The
DX7 EP almost always sits with a chorus or a slow stereo spread (pub).

**The FM bass.** Played like a slap or pick bass:
- short notes, with rests that are true silence (the release is instant);
- velocity accents on the downbeats and the "pops";
- octave jumps;
- the occasional fingered legato, which in mono mode does not re-strike
  the envelopes (hw: mono mode, fingered portamento).

---

## Sources

- **[MSFA]** R. Levien, *Music Synthesizer for Android* (2012–), and its
  continuation in Dexed (P. Gauthier et al.): `source/msfa/env.cc`,
  `dx7note.cc`, `fm_core.cc`, `fm_op_kernel.cc`, `exp2.h`. The envelope,
  scaling and detune constants are measured against a DX7.
  https://github.com/asb2m10/dexed
- **[KS]** K. Shirriff, *Yamaha DX7 chip reverse-engineering*, parts I–VI,
  2021–22, especially part V, "the output circuitry". It covers the
  12-bit DAC, the ÷1/2/4/8 scaler (sign, 11-bit mantissa, 2-bit exponent),
  the 786 kHz output clock and the log-sine/exp ROMs.
  https://www.righto.com/2022/02/yamaha-dx7-chip-reverse-engineering.html
- **[SVC]** Yamaha, *DX7 / DX9 Service Manual*: OPS with sine table, BA9221
  DAC. https://archive.org/details/synthmanual-yamaha-dx-7-and-dx-9-service-manual
- **[DXP]** J. Sullivan, *dx7-patches*: a JSON rendering of Glenn Scott's DX7
  sysex collection, including the eight factory ROM banks (ROM1A:
  `epiano-1.json`, `bass-1.json`). https://github.com/itsjoesullivan/dx7-patches
- **[CH73]** J. Chowning, "The synthesis of complex audio spectra by means
  of frequency modulation", *J. Audio Eng. Soc.* 21(7), 1973.
- **[PN]** Polynominal, *Lately Bass (Yamaha TX81Z / DX100)*: the TX81Z's
  second algorithm; operator 3 on wave 5.
  https://polynominal.com/lately-bass-yamaha-tx81z-dx100/
- **[GS]** Gearspace thread "Solid Bass / Lately Bass": Solid Bass ≈ Lately
  Bass, differences in velocity and operator levels.
  https://gearspace.com/threads/solid-bass-lately-bass.783463/
