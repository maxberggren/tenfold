# Hohner Clavinet D6: the physics, in numbers for a model

Compiled 2026-11-28. Bracketed tags such as [TILL] point to the source list
at the bottom.

Each value is marked by where it comes from:
- **pub**: stated in the source.
- **calc**: my arithmetic on published numbers.
- **inf**: my inference or estimate, with nothing published on it.

**Caveat.** I found no published acoustic measurement of a D6: no decay
times and no pickup transfer functions. The mechanism and the pickup
switching are well documented by technicians. String lengths, pickup
distances, decay times and tangent dynamics are inferred, and marked so.

---

## 0. Numbers for the model (summary table)

| Quantity | Value | Range / notes | Tag | Source |
|---|---|---|---|---|
| Range | 60 keys, F1–E6 (43.7 Hz–1319 Hz) | | pub | [WIKI] |
| Strings | One steel string a key, wound in the bass | | pub | [WIKI] |
| Excitation | A rubber tangent under each key strikes the string from below and **holds it against a metal anvil** while the key is down. The tangent is both the hammer and the end of the speaking length | Like a clavichord, but amplified | pub | [WIKI], [CEP] |
| Damping | The far end of every string is woven through yarn. While the key is held, the yarn end does not speak. On release the tangent drops away, the whole string is free, and the yarn damps it | | pub | [WIKI], [CEP] |
| Release sound | A short, low "thwock" as the string snaps back off the tangent and the yarn stops it. It sounds at the whole string's (lower) pitch and is part of the staccato funk sound | Model: the whole string about 1.25× the speaking length, so 0.8×f0; three partials; τ 32/21/14 ms | pub (existence), inf (numbers) | [WIKI], [SPEC] |
| Pitch with key pressure | Pressing a held key harder pulls the string tighter over the anvil and bends it sharp; players use it for vibrato | Model: up to +16 cents at full press | pub (effect), inf (amount) | [SPEC], [WIKI] |
| Pickups | Two single-coil magnetic pickups under the strings. One nearer the bridge is "brighter and more brash"; the "neck" one is warm. Low impedance | | pub | [TILL] |
| Pickup switches (D6) | Two rockers. The left one (C/D) chooses one pickup or two; the right one (A/B) chooses which one, or the phase. The four positions: neck alone (warm), bridge alone (bright), both in phase (very full), **both out of phase** (thin, the fundamental partly cancelled) | Letter labels differ between sources | pub | [TILL], [CEP], [APPLE] |
| Tone switches | Four rockers: Brilliant, Treble, Medium, Soft. Each switches a filter (high-pass to low-pass voicing) | | pub | [CEP], [APPLE] |
| Mute | A slider pushes a foam damper bar against the strings: a short, muted, pizzicato-like note | | pub | [WIKI], [APPLE] |
| Speaking lengths | Model: 0.55 m at F1, shortening by an octave every two octaves, to about 0.10 m at E6 | | inf | — |
| Pickup positions | Model: bridge pickup 26 mm, neck pickup 72 mm from the bridge. The relative positions are clamped to 3.5–12 % and 10–26 % of the speaking length | | inf | — |
| Sustain (held) | Model T60 ≈ 4 s at A4, longer in the bass, shorter in the treble | Steel strings with a rubber termination | inf | — |
| Yarn decay | Model: about 20 ms time constant | | inf | — |

## 1. What a listener expects

- A bright, percussive, guitar-like pluck from a keyboard ("an electric
  guitar controlled by a piano keyboard" [SPEC]). It has a thin
  fundamental, a dense, buzzy upper spectrum and a sharp attack.
- **Velocity**: soft is rounder and quieter. Hard is much brighter: the
  rubber tangent's contact shortens, and the "snap" comes through.
- **Funk technique**: short staccato 16ths, often with ghost notes. The
  release thump of each note is as rhythmic as the attack. Examples are
  Stevie Wonder's "Superstition" and Bill Withers' "Use Me".
- **Pickups**: neck alone is warm and round. Both together are full. The
  bridge alone is thin and brash. Out of phase is hollow and quack-like,
  and is often heard through a wah.

## 2. Modelling decisions

1. **Single-loop waveguide** per string. It has a one-pole loss filter and
   a 4-point Lagrange fractional read, so tuning is exact and pressure bends
   are smooth. The excitation is a pulse injected at the string's end (the
   tangent is the end). Its area is scaled by the period, so a given blow is
   the same level on every key. Its two one-pole low-passes rise with
   velocity, from about 0.9 kHz to about 10 kHz.
2. **Pickups as combs** on the travelling wave: y = w(t) − w(t − p·N). This
   gives mode h the weight sin(π·h·p), as a pickup at relative position p
   hears it. The four switch positions are mixed from the same two taps.
   Out of phase is the difference of the two pickups, with some make-up gain.
3. **Release** switches the loop to the yarn's loss (fast decay, darker),
   rings three damped partials at the whole string's pitch, and adds a dull
   knock of key-mechanism noise.
4. **Two strings per page note**, used alternately. A key struck while the
   last is still ringing lets the old one go with its own thump, never a cut.
5. **Rig** (one per instrument on Chords, one per voice on Arp): the coil's
   resonance near 5 kHz; the tone rockers as one sweep (Soft = low-pass from
   1.1 kHz, Medium flat, Brilliant a high boost); and a mild preamp
   saturation.

## Sources

- [TILL] till.com (J. Donald Tillman), "Clavinet" articles: the two pickups (neck: warm, bridge: bright and brash); the left switch as one pickup or two; the four combinations including out of phase ("thin"); the low-impedance pickups and the unshielded preamp.
- [CEP] Chicago Electric Piano, "Understanding the Clavinet Tone Controls" and the D6 schematic notes: in-phase rich, out-of-phase thin; the tone switches.
- [APPLE] Apple Logic Pro *EVD6* manual: the pickup combinations, the filter (tone) switches and the mute slider.
- [SPEC] Spectrasonics *Keyscape* manual: "an electric guitar controlled by a piano keyboard"; the pickups.
- [WIKI] Wikipedia, "Clavinet": the mechanism (tangent, anvil, yarn), the range, the D6.
