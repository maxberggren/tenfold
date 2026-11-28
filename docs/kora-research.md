# The kora: the physics, in numbers for a model

Compiled 2026-11-28 for `src/kora.h` (Arp "kora"). No published acoustic
measurement of a kora's calabash or of its nyenyemo buzzer was found.
Values are marked by where they come from:
- **pub**: from a source listed at the bottom;
- **trad**: standard organology or performance knowledge;
- **calc**: my arithmetic;
- **inf**: my estimate.

## 0. Numbers for the model

| Quantity | Value | Tag | Notes |
|---|---|---|---|
| Strings | 21, in two rows: 11 for the left hand, 10 for the right | trad | Neighbouring notes of the scale alternate between the rows. A stepwise run alternates hands |
| String material | nylon (fishing line) today; twisted antelope or cow hide once | trad | Tied to the neck with leather rings (konso), which are slid to tune. Modern koras often use guitar-style pegs |
| Range | about F2 to A5 (21 notes of a heptatonic scale) | trad | Tunings: silaba, sauta, tomora, hardino. Sauta raises the 4th |
| Plucking | thumbs on the bass and middle (the kumbengo ostinato), index fingers on the treble (birimintingo runs) | trad | The other fingers hold the handles (bulkalo). Flesh with a little nail |
| Bridge | a tall notched hardwood bridge standing on the skin, held by the strings' pressure | trad | Every string pushes on one bridge, so the body is shared by all notes |
| Buzzer (nyenyemo) | a thin tin plate with loose rings, slotted onto the top of the bridge | trad / pub [AJM] | Rattles when the bridge swings hard. Often removed today for a cleaner sound [AJM] |
| Calabash | a half gourd, about 40–60 cm across, about 25–40 L of air | trad / inf | A sound hole about 8–12 cm across in its side |
| Helmholtz air mode | about 80 Hz | calc | f = (c/2π)·√(A/(V·L′)), with A = 79 cm², V = 40 L, L′ ≈ 8.5 cm (unflanged thin wall) |
| Skin | thick cowhide, wet-stretched and nailed down with tacks, under the bridge | trad / pub [MET] | Heavily damped. Its modes are far more drum-like than a wooden top's |
| Skin's modes | lowest about 150–220 Hz, in roughly an ideal membrane's ratios (1, 1.59, 2.14, 2.30, 2.65, 2.92, 3.16) | inf | The ratios are the textbook membrane's. Thick hide and a central bridge load lower and damp them |
| Decay (T60) | about 3 s low, under 1.5 s high | inf (recordings) | Shorter than a concert harp's: the skin takes energy |

## 1. What a kora is

A harp-lute of the Mandinka jali (griot) tradition of Mali, Senegal,
Gambia and Guinea. A long hardwood neck runs through a large half calabash
covered with cowhide [MET]. The strings run from the neck's top down over a
tall bridge standing on the skin, to an iron ring at the bottom. The player
faces the strings, which stand in a plane at right angles to the skin, in
two rows either side of the bridge.

Two textures define kora music:
- **Kumbengo**: the cyclic ostinato, played by the thumbs.
- **Birimintingo**: the fast improvised runs of the index fingers.

The thumbs and fingers alternate rows, so the parts interlock: a running
line flickers between left and right, close up and on recordings.

## 2. Excitation

The fingertip and a little nail pull the string sideways and release it.
The release is softer than a plectrum's, so the triangle's corner is
rounded more, the thumb more than the index finger. The plucking point is
well up the string from the bridge, around a fifth to a third of its
length (inf, from video). So the upper partials are present but not nasal:
the kora sounds like a harp, not a guitar played near the bridge.

The nail leaves a small click on the index finger's notes.

## 3. The bridge, the skin and the calabash

The strings push on the bridge, and the bridge on the skin. The skin is a
membrane loaded at its centre:
- its lowest modes are strong and heavily damped, giving a round, drummy
  "bloom" under each pluck;
- the calabash adds a deep Helmholtz resonance through its side hole, which
  gives the low strings their weight.

All 21 strings share this one body. A model therefore drives one body with
the sum of all the strings' bridge forces, rather than giving each note its
own.

## 4. The nyenyemo

The buzzer is a metal plate with rings, slotted onto the top of the bridge.
While the bridge's swing is small the plate rides it. When the bridge falls
away faster than gravity lets the plate follow (a loud note, a low string)
the plate lifts and lands again. The rings do the same. It happens about
once a period, so the buzz is a bright sizzle locked to the pitch, heard on
the firm notes and absent on the soft ones. As with a sitar's jawari, that
dependence on dynamics is what makes it sound alive. Players remove it for
a cleaner tone, and this has become common in modern performance [AJM].

## Sources

- [MET] The Metropolitan Museum of Art, kora entries: the calabash, the
  tacked cowhide soundboard:
  https://www.metmuseum.org/art/collection/search/503060 and
  https://www.metmuseum.org/art/collection/search/501115
- [AJM] *African Music* (journal of the International Library of African
  Music, Rhodes University), on buzzing disappearing from the kora and the
  ngoni in favour of a "cleaner" aesthetic:
  https://journal.ru.ac.za/index.php/africanmusic/article/view/2198/1183
- [UBC] UBC Physics 341 pages on calabash resonators and Helmholtz
  radiation (the mbira's): https://wiki.ubc.ca/Course:PHYS341/KalimbaResonator
- Rui Vilão, gourd resonator modelling for the berimbau (the whole air
  column versus the hole's air mass):
  https://baes.uc.pt/bitstream/10316/43145/1/Rui_Vilao.pdf
- Fletcher and Rossing, *The Physics of Musical Instruments*: membrane mode
  ratios, the Helmholtz resonator, plucked strings.
