# The steel-string acoustic

A dreadnought flat-top (the Martin D-18/D-28, Gibson J-45 family) with light
phosphor-bronze strings, simulated (`src/acoustic.h`) and played two ways:

- **Chords · ACOUSTIC** (the last sound, ← from PAD): strummed with a pick,
  in the chord shapes a guitarist's hand holds.
- **Arp · acoustic** (the last sound, ← from PLUCK): fingerpicked, the thumb
  on the bass strings and the fingers on the trebles.

It is not the nylon guitar retuned. Steel strings carry nearly twice the
tension, keep their treble for seconds, and are stiff enough that their
partials stretch. A pick lets go far faster than a fingertip, and a
dreadnought's body is bigger, with more boom. `docs/acoustic-research.md`
has the sources and the numbers.

## Playing it

### Chords: ACOUSTIC

- **The chord shapes.** Each column is played as a real six-string shape in
  standard tuning: open C x32010, G 320003, D xx0232, Am x02210, Em 022000,
  E7 020100, Cmaj7 x32000 and so on. Where no open shape exists it is an
  E-shape barre (F 133211) or an A-shape barre (Bm x24432). The bass, the
  string a downstroke starts on, is always the root. Muted strings are the
  low ones, as on a guitar.
- **↑ ↓: the register is a capo.**
  - 0: open chords and barres near the nut.
  - −1: the fuller six-string barres.
  - +1: a capo at the 2nd to 7th fret, with the open shapes over it. This is
    the bright, chiming sound of a capo'd strum, and the open strings ring in
    sympathy at the capo's pitches.
  - +2 and +3: a capo further up.
- **The right hand, the gate.** ACOUSTIC starts on 8THS. The pick moves down
  and up on the gate's grid: in sixteenths if the pattern has hits on them,
  else in eighths. Hits on the beat are downstrokes from the bass. Hits
  between beats are upstrokes from the high E, which catch the top three or
  four strings (all of them on an accent).
- **Accents and chucks.** Accents (the pattern's capitals) dig in harder and
  sweep faster. A shorter gate (a finger held lower on the rail, under 0.42)
  turns the backbeat's downstrokes (beats 2 and 4) into chucks: the hand
  deadens the strings as the pick strikes them, giving a thump and a scrape
  that is gone in 30 ms. Under 0.3, the hand also stops the strings as each
  hit ends (chopped strumming).
- **HOLD.** One slower strum per chord, left to ring.
- **Pressure.** A light touch strums nearer the neck, softer and rounder,
  with a slower sweep. Firm pressure moves the pick toward the bridge, harder
  and brighter, with a quicker sweep.
- **Twist.** The page filter, as on every sound.
- **Lifting.** The fretting hand lifts: the fretted strings stop in about
  90 ms and the open strings ring on.
- **Changing chord.** A guitarist moves to the new shape and strums it. The
  acoustic never glides from one chord to the next.

### Arp: acoustic

- **Thumb and fingers.** Notes under E3 are played by the thumb (round and
  fleshy). Notes above are played by the fingers (crisper, with a nail's edge).
- **One note per string.** Each note rings on its string until the string is
  needed again: a new note on that string stops the one there, as it would on
  a guitar.
- **Palm on the bass.** A short gate rests the palm on the bass strings
  (Travis picking).
- **Looseness.** Notes land a few milliseconds late, unevenly, and vary a
  little in strength.
- **Pattern.** PEDAL a register down is the alternating-thumb sound.

## The model

| Part | What it is | Set from |
|---|---|---|
| Strings | E2 A2 D3 G3 B3 E4: a light phosphor-bronze set (.012–.053) on a 645 mm scale. T60 at the fundamental 10.5 s (open low E) to 5.4 s (open high E), and about 2 s at 3 kHz. A fretted string has a lossier end (×0.74). A higher fret rings fewer seconds | EJ16 tensions; [FR98], [PLF14]; T60s **inf** within published bounds |
| Polarisations | Two waveguides per string: the vertical decays at 0.72 of the horizontal's T60, giving the two-stage decay. They are 0.3–0.6 cents apart and coupled at the bridge, so they beat | [W04], [FR98] |
| Stiffness | Three first-order allpasses per polarisation. Their coefficient is found by bisection so that the loop's reference partial lands on n·f0·√(1+Bn²), with B from the gauge (the core's diameter on wound strings) over the fretted length squared. Open B3: the 8th partial is +3 cents | [F64]; B **calc** |
| Loss | A one-pole loss filter per loop, fitted to the T60 at f0 and at 5 kHz, then tuned out of the delay with the allpasses' phase delay (third-order Lagrange fraction) | [VHKJ96] |
| Pick | The bridge force of a pluck: a rectangular pulse a β of a period wide (β = 9–16.5 cm from the saddle ÷ the vibrating length, nearer the bridge when pressed hard; the finger 10–13 cm), smoothed by two one-poles at the contact's cut-off. Pick 2.5–12 kHz × (0.5 + 0.65·vel^1.5); a nail-edged finger 3.2–6.4 kHz; the thumb's flesh 0.9–1.8 kHz. Level ∝ vel^1.6. The comb's notches fall at multiples of 1/β | Smith PASP; [FR98] §9.2 |
| Pick noise | A 0.6 ms band-passed tick (3.8–6 kHz) per stroke, and a 2 ms zip on the wound strings | **inf** |
| Re-strike | The pick first stops part of the old vibration (to 0.5) over one period, then the new pulse goes in | [W04] |
| Pitch glide | Tension modulation: up to +4 cents on a hard stroke, settling over 70 ms | [TVK00] |
| Chuck | The same stroke on deadened strings, the hand on all six within ~3 ms: the loop's loss jumps to a 30 ms T60, the string itself sounds at a fifth of its level (contact 1.5 kHz), the winding's scrape is eight times longer and louder, the sympathetic strings are stilled, and the hand's knock (a 1.2 kHz slap and an unpitched thump under 250 Hz, mostly straight to the mics, a little into the cavity) | **inf**; tuned by measurement: centroid 2.4–3.2 kHz, the scrape above the thump |
| Body | 15 modes: A0 101 Hz (the boom, Q 5.5), T(1,1) 198 Hz, the coupled pair's skirt at 128 Hz (so a C or D chord keeps its bass note), the back 238 Hz, dipoles 296 and 404 Hz panned wide, quieter 530–900 Hz (the dreadnought's mid scoop, also a −5 dB dip at 650 Hz on the direct path), a spruce presence 2–4 kHz and air at 5.6 kHz. Plus the direct radiation above 130–160 Hz, a +3 dB shelf from 3 kHz and a −7 dB, Q 0.5 dip at 650–680 Hz | [CV80], [Cal78], [FR98] §9.4–9.5 |
| Mics | A fret mic (left: more string, brighter) and a body mic (right: more box). Above 1 kHz each hears the strings through its own dense 35 ms velvet-noise response of the top, so the pair decorrelates as a real one does. Then a small room's early reflections | studio practice |
| Sympathy | Six open strings at the capo's pitches, fed from the bridge | [FR98] |
| Hand | `findShape`: a bounded search over every string's mute, open or fret within a four-fret reach, at each position and capo. A shape must have the root as its lowest note, every chord tone (a seventh may drop its fifth), four fingers or a barre and three, at least four strings and at most one muted inside. Its cost favours full, open, low shapes and penalises stretches, crossings, thirds low in the bass and unbarred knots. It rewards exact matches with the chord book (open shapes, E- and A-shape barres) | standard chord books |

### Keeping it in real time

Nothing allocates on the audio thread. A shape is worked out once per chord,
register and root (at most about 0.3 ms) and then comes from a 128-entry
cache. Each string sleeps when it has died away, and the body sleeps after
4 s of silence. Measured (`AcousticTests::staysInsideTheCpuBudget`, this
machine, -O3): one string 0.045 % of a core in real time; six strings
re-strummed every eighth through the body 0.67 %. A chord on the page is
six strings (two chords' worth while one rings out), so ACOUSTIC costs
about 0.5–1 % per sounding chord; an Arp note one string. Rendering the
65 s demo, the studio's callback load peaks at 6.5 % (all parts).

## How it was checked

`tests/acoustic_tests.cpp` checks:

- intonation within 1.5 cents across the neck;
- the stretched partials against the B formula, open and at the 12th fret;
- the 3 kHz shimmer lasting twice nylon's;
- pick brighter than finger brighter than thumb;
- the comb notch at 1/β;
- the body's A0 and T(1,1) peaks with the anti-resonance between them, and
  the mid scoop;
- chucks dying 25 dB faster than open strokes;
- re-strikes free of clicks, NaNs and denormals, and asleep at the end;
- the chord book: 15 open and barre shapes exact, and every chord kind in
  every register a playable shape;
- the capo;
- the page's level beside NYLON and CLEAN, brightness against pressure, the
  stereo image and the ring after a strum;
- the strum's sweep across the strings;
- the backbeat chucks;
- the Arp's level;
- both pages saving by name;
- the existing sounds' indices.

The renders `docs/parts/chords/acoustic.tf` and `docs/parts/arp/acoustic.tf`
were analysed (spectra, envelopes, onsets, L/R correlation) and judged by a
critique pass against recorded dreadnoughts.

## Critique

Three rounds of critique, measuring the renders against recorded
dreadnoughts, found and fixed:

- the demo's rail taps, which turned the gate off (a tap on the lit cell
  toggles HOLD) or back to 8THS (a held finger only sets the length);
- the damping per sample instead of per period, which left chucks
  ringing;
- a midrange 400–1000 Hz loudest (now a −7 dB scoop and a stronger air and
  top);
- a dark attack (centroid 570–820 Hz, now 1.1–1.3 kHz on the strum's
  attack);
- an image near mono (L/R correlation 0.96 above 800 Hz, now 0.6 at
  0.8–3 kHz and 0.4 above);
- a pulse-train treble (crest 4.2–5.0, now 2.9–3.3, against noise's 2.1);
- chucks that boomed at 100 Hz (now a scrape-first "chk");
- an 11 dB hole at 125 Hz (C3 under a C chord was −20 dB against G3, now
  −6 dB);
- a mechanical Arp (now notes 0–11 ms late and ±20 % in level, thumb
  darker and louder).

What the last round found right:

- the chord shapes (open, barre and capo) by their spectral peaks;
- tuning;
- the strum's 4–5 ms a string, downstrokes on the beat, upstrokes on the
  top three or four strings;
- the HOLD ring (lows T60 4.8–7 s, 2–5 kHz 2.9–3.9 s);
- stereo;
- levels.

## Open points

- **Soft against hard strumming is still modest.** From p = 0.6 to 0.85 it
  is about +2.3 dB and a 20 % brighter attack. A real guitar gives about
  4–6 dB and 30 % or more. Pressure is the only dynamic: the page's chords
  carry no per-stroke velocity.
- **Low end against midrange.** 100–250 Hz against 500–900 Hz measures
  about +2 dB on a soft strum and 0 dB on a hard one. A big dreadnought
  would be +5.
- **Thumb against fingers (Arp).** They differ by about 3 dB of treble, and
  the thumb is only about 1 dB louder. The thumb does not accent the beat:
  the Arp voice does not know where the beat is.
- **The room.** Five early reflections and no diffuse tail: the gap after a
  chuck is dry.
- **Strum direction and sweep.** The pick turns on the pattern's grid,
  always. There are no skipped "air" strokes and no strum speed that tracks
  the tempo.
- **Other tunings.** In a tuning off the twelve equal semitones there is no
  chord book: the voicing's notes are played over a root bass.
