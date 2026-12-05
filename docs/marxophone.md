# The Marxophone

The Lead page's **Marxophone** (style *saloon, psychedelic*) is the 1912
fretless zither whose keys throw lead hammers on spring steel at pairs of
steel strings, where they bounce for as long as the key is held. It is
simulated as it is built (`src/marxophone.h`; played in `src/lead.cpp`,
`marxKey`). The measurements and sources behind it are in
[marxophone-research.md](marxophone-research.md).

## Playing it

- **Tap:** one stroke. A little longer is two.
- **Hold:** the tremolo. The bounces start some 80 ms apart and spread out to
  about 120 ms as they die, over a second or so.
- **Press deep:** the bounces crowd together and stop, like a dropped ball's.
  Lean in during a note to do it there.
- **How hard you land:** louder and brighter.
- **How high:** low on the pad is round, high is thin and wiry.
- **Slide:** plays each key the finger crosses.
- **A second finger:** another key, not a glide. Lift it and the key still
  held is played again.
- **Twist, or the bend wheel:** pulls the strings, as a thumb behind the
  bridge would. The real one has no vibrato, so neither does this.
- **A flat finger:** a palm on the strings, for a dry stroke.
- **Let go:** the hammer leaves; the strings ring on. None has a damper.

## The model

- **Hammer.** A 6 g mass on a 7.45 Hz spring, stepped every sample. The key
  throws it and sets where it would come to rest: a little above the strings,
  or past them when pressed deep. Nothing schedules a stroke: the tremolo is
  the collisions. Each key's strip is a few per cent its own.
- **Contact.** Lead on wire, a force of p^1.5, solved with what the force
  itself moves within the sample. The hammer meets both strings as they are
  moving, so no two bounces are the same.
- **Course.** Two strings 2–4 cents apart with slightly different stiffness,
  up to 64 modes each, from the real gauges and lengths. Modes that have died
  cost nothing until the next bounce. Tuned by ear: the third partial on its
  place, the faint fundamental 2–5 cents under.
- **Box.** Twelve modes and a direct sound off the bridge, fitted to
  recordings. The blows themselves ring the board, the strips and a little
  loose metal.
- **Touch.** Force and height tilt the top against the rest. This is a filter
  after the string, not physics: on the model, as probably on the real one, a
  harder blow alone is barely brighter.
- **Open strings.** The other strings of the zither, 31 of them, tuned to the
  studio's key and scale, ring with what is played.

## Render

`docs/parts/lead/marxophone-waltz.tf`: held keys, taps, one pressed deep, a
run slid along the keys, a harmony, and the strings left to ring.

## Open points

Three critique rounds measured the renders against real recordings. The third
withheld its sign-off for one bug, which kept damping the strings under a key
held deep. That is fixed and tested (`aKeyLeftDownRingsOn`), and so are its
smaller points, but no fourth round judged the result. Still open:

- **Not judged by ear.** Everything was matched by measurement.
- **Above the real range.** The instrument spans C4 to C6; the neck goes
  lower and, an octave up, higher. Those keys are extrapolated.
- **Touch and tone.** The brightness is a filter, not the hammer (see above).
- **Chords.** The left hand's strummed chord strings only ring in sympathy.
