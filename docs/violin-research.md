# The violin, bowed and plucked: the physics, in numbers for a model

Compiled 2026-11-28 from the published literature. Bracketed tags such as
[S73] point to the source list at the bottom.

Each value is marked by where it comes from:
- **pub**: stated in the source.
- **fig**: read off a published figure, roughly ±10 %.
- **calc**: my arithmetic on published numbers.
- **inf**: my inference or estimate, with nothing published on it.

**Caveat.** The bowed string is among the best-studied systems in musical
acoustics, and the violin body is the best-measured instrument body there is
(Bissinger's VIOCADEAS project measured 17 violins, bad to excellent, in
full). Pizzicato is much less measured than bowing. No published measurement
gives the contact time of a finger's flesh on a pizzicato, or a section's
spread in time when it plucks together. Those values below are labelled
**inf**.

---

## 0. Numbers for the model (summary table)

| Quantity | Value | Range / notes | Tag | Source |
|---|---|---|---|---|
| Open strings | G3 196.0, D4 293.7, A4 440.0, E5 659.3 Hz | Tuned in fifths | pub | [FR98] |
| Vibrating length | 325–330 mm | Nut to bridge | pub | [FR98] |
| String tensions | E ≈ 70–80 N, A ≈ 50–57 N, D ≈ 40–45 N, G ≈ 40–48 N | Steel E; synthetic- or gut-core A, D; wound G | pub | [FR98], [W14] |
| Characteristic impedance | E ≈ 0.17 kg/s; G ≈ 0.3–0.4 kg/s | Z0 = √(Tμ) | calc | [FR98] |
| Inharmonicity | B ≈ 10⁻⁵ to 10⁻⁴ | Small: violin strings are thin and long for their pitch | pub (order) | [W14] |
| Helmholtz motion | One slip per period; slip lasts ≈ β of the period | β = bow-to-bridge distance / string length | pub | [S73], [C84] |
| Bridge-force spectrum | Sawtooth, harmonic n ∝ 1/n, with notches near n = 1/β, 2/β… | | pub | [C84], [W14] |
| Bow-bridge distance β | 0.04–0.2; ordinary playing ≈ 0.08–0.12 | Sul ponticello < 0.05; sul tasto > 0.15 | pub | [S73], [A89] |
| Bow speed | 0.05–1 m/s; typical 0.1–0.5 m/s | | pub | [A89] |
| Bow force | 0.1–2 N; typical 0.5–1 N | | pub | [A89] |
| Schelleng's window | F_max = 2Z0·v / ((μs − μd)·β); F_min ∝ v / β² | Above F_max: raucous (crunch, pitch flattening). Below F_min: double slipping, "surface sound", weak fundamental | pub | [S73] |
| Rosin friction | μs ≈ 0.8–1.0 static; μd ≈ 0.2–0.35 sliding | Hyperbolic in slip speed in Smith & Woodhouse's measurements; rosin also melts (thermal) | pub | [SW00] |
| Attacks (Guettler diagram) | Helmholtz motion forms within ≈ 50 ms if the acceleration-to-force ratio is in a window; players accept ≈ 50 ms of pre-Helmholtz noise | Outside it: a scratch (too much force) or a slipping, loose start (too little) | pub | [G02], [GA97] |
| Pitch flattening | Up to tens of cents at high force and low speed | The raucous edge of Schelleng's window | pub | [W14] |
| Players' coordination | A crescendo raises speed and force and moves the bow toward the bridge together | | pub | [A89] |
| Bow length | ≈ 65 cm of hair | A slow full bow ≈ 4–8 s; a fast one under 1 s | pub (length) / calc (times) | [FR98] |
| A0 (f-hole air) | 270–290 Hz | Helmholtz air mode; it radiates strongly | pub | [B08], [J02] |
| CBR | ≈ 400–430 Hz | Centre-bout rotation; a weak radiator | pub | [B08] |
| B1− / B1+ | ≈ 440–480 Hz / ≈ 530–570 Hz | The main "signature" corpus modes; the strongest radiators below 1 kHz | pub | [B08], [W14] |
| Mode damping | ≈ 1–2 % of critical | Q ≈ 25–50; above 1 kHz the modes overlap | pub (order) | [B08] |
| Bridge hill | A broad admittance hump ≈ 2–3 kHz | The bridge's in-plane rocking mode (≈ 3 kHz free) on the body's top. Its size and position are a large part of a violin's brilliance | pub | [J02], [DJ05] |
| "Nasal" region | ≈ 1–1.5 kHz | Too much radiation there is heard as nasal; good violins are lower there | pub (perceptual) | [J02] |
| Upper roll-off | Radiation falls above ≈ 4–5 kHz | Measured to 7–8 kHz | fig | [B08] |
| Directivity | Nearly omnidirectional below ≈ 600 Hz; above ≈ 1 kHz it changes strongly with frequency and direction | "Directional tone colour": each partial reaches a listener from a different place | pub | [W97] |
| G string's fundamental | Under A0, so it radiates weakly; low notes are carried by their overtones | | pub | [W14], [FR98] |
| Vibrato rate | 5–7.5 Hz; ≈ 5.5–6.5 typical | Faster when intense | pub | [S38], [MW00] |
| Vibrato extent | ±15–35 cents | Wider when intense | pub | [S38], [MW00] |
| Vibrato and the body | Frequency modulation becomes amplitude modulation of each partial through the sharp body modes; part of why vibrato makes a violin "live" | | pub | [FS67] |
| Vibrato onset | Players often start vibrato within ≈ 0.1–0.3 s of the note | | inf | |
| Shifts / portamento | 50–200 ms slides. "B-" (the starting finger slides) and "L-" (the arriving finger slides) portamento. The bow lightens during a shift | | pub (technique) / inf (times) | [F24] |
| Finger change in legato | The length steps in a few ms; a small knock as the fingertip hits the string | | inf | |
| Open strings | Ring longer and brighter than stopped notes (a hard nut against a soft fingertip). No vibrato is possible on them | | pub | [FR98] |
| Sympathetic strings | Notes in unison or octave with an open string, or a fifth above, make that string ring ("ringing tones") | | pub (practice) | [F24] |
| Pizzicato T60 | ≈ 0.3–1 s for stopped notes; open strings ≈ 1–2 s | Decay is set by losses into the body at its modes, and by the stopping finger | inf / fig | [W14] |
| Pizzicato pluck point | Over the end of the fingerboard, ≈ ¼–⅕ of the length from the bridge for open strings | A larger fraction of a stopped string | calc | [FR98] |
| Pizzicato sound | The body's "knock" at A0 and the B1 modes, a fast decay of the highs | "Woody" | inf (descriptive) | |
| Viola | Open C3 G3 D4 A4; body ≈ 15–20 % larger; A0 ≈ 220–240 Hz | | pub | [FR98] |
| Cello | Open C2 G2 D3 A3; A0 ≈ 100 Hz; B1 modes ≈ 150–220 Hz | | pub | [FR98] |

---

## 1. What a violin is, acoustically

Four strings run over a bridge standing on the top plate of a hollow,
arched box with two f-holes. The strings themselves radiate almost
nothing. The bowed or plucked string pushes on the bridge, the bridge rocks
on its feet, and the body radiates [FR98][W14]. So the sound is the string's
force at the bridge, filtered by the bridge and the body.

The body's response is not smooth. Below about 1 kHz it is a few
well-separated modes: the f-hole air mode A0 near 280 Hz and the corpus
modes B1− and B1+ near 470 and 550 Hz. Above 1 kHz the modes crowd and
overlap into an irregular landscape, with a broad "bridge hill" at 2–3 kHz
and a fall above 4–5 kHz [B08][J02][DJ05]. That landscape is the violin's
voice. A note's partials land on its peaks and valleys in a different way
for every note, and vibrato sweeps them across [FS67].

What makes a violin not a small cello:
- **Scale.** The body modes are about 2–3 times higher (cello A0 ≈ 100 Hz).
- **The G string is under A0.** A violin's lowest notes have a weak
  fundamental. A cello's C2 sits on its own A0 region and booms.
- **Brilliance.** The bridge hill at 2–3 kHz is a larger share of the sound.
  The cello's bridge hill is lower and weaker.
- **Steel E string.** Bright, long-ringing, with less internal damping.
- **Faster, narrower vibrato.** About 6 Hz and ±20–30 cents, against the
  cello's slower 5 Hz.
- **Agility.** Quicker attacks, quicker bow changes, détaché runs.

## 2. The bowed string

### 2.1 Helmholtz motion

When a string is bowed well, a single sharp corner circulates on it. While
the corner travels from the bow to the nut and back, the string sticks to
the hair and moves with the bow. When the corner passes the bow, the string
slips back, quickly, for a fraction β of the period, until the corner
returns [C84][W14]. The bridge force is then a sawtooth, harmonic n
falling as 1/n. Where the bow sits matters: the spectrum has notches near
harmonics n = 1/β, 2/β, …, so bowing near the bridge (small β) pushes the
first notch out of hearing and sounds brighter.

The friction is rosin's: a high static coefficient μs (the string sticks)
and a sliding coefficient that falls with slip speed toward μd. Smith and
Woodhouse measured the curve as roughly hyperbolic in the sliding speed
[SW00]. Rosin also softens with heat in the contact, which adds hysteresis.
The model keeps the hyperbolic curve and leaves out the thermal part.

### 2.2 Schelleng's window

For a given β and bow speed v, Helmholtz motion holds only between two
forces [S73]:
- **F_max ∝ v/β.** Above it, the bow drags the string past the corner. The
  slip comes late and irregular: a raucous crunch, and the pitch flattens.
- **F_min ∝ v/β².** Below it, the bow cannot hold the string through the
  stick phase. The string slips twice a period: the hollow "surface
  sound", with the fundamental weak.

Players live inside the window and steer by it. A loud note is a faster bow
with more force, nearer the bridge. A soft, airy flautando is a fast, light
bow over the fingerboard [A89]. The amplitude of Helmholtz motion goes as
v/β, so speed is loudness, while force mostly sets how sharp the corner is,
and so the brightness.

### 2.3 Attacks and bow changes

Guettler's diagram [G02] maps the bow's acceleration against its force at
the start of a note. Only a wedge of it gives clean Helmholtz motion within
a few periods. Too much force for the acceleration crunches ("choked"). Too
little slips loosely. Listeners and players accept about 50 ms of
pre-Helmholtz noise [GA97]. A martelé starts with weight on the string
before the bow moves, then releases. A soft entry builds speed gradually.

A bow change passes the speed through zero. The Helmholtz corner has to
form again in the other direction, which makes a short, characteristic
articulation. A good player hides it by easing the weight.

### 2.4 Losses, strings and the left hand

Each string loses energy at the bridge into the body, at the nut or
stopping finger, and inside itself. A stopping fingertip is a soft, lossy
termination. An open string ends at the hard nut and rings longer and
brighter [FR98]. The E string is plain steel, with little internal damping.
The G is a wound string, darker. Players choose strings: in first position
a note goes on the string whose open pitch is at or just under it, and a
phrase stays on its string when it can. Vibrato is the fingertip rolling,
which changes the stopped length. It is impossible on an open string.

### 2.5 Vibrato

Measured violin vibrato runs at about 5.5–7 Hz and spans about ±15–35 cents
[S38][MW00]. It is faster and wider at intense moments. Fletcher and Sanders
showed [FS67] that through the sharp, crowded body modes a vibrato's pitch
sweep becomes a sweep of each partial's level, each partial on its own
curve. That is a large part of the "living" quality of violin tone.

## 3. The body, in detail

From Bissinger's measurements [B08] and Jansson's and Woodhouse's reviews
[J02][W14]:
- **A0, 270–290 Hz.** The air in the box breathing through the f-holes. A
  strong radiator, and it shapes the D-string region.
- **CBR, ~405 Hz.** Barely radiates.
- **B1−, ~470 Hz and B1+, ~550 Hz.** Corpus bending and breathing. The
  strongest radiators under 1 kHz.
- **0.6–1 kHz.** Several modes, still separable.
- **1–1.5 kHz, the nasal region.** Lower in a good violin.
- **2–3 kHz, the bridge hill.** The bridge's rocking mode coupled to the
  top. It lifts the 2–3 kHz region broadly.
- **Above 4 kHz.** The radiation falls, with modes measured out to 7–8 kHz.

Weinreich showed [W97] that above about 1 kHz the radiation pattern changes
from mode to mode, so each partial reaches each ear from a different
direction. Two microphones, or two ears, hear decorrelated sound.

## 4. Pizzicato

A finger pulls the string aside and lets it go. The string's shape is a
triangle with its apex at the plucking point, so the spectrum has a comb
whose notches are at multiples of 1/β, as in bowing. The fleshy contact
smooths the corner, low-passing the excitation [FR98]. With no bow feeding
it, the string decays freely. A violin string couples strongly into a light
body, so the decay is short: a few tenths of a second for stopped notes,
longer for open strings (**inf** from [W14] and practice). The highs die
first, the stopping finger's pad eats them, and what remains is the body's
knock at A0 and the B1 modes: the "woody" pizzicato. A hard pluck stretches
the string, so it starts a few cents sharp and settles (tension modulation,
**inf** in size for violin).

A section's pizzicato has several players a few milliseconds apart and a
few cents apart in tuning. Its attacks smear slightly and its tone thickens
(**inf**).

The family: viola (C3 G3 D4 A4, body about 1.17× a violin's, A0 ≈ 230 Hz)
and cello (C2 G2 D3 A3, A0 ≈ 100 Hz) [FR98].

## 5. What the model takes from this, and what it leaves out

Taken:
- Helmholtz stick-slip with hyperbolic friction.
- Schelleng's window, playable at its edges.
- Speed as loudness and force as brightness, with the contact point
  following the two as a player's does.
- Guettler-style attacks and bow changes.
- Four strings with first-position choice; open strings ringing longer.
- A bridge hill and a mode set after measured violins, with directional
  stereo.
- Open strings in sympathy.
- Vibrato in the documented range, faster and wider with intensity.
- Shifts that lighten the bow.
- Pizzicato as a combed, flesh-smoothed pluck on a lossy string into the
  instrument's own body.

Left out:
- Torsional waves.
- Rosin's thermal friction.
- Finite bow width.
- The wolf note.
- Bow tilt (fewer hairs).
- Pizzicato's string-body mode coupling in detail. Bodies are linear and
  shared, the string's decay is set directly.

## Sources

- [A89] A. Askenfelt, "Measurement of the bowing parameters in violin playing. II: Bow-bridge distance, dynamic range, and limits of bow force", JASA 86 (1989) 503–516.
- [B08] G. Bissinger, "Structural acoustics of good and bad violins", JASA 124 (2008) 1764–1773 (VIOCADEAS).
- [C84] L. Cremer, *The Physics of the Violin*, MIT Press (1984).
- [DJ05] F. Durup, E. V. Jansson, "The quest of the violin bridge-hill", Acta Acustica 91 (2005) 206–213.
- [F24] C. Flesch, *The Art of Violin Playing* (1924; Fischer edn 2000): shifting, portamento, ringing tones.
- [FR98] N. H. Fletcher, T. D. Rossing, *The Physics of Musical Instruments*, 2nd edn, Springer (1998), ch. 10.
- [FS67] H. Fletcher, L. C. Sanders, "Quality of violin vibrato tones", JASA 41 (1967) 1534–1544.
- [G02] K. Guettler, "On the creation of the Helmholtz motion in bowed strings", Acta Acustica 88 (2002) 970–985.
- [GA97] K. Guettler, A. Askenfelt, "Acceptance limits for the duration of pre-Helmholtz transients in bowed string attacks", JASA 101 (1997) 2903–2913.
- [J02] E. V. Jansson, *Acoustics for Violin and Guitar Makers*, KTH (2002), ch. 6–8.
- [MW00] M. Mellody, G. H. Wakefield, "The time-frequency characteristics of violin vibrato", JASA 107 (2000) 598–611.
- [S38] C. E. Seashore, *Psychology of Music*, McGraw-Hill (1938): vibrato rates and extents.
- [S73] J. C. Schelleng, "The bowed string and the player", JASA 53 (1973) 26–41.
- [SW00] J. H. Smith, J. Woodhouse, "The tribology of rosin", J. Mech. Phys. Solids 48 (2000) 1633–1681.
- [W97] G. Weinreich, "Directional tone color", JASA 101 (1997) 2338–2346.
- [W14] J. Woodhouse, "The acoustics of the violin: a review", Rep. Prog. Phys. 77 (2014) 115901.
