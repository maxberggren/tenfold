# The clarinet: what is known

This is the survey the Lead's **Clarinet** (`src/clarinet.h`) is built on.
`docs/clarinet.md` says how the model uses it. Sources are listed at the
end; **sec.** marks one I know only through others citing it, **est.** a
number I estimated.

## 1. A cylinder closed at one end

The B♭ clarinet's bore is nearly cylindrical, 14.6–15.0 mm in diameter,
about 66 cm from the reed to the bell [FR98, B76]. The reed closes the
mouthpiece end acoustically (it is a pressure-controlled valve, a high
impedance), the far end (the first open tone hole, or the bell) is open.

- A cylinder closed at one end and open at the other has its resonances at
  the **odd multiples** of the first, f_n = (2n − 1)·c/4L. There is no
  resonance at the octave. This is why the clarinet overblows a
  **twelfth**, not an octave, and why its low notes are dominated by odd
  harmonics [B76, FR98].
- **Measured spectra (chalumeau).** In the low register the 2nd harmonic
  stands 20–40 dB under the 1st and 3rd, the 4th well under the 3rd and
  5th. The odd/even contrast holds only **below the tone-hole lattice's
  cutoff**, about 1.5 kHz on a B♭ clarinet: above it the open holes let
  the waves out, the bore stops shaping the spectrum, and odd and even
  harmonics stand alike (and fall at about 10–15 dB/octave) [B76, BK88,
  FR98].
- **Throat tones** (written G4–B♭4, sounding F4–A♭4) are played on a very
  short tube vented through the throat keys: weaker, stuffier and less
  resonant than their neighbours.

## 2. The reed

A single cane reed beats against the mouthpiece's lay. It is an
**inward-striking** (blown-closed) valve: the mouth pressure pushes it
shut [WB74, FR98].

- **Flow.** Through the slit, Bernoulli: U = w·H(Δp)·√(2|Δp|/ρ)·sgn Δp,
  where the opening shrinks with the pressure difference across the reed:
  H = H0·(1 − Δp/P_M), closed at the closing pressure P_M (≈ 5–10 kPa
  for a clarinet). Dimensionless: γ = P_mouth/P_M, ζ =
  Z_c·w·H0·√(2/(ρP_M)) ≈ 0.2–0.5 [KGS16, DGO03].
- **Regimes.** For a lossless cylinder: oscillation starts at γ = 1/3,
  the reed begins to **beat** (close for part of each cycle) at γ = 1/2,
  and the sound extinguishes as γ approaches 1. Losses raise the
  threshold to ≈ 0.4 [DGO03, KGS16].
- **The nonlinearity drives the timbre.** Near threshold the oscillation
  is almost a sine; as γ rises the waveform squares up (the ideal
  clarinet's Raman/Helmholtz square wave), richer in odd harmonics; once
  the reed beats the spectrum broadens sharply: a soft clarinet is
  famously pure and "hollow", a loud one bright and edgy. Benade's
  rule: the higher harmonics grow faster than the fundamental with
  breath, roughly the n-th harmonic as the n-th power of the first at low
  levels [B76, BK88].
- **Reed resonance.** With the lip on it, ≈ 2–3 kHz, heavily damped (Q ≈
  1–3). It sets the upper rolloff of the excitation and, when the
  embouchure is too loose, lets the reed squeak at its own frequency
  [FR98, WB74].
- **Mouth pressures.** 2–6 kPa from pp to ff [FR98, FS96 sec.].

## 3. Registers and the break

- **Chalumeau** (written E3–F♯4, sounding D3–E4): the fundamental of the
  fingered tube.
- **Throat** (sounding F4–A♭4): short tube, throat keys.
- **Clarion** (written B4–C6, sounding A4–B♭5): the **register key**
  opens a small hole about 15 cm from the reed (roughly a third of the
  way down the low-note tube), near a pressure node of the tube's 2nd
  resonance (3·f1): it spoils the first resonance and leaves the second,
  so the reed locks onto the 3rd mode: the same fingering a **twelfth**
  up [B76, FR98, DGK95].
- **Altissimo** (above B♭5): the 5th mode (and more), with cross
  fingerings and the half-holed thumb.
- **The break** (written B♭4 → B4) is the clarinet's famous difficulty:
  from the shortest tube with the throat keys to the longest tube with
  the register key. It sounds as a change of colour: the clarion is
  brighter, its harmonics more even, because the played note is now the
  bore's 3rd resonance and the tube's resonances lie at (2n−1)/3 of the
  note: above the note, at 5/3, 7/3, 3, … times it, well spread
  [B76].
- **Tuning in the clarion.** Because the register hole is a compromise for
  all fingerings, clarion twelfths are not perfect; the player lips them.

## 4. Breath and articulation

- **Breath noise.** The jet through the slit is turbulent; the noise
  rises with the flow and is heard most in soft playing and on the
  attack, in a band around 1–5 kHz [VSB03 sec.].
- **Tonguing.** The tongue on the reed stops it; releasing it with the
  pressure already up gives the crisp clarinet attack: the oscillation
  builds over ~10–30 ms (a few dozen round trips). A breath attack (no
  tongue) builds slowly from the threshold, the "from nothing" niente
  entry the clarinet is famous for (it can start softer than any other
  wind).
- **Slurs.** Fingers change the tube almost instantly; a slur across the
  break can crack briefly. The **glissando** (Gershwin's Rhapsody in Blue)
  slides by uncovering holes gradually and lipping.
- **Vibrato.** Classical clarinetists mostly play **without vibrato**;
  jazz and klezmer clarinetists use a lip/jaw vibrato (5–6 Hz,
  ±15–30 cents). Klezmer adds the "krekhts", a sobbing upward flip.
- **Decay.** Released, the bore rings down in a few periods (the Q of a
  clarinet resonance is ≈ 20–40) [FR98].

## 5. What the model takes from this

| fact | where in the model |
|---|---|
| cylinder ⇒ delay lines exact; odd resonances | `clar::Bore` (two segments either side of the register hole) |
| open-end reflection, tone-hole cutoff ≈ 1.5 kHz | `-H(z)` lowpass reflection at the open end |
| radiated sound = what the open end lets out | `(1 − H)` highpass transmission |
| reed: Bernoulli slit closed by Δp | `clar::Reed` flow, explicit quadratic (Guillemain 2005) |
| reed dynamics, 2.5 kHz, Q ≈ 2 | the reed's mass-spring, beating against the lay |
| γ thresholds, beating | breath → γ from 0.40 to 0.82 |
| register key at ~1/3: 3rd mode | the vent's inertance shunt, opened for the clarion |
| altissimo: 5th mode | the vent at 1/5, opened above B♭5 |
| breath noise ∝ flow | noise on γ scaled by |u| |
| tongue release, niente | the tongue's hold on the reed, breath ramp |
| throat tones weaker | a lossier short tube for F4–A♭4 |

## Sources

- [B76] A. H. Benade, *Fundamentals of Musical Acoustics*, Oxford UP
  (1976), ch. 21–22.
- [BK88] A. H. Benade, D. J. Kouzoupis, "The clarinet spectrum: theory and
  experiment", *J. Acoust. Soc. Am.* 83 (1988), 292–304.
- [FR98] N. H. Fletcher, T. D. Rossing, *The Physics of Musical
  Instruments*, 2nd ed., Springer (1998), ch. 15.
- [WB74] T. A. Wilson, G. S. Beavers, "Operating modes of the clarinet",
  *J. Acoust. Soc. Am.* 56(2), 653–658 (1974).
- [DGO03] J.-P. Dalmont, J. Gilbert, S. Ollivier, "Nonlinear
  characteristics of single-reed instruments: quasistatic volume flow and
  reed opening measurements", *J. Acoust. Soc. Am.* 114(4), 2253–2262
  (2003).
- [KGS16] J. Kergomard, P. Guillemain, F. Silva, S. Karkar, "Idealized
  digital models for conical reed instruments, with focus on the internal
  pressure waveform", *J. Acoust. Soc. Am.* 139(2), 927–937 (2016);
  and J. Kergomard, "Elementary considerations on reed-instrument
  oscillations", in *Mechanics of Musical Instruments*, Springer (1995).
- [GKV05] P. Guillemain, J. Kergomard, T. Voinier, "Real-time synthesis of
  clarinet-like instruments using digital impedance models", *J. Acoust.
  Soc. Am.* 118(1), 483–494 (2005).
- [MSW83] M. E. McIntyre, R. T. Schumacher, J. Woodhouse, "On the
  oscillations of musical instruments", *J. Acoust. Soc. Am.* 74(5),
  1325–1345 (1983).
- [DGK95] C. J. Nederveen, *Acoustical Aspects of Woodwind Instruments*,
  Northern Illinois UP (1998) (register holes, tone-hole lattices) **sec.**
- [VSB03] M. van Walstijn, ... ; and Silva, Kergomard et al. on noise in
  reed instruments **sec.**
- [FS96] N. H. Fletcher, A. Tarnopolsky, *et al.*, blowing pressures in
  reed instruments **sec.**
