# High-gain rhythm guitar: the physics, in numbers for a model

Compiled 2026-11-28 for Chords "DRIVE" (`src/drive.h`). Bracketed tags
such as [FR98] point to the source list at the bottom.

Each value is marked by where it comes from:
- **pub**: stated in the source.
- **fig**: read off a published figure, roughly ±10 %.
- **calc**: my arithmetic on published numbers.
- **inf**: my inference or estimate, with nothing published on it.

**Caveat.** I compiled this from the literature as I know it. I had no
web access in this session to re-check page numbers. The numbers on
strings, pickups and tube stages are textbook values, well established.
The numbers on cabinets and production practice come from manufacturer
data and engineering practice, not peer-reviewed measurement, and are
labelled as such. Treat every **inf** as a starting value that was tuned
by ear-proxy analysis (see `docs/drive.md`).

---

## 0. Numbers for the model (summary table)

| Quantity | Value | Range / notes | Tag | Source |
|---|---|---|---|---|
| Scale length | 648 mm (25.5"), superstrat/Fender; Les Paul 628 mm (24.75") | DRIVE uses 648 mm | pub | [FR98] |
| Strings | .010–.046 (or heavy-bottom .010–.052), E standard E2 82.4 Hz … E4 329.6 Hz | Low three wound | pub | maker data |
| Open-string T60, fundamental | Low E 6–10 s; high e 2–4 s on a solid body | Shorter on fretted notes (shorter length, more damping) | fig / inf | [FR98], [JS83] |
| Treble decay | Partials near 3 kHz die 4–10× faster than the fundamental | Frequency-dependent loss in the string and at the supports | fig | [VV06] |
| Inharmonicity B | 10⁻⁵ … 10⁻⁴ for electric strings (plain trebles highest) | f_n = n f₀ √(1+Bn²) | pub | [FR98] |
| Picking position | 80–130 mm from the saddle for rhythm playing, beta ≈ 0.12–0.20; palm-muting moves the pick nearer the bridge (beta ≈ 0.08–0.12) | Notches at n ≈ 1/beta | inf from practice; the comb law is pub | [FR98] |
| Pluck spectrum | Ideal triangle pluck: a_n ∝ sin(nπβ)/n² (displacement); the pick's width and stiffness add a low-pass at a few kHz | | pub | [FR98] |
| Tension modulation | A hard stroke sounds sharp by a few cents at the attack and settles in tens of ms | Grows with amplitude² | pub (mechanism) / inf (cents) | [TV00] |
| Palm mute | The heel of the hand on the strings at the saddle. Fundamental T60 ≈ 0.1–0.3 s; treble dies in ~10–20 ms. The "chug" | | inf (from recordings) | — |
| Bridge humbucker position | Coil centres ≈ 30 and 50 mm from the saddle (coil spacing ≈ 18 mm) | | pub (maker drawings) | [LEM] |
| Pickup sensing | EMF ∝ string velocity at the coil × flux gradient: +6 dB/oct tilt on top of the position comb | | pub | [JUN], [ZOL] |
| Pickup comb | Coil at x/L = β reads mode n with weight sin(nπβ). A humbucker sums two such combs (series), which fills each coil's notches in the mids | | pub | [ZOL] |
| Pickup resonance | Hot humbucker (≈ 8 H, 16 kΩ DCR) with ≈ 500–700 pF cable: peak ≈ 2–3 kHz, Q ≈ 1.5–2.5; a PAF (≈ 4.5 H) peaks higher, ≈ 3.5–5 kHz | f = 1/(2π√LC) | pub (L, C) / calc (f) | [LEM], [ZOL] |
| Volume pot | Rolling a 500 kΩ audio-taper pot back to "6–7" drops the level 8–14 dB and darkens it (no treble bleed) | Players clean up an amp for chords this way | inf / practice | [LEM] |
| Boost in front | Tube Screamer-type: mid hump near 700–800 Hz from a ≈ 720 Hz high-pass in the clipping path, played "drive 0, level max". Cuts the lows going into the amp: the "tight" metal sound | | pub (circuit) | [YEH09] |
| 12AX7 stage | μ ≈ 100; gain per stage 30–60 (30–35 dB). Grid conduction clips the positive swing hard and early; cutoff clips the negative swing later and softer: asymmetric, even harmonics | | pub | [PY09], [YEH09] |
| Cascaded stages | High-gain preamps (Soldano SLO, Mesa Rectifier, 5150) cascade 3–5 stages, 60–90 dB of available gain | | pub | [PY09] |
| Interstage coupling | 1–22 nF into 0.47–1 MΩ: high-passes from ~7 Hz up to ~150 Hz. Small caps keep the lows from flooding the next stage (less flub, less blocking) | | pub (circuit) / calc | [PY09] |
| Miller capacitance | ≈ 1.6 pF × (1+μ) ≈ 160 pF against the grid stopper: low-passes ≈ 6–15 kHz per stage, more fizz control | | calc | [YEH09] |
| Grid blocking | Grid current charges the coupling cap: the bias shifts with the envelope (attack ms, recovery ~50–200 ms), the classic "bloom then sit" of a hard-driven stage | | pub | [PY09] |
| Tone stack | Marshall/Mesa TMB: a fixed mid dip ≈ 400–800 Hz even with mid at max; bass and treble shelves around it | | pub | [YS06] |
| Power amp | Push-pull EL34/6L6/5881: symmetric clipping (odd harmonics), negative feedback with presence (HF boost 3–6 kHz) and resonance/depth (LF boost ~ 80–120 Hz), supply sag compresses a few dB | | pub | [PY09] |
| 4x12 cabinet | Closed back, 4 × 12" Celestion Vintage 30: resonance ≈ 75 Hz, usable range ≈ 70 Hz–5 kHz; a broad rise into the 1.5–3 kHz presence region, a dip near 3–3.5 kHz, a cone-breakup peak near 4.5–5 kHz, then a fall of 24–40 dB/oct | Close SM57 on the cap edge | pub (maker spec sheet) / fig (curve) | [CEL] |
| Aliasing | Hard clipping makes harmonics well above Nyquist; without 4–8× oversampling they fold down as inharmonic "fizz" | | pub | [PY09], [YEH09] |
| Noise gate | Metal rigs gate the guitar (a key from the guitar, the gate after the preamp): stops are silent and the hiss of 60+ dB of gain is never heard between notes | Attack < 1 ms, release 20–80 ms | inf / practice | [MYN17] |
| Double-tracking | Two (or four) separate performances, panned hard L and R. The takes differ by a few ms in timing, slightly in tuning and in pick attack: the width and size of the wall | | pub (practice) | [MYN17] |
| Timing spread between takes | Typically ≈ 2–15 ms per stroke for a tight player; beyond ≈ 30 ms it reads as sloppy | | inf | [MYN17] |

---

## 1. The instrument

A solid-body electric guitar with steel strings. The body barely moves, so
the string's own loss decides how long a note rings. A steel string on a
solid body rings for many seconds [FR98]. The strings drive no air worth
hearing. What we hear is the pickup's voltage, after the amp has
transformed it beyond recognition. Distortion compresses the signal, so a
note's decay is heard mostly as a slow change of tone, until the string
falls below the amp's clipping level. Then the note drops quickly to the
noise, or to the gate.

### 1.1 The string

The ideal string is a waveguide: two travelling waves, reflected at the nut
and the saddle [JS83], [VV06]. In discrete time this is one delay loop of
length P = f_s/f₀ samples with three parts:
- a loss filter that sets how fast each frequency decays;
- a dispersion allpass for stiffness;
- a fractional-delay interpolator to keep the pitch in tune.

Jaffe and Smith's extensions of Karplus–Strong [JS83] give tuning,
decay stretching and pick position. Välimäki et al. [VV06] give a loss
filter fitted to the measured T60 of the fundamental and of a treble
partial, which is what DRIVE does.

**Pick position.** A pluck at β = d/L leaves out every mode with
sin(nπβ) = 0. Rhythm players pick fairly near the bridge. Palm-muting
pushes the hand, and so the pick, nearer still. The tone gets thinner and
more "chunky" there.

**The pick.** A thin, stiff plectrum is a sharp pluck. The spectrum falls
as 1/n² (a triangular displacement). The pick's width and its slip add a
gentle low-pass, about 1–3 kHz for a soft stroke and above 5 kHz for a hard
one. That low-pass is the main way pick dynamics change the tone.

**Tension modulation.** A large swing stretches the string. The pitch goes
sharp at the attack and falls back as the amplitude decays [TV00]. On a
hard-picked low E through high gain this is audible as the "growl" of the
attack.

**Palm mute.** The flesh at the saddle is a heavy, lossy termination. The
treble dies at once and the fundamental within a few hundred ms. Through
high gain the result is the percussive "chug": a burst of low-mid
distortion, mostly the fundamental and the first few harmonics, cut short.

### 1.2 The bridge humbucker

A magnetic pickup senses the string's **velocity** at its coil [JUN]:
the EMF is N·dΦ/dt. Each coil also weights mode n by sin(nπβ_coil). A
coil 32 mm from the saddle on a 648 mm string sits at β ≈ 0.05: its first
notch is near the 20th harmonic. The second coil, at 50 mm, has its own
comb, and the series sum fills in each coil's notches. This is why a
bridge humbucker sounds thick and midrangey rather than thin and glassy
like a bridge single-coil [ZOL]. The coil inductance (≈ 8 H for a "hot"
humbucker) with the cable capacitance makes a resonant low-pass. Its peak
is near 2–3 kHz, which is the "bite" of a humbucker into an amp [LEM].

### 1.3 The amp

A high-gain amp is a chain of triode gain stages with filters between them
[PY09], [YEH09].
- **Each stage** is a 12AX7 common-cathode amplifier. Its transfer curve is
  asymmetric: driven positive, the grid conducts and the output flattens
  hard; driven negative, the tube cuts off more gradually. So each stage
  makes even harmonics as well as odd. The stages invert, so the asymmetry
  alternates through the chain.
- **Coupling caps** between stages are high-passes. In "tight" designs
  they are small, so the low end never reaches the later, harder-clipping
  stages at full strength. This matters most for clarity on low notes.
- **Miller capacitance and grid stoppers** low-pass each stage at a few
  kHz to 15 kHz. They tame the "fizz", the harsh band from 5 to 10 kHz.
- **Grid blocking.** Grid current charges a coupling cap and shifts the
  next stage's bias for tens to hundreds of ms. This gives the dynamic
  "sag" of a pushed stage.
- **The tone stack** (bass/mid/treble, passive) has a built-in mid dip
  [YS06].
- **The power amp** is push-pull (symmetric, odd harmonics). Its negative
  feedback loop has presence and resonance controls, and its supply sags
  under load: a few dB of compression.

The metal trick is to put a Tube Screamer in front with its drive at zero
and its level up. It is an EQ more than a distortion: it cuts the lows and
boosts the mids into the first stage. The amp then saturates on mids, not
on bass, and the low strings stay articulate.

### 1.4 The cabinet and the microphone

A closed-back 4x12 with Celestion Vintage 30s is the reference for this
style [CEL]. The closed box gives a low-frequency bump near the system
resonance (~100 Hz). The cones break up in the upper mids, which gives
peaks around 2.5 kHz and 4.5–5 kHz with a dip between. Above about 5.5 kHz
everything falls steeply. That fall is what turns the square-ish amp
output into something you can listen to: a high-gain amp heard direct (DI)
is a harsh buzz. A close SM57 adds its own presence rise. As a filter the
cabinet is linear and time-invariant, which is why convolution with an
impulse response (IR) is the industry standard. DRIVE uses an IR-style
cascade of biquads: minimum phase, with the same magnitude landmarks.

### 1.5 Why power chords (the intermodulation argument)

Feed two tones f₁ and f₂ into a nonlinearity and out come the
intermodulation products m·f₁ ± n·f₂. A 2nd-order nonlinearity gives
f₂ − f₁ and f₁ + f₂; a 3rd-order one gives 2f₁ − f₂ and 2f₂ − f₁. High gain
has strong products of every order.

- **Power chord, root–fifth–octave** (2 : 3 : 4 in just intonation).
  Every product lands on a multiple of f₀/2: for A2 (110 Hz) the difference
  tone of the root and the fifth is 55 Hz, an octave below the root. The
  chord just gets heavier, and the "phantom" sub-octave is part of the
  power chord's sound [HER17], [LIL].
- **Equal temperament.** The fifth is 2 cents flat of 3:2, so its products
  beat only very slowly (fractions of a Hz at these pitches): inaudible.
- **Major third.** The ET third is 13.7 cents sharp of 5:4. Its difference
  tones sit about 1 % off the harmonic grid, so they beat audibly at a few
  Hz against the root's harmonics. The 3rd-order products (2f₁ − f₂ etc.)
  land on non-chord pitches. Low in the voicing, these products fall where
  the ear has the least resolution: "mud".
- **Studies.** Herbst [HER17], [HER19] measured guitar chords at several
  distortion levels. Roughness and perceived unpleasantness rise steeply
  with distortion for triads and extended chords; power chords stay
  acceptable at high gain.

So guitarists at high gain play:
1. power chords;
2. full chords voiced with root, fifth and octave at the bottom, and any
   third or extension only above the octave (the E-shape and A-shape barre
   chords);
3. full chords with less gain: the volume knob rolled back.

DRIVE does all three. The 5 row is the bare R-5-8 power chord. The other
rows are E-shape barre voicings (R 5 8 3 5, R 5 b7 3 5, R 5 3 5 9), and
they turn the guitar's volume knob back, from 0.8 for sus to 0.6 for
sevenths.

### 1.6 Double-tracking

A rhythm part in this style is recorded at least twice, by the same player
on separate takes, and the takes are panned hard left and right [MYN17].
They are never identical:
- the strokes land a few ms apart, either one ahead;
- the pick strength and position vary stroke to stroke;
- the two guitars are tuned a cent or two apart;
- often a different amp or mic is used on each side.

The ear hears one huge, wide guitar with a solid centre. Copying one take
to both sides gives a mono image; delaying a copy gives comb filtering and
a phasey image. Only two real performances give the wall. DRIVE renders
two takes of every string, each through its own amp, the second voiced a
little differently.

---

## 2. Sources

- [FR98] N. H. Fletcher, T. D. Rossing, *The Physics of Musical Instruments*, 2nd ed., Springer 1998: ch. 2–3 (strings, plucking, inharmonicity), ch. 9 (guitar).
- [JS83] D. A. Jaffe, J. O. Smith, "Extensions of the Karplus-Strong plucked-string algorithm", *Computer Music Journal* 7(2), 1983.
- [VV06] V. Välimäki, J. Pakarinen, C. Erkut, M. Karjalainen, "Discrete-time modelling of musical instruments", *Rep. Prog. Phys.* 69, 2006.
- [TV00] T. Tolonen, V. Välimäki, M. Karjalainen, "Modeling of tension modulation nonlinearity in plucked strings", *IEEE Trans. Speech Audio Proc.* 8(3), 2000.
- [JUN] N. G. Horton, T. R. Moore, "Modeling the magnetic pickup of an electric guitar", *Am. J. Phys.* 77(2), 2009 (the EMF ∝ velocity relation and the aperture).
- [ZOL] M. Zollner, *Physik der Elektrogitarre*, 2014 (pickup combs, humbucker sums, the RLC load).
- [LEM] H. Lemme, *The Secrets of Electric Guitar Pickups*, 2009 (inductance, resonance, pot loading).
- [PY09] J. Pakarinen, D. T. Yeh, "A review of digital techniques for modeling vacuum-tube guitar amplifiers", *Computer Music Journal* 33(2), 2009.
- [YEH09] D. T. Yeh, *Digital Implementation of Musical Distortion Circuits by Analysis and Simulation*, PhD thesis, Stanford (CCRMA), 2009 (the Tube Screamer, triode stages, oversampling).
- [YS06] D. T. Yeh, J. O. Smith, "Discretization of the '59 Fender Bassman tone stack", DAFx 2006.
- [CEL] Celestion, Vintage 30 data sheet (resonance, frequency range, response curve).
- [HER17] J.-P. Herbst, "Heaviness and the electric guitar: considering the interaction between distortion and harmonic structures", *Metal Music Studies* 4(1), 2017.
- [HER19] J.-P. Herbst, "Distortion and rock guitar harmony: the influence of distortion level and structural complexity on acoustic features and perceived pleasantness of guitar chords", *Music Perception* 36(4), 2019.
- [LIL] D. Lilja, *Theory and Harmony for the Contemporary Guitarist*, 2005 (power chords, sub-octave difference tones).
- [MYN17] M. Mynett, *Metal Music Manual: Producing, Engineering, Mixing and Mastering Contemporary Heavy Music*, Routledge 2017 (double/quad tracking, hard panning, gating, cab miking).
