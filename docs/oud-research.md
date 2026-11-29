# The oud: the physics, in numbers for a model

Compiled 2026-11-28 for `src/oud.h` (Lead "Oud"). The oud is far less
measured than the guitar or the violin. Values are marked by where they come from:
- **pub**: stated in a source (listed at the bottom);
- **trad**: standard organological or performance knowledge, found in any
  oud method or organology reference;
- **inf**: my estimate, by analogy with the guitar and the lute, with
  nothing published on the oud itself.

## 0. Numbers for the model

| Quantity | Value | Tag | Notes |
|---|---|---|---|
| Strings | 11 in 5 double courses plus a single bass (some ouds have 6 double courses) | trad | Gut once; now nylon trebles and silver-wound basses on a multifilament core |
| Arabic tuning (low to high) | C2 F2 A2 D3 G3 C4 | trad | Turkish ouds sit about a tone higher. The model only uses the tuning to decide whether a note is on a wound course (below G3) |
| Scale (string length) | about 58–62 cm | trad | Shorter than a guitar's 65 cm, at lower tension |
| Neck | fretless, short (an octave plus a fourth before the body) | trad | So pitch is continuous: slides, vibrato and microtones are part of the idiom |
| Course detuning | a few cents between the two strings of a course | inf | Gives the slow beating and the two-stage decay heard on recordings |
| Risha | a plectrum 12–18 cm long, flexible; eagle-quill once, horn or plastic now | trad | Played alternately down and up. The tremolo (*rīsha* tremolo, the Turkish *tremolo*) runs at roughly 8–16 strokes a second |
| Stroke point | over or just bridge-side of the lower rosette, roughly 1/6–1/10 of the string from the bridge | inf (from photographs and methods) | Toward the bridge is nasal and bright; over the rosette is round and dark |
| Body | bowl back of 15–25 thin staves (about 1.5–2 mm), soundboard about 2 mm spruce or cedar with three rosettes, transverse bars | trad / pub (top ≈ 2 mm [UBC]) | A large air volume for a short scale |
| Lowest air mode (A0) | about 120–150 Hz | pub [UBC], inf | The UBC page gives about 150 Hz. Lute rosettes were measured near 123 Hz [MIT]. The model uses 124 Hz |
| First top mode (T1) | about 210–230 Hz | pub [UBC] | The UBC page gives about 220 Hz, as with a guitar's A0/T1 pair. It is in antiphase with A0 above it, so the two leave a dip between them [LeC] |
| Upper modes | dense, from 300 Hz to about 2 kHz, and lightly damped | inf | A thin top with few bars. These give the oud's woody, nasal middle |
| Radiation above 3 kHz | weak | inf | A light top behind rosettes. Recordings show little energy past 4–5 kHz once the attack has passed |
| Decay (T60, fundamental) | about 3 s at 100 Hz, about 1.5 s at 500 Hz | inf (from recordings) | Clearly shorter than a classical guitar's. The strings are at lower tension and the bowl and top are lightly built |
| Upper-partial decay | about 0.3 s around 2.5 kHz | inf | Gut-like nylon. The bright attack fades to a dark, round tail in a few hundred ms |

## 1. What an oud is

The oud is the short-necked, fretless lute of the Arab world, Turkey,
Iran (as the barbat) and North Africa. Its body is a deep bowl glued up
from thin staves. A thin, flat soundboard covers it, pierced by one to
three carved rosettes, and a bridge glued to the top takes the strings. It
is played with a long risha, an eagle quill once and a flexible strip of
horn or plastic now. Classical playing alternates down and up strokes.

Its music is maqam: modal melody built on intervals that include the
"neutral" second and third. These lie about a quarter tone between the
Western minor and major ones: the half-flat E and B of maqam Rast and
Bayati. A fretless neck plays them by finger position. Taqsim, the
improvised prelude, is where the instrument's character comes out:
- free rhythm;
- slides between notes on one stroke;
- vibrato on long notes;
- risha tremolo to sustain a note that would otherwise die;
- muted, percussive strokes damped by the heel of the right hand.

## 2. Excitation: the risha

The quill catches the string, pulls it sideways and slips off it. That
leaves the string displaced into a triangle with its corner at the stroke
point. It is released almost instantly: the quill is narrow and fairly
stiff where it touches. Two consequences follow:
- **Comb**: the partials whose node falls at the stroke point are missing,
  the comb |sin(nπβ)|. Nearer the bridge (smaller β) the comb's first
  notch moves up and more of the upper partials speak: nasal.
- **Corner width**: a narrow plectrum leaves a sharp corner and a bright
  spectrum; a soft one or a slow release rounds it. The up stroke is lighter
  and a little brighter (the quill's other face, the hand's return).

The quill also gives a short broadband tick as it leaves the string,
audible close up.

In tremolo, each stroke lands on a string that is still moving. The quill
stops the string for a moment where it catches it, then releases a new
triangle on top of what still rings. The result is a pulsing sustain, not a
string of separate notes.

## 3. The strings and the double course

A course is two strings tuned in unison and struck together. They are never
exactly in tune, and the quill reaches one a fraction of a millisecond
before the other. Coupled at the bridge, two near-unison strings beat. Their
combined decay has two stages: a fast drop and then a slower tail, as in
the piano's unisons. This shimmer is a large part of the oud's "chorused"
sound next to a guitar's single string.

Gut and nylon have a lot of internal friction. The upper partials die much
faster than the fundamental, so a struck note is bright for a moment and
then round and dark. The strings are at low tension and the bridge is on a
light top, so the bridge takes energy quickly: the oud's notes are short.
That is why tremolo and frequent re-striking are the idiom.

## 4. The body

The bowl and top behave as a guitar body does:
- a Helmholtz air mode through the rosettes (A0);
- the top's first breathing mode (T1) above it, coupled to A0 and in
  opposite phase, leaving a dip between them;
- then plate and bowl modes.

The bowl is very stiff for its weight (it is a shell), so it radiates
little itself. The top carries the sound. Because the air volume is large
for the scale, A0 sits low against the strings' range, around the second
course. That gives the oud its round, "hollow" low end.

## 5. Playing technique the model must allow

- **Slides**: a fretless finger slides on one stroke, often by a third or more.
- **Quarter-tone inflections**: the neutral third and second, and expressive
  shading of a note's pitch.
- **Vibrato**: on long notes, from the left hand.
- **Tremolo**: fast alternating risha strokes on a held note.
- **Muted strokes**: the right hand's heel on the strings (as on recordings
  by Munir Bashir and Naseer Shamma), percussive, short.

## Sources

- [UBC] *Course:Phys341 2020/Oud*, University of British Columbia student
  wiki: https://wiki.ubc.ca/Course:Phys341_2020/Oud (air mode about 150 Hz,
  wood mode about 220 Hz, top about 2 mm; a student resource).
- [MIT] MIT thesis on sound-hole geometry, including lute and oud rosettes:
  https://dspace.mit.edu/bitstream/handle/1721.1/61924/707340180-MIT.pdf
  (rosette resonances within about 30 % of a semitone; 123 Hz centre).
- [LeC] J.-L. Le Carrou et al., identification of the A0 and T1 modes:
  https://www.lam.jussieu.fr/Membres/LeCarrou/Articles/A2_LeCarrou_IdentificationA0T1modes.pdf
  (A0/T1 coupling, opposite-phase radiation).
- N. H. Fletcher and T. D. Rossing, *The Physics of Musical Instruments*
  (2nd ed., Springer 1998): plucked strings, pluck-position combs,
  guitar body modes (the guitar analogy used throughout).
