# Vibraphone, glockenspiel, celesta and music box: the physics, in numbers for a model

Compiled 2026-11-29 from the acoustics literature and makers' descriptions.
Bracketed tags such as [FR98] point to the source list at the bottom.

Each value is marked by where it comes from:
- **pub**: stated in the source.
- **calc**: my arithmetic on published numbers (beam theory, mostly).
- **inf**: my inference or estimate, with nothing published to hand.

**Caveat.** The bar percussion are well understood in their modes (beam
theory is old and exact) and in the vibraphone's tuning. They are much less
measured in their decay times, their mallets' contact times and their
radiation. The music box is barely studied at all beyond the cantilever
mode ratios. Those values are labelled **inf**.

---

## 0. Numbers for the model (summary table)

| Quantity | Value | Range / notes | Tag | Source |
|---|---|---|---|---|
| Free-free uniform beam, modes | βL = 4.730, 7.853, 10.996, 14.137 → f ratios **1 : 2.756 : 5.404 : 8.933** | Euler–Bernoulli; f ∝ (βL)² | pub/calc | [FR98] |
| Thick bar (shear, rotary inertia) | Overtones fall below Euler: glockenspiel bars measured about **1 : 2.71 : 5.15 : 8.43** | Timoshenko correction, larger for thicker bars and higher modes | pub | [FR98] |
| Clamped-free beam (tine) | βL = 1.875, 4.694, 7.855, 10.996 → **1 : 6.267 : 17.55 : 34.39** | | pub/calc | [FR98], [MAN] |
| Vibraphone bar | Aluminium, undercut (arch) so mode 2 = **4 f1** (two octaves) and mode 3 ≈ **10 f1** (three octaves + a major third) | Marimbas tune 1 : 4 (: 10 on good ones); xylophones 1 : 3 | pub | [FR98], [R00] |
| Vibraphone range | **F3–F6** (175–1397 Hz), three octaves; tuned A = 442 Hz on many modern instruments | | pub | [YAM], [WIKI-V] |
| Vibraphone resonators | One closed tube under each bar, **a quarter wavelength** of its fundamental (end correction aside) | Closed tubes resonate at odd harmonics only: they reinforce f1, not 4 f1 | pub | [YAM], [UMD] |
| Vibraphone motor | Discs (fans) on one shaft in the tops of all the tubes; turning opens and closes every tube: amplitude **tremolo** plus a **small pitch fluctuation**, both stronger with speed | The motor's range on typical instruments about 1–12 Hz tremolo | pub (effect) / inf (range) | [YAM], [WIKI-V] |
| Damper pedal | A felt-covered bar under all bars, pressed up by springs; the pedal pulls it away | Without the pedal a note stops in about 0.1 s | pub (mechanism) / inf (time) | [YAM], [SB] |
| Vibraphone sustain | Aluminium's internal loss is tiny: a low bar with pedal down rings **tens of seconds**; high bars a few | Model: T60 ≈ 16 s at F3 → ≈ 4 s at F6 | pub (qualitative) / inf (numbers) | [YAM], [R00] |
| Node holes | The cord passes through holes at the **nodes of the first mode** (0.224 L from each end), so the suspension barely damps it | | pub | [YAM], [FR98] |
| Glockenspiel | Steel (or aluminium) bars, not undercut; range about **G5–C8**; written **two octaves lower** than it sounds | Brass, plastic or rubber mallets; rings long, no damper on most orchestral glocks | pub | [FR98], [WIKI-G] |
| Celesta | Steel bars on felt rails over **wooden resonator boxes**, struck by **felt-covered hammers** through a piano-like action; damper pedal | Range C4–C8 (5 octaves; 4 on small ones), written an octave lower than it sounds | pub | [YAM-C], [UBC], [VSL] |
| Celesta resonators | "amplify the fundamental … especially important because steel bars produce a high proportion of inharmonic partials" | Box Q low (wood, open slot): a broad bloom | pub / inf (Q) | [UBC] |
| Celesta vs glock | Felt hammers and the wooden case make it **less bright** than a glockenspiel | | pub | [UBC], [YAM-C] |
| Mallet contact time | Hertzian contact: τc ∝ (m²/(k²v))^(1/5) for a stiffness exponent 3/2; harder or faster mallets shorter. Hard mallets on xylophone ≈ 0.2–0.5 ms, yarn on marimba ≈ 1 ms | Felt (exponent ≈ 2.5–3.5) shortens faster with speed: τc ∝ v^(−0.3…−0.45) | pub (law) / inf (values) | [FR98], [CH] |
| Contact pulse spectrum | A half-sine of length τc: flat to ≈ 1/(2τc), then rolling off as **1/f²**; first notch at 1.5/τc | | calc | — |
| Music box comb | Steel tines of a cantilever comb; the pins of a turning cylinder lift and release them; low tines carry lead weights | Tuned to within a few Hz by grinding the free end | pub | [MAN], [PAT] |
| Music box damper | Fine wire or quill dampers on the lower tines touch the tine just before the pin does; a poorly set damper "buzzes" | | pub (mechanism) / inf (sound) | [PAT-2] |
| Music box box | Comb screwed to a small soundboard/box; the box's air and wood modes colour it; set on a table it becomes much louder and warmer | | inf | — |

---

## 1. The bar: a free-free beam

A bar resting on cords at its nodes is a beam with both ends free. Its
bending modes have frequencies f_n = (β_n L)² / (2π L²) · √(EI/ρA), with
β_n L = 4.730, 7.853, 10.996, 14.137… [FR98]. Their ratios, 1 : 2.756 :
5.404 : 8.933, are far from harmonic, which is why a plain metal bar
sounds like a bell or a glass and not like a string. For a thick bar,
shear and rotary inertia (Timoshenko) pull the overtones down: measured
glockenspiel bars give about 1 : 2.71 : 5.15 : 8.43 [FR98]. A bar also
has torsional and lateral modes; the torsional ones are excited by a
stroke off the bar's midline and are weak.

Odd modes (1, 3, …) are symmetric about the centre, even ones (2, 4, …)
antisymmetric: a stroke in the middle excites the first and third modes
but not the second. Players hit near the centre for a full tone and near
the edge (towards the end) for a brighter one with more of mode 2.

## 2. The vibraphone

**The undercut.** Removing metal from the underside of the bar's middle
(the arch) lowers the first mode much more than the others, so the maker
can tune mode 2 to exactly two octaves (4 f1) and, on good bars, mode 3
to three octaves and a major third (10 f1) [FR98][R00]. That double
octave is what makes vibes, marimbas and good xylophones sound "in tune"
and pure; the 10th partial is the faint bell-like sparkle on the attack.

**The resonators.** Under each bar hangs a tube closed at the bottom, a
quarter wavelength long [UMD][YAM]. A closed tube resonates at its odd
harmonics only: it reinforces f1 strongly and the bar's 4 f1 not at all,
so the radiated sound is dominated by the fundamental, the bar's own
direct radiation adding the upper partials. A bar on its own is a poor
radiator of its fundamental (it is a dipole, front and back cancelling
around it); the tube is what makes it loud. The tube is a second
resonator, driven by the bar: its sound builds up over Q/(π f) seconds,
some tens of milliseconds, the slight swell after a vibes stroke.

**The motor.** In the open top of every tube sits a disc on a common
shaft turned by an electric motor. Turning, the discs alternately open
and shut the tubes: the resonated fundamental pulses (the tremolo) and,
since the tube's tuning shifts slightly with its mouth, its phase and
pitch wobble a little (a slight vibrato) [YAM][WIKI-V]. One shaft turns
all the discs, so every sounding note pulses together, in phase. Speeds
run from a slow ballad wobble to a fast shimmer; players such as Milt
Jackson used it slow, Gary Burton mostly off, with the discs left open.

**The damper.** A felt-lined bar under all the bars is held against them
by springs; the pedal pulls it down [YAM][SB]. Pedal up, every note stops
within about a tenth of a second (felt damps the upper modes fastest);
pedal down, everything rings. Half-pedalling and "pedal flutter" at chord
changes are part of the technique, as is mallet dampening (a mallet laid
on a ringing bar). Notes ring a very long time: aluminium has almost no
internal loss and the cord holes sit at the nodes, so a low bar rings
for tens of seconds with the pedal down, most of its energy radiated
through the tube.

**Mallets.** Yarn- or cord-wrapped rubber cores, soft to hard. The softer
and the slower, the longer the contact and the darker the tone (the 4f
and 10f partials drop); hard cord mallets bring them out and add a click.
Jazz players use four mallets (two in each hand) for chords.

## 3. The glockenspiel

Plain steel bars, not undercut, so their overtones keep the beam's
inharmonic 2.71 and 5.15. The range is about G5–C8, written two octaves
below where it sounds [FR98][WIKI-G]. Hard mallets (brass, hard plastic)
on steel mean a short contact (≈ 0.1 ms): the upper partials are strong,
and the stroke has a bright metallic tick. Steel's low loss means a long
ring, several seconds even in the top octave. Orchestral glockenspiels
mostly have no dampers; the notes overlap into a shimmering wash.

## 4. The celesta

A keyboard instrument (Mustel, 1886): steel bars on felt rails, each over
a tuned wooden resonator box, struck from below by felt-covered hammers
through a simplified piano action, with dampers and a damper pedal
[YAM-C][UBC]. The resonator boxes amplify the fundamental, needed because
"steel bars produce a high proportion of inharmonic partials" [UBC]; the
felt hammer's long contact strips most of the upper partials away. The
result is the round, sweet, bell-like tone of the Sugar Plum Fairy: less
bright than a glockenspiel, fairly short in sustain (the boxes radiate
the energy quickly), with a soft mechanical thump from the action. The
range is C4–C8 on a five-octave instrument, written an octave lower.

## 5. The music box

A steel comb: each tooth (tine) is a cantilever clamped at the comb's
base [MAN]. Cantilever modes are 1 : 6.267 : 17.55 : 34.39, very far
apart, so a tine sounds an almost pure fundamental with a high, quickly
dying "tink" at 6.27 times it: the characteristic tinkle. Low tines are
weighted with lead blobs to bring their pitch down in a short comb, which
moves their overtones (not modelled; see open points). The pins of the
turning cylinder lift each tine and let it go: the excitation is a
released static deflection, which holds little of the higher modes (their
share falls as 1/ω_k² in displacement) plus the pin's dry steel tick as
it slips off. The comb is screwed to a small wooden box or a base, whose
air and wood resonances (some hundreds of Hz to a few kHz) colour it; set
on a wooden table the whole table radiates and it becomes much louder and
warmer. When a pin comes round to a tine that still rings, the tine's
damper (a fine wire or quill under the lower tines) touches it first and
chatters against it for a few milliseconds before the pin lifts it: the
faint buzz that badly set dampers make loudly [PAT-2].

## 6. What the model takes from this

- Modes from beam theory (table above), one complex resonator each,
  exact in frequency.
- Excitation weighted by the half-sine contact spectrum, its length from
  the mallet's hardness and speed (Hertz), relative to the fundamental.
- Decays per mode, longest for the fundamental, upper modes faster;
  dampers shortening them, the upper ones most.
- Vibraphone: tube resonator on f1 (Q ≈ 25), bar's own fundamental weak,
  the tube's output gated by cos² of the shaft angle (floor ≈ 14 %), the
  tube's tuning nudged 0.3 % as it shuts (the vibrato), one shaft phase
  for all notes.
- Celesta: box resonator on f1 (Q ≈ 12), felt contact 0.8–2.2 ms,
  action thump.
- Music box: cantilever modes, release excitation, pin tick, a three-mode
  box, damper chatter (a one-sided contact on the old swing) on restrike.

## Sources

- [FR98] N. H. Fletcher, T. D. Rossing, *The Physics of Musical
  Instruments*, 2nd ed., Springer 1998, ch. 2 (bars), ch. 19 (mallet
  percussion: marimba, xylophone, vibraphone, glockenspiel, chimes).
- [R00] T. D. Rossing, *Science of Percussion Instruments*, World
  Scientific 2000, ch. on bar percussion.
- [CH] A. Chaigne, V. Doutaut, "Numerical simulations of xylophones. I.
  Time-domain modeling of the vibrating bars", JASA 101 (1997): mallet–bar
  Hertzian contact.
- [YAM] Yamaha, "Anatomy of a vibraphone",
  https://hub.yamaha.com/anatomy-of-a-vibraphone
- [YAM-C] Yamaha, "Here's what you need to know about celestes",
  https://hub.yamaha.com/drums/percussion/heres-what-you-need-to-know-about-celestes ;
  "The Structure of the Celesta", https://www.yamaha.com/en/musical_instrument_guide/celesta/mechanism
- [UBC] UBC Phys341 wiki, "Celeste", https://wiki.ubc.ca/Course:Phys341_2020/Celeste
- [VSL] Vienna Symphonic Library, "Celesta", https://www.vsl.co.at/academy/percussion/celesta
- [UMD] University of Maryland lecture demonstration H4-32, "Vibraphone",
  https://lecdem.physics.umd.edu/h/h4/1908-h4-32.html
- [SB] Soundbridge, "The Vibraphone – Orchestral Percussions",
  https://www.soundbridge.io/the-vibraphone-orchestral-percussions
- [WIKI-V] Wikipedia, "Vibraphone"; [WIKI-G] Wikipedia, "Glockenspiel".
- [MAN] University of Manchester, "Dynamics: Free Vibration" (music box
  cantilever bars), https://epsassets.manchester.ac.uk/structural-concepts/Dynamics/freevibration/vibration_pra1.php
- [PAT] US patent 11513476, "Musical comb for a timepiece striking
  mechanism" (tine tuning by the free end); [PAT-2] music-box comb and
  damper patents, e.g. US 3319507 A, US 2634649 A.
