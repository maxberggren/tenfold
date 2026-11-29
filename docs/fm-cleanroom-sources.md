# Sources for the clean-room FM spec

This lists every source behind `docs/fm-cleanroom-spec.md`, with its URL and what was taken from it.
All are hardware documentation, hardware reverse-engineering, patents, published hardware observations or
academic abstracts. No emulator source code, no emulator-derived write-up and no patch data (cartridges, sysex,
patch JSON) was read.

## Primary: hardware reverse-engineering (Ken Shirriff, righto.com)

**[SH-1]** *Reverse-engineering the Yamaha DX7 synthesizer's sound chip from die photos* (Nov 2021).
https://www.righto.com/2021/11/reverse-engineering-yamaha-dx7.html
Taken: EGS/OPS split; 16 voices × 6 operators = 96 time-multiplexed slots, OP6 first; shift-register storage;
frequency is sent as a logarithm and converted with an exponential ROM; envelope added in the log domain;
modulation added to phase before the sine lookup; feedback averages the two previous values and is scaled by a
0–6-bit shifter; 23-bit pipelined phase adder; 5-bit algorithm + 3-bit feedback per voice; 192×9 algorithm ROM.

**[SH-EXP]** *The Yamaha DX7 synthesizer's clever exponential circuit, reverse-engineered* (Nov 2021).
https://www.righto.com/2021/11/reverse-engineering-yamaha-dx7_28.html
Taken: 14-bit 4.10 exponent input; ROM of round(2^frac·2048) with implicit leading 1 and delta encoding;
0–15-bit shifter; 22-bit frequency output and 14-bit signal output formulas; zero signal output at integer part 0.

**[SH-3]** *Yamaha DX7 reverse-engineering, part III: Inside the log-sine ROM* (Dec 2021).
https://www.righto.com/2021/12/yamaha-dx7-reverse-engineering-part-iii.html
Taken: 12-bit phase input (sign, mirror, 10-bit quarter-wave address); ROM contents round(1024·(−log2 sin ω)),
ω = (n + 0.5)/1024·π/2; 14-bit output; delta encoding; envelope added after the log-sine.

**[SH-4]** *Yamaha DX7 chip reverse-engineering, part 4: how algorithms are implemented* (Dec 2021).
https://www.righto.com/2021/12/yamaha-dx7-chip-reverse-engineering.html
Taken: processing order and same-sample modulation; selector sources (none, previous op, sum, delayed, delayed
feedback, self-feedback average); memory register for sums; carrier compensation COM = carriers − 1 as a log
subtraction of log2(N); algorithm-ROM table used only to cross-check carrier counts and feedback placement
against the service-manual diagrams; constraints (one feedback loop; only higher-numbered operators modulate).
Also the algorithm chart image https://static.righto.com/images/dx7-alg/algorithms-w800.jpg (reproduction of the
panel/patent chart), used as a cross-check of the service-manual chart.

**[SH-5]** *Yamaha DX7 chip reverse-engineering, part V: the output circuitry* (Feb 2022).
https://www.righto.com/2022/02/yamaha-dx7-chip-reverse-engineering.html
Taken: BA9221 12-bit DAC; sign + 11-bit mantissa + 2-bit exponent format via SF0–SF3; 15-bit operator output;
time-multiplexed voice output at 786 kHz; sample-and-hold; ~16 kHz Sallen-Key low-pass; 4.7 MHz clock;
49,096 Hz audio rate; 8-step reference voltage for volume; remark that aliasing/multiplexing may colour the sound.

**[SH-6]** *Yamaha DX7 chip reverse-engineering, part 6: the control registers* (Feb 2022).
https://www.righto.com/2022/02/yamaha-dx7-chip-reverse-engineering_7.html
Taken: register map (algorithm 5 bits, feedback 3 bits, key-sync set/clear, mute); key sync is set chip-wide by
the CPU (writes 0x30/0x50).

## Primary: Yamaha documentation

**[OM]** Yamaha DX7 Operation Manual (owner's manual), PDF hosted on Dave Benson's DX7 page.
https://homepages.abdn.ac.uk/d.j.benson/pages/dx7/manuals/dx7-man.pdf (index page:
https://homepages.abdn.ac.uk/d.j.benson/pages/html/dx7.html). Page numbers are the printed numbers
(PDF page − 5).
Taken: p.6 feedback 0–7, LFO waves/speed/delay/sync, PMS 0–7, AMS 0–3; p.7 ratio/fixed modes, coarse 0.50–31,
fine "1.99 times", fixed 1/10/100/1000 Hz, oscillator key sync, detune −7..+7, keyboard level scaling (break point
A-1..C8, four curves, depth, "−LIN depth 99 = 22 dB per octave", 90 + 9 = 99 ceiling); p.8 rate scaling 0–7,
output level 0–99 and "50 … much less than half the audible volume", velocity sensitivity 0–7 behaviour, pitch EG
±4 octaves with 50 = centre, master tune ±75 cents, C3 = 262 Hz; p.9 16-voice poly/mono, bend 0–12, portamento,
voice-init contents; p.10 controller routing; p.25 one feedback loop per algorithm, algorithms 4/6 feedback,
pairs 3/4 and 5/6; p.26 envelope segment behaviour, key-off from any point, "up to 3 minutes", the 16th-note
remark; p.29 rate 0 rise ≈ 40 s; p.30 ≈ 3 minutes to silence at rate 0, rising faster than falling;
p.52 algorithm groups and uses, detune example 2.001/1.998.

**[SM]** Yamaha DX7/9 Service Manual (16-page excerpt).
https://homepages.abdn.ac.uk/d.j.benson/pages/dx7/manuals/dx7-9_service_manual_1.pdf
Taken: p.9 circuit description (EGS/OPS roles, BA9221 DAC, SF0–SF3 scaling, 8 reference voltages);
p.13 EGS buffers (detune according to key scaling; frequency path modulated by detune, pitch modulation, ratio);
p.14 envelope diagram (starts from L4, key-off to L4) and keyboard-level-scaling curve drawing (±LIN, ±EXP);
p.16 OPS block diagram, F1–F14 frequency and EC1–EC12 envelope inputs, 20.368032 µs cycle;
p.17 COM carrier compensation 1/N, SEL/MREN/FREN/FL; p.20 "OPS ALGORITHMS of DX7" chart (the basis of the
algorithm graph table).

**[DX1]** Yamaha DX1 Owner's Manual, printed pp.24–30 (manualslib).
https://www.manualslib.com/manual/1167572/Yamaha-Dx1.html?page=24 (and ?page=25 … ?page=30)
Taken: EG level 0 = −96 dB; pitch EG 0/50/99 = −4/0/+4 octaves and init values; break point 0 = A-1, 99 = C8;
rate scaling constant above F#7; velocity 7 may exceed output level by up to 4 dB; LFO 0.06–50 Hz; delay 99 ≈ 3 s;
PMS 7 + PMD 99 = ±1 octave; AMS 3 + AMD 99 = 42 dB p-p (48 dB on p.27); LFO sync at 90°; oscillator sync at 0°
and the stolen-voice noise warning; key transpose ±24. OCR quality of this source is mediocre; numbers were taken
only where readable.

**[MIDI]** Yamaha DX7 MIDI implementation chart, version 1.6.
https://homepages.abdn.ac.uk/d.j.benson/pages/dx7/manuals/dx7-midi.txt
Taken: velocity 1–127, transmitted notes 36–96, pitch bend 0–12 semitones with 7-bit resolution.

Also downloaded and looked at only to search for an algorithm chart (none found, nothing taken):
dx7-circuit.pdf, prgrmdx7.pdf, dx7-controls.pdf, the panel-button GIF, dx7IId-man.pdf, tx802-man.pdf and
dx7s-man.pdf from the same Benson directory. Only the DX7 control-panel button map was viewed (no parameter data).

## Patents (expired)

**[P857]** US 4,554,857, Nishimoto, Nippon Gakki, "Electronic musical instrument capable of varying a tone
synthesis operation algorithm" (1985). https://patents.google.com/patent/US4554857A/en
Taken: time division of one operator over 16 tones; adder adds kωt and f(ωm·t) before the sine table; the sine
table output is logarithmic so the envelope adder multiplies; log-to-linear converter; feedback shift controlled
by FBL; averaging of two most recent feedback samples to prevent hunting (from a summary of the text).

**[P447]** US 4,249,447, Tomisawa, Nippon Gakki, "Tone production method for an electronic musical instrument"
(1981). https://patents.google.com/patent/US4249447A/en
Taken: feedback FM y = x + β·sin y; useful β from 0 to about 1.5, tests up to 1.571; averaging two adjacent
samples (delay, adder, ×1/2) on the sine-memory output to remove alternating-sign "hunting".

## Published hardware observations

**[TOM]** Bo Tomlyn as told to Jim Aikin, "How to program the DX7", *Keyboard*, June 1985, reprinted at
https://yamahablackboxes.com/articles/how-to-program-yamaha-dx7/
Taken: rate 0 ≈ 90 s rising and ≈ 3.5 min falling; rate 99 clicks; levels 00–99 and T = d/r; envelope level 50
"very nearly inaudible"; output level lowers the whole envelope; rate scaling in groups of three notes, 40 s bass vs
8 s treble; fixed frequency up to 9,772 Hz; detune 15 steps; qualitative description of a programmed tine
e-piano (body, bright tine attack, velocity-dependent hammer thud, falling pitch, ring-mod edge in the bass).
No patch values were transferred into the spec.

**[FMRI]** *FM Synthesis of Real Instruments* (hobbyist PDF),
https://csclub.uwaterloo.ca/~pbarfuss/FM_Synthesis_of_Real_Instruments.pdf
Taken: only Figure 1 (modulator level vs. Chowning index for DX11/DX7), as an order-of-magnitude check on the
modulation-index scaling. Its patch appendices were not read.

## Acoustics / sound descriptions (abstracts and search summaries only)

**[GAB]** Gabrielli, Cantarini, Castellini, Squartini, JASA 2020, tine electric piano attack transients (abstract).
https://iris.univpm.it/handle/11566/286030
Taken: the attack transient is shaped by inharmonic tine modes.

**[NIME11]** NIME 2011 paper on electric-piano tine and pickup modelling (search abstract only).
https://zenodo.org/records/1178161/files/nime2011_014.pdf
Taken: pickup and tine nonlinearity add harmonic distortion; inharmonic overtones give a bell-like timbre.

**[SLAP]** Doaré, Fabre, Issanchou, Le Carrou, Touzé, "String/frets contacts in the electric bass sound:
Simulations and experiments", *Applied Acoustics* 129 (2018) (abstract):
https://researchportal.ip-paris.fr/en/publications/stringfrets-contacts-in-the-electric-bass-sound-simulations-and-e/
plus the general description of slap tone (sharp attack, more high-frequency content than plucked) from the
search summary of https://en.wikipedia.org/wiki/Slapping_(music) (search summary only, page not opened).

## Things consulted but not used

* http://mrgsynth.audio/notes/ — fetch failed (TLS error); nothing read.
* Search-result summaries mentioned an emulator project's wiki and mailing list
  (music-synthesizer-for-android). Those pages were **not opened**. One search summary displayed a one-line rate
  formula attributed to that wiki; it was not used. The spec's rate law is fitted only to the [OM]/[TOM] anchors
  (rate 0 = 3 min fall [OM]; rate 99 must click [TOM]) with a round design constant (speed doubles every 6 rate steps) — see spec §3.3.
* Search summaries mentioned the Arturia DX7 V manual, Nord sample-library pages and Yamaha forum posts; none were
  opened or used.
