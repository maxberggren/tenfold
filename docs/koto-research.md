# The koto: the physics, in numbers for a model

Compiled 2026-11-28 for `src/koto.h` (Arp "koto", Lead "Koto"). Finite-element
work on the koto exists [CO19][SA19][FEM]. No published table of its body
modes or of oshide's pitch curves was found. Values are marked by where they
come from:
- **pub**: from a source listed at the bottom;
- **trad**: standard organology or performance knowledge;
- **inf**: my estimate.

## 0. Numbers for the model

| Quantity | Value | Tag | Notes |
|---|---|---|---|
| Body | paulownia (kiri), about 1.8 m long and 25 cm wide, top arched, two sound holes underneath | pub [CO19] | Paulownia: very light (50–280 kg/m³ quoted [UBC24]), and anisotropic [SA19] |
| Strings | 13, silk once, now tetron (polyester), all the same gauge | trad | Low tension compared with a guitar. Pitch is set by where the movable bridge stands |
| Bridges (ji) | movable, one per string, divide each string into a sounding part (to the right) and a back part (to the left) | trad | The back part is not stopped and rings faintly at its own pitch |
| Typical tuning | hirajōshi on D: D3 G3 A3 B♭3 D4 E♭4 G4 A4 B♭4 D5 E♭5 G5 A5 | trad | The model plays the studio's own scale (the Arp's notes and the Lead's neck) |
| Picks (tsume) | ivory or plastic, on the thumb, index and middle finger of the right hand | trad | A hard, narrow contact: a sharp, bright attack and a click |
| Plucking point | a few centimetres from the fixed bridge (ryūkaku), out of a sounding length of about 0.6–1.4 m | trad | β ≈ 0.03–0.08: nearly every harmonic speaks. Plucking toward the ji is rounder |
| Oshide | pressing the string left of the ji with the left hand raises the pitch by a semitone (*oshi*) or a whole tone (*tsuyo-oshi*) | trad | Pressing first, then plucking, gives a pressed note. *Ato-oshi*: plucked, then pressed: a bend up. *Oshi-hanashi*: plucked while pressed, then released: a bend down |
| Oshide's timing | a press takes about 50–150 ms | inf (video) | A hand pushing a low-tension string. It slightly overshoots or creeps |
| Yuri | the press rocked, about 4–6 Hz | trad / inf | One-sided: it only raises the pitch |
| Decay (T60) | about 4–6 s low, about 2 s high | inf (recordings) | Silk and tetron lose their upper partials fast. The bright attack falls within a few hundred ms to a long, round tail |
| Tension modulation | a firm pluck starts a few cents sharp and settles | inf | Low tension and a long string |
| Body modes | plank and air modes from about 100 Hz up, fairly heavily damped; no strong single air mode | inf | The box is long and thin with small holes. It radiates the bridge rather directly, so the tone is bright and lightly coloured with no guitar-like boom |

## 1. What a koto is

The Japanese long zither. Its thirteen strings are stretched along a hollow
paulownia box, each over its own movable bridge (ji), which tunes it [CO19].
The player sits at the right-hand end. The right hand plucks with tsume
close to the fixed bridge. The left hand works on the other side of the
ji, pressing a string to raise its pitch (oshide) or rocking it (yuri). In
this way the open pentatonic tuning (hirajōshi, kumoijōshi and others)
reaches the notes between. Pressing is not decoration only: it is how the
scale's other notes are played at all.

Techniques the model should support:
- **Oshide**, pressed before the pluck: a pressed note. A semitone press is
  in tune; it is slightly duller, since the finger damps the back part.
- **Ato-oshi**: a pluck, then a press. The note bends up into the next scale
  tone and is heard as an ornament. It is very characteristic.
- **Oshi-hanashi**: plucked pressed, then released. The pitch falls.
- **Yuri**: a vibrato made by pressing and releasing, so it only rises.
- **Hiki-iro**: the string pulled toward the ji, lowering the pitch a little.
- **Sukui-zume**: an upstroke with the back of the thumb's pick.
- **Glissandi** (*sararin*, *hikiren*) across the strings. These belong to
  the Arp's runs rather than to one string.

## 2. Excitation: the tsume

A narrow, hard pick very close to the end of the string:
- The released triangle has its corner at β of a few percent, so the comb's
  first notch is far up, past the 12th or 20th harmonic. The attack is
  bright and "twangy", with many harmonics.
- The pick leaves its own short click, which is a large part of how a koto
  note starts (the "chi" of the attack).
- Silk and tetron are lossy at high frequencies. That brightness falls away
  within a few hundred milliseconds, and the long tail is nearly a sine plus
  its octave.

## 3. The back part of the string

The ji does not stop the string. The part to its left, toward the far end,
vibrates too: the ji rocks and passes energy across. It sounds faintly at a
pitch that has nothing to do with the note, which depends on where that
string's ji stands, and it is lightly damped. It gives the koto its faint
metallic halo. A pressing hand damps it, because the finger sits on it.

## 4. The body

The FE work [FEM][SA19] stresses that two things shape the resonances:
- paulownia's strong anisotropy;
- the top plate's arch.

The box is long, light and stiff for its weight, so it radiates the
bridge's push fairly directly over a wide band. It has many moderately
damped plank modes from about 100 Hz upward and little low-frequency boom.
No modal table was published, so the model's modes (about 108 Hz to
2.2 kHz) are an estimate, chosen to colour lightly and leave the strings
bright.

## Sources

- [CO19] K. Coaldrake, measurement of a hand-crafted koto for an FE model,
  ICA 2019, Aachen: https://www.pub.dega-akustik.de/ICA2019/data/articles/001444.pdf
- [SA19] Sanadzadeh, PhD thesis (University of Adelaide, 2019): plank and
  heuristic koto models; paulownia's anisotropy and the top's curvature:
  https://digital.library.adelaide.edu.au/dspace/bitstream/2440/124192/1/Sanadzadeh2019_PhD.pdf
- [FEM] *A finite element model of the Japanese koto constructed from
  computed tomography scans*: https://ouci.dntb.gov.ua/works/40aNAXyl
- [UBC24] UBC Phys 341 2024 project on the koto: https://wiki.ubc.ca/PHYS341/2024/Project4
- Fletcher and Rossing, *The Physics of Musical Instruments*: plucked
  strings, pluck-position combs, tension modulation.
