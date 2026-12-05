# Marxophone research

What the model in `src/marxophone.h` is built on. **[S]** is sourced,
**[M]** measured for this model on recordings, **[E]** an estimate or a
calculation.

## The instrument

- A fretless zither patented in 1912 (Henry Charles Marx). Fifteen melody
  courses of two unison steel strings each, C major from C4 to C6, one hammer
  a course; beside them four chords of about four strings, strummed by the
  left hand. [S] ([Wikipedia](https://en.wikipedia.org/wiki/Marxophone),
  [patent US1044553](https://patents.google.com/patent/US1044553A/en))
- Each hammer is a straight strip of spring steel with a cast lead head.
  Pressing its finger-piece brings the strip down on a felt-covered rest; the
  strip then swings freely with its resting position **above** the strings.
  Hold the key for a trill; let go before the second stroke for a single
  note. No string has a damper. [S, the patent]
- A shallow box, about 19 × 13 in, with one round hole. [S]
  ([WMIC](https://wmic.net/zither-marxophone/))
- Melody wire from .028 in (C4) to .014 in (C6), from a general chart for
  C-tuned fretless zithers. [S]
  ([chart](https://creekdontrise.com/acoustic/autoharp/fretlesszithers.com/www.pickaway.press/fz/images/mel.jpg))
  Sounding lengths of about 0.40 m to 0.18 m, scaled from a photograph. [E]

No published hammer mass, strip dimensions or bounce rate was found.

## The bounce

The gaps between strokes, in milliseconds, on held keys [M]:

| Recording | Gaps |
|---|---|
| Marxophone | 76 77 82 82 85 95 99 109 116 118 |
| Marxophone | 84 85 88 91 96 100 103 105 111 114 |
| Marxophone, a long one | 83 83 85 91 91 94 98 99 102 104 … 117 117 123 |
| Marxophone | 74 74 68 62 59 57 52 47 44 |
| Marxophone | 85 84 84 82 77 74 70 64 57 |

Most spread out as they die, the opposite of a dropped ball. A mass on a
spring that rests a height *h* above the strings and leaves them at speed *v*
comes back after

    T/π · (π/2 + atan(h·ω/v))

which is half the spring's period while the swing is large and nears the
whole period as it dies. Fitted to the first three, with *v* falling by a
constant factor a bounce, it is within 1–4 ms, for T of 119–143 ms and 73–91 %
of the speed kept. The last two rows are the same equation with *h* under the
strings: a key pushed deeper. That reading of them is an inference; the
player's hand is not heard.

## The strings

- Inharmonicity: B ≈ 3·10⁻⁴ at D5. [M]
- Pair detuning: some 3–4 cents. [M, from one note each]
- Decay, to −60 dB: 3–5 s low down, about 1.5–2 s at 2–5 kHz, 0.6–1 s at
  8–10 kHz. [M, roughly: the room and the other strings ring too]
- The first partial is 10–15 dB under the second to fourth. On D5 the fifth
  and sixth are weak (−21 dB), as for a hammer about 0.18 along the string. [M]
- After each stroke the level jumps some 8 dB above 5 kHz and only 1–2 dB
  below 4 kHz, where the strings are still ringing. [M]

## Recordings

Used as references for measuring only; none is in the repository or the
program.

- [Marxophone demo](https://www.youtube.com/watch?v=_rY_pMbAiPQ) (solo; most of the numbers above)
- [1912 Phonoharp Celestaphone](https://www.youtube.com/watch?v=icUTCvWFah8) (the same mechanism)
- [Andy Cohen plays the Marxophone](https://www.youtube.com/watch?v=tyL5kRefsz0)
- [Marxophone, a fretless zither with bouncing hammers](https://www.youtube.com/watch?v=dc9kmL_0GLQ)
- [Marxophone demo, with speech](https://www.youtube.com/watch?v=bbrDH1pVKcs)
