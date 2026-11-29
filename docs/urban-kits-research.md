# Dembow and drill kits: the machines, the circuits and the grooves, in numbers for a model

Compiled 2026-11-28. Bracketed tags such as [W14] point to the source list
at the bottom.

Each value is marked by where it comes from:
- **pub**: stated in the source.
- **meas**: measured on the classic machine by its restorers and cloners, as
  quoted in the DIY literature; a ±10 % spread between units is normal.
- **calc**: my arithmetic on published numbers.
- **inf**: my inference or estimate, with nothing published on it.

**What "true to the instrument" means here.** Both kits are electronic. A
reggaeton or drill record is not played on a drum kit. It is programmed,
and its sounds come from a short list of machines and the sample packs
taken from them:
- the Roland TR-808 (bass drum, snare, rim, clap, hats, cowbell, clave,
  maracas, toms and congas);
- for dembow, sampled Latin percussion as well: timbales, the Dominican
  güira, and the "Fish Market" timbale break.

So the model for each pad is the **circuit** of the machine it comes from,
or for the Latin percussion, the instrument's own physics. Each is then
processed the way the genre processes it: saturation and a glided 808 for
drill, a dry, punchy mix for dembow.

---

## 0. Numbers for the model (summary table)

| Quantity | Value | Range / notes | Tag | Source |
|---|---|---|---|---|
| 808 bass drum core | A **bridged-T network**: an active band-pass filter that rings when a 1 ms trigger pulse hits it, and is otherwise silent | Not an oscillator; the decay knob sets how close to self-oscillation the feedback runs | pub | [W14] |
| 808 BD pitch | About **49–56 Hz** at the tune knob's middle; the knob's range is roughly 45–70 Hz | | meas | [W14], [SOS] |
| 808 BD decay | About 50 ms to **> 1 s** (the "long decay" mod, and the hip-hop 808 boom, sits near the end of the range) | Exponential, from the resonator's own Q | pub/meas | [W14] |
| 808 BD attack jump | During the trigger pulse an envelope shifts the filter's centre **upward**, so the first cycles are higher. It is gone after **a few ms** | Separate from the sigh | pub | [W14] |
| 808 BD "pitch sigh" | Leakage through the retriggering pulse path lowers the pitch slowly over the tail: a downward drift of **a few percent** over the decay | | pub (mechanism) / inf (amount) | [W14] |
| 808 BD click | The trigger pulse leaks to the output through the tone low-pass filter: a short click whose brightness is the TONE knob | | pub | [W14] |
| 808 snare | **Two bridged-T resonators**, about **an octave apart** (unit measurements put them near 180–240 Hz and 330–480 Hz), plus "snappy": white noise through a high-pass with its own, shorter envelope | The tone knob crossfades the two; snappy sets the noise level | meas | [SOS], [808SM] |
| 808 rimshot | Two bridged-T resonators near **455 Hz and 1.67 kHz** through a VCA that half-wave clips them; about **10 ms** long | The clipping is what makes it a "tock", not two sines | meas | [808SM] |
| 808 clave | One bridged-T near **2.5 kHz**, about **25 ms** to die away | | meas | [808SM] |
| 808 toms and congas | A bridged-T each with a short **downward** pitch bend; the toms have pink noise mixed in. Low/mid/high tom about **80–100 / 120–160 / 165–220 Hz**; congas about **165 / 250 / 370 Hz** | | meas | [808SM], [BT] |
| 808 metal | **Six square-wave oscillators** (Schmitt triggers) at about **205.3, 304.4, 369.6, 522.7, 540, 800 Hz**, mixed | Inharmonic ratios; all hats and the cymbal share them | meas | [W14b], [808SM] |
| 808 hats | The six squares through two band-passes (about **3.4 kHz** and **7.1 kHz**), then a high-pass, then a VCA. Closed about **40–60 ms**; open about **200–500 ms**, its decay knob. Closed chokes open | | meas | [808SM] |
| 808 cowbell | Only the **540 and 800 Hz** squares, through a band-pass, then a two-stage envelope: a fast drop in the first ~15 ms, then a slower tail of ~0.2–0.3 s | Werner's "More cowbell" models it as such | pub | [W14b] |
| 808 cymbal | The six squares split into three bands, each with its own envelope; the low band dies first | | meas | [808SM] |
| 808 clap | White noise through a band-pass near **1 kHz**. A sawtooth envelope generator fires **three quick bursts about 10 ms apart**, then a "reverb" envelope of about **100–200 ms** | | meas | [808SM], [SOS] |
| 808 maracas | White noise, high-passed (around **5 kHz**), about **15–30 ms** long | | meas | [808SM] |
| Timbales | Two single-headed drums in **steel or brass shells**, about 13–15 in. The skins are thin and tuned high, around **200–500 Hz**. Played with thin sticks: open strokes, rim shots, and **cáscara** (on the shell). The shell **rings like a bell**, metallic, up in the kHz | Ideal-membrane ratios 1 : 1.59 : 2.14 : 2.30 : 2.65 : 2.92. A thin, loose head's air loading flattens them a little | pub | [FR98], [LAT] |
| Güira | A **sheet-metal cylinder**, punched with raised burrs, **scraped with a metal comb** (the *guayo*) of stiff wire tines. Strokes: a long scrape on the beat, then short scrapes and taps | Sound: dense high clicks (each tine over each burr) exciting the shell's metal modes. The energy is mostly **3–12 kHz** | pub (construction) / inf (spectrum) | [GU] |
| Dembow pattern | Kick **four on the floor**. Snare on the **"a" of 1, the "&" of 2, the "a" of 3, the "&" of 4** (sixteenths 4, 7, 12, 15 counting from 1). This is "boom-ch-boom-chick", a tresillo over the quarter notes | From Shabba Ranks' "Dem Bow" (1990); Steely & Clevie's "Fish Market" riddim gave reggaeton its timbale breaks | pub | [MAR09], [WIKI-D] |
| Reggaeton tempo | **88–100 BPM** (classic); up to about 105 in some newer records | | pub | [MAR09] |
| Drill tempo | **138–145 BPM**, mostly **140**, felt as a half-time 70 | | pub | [BTR], [AM] |
| Drill snare | Half-time: the main snare on **beat 3**. The second bar's often moves (to beat 4, or a sixteenth or a triplet early), and extra quiet snares land off the grid. The result is the "lurching" two-bar feel | | pub | [BTR], [AM] |
| Drill hats | Grime-derived. Eighths and sixteenths **broken by triplet groups**, with gaps (removed hits), **rolls** of 1/16T and 1/32, and stutters before the snare | | pub | [AM], [BTR] |
| Drill 808 | **Glides (portamento) are the defining trait.** The note slides into the next while it still rings, often a **minor third, fourth, or an octave**, typically 2–3 slides per 4 bars, into important notes. The tail continues through the slide; it is not re-struck | Distorted (saturated) so its harmonics carry on small speakers | pub | [BTR], [AM] |
| Drill vs trap | Both are half-time at about 140. Trap: straight sixteenth hats with rolls, a long sub-heavy 808 that holds a note, a clap on 3. Drill: triplet-broken hats, off-grid snares, an 808 that slides almost every phrase, sparse kicks (the 808 does the kick's job) | | pub/inf | [AM], [DJM] |

---

## 1. The TR-808 bass drum (both kits' kick, drill's sliding 808)

The 808's bass drum is not an oscillator. Werner, Abel and Smith [W14] give
its signal path:
- A **1 ms trigger pulse** feeds a pulse shaper.
- The shaped pulse excites a **bridged-T network**: an op-amp band-pass with
  feedback, tuned near 50 Hz. It rings like a struck bell and decays at a
  rate set by its Q. The DECAY knob is a resistor in that feedback.
- During the pulse an envelope **raises the resonator's frequency**. The
  first few milliseconds are pitched higher, which is part of the punch.
- Leakage through the retriggering path makes the pitch **sigh** downward
  as the tone decays.
- The pulse also leaks through the TONE low-pass to the output as the
  click.

Consequences for the model:
- The tone is a **resonator that is struck**, not a sine with an envelope.
  Its amplitude and its phase continue naturally. If the resonator's tuning
  is moved while it rings, the note **glides with its tail intact**. That
  is exactly the drill 808 slide: the sample keeps playing while its
  playback rate glides. [inf, from the circuit and the genre's practice]
- The resonator is linear. The famous 808 "boom" of hip-hop and the
  growl of drill come from driving it, or the mixer and plug-ins after it,
  into **saturation**. Drill producers distort the 808 heavily, so that
  its 2nd and 3rd harmonics (100–300 Hz) carry the note on a phone. [pub:
  BTR, AM]
- The attack jump (a few ms higher) and the sigh (a slow drift down) are
  two separate effects [W14]. A trap 808 programmed as "a sine that falls
  an octave in 40 ms" is a different, later, sample-pack idea. Modelling
  the jump as a short high start and the sigh as a slow drift keeps the
  808's character apart from the trap kit's.

**Dembow's kick** is the same bass drum, tuned and decayed shorter (about
0.3–0.5 s). Reggaeton production layers it with a punchier click (a 909-
style beater transient). The kick hits on every quarter, so it must be
tight enough not to smear at 95 BPM. [inf, from listening practice; MAR09
on the four-on-the-floor kick]

## 2. The 808 snare, rim, clap and clave

- **Snare**: two bridged-T resonators about an octave apart, each struck by
  the trigger. Their mix is the TONE knob. White noise goes through a
  high-pass and its own faster VCA ("snappy"). [808SM, SOS]
  - **Drill's snare** is that sound pitched up and tightened, layered with
    the rim's crack and clipped: sharp, bright, short. Its body sits around
    **250–330 Hz** and its noise is mostly above 2 kHz.
  - **Dembow's snare** is crisp and dry, with more body (a darker noise and
    the lower tone), and is often doubled by the rim.
- **Rimshot**: 455 Hz + 1.67 kHz through a clipping VCA, about 10 ms. The
  half-wave clipping makes its "tock". [808SM]
- **Clap**: noise band-passed near 1 kHz. Three bursts about 10 ms apart
  from the sawtooth generator, then a decaying "reverb" envelope. [808SM]
- **Clave**: one resonator near 2.5 kHz, about 25 ms. [808SM]

## 3. The 808 metal: hats, cowbell, cymbal

All of the 808's metal comes from the same **six square waves** at
205.3, 304.4, 369.6, 522.7, 540 and 800 Hz [W14b]. A square wave's odd
harmonics at these inharmonic spacings fill the 3–10 kHz bands densely.
The bands are then cut out by filters:
- **Hats**: band-passes near 3.4 and 7.1 kHz, then a high-pass. The closed
  hat lasts about 50 ms, the open hat 0.2–0.5 s, and the closed one chokes
  the open.
- **Cowbell**: only the 540 and 800 Hz squares, through a band-pass, with a
  fast initial drop and a slower tail [W14b].
- **Cymbal**: three bands with separate envelopes.

The squares must be **band-limited** (PolyBLEP or additive). Their
harmonics go far past Nyquist, and aliasing would add a digital grit the
analogue 808 doesn't have. [inf]

## 4. Timbales (dembow)

Timbales are two shallow, single-headed **metal-shelled** drums [LAT]:
- **Head**: thin plastic, tuned high, roughly 200–300 Hz (hembra, the
  lower) and 300–450 Hz (macho). An ideal membrane's modes run 1, 1.59,
  2.14, 2.30, 2.65, 2.92 times the fundamental. On a real thin head the
  (0,1) mode is air-loaded and the (1,1) is what we hear as the pitch
  [FR98]. The modes decay in about 0.1–0.4 s; the high ones go first.
- **Shell**: thin steel or brass. It rings like a bell, with inharmonic
  modes in the low kHz. It speaks loudly on rim shots and alone on
  *cáscara* (stick on the shell).
- **Strokes**:
  - open, in the head's middle;
  - **rim shot**: the stick hits head and rim together, a loud crack with
    the shell ringing;
  - *cáscara*;
  - the **abanico**: a rim-shot roll that ends on the beat. Reggaeton's
    timbale fills, the "repique" heard on the Fish Market break, are runs
    of open strokes and rim shots across the two drums, mostly sixteenths
    with a roll into the downbeat. [MAR09]

## 5. The güira (dembow)

The güira is the merengue's scraper and dembow's top end [GU]:
- **Body**: a cylinder of sheet metal (about 25–30 cm long, 8 cm across),
  punched all over so each hole leaves a sharp raised burr.
- **Guayo**: a comb of stiff steel tines, drawn along the body.
- **Sound**: each tine catches and releases on each burr. A scrape is a
  dense train of tiny impulses, hundreds to thousands per second. Its rate
  follows the speed of the stroke, and each impulse excites the shell's
  thin-metal modes (kHz, quickly damped by the hand holding it). The
  result is a bright, grainy *chhk*.
  - A long stroke (a down-scrape, about a beat's eighth, 0.1–0.2 s) has an
    audible grain and a slight swell.
  - A short stroke or tap is a quick *tk*.
- **Merengue pattern**: a long scrape on the beat, then two short strokes.
  Dembow's güira (and the shaker that stands for it in Puerto Rican
  reggaeton) keeps sixteenths with the accent on the beat.

## 6. Grooves

**Dembow** (90–100 BPM, one bar of sixteenths, 1 = the beat):
- Kick: `X...X...X...X...`
- Snare: `...X..X....X..X.` (the a of 1, & of 2, a of 3, & of 4). Busier
  versions add ghost notes before the 1 and on the a of 2.
- Güira: `X.xxX.xxX.xxX.xx` (long, short, short), sparser at low density.
- Timbales: a fill in the last beat, a full repique at busy.
- Bass: on the kick and the tresillo, root and fifth.

**Drill** (140 BPM, half-time):
- Kick: sparse, on 1 and on syncopations (1, the a of 2, the & of 3...).
- Snare: **beat 3**, with an off-grid snare a triplet before the bar's end
  (or a sixteenth late on the second bar), and ghost snares off the grid
  at busy.
- Hats: groups of eighths broken by **triplet** groups (three in the time
  of two), gaps, and 1/32 stutters before the snare.
- 808: on the kick's hits, a note held long enough that the next one
  **slides** from it; an octave leap that slides down; slides of a fourth
  and a minor third.

---

## Sources

- [W14] K. J. Werner, J. S. Abel, J. O. Smith, "A physically-informed,
  circuit-bendable, digital model of the Roland TR-808 bass drum circuit",
  DAFx-14, Erlangen 2014.
  https://dafx14.fau.de/papers/dafx14_kurt_james_werner_a_physically_informed,_ci.pdf
- [W14b] K. J. Werner, J. S. Abel, J. O. Smith, "More cowbell: a
  physically-informed, circuit-bendable, digital model of the TR-808
  cowbell", AES 137th Convention, 2014.
- [808SM] Roland TR-808 Service Notes (circuit descriptions of every
  voice), 1980; and the DIY clones' notes on them.
- [SOS] G. Reid, "Synth Secrets" (Sound On Sound, 2002): the 808 bass drum,
  snare and claps.
- [BT] Baratatronix, "808 Tom Synthesis".
  https://baratatronix.squarespace.com/blog/808-tom-synthesis
- [FR98] N. H. Fletcher, T. D. Rossing, *The Physics of Musical
  Instruments*, 2nd ed., Springer 1998: ch. 18, membranes, timpani and
  drums.
- [LAT] Timbales: construction and strokes. Standard Latin percussion
  method books, e.g. Changuito, *A Master's Approach to Timbales*.
- [GU] The güira: Dominican merengue instrument references.
- [MAR09] W. Marshall, R. Z. Rivera, D. Pacini Hernandez (eds.),
  *Reggaeton*, Duke University Press 2009: dembow, the Fish Market
  riddim, tempo.
- [WIKI-D] Wikipedia, "Dembow"; "Reggaeton".
- [BTR] "How to Make a Drill Beat: BPM, Sliding 808s, Drums".
  https://beatstorapon.com/blog/how-to-make-a-drill-beat/
- [AM] Attack Magazine, "Beat dissected: UK drill".
  https://www.attackmagazine.com/technique/beat-dissected/uk-drill/
- [DJM] DJ Mag, "The evolving sound of UK drill".
  https://direct.djmag.com/longreads/evolving-sound-uk-drill
