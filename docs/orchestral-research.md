# The orchestral kit: research notes

What a film score's percussion section is, physically, and what the model
(`src/orchestral.h`, the Drums page's **orchestral** kit) takes from it.
Sources are listed at the end; **est.** marks a value I estimated where I
found nothing published.

## The section and how it is used

A film score's percussion is the orchestra's section, recorded in a large
scoring stage, plus the instruments film music borrowed: taiko ensembles,
and the "braam" (a low brass blast, often layered with synths). What it
plays is mostly:

- **Hits**: bass drum, timpani, taiko and a crash or clash cymbals together
  on a downbeat, ringing out into the hall.
- **Ostinati**: taiko and toms in repeating sixteenth figures under
  strings; a snare's march figure.
- **Rolls**: a timpani or bass drum roll swelling into a hit; a suspended
  cymbal rolled with soft mallets from nothing to a roar (the "cymbal
  swell"); a snare's buzz roll.
- **Colour**: tubular bells (church, doom), a timpani glissando made with
  the pedal while the drum is rolled.

## Membranes

### The ideal membrane

A circular membrane of radius *a*, tension *T* (N/m) and areal density σ
(kg/m²) vibrates in modes (m, n) with m nodal diameters and n nodal
circles. The mode shape is J_m(j_mn r/a)·cos mθ, and the frequency is

  f_mn = j_mn / (2π a) · √(T/σ),

with j_mn the n-th zero of J_m. The ideal ratios are inharmonic: (0,1) 1,
(1,1) 1.59, (2,1) 2.14, (0,2) 2.30, (3,1) 2.65 … [FR §3.5, §18.1].

### Air loading and the kettle (timpani)

A drumhead is so light (a 0.19 mm Mylar timpani head is about 0.26 kg/m²)
that the air it pushes is a large part of the moving mass. The air's
inertia lowers every mode, the low modes most (their pressure field
reaches further). In a timpani this pulls the (m,1) modes into a nearly
harmonic series:

| Mode | Ideal ratio | In air (measured, 65 cm timpani) |
|---|---|---|
| (1,1) | 1.00 | 1.00 |
| (2,1) | 1.34 | 1.50 |
| (3,1) | 1.66 | 1.98 |
| (4,1) | 1.98 | 2.44 |
| (5,1) | 2.29 | 2.94 |

[FR Table 18.4, after CDR84; R82]. The heard pitch is the (1,1) (the
"principal tone"); (2,1), (3,1), (4,1) a fifth, an octave and a major
tenth above make it sound like a note.

The kettle's enclosed air resists the axisymmetric modes (they change the
volume), raising (0,1) and (0,2); the kettle has little effect on the
others [FR §18.2; RCJ99].

**Model.** I give each mode an added air mass β_mn = χ·ρ_air·a/σ·j_mn^(-p)
times the head's own, and each axisymmetric mode the cavity's stiffness
ρc²/V·(∫ψ)²/∫ψ² = ρc²/V·4πa²/j². With χ = 5.8 and p = 1.1 (fitted) a 26"
head on a kettle gives (1,1) 1, (2,1) 1.48, (3,1) 1.97, (4,1) 2.46,
(5,1) 2.95: Rossing's series. The same two constants then build every
other drum from its own size and head.

### Damping

Each mode loses energy to the head (internal losses, Q of a few hundred for
Mylar, much lower for hide) and by radiating. The (0,n) modes radiate as
monopoles and die fast (a timpani's (0,1) is gone in a fraction of a
second: "it contributes the thump"); the (1,1) is a dipole and rings for
seconds; higher multipoles radiate less still while ka < m+1 [FR §18.2,
§7]. The model's radiation damping follows a multipole's efficiency,
(ka)^(2m+2) / (c_m + (ka)^(2m+2)).

Measured on timpani: the (1,1) decays in about 1–4 s depending on the
drum, the (0,1) in well under half a second [FR §18.2; R82].

### Two heads: bass drum, snare, taiko

With two heads the air between them couples their axisymmetric modes:
each (0,n) splits into a pair, one with the heads moving together (no
compression) and one against [FR §18.4–18.5]. On a bass drum the two heads
are usually tuned a little apart, and the pair's beating is part of its
sound. The non-axisymmetric modes barely couple and ring at each head's own
tension.

**Model.** For each (0,n) a 2 × 2 eigenproblem of the two heads' stiffness,
mass and the shared cavity; the second head's (1,1), (2,1), (3,1) ring
on their own, excited weakly.

### Strike point

Struck at a point, a mode is excited in proportion to its shape there.
At the centre only the (0,n) modes sound (J_m(0) = 0 for m ≥ 1): dull and
boomy. Timpanists play about a quarter of the way in from the rim, where
the (1,1) series is strong and the (0,1) weak [FR §18.2]. Bass drums are
struck about a third of the way out from the middle; taiko are struck in
the middle, for the boom.

### The mallet: Hertz contact

A felt mallet is a nonlinear spring: its contact force grows as δ^α with
α ≈ 2–3.5, so its contact time shortens as it lands faster, τ ∝ v^(-1/5)
for a Hertzian contact [CD97; S95]. The contact's spectrum falls off above
about 1/τ: a soft hit is dark, a hard one bright, from the same mallet.
Typical contact times: felt timpani mallet 2–4 ms; bass drum beater
(lambswool) 6–12 ms; snare stick under 1 ms; yarn mallet on a cymbal a few
ms **est.**

**Model.** A half-sine force pulse carrying the stroke's impulse, its length
from the mallet's contact time at ff times (v/v_ff)^(-1/5); the tone knob
is the mallet's hardness.

### Tension modulation

A large displacement stretches the head and raises its tension, so a loud
hit starts sharp and its pitch falls as it rings (Kirchhoff-Carrier). It
is clear on toms and taiko, small on timpani [FR §3.5, §18.3].

**Model.** Every head mode's frequency times 1 + g·(E/E₀)·v², E the head's
modal energy.

## The instruments

### Timpani

Sizes and ranges (a standard set of four, in inches, and their usual
compass): 32" D2–A2, 29" F2–C3, 26" A2–E3, 23" D3–A3 [common orchestration
references; ranges vary ±a tone]. Pedal timpani retune over about a fifth
and can glide while the drum sounds: the pedal glissando, usually with a
roll. Rolls are single strokes, alternating hands; their speed follows the
drum's pitch (slower on the low drums, so the strokes don't choke the
note, faster on the high ones), roughly 8–16 strokes a second **est.,
from timpani method books' advice**.

### Concert bass drum

36" × 18" (or larger), two heads, struck with a large soft beater off
centre. Its lowest modes are 40–50 Hz and nearly harmonic with the next
few, which with the beating of the two heads gives an indefinite, booming
pitch [FR §18.5]. Rolls with two beaters (or a double-ended one) make
"thunder".

### Snare drum

14" × 6.5", a coated batter head and a thin snare-side head (about 3 mil)
with metal wires stretched against it. The snare head's motion throws the
wires off and they slap back: a burst of noise each cycle, which gives the
snare its sound and damps the snare head [RBZF92]. Snares off, the drum
rings like a high tom. The orchestral roll is a buzz (closed) roll: each
stroke pressed into the head bounces several times, so the strokes blend
into a continuous sound.

### Taiko

- **Nagado-daiko** (chu-daiko): a barrel carved from one keyaki log, two
  thick cowhide heads tacked on (fixed tension), 1.4–2 shaku (42–60 cm)
  heads. Struck in the middle with thick bachi (hardwood sticks). The
  sound is a deep "don" with a long ring and a pitch that falls after a hard
  hit. **est.** fundamental about 100–150 Hz for a 1.6 shaku drum.
- **O-daiko**: the largest, 3 shaku (90 cm) and up, on a stand; a very
  deep, long boom, 50–70 Hz **est.**
- **Shime-daiko**: small, its heads laced (or bolted) very tight over a
  short body; a high, dry crack that keeps the ground rhythm (ji).
- **Ka**: the bachi on the drum's rim (fuchi), a dry wooden click.

Hide is thick (1–2 mm) and lossy: the heads are heavy, so air loading is
small and the modes stay closer to the ideal membrane's inharmonic ratios
than a timpani's do.

### Suspended, crash and clash cymbals

Cymbals are thin bronze plates whose vibration becomes nonlinear even at
moderate amplitude: energy struck into the low modes flows to higher and
higher ones ("wave turbulence"), so a cymbal's shimmer builds after the
hit (tens to a hundred milliseconds) and a hard hit is far brighter than a
soft one, not just louder [CTT05; TBC12; FR §20]. A suspended cymbal rolled
with yarn mallets starts as a dark hum and blooms into a roar. Clash
(hand) cymbals are a pair struck against each other; the rims meet at
slightly different moments and the air trapped between them gives a
low "whoosh" [FR §20.2].

### Tubular bells (chimes)

Brass tubes hung by one end, struck at the top cap with a rawhide or
plastic mallet. Their bending modes follow a free-free bar's, f ∝ β_n²
(β = 4.73, 7.85, 11.00, 14.14, 17.28, 20.42 …), so modes 4, 5 and 6 sit
at 8.93 : 13.34 : 18.64 = 2 : 2.99 : 4.17 of mode 1, close to 2 : 3 : 4; the
ear hears a strike note an octave below mode 4 [FR ch. 19–20; R00]. They ring
for many seconds. Orchestral sets span about C4–F5 (sounding).

## Rolls

A roll is not a repeated sample: the drum keeps ringing, and each stroke
adds energy to modes already moving, at a slightly different spot and with
a slightly different force from each hand. That is what the model does:
strokes go into the same resonators, alternate hands land on two spots
apart, each a little early or late and the weaker hand softer.

## The hall

Film percussion is heard in a big scoring stage: a reverberation time of
roughly 2–2.5 s at mid frequencies, shorter in the highs, early
reflections from walls tens of metres away **est.** (I found no single
published figure I trust for the well-known stages.)

## Sources

- [FR] N. H. Fletcher, T. D. Rossing, *The Physics of Musical Instruments*,
  2nd ed., Springer, 1998. Ch. 3 (membranes), 7 (radiation), 18 (drums),
  19–20 (bars, cymbals, chimes).
- [R00] T. D. Rossing, *Science of Percussion Instruments*, World
  Scientific, 2000.
- [R82] T. D. Rossing, "The physics of kettledrums", *Scientific American*
  247(5), 1982.
- [CDR84] R. S. Christian, R. E. Davis, A. Tubis, C. A. Anderson, R. I.
  Mills, T. D. Rossing, "Effects of air loading on timpani membrane
  vibrations", *J. Acoust. Soc. Am.* 76, 1336–1345, 1984.
- [RCJ99] L. Rhaouti, A. Chaigne, P. Joly, "Time-domain modeling and
  numerical simulation of a kettledrum", *J. Acoust. Soc. Am.* 105,
  3545–3562, 1999.
- [RBZF92] T. D. Rossing, I. Bork, H. Zhao, D. O. Fystrom, "Acoustics of
  snare drums", *J. Acoust. Soc. Am.* 92, 84–94, 1992.
- [CD97] A. Chaigne, V. Doutaut, "Numerical simulations of xylophones. I.
  Time-domain modeling of the vibrating bars", *J. Acoust. Soc. Am.* 101,
  539–557, 1997 (the mallet's Hertzian contact).
- [S95] A. Stulov, "Hysteretic model of the grand piano hammer felt",
  *J. Acoust. Soc. Am.* 97, 2577–2585, 1995.
- [CTT05] A. Chaigne, C. Touzé, O. Thomas, "Nonlinear vibrations and chaos
  in gongs and cymbals", *Acoust. Sci. & Tech.* 26, 403–409, 2005.
- [TBC12] C. Touzé, S. Bilbao, O. Cadot, "Transition scenario to turbulence
  in thin vibrating plates", *J. Sound Vib.* 331, 412–433, 2012.
- [BW13] S. Bilbao, C. Webb, "Physical modeling of timpani drums in 3D on
  GPGPUs", *J. Audio Eng. Soc.* 61, 737–748, 2013.
