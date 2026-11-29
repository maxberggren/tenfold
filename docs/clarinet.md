# The clarinet

The Lead page's **Clarinet** (swing, klezmer) is a B♭ clarinet simulated
as it is built (`src/clarinet.h`) and played as a melody instrument
(`src/lead.cpp`, the `Sound::Clarinet` block): a cane reed closing one end
of a cylindrical bore. Every voice of the line, melody and harmony, is a
clarinet and a player of its own. The survey behind the numbers is
`docs/clarinet-research.md`; citations in brackets refer to it, and
**est.** marks a value I estimated where nothing is published.

## How it differs from the saxophones

The Lead's saxophones (`src/saxophone.h`) are the same reed on a **cone**,
modelled as a set of modes fitted to the cone's impedance. A cone has a
resonance near every harmonic, so a saxophone has the full harmonic series.
A cylinder closed by the reed has resonances at the **odd** multiples of
the first only, and that is what the clarinet must show; a cylinder is also
the one bore a pair of delay lines represents exactly, so the clarinet is a
waveguide, not a modal model. It shares the reed's physics with the sax
(Bernoulli's flow through a slit closed by the pressure, solved with the
bore explicitly, after Guillemain, Kergomard & Voinier) and the wall-loss
law (`sax::wallLoss`'s 2.96 × 10⁻⁵ √f / r).

## Playing it

- **Where you play:** the neck picks the note, as with every lead, at
  concert pitch: the neck's A3 to A5 is the clarinet's chalumeau, its
  throat tones (F4–A♭4) and its clarion. Under D3, an octave up (a B♭
  clarinet has no lower); over F♯6, an octave down.
- **The break:** from A4 up the register key opens and the reed locks onto
  the same tubes' third mode, a twelfth up. Slurring across it changes the
  register as a clarinettist's fingers do, in a few milliseconds.
- **How hard:** pressure is the breath, as Kergomard's γ (the mouth
  pressure over the reed's closing pressure): from just over the note's own
  threshold, a hollow, almost pure tone (a clarinet's famous pianissimo),
  through the round mezzo forte, its odd harmonics strong, to the forte,
  the reed beating shut on the lay every cycle, edgy and bright.
- **How high:** the embouchure. Low on the pad a loose lip: a softer reed
  (1.5 kHz), dark, airy and a little flat. High a firm lip: a stiffer reed
  (2.9 kHz), brighter, the jazz and klezmer sound.
- **A flatter finger:** more air through the slit: breathier.
- **Tonguing:** every note from silence, and every detached one, puts the
  tongue on the reed (9–22 ms, the sharper the attack the shorter) while
  the breath comes up, then lets it go over a millisecond and a half: the
  crisp attack. Legato notes slur under the fingers, untongued.
- **A slide** (the finger glided along the neck) is a glissando, the bore
  following it continuously (Rhapsody in Blue). The twist and the bend
  wheel are a lip bend.
- **Vibrato:** a held note grows a jaw vibrato (5.4 Hz, each cycle its own
  speed and width), as a swing or klezmer clarinettist plays; a little of
  it on the breath.

## The model

| Part | What it is | Set from |
|---|---|---|
| Bore | A cylinder 14.8 mm across, as two pairs of delay lines either side of the register vent, read with cubic interpolation, so the length is continuous. Pressures in units of the reed's closing pressure, flows over the bore's characteristic impedance. | [B76], [FR98] |
| Open end | Reflection −g·H(z): H a low-pass at the tone-hole lattice's cutoff, two-pole (Q 0.55) in the chalumeau, a fourth-order Butterworth in the clarion, 1150 Hz in the chalumeau (950 Hz on the throat tones' short vented tube), max(1600, 2 f) Hz in the clarion (est. within [B76]'s ~1.5 kHz). g the wall losses e^(−2αL), α = 2.96 × 10⁻⁵ √f / r (×0.95 for the throat tones). What radiates is what the end lets out, (1 − H), and a little of the vent's flow. | [B76], [BK88] |
| Reed | h'' + (ω_r/Q) h' + ω_r² (h − 1 + Δp) = 0 by central differences, beating (h clamped at 0) on the lay. ω_r 1.5–2.9 kHz, Q 1.6–2.8 with the lip; the tongue leaves it over 1.5 ms. | [WB74], [FR98] |
| Flow | u = ζ h √|Δp| sgn Δp; with p = 2p⁻ + u at the reed, the flow is the root of a quadratic, solved each sample from the last pressure's reed opening. ζ = (0.38 − 0.06 lip)(0.82 + 0.9 press^1.3): a forte opens up. | [GKV05], [DGO03] |
| Breath | γ from the note's threshold + 0.012 to 0.78: thresholds as measured on this bore at an ordinary lip, 0.383 + 0.0006 per semitone in the chalumeau, 0.455 for the throat tones, 0.432 in the clarion, ± 0.01 with the lip; and an ear that adds up to 0.08 to a note that won't speak. Breath noise on γ, banded at 1.8–3.2 kHz, rising with the flow and the slack lip; and the jet's air heard at the mouthpiece. A held note: 1.5 % of jaw vibrato and a slow ± 1 % drift on γ. The level also follows the breath (0.3 + press: the reed's closing pressure rises with the lip's force at a forte, which these units hide; est.), (f/300)^−0.6 across the compass, the throat tones 0.8. | [DGO03], [KGS16] |
| Register vent | A shunt: a hole 4.8 mm across in a 10 mm chimney (M = (r_b/r_v)² · L_v/c, in samples, as an inertance over Z_c; resistance 0.25), a third of the way down the tube, opened over 3 ms. The vent is wider than a real register hole (about 3 mm in a 13 mm tube, which also juts into the bore): at the real size this bore's first mode survives above E5 and steals the note (est.). | [B76], [DGK95] |
| Tuning | For each note, the bore's length is found where the input reflectance at the reed, computed from the very delays, filters and vent the waveguide is built of, has phase 0 at the note (Newton's method, a few complex evaluations a block), with the reed's equivalent length (2.2 mm, measured on this model) added. An ear then lips each note into tune (the clarion's twelfths start a little flat, more so high up), accepting only readings within 35 cents after the first 90 ms (so a register change's transient is not lipped), up to ± 60 cents, and remembers each note's correction; a loose lip leaves it up to 12 cents flat. | [GKV05]; the clarion's lipping, [B76] |
| Room | A small room: three early reflections, a soft clip. | est. |

## Measured on the model

(`tests/clarinet_tests.cpp`.)

- Chalumeau D3–A3 at mf: the 2nd and 4th harmonics 15–30 dB under the
  1st, 3rd and 5th.
- Low D3: odd over even by more than 12 dB under 1 kHz; under 8 dB above
  1.9 kHz, where the tone holes let the waves out.
- A♭4 on its short tube, A4 on the D3 tube with the vent open, sounding the
  twelfth; held through F6.
- In tune within 5 cents from D3 to E6 and 8 cents at F6, pp to ff.
- The breath: centroid and level rising; a near sine at pp (3rd harmonic
  well under the 1st), the reed beating at ff.
- CPU: 0.23 % of one core per voice (`itCostsLittle`: gliding across the
  break, breathy), the bore retuned every 32-sample block.

## Open points

- **No altissimo on the fifth mode.** With the vent at a fifth of the tube
  this bore's third mode steals the note; real altissimo fingerings are
  cross fingerings and a half-holed thumb, which a plain cylinder does not
  have. Up to F6 the throat and short tubes take the register key, a
  twelfth up (as G4 plus the key gives D6); above F♯6 the note folds an
  octave down.
- One tube per note: the open tone-hole lattice is its cutoff filter, not
  holes; cross fingerings, forked notes and their veiled colour are not
  there.
- No squeak: the reed's own resonance is damped enough never to take over.
- The bell's flare and the instrument's radiation pattern are not
  modelled; the sound is one point.
- **No breath attack from nothing.** Started without the tongue, a slow
  breath lets this bore's third mode speak first (a squeak a twelfth up),
  so every note is tongued; a real clarinet's niente entry is not there.
- **The lip colours too little.** Loose against firm moves the 2–3 kHz
  band by a dB or two where a real embouchure moves it by several; a
  wider reed resonance and Q range would move the thresholds this model's
  breath map is measured on.
- **The forte saturates.** Past a mezzo forte the tone holds its
  brightness while the level still rises (+4 dB mf to ff on the page); a
  real beating reed brightens well over 3 kHz.
- **Even harmonics above the cutoff only at a mezzo forte.** Blown into a
  beating forte, the internal square wave keeps the odd harmonics ahead
  even above the tone holes' cutoff, which a real clarinet's do not.
- **A steeper lattice in the chalumeau** (which would bring the even
  harmonics back more sharply) lets the third mode compete with the first
  near the threshold; it is second order there, fourth in the clarion.

## Critique

Three rounds of an outside critique of renders against the real clarinet
(the cap). Fixed after them: a forte no louder than the mezzo forte; a
click as the tongue left the reed; the clarion keeping the chalumeau's
odd/even pattern (its lattice now steeper); throat tones no weaker; the
lip doing nothing (it now moves the reed's resonance, the breath noise and
the pitch); the level climbing with the pitch; the ear lipping a register
change's transient into a mistuning.
