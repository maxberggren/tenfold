# Dembow and drill: two kits on the TR-808's circuits

Two kits on the Drums page, the last two in its row: **dembow** (kit 24)
for reggaeton, and **drill** (kit 25) for UK and New York drill. The model is
`src/urbankits.h`, the tests `tests/urbankits_tests.cpp`, and the numbers
behind both are in `docs/urban-kits-research.md`.

Neither genre is played on a drum kit. Both are programmed on a Roland
TR-808, or on sample packs taken from one, and dembow adds the sampled
Latin percussion its riddims were cut from. So "true to the instrument"
here means true to the 808's circuits, and to the timbales and the güira
themselves. Every pad models the circuit or the instrument; none is a
generic burst of noise.

## Playing them

Left/Right on the Drums page reaches them: from house, Left once is drill,
twice is dembow. Everything the page does works on them:
- tap to hit;
- hold to roll (the REPEAT strip, B/N);
- land fingers together for a groove (slide one up for busier);
- click or Space to keep it as a loop;
- click a pad and drag to shape it (sideways tunes, up lengthens, twist
  changes its tone).

### Dembow (95 BPM is its home)

| Row | Pads |
|---|---|
| far | crash · **campana** (mambo bell) · **cowbell** (808) · **horn** |
| | **timbal lo** · **timbal hi** · **rimshot** · **paila** |
| | **808** · **rim** · **scrape** (güira, long) · open hat |
| near | **kick** · **snare** · clap · **guira** (short) |

The bottom row landed together is the dembow itself:
- the kick on every beat;
- the snare's boom-ch-boom-chick on the a of one, the and of two, the a of
  three and the and of four;
- the clap doubling the "chick";
- the güira's short strokes after each beat.

Add the scrape pad for the güira's long down-scrape on the beat. That makes
merengue's long, short, short.

The timbales grooved together play the **repique**, the Fish Market
break's fill. It is quiet through the bar, then runs across the two drums
into the next one. Slid up to busy, it starts earlier and the rimshot rolls
into the one (the abanico).

The 808 plays root and fifth on the boom and the tresillo. Each note is
struck afresh.

### Drill (140 BPM, felt in half time)

| Row | Pads |
|---|---|
| far | crash · **reverse** (cymbal) · cowbell · **dive** |
| | **perc lo** · **perc mid** · **perc hi** (808 congas) · **clave** |
| | **808** · rim · **maracas** · open hat |
| near | **kick** · **snare** · clap · **hat** |

- **The 808 slides.** Hold it and slide sideways: the note glides through
  the scale while it rings. A note played while the last still rings is
  never struck again. In the groove each note is held into the next, so the
  riff slides down a fourth, up an octave and back down, the way drill
  programs its 808. Its tail is long while held and dies in a tenth of a
  second when let go.
- **The snare** lands on three, the half-time backbeat. Grooving, a second
  snare comes a triplet before the bar's end, off the sixteenths' grid (the
  drill skip). Busier, ghost snares land a sixteenth-triplet and a
  thirty-second off the grid.
- **The hats** are eighths broken by triplets, with gaps. Busier, a
  sixteenth-triplet burst ends the bar and a thirty-second stutter leads
  into the snare. Rolled (density 3, or the REPEAT strip held), they roll
  in triplets.
- **The kick** is sparse. The 808 does the kick's work.
- **The reverse cymbal** is struck a beat before the bar, so its swell
  peaks on the one. **The dive** is an 808 an octave up, falling onto the
  key's root.

### How it differs from the trap kit

Trap and drill both sit at about 140 in half time on an 808, so the test
`drillIsNotTrap` holds them apart. Drill's kick, snare, hat, 808, clap,
clave and dive each differ from trap's in brightness or length. Its grooves
differ too: triplet hats against trap's straight sixteenths and end-of-bar
burst, an off-grid snare skip, and an 808 that slides on nearly every note
where trap's holds. The 808s are different circuits:
- trap's is a sine falling an octave in 40 ms (the later sample-pack idea);
- drill's is the bridged-T: a 3 ms jump, a slow sigh, and a biased clipper
  that adds the 2nd and 3rd harmonics drill drives into it.

## The model

### The 808 bass drum (`Bd808`)

A bridged-T band-pass struck by the trigger's 1 ms pulse, after Werner,
Abel and Smith's analysis of the circuit (DAFx-14). It is a magic-circle
resonator, so it can be retuned every sample while it rings and the
amplitude carries on.
- **Attack jump.** While the pulse is high, the tuning jumps up (by 50–100
  %, depending on the voice), then lets go in about 3 ms. The first half
  cycle is short.
- **Sigh.** Leakage through the retrigger path drifts the pitch down 2–4 %
  as it rings.
- **Click.** The pulse also leaks to the output through the TONE low-pass
  (two poles, so its edges rise rather than step), less what a slower
  low-pass keeps. The TONE edit and the velocity move that filter.
- **Clipper.** A biased tanh: its two halves clip at different levels, for
  the 2nd harmonic, with the DC blocked after it. Drill drives it hard (3rd
  about −12 dB, 5th about −20 dB); dembow's is rounder.
- **Re-strike.** Struck again, the pulse first drains the old ring to a
  quarter over 4 ms, as the trigger discharges the network. The pulse's
  share is compensated for that drain, and the attack jump shrinks on a
  loud ring. The kick and each 808 conga are one circuit, struck again in
  place, never two voices layered.

The 808 pad (`Bass808`, run from `Sub808`) is the same circuit held:
- **drill:** sustain τ 1.5 s, release 0.1 s; on a slide it is not struck,
  and `Sub808`'s degree glide (τ 45 ms) retunes it sample by sample;
- **dembow:** sustain τ 0.42 s, struck on every note.

### The rest of the 808

- **Snare:** two bridged-Ts an octave apart (dembow 205/392 Hz, drill
  262/498 Hz), with a 6 ms bend on the strike. The TONE edit crossfades
  them. Snappy is noise rolled off at 9–10.5 kHz, high-passed, with its own
  envelope. Drill layers the rim's half-wave crack and clips the lot hard.
- **Rim:** 455 Hz and 1.67 kHz resonators through a half-wave clipping VCA.
- **Clap:** noise band-passed near 1 kHz. Three bursts 10 ms apart and a
  fourth 8 ms later, then a reverb envelope in a separate noise per ear.
- **Metal:** six PolyBLEP squares at 205.3, 304.4, 369.6, 522.7, 540 and
  800 Hz.
  - Hats: band-passes at 3.44 and 7.1 kHz, then a high-pass. The closed
    hat chokes the open one.
  - Cymbal: three bands, each with its own decay.
  - Cowbell: the 540 and 800 Hz squares alone, through a band-pass, with a
    two-stage envelope.
  - Reverse cymbal: the cymbal's envelope read backwards.
- **Clave** (2.5 kHz), **congas** (bend down onto the note), **maracas**
  (high-passed noise of 22 ms).

### Dembow's hand percussion

- **Timbales:** six membrane modes (1, 1.56, 2.12, 2.30, 2.65, 2.92) with
  the head's tension bend under the stick, on four steel-shell modes
  (2.9–6.9 kHz).
  - Open: the shell barely speaks.
  - Rimshot: louder, the shell ringing out, with a crack.
  - The far edge of the pad is nearer the rim: brighter.
  - A hand plays them, so each stroke varies by a few cents.
- **Paila:** the shell's modes alone, the stick's click.
- **Campana:** a thin steel box's six modes. Its mouth (the far edge) is
  clankier.
- **Güira:** a train of impulses, the comb's tines catching on the burrs.
  The train speeds up through the stroke. Each impulse rings four damped
  thin-metal modes (3.2–8.4 kHz), over the tines' high-passed scratch.
  - Short stroke: 28 ms.
  - Long down-scrape: 0.2 s, swelling then fading.
- **Horn:** three reed-pulse horns in a major triad, flat as the air
  first gets through, through a bell formant and a soft clip.

### Pitch

- **Kick:** on the key, by the page's `kickHz`, near 52 Hz (dembow) and
  50 Hz (drill).
- **808:** the scale degree nearest 52 / 49 Hz.
- **Timbales:** on the key's chord near 262 and 370 Hz.
- **Congas:** on the chord near 170, 250 and 370 Hz, each above the last.
- **Campana:** near 700 Hz.
- **Horn:** near 330 Hz.

The 808's cowbell, clave and snare keep the machine's own tuning; the
shaping edit tunes them.

### Cost

About **0.08 % of one core per voice** (`costsLikeTheOtherKits`: a dense
passage of both kits, every pad, about 25 voices ringing, 2 % in all). Every
voice is allocation-free, and no allocation, lock or I/O happens on the
audio thread.

## Renders

- `docs/parts/drums/dembow.tf`: the groove kept as a loop, the timbales'
  repique over it, the campana, a clap and the horn.
- `docs/parts/drums/drill.tf`: the groove with busy hats and the 808
  sliding, kept as a loop; then the 808 slid by hand, the dive, the
  reverse cymbal, a triplet hat roll and the congas.

```
tenfold render docs/parts/drums/dembow.tf dembow.wav --json
tenfold render docs/parts/drums/drill.tf drill.wav --json
```

## Open points

(Filled in after the critique rounds.)
