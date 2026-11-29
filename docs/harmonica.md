# The blues harp

The Lead page's **Blues harp** (blues) is a ten-hole diatonic harmonica,
Richter-tuned, simulated reed by reed (`src/harmonica.h`) and played as a
melody instrument (`src/lead.cpp`, the `Sound::Harmonica` block). It is
played **cross harp** (second position): the harp is in the key a fourth
above the page's, so the neck's root is 2 draw, and the drawn notes of holes
1–4 are the root's dominant seventh, where the blues lives.

Every voice of the line, melody and harmony, is a harp and a player of its
own. The survey behind the numbers is `docs/harmonica-research.md`;
citations in brackets refer to it, and **est.** marks a value I estimated
where nothing is published.

## Playing it

- **Where you play:** the neck picks the note, as with every lead, an
  octave up from the others (the harp's range): its root is 2 draw. The
  harp finds each note where a player would:
  - on a hole's blow or draw reed where it is native;
  - otherwise **bent**: holes 1–6 bend their draw notes (the blue notes: in
    A on a D harp, C is 3 draw bent a half step, B a whole step, G♯ 3 draw a
    step and a half), holes 7–10 their blow notes (8 blow, 10 blow);
  - otherwise **overblown**: holes 1, 4, 5, 6 overblow, 7, 9, 10 overdraw
    (in A minor, F is 4 overblow);
  - always nearer the hole the mouth is already on.

  A note only reachable bent is heard falling into its pitch from the
  reed's own, over a few tens of milliseconds (the blues dip). An overblow
  pops into its pitch and wavers.
- **The twist and the bend wheel** bend the note, as on every lead: a
  drawn note on holes 1–6 bends down as far as its hole allows, the tract
  tuned onto it (darker, fuller); past that, the mouth moves to the next
  hole that has it. A blown note on holes 1–6 hardly moves (a fifth of a
  semitone): a blow reed there has no partner above it to bend toward. On
  hole 5 a draw bends only a quarter tone.
- **How hard:** pressure is the breath, from a soft, round tone just over
  the reeds' threshold (it speaks late) to a hard, buzzing draw (it speaks
  at once). A bent note needs more breath than an open one.
- **How high:** the hands cupped round the harp. Low on the pad they are
  shut: a muffled, dark harp. High they are open: the full tone. Sliding up
  and down is the wah, and quickly, the hand tremolo.
- **A flatter finger:** the tongue lifted off the neighbouring holes
  (tongue blocking): on 2 draw, holes 1 and 3 drawn with it, the chord. A
  flat finger tapped in rhythm is the chug.
- **Holding:** a held note grows a **throat vibrato** after a third of a
  second: a pulse of breath at about 5.6 Hz, each cycle its own speed. It
  is mostly loudness and colour; on a bent note, whose pitch rides on the
  breath, it is pitch too.
- **Legato:** a second finger moves the mouth to the next hole with the
  breath going on, both holes sounding for a moment as the harp slides.
  Turning the breath round (a blow after a draw) passes through nothing.

## The model

Each voice holds two **slots** (the hole the mouth is on, and the one it is
leaving), each with the hole's two reeds.

| Part | What it is | Set from |
|---|---|---|
| Layout | Richter, C harp: blow C4 E4 G4 C5 E5 G5 C6 E6 G6 C7, draw D4 G4 B4 D5 F5 A5 B5 D6 F6 A6, transposed to the harp in use. | [J87], [BAB98] |
| Second position | `harpBaseFor`: hole 1 blow = the page's root − 7 semitones, an octave over the neck's root; within the real harps, standard G3–F♯4 and the low-tuned ones an octave under. | [G93] |
| Choice | `choose()`: native (cost 0, draw −0.05 so 2 draw wins over 3 blow), bend (1 + ¼ per semitone), overblow (2.2, 2 overblow and 8 overdraw +1), + 0.2 per hole from the mouth. | the playing literature |
| Bend range | A semitone short of the partner reed, + 0.2 continuous; a semitone apart, 0.45. | [J87], [BAB98] |
| Reed | Its swing a sine (Q in the hundreds); its swing amplitude grows from rest at λ = 2π f · 0.16 · (P − P_th) + 25 s⁻¹ to 1.5 √((P − P_th)/(1 − P_th)) slot depths. Threshold 0.1 of full breath, + 0.14 for a full bend, + 0.22 overblown (est.). | [RCM05], [MB07] |
| Aperture | `aperture(x)`: side clearance 0.035, the tip out of the slot upstream h·(1 + 2.5 h) (tip edge and the side gaps along the length standing out), past it downstream 0.2 of that (est.). The closing reed's tip rests 0.05 slot depths out and full breath pushes it 0.6 in, so a loud reed spends most of its cycle in the slot and its flow comes in narrow pulses; an opening reed is held out, 0.3 + 0.55 P, its phase 0.31 + 0.15 β cycles behind. Corners rounded over about a sample at twice the rate, jittered ± 25 % (a tip is never quite the same twice). | [T00], [RCM05] |
| Flow and sound | U = A √P per reed (P the breath, 0.2 + 0.8 press^0.9; the level also 0.35 + 0.85 press, and (f/440)^−0.8 across the compass); the reeds are computed at twice the rate (a 15-tap halfband back down). What radiates is dU/dt (a small monopole), plus the flow itself under 2.5 × the note (the comb, plates and hands as a small chamber, est.). | [T00] |
| Bend | Both reeds swing at the sounding pitch: the closing one at (1 − 0.45 β), the opening one at (0.07 + 0.35 β) of the swing, β the bend over the hole's deepest. The tract's resonance on the note (Q 3.2, normalised, 0.4 β), the highs drawn off (0.5 √β of a low-pass at (10 → 4, along √β) × the note), the level down by 0.65 β; its breath vibrato moves its pitch by 0.5 β of the breath's swing. The bend follows the tract at τ = 100 ms, from the reed's own pitch (from 12 % of the way on a sharp attack): a blue third falls in over a couple of hundred milliseconds. | [J87], [BAB98] |
| Overblow | The closing reed choked (6 %), the opening one at 0.4 of the swing, resting at 0.6 of that over its slot so it swings through it (thin, but its pulses still edgy); 0.35 of the level; a one-semitone pop from under (20 ms), a wander of about ten cents (a 60 ms random walk), the channel's leak 4 × an ordinary note's as air. | [BAB98] |
| Air | The leak through the opening reed's slot and the jet's turbulence: noise in a band at 3.4 kHz, scaled by the opening reed's aperture and the closing reed's swing. | [BAB98] |
| Throat vibrato | The breath pulsed at 5.6 Hz (± 6 % a cycle), growing from 0.5 s to 1.2 s to ± 40 % of the breath (about ± 3 dB); its pitch part 0.05 of that open, up to 0.95 bent. | [BAB98] |
| Hands | A four-pole low-pass at 350 · 2^(5.2 y) Hz (a resonant Q 1.3 opening to Butterworth), leaking 0.12 of the open sound (a cup is never sealed), bypassed over y = 0.8 → 1, and the cupped harp's level partly made up (×1.25 shut). | est. |
| Plates, room | A 3 kHz, +5 dB, Q 1 peak (the cover plates, est.), a 9.5 kHz ceiling, a soft clip, and a small room (three early reflections). | est. |

The note is found from the bank's note without its twist and bend (the
page's `fret`), and the pitch asked (with them) is what the reed is bent
to, inside the chosen hole's range.

## Measured on the model

(`tests/harmonica_tests.cpp`, a D harp.)

- Tuning: every semitone from D4 to D7, native, bent and overblown, within
  5 cents once settled.
- The breath: louder and brighter, pp to ff.
- A bent note (3 draw a half step) is darker than the open draw and falls
  in from above.
- The overblow: a lower harmonic-to-noise ratio and fewer upper harmonics
  than the draw.
- The hands: the centroid rises monotonically with them; shut, under 0.6
  of open.
- CPU: 0.41 % of one core per voice (`itCostsLittle`: a bent note with
  the tongue lifted, the dearest case), against the Lead's ~3 % callback
  load as a whole.

## Open points

- The reeds' swing is a sine whose amplitude follows the breath by a rule,
  not a mass-spring driven by the channel's pressure: the coupling of the
  two reeds through the vocal tract in a bend is the outcome Johnston
  measured (both swing at one pitch between theirs), not solved.
- No valved or chromatic harmonica, no other positions (third position for
  minor keys is the usual choice; the page's minor keys are played in
  second position, with their flat sixths overblown).
- No amplified (bullet-mic, Chicago) harp: this is the acoustic harp.
- Open after the third critique round (see below): the top holes (8 draw
  up) a little shrill and loud for a soft breath, their 2nd harmonic over
  the fundamental where a real harp's thin out to it; a faint fixed dip
  around the 9th harmonic on some notes; the forte's second flow pulse
  makes the 2nd harmonic a few dB stronger than the fundamental, which a
  real harp shows on some draws but not all.
- Detached notes are separate voices, each its own harp: the preference
  for the hole the mouth is on holds across legato, not across a gap.

## Critique

Three rounds of an outside critique of renders against the real harp
(the cap). Fixed after them: a hollow, dull spectrum (the reed now
deeper in its slot, narrow pulses); bent notes and the overblow louder
than open notes (now quieter, the overblow airy and wandering); blue notes
snapping into pitch (now falling in); a weak hand wah; a shallow throat
vibrato; high notes too loud.
