# The Clavinet

The Chords page's **CLAV** and the Arp page's **clav** are a Hohner
Clavinet D6, simulated as it is built (`src/clavinet.h`). It is the funk
keyboard of "an electric guitar played from a keyboard".

Each key drives a hard rubber tangent up into a steel string and holds the
string against a metal anvil. The tangent is the string's hammer and its
end at once. The far end of every string is woven through yarn. While the
key is down the yarn end is silent. Let the key go and the tangent drops
away, the yarn stops the whole string within a few tens of milliseconds,
and the string snapping back off the tangent gives a short, low thwock. That
release sound is half of a staccato funk part. Two single-coil pickups lie
under the strings, and the D6's rocker switches choose between them.

## Playing it

### On Chords (CLAV)

- **Pressure (and how fast the finger lands)** is the tangent's velocity:
  - **light**: soft and round;
  - **hard**: a sharp, bright snap.
- **Leaning on a held chord** (past about 60 % pressure) pulls the strings
  tighter over the anvils and bends them sharp, up to 16 cents. It is the
  Clavinet's own vibrato: rock the pressure.
- **Y within the row** is the pickup selector, in four zones from the
  bottom of the row:
  1. **neck** alone: warm and round;
  2. **both** in phase: full;
  3. **bridge** alone: thin and brash;
  4. **out of phase**: hollow and quacky, the low harmonics cancelled.

  Moving between zones crossfades over about 25 ms, so it switches
  without a click.
- **Twist** is the tone rockers, from **Soft** (dark) through **Medium**
  (flat) to **Brilliant**.
- **Lifting** is the yarn: about 20 ms, with the release thump.
- **Play it staccato.** Short taps, or the gate's rhythms (Shift+← →).
  These strike on every hit and stop the strings between hits, each stop
  with its thump.

### On Arp (clav)

- **Velocity and accents** are the tangent's.
- **Colour** (Tone Pad X) walks the pickup selector: neck, both, bridge,
  out of phase.
- **The switch** (a press on the tone pad) is the D6's mute slider. It
  presses foam against the strings for a short, dark pizzicato (**MUTE**);
  the default is **OPEN**.
- **Short gates** give the funk staccato: every note's end has its thump.

## The model

| Part | What it is | Set from |
|---|---|---|
| String | A single-loop digital waveguide: a delay line, a one-pole loss filter, and a 4-point Lagrange fractional read for exact tuning and smooth bends. The loss filter's phase delay is subtracted from the length | — |
| Decay (held) | The loop's time constant: 0.62 s × √(440/f), held between 0.22 and 2 s (A4 about 4 s to −60 dB). The loss filter's pole falls up the keyboard (0.05 × (440/f)^0.3), so treble strings lose their highs at a sane rate | **inf** |
| Tangent | A pulse injected at the string's end, through two one-pole low-passes whose corner rises with velocity, from 0.6 kHz to 5 kHz. Its area scales with the period (and with √(f0/220 Hz), so the short treble strings don't fall away), so a given blow is about the same level on every key | Mechanism [WIKI]; numbers **inf** |
| Pickups | Each reads the string's velocity at its place, u(t + x) − u(t − x), from the wave u arriving at the bridge. Both are read against one time reference, so their relative timing is the string's own and mode h is heard as sin(π·h·p) at each, with the right sign between them. The bridge pickup sits 26 mm and the neck pickup 72 mm from the bridge, on speaking lengths from 0.55 m (F1) to 0.10 m (E6), clamped to 3.5–12 % and 10–26 % of the length. Each is gain-matched by a quarter-power of its fundamental loss, and the bridge is trimmed by 0.68. A coil senses a stretch of string, not a point: the neck is smoothed by a one-pole near 2.2 kHz, the in-phase pair near 3 kHz. Out of phase is neck − bridge (×0.45): its low harmonics cancel | Switching [TILL], [CEP]; distances **inf** |
| Release | The yarn: the loop's time constant drops to 10 ms and its low-pass closes. The snap off the tangent rings three partials at 0.66 × f0 (the whole string), level 0.45 + 0.6·v, with time constants of 32, 21 and 14 ms, and a knock of 320 Hz noise over 6 ms | Mechanism [WIKI]; numbers **inf** |
| Mute slider | The loop's time constant drops to 70 ms, and it darkens | [APPLE] |
| Bend | On Chords, pressure leaned on past the pressure the key was struck with (+0.06): up to +16 cents, gliding over 10 ms. A hard strike alone stays in tune | **inf** for the amount |
| Strings per note | Two, used alternately. A key struck while its last string still rings lets that one go with its own thump, never a cut | — |
| Rig | The coils' resonance (a 4.2 kHz low-pass, Q 1.2) and a 7 kHz low-pass. The tone rockers as one sweep: Soft is a low-pass from 1.1 kHz opening to flat at Medium, and Brilliant adds a high boost above 2.4 kHz. A 55 Hz high-pass, then a mild tanh preamp (drive 1 to 1.5), AC-coupled. The strings go in at a level the preamp only colours and come back up after it, so ghost notes stay 6–14 dB under accents | [CEP], [APPLE]; values **inf** |

On Chords, every string renders onto one shared bus through one rig. On
Arp, each voice has its own rig.

**Measured (tests/wurliclav_tests.cpp):**
- pitch: within ±2.5 cents from F1 to E6; a 16-cent lean lands within
  1.5 cents;
- velocity: brightness rises at every step;
- pickups: the bridge is clearly brighter than the neck, and out of phase
  loses its fundamental against in phase;
- release: the note is down more than 25 dB within 60 ms, with the thump
  at 0.66 × f0.

## Cost

About 0.1 % of one core for each sounding key (measured on this arm64 machine). See `cpuPerVoiceStaysInBudget`.

## Open points

Three critique rounds were run on the renders. At the last one the critic
judged it recognisable at once. These remained:

- The bridge pickup was trimmed by a further 1.5 dB in the last pass, so
  that neck and bridge sit level. The critique did not re-measure that.
- The release snap has a fixed pitch. A real one may glide down as the
  tangent leaves.

- String lengths, pickup distances and decay times are inferred: I found
  no published D6 measurement.
- There is no string dispersion (inharmonicity). Steel clavinet strings
  have a little; it is left out to save CPU.
- The tone rockers are one continuous sweep, not the D6's four separate
  switches with their combinations.
- The wah pedal, which a Clavinet is so often played through, is not part
  of the instrument. Use a page's effects.
