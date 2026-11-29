# The koto

The Japanese 13-string zither is on two pages, simulated as it is built
(`src/koto.h`, on the waveguide primitives of `src/plucked.h`):
- **Arp "koto"**: every note is a string, into one shared paulownia box
  (`kotoBody` in `src/arp.cpp`).
- **Lead "Koto"** (style *Japanese, oshide*): every voice of the line is a
  player with its own string and box (`kotoPick` in `src/lead.cpp`).

The measurements and sources behind it are in
[koto-research.md](koto-research.md).

## Playing it on the Arp

- **Pick it:** → to the very end, past the kora.
- **Colour (TONE across):** where the tsume plucks, from toward the movable
  bridge (round) to right at the fixed bridge's end (the bright classic
  twang).
- **The switch** (a press on TONE, `/`, or the lit chip):
  - **OSHI** (the default): the left hand at work. An accented note is
    *ato-oshi*: plucked a semitone under the note and pressed up into it
    40–70 ms later. A long note (a gate over about 0.28 s) is rocked, *yuri*:
    the press swings at 4.6–5.8 Hz, so the pitch only rises.
  - **OPEN**: plain plucks, the left hand off the strings.
- Notes ring on; a very short gate stops them.

## Playing it on the Lead

- **Where you play:** the neck picks the note, at its pitch.
- **How hard you land:** the tsume's force. **Pressing harder after the
  pluck is ato-oshi.** The left hand pushes the string behind its bridge and
  the note bends up by as much as a whole tone, with a hand's lag. Ease off
  and it falls back (oshi-hanashi). The press counts from how you landed,
  past a small dead zone, so a steady finger stays in tune.
- **How high:** low on the pad plucks toward the movable bridge (round),
  high at the very end (bright).
- **Legato:** a koto has no hammer-on. A second finger a step or a whole
  tone above is the left hand pressing the string up into it, with no new
  pluck. Any other interval is a fresh pluck, on the new note at once.
- **Wiggle:** yuri, a vibrato that only rises, as a press does.
- **Twist and the bend wheel:** bend as on every lead.
- **Lifting:** the hand stills the string in about 0.22 s, where it was.

## The model

- **The sounding string.** A fractional-delay waveguide loop with silk's
  losses. The fundamental's T60 is about 5.5 s at 150 Hz, falling with
  pitch; the upper partials' T60 is about 0.9 s at 3 kHz, so the pick's
  brightness fades into a long round tail. The strings are at low tension,
  so a firm pluck starts up to a quarter of a semitone sharp and settles
  over about 110 ms.
- **The back string.** The part left of the movable bridge rings too: a
  second loop at an unrelated pitch (1.55 to 2.65 times the note, where the
  string's bridge stands), fed through the bridge and heard faintly as a
  metallic halo. A pressing hand damps it.
- **The tsume.** A released triangle very near the end (β from 0.16 toward
  the bridge to 0.035 at the end), its corner barely rounded by the hard
  pick (3.5–11 kHz), and the pick's own click, a 5.2 kHz band of noise
  falling in half a millisecond.
- **Oshide.** The press is a critically damped spring at about 7 Hz: a push
  takes some 70–150 ms to arrive, as a hand does.
- **The box.** Nine moderately damped plank and air modes from 108 Hz to
  2.25 kHz, and a large share of the bridge's direct radiation: a bright,
  lightly coloured sound without a guitar's boom.

## Cost

About 0.13 % of real time per voice (both loops and the box).
`KotoTests::realtimeCpuBudget` measures it.

## Renders

- `docs/parts/lead/koto-oshide.tf`: plucks by the bridge, ato-oshi up a
  whole tone and back, a legato step pressed rather than plucked, yuri.
- `docs/parts/arp/koto.tf`: an eighth-note figure, accents every four
  pressed up into the note, long notes rocked; then OPEN.

## Open points

Three critique rounds. Round 3 judged the tsume's bite, ato-oshi, the
one-sided yuri and the Arp's even levels as clearly a koto. Still open:
- **Stereo.** The Lead koto is nearly mono: the side channel is about
  21 dB under the mid. That is plausible for one string of a real koto,
  but the image could be wider.
- **Yuri depth.** The demo's yuri is about +0.2 semitone. A deeper rock of
  the finger gives more, up to the quarter or half semitone typical of
  yuri.
- **No published measurements.** No table of the koto's body modes, or of
  oshide's pitch curves, was found. Those values are estimates (see the
  research notes).
- **Not modelled.** Hirajōshi tuning: the Arp plays the studio's scale.
  Glissandi (sararin, hikiren) and pick scrapes (surizume).
