# The kora

The Arp page's **kora** is the West African 21-string harp-lute of the
Mandinka jali, simulated as it is built (`src/kora.h`, on the waveguide
primitives of `src/plucked.h`). Every note is one nylon string. All of them
stand on one bridge over one calabash, so the body, the skin and the
nyenyemo buzzer are shared, on their own bus of the Arp (`koraBody` in
`src/arp.cpp`). The measurements and sources behind it are in
[kora-research.md](kora-research.md).

## Playing it

- **Pick it:** → from felt and chladni, or with Shift+V pressed four times.
- **The pattern:** hold notes on the left and the Arp plays them. A
  sixteenth-note pattern over a held chord is a kumbengo, the thumbs'
  ostinato. Range and register move it into the bass strings (F2 up) or the
  treble runs.
- **The two rows:** neighbouring notes of the scale lie on alternate rows,
  under alternate hands, so a run ripples left, right, left across the
  field, as a kora does.
- **Colour (TONE across):** from the thumb's flesh, round, to the index
  finger with its nail, bright, with the nail's click. The lower strings are
  always a thumb's, rounder than the index's upper ones.
- **Accents (GROOVE):** a firmer pluck. A firm low note sets the
  **nyenyemo** buzzing; soft notes hardly touch it.
- **The switch** (a press on TONE, `/`, or the lit chip): **BUZZ** keeps the
  nyenyemo on the bridge, **CLEAR** takes it off, as many modern players do.
- **Gate:** a very short gate is a finger stopping the string; otherwise
  notes ring into each other.

## The model

- **String.** A fractional-delay waveguide loop with nylon's losses on a
  skin bridge. The fundamental's T60 is about 3.4 s at 110 Hz, falling with
  pitch; the upper partials' T60 is about 0.6 s at 3 kHz. A firm pluck
  starts a few cents sharp and settles (tension modulation).
- **Pluck.** A released triangle written into the loop over one period. The
  thumb plucks at β ≈ 0.30, the index at 0.22, both nearer the end the
  brighter the colour. The corner is rounded by the flesh: 900 Hz for the
  thumb and 2.3 kHz for the index, rising with colour and force.
- **Body.** Nine resonators:
  - the calabash's Helmholtz air mode at 82 Hz (calculated from a 40 L gourd
    and a 10 cm side hole);
  - the cowhide's modes from 178 Hz in a membrane's ratios, heavily damped;
  - a bridge and neck mode at about 1.15 kHz;
  - the strings' and the bridge's own radiation on top.

  It is all kept past the Arp's 95 Hz high-pass, so the calabash's low end
  reaches the mix.
- **Nyenyemo.** The bridge's swing is followed. When it falls away while
  swinging past a threshold (`kKoraBuzzThreshold`), the plate and rings
  lift and land: a tick about once a period, louder the further past the
  threshold, which rings three narrow metal resonances (3.3, 5.6 and
  8.1 kHz) for about 9 ms. The result is a pitch-locked jangle on the firm
  notes only.

## Cost

A kora string costs about 0.03 % of real time, and the shared body a little
more. `KoraTests::realtimeCpuBudget` measures 16 strings and the body.

## Renders

- `docs/parts/arp/kora.tf`: a kumbengo in sixteenths at 104 BPM, accents
  every three, buzzing; then CLEAR.

## Open points

Three critique rounds. Round 3 judged the row ripple, the brighter tone
and the buzz (now without fixed formant peaks) a convincing kumbengo.
Still open:
- **The buzz's accent.** It rattles through a dense ostinato more than it
  should. Within a note it is only about 2 dB above the level just before
  the onset, so it reads as a steady sizzle more than a rattle on the firm
  plucks. A per-string trigger, or an amount that rises with the square of
  the swing past the threshold, would sharpen it.
- **A comb gap.** On some notes the 6th harmonic still falls in the gap
  left by the pluck point (β jitter was widened to ±25 % after round 3).
- **No published measurements.** None were found of a kora's calabash, skin
  or nyenyemo. The modes, the buzz threshold and the ring frequencies are
  estimates (see the research notes).
- **Not modelled.** The other twenty strings' sympathetic ringing. The
  kora's own tunings (silaba, sauta, tomora, hardino): the Arp plays the
  studio's scale. The two-row assignment assumes a heptatonic scale from F.
