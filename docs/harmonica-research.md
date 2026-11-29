# The diatonic harmonica: what is known

This is the survey the Lead's **Blues harp** (`src/harmonica.h`) is built
on. `docs/harmonica.md` says how the model uses it. Sources are listed at
the end; **sec.** marks one I know only through others citing it, **est.**
a number I estimated where nothing is published.

## 1. The instrument

A ten-hole diatonic ("blues harp", Richter-tuned) harmonica is a comb of
ten channels sandwiched between two brass reed plates. Each channel holds
**two reeds**:

- the **blow reed**, riveted on the *inside* of the upper plate, so blown
  air pushes it *into* its slot: a "blown-closed" (closing, inward
  striking) valve;
- the **draw reed**, riveted on the *outside* of the lower plate, so drawn
  air pulls it *into* its slot: also blown-closed for its own direction,
  but blown-*open* (outward striking) for the opposite one.

So in every note one reed works as a closing reed and its partner, in the
same channel, as an opening reed [J87, BAB98].

Richter layout of a C harp (holes 1–10, sounding pitch):

| hole | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 |
|---|---|---|---|---|---|---|---|---|---|---|
| blow | C4 | E4 | G4 | C5 | E5 | G5 | C6 | E6 | G6 | C7 |
| draw | D4 | G4 | B4 | D5 | F5 | A5 | B5 | D6 | F6 | A6 |

Standard keys run from G (a fourth below C, the lowest standard harp) to
F♯ (a tritone above). Hole 2 draw and hole 3 blow are the same note.

## 2. The free reed

A harmonica reed is a brass (or steel) cantilever about 0.9–1.0 mm wide at
the tip on the high reeds and up to 2.5 mm on the low ones, its slot only
a few hundredths of a millimetre wider than the tongue [BAB98, MB07]. Its
Q unloaded is high (≈ 100–300) and its vibration is very nearly
sinusoidal: what makes the sound rich is not the reed's motion but the
**aperture** it opens and shuts [T00, RCM05].

- **Aperture.** While the tip is inside the slot the passage is only the
  side clearance. Once the tip leaves the slot on the upstream side (a
  closing reed at rest sits slightly out of the slot, its "set"), the
  passage opens roughly in proportion to how far the tip has left. At a
  large swing the tip also passes out of the slot on the *downstream*
  side, opening a second time each cycle. The volume flow is therefore a
  train of pulses; their sharpness, and whether there are one or two per
  cycle, depend on the swing [RCM05, MB07].
- **Radiation.** The comb is far shorter than a wavelength; the harmonica
  radiates like a monopole whose strength is the volume flow, so the far
  pressure goes as dU/dt [T00]. Each flow pulse thus becomes a bright,
  buzzy transient; a harmonica's spectrum is full (odd *and* even
  harmonics), with energy far up (harmonics to 6–8 kHz on a forte low
  note), and it brightens as it gets louder [BAB98].
- **Threshold and speech.** A closing free reed starts only above a
  threshold pressure (a few hundred pascal on a harmonica, less on the low
  reeds) [RCM05, MB07]. Its swing grows exponentially from rest, faster
  the further over threshold, then saturates: a soft harmonica note
  "speaks" slowly (tens of milliseconds), a hard one at once. Above
  threshold the swing grows roughly with the square root of the excess
  pressure.
- **Pitch.** A blown-closed reed sounds slightly *below* its natural
  frequency; a blown-open reed sounds *above* it [J87, BAB98]. Playing
  pressure moves a closing reed's pitch only a few cents (it flattens a
  little when blown hard).
- **Mouth pressures.** 0.2–2 kPa for normal playing, up to ~3–4 kPa in
  bends and overblows (Bahnson et al. measured mouth pressures with a
  probe) [BAB98].

## 3. Bends: the two reeds and the vocal tract

Johnston showed that a bend is the two reeds of a channel acting
together, coupled through the player's vocal tract [J87]:

- In a channel where the draw reed is pitched above the blow reed (holes
  1–6), a **draw bend** lowers the draw note toward the blow reed's pitch.
  The player raises the tongue and narrows the tract so that a tract
  resonance sits just at the sounding pitch; that resonance's large
  acoustic pressure drives both reeds. The draw reed (closing) keeps
  sounding, *below* its natural frequency, while the blow reed (opening
  for draw air) begins to swing at the same frequency, *above* its own
  [J87, BAB98].
- The deepest reachable bend stops a little short of the blow reed's
  pitch: about a semitone short of the interval between the reeds
  (`interval − 1` semitones). So on a C harp:
  - hole 1: D → D♭ (1 semitone);
  - hole 2: G → G♭, F (2);
  - hole 3: B → B♭, A, A♭ (3);
  - hole 4: D → D♭ (1);
  - hole 5: F → only a quarter tone (blow E is a semitone below);
  - hole 6: A → A♭ (1).
- In holes 7–10 the blow reed is the higher one, so the **blow** notes
  bend: hole 8 E → E♭, hole 9 G → G♭, hole 10 C → B, B♭; hole 7 barely.
- **The sound of a bent note.** With the tract resonance on the note, the
  fundamental is reinforced and the upper harmonics weaken relative to it:
  a bent note is darker, rounder and "crying". The tone is less stable
  (its pitch rides on the breath and the tract, so the vibrato widens),
  and the deepest bends are quieter and take more air [BAB98, J87].
- **Bending is slow.** A tract reshaping takes tens of milliseconds: a
  bent note attacked directly is usually heard falling from the unbent
  pitch into the bend ("the blues dip"); released, it rises back.

## 4. Overblows and overdraws

Discovered on record by Howard Levy in the 1970s and explained by
Bahnson, Antaki & Beery [BAB98]: in holes 1–6, blowing with the tract set
for a bend chokes the blow reed (as a closing reed it stops) and lets the
**draw reed sound as an opening reed**, *above* its natural pitch, about
one semitone above the draw note:

- holes 1, 4: E♭ (1 and 4 overblow), 5: F♯, 6: B♭, 2: A♭ (hard), 3: C.
- In holes 7–10 the counterpart is the **overdraw**: the blow reed sounding
  open, a semitone above the blow note (7: C♯, 9: G♯, 10: C♯).

An opening reed swings mostly outside its slot, held open by the
pressure, so its flow is smoother: overblows are thinner, purer and
airier than ordinary notes, and they "pop" into their pitch with a small
jump; they are hard to hold steady, so their pitch wobbles more
[BAB98]. With bends and overblows a diatonic harp is fully chromatic over
its three octaves.

## 5. Positions and the blues

Blues is mostly played in **second position** ("cross harp"): the harp in
the key a fourth above the song (a C harp for G blues). The tonic is then
2 draw (= 3 blow), and the drawn notes of holes 1–4 make the tonic's
dominant-seventh chord, which is why the draw side carries the blues: the
bendable notes sit on the blue notes (♭3 = 3 draw half-step bend, ♭7 = 2
draw whole-step bend, ♭5 = 4 draw bend) [G93 sec.]. Third position
(Dorian) uses the harp a whole tone below the song.

## 6. Techniques of the genre

- **Hand cup ("wah").** The hands around the harp form a closable cavity:
  cupped shut, they cut the highs and add a low, muffled resonance; opened,
  the full bright tone. Opening and closing gives the vocal "wah-wah"; a
  rapid flutter is the hand tremolo.
- **Throat vibrato.** Blues players pulse the breath with the glottis or
  diaphragm at 4–7 Hz. It is mostly a pulse of *loudness and colour*, with
  only a small pitch component on unbent notes and a larger one on bent
  notes (whose pitch depends on the breath) [BAB98].
- **Tongue blocking.** The mouth covers three or four holes and the tongue
  blocks all but one; lifting the tongue sounds the neighbouring holes too:
  the chordal slap and the "chug" of country and Chicago blues.
- **Articulation.** Notes start with a breath or a light "ta"/"ka"
  articulation; changing breath direction re-sounds a reed with no
  tonguing; a legato run slides the harp across the holes, and for a
  moment two neighbouring channels sound together.

## 7. What the model takes from this

| fact | where in the model |
|---|---|
| Richter layout, bend and overblow ranges | `harp::Layout`, `harp::choose()` |
| reed swing ≈ sinusoid; sound from aperture A(x) | `harp::Reed::aperture()` |
| far pressure ∝ dU/dt | `HarpVoice::render()` (difference of the flow) |
| one pulse at small swing, two at large | aperture with slot depth 1 and set 0.3 |
| threshold, exponential speech, √ growth | `Reed::swing` dynamics |
| closing reed flat / opening reed sharp | the reeds' natural pitches set from the sounding pitch |
| bend: both reeds at the sounding pitch, tract resonance, darker | `bendDepth`, tract SVF |
| bend falls into pitch | the bend's own tract time constant |
| overblow: opening reed, smoother, airier, wobbly | `Action::Overblow` |
| 2nd position | harp key = song key + 5 semitones |
| hand cup | the finger's height on a cavity low-pass |
| tongue-block chords | a flatter finger opens the neighbouring holes |

## Sources

- [J87] R. B. Johnston, "Pitch control in harmonica playing", *Acoustics
  Australia* 15(3), 69–75 (1987).
- [BAB98] H. T. Bahnson, J. F. Antaki, Q. C. Beery, "Acoustical and
  physical dynamics of the diatonic harmonica", *J. Acoust. Soc. Am.*
  103(4), 2134–2144 (1998).
- [MB07] L. Millot, C. Baumann, "A proposal for a minimal model of free
  reeds", *Acta Acustica united with Acustica* 93, 122–144 (2007).
- [RCM05] D. Ricot, R. Caussé, N. Misdariis, "Aerodynamic excitation and
  sound production of blown-closed free reeds without acoustic coupling:
  the example of the accordion reed", *J. Acoust. Soc. Am.* 117(4),
  2279–2290 (2005).
- [T00] A. Z. Tarnopolsky, N. H. Fletcher, J. C. S. Lai, "Oscillating reed
  valves – an experimental study", *J. Acoust. Soc. Am.* 108(1), 400–406
  (2000).
- [FR98] N. H. Fletcher, T. D. Rossing, *The Physics of Musical
  Instruments*, 2nd ed., Springer (1998), ch. 13 (free reeds).
- [G93] D. Glover, *Blues Harmonica For Dummies*; S. Gindick, *Country &
  Blues Harmonica for the Musically Hopeless* (positions and bends) **sec.**
