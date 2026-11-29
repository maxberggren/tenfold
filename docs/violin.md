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
| A second finger while one is held | **Legato**: a finger falls on the string (the pitch steps at once, with a small knock) and the bow goes on. A leap of more than 4.5 semitones is a **shift**: an S-shaped slide of about 100–140 ms that lands exactly, with the bow lighter and slower on the way. A bow near the end of its hair turns at the note change rather than in the next note. |
| Lift and put down again | **Détaché**: a new note on a sounding string is a new bow, its direction changed. The new pitch is placed in the change's moment of silence, with no slide. |
| Lean in | The vibrato is the finger rolling. It starts early (about 0.1 s in) and is deeper and quicker the harder you press: about ±15 cents at 5.9 Hz when easy, toward ±30 cents and 6.7 Hz when intense. |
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

- **Speed** is 0.06·7^height, 0.06–0.42 in the model's normalised units.
  It is exponential, so the level spreads evenly across the pad. The bow
  travels 0.04–0.38 m/s.
- **Force** is a share of Schelleng's maximum for the speed. The share
  window rises and narrows toward the G string, whose minimum force is
  higher. The force follows speed only as v^0.8, so a slow bow at full
  weight exceeds the maximum (crunch), and a fast bow at the lightest touch
  falls under the minimum (surface sound).
- **Contact point** β runs 0.065–0.15. It moves toward the bridge with
  weight. Slowness pulls it there too, but only in proportion to the
  weight, so a light, slowing bow drifts over the fingerboard and darkens,
  as a diminuendo does.
- **Attacks** (Guettler): the weight lands within about 10 ms. Speed
  blooms over 22–75 ms, quicker for a harder touch. The force is held under
  the Schelleng limit of the speed reached so far, so the string is
  captured in one slip a period. A hard touch adds a short force overshoot
  (15 ms), the bitten martelé. It is capped at 0.88 of the maximum, and
  from rest it waits for the bow's speed.
- **Bow turns**: the bow's travel is integrated over 62 cm of hair. At the
  frog or the tip, the speed passes through zero in about 12 ms. The force
  follows it down, and the weight eases a little. The tip weighs about 10 %
  less than the frog.
- **Shifts**: a leap on one bow is a raised-cosine slide in log frequency
  of 50 ms + 25 ms·√semitones. During it the bow loses up to 40 % of its
  speed and 35 % of its force.
- **Strings**: chosen from the note without its vibrato. A note being
  vibrated is a stopped note (the fourth finger), never an open string.
  Lifted, the string rings on the note's centre.
- **Corner rounding** (Cremer): the ideal friction sharpens the Helmholtz
  corner fully at any force. The balance between the losses that round it
  and the bow that sharpens it is set explicitly, as a lowpass on the
  bridge force that opens from about 2.6 kHz (light) to 13 kHz (heavy).
  This is what makes weight heard as brightness.
- **Level**: rises with speed and weight, and is lifted gently above A4.
  The range from pp to ff is about 22 dB.

### The body (`violin::Body`)

The bridge's rocking-mode **bridge hill** (a broad resonance near 2.65 kHz)
feeds **26 landmark modes** after measured violins:
- A0 at 275 Hz.
- CBR at 405 Hz.
- B1− and B1+ at 468 and 548 Hz.
- A peaky 0.6–2 kHz region, low in the nasal band.
- A cluster at 2–3.2 kHz.
- A cluster at 2–3.7 kHz, all of one sign so that they add rather than
  notch.
- A roll-off with broad modes to 10.3 kHz.

Above 1 kHz a real violin's modes crowd and overlap into a landscape that
is irregular and different for every instrument. So the landmarks are
joined by **32 statistical modes** between 1 and 7.5 kHz. Their place,
sign, side and Q (28–42) are random but fixed per body, and their gains
follow the bridge hill. Every mode radiates to its own side, increasingly
so above 1 kHz (directional tone colour). Because the modes are sharp, the
vibrato sweeps each partial across them and its level swings by 5–15 dB:
the shimmer that Fletcher and Sanders measured.

Only a faint in-phase direct path remains. A strong one cancels the
negative-sign modes at their own peaks, turning resonances into notches.

`scale` sizes the box. 1 is a violin, 0.84 a viola, 0.40 a cello (used by
pizzicato). `width` scales the modes' sides. Pizzicato uses 0.45 so that a
solo player's image holds still; a section's players spread across a side
path.

`violin::Sympathy` is four open strings, as short Karplus–Strong loops,
driven from the bridge force. The one being played is muted.

### Pizzicato (`violin::PizzString`, `violin::Pizz`)

A single-loop plucked string at the audio rate:
- **The pluck**: a raised-cosine pulse of 0.12–0.9 ms (the string leaving
  the finger),
  minus itself delayed by β·P (the plucking point's comb, β 0.30 → 0.11
  with colour).
- **The loss**: a one-pole loop loss from two decay times. The fundamental
  takes 0.2–2.6 s by register and instrument, doubled for an open string.
  The highs at 3 kHz take 0.05–0.3 s.
- **Dispersion**: an allpass.
- **Pitch bloom**: a tension-modulation pitch that starts 4–18 cents sharp
  on a hard pluck and settles over 70 ms.

`Pizz` is one player, or three for a section: 0, −4.5 and +5 cents (±2),
the second and third 2–6 and 4–12 ms late, panned 0, −0.38, +0.38. A
section is about 3 dB louder than a solo player.

On the Arp, each voice goes to the bus of its instrument. Three shared
bodies (violin, viola, cello) radiate them onto the Arp's sub bus.

### Cost

Measured by `ViolinTests::cpuBudgetPerVoice` on this machine (one core,
48 kHz):
- A solo violin voice costs **0.53 %**.
- Eight sounding section pizzicato notes (24 strings) and their body cost
  **0.94 %**. That is about 0.03 % a string; each sounding instrument's
  body costs about 0.3 %.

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

## Demos

- `docs/parts/lead/violin-aria.tf`: a lyrical line. Legato, a shift up an
  octave, swells by bow speed, and a diminuendo.
- `docs/parts/lead/violin-reel.tf`: a fiddle reel in détaché, then a held
  note rocked by the finger.
- `docs/parts/arp/pizzicato.tf`: solo, section, then the viola and cello
  registers.

## Critique and open points

Three critique rounds judged the renders numerically against the
literature.

The last round's verdict: a listener who knows the violin recognises it at
once, and it does not sound like a pitched-up cello. Its spectral centroid
is about 1.7–1.9 kHz against the cello's 0.4–0.6 kHz; the nasal band sits
about 13 dB under the brilliance band; vibrato shimmers 4–12 dB per
partial; and détaché turns, shifts and legato behave idiomatically.

Fixed along the way:
- scooped détaché leaps
- a slow shift that never landed
- crunching accents
- a brightening diminuendo
- bow turns in the middle of phrases
- the level
- a fundamental-heavy tone with a notch in the bridge hill
- a missing top octave
- dull pizzicato attacks
- a flamming section
- vibrato on open strings
- a nearly mono image

Still open:
1. **Top octave.** The long-term spectrum falls about 25–30 dB an octave
   above 6.4 kHz, against a real violin's 15 dB. The 8–12 kHz air is
   about 10 dB short.
2. **Body dips.** The statistical modes still leave a few dips of 10–20 dB
   between 3 and 4 kHz on particular notes (for example E5's H6). A real
   violin's bridge-hill region is more even.
3. **Attacks from rest.** An accent from rest takes 40–120 ms to settle
   into Helmholtz motion, depending on the note. Good players manage
   20–30 ms.
4. **Diminuendo range.** The diminuendo range is now about 17 dB of speed
   plus the weight. A near-niente taper wants a lighter bow than the pad's
   lowest pressure gives.
5. **Pad vibrato.** A vibrato rocked by the finger on the Lead's pad comes
   out asymmetric (about +15/−40 cents). That is the Lead's own
   finger-to-pitch mapping, which all its sounds share, not the violin's.
6. **E-string tuning.** Steady E-string pitch reads 2–8 cents flat at the
   top (A6: −6 c), within the tolerance a player shows but measurable.
7. **The G string's light edge.** The lowest pressures on the G string
   still fall into double slipping (surface sound) more readily than a
   real violin does. A torsional-wave model of the bow contact would
   stabilise it.
8. **Simplifications.** Not modelled: torsional waves, rosin's thermal
   friction, finite bow width, the wolf note and bow tilt. The pizzicato
   string-body coupling is reduced to a set decay.
