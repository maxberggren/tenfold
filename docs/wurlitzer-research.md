# Wurlitzer 200A: the physics, in numbers for a model

Compiled 2026-11-28. Bracketed tags such as [SM] point to the source list at
the bottom.

Each value is marked by where it comes from:
- **pub**: stated in the source.
- **calc**: my arithmetic on published numbers.
- **inf**: my inference or estimate, with nothing published on it. These
  include the usual technicians' and players' lore, which I could not trace
  to a measurement.

**Caveat.** The 200A has been studied far less than the Rhodes. The
pickup's voltage and its capacitance-type working are documented in the
service manual and by repair technicians. The reed's mode ratios, its decay
times and the shape of the capacitance curve are not measured in anything
I could find, so those values are inferred from beam theory and from
listening to reference recordings.

---

## 0. Numbers for the model (summary table)

| Quantity | Value | Range / notes | Tag | Source |
|---|---|---|---|---|
| Range | 64 keys, A1–C7 (55 Hz–2093 Hz) | | pub | [WIKI] |
| Tone generator | One flat spring-steel reed a key. It is clamped at one end and tuned by solder at the free tip: adding solder lowers the pitch, filing it off raises it | | pub | [WIKI], [SM] |
| Excitation | A felt-covered hammer (a piano-style action, scaled down) strikes the reed near its clamped end. A damper felt rests on the reed and lifts with the key | | pub | [WIKI] |
| Pickup type | Electrostatic (capacitive). The reed bar is grounded. The pickup plate, a comb with a slot for each reed tip, sits at **+160 to +170 V DC** | "polarizing voltage used to develop a capacitive type input signal" | pub | [SM] |
| Pickup capacitance | About **240 pF**, measured across the whole plate | A forum measurement | pub | [GDIY] |
| Reed tip in its slot | The tip swings in the plane of the plate's slot, with only a small clearance either side. The capacitance is largest with the tip level with the plate, and falls off as the tip swings above or below it | | inf (from the geometry) | — |
| Signal | i = V·dC/dt, a charge current into a 2-transistor preamp mounted on the reed bar | | pub (preamp), calc (i) | [SDIY], [GDIY] |
| Bark mechanism | C(x) is a peaked, even-ish function of the tip's displacement x. At small swing the output is nearly the fundamental. At large swing the tip passes through the plate's plane twice a cycle, so the 2nd harmonic grows sharply and a ladder of upper harmonics follows | Rest offset u0 ≈ 0.35–0.5 slot half-widths keeps a fundamental at pp | inf | — |
| Cantilever mode ratios (uniform beam) | 1 : 6.27 : 17.55 | Euler–Bernoulli, clamped–free | pub (textbook) | [FR98] |
| Effect of the tip mass | The solder lowers mode 1 much more than the upper modes, so the ratios rise. Model: 1 : 6.9–7.35 : 19–20.6, voiced at random per key | | inf | — |
| Contact time of the hammer | About 0.6 ms (ff) to 1.6 ms (pp) | Felt on steel, scaled down from piano hammers (~1–4 ms) | inf | [FR98] |
| Sustain | Shorter than a Rhodes. Model T60: about 3.5 s at A4, about 10 s at A2, about 1.5 s at A6. The bark decays faster than the fundamental | | inf (from reference recordings) | — |
| Damper | Felt on the reed. Model: about 70 ms time constant on the fundamental | | inf | — |
| Tremolo ("vibrato" knob) | Amplitude only, in the preamp. An LED lit by an oscillator shines on an LDR. Fixed rate of about **5.5–5.7 Hz**; the knob sets the depth | Apple cites 5.5 Hz; a replacement board cites the "standard Wurlitzer 5.7 Hz" | pub | [APPLE], [TREM], [VV] |
| Tremolo shape | Not sinusoidal. The LED conducts on one half of the swing. The LDR's resistance falls fast with light (a few ms) and recovers slowly (tens of ms), so the dips are rounded and lopsided | | pub (LDR behaviour), inf (times) | [TREM] |
| Amplifier | About 20 W, solid state, built into the case | | inf | [WIKI] |
| Speakers | Two small speakers in the case, facing the player. Usually given as 4″×8″ ovals: little below ~100 Hz and a strong mid-range | The 200A's speakers differ from the 200's | inf (size), pub (difference) | [VVS] |
| Mono | The 200A's tremolo is mono, unlike the Rhodes Suitcase's stereo auto-pan | | pub | [APPLE] |

## 1. What a listener expects

- **pp**: round, nearly sinusoidal, a little "glassy" at the front from the
  reed's upper modes. Very little second harmonic.
- **mf**: the 2nd and 3rd harmonics come in, and the note gets a reedy
  "honk" that a Rhodes never has.
- **ff**: the bark. The 2nd harmonic is as loud as the fundamental, there is
  a dense ladder up to 3–5 kHz, and the preamp and amp add a little grit.
  It is the sound of Ray Charles' "What'd I Say" and Supertramp's "Dreamer".
- **Bass**: the small speakers thin out the fundamentals below about 110 Hz,
  and the hammer's thunk of the upper modes is much more audible.
- **Treble**: short, plinky, bell-like.
- **Tremolo**: a throb at about 5.7 Hz, the same for every note, deep
  enough with the knob up to sound "choppy".

## 2. Modelling decisions

1. **Reed as three modal resonators**, in double precision. They are driven
   by a raised-cosine force pulse whose length is the contact time. Each
   mode's response is weighted by the pulse's spectrum at that mode's
   frequency, so velocity sets brightness by physics and not by an
   EQ-on-velocity rule.
2. **Pickup** C(x) = 1/(1 + (x − u0)²). x is in slot half-widths and u0 is
   the rest offset, voiced per key. The output is the sample difference of C
   (the charge current), normalised so the fundamental's small-signal gain
   is the same on every key. The rest of the instrument's dynamics comes for
   free: C is bounded, so loud notes compress, as on the real instrument.
3. **One preamp, tremolo and speaker set per instrument.** On Chords this
   is one shared bus; on Arp, one set a voice with the tremolo's phase taken
   from the studio's clock, so all the notes still throb together.
4. **Same key, same reed.** The voicing (tuning error, rest offset, mode
   ratios) is seeded from the key, so a key struck again is the same reed.
   If it is still ringing, the hammer adds to the motion rather than
   resetting it.

## Sources

- [SM] *Wurlitzer 200/200A Service Manual* (Wurlitzer, c. 1974), reed pickup section: "The reed pickups … are 160 to 170 volt DC above ground. This is a polarizing voltage used to develop a capacitive type input signal pickup."
- [GDIY] GroupDIY forum, "Wurlitzer 200A preamp" thread: pickup capacitance measured at about 240 pF; the preamp is bipolar.
- [SDIY] synth-diy mailing list, 1997, "Wurlie tricks / mods": a two-transistor preamp board in the damper gap.
- [TREM] Replacement tremolo board description: "the standard Wurlitzer 5.7Hz tremolo rate"; LED/LDR optocouplers are slow.
- [VV] Vintage Vibe: Wurlitzer 200A LDR replacement part and LED modification instructions (LED/LDR tremolo).
- [VVS] Vintage Vibe and others: the speaker upgrade is one of the differences between the 200 and the 200A.
- [APPLE] Apple Logic Pro / MainStage *Vintage Electric Piano* manual: the original Wurlitzer tremolo is mono, with a fixed rate of 5.5 Hz.
- [WIKI] Wikipedia, "Wurlitzer electronic piano".
- [FR98] N. H. Fletcher and T. D. Rossing, *The Physics of Musical Instruments*, 2nd ed. (Springer, 1998): cantilever bar modes; hammer contact.
- F. Pfeifle, "Real-time physical model of a Wurlitzer and Rhodes electric piano", DAFx-17: an FPGA physical model of reed/tine plus pickup. Used as confirmation that the pickup nonlinearity is central, not for numbers.
