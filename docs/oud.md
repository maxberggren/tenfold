# The oud

The Lead page's **Oud** (style *maqam, taqsim*) is the Arabic short-necked,
fretless lute, simulated as it is built (`src/oud.h`, on the waveguide
primitives of `src/plucked.h`) and played as a melody instrument
(`src/lead.cpp`, `oudStroke`). Every voice of the line, melody and harmony,
is an oud of its own. The measurements and sources behind it are in
[oud-research.md](oud-research.md).

## Playing it

- **Where you play:** the neck picks the note. The oud sounds an octave
  under the neck, in its home register, from about D2 to D4.
- **How hard:** the finger's landing is the risha's force: harder is louder
  and brighter.
- **How high:** low on the pad strokes over the rosette (dark and round);
  high strokes near the bridge (nasal and bright).
- **Legato and slides:** the neck is fretless. A second finger, or a finger
  sliding along the neck, moves the note on the same stroke, with no new
  attack: a slide.
- **Twist:** bends the note a **quarter tone**, not a step of the scale.
  That is the maqam's neutral steps: twist a minor third up into the
  neutral third of Bayati or Rast. A twist held still rests on the quarter
  tone.
- **Wiggle:** a player's vibrato, each cycle its own speed and width.
- **Press hard on a held note:** **risha tremolo**. Alternating down and up
  strokes start on the ringing course, at about 8 strokes a second at a firm
  press up to 13 at full pressure. The down strokes are a little longer than
  the up ones. Ease off and it stops.
- **A flat finger:** the heel of the right hand resting on the strings. The
  stroke is a short, dark, muted *tuk* without the quill's tick.
- **Lifting:** the left hand stills the course in about 0.16 s, at the pitch
  it was on: a lifted finger never glides home.

## The model

- **Courses.** Each note is two strings, a few cents apart (wider on the
  plain trebles than on the wound basses). Each string is its own
  fractional-delay waveguide loop, read by cubic Hermite so slides are
  smooth. The loop's losses are fitted per note: the fundamental's T60 is
  about 3 s at 100 Hz, falling with pitch; the upper partials' T60 is about
  0.7–0.8 s at 2.5 kHz. The two strings beat slowly, and the course's decay
  has two stages.
- **Risha.** Each stroke writes a released triangle into the loop over one
  period, its corner at the stroke point (β from 0.22 over the rosette to
  0.075 at the bridge, up strokes a touch nearer) and rounded by the quill.
  Because it is added, not overwritten, a stroke on a ringing course is
  continuous. The quill also stops what rings for about a millisecond as it
  catches the string. The two strings of the course are caught 0.25–0.85 ms
  apart. The quill leaves a short high-passed release tick.
- **Bowl back.** Ten resonators:
  - the Helmholtz air mode at about 124 Hz;
  - the top's breathing mode at about 214 Hz, in opposite phase (the dip
    between them);
  - the top and bowl modes up to about 2.9 kHz, alternating in phase and
    spread across the field;
  - plus the top's direct radiation of each string a little to its own side,
    low-passed at 4.5 kHz.
- **Stereo.** Each harmony voice sits to its own side, the melody in the
  middle.

## Cost

About 0.11 % of real time per voice on this machine (two strings and the
body), with tremolo. `OudTests::realtimeCpuBudget` measures it.

## Renders

- `docs/parts/lead/oud-taqsim.tf`: strokes alternating down and up, a
  quarter-tone twist with vibrato, a slide up a third and back, risha
  tremolo, muted strokes, the low course ringing.

## Open points

See the end of the commit's report and the critique notes in the test log.
The ones known:
- The body's mode table is an estimate. No measured oud modal table was
  found, only an air mode near 150 Hz and a wood mode near 220 Hz. The
  model uses 124 and 214 Hz.
- There is no sympathetic ringing of the other open courses.
- No automatic maqam tuning: the neutral steps are played with the twist,
  on the studio's own scale.
