# The Wurlitzer

The Chords page's **WURLI** and the Arp page's **wurli** are a Wurlitzer
200A electronic piano, simulated as it is built (`src/wurlitzer.h`). It is
the reedy, barking electric piano of soul, Ray Charles and Supertramp.

It has no strings and no tines. Each key throws a felt hammer at a flat
steel reed, tuned by a blob of solder on its tip. The tip swings in a slot
of a pickup plate charged to about 170 V, and the changing capacitance is
the signal. That pickup is why a Wurlitzer barks. Played softly, the reed
barely moves and the note is round and nearly a sine. Played hard, the tip
swings right through the plate, and the second harmonic and a ladder above
it come roaring in. A small preamp, a tremolo and two little oval speakers
in the case do the rest.

## Playing it

### On Chords (WURLI)

- **Pressure (and how fast the finger lands)** is the hammer's velocity:
  - **light**: a round, glassy, bell-like note;
  - **firm**: the reed's honk comes in;
  - **hard**: the bark. Hard playing also pushes the little amp.
- **Y within the row** is the tremolo's depth (the 200A's VIBRATO knob):
  - along the bottom of the row, none;
  - up the row, the 5.7 Hz throb deepens, to a choppy pulse at the top.

  The tremolo is mono and shared, so the whole chord throbs together, as
  on the instrument.
- **Twist** pushes the preamp harder and moves you from off the speakers
  (darker) to right in front of them (brighter).
- **Lifting** lets the dampers fall: about 70 ms.
- **Changing chord**: a held chord moving to another follows the
  keyboard. A note that moves to another key strikes the new reed while
  the old one's damper falls. A note that stays rings on.
- **The gate's rhythms** (Shift+← →) strike on every hit and damp between
  hits, as comping hands do.

### On Arp (wurli)

- **Velocity and accents** are the hammer's, the same bark.
- **Colour** (Tone Pad X) is the amp's push and the speakers' brightness.
- **The switch** (a press on the tone pad) turns the tremolo on (**TREM**,
  the default) or off (**NO TREM**). Every note's tremolo runs from the
  studio's clock, so all of them throb in step.
- **Cutoff** (Tone Pad Y) is the Arp's own filter, as on every Arp sound.

## The model

| Part | What it is | Set from |
|---|---|---|
| Reed | Three modes of a tip-loaded cantilever, at 1, about 7.1 and about 19.8 × f0 (participation 1, 0.62, 0.2). The ratios are voiced at random per key, and are higher than a uniform beam's 6.27 and 17.55 because the solder lowers the first mode most. Each mode is a two-pole resonator in double precision | Beam theory; **inf** for the tip-mass shift |
| Hammer | A raised-cosine force pulse, its contact time falling from 1.6 ms (soft) to 0.6 ms (hard). Each mode is excited by the pulse's spectrum at its frequency, so a hard blow wakes the upper modes (the metallic ping at the front of a note) and a soft one barely does | **inf**, scaled down from piano hammers |
| Swing | The tip's amplitude in slot half-widths: 0.02 + 1.36·v², smaller in the treble (short, stiff reeds). At ff the swing settles by 0.3·v² (about 3 dB) over 150 ms, as a hard-swung reed loses more to the air, so the bark falls away first | **inf**, tuned so ff's 2nd harmonic ≈ its fundamental |
| Pickup | C(u) = 1/(1 + u²), u = x − u0: the capacitance against the tip's place in the slot, with the rest offset u0 = 0.35 ± 0.05 voiced per key. Past the plate u is scaled by 0.65: out of the slot the fringe field spreads into open air and falls off more slowly. A symmetric bump gives a notched harmonic ladder (a hole at H4); this asymmetry gives the smoothly falling one a bark has. The output is the charge current, dC/dt, normalised so the fundamental's small-signal level is the same on every key. C is bounded, so loud notes compress as on the instrument | [SM]: +160–170 V polarising, a capacitive pickup |
| Decay | The fundamental's time constant: 0.5 s × (440/f)^0.82, held between 0.14 and 2.6 s (A4 about 3.5 s to −60 dB). The upper modes go in tens of milliseconds. The bark fades before the fundamental, since it is the swing's | **inf** from reference recordings |
| Hammer tock | The felt's jolt as the pickup hears it: a 2.5 ms burst of noise band-passed at 1.9 kHz, level 0.9·v² | **inf** |
| Damper | About 70 ms on the fundamental, 25 ms on the upper modes | **inf** |
| Voicing | Each key's reed has its own tuning error (±2.5 cents), rest offset and mode ratios, seeded by the key. The same key is always the same reed: struck again while it rings, the hammer adds to its motion | Reeds tuned by solder |
| Preamp | An asymmetric soft clip, tanh(d·x + 0.22) − tanh(0.22), d = 0.6 + 4·drive³, its drive from pressure and twist. Pushed hard, the top of the dynamics turns into even-order grit rather than more level | **inf** |
| Tremolo | An LED lit on one half of a 5.7 Hz swing, and an LDR that falls in 6 ms and recovers in 32 ms. Gain = 1 − 0.78·depth·LDR (full depth dips about 13 dB), rounded and lopsided, not a sine | [TREM] 5.7 Hz; [APPLE] mono |
| Speakers | High-pass at 80 Hz (Q 0.6) and 55 Hz; a plastic-lid body bump at 240 Hz; cone presence at 2.2 kHz; a steep roll-off at 3.6–7.5 kHz (Tone) and 7.6 kHz | **inf** for two small ovals |

On Chords, every note's reed renders onto one shared bus, which goes
through one preamp, one tremolo and one speaker set: the instrument is one
amp. On Arp, each voice carries its own set, with the tremolo's phase taken
from the studio's clock.

**Measured (tests/wurliclav_tests.cpp, A3):**
- 2nd harmonic against the fundamental: about −27 dB at pp and −3 dB at ff
  (A2 at ff: the 2nd above the fundamental);
- harmonic centroid: more than 1.6× higher at ff than at pp, rising at every
  velocity step;
- loudness: about 21 dB from v 0.2 to v 1.0 in the model, and about 18 dB on
  the page from a light to a full press;
- tremolo: the envelope's strongest modulation is at 5.7 Hz;
- pitch: within ±3.5 cents from A1 to A6 (the reeds' voicing is ±2.5 cents).

## Cost

About 0.03 % of one core for each sounding key (measured on this arm64 machine), plus one amp for the instrument. See the CPU
line in `tests/wurliclav_tests.cpp`, `cpuPerVoiceStaysInBudget`.

## Open points

Three critique rounds were run on the renders; these remained when they
closed:

- At ff, A2 still builds over its first ~35 ms instead of peaking at the
  strike: the bass bark and the speakers' high-pass interact. The
  high-pass's Q was lowered for it in the last pass, but that was not
  re-measured by the critique.
- Hard comping with four-note chords touches the studio's limiter, about
  1–3 dB hotter than the Rhodes (KEYS) at the same press, which touches it
  too.
- The bark on the page is a little shy of the real thing at a full press.
  The touch curve was raised in the last pass. In hard four-note chords the
  2nd harmonics now sit 3.5–5 dB under their fundamentals (they were 6–7)
  and the centroid rose from 330 to 391 Hz. A single reed at full velocity
  does reach H2 ≥ H1, and a real 200A dug into hard gets there on chords
  too. Pushing it further also pushes the page's level into the limiter; the
  next step would be a page-side curve that adds swing without adding level.

- The reed's mode ratios, decay times and the capacitance curve's shape
  are inferred, not measured: no published measurement was found.
- The preamp, the power amp and the speakers are generic circuits voiced by
  ear, not modelled component by component.
- The key action's own acoustic noise (the thump heard in the room) is not
  modelled. Only what the pickup hears is.
