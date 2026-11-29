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
| Pick | The bridge force of a pluck: a rectangular pulse a β of a period wide (β = 15 cm from the saddle ÷ the vibrating length, nearer the bridge when pressed hard), smoothed by two one-poles at the contact's cut-off. Pick 6–12 kHz, rising steeply with velocity; finger 3–6 kHz; thumb 1.4–2.5 kHz. The comb's notches fall at multiples of 1/β | Smith PASP; [FR98] §9.2 |
| Pick noise | A 0.6 ms band-passed tick (3.8–6 kHz) per stroke, and a 2 ms zip on the wound strings | **inf** |
| Re-strike | The pick first stops part of the old vibration (to 0.5) over one period, then the new pulse goes in | [W04] |
| Pitch glide | Tension modulation: up to +4 cents on a hard stroke, settling over 70 ms | [TVK00] |
| Chuck | The same stroke on deadened strings: the loop's loss jumps to a 30 ms T60, the contact is softened to 900 Hz, the zip lengthens, and the body takes a knock (180 Hz plus the 101 Hz air) | **inf** |
| Body | 14 modes: A0 101 Hz (the boom), T(1,1) 198 Hz, the back 238 Hz, dipoles 296 and 404 Hz panned wide, quieter 530–900 Hz (the dreadnought's mid scoop, also a −5 dB dip at 650 Hz on the direct path), a spruce presence 2–4 kHz and air at 5.6 kHz. Plus the direct radiation above 200 Hz | [CV80], [Cal78], [FR98] §9.4–9.5 |
| Mics | A fret mic (left: more string, brighter) and a body mic (right: more box). Above 1 kHz each hears the strings through its own dense 35 ms velvet-noise response of the top, so the pair decorrelates as a real one does. Then a small room's early reflections | studio practice |
| Sympathy | Six open strings at the capo's pitches, fed from the bridge | [FR98] |
| Hand | `findShape`: a bounded search over every string's mute, open or fret within a four-fret reach, at each position and capo. A shape must have the root as its lowest note, every chord tone (a seventh may drop its fifth), four fingers or a barre and three, at least four strings and at most one muted inside. Its cost favours full, open, low shapes and penalises stretches, crossings, thirds low in the bass and unbarred knots. It rewards exact matches with the chord book (open shapes, E- and A-shape barres) | standard chord books |

### Keeping it in real time

Nothing allocates on the audio thread. A shape is worked out once per chord,
register and root (at most about 0.3 ms) and then comes from a 128-entry
cache. Each string sleeps when it has died away, and the body sleeps after
4 s of silence. Measured cost (`AcousticTests::staysInsideTheCpuBudget`):
see the report in the commit. It is about one Nylon string's cost per
string.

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

## Open points

(Filled in after the critique rounds.)
