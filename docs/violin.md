# Violin and pizzicato strings

A solo violin on the **Lead** page (sound "Violin", for classical lines,
folk fiddle and film) and pizzicato strings on the **Arp** page (sound
"pizz", one violinist or a section desk). Both are physical models in
`src/violin.h`: a string set moving by its own physics, its force on a
bridge, the bridge on a violin body. No samples, no oscillators. The
measurements behind it are in [violin-research.md](violin-research.md).

## How to play it

### Lead: Violin

The neck spans A3 to A5 by default; ↑ ↓ move it by octaves. The pad's two
axes are two of the bow's three Schelleng parameters:

| Finger | The bow |
|---|---|
| **Pressure** | The bow's **weight** (force). Light is airy and dark, with the lightest touch on a fast bow floating into the hollow surface sound. Heavy is dense and bright, biting into the string. Full weight on a slow bow crunches, and its pitch sags, as a real one does past Schelleng's limit. |
| **Height** | The bow's **speed**. Low is slow and intimate. High is broad and loud. A fast bow runs out of hair in about a second and **turns by itself**. A slow one lasts several seconds. |
| Contact point | Follows the two as a player's does: a heavy, slow bow draws toward the bridge, a light, fast one toward the fingerboard. A flatter finger (more contact) moves it toward the fingerboard too. |
| A second finger while one is held | **Legato**: a finger falls on the string and the bow goes on. A leap is a **shift**: the pitch slides (quickly across a step, longer across a sixth or an octave), and the bow lightens on the way. |
| Lift and put down again | **Détaché**: a new note on a sounding string is a new bow, its direction changed. |
| Lean in | The vibrato is the finger rolling. It starts early (about 0.1 s in) and is deeper and quicker the harder you press: about ±12 cents at 5.5 Hz when easy, toward ±25 cents and 6.5 Hz when intense. |
| Wiggle the finger | Your own vibrato takes over from the automatic one. |
| Twist | Bends, as on every Lead sound. |
| Lift | The bow leaves the string and the string rings on, briefly when stopped, longer on an open string. |
| - + | Speed the bow a little (brighter and louder) or slow it. |

The notes go on the string a player in first position would use: G3–C♯4 on
the G string, D4–G♯4 on the D, A4–D♯5 on the A, E5 and up on the E. A
phrase stays on its string up to a fifth above its open pitch, so D4 after
C4 is a fourth finger on the G string. Open-string notes (G3, D4, A4, E5)
ring brighter and longer. The other open strings ring along in sympathy.

### Arp: pizz

Pick **pizz** (the last sound, after chladni). Hold notes as for any Arp
sound.

| Control | What it does |
|---|---|
| Colour (TONE across) | Soft flesh over the end of the fingerboard (dolce, round) to a firm pluck near the bridge (brighter, twangier). |
| Accents (GROOVE) | Pluck harder: louder and brighter, and the string starts a few cents sharp as it stretches, then settles. |
| The switch (`/`, or press the lit chip) | **SOLO**: one violinist. **SECTION**: a desk of three players, a few cents and milliseconds apart, spread across the stereo field. |
| Register (↑ ↓) | Notes from G3 up are a violin's. Below, a viola takes them (C3–F♯3), and below C3 a cello. Each instrument has its own body bus, so a low arpeggio sounds like a cello's pizzicato, not a slowed violin. |

A pizzicato note always rings out on its own. A stopped note dies within
about a second, an open string rings longer. The same note plucked again
damps the last pluck, as the finger does.

## The model

### The bowed string (`violin::BowedString`)

A two-segment velocity waveguide at twice the audio rate, split at the
bow's contact point β. It is decimated through the cello's 15-tap halfband
(`cello::Halfband15`) and read with its Hermite fractional delays
(`cello::Frac`). The two ends:
- **The bridge**: a one-pole loss whose DC gain sets the fundamental's decay
  and whose gain at 4 kHz sets the highs', in closed form, followed by a
  first-order allpass for stiffness dispersion.
- **The nut or the stopping finger**: a reflection with its own loss and a
  one-pole lowpass, the finger pad. It is near-lossless for an open string.

The phase delay of every filter in the loop is compensated, so the pitch
holds to within a few cents. Every parameter glides across the block, so a
string crossing or a lifted bow never steps.

The bow is Smith–Woodhouse hyperbolic friction with stick hysteresis
(μs 0.85, μd 0.30, v0 0.06). Rosin grain modulates the sliding friction
and feeds a band-limited hair noise.

Each string has its own decay times, dispersion, grain and level, from
`violin::stringSpec`:
- **G**: wound, darker, more dispersion.
- **D, A**: synthetic core.
- **E**: plain steel, bright and long-ringing.

### The player (`violin::SoloViolin`)

- **Speed** is 0.06–0.40 in the model's normalised units (about 0.1–0.8
  m/s).
- **Force** is a share of Schelleng's maximum for the speed. The share
  window rises and narrows toward the G string, whose minimum force is
  higher. The force follows speed only as v^0.8, so a slow bow at full
  weight exceeds the maximum (crunch), and a fast bow at the lightest touch
  falls under the minimum (surface sound).
- **Contact point** β runs 0.065–0.17, toward the bridge with weight and
  slowness.
- **Attacks** (Guettler): the weight lands within about 10 ms. Speed
  blooms over 22–75 ms, quicker for a harder touch. The force is held under
  the Schelleng limit of the speed reached so far, so the string is
  captured in one slip a period. A hard touch adds a short force overshoot,
  the bitten martelé.
- **Bow turns**: the bow's travel is integrated over 62 cm of hair. At the
  frog or the tip, the speed passes through zero in about 12 ms while the
  weight eases. The tip weighs about 10 % less than the frog.
- **Shifts**: a pitch moving faster than about 1.6 octaves a second lightens
  the bow by up to 30 %.
- **Corner rounding** (Cremer): the ideal friction sharpens the Helmholtz
  corner fully at any force. The balance between the losses that round it
  and the bow that sharpens it is set explicitly, as a lowpass on the
  bridge force that opens from about 2 kHz (light) to 10 kHz (heavy). This
  is what makes weight heard as brightness.
- **Level**: rises with speed and weight, and is lifted gently above A4.
  The range from pp to ff is about 20 dB.

### The body (`violin::Body`)

The bridge's rocking-mode **bridge hill** (a broad resonance near 2.65 kHz)
feeds **24 radiating modes** after measured violins:
- A0 at 275 Hz.
- CBR at 405 Hz.
- B1− and B1+ at 468 and 548 Hz.
- A peaky 0.6–2 kHz region, low in the nasal band.
- A cluster at 2–3.2 kHz.
- A roll-off with modes to 7.7 kHz.

A smooth radiation path under the modes stands in for their overlapping
skirts above about 600 Hz. Each mode radiates to its own side, increasingly
so above 1 kHz (directional tone colour). Because the modes are sharp, the
vibrato sweeps each partial across them and its level swings: the shimmer.

`scale` sizes the box. 1 is a violin, 0.84 a viola, 0.40 a cello (used by
pizzicato).

`violin::Sympathy` is four open strings, as short Karplus–Strong loops,
driven from the bridge force. The one being played is muted.

### Pizzicato (`violin::PizzString`, `violin::Pizz`)

A single-loop plucked string at the audio rate:
- **The pluck**: a raised-cosine pulse of 0.35–1.3 ms (the finger's flesh),
  minus itself delayed by β·P (the plucking point's comb, β 0.30 → 0.11
  with colour).
- **The loss**: a one-pole loop loss from two decay times. The fundamental
  takes 0.2–2.6 s by register and instrument, doubled for an open string.
  The highs at 3 kHz take 0.05–0.3 s.
- **Dispersion**: an allpass.
- **Pitch bloom**: a tension-modulation pitch that starts 4–18 cents sharp
  on a hard pluck and settles over 70 ms.

`Pizz` is one player, or three for a section: −4.5, 0 and +5 cents (±2),
the second and third 4–16 and 8–32 ms late, panned −0.38, 0, +0.38.

On the Arp, each voice goes to the bus of its instrument. Three shared
bodies (violin, viola, cello) radiate them onto the Arp's sub bus.

### Cost

Measured by `ViolinTests::cpuBudgetPerVoice` on this machine: see the test
output. In the development harness a solo violin voice cost about 0.35 % of
one core at 48 kHz. Pizzicato is a few hundredths of a percent per string,
plus one body per sounding instrument.

## Tests

`tests/violin_tests.cpp` (`bin/test ViolinTests`) checks:
- Saved indices.
- First-position string choice.
- Tuning and one slip a period on every string.
- Schelleng's window, and its crunch at the edge.
- Speed as loudness and weight as brightness.
- That the body is a violin's, not a cello's: G3's fundamental under its
  overtones, and more bridge hill than the cello.
- Vibrato shimmer through the body.
- Bow turns without clicks.
- Open strings ringing on.
- Legato and shifts through the Lead.
- Vibrato depth and rate leaning with pressure.
- Lead levels against the Cello and the Trumpet, and clean détaché runs.
- NaN and infinite inputs.
- Pizzicato tuning, decay (stopped against open), woodiness, colour,
  accent and section width.
- The Arp integration, the switch and save/load.
- CPU.

## Open points

See the end of this file after the critique rounds.
