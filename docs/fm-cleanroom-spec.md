# Clean-room behavioural spec: a DX7-class 6-operator FM engine

Status: stage 1 of 2 (specification). Stage 2 implements an engine from this document alone.

This document says what the engine must do and how it must sound. It does not say how to code it.
Every number carries a source tag in square brackets. The tags are listed in
`docs/fm-cleanroom-sources.md`. A number tagged **[ours]** is a design choice made for this spec,
because the hardware documents and measurements are silent or vague. Each [ours] choice says what it is
anchored to. The implementer may tune an [ours] value. A sourced value is a requirement.

Source tags used:

| Tag | Source |
|---|---|
| [SH-1] | Shirriff, *Reverse-engineering the Yamaha DX7 synthesizer's sound chip from die photos* (2021) |
| [SH-EXP] | Shirriff, *The Yamaha DX7 synthesizer's clever exponential circuit, reverse-engineered* (2021) |
| [SH-3] | Shirriff, *Yamaha DX7 reverse-engineering, part III: Inside the log-sine ROM* (2021) |
| [SH-4] | Shirriff, *Yamaha DX7 chip reverse-engineering, part 4: how algorithms are implemented* (2021) |
| [SH-5] | Shirriff, *Yamaha DX7 chip reverse-engineering, part V: the output circuitry* (2022) |
| [SH-6] | Shirriff, *Yamaha DX7 chip reverse-engineering, part 6: the control registers* (2022) |
| [OM] | Yamaha DX7 Operation Manual (owner's manual), page numbers as printed |
| [SM] | Yamaha DX7/9 Service Manual, page numbers as printed |
| [DX1] | Yamaha DX1 Owner's Manual, printed pp. 24–30 (same voice architecture as the DX7) |
| [MIDI] | Yamaha DX7 MIDI implementation chart, version 1.6 |
| [P857] | US 4,554,857 (Nishimoto / Nippon Gakki), algorithm-switching operator patent |
| [P447] | US 4,249,447 (Tomisawa / Nippon Gakki), feedback FM patent |
| [TOM] | Bo Tomlyn and Jim Aikin, "How to program the DX7", *Keyboard*, June 1985 |
| [GAB] | Gabrielli et al., JASA 2020: tine electric-piano attack transients (abstract) |
| [NIME11] | NIME 2011 paper on tine/pickup nonlinearity (search abstract only) |
| [SLAP] | Doaré, Fabre, Issanchou, Le Carrou, Touzé, *Applied Acoustics* 129 (2018) (abstract), plus a general description of the slap technique |
| [FMRI] | *FM Synthesis of Real Instruments* (hobbyist PDF), Figure 1 only: DX modulator level vs. Chowning index |
| [ours] | Design choice made for this spec |

Conventions. Key numbers are MIDI note numbers. The DX7 calls MIDI 60 "C3" and tunes it to 262 Hz [OM p.8].
This spec uses Yamaha's octave naming only when quoting Yamaha. "dB" means amplitude dB (20·log10).
"Level" (0–99) is a parameter value, not a dB value.

---

## 0. Architecture overview

* A voice has 6 sine operators (OP1–OP6), one of 32 algorithms, one feedback loop with level 0–7,
  one pitch EG, and one LFO per voice/patch. Each operator has its own 4-rate/4-level amplitude EG
  [OM pp.7–8; SM p.20].
* 16 voices, polyphonic [OM p.9; SH-1]. One operator circuit is time-shared: each output sample computes
  96 operator slots, in the order OP6 for voices 1..16, then OP5 for voices 1..16, down to OP1 [SH-1; SH-4; SH-5].
* The hardware splits into two chips. The EGS (YM21290) computes envelopes and frequencies. The OPS (YM21280)
  generates waveforms, applies algorithms and feedback, and drives the DAC [SM pp.9–16; SH-1].
  The EGS sends each operator slot a 14-bit frequency word (F1–F14) and a 12-bit envelope word (EC1–EC12) [SM p.16–17].
* The OPS adds every gain stage in the log domain and converts to linear once per operator [SH-1; SH-3; SH-EXP; P857].
* Output sample rate: 49,096 Hz [SH-5; SH-4 citing SM]. The service manual timing diagram gives
  20.368032 µs for one full 96-slot cycle [SM p.16], which is 49,096.1 Hz.

A modern engine does not need to copy the time-multiplexing or the bit widths. It must copy the **behaviour**
listed in each section below. Each section says whether a hardware artefact is audible and whether it must be modelled.

---

## 1. Operators

### 1.1 What one operator computes

For each sample n, an operator computes

  out[n] = A[n] · sin( 2π·φ[n] + M[n] )

where φ is the operator's own phase accumulator in cycles (wrapping at 1), M is the phase-modulation input
in radians, and A is the linear gain from the envelope and all level stages.

* Modulation is **phase** modulation. The modulator signal is added to the phase **before** the sine lookup
  [SH-4 (footnote 3: "The modulation is added to the phase angle to create the index into the sine table"); P857
  (adder 52 adds kωt and f(ωm·t), then sine table 53)].
* The amplitude stages (envelope, output level, keyboard level scaling, velocity, LFO amplitude modulation,
  carrier-count compensation) are attenuations in the log domain. They are summed, and then the total is converted
  to linear [SH-1 ("The second and third adders apply the envelope"); SH-4 (COM subtracted from the envelope log);
  P857 ("Since the waveform signal read out from the sine wave table 53 is expressed in logarithm, the addition by the
  adder 54 is equivalent to linear multiplication")].
* The waveform is a pure sine. The DX7 has no other operator waveforms [OM p.7; SH-3].

### 1.2 How the hardware does it (for reference and for "vintage" accuracy)

These facts describe the hardware. The implementer may use them for a bit-faithful mode. A float implementation
that meets the acceptance targets in section 9 is also acceptable.

**Phase.**
* Each operator slot has a phase accumulator in a 96-stage shift register. The adder is described as 23 bits wide,
  pipelined in 4-bit chunks [SH-1]. The patent describes a 96-stage/22-bit register [P857, summarised].
* The phase increment arrives as a **logarithm** (the 14-bit F word). The OPS turns it into a linear increment
  with an exponential ROM [SH-1; SH-EXP].

**Exponential converter** [SH-EXP].
* The input is 14 bits, read as 4 integer bits and 10 fraction bits. It computes 2^x for 0 ≤ x < 16.
* A 10-bit ROM address gives the fraction. The ROM holds round(2^frac·2048) with an implicit leading 1, so 12 bits,
  stored as 256 absolute values with 4-bit deltas between them. The result is then shifted left by the integer part
  (0–15 bits).
* Frequency path: round(2^frac × 2048) << int >> 5, which gives 22 bits. Signal path: round(2^frac × 2048) << int >> 13,
  which gives 14 bits. With integer part 0, the signal path outputs 0.
* Consequence: pitch is quantised to 1/1024 octave (≈ 1.17 cents) in the hardware. This applies to every pitch
  source: ratio, detune, pitch EG, LFO and bend.

**Log-sine ROM** [SH-3].
* The input is 12 bits of phase. The top bit is the sign (it negates the final output). The next bit mirrors the
  quarter-wave address. The remaining 10 bits address a quarter wave.
* Entry n stores round(1024 · (−log2 sin(ω))) with ω = (n + 0.5)/1024 · π/2. The half-step offset avoids log(0) and
  avoids a repeated value at the mirror point.
* Output: 14 bits of −log2(|sin|), as 4.10 fixed point. The ROM holds every fourth entry as an absolute value
  plus three deltas.
* The sine attenuation (log2 units, 1/1024 octave per LSB) is added to the envelope attenuation. The sum goes
  through the exponential converter (signal path) to give the linear magnitude. The sign bit is applied last.
* Consequence: the total attenuation range is the 4-bit integer part, i.e. 16 doublings ≈ 96 dB.
  This matches the DX1 manual, which gives the lowest EG level as −96 dB [DX1 p.24].

**Operator output.** Two's complement, 15 bits (sign + 14) [SH-5].

**Is any of this audible?**
* The 1.17-cent pitch quantisation is audible only as slight mistuning in slow detune beats and in very slow pitch-EG
  or portamento sweeps (zipper-like steps). [ours] Do not model it by default. Offer it in an optional vintage mode.
* Amplitude resolution (1/1024 octave ≈ 0.0059 dB per step, 14-bit linear) sets a noise floor about 84 dB below
  full scale for each operator. [ours] Not required.

### 1.3 Frequency: ratio mode

* Each operator is in **ratio mode** (it tracks the key) or **fixed mode** (it ignores the key) [OM p.7].
* Ratio mode, coarse 0–31: coarse 0 gives ratio 0.50. Coarse 1–31 gives ratios 1.00 to 31.00 in integer steps
  [OM p.7 ("the ratio increases from 0.50 to 1.00 and then by integer values to a maximum of 31.00")].
* Fine 0–99: "the maximum available increase in frequency is just under the next available Coarse setting
  (1.99 times F COARSE)" [OM p.7]. The spec therefore uses:

  ratio = C · (1 + fine/100), where C = 0.5 for coarse 0 and C = coarse otherwise.

  Fine 99 gives 1.99·C, as the manual says. The linear-in-fine law (1% of the coarse value per step) is
  [ours], inferred from that endpoint. The panel displays ratios in 0.01 steps for coarse 1, which this law reproduces.
* Operator frequency = note frequency × ratio × detune factor × pitch-EG factor × LFO factor × bend factor.
  All pitch factors multiply, which means they add in the log domain, as in the hardware (section 1.2).

### 1.4 Frequency: fixed mode

* Coarse selects a base of 1 Hz, 10 Hz, 100 Hz or 1000 Hz [OM p.7]. [ours] Coarse values above 3 wrap modulo 4.
* Fine 0–99 raises the frequency up to just under ×10. The highest fixed frequency is 9,772 Hz [TOM].
  9,772 = 1000 × 10^0.99, so the spec uses

  f_fixed = base · 10^(fine/100).

  The exponential law is [ours], inferred from the 9,772 Hz endpoint matching 10^(99/100) exactly and from the fact
  that all hardware frequencies are log-domain words (section 1.2).
* Fixed-mode operators ignore key pitch. [ours] They **do** follow detune, the pitch EG, the LFO and pitch bend,
  because all of these are added in the shared frequency path [SM p.13, items 4, 11–14: the frequency buffer is
  modulated by detune, pitch modulation and pitch ratio data]. Treat this as the default. Mark it in tests as an
  assumption to verify by ear.

### 1.5 Detune

* Range −7..+7 per operator [OM p.7; TOM].
* The manual's worked example: detune turns a 2.00 ratio into "more like 2.001 or 1.998" [OM p.52]. That is
  +0.05 % (+0.9 cent) to −0.1 % (−1.7 cents). The order of magnitude is therefore **about 1–2 cents at the extreme
  setting** in the mid keyboard.
* Detune depends on the key: "Detune data according to key scaling is stored in the detune buffer" [SM p.13, item 11].
* [ours] Proposed law, fitted to these two facts:
  * detune offset in cents = d × c(key), with d = −7..+7,
  * c(key) = 0.25 cent × 2^(−(key − 60)/24), i.e. 0.25 cent per step at middle C, 0.35 at C two octaves down,
    0.18 at C two octaves up.
  * Result: ±1.75 cents at MIDI 60. The beat rate between a 0-detuned and a +7 operator grows about √2 per octave
    instead of 2 per octave, so treble notes do not "chorus" too fast. This matches the manual's use of detune for
    chorusing and beating [OM p.7].
* Detune is a pitch offset. It is not a frequency offset in Hz.

### 1.6 Oscillator key sync

* ON: every operator restarts at the start of the sine cycle (0°) at each key-on [OM p.7; DX1 p.29; SH-6 (OPS
  control-register bits "Set Key Sync" / "Clear Key Sync"; the CPU writes 0x30 or 0x50)].
* OFF: operators keep running freely, so repeated notes differ slightly [OM p.7].
* Key sync is a voice-wide setting (one per patch) in the DX7 register map [SH-6].
* The DX1 manual warns that with sync ON a stolen voice can click ("the 17th note") [DX1 p.29]. See section 6.4.

---

## 2. The 32 algorithms

### 2.1 Graph lists

Transcribed from the "OPS ALGORITHMS of DX7" page of the service manual [SM p.20]. Cross-checked against the
same chart reproduced by Shirriff and against the die's algorithm ROM table [SH-4]. All three agree.
Notation: `a→b` means operator a phase-modulates operator b. **Carriers** go to the output.
**FB** is the feedback loop. `FB: x` means x modulates itself. `FB: x→y` means the output of x is fed back into y.

| Alg | Modulation edges | Carriers | FB |
|---|---|---|---|
| 1 | 2→1; 6→5, 5→4, 4→3 | 1, 3 | 6 |
| 2 | 2→1; 6→5, 5→4, 4→3 | 1, 3 | 2 |
| 3 | 3→2, 2→1; 6→5, 5→4 | 1, 4 | 6 |
| 4 | 3→2, 2→1; 6→5, 5→4 | 1, 4 | 4→6 (output of 4 into 6) |
| 5 | 2→1; 4→3; 6→5 | 1, 3, 5 | 6 |
| 6 | 2→1; 4→3; 6→5 | 1, 3, 5 | 5→6 (output of 5 into 6) |
| 7 | 2→1; 4→3, 5→3; 6→5 | 1, 3 | 6 |
| 8 | 2→1; 4→3, 5→3; 6→5 | 1, 3 | 4 |
| 9 | 2→1; 4→3, 5→3; 6→5 | 1, 3 | 2 |
| 10 | 3→2, 2→1; 5→4, 6→4 | 1, 4 | 3 |
| 11 | 3→2, 2→1; 5→4, 6→4 | 1, 4 | 6 |
| 12 | 2→1; 4→3, 5→3, 6→3 | 1, 3 | 2 |
| 13 | 2→1; 4→3, 5→3, 6→3 | 1, 3 | 6 |
| 14 | 2→1; 4→3; 5→4, 6→4 | 1, 3 | 6 |
| 15 | 2→1; 4→3; 5→4, 6→4 | 1, 3 | 2 |
| 16 | 2→1, 3→1, 5→1; 4→3; 6→5 | 1 | 6 |
| 17 | 2→1, 3→1, 5→1; 4→3; 6→5 | 1 | 2 |
| 18 | 2→1, 3→1, 4→1; 5→4; 6→5 | 1 | 3 |
| 19 | 3→2, 2→1; 6→4, 6→5 | 1, 4, 5 | 6 |
| 20 | 3→1, 3→2; 5→4, 6→4 | 1, 2, 4 | 3 |
| 21 | 3→1, 3→2; 6→4, 6→5 | 1, 2, 4, 5 | 3 |
| 22 | 2→1; 6→3, 6→4, 6→5 | 1, 3, 4, 5 | 6 |
| 23 | 3→2; 6→4, 6→5 | 1, 2, 4, 5 | 6 |
| 24 | 6→3, 6→4, 6→5 | 1, 2, 3, 4, 5 | 6 |
| 25 | 6→4, 6→5 | 1, 2, 3, 4, 5 | 6 |
| 26 | 3→2; 5→4, 6→4 | 1, 2, 4 | 6 |
| 27 | 3→2; 5→4, 6→4 | 1, 2, 4 | 3 |
| 28 | 2→1; 5→4, 4→3 | 1, 3, 6 | 5 |
| 29 | 4→3; 6→5 | 1, 2, 3, 5 | 6 |
| 30 | 5→4, 4→3 | 1, 2, 3, 6 | 5 |
| 31 | 6→5 | 1, 2, 3, 4, 5 | 6 |
| 32 | (none) | 1, 2, 3, 4, 5, 6 | 6 |

Checks the implementer can run on this table:
* Every algorithm has exactly one feedback loop [OM p.25; SH-4 footnote 7].
* Algorithms 4 and 6 are the only ones whose feedback goes into an operator other than the source. The loop runs
  from the bottom of the stack back to the top modulator [OM p.25]. Algorithm pairs 3/4 and 5/6 differ only in the
  feedback loop. With feedback level 0 they sound identical [OM p.25].
* An operator is only modulated by a higher-numbered operator [SH-4 footnote 7]. (Feedback in 4 and 6 is the
  exception: it is a delayed path, see 2.3.)
* Number of carriers per algorithm, from the die ROM's COM field (COM = carriers − 1) [SH-4]:
  1–4: 2; 5–6: 3; 7–15: 2; 16–18: 1; 19–20: 3; 21–23: 4; 24–25: 5; 26–28: 3; 29–30: 4; 31: 5; 32: 6.
  The table above agrees.
* Groups as described in the manual [OM p.52]: 1–6 are two or three stacks ("each stack can be programmed as though
  it were a separate voice"); 7–15 are two carriers, one fed by several modulator branches ("good for electric
  pianos"); 16–18 are one carrier fed by three branches ("good for brass"); 19–32 have progressively more carriers
  and less modulation (organ-like additive use).

### 2.2 Summing and carrier-count compensation

* When several modulators feed one operator, their outputs are **added** (linear sum) and the sum is the phase
  modulation input [SH-4: the memory register "M" accumulates; SEL=2 selects the sum, e.g. algorithms 7 and 8].
* Carrier outputs are added to form the voice output [SH-4].
* **Carrier compensation:** each carrier's level is divided by the number of carriers. "If there are two carriers,
  it controls each carrier level for 1/2. If there are three carriers, it controls each carrier level for 1/3. This is
  done to avoid changing the last level, even when the algorithm is changed" [SM p.17 (COM)]. The die implements this
  as a log subtraction of log2(N), with N = 2..6, before the exponential [SH-4 footnote 8].
  * Required behaviour: carrier gain × 1/N, N = number of carriers in the current algorithm.
  * The die's log table is coarse (log2 3 and log2 5 and log2 6 are approximated in 3 fraction bits) [SH-4].
    The approximation error is below 0.3 dB. [ours] Use exact 1/N.
  * The compensation does **not** apply to modulators [SH-4 (modulators have COM 0)]. Modulation index does not
    depend on the algorithm's carrier count.

### 2.3 Timing inside an algorithm

* The OPS computes OP6 first and OP1 last for each sample. Operator N's modulation is ready when operator N+1's
  output arrives [SH-4]. Therefore every non-feedback modulation path is **same-sample**: a modulator's current
  output modulates its target in the same sample.
* The feedback loop uses the operator's **previous** outputs, i.e. a one-sample delay (section 4).
* Algorithms 4 and 6: the feedback source (OP4 or OP5) is computed after OP6 in each sample, so OP6 sees the
  source's output from the previous sample. [ours, inferred from the OP6→OP1 order in SH-4 and the feedback register
  being loaded when the source runs].

### 2.4 Modulation depth scaling (modulation index)

No allowed source gives the phase deviation produced by a full-scale modulator.

* [ours] A modulator at full output (output level 99, EG level 99, no scaling) produces a peak phase deviation of
  **4π radians** (modulation index ≈ 12.6) on its target. The deviation scales linearly with the modulator's
  linear output amplitude.
* Anchors for this choice:
  * A hobbyist chart of DX-series modulator output level against Chowning modulation index [FMRI] puts index 5 near a
    DX7 output level of 90. Under the level law of section 3.4 (0.75 dB per step), output level 99 is 6.75 dB higher,
    i.e. index ≈ 11. That is in line with 4π ≈ 12.6. The chart is not internally consistent at low levels, so it is
    only an order-of-magnitude check.
  * The OPS output word is 14 bits of magnitude plus sign [SH-5], and the sine ROM takes a 12-bit phase per cycle [SH-3].
    If the 14-bit magnitude were added LSB-aligned to the 12-bit sine-ROM phase, full scale would span ±8192/4096 = ±2 cycles = ±4π.
    The alignment itself is not documented.
* Tuning target for stage 2: a 1:1 carrier/modulator pair with the modulator at level 99 must sound bright and
  buzzy but not noisy, with significant energy up to roughly the 13th harmonic (Carson bandwidth for I ≈ 12).

---

## 3. Levels: envelope generator, output level, scaling, velocity

### 3.1 Envelope parameters and shape

* Each operator has 4 rates R1–R4 and 4 levels L1–L4, each 0–99. Rate 99 is fastest [OM p.8; OM p.26].
* Key-on: the envelope moves from its current level toward L1 at R1, then toward L2 at R2, then toward L3 at R3.
  It holds L3 while the key (or sustain pedal) is held [OM p.26; SM p.14 diagram].
* The service-manual diagram starts the envelope **from L4** at key-on [SM p.14]. On a fresh voice the current
  level is L4.
* Key-off: "the sound immediately moves toward LEVEL 4 at RATE 4. It makes no difference whether the envelope had
  reached LEVEL 3 and was sustaining, had just reached LEVEL 2, or had not yet reached LEVEL 1" [OM p.26].
* Any segment may rise or fall. If L3 > L2, segment 3 is a second attack [OM p.26]. L4 > 0 on a carrier leaves the
  note sounding forever [OM p.26].
* Rates give a speed, not a time. A short level distance at the same rate takes less time [TOM ("T=d/r")].
* **Rising is faster than falling at the same rate value:** "Given any setting (25 in this case), the actual rate of
  change in level will be faster when the level is increasing, and slower when the level is decreasing" [OM p.30].

### 3.2 Level units

* EG level 99 is full output. EG level 0 is −96 dB [DX1 p.24 ("Operator LEVEL is maximum when set at 99, and minimum
  when set at … (−96 dB)")]. 96 dB is exactly the 16-doubling range of the OPS attenuator [SH-EXP; SH-3].
* [ours] All envelope movement happens on a **dB (log-amplitude) scale**. Reasons: the EGS sends a 12-bit log
  envelope word [SM p.17], the OPS adds it to the log-sine [SH-1], and the service manual draws the segments as
  straight lines in level units [SM p.14].
* [ours] Level → attenuation law, used for EG levels and for the operator output level (3.4):

  att_dB(L) = 0.75 · (99 − L)                for 20 ≤ L ≤ 99   (L = 20 → −59.25 dB)
  att_dB(L) = 59.25 + (20 − L) · 1.8375      for  0 ≤ L < 20   (L = 0 → −96 dB)

  Anchors: L = 0 is −96 dB [DX1]. "Half the numerical value (i.e. 50 instead of 99) produces much less than half
  the audible volume" [OM p.8]: L = 50 here is −36.75 dB. Tomlyn calls an envelope level of 50 "still very nearly
  inaudible" [TOM], consistent with about −37 dB under a carrier at 99. 0.75 dB is one eighth of an octave of
  amplitude, which is 128 LSBs of the OPS log scale, so a hardware-style implementation can use integer steps.

### 3.3 Envelope timing

Sourced anchors (hardware observations):

| Situation | Time | Source |
|---|---|---|
| R1 = 0, rise from silence to L1 = 99 (init voice, L4 = 0) | about 40 s | [OM p.29] |
| R1 = 0, rise 00 → 99 | about 90 s | [TOM] |
| R4 = 0, fall from 99 to silence | about 3 minutes ("up to 3 minutes") | [OM p.26; OM p.30] |
| R4 = 0, fall 99 → 00 | about 3.5 minutes | [TOM] |
| Rate 99 with a level change | fast enough to click; use 97–98 to avoid the click | [TOM] |
| Keyboard rate scaling at maximum, same envelope | bass note ≈ 40 s, treble ≈ 8 s | [TOM] |

The [OM] figures come from Yamaha's own tutorial and are the primary anchors. [TOM] is a published programmer's
observation and serves as a tolerance band.

[ours] Rate → time law fitted to these anchors:

* Falling segments move at a constant speed in dB per second:

  v_fall(R) = v0 · 2^(R/k), with v0 = 96 dB / 180 s = 0.533 dB/s and k = 6 (speed doubles every 6 rate steps).

  This gives a full-range (96 dB) fall of 180 s at R = 0 [OM], 0.55 s at R = 50, and 1.95 ms at R = 99.
  k = 6 is a round design value: it puts R = 99 at about 2 ms for the full range, short enough to click [TOM]. A falling segment
  is therefore an exponential decay in amplitude, linear in dB.
* Rising segments move faster. At R = 0 the full rise takes 40 s [OM] against 180 s for the fall, so for the same R
  the attack takes 0.22 × the fall time for the same distance.
* Attack shape. [ours] The hardware attack curve is not documented. A dB-linear attack would stay inaudible for most
  of its duration and contradict the "builds up slowly" description [OM p.30]. The spec uses an
  **exponential approach in the dB domain**:
  let a(t) be the attenuation in dB (0 = full scale). Toward a target a_T < a(t):

  a(t) = (a0 + a_ofs) · e^(−t/τ) − a_ofs, with a_ofs = 6 dB, stopping when a(t) reaches a_T.

  τ is chosen so that the full 96 dB → 0 dB attack takes T_att(R) = 0.22 · 96 dB / v_fall(R), i.e.
  τ = T_att / ln(102/6). The result rises steeply out of silence and slows near the top, as an analog
  attack does. The same rate law and τ apply to any rising segment (R1, R2, R3 or R4) over its distance.
* At R = 99 a rising segment completes within 1 ms [ours]. An envelope with R1 = 99 must still produce
  a clean, sharp onset; that sharpness is part of the FM piano's "tick".
* Segments end exactly at their target level. The next segment starts immediately.
* Envelope update rate: [ours] at least once per 8 samples at 48 kHz, with per-sample linear interpolation in dB, so
  that R = 99 segments do not step audibly.

### 3.4 Operator output level

* Output level 0–99 per operator. 0 is no output, 99 is maximum [OM p.8].
* Output level combines with the envelope: the EGS's "Output level buffer receives data concerning key scaling, after
  touch, and output level … Actual values used for L1 to L4 are determined by the data stored in this buffer" [SM p.14].
  In log terms: total attenuation = EG attenuation + output-level attenuation + keyboard level scaling + velocity +
  LFO amplitude modulation + carrier compensation. Sum in dB, then convert once.
* Output-level dB law: the same table as 3.2 [ours].
* Ceiling: the sum can never exceed full scale. "If the OPERATOR OUTPUT LEVEL is set at 90, and a positive (+) curve
  is set, the greatest curve depth that can be achieved is 9. This is because 90 + 9 = 99" [OM p.7]. Clamp the combined
  **output level + scaling + velocity** term at the equivalent of level 99 (with the exception for velocity in 3.6).
* Floor: when the total attenuation reaches 96 dB, the operator is silent [DX1; SH-EXP (integer part 0 → zero output)].
* Tomlyn observes that lowering an operator's output level also "will speed up its entire envelope" [TOM].
  [ours] Do **not** model this by changing rates. A dB-domain envelope that starts from a lower ceiling reaches
  inaudibility sooner, which reproduces the perceived effect.

### 3.5 Keyboard level scaling

* Parameters per operator: break point, left curve, right curve, left depth, right depth [DX1 p.25; OM p.7].
* Break point 0–99: 0 = A-1, 99 = C8, in semitones, i.e. MIDI 21..120 [DX1 p.26; OM p.7].
* Curves, in this order: −LIN, −EXP, +EXP, +LIN [OM p.7]. "−" cuts the level away from the break point, "+" boosts it.
  Left and right are independent [OM p.7; SM p.14 diagram].
* Depth 0–99. 0 = no scaling [OM p.7].
* **Measurement:** "a −LIN curve set to a depth of 99 produces a roll-off of 22 dB per octave" [OM p.7].
* Shape [SM p.14 diagram]: LIN is a straight line in dB against key distance. EXP starts flatter near the break point
  and curves steeper with distance. The EXP curves meet the LIN curves at about the edge of the drawing.
* [ours] Laws, with d = |key − breakpoint| / 12 in octaves, measured away from the break point on that side:
  * LIN: Δ_dB = ± (depth/99) · 22 · d.
  * EXP: Δ_dB = ± (depth/99) · 22 · (2^d − 1), capped where it reaches the −96 dB floor.
    EXP and LIN cross at d = 1 octave. The EXP curve is gentler within an octave and steeper beyond. This matches the
    manual's statement that "the exponential curves tend to give more natural sounding scaling" [OM p.7] and the
    drawing's crossing [SM p.14].
* The break point key itself has no scaling. Keys on the break point side are unaffected.
* Positive curves obey the ceiling in 3.4 [OM p.7].

### 3.6 Velocity sensitivity

* 0–7 per operator [OM p.8; DX1 p.26].
* Behaviour: "if you set a maximum [KEY VELOCITY SENSITIVITY] of 7, and then press a key very slowly there will be
  virtually no output from the operator; press that key fast, and you'll get the maximum output level you have set"
  [OM p.8]. On a carrier this is loudness; on a modulator it is timbre [OM p.8].
* Sensitivity 0–6 can never take the level above the output-level setting. Sensitivity 7 can exceed it by at most
  4 dB [DX1 p.27].
* The DX7 keyboard transmits note-on velocities 1–127 and responds to 1–127 [MIDI]. Search snippets report that the
  keyboard's hardest hit sends about 100 (unverified, not used as a requirement).
* [ours] Law, with v = velocity/127 and S = sensitivity:

  For S = 7: Δ_dB = 40 · log10(v) + 4. This gives +4 dB at v = 1.0, −8 dB at v = 0.5 and −80 dB at v = 1/127.
  For S = 0..6: Δ_dB = min(0, (S/7) · (40 · log10(v) + 4)), so the level never exceeds the output-level setting [DX1].

  40·log10(v) means amplitude ∝ v². That gives "virtually no output" at the slowest velocity and keeps half
  velocity in a playable range. A modulator therefore gets index ∝ v^(2S/7) roughly: the brightness of an FM piano
  rises steeply with velocity, which section 8 needs.

### 3.7 Keyboard rate scaling
* 0–7 per operator. 0 = none. 7 = maximum speed-up toward the top of the keyboard [OM p.8].
* Rates rise from A-1 up to F#7. Above F#7 they stay constant [DX1 p.26].
* The keyboard is effectively in groups of three semitones: "each of which will have a slightly shorter envelope than
  the group to its left" [TOM].
* Size of the effect at maximum: a bass note ≈ 40 s versus a treble note ≈ 8 s on the same long envelope [TOM],
  i.e. about ×5 over the 5-octave keyboard.
* [ours] Rate offset added to every rate R1–R4 of the operator:

  ΔR = (RS/7) · 0.70 · ⌊(min(key, 102) − 21) / 3⌋

  key 21 (A-1) → 0; key 36 (C1, lowest DX7 key) → +3.5 at RS 7; key 96 (C6, top key) → +17.5 at RS 7; F#7 (key 102)
  and above → +18.9. Over the playable keyboard the offset spread is 14.0 rate steps, which is ×5.0 in speed
  under k = 6 (3.3), matching [TOM]'s ×5. Effective rate is clamped to 0–99.

---

## 4. Feedback

* One operator per algorithm feeds back (section 2.1). Level 0–7: 0 = none, 7 = maximum [OM p.6; OM p.25].
* Equation. The self-modulating operator computes y[n] = sin(x[n] + β · y_avg), where x is its own phase and y_avg is
  built from its previous outputs [P447 ("the output y of the adder 11 therefore is x + β sin y")].
* **Averaging for stability.** The feedback input is the **average of the operator's two previous output samples**:
  y_avg = (y[n−1] + y[n−2]) / 2 [SH-1 ("Two previous values are averaged to stabilize the feedback"); SH-4 (feedback
  registers hold the last two values, the feedback adder averages them, "anti-hunting" in the patent); P447 (delay
  flip-flop, adder and ×1/2 give "an average value of data at two sample points adjacent to each other", which
  removes the "hunting" where the amplitude flips sign at alternate samples)]. This is the hardware's stability
  mechanism and it is **required**.
* Without the average, a single-delay loop with large β breaks into a period-2 oscillation at the Nyquist rate
  [P447]. Acceptance test 9.6 checks that this does not happen.
* Feedback levels are powers of two. The feedback value is scaled by a shifter: "a shifter gives 0 to 6 bits of
  feedback scaling" [SH-1], "scales the feedback value by a power of 2" [SH-4]. Each level step is ×2 (6 dB) of
  feedback depth, and the 7 non-zero levels map to 7 shift amounts [SH-1; SH-4]. Level 0 disables the path.
* Useful range of β: "from 0 to a number which is slightly greater than 1, e.g. 1.5" [P447]. The patent's tests use
  β up to 1.571 (π/2) [P447].
* [ours] β(FBL) = (π/2) · 2^(FBL − 7) for FBL = 1..7, β(0) = 0. So FBL 7 → β = π/2 ≈ 1.571 (the patent's top test
  value), FBL 6 → 0.785, … FBL 1 → 0.0245.
  Here β is measured against the operator's own linear output amplitude, i.e. the feedback deviation scales with the
  operator's envelope. A feedback operator that fades out also loses its harshness.
* Sound targets: rising feedback turns the sine into a progressively brighter, sawtooth-like wave with all harmonics.
  At FBL 7 on a lone carrier, harmonics fall off roughly as 1/n. The tone is bright and buzzy but must not become
  noise. [ours, consistent with P447's description of feedback FM as producing a sawtooth-like spectrum with
  index nβ per harmonic order n].
* Algorithms 4 and 6: the loop is OP4→OP6 and OP5→OP6 respectively, through the same averaging and scaling
  [OM p.25; SH-4 (SEL=5 self-feedback from the F register, loaded from the source operator)].

---

## 5. Pitch EG, LFO, pitch bend, portamento

### 5.1 Pitch EG

* One per voice, applied equally to all six operators [OM p.8].
* 4 rates and 4 levels, following "the same rules as the individual operators' level envelopes" [OM p.8]: key-on
  runs L4 → L1 → L2 → L3 (hold), key-off → L4 at R4.
* Levels: 50 = no pitch change, 0 = −4 octaves, 99 = +4 octaves [OM p.8; DX1 p.24]. Init voice: all levels 50,
  all rates 99 [DX1 p.24].
* [ours] Level → pitch: linear in octaves on each side, i.e. (L − 50)/50 × 4 octaves for L ≤ 50 and
  (L − 50)/49 × 4 octaves for L > 50. Linear-in-octaves matches the log-frequency path (section 1.2). Fine levels
  near 50 must give small offsets (a few cents per step near 50 would be nicer for plucked-string pitch drops).
  Stage 2 may use a curve that is flatter around 50, provided the endpoints hold.
* [ours] Pitch EG timing: a segment moves in octaves at constant speed (no attack/decay asymmetry). Full range
  (8 octaves) at R = 0 takes about 40 s; each 6 rate steps doubles the speed, as in 3.3. This is not sourced.
  The audible requirement is that R ≈ 99 gives a near-instant jump and R in the 30–60 range gives the slow pitch fall
  of a plucked string ("starts sharp, and as it dies away it also falls flat") [TOM; OM p.52].

### 5.2 LFO

* One LFO per voice program. Its speed and waveform drive both pitch (PMD) and amplitude (AMD) [OM p.6].
* Waves: triangle, sawtooth down, sawtooth up, square, sine, sample & hold [OM p.6; DX1 p.28].
* Speed 0–99: 0 → 0.06 Hz, 99 → 50 Hz [DX1 p.28]. [ours] Exponential between the endpoints (each step × 1.070).
* Delay 0–99: 0 = none, 99 ≈ 3 s [DX1 p.28]. [ours] Delay time grows roughly with the square of the value
  (3 s · (D/99)²). After the delay, modulation fades in over a further [ours] 0.5 × delay time instead of switching on.
* Sync ON: the LFO restarts at key-on "from the same phase angle (90 degrees)" [DX1 p.29; OM p.6]. Sync OFF: it runs
  freely, which is audible mainly below speed 10 [OM p.6].
* [ours] The LFO is shared by all voices of the patch when sync is OFF, and restarted globally on each key-on when
  sync is ON. (The DX7 has one LFO per synth; restarting it on every key-on is what "reset … each time you play a
  note" means [OM p.6].)
* Sample & hold: [ours] a new uniformly random value at each LFO period.
* PMS 0–7, one per voice [OM p.6]. With PMS 7 and PMD 99, vibrato is ±1 octave (±1200 cents) [DX1 p.28].
  [ours] PMS scale factors 0, 1/128, 1/64, 1/32, 1/16, 1/8, 1/4, 1 (×1200 cents × PMD/99). Musical vibrato then sits at
  PMS 3–5.
* AMS 0–3 per operator [OM p.6]. With AMS 3 and AMD 99 the level varies by 42 dB peak-to-peak [DX1 p.29]
  (the same manual says 48 dB maximum on p.27; this spec uses 42 dB p-p).
  [ours] AMS scale factors 0, 0.10, 0.35, 1.00 (×42 dB × AMD/99). AM is a dB-domain attenuation (never a boost),
  added in 3.4. On a modulator AM gives "wah-wah", on a carrier tremolo [OM p.6].
* Modulation wheel, foot controller, breath controller and aftertouch can each add pitch modulation, amplitude
  modulation and EG bias, each with a range 0–99. They only act if the voice's PMS or AMS is non-zero [OM pp.6, 10].
  [ours] Controller depth adds to PMD/AMD, and the sum is clamped at 99.

### 5.3 Pitch bend and portamento

* Pitch-bend range 0–12 semitones, or stepped bend [OM p.9; MIDI]. 7-bit resolution over MIDI [MIDI].
* Portamento time 0–99, where 99 is the slowest glide [OM p.9]. Glissando option, fingered/full-time modes in mono,
  and sustain-key follow/retain modes in poly [OM p.9]. [ours] Glide is linear in pitch (log frequency).

### 5.4 Master tune and transpose

* Master tune ±75 cents [OM p.8]. MIDI 60 = 262 Hz at centre tune [OM p.8]. [ours] Use A4 = 440 Hz (MIDI 69) at
  the centre, which gives MIDI 60 = 261.63 Hz.
* Key transpose ±24 semitones [OM p.8; DX1 p.30].

---

## 6. Voices and allocation

### 6.1 Polyphony
16 voices in poly mode, 1 voice in mono mode [OM p.9; SH-1].

### 6.2 Voice state
Each voice keeps its 6 operator phases, its 6 envelope states, its pitch EG state and the note it plays.

### 6.3 Allocation
* The manual implies that new notes take over the oldest sounding notes in turn: with a very long release, "the sound
  will continue until you play 16 notes, the 16th note cancels the last 'lingering' note" [OM p.26].
* [ours] Policy: (1) a free voice (all carrier envelopes below −96 dB); (2) otherwise the voice released longest ago;
  (3) otherwise the voice started longest ago. A repeated note re-uses its own voice if that voice is still sounding.

### 6.4 Re-trigger and voice stealing
* Re-triggering a sounding voice restarts the envelope from its **current** level toward L1 at R1. The manual's
  model is that a segment always starts from the current level [OM p.26; SM p.14].
* With oscillator key sync ON, the hardware resets the phase on the stolen voice and can click [DX1 p.29].
  [ours] Do not copy the click: on a steal, cross-fade the old voice out over 1–3 ms in a short tail buffer and
  start the new note fresh. With key sync OFF, keep the running phases.

---

## 7. Output stage

### 7.1 What the hardware does
* Voice outputs leave the OPS **time-multiplexed**: each of the 16 voices is output in turn at 16 × 49.096 kHz ≈
  786 kHz [SH-5]. There is no digital adder across voices. The analog sample-and-hold and low-pass filter sum the 16
  values in effect [SH-5].
* DAC: BA9221, 12-bit, two's complement [SH-5; SM p.9]. The format is pseudo-floating-point: sign + 11-bit mantissa and a
  2-bit exponent. The OPS shifts the 15-bit operator word left by 0–3 bits according to its leading zeros, and drives
  SF0–SF3 to scale the analog output by 1, 1/2, 1/4 or 1/8 through a resistor ladder [SH-5; SM p.9].
* Master volume: the DAC reference is one of 8 voltages (3 bits), exponential in dB, set by the volume control and MIDI
  [SH-5; SM p.9]. The volume slider and foot volume are analog after that [SH-5].
* Low-pass filter: a sharp Sallen-Key filter around 16 kHz [SH-5]. A sample-and-hold pair alternates (SH1/SH2) [SH-5].
* The chip clock is about 4.7 MHz [SH-5]; 96 slots × 49,096 Hz = 4.713 MHz [SM p.16].

### 7.2 What of this is audible, and what to model
1. **No anti-aliasing at 49.096 kHz.** FM sidebands above 24.5 kHz fold back. High-index, high-ratio patches and
   high notes produce inharmonic "grit" on the real instrument [SH-5 footnote 8 notes that the filter and multiplexing
   create aliasing artefacts that may contribute to the DX7 sound]. Required: a clean mode with aliasing below the
   limits in 9.4. [ours] Optional: a vintage mode that runs the operators at 49,096 Hz without band-limiting, then
   resamples to the host rate.
2. **16 kHz low-pass.** Removes the top of the spectrum. Required in both modes [ours]: a 12 dB/oct (or steeper)
   low-pass at 16 kHz on the summed output, so the engine's top octave matches the hardware's dullness.
3. **Floating-point DAC noise.** The 11-bit mantissa gives a quantisation noise that tracks the signal, about 66 dB below
   it, plus a step change in noise character every 6 dB of level. The noise is heard as slight grain in quiet
   decays. [ours] Optional in vintage mode only: quantise each voice's output to an 11-bit mantissa with a 2-bit exponent
   before summing.
4. **Per-voice multiplex.** Not audible as such. [ours] Do not model.

### 7.3 Output level and summing
* Voice output = sum of its carriers × (1/N) (section 2.2).
* [ours] Engine output = sum of voices × 1/4, so that four full-level voices reach full scale, followed by the
  low-pass in 7.2. The engine must not clip internally. Final saturation (if any) is the host's job.

---

## 8. The classic tine e-piano and slap-bass sounds of the 80s DX era

Sound terms only. No cartridge values.

### 8.1 The tine e-piano
What it sounds like:
* **A bell-like, glassy attack.** A short burst of bright, inharmonic overtones sits on top of a pure, round
  fundamental. The overtones die in a fraction of a second, and the sound settles into an almost sine-like tone.
  In the real tine piano, the inharmonic modes of the tine shape the attack and give "a somewhat bell-like timbre"
  [GAB; NIME11].
* **Tick and thump.** A very short, knock-like transient at the onset: the hammer strike. It is strongly
  velocity-dependent: almost absent when played softly and prominent when played hard [TOM].
* **Bark with velocity.** Soft notes are mellow and almost pure. Hard notes become sharply brighter and slightly
  distorted-sounding, as in the real instrument, where the pickup and tine behave nonlinearly and add harmonic
  distortion that grows with amplitude [NIME11]. In FM terms this needs modulator level to rise steeply with velocity
  (3.6) while the carrier loudness rises less. The ear must hear tone-colour change much more than loudness change.
* **Chorus shimmer from detune.** Two near-identical tone paths detuned by a cent or two beat slowly. The result is a
  slow, wide shimmer, in the spirit of the manual's advice to detune carriers to simulate "chorusing or multiple
  instrument effects" [OM p.7].
* **Decay.** A long, smooth, exponential decay (linear in dB) of the body; the bright attack partials decay much
  faster than the body. Higher notes decay faster (keyboard rate scaling) [OM p.8; TOM].
* **Pitch.** A slight pitch drop is part of struck tones ("it starts sharp, and as it dies away it also falls flat")
  [TOM].
* **Keyboard tone.** Low notes hit hard have a growling, ring-modulated edge [TOM]. High notes are glassier and shorter.
* Structure the ear hears: one mellow body, one bright attack layer and a hammer-noise click layer. Each has its own
  envelope and velocity response. The algorithms the manual points to for e-pianos are the two-carrier,
  multi-branch group 7–15 [OM p.52]. Tomlyn's description uses a three-carrier layout with separate body, tine and
  hammer layers [TOM].
* Cultural note: the sound is "bell-like, cool", only faintly like a real tine piano, and was used heavily in ballads
  of the period (search snippets, unverified). The engine must be able to produce this exaggerated, glassy version,
  not only a realistic tine.

### 8.2 The slap / synth bass
What it sounds like:
* **A hard, percussive pluck-pop.** A very fast, bright attack with a strong upper-mid "click" followed by a quick fall
  in brightness. Slap tone on a real bass has "a sharp attack and more high-frequency vibrations than present in plucked
  bass", produced by the string striking the frets [SLAP]. On an FM bass, the attack brightness comes from a modulator
  with a very fast decay.
* **Velocity sets the pop.** Hard notes have a louder, brighter pop; soft notes are round and thumpy. The low
  fundamental changes much less with velocity than the pop does.
* **Body.** A solid, round, almost sine-like low end with a short sustain and a medium decay. Often there is a little
  feedback-driven buzz (sawtooth-like edge) in the body, which gives the bass its growl.
* **Tight and dry.** Short release so fast lines stay clean. No chorus, or very little: detune spreads the low end.
* **Keyboard tracking.** The pop must stay prominent across the bass range; high notes should not become shrill
  (keyboard level scaling on the modulator, 3.5).

### 8.3 What the engine must therefore get right
1. Same-sample modulator → carrier paths and the exact algorithm graphs (section 2).
2. A clean, very fast attack at R = 99 with no zipper, and dB-linear decays (section 3).
3. Steep velocity → modulator-level response (3.6).
4. Stable, bright feedback (section 4).
5. Fine detune in cents (1.5) for slow shimmer.
6. Rate scaling so higher notes decay faster (3.7).
7. The 16 kHz output roll-off (7.2), which takes the harsh edge off the attack bell.

---

## 9. Acceptance targets

The implementer tests against these. "Hardware" values are requirements; "[ours]" values may be revised in
stage 2 if listening shows a better fit, but the change must be written down.

### 9.1 Pitch
1. Init voice (algorithm 1, OP1 at level 99, other operators off, ratio 1.00 [OM p.9]): MIDI 69 → 440.00 Hz
   ± 0.1 cent. MIDI 60 → 261.63 Hz ± 0.1 cent ([OM]'s 262 Hz is a rounded figure).
2. Ratio mode: coarse 0 → 0.50 ×, coarse 1..31 → integer ×, fine 99 → 1.99 × coarse [OM p.7]. Error ≤ 0.1 cent.
3. Fixed mode: coarse 0..3 → 1, 10, 100, 1000 Hz; fine 99 on the 1000 Hz range → 9,772 Hz ± 0.1 % [OM p.7; TOM].
4. Detune ±7 at MIDI 60 gives ±1.75 cents ± 0.2 cent [ours]; magnitude between 0.5 and 3 cents at the extreme
   setting [OM p.52].
5. Pitch EG: level 0 → −4 octaves, 99 → +4 octaves, 50 → 0 ± 0.1 cent [OM p.8; DX1 p.24].
6. Vibrato: PMS 7, PMD 99 → ±1200 cents ± 2 % [DX1 p.28].
7. LFO speed 0 → 0.06 Hz, 99 → 50 Hz, ± 5 % [DX1 p.28]. Delay 99 → 3 s ± 20 % before modulation starts [DX1 p.28].

### 9.2 Envelope times (measure on a lone carrier, OL 99, RS 0, velocity sensitivity 0)
1. R4 = 0 release from L3 = 99 to −96 dB: 180 s ± 25 % (hardware anchor 3 minutes [OM]; [TOM] 3.5 min within band).
2. R1 = 0 attack from L4 = 0 to L1 = 99: 40 s ± 25 % [OM].
3. For any R and any segment distance, rising time < falling time [OM p.30].
4. Monotonic: time strictly decreases as R increases, at every R [OM pp.26, 29].
5. R = 99 falling over 96 dB: ≤ 5 ms [ours, consistent with TOM's click]. R = 99 rising from silence to full: ≤ 1 ms [ours].
6. Decay segments are linear in dB within ± 0.5 dB over their whole run [ours].
7. Key-off at any point goes to L4 at R4 from the current level with no jump > 0.5 dB [OM p.26].
8. Re-trigger of a sounding voice continues from the current level with no jump > 0.5 dB [ours, OM p.26 model].
9. Rate scaling 7: the same envelope's time at MIDI 36 is 4–6 × the time at MIDI 96 [TOM]. RS 0: identical times.

### 9.3 Levels
1. EG level / output level 0 → silent (≤ −96 dB) [DX1 p.24].
2. Output level 50 is at least 30 dB below output level 99 [OM p.8 ("much less than half"); ours: −36.75 dB].
3. −LIN depth 99: 22 dB per octave ± 1 dB, measured one octave from the break point [OM p.7].
4. +curves never exceed the level-99 ceiling [OM p.7].
5. Velocity sensitivity 7: max velocity gives ≤ +4 dB above the OL-only level; sensitivity 0–6 never exceeds it [DX1 p.27].
   Velocity 1 with sensitivity 7 gives ≤ −40 dB [OM p.8 "virtually no output"; ours −80 dB].
6. AMS 3, AMD 99: 42 dB ± 3 dB peak-to-peak level variation [DX1 p.29].
7. Carrier compensation: N identical, phase-synced carriers (ratio 1, level 99) in an algorithm with N carriers give the
   same output amplitude as one such carrier would give without compensation, ± 0.1 dB, for N = 1..6 [SM p.17].

### 9.4 Spectral accuracy and aliasing (clean mode, host rate 48 kHz)
1. A single unmodulated carrier at any note up to 12 kHz: all spurious components < −100 dBFS [ours].
2. 1:1 carrier/modulator pair, modulator such that the index is 2.4 (carrier zero), at 440 Hz: the measured carrier
   component is ≥ 30 dB below its unmodulated level [ours; standard FM theory: J0(2.405) = 0].
3. 1:1 pair at index 1: first sideband J1(1)/J0(1) = −3.1 dB ± 0.3 dB relative to carrier [ours; FM theory].
4. Aliasing: for a 1:1 pair at full modulation (index ≈ 12.6), notes up to MIDI 96, all aliased components (energy
   that does not fall on harmonic frequencies of the note) in 20 Hz–16 kHz are < −60 dB relative to the total output
   [ours]. This implies oversampling or band-limiting in the operator network; the implementer chooses how.
5. Vintage mode (if built): operators run at 49,096 Hz with no band-limiting; aliasing then appears exactly as the
   hardware's, and test 4 does not apply.

### 9.5 Algorithms
1. For each of the 32 algorithms: with one modulator enabled at a time (all others level 0), sidebands appear only on
   the carriers downstream of it in the table in 2.1 [SM p.20].
2. Same-sample path: a modulator → carrier step response shows no one-sample delay [SH-4].
3. Only the listed FB operator responds to the feedback level [SM p.20].

### 9.6 Feedback
1. FBL 0: the FB operator is a pure sine (THD < −90 dB) [OM p.6].
2. FBL 7 on a lone carrier, any note: no component at fs/2 or period-2 oscillation above −60 dB relative to the
   fundamental; the spectrum falls monotonically on average, roughly 1/n [P447; ours].
3. Each FBL step doubles β [SH-1; SH-4].

### 9.7 Voices and robustness
1. 16 simultaneous voices without drop-outs; the 17th note steals per 6.3 without a click > −40 dBFS [ours].
2. No denormal slow-downs during long decays to silence [ours].
3. Silent voices (all carriers below −96 dB, key released) cost nothing [ours].

### 9.8 CPU [ours]
1. 16 voices × 6 operators, all active, clean mode at 48 kHz: ≤ 5 % of one core on a 2020-class x86-64 desktop CPU,
   measured over a 10 s render.
2. A single sustained voice: ≤ 0.5 % of one core.
3. Vintage mode may cost up to 1.5 × clean mode.

---

## 10. Facts this spec could not source (all marked [ours] above)

1. Modulation-index scaling: full-scale modulator = 4π rad peak (2.4).
2. Output level and EG level → dB law (0.75 dB/step above level 20, steeper below) (3.2, 3.4). Only the endpoints
   (−96 dB at 0) and qualitative facts are sourced.
3. Rate → time law (exponential in rate, k = 6) and attack curve shape (exponential approach in dB) (3.3). Only the
   rate-0 times, the rise/fall asymmetry and the rate-99 click are sourced.
4. Envelope update rate and interpolation (3.3).
5. EXP keyboard-scaling curve formula (3.5). LIN slope at depth 99 is sourced (22 dB/oct).
6. Velocity curve (3.6). Only the sensitivity-7 behaviour and the +4 dB cap are sourced.
7. Feedback β per level (π/2 at FBL 7) (4). The power-of-two steps and the averaging are sourced.
8. Detune cents per step and its key dependence (1.5). Only the order of magnitude and the existence of key scaling are
   sourced.
9. Fine-frequency law in ratio mode (linear) and fixed mode (exponential) (1.3, 1.4). Only endpoints are sourced.
10. Pitch EG level curve shape and pitch EG timing (5.1).
11. LFO speed curve between endpoints, delay curve and fade-in, S&H behaviour, PMS and AMS intermediate values (5.2).
12. Keyboard rate scaling curve (3.7). Endpoints and grouping are sourced.
13. Voice allocation details and the click-free steal (6.3, 6.4).
14. Output normalisation across voices and the low-pass order (7.2, 7.3).
15. All CPU and clean-mode aliasing targets (9.4, 9.8).
16. Whether fixed-frequency operators follow pitch EG/LFO/bend (1.4); inferred from the service manual's
    frequency-path description, not confirmed.
