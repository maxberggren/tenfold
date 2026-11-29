# The steel-string acoustic guitar: research

What Chords' ACOUSTIC and Arp's Acoustic (`src/acoustic.h`) are built from:
a dreadnought flat-top (the Martin D-18/D-28 and Gibson J-45 family) strung
with phosphor-bronze light strings and played with a pick (Chords) or with
the fingers and thumb (Arp), as the acoustics literature and string makers'
data describe it. `docs/acoustic.md` maps the model's constants to these.
**inf** marks a value I had to estimate where nothing is published; **calc**
one worked out from published inputs.

The chain:

    pick / thumb / finger → string (2 polarisations, stiff, lossy)
        → bridge & saddle → spruce top + air cavity + back (the body)
        → radiation → two microphones in a room
                ↑___ the open strings ring in sympathy through the bridge ___|

## 1. Why it is not a nylon guitar

The classical guitar (`docs/` for NYLON, `src/nylonguitar.h`) and the
dreadnought share a shape and six strings, and nothing else that matters to
the ear:

| | classical (nylon) | dreadnought (steel) |
|---|---|---|
| string tension | 60–75 N per string, ~400 N total | 100–135 N per string, ~720 N total (D'Addario EJ16) |
| string material | nylon / nylon-core wound, viscoelastic | steel / phosphor-bronze wound on a steel core |
| high-partial decay | fast (polymer internal friction) | slow, string losses dominated by air, not material [FR98, PLF14] |
| inharmonicity B | 2–9×10⁻⁵ | 1–2×10⁻⁴ on the plain strings when fretted (calc, below) |
| top | fan-braced, thin, light | X-braced, stiffer, heavier, bigger |
| air mode A0 | ~95–105 Hz, smaller body | ~95–105 Hz, much bigger volume, stronger [Cal78] |
| excitation | flesh and nail, contact 1–3 ms | plastic pick, contact well under 1 ms, sharp release |
| genre | classical, bossa: arpeggios, rasgueado | folk, rock, country, singer-songwriter: strummed open chords |

The result the ear knows: a steel strum is a bright *shimmer* that lasts
(partials above 2 kHz still audible seconds after the strum), a big woody
*boom* under 150 Hz from the dreadnought's cavity, a pick's *click* on every
string and a *jangle* where the stiff strings' stretched partials beat
against each other. Nylon is round, the treble gone in a second.

## 2. The strings

### Set, tension, scale

A light phosphor-bronze set (D'Addario EJ16, .012–.053) on a 25.4" (645 mm)
scale, the dreadnought's. D'Addario's tension chart gives roughly (lbf → N):

| string | gauge | type | tension |
|---|---|---|---|
| E4 | .012 | plain steel | 23.3 lb ≈ 104 N |
| B3 | .016 | plain steel | 23.3 lb ≈ 104 N |
| G3 | .024 | phosphor bronze wound | 30.3 lb ≈ 135 N |
| D3 | .032 | PB wound | 29.8 lb ≈ 133 N |
| A2 | .042 | PB wound | 29.5 lb ≈ 131 N |
| E2 | .053 | PB wound | 25.5 lb ≈ 113 N |

### Inharmonicity

A stiff string's partials are stretched [F64, FR98]:

    f_n = n·f0·√(1 + B·n²),   B = π³·E·d⁴ / (64·T·L²)

With E = 2×10¹¹ Pa for steel, the plain E4 (d = 0.305 mm, 104 N, 0.645 m)
gives B ≈ 2×10⁻⁵ open; the plain B3 (d = 0.406 mm) ≈ 6×10⁻⁵ (**calc**). A
wound string's stiffness is its core's (roughly 0.4–0.45 mm on the A and E),
so the wound strings land in the same 3–7×10⁻⁵ range (**calc**). Fretting
shortens L: B grows as 1/L², four times at the 12th fret. Järveläinen et al.
[JVK01] put the audibility threshold of B around 10⁻⁵ for low notes, so on a
steel string it is heard, and in a strum the slightly stretched partials of
six strings beat against each other: the jangle. Nylon's B is a third of
these at the same gauge-to-tension.

### Losses and decay

Steel strings lose energy mostly to air drag and to the bridge, little to
internal friction [FR98 §9, PLF14]; the loss grows with frequency much more
slowly than nylon's. Measured T60s for a good dreadnought (from published
decay plots and the usual folklore of "sustain", **inf** within these
bounds): the open low E rings 8–12 s at its fundamental, the open high E
4–6 s; the partials near 3 kHz last 1.5–2.5 s, which is why a held
strum keeps its shimmer while a nylon strum goes dark within a second. A
fretted note decays faster than an open one (the finger's flesh is a lossy
termination): about two thirds the T60 (**inf**).

### Two polarisations, two-stage decay

The string vibrates in two planes. The vertical (perpendicular to the top)
drives the bridge hard and so radiates loudly and decays fast; the horizontal
drives it weakly and lasts. A pluck excites both; coupling at the bridge and
slightly different effective lengths make them beat and give the guitar's
two-stage decay: a loud first second and a long quieter tail [W04, FR98].
The planes differ by a fraction of a cent to about a cent.

### Tension modulation

A hard pick stroke stretches the string; its pitch starts a few cents sharp
and settles within ~50–100 ms (pitch glide, [TVK00]). Steel's high Young's
modulus makes this smaller than on nylon for the same amplitude, 2–5 cents
on a strong strum (**inf**).

## 3. The excitation

### The pick

A plectrum (0.5–1 mm celluloid or Tortex) presses the string aside and
slips off. The string's initial shape is a triangle with its apex at the
pick; the force on the bridge for such a pluck is close to a rectangular
pulse train whose duty is the pluck position β (pluck distance from the
saddle over the vibrating length), so its spectrum falls as sin(nπβ)/n
[FR98 §9.2, Smith PASP]. The slip-off is fast: for a thin pick the contact
ends in a fraction of a millisecond, which keeps the spectrum up to ~8 kHz;
the finger's or thumb's flesh releases over 1–3 ms [W04], a natural
low-pass at a few hundred Hz to 2 kHz. The pick also clicks: the plastic
hitting and leaving the steel, a broadband tick concentrated 3–7 kHz,
a millisecond long (**inf**, heard on every close-miked strum).

The strumming hand crosses the strings over the soundhole's bridge-side
edge: on a 645 mm scale about 120–170 mm from the saddle, β ≈ 0.19–0.26.
Picking nearer the bridge (smaller β) brightens; near the neck it is warmer.

Over a wound string the pick also *scrapes*: the ridges of the winding give
a short noisy zip, louder on a strum than a single pick (**inf**).

### The strum

A strum is the pick crossing the six strings one after another. The sweep
takes 10–40 ms for six strings (Matsushita & Iwase's motion capture of
strumming, and the timing studies of flamenco rasgueado [FN13] report sweeps
of this order: **inf** for the exact spread), about 3–7 ms per string, longer
on soft, slow strokes, shorter on hard ones. In folk and pop playing:

- the hand moves continuously up and down on a grid (eighths or sixteenths),
  striking on the way down on the strong positions and on the way up on the
  "and"s; skipped beats are the hand moving without touching the strings;
- **downstrokes** start on the bass string (the root of the shape) and
  usually hit all the strings; they are louder and bassier;
- **upstrokes** start on the high E and usually catch only the top three or
  four strings, lighter and brighter;
- **accents** are struck harder (louder, brighter, faster sweep);
- **chucks** (muted strums): the fretting hand relaxes or the strumming
  palm slaps the strings, so the stroke is a pitch-less "chk": a thump of
  the body under 300 Hz plus string and pick noise above 1 kHz, gone in
  30–60 ms. Commonly on the backbeat (2 and 4) in folk-pop and reggae-pop;
- between chords the fretting fingers lift: the fretted strings are damped
  in a few tens of milliseconds, the open strings keep ringing.

### Fingerpicking

Folk fingerpicking (Travis picking): the thumb (often palm-muted lightly)
alternates bass strings while the fingers pick melody and chord tones on the
treble strings, each note left to ring over the next. The thumb attack is
fleshy and round; the fingers, with or without nails, crisper.

## 4. Chord shapes

A guitar plays a chord as a *shape* on six strings in standard tuning
(E2 A2 D3 G3 B3 E4): one note per string or the string muted, at most four
fretting fingers, unless the index finger lays a **barre** across several
strings at one fret; a hand spans about four frets low on the neck. The
shapes every player knows:

- *open chords* (first position, open strings ringing): E, Em, A, Am, D, Dm,
  C, G, E7, A7, D7, Cmaj7, Fmaj7, Asus4, Dsus2, …;
- *barre chords*: the E shape (root on the 6th string: F, F#m, G7, …) and
  the A shape (root on the 5th: B, Bm, C#m, …);
- *with a capo*: open shapes moved up, the open strings now at the capo's
  fret: brighter and more chimey, shorter strings, used to play open shapes
  in any key.

Rules a voicing follows: the bass (lowest string struck) is the root;
muted strings are the low ones (a C chord skips the low E, a D chord the low
E and A), so a downstroke starts from the root; every chord tone is present
(the fifth may go in a seventh chord); the shape fits the hand.

## 5. The body

### Low-frequency coupling: the air and the top

Below 300 Hz the guitar is a two-oscillator system [CV80, Cal78]: the
Helmholtz air mode of the cavity through the soundhole and the top's
fundamental (1,1) mode, coupled. They push each other apart into the two
lowest resonances: on dreadnoughts **A0 ≈ 95–105 Hz** (air leading) and the
**T(1,1) ≈ 180–220 Hz** (top leading), with an anti-resonance between them
where air and top radiate out of phase [FR98 §9.4, CV80]. The dreadnought's
large volume (≈ 17–18 litres against a classical's 12–14) gives a strong A0
radiating well: the "boom" that defines the shape. Measured mode Q values
are around 10–25 for A0 and 20–40 for the top modes in situ (**inf** from
published admittance curves; the model uses lower Q since it is a filter
for a broadband strum and the strings themselves carry the sustain).

### Upper modes

The back's (1,1) lies around 220–260 Hz on rosewood/mahogany backs. Above
that, the X-braced top has dipole and higher plate modes: (2,1) ≈ 280–330
Hz, (1,2) ≈ 380–450 Hz, and a dense band 500 Hz–1.5 kHz [FR98 §9.5,
**inf** for exact values]. Above ~1.5 kHz the response is a smooth
statistical region with a broad presence around 2–4 kHz (the "sparkle" of a
spruce top) and a fall above 5–6 kHz. A dreadnought's characteristic
response compared with smaller bodies: more output below 150 Hz, a slight
scoop around 400–800 Hz (the "mid scoop" heard on strummed dreadnoughts),
and a bright, airy top.

### Radiation and microphones

Studio acoustic guitars are recorded with a pair: one microphone at the
12th–14th fret (bright, string-dominated, less boom) and one at the lower
bout or the bridge (body-dominated, warmer), or an XY pair a foot away. The
stereo image of a strum: the bass on one side, the trebles spread, with a
small room around it.

### Sympathy

Strummed open chords ring on through the open strings sympathetically
excited via the bridge: the guitar's halo. With a capo the open strings are
at the capo's pitches.

## 6. What the ear checks

1. The strum: a fast roll, low to high on the way down, high to low on the
   way up, each string's pick tick audible.
2. Brightness that lasts: energy above 2 kHz measurable for 1–2 s.
3. A body "boom" around 100 Hz and a top resonance around 200 Hz.
4. Real shapes: an open G (G2 B2 D3 G3 B3 G4), C (C3 E3 G3 C4 E4), D (D3 A3
   D4 F#4) etc., not piano close voicings.
5. Chucks: dead, percussive strokes on the backbeat.
6. Long decays, open strings ringing, fretted strings choked between chords.

## References

- [Cal78] G. Caldersmith, "Guitar as a reflex enclosure", JASA 63 (1978).
- [CV80] O. Christensen & B. B. Vistisen, "Simple model for low-frequency
  guitar function", JASA 68 (1980).
- [F64] H. Fletcher, "Normal vibration frequencies of a stiff piano string",
  JASA 36 (1964).
- [FN13] E. Freire & L. Nézio, "Study of the tremolo technique on the
  acoustic guitar", SMAC/ICMC-era study of strumming/tremolo timing.
- [FR98] N. H. Fletcher & T. D. Rossing, *The Physics of Musical
  Instruments*, 2nd ed., Springer (1998), ch. 9 (guitars and lutes).
- [JVK01] H. Järveläinen, V. Välimäki & M. Karjalainen, "Audibility of the
  timbral effects of inharmonicity in stringed instrument tones", ARLO 2
  (2001).
- [KVT98] M. Karjalainen, V. Välimäki & T. Tolonen, "Plucked-string models:
  from the Karplus-Strong algorithm to digital waveguides and beyond", CMJ
  22:3 (1998).
- [PLF14] A. Paté, J.-L. Le Carrou & B. Fabre, "Predicting the decay time
  of solid body electric guitar tones", JASA 135 (2014).
- [TVK00] T. Tolonen, V. Välimäki & M. Karjalainen, "Modeling of tension
  modulation nonlinearity in plucked strings", IEEE TSAP 8 (2000).
- [W04] J. Woodhouse, "On the synthesis of guitar plucks" and "Plucked
  guitar transients: comparison of measurements and synthesis", Acta
  Acustica 90 (2004).
- J. O. Smith, *Physical Audio Signal Processing* (online, CCRMA): the
  plucked string, the bridge force of an ideal pluck, commuted synthesis.
- D'Addario EJ16 Phosphor Bronze Light tension chart.
