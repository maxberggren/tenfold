#pragma once

// The Chords part's engine: the harmony (which notes a degree and a colour
// make in the current key, and how to voice them so one chord flows into
// the next), the sounds, and the tempo-locked gates that give a held
// chord its rhythm. Included only by chords.cpp.
//
// Everything a chord is travels in its Command as scale degrees and
// choices, never pitches: the engine works out the notes at the moment it
// plays, from the key of that moment and the voicing of the chord before,
// so a loop follows a key change and still voice-leads.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "brass.h"
#include "cello.h"
#include "choir.h"
#include "cleanguitar.h"
#include "dx7.h"
#include "drive.h"
#include "clavinet.h"
#include "mallets.h"
#include "dsp.h"
#include "electro.h"
#include "feltpiano.h"
#include "nylonguitar.h"
#include "acoustic.h"
#include "part.h"
#include "wurlitzer.h"

namespace tf::chords {

// --- the vocabulary ---------------------------------------------------------

// What the rows of the pad and the rows of the keyboard choose: how much of
// the harmony a chord carries, from bare to lush.
enum Colour : int { Power, Sus, Triad, Add9, Seventh, ColourCount };
inline const char *colourName(int c) {
    static const char *n[] = {"5", "SUS", "TRIAD", "ADD9", "7TH"};
    return n[std::clamp(c, 0, ColourCount - 1)];
}

// New sounds go on the end: songs, clips and the tutorial store indices.
enum Style : int {
    Pad,
    Trance,
    Organ,
    Piano,
    Pluck,
    Pump,
    Keys,
    Strings,
    Dub,
    Guitar,
    Accordion,
    Kalimba,
    Gamelan,
    Steel,
    Sitar,
    Chamber,
    Nylon,
    Felt,
    Choir,
    Clean,
    Brass,
    FmEp,
    Acoustic,
    Drive,
    Wurli,
    Clav,
    Vibes,
    StyleCount
};

enum Pattern : int { Hold, Offbeat, Eighths, Tresillo, Charleston, TranceGate, Sixteenths, Wub, PatternCount };

// How a chord sounds. Saw styles are unison sawtooths through a ladder;
// the organ is a drawbar wavetable with percussion and a key click; the
// piano is two-operator FM with a hammer; the electric piano is FM with a
// tine's bell on the attack and a pickup's bark; the string machine is
// phase-locked octave saws (a divide-down organ's) through one low-pass; the
// guitar is a plucked string (Karplus-Strong) per note. Beyond the dance
// floor: the accordion is free reeds a note, beating against each other and
// breathing with the bellows; the kalimba and the gamelan are struck tines
// and bars, their partials out of the harmonic series as metal's are, and
// they play the chord one tine or bar at a time, interlocking, as their
// players do; the pedal steel is strings that swell in under a volume pedal,
// slide on a bar and bend with the pedals; the sitar is a string buzzing on
// its curved bridge, bent by pressing, with strings tuned to the key ringing
// in sympathy.
struct StyleDef {
    const char *name;
    const char *blurb;
    enum Osc : uint8_t {
        Saw,
        OrganOsc,
        PianoOsc,
        TineOsc,
        StringOsc,
        PluckedOsc,
        ReedOsc,
        KalimbaOsc,
        GamelanOsc,
        SteelOsc,
        SitarOsc,
        ChamberOsc,
        NylonOsc,
        FeltOsc,
        ChoirOsc,
        CleanOsc,
        BrassOsc,
        FmEpOsc,
        AcousticOsc,
        DriveOsc,
        WurliOsc,
        ClavOsc,
        VibesOsc
    } osc;
    int unison;       // saws per note (the organ and the piano: two copies, one each side)
    float detune;     // cents to the outermost saw
    float a, d, s, r; // amplitude envelope, seconds (decay and release are time constants)
    float cutoff;     // 0..1, octaves above 60 Hz over 8.1
    float envAmt, envDecay, res;
    bool retrig = false; // gate hits strike the envelope (stabs) rather than chop the sound
    bool spread = false; // open (drop-2) voicings, with the root doubled underneath
    float glide;      // seconds for the voices to move to a new chord
    float centre;     // MIDI pitch the voicing gravitates to
    float gain;
    float pump = 0;   // depth of its own tempo-locked sidechain, 0 for none
    float strum = 0;  // seconds between notes of a fresh chord, low to high
    float width;      // stereo spread of the unison, 0..1
    int pattern;      // the rhythm it comes with
    // An effect the style's voices share, one stereo unit on its own bus,
    // so it costs the same for one chord as for ten: the string machine's
    // ensemble chorus, the dub stab's echo, the sitar's sympathetic strings,
    // the pedal steel's clean amp and its spring.
    enum Bus : uint8_t { Dry, Ensemble, Echo, Comp, Tarab, Spring, Chamber, NylonBody, FeltBoard, ChoirHall, CleanAmp, Brass, FmDac, AcousticBody, DriveRig, WurliAmp, ClavRig } bus = Dry;
    // It keeps its own low end (the steel's low strings, the gamelan's
    // jegogan, the kalimba's box): it goes through a gentler high-pass than
    // the page's, which leaves everything under 140 Hz to the bass.
    bool deep = false;
};
constexpr int kBuses = StyleDef::ClavRig + 1;

// The sounds. Levels are matched by ear-proxy (RMS of a held
// progression through the studio), stabs a little lower for their peaks.
inline const StyleDef &styleDef(int s) {
    static const StyleDef defs[StyleCount] = {
        // Seven saws a note, slow to swell and slow to fade, open voicings
        // with the root underneath, gliding from chord to chord.
        {.name = "PAD", .blurb = "big supersaw pad", .osc = StyleDef::Saw, .unison = 7, .detune = 26.0f,
         .a = 0.28f, .d = 1.2f, .s = 0.85f, .r = 0.45f, .cutoff = 0.70f, .envAmt = 0.10f, .envDecay = 0.6f,
         .res = 0.12f, .spread = true, .glide = 0.045f, .centre = 62.0f, .gain = 0.36f,
         .width = 1.0f, .pattern = Hold},
        // Brighter and instant, voiced higher, made for its sixteenth gate.
        {.name = "TRANCE", .blurb = "gated supersaw", .osc = StyleDef::Saw, .unison = 7, .detune = 20.0f,
         .a = 0.004f, .d = 0.4f, .s = 0.9f, .r = 0.09f, .cutoff = 0.76f, .envAmt = 0.14f, .envDecay = 0.25f,
         .res = 0.18f, .glide = 0.018f, .centre = 66.0f, .gain = 0.42f, .width = 0.85f,
         .pattern = TranceGate},
        // Drawbars, percussion and click, a quick decay: struck on every hit.
        {.name = "ORGAN", .blurb = "house organ stabs", .osc = StyleDef::OrganOsc, .unison = 2, .detune = 5.0f,
         .a = 0.003f, .d = 0.5f, .s = 0.42f, .r = 0.05f, .cutoff = 0.80f, .envAmt = 0.12f, .envDecay = 0.15f,
         .res = 0.05f, .retrig = true, .glide = 0.02f, .centre = 64.0f, .gain = 0.38f, .width = 0.5f,
         .pattern = Offbeat},
        // Hammered FM that rings down, a little strum from the bottom up.
        {.name = "PIANO", .blurb = "house piano", .osc = StyleDef::PianoOsc, .unison = 2, .detune = 4.0f,
         .a = 0.0015f, .d = 2.4f, .s = 0.0f, .r = 0.22f, .cutoff = 0.88f, .envAmt = 0.10f, .envDecay = 0.45f,
         .res = 0.05f, .retrig = true, .glide = 0.02f, .centre = 63.0f, .gain = 0.25f, .strum = 0.007f,
         .width = 0.6f, .pattern = Charleston},
        // Five saws with a snapping filter and no sustain.
        {.name = "PLUCK", .blurb = "supersaw pluck", .osc = StyleDef::Saw, .unison = 5, .detune = 16.0f,
         .a = 0.001f, .d = 0.55f, .s = 0.0f, .r = 0.25f, .cutoff = 0.36f, .envAmt = 0.62f, .envDecay = 0.2f,
         .res = 0.22f, .retrig = true, .glide = 0.02f, .centre = 67.0f, .gain = 0.4f, .strum = 0.004f,
         .width = 0.8f, .pattern = Tresillo},
        // Four saws through a resonant ladder held low (the twist opens it),
        // ducking itself on every beat.
        {.name = "PUMP", .blurb = "filtered, sidechained", .osc = StyleDef::Saw, .unison = 4, .detune = 13.0f,
         .a = 0.012f, .d = 0.5f, .s = 0.92f, .r = 0.22f, .cutoff = 0.56f, .envAmt = 0.12f, .envDecay = 0.4f,
         .res = 0.42f, .glide = 0.025f, .centre = 60.0f, .gain = 0.44f, .pump = 0.82f,
         .width = 0.7f, .pattern = Hold},
        // An electric piano: FM tine and bark that mellows as it rings, a
        // bell on the attack, a slow stereo tremolo; held, low and warm, for
        // neo-soul, lo-fi and deep house.
        {.name = "KEYS", .blurb = "electric piano, tremolo", .osc = StyleDef::TineOsc, .unison = 2, .detune = 3.0f,
         .a = 0.002f, .d = 3.2f, .s = 0.12f, .r = 0.3f, .cutoff = 0.66f, .envAmt = 0.08f, .envDecay = 0.5f,
         .res = 0.05f, .retrig = true, .glide = 0.02f, .centre = 60.0f, .gain = 0.21f, .width = 0.35f,
         .pattern = Hold},
        // A string machine: octave saws locked in phase, swelling slowly
        // through a string section's EQ (thin underneath, a bite around
        // 1.6 kHz) and an ensemble chorus; close voicings up high that
        // glide. Synthwave, the seventies and eighties, ambient.
        {.name = "STRINGS", .blurb = "string machine, ensemble", .osc = StyleDef::StringOsc, .unison = 1,
         .detune = 0.0f, .a = 0.45f, .d = 1.5f, .s = 0.9f, .r = 0.8f, .cutoff = 0.85f, .envAmt = 0.03f,
         .envDecay = 0.8f, .res = 0.0f, .glide = 0.06f, .centre = 67.0f, .gain = 0.155f,
         .width = 1.0f, .pattern = Hold, .bus = StyleDef::Ensemble},
        // A dub-techno stab: two saws through a resonant ladder that snaps
        // shut, open voicings with the root under them, into a dotted-eighth
        // echo whose repeats grow darker and thinner and smear into space.
        {.name = "DUB", .blurb = "chord stab into echo", .osc = StyleDef::Saw, .unison = 2, .detune = 7.0f,
         .a = 0.002f, .d = 0.24f, .s = 0.0f, .r = 0.12f, .cutoff = 0.4f, .envAmt = 0.34f, .envDecay = 0.11f,
         .res = 0.4f, .retrig = true, .spread = true, .glide = 0.02f, .centre = 61.0f, .gain = 0.56f,
         .width = 0.4f, .pattern = Offbeat, .bus = StyleDef::Echo},
        // A clean funk guitar: a plucked string per note through a single
        // coil's pickup, strummed down and up a few milliseconds apart,
        // palm-muted as the gate shortens and dead (a pitchless chk) on
        // about half the ghost strokes between the beats, squashed by a
        // compressor and rounded by a cabinet.
        {.name = "GUITAR", .blurb = "funk guitar, strummed", .osc = StyleDef::PluckedOsc, .unison = 1,
         .detune = 0.0f, .a = 0.0008f, .d = 1.0f, .s = 1.0f, .r = 0.035f, .cutoff = 0.95f, .envAmt = 0.0f,
         .envDecay = 0.2f, .res = 0.05f, .retrig = true, .glide = 0.01f, .centre = 66.0f, .gain = 0.67f,
         .strum = 0.0045f, .width = 0.8f, .pattern = Sixteenths, .bus = StyleDef::Comp},
        // A musette accordion (Paris waltzes, cumbia, tango): free reeds a
        // note, in the musette three of them, one in tune, one a little
        // sharp and one as flat, so each note shimmers at a few beats a
        // second. The voicing keys are its register switches: below the
        // middle, bassoon and clarinet (a reed an octave down, no beating);
        // above it, the musette with a piccolo reed an octave up. Each reed
        // speaks a moment late and a little flat, with air and the valve's
        // knock; the bellows are the pressure, louder and brighter. On the
        // offbeat, the 3·3·2, the Charleston and the triplet wub its left
        // hand plays the Stradella buttons, the bass (root and fifth by
        // turns) on the accents and the chord between, while the right hand
        // holds the chord softly over them (forward under a firm press):
        // polka, cumbia and tango, and a waltz a beat; on the other gates
        // the bellows shake.
        {.name = "ACCORDION", .blurb = "musette, Stradella bass", .osc = StyleDef::ReedOsc, .unison = 1,
         .detune = 0.0f, .a = 0.05f, .d = 1.5f, .s = 0.9f, .r = 0.07f, .cutoff = 0.68f, .envAmt = 0.05f,
         .envDecay = 0.3f, .res = 0.0f, .glide = 0.006f, .centre = 63.0f, .gain = 0.275f,
         .width = 0.8f, .pattern = Hold},
        // A kalimba, the thumb piano of the mbira's family: each tine a sine
        // with its two bending modes far above (6.3 and 17.6 times, gone in
        // a few milliseconds, the lower one as loud as the tine for the
        // first three), struck 13 cents sharp, with the nail's tick (a flat
        // finger plays with the thumb's soft pad instead), in a small box
        // that sings at 250 Hz and 1.1 kHz and knocks low and hollow at
        // 150 Hz under each pluck, with bottle caps that rattle at the crest
        // of each swing of a tine just plucked hard enough to lift them
        // (pressing harder loosens them). Played as it is played: on each
        // hit of the gate one thumb plucks one tine, the thumbs taking turns,
        // the left walking up its side and the right down its own (with the
        // long tine of the root under the chord), each stopping the tine it
        // plucked last, so a held chord becomes an interlocking figure of
        // single notes.
        {.name = "KALIMBA", .blurb = "thumb piano, two thumbs", .osc = StyleDef::KalimbaOsc, .unison = 1,
         .detune = 0.0f, .a = 0.0008f, .d = 1.0f, .s = 1.0f, .r = 0.9f, .cutoff = 0.98f, .envAmt = 0.0f,
         .envDecay = 0.2f, .res = 0.0f, .retrig = true, .glide = 0.01f, .centre = 70.0f, .gain = 0.335f,
         .strum = 0.03f, .width = 0.7f, .pattern = Eighths, .deep = true},
        // A Balinese gamelan: every note two bronze bars, tuned a few hertz
        // apart (the ombak, the beating that makes a gamelan shimmer); each
        // bar with its partials at 2.76, 5.4, 8.9 and 13 times, the high
        // ones dying first, over a resonator tube that swells the
        // fundamental in. It plays kotekan, two players interlocking, polos
        // on the left and sangsih on the right, each damping the bar it
        // struck last as it strikes the next: on its sixteenths nyog cag
        // (the sangsih anticipating the polos a step higher, one line
        // moving every sixteenth), on the triplet gate norot (each tone of
        // the chord alternated with the note above it); under them the
        // jegogan, the big bar on the chord's root, on its first stroke and
        // every bar. Let go mid-figure, the players end together on the
        // next stroke, harder, and damp it at once: the angsel.
        {.name = "GAMELAN", .blurb = "bronze, kotekan, angsel", .osc = StyleDef::GamelanOsc, .unison = 1,
         .detune = 0.0f, .a = 0.0006f, .d = 1.0f, .s = 1.0f, .r = 0.6f, .cutoff = 0.96f, .envAmt = 0.0f,
         .envDecay = 0.2f, .res = 0.0f, .retrig = true, .glide = 0.01f, .centre = 67.0f, .gain = 0.425f,
         .strum = 0.028f, .width = 0.75f, .pattern = Sixteenths, .deep = true},
        // A pedal steel guitar (country ballads, Hawaiian, slowcore): steel
        // strings, with a low string on the chord's root under them (where
        // an E9 neck's low strings lie), picked dark with the volume pedal
        // down and swelled in
        // (slowly under a light touch, quickly under a firm one), so a chord
        // blooms without a pick's edge, and sustaining for many seconds
        // through a gentle sustainer; the bar slides from the last chord's
        // notes to the new ones; pressing harder pushes the B pedal (the
        // third up to the fourth) and then the A pedal (the fifth up to the
        // sixth), easing off resolves them (the steel's cry); a flat finger
        // pulls the knee lever that lowers the root to the note under it; a
        // held chord grows the bar's vibrato as soon as it has swelled in.
        // All through a clean amp voiced warm, with its spring reverb.
        {.name = "STEEL", .blurb = "pedal steel, swells, bends", .osc = StyleDef::SteelOsc, .unison = 1,
         .detune = 0.0f, .a = 0.16f, .d = 1.0f, .s = 1.0f, .r = 0.6f, .cutoff = 0.92f, .envAmt = 0.0f,
         .envDecay = 0.2f, .res = 0.0f, .glide = 0.075f, .centre = 64.0f, .gain = 0.88f,
         .strum = 0.012f, .width = 1.0f, .pattern = Hold, .bus = StyleDef::Spring, .deep = true},
        // A sitar: a steel string per note buzzing on the jawari, the wide
        // curved bridge that shortens the string as it swings onto it, so
        // the note blooms with a buzz that sweeps down through its overtones
        // over two or three seconds and keeps buzzing for many more; raked
        // from the bottom with the mizrab, the chikari drone strings struck
        // after it; pressing harder pulls the top string up to the next note
        // of the key (the meend); and under it a row of sympathetic strings
        // tuned to the key's scale, ringing on. On a gate it plays jhala:
        // quick rakes on the accents, each stopping the last one's ring, and
        // the chikari struck as hard between them.
        {.name = "SITAR", .blurb = "jawari, meend, jhala", .osc = StyleDef::SitarOsc, .unison = 1,
         .detune = 0.0f, .a = 0.0008f, .d = 1.0f, .s = 1.0f, .r = 0.5f, .cutoff = 0.84f, .envAmt = 0.0f,
         .envDecay = 0.2f, .res = 0.0f, .retrig = true, .glide = 0.01f, .centre = 64.0f, .gain = 0.41f,
         .strum = 0.024f, .width = 0.6f, .pattern = Hold, .bus = StyleDef::Tarab},
        // Warm chamber strings: an intimate bowed string section (cello bass
        // with viola and violin inner voices), two staggered players per note
        // with independent slow intonation drift and delayed vibrato, through
        // shared woody cello/viola/violin body resonances and a warm wooden
        // recital hall. Swells organically from hushed sul tasto to lush
        // fortissimo under pressure; glides smoothly between voicings.
        {.name = "CHAMBER", .blurb = "warm bowed chamber strings", .osc = StyleDef::ChamberOsc, .unison = 1,
         .detune = 0.0f, .a = 0.095f, .d = 1.0f, .s = 1.0f, .r = 0.65f, .cutoff = 0.96f, .envAmt = 0.0f,
         .envDecay = 0.4f, .res = 0.0f, .spread = true, .glide = 0.075f, .centre = 59.0f,
         .gain = 0.74f, .width = 0.85f, .pattern = Hold, .bus = StyleDef::Chamber, .deep = true},
        // A classical nylon acoustic guitar: dual-polarisation nylon strings
        // with warm viscoelastic damping, pluck-position comb filtering from
        // soft soundhole fingerpad (pp) to crisp bridge fingernail (ff), a
        // cedar/spruce hollow body (Helmholtz A0 ~99 Hz, T(1,1) ~204 Hz,
        // dipole wood modes), open-string sympathetic resonance, and human
        // strummed/fingerpicked timing across a warm bass root and chord.
        {.name = "NYLON", .blurb = "warm fingerpicked nylon acoustic guitar", .osc = StyleDef::NylonOsc, .unison = 1,
         .detune = 0.0f, .a = 0.0006f, .d = 1.0f, .s = 1.0f, .r = 0.32f, .cutoff = 0.96f, .envAmt = 0.0f,
         .envDecay = 0.2f, .res = 0.0f, .retrig = true, .glide = 0.01f, .centre = 61.0f, .gain = 2.10f,
         .strum = 0.022f, .width = 0.94f, .pattern = Hold, .bus = StyleDef::NylonBody, .deep = true},
        // An intimate felt upright piano: coupled inharmonic unison strings
        // struck through a soft woollen muffler rail, into a spruce soundboard
        // and key-tuned sympathetic strings. Pressure drives hammer velocity
        // and sustain bloom; vertical position shapes felt intimacy vs open lid.
        {.name = "FELT", .blurb = "intimate felt piano, warm hammers", .osc = StyleDef::FeltOsc, .unison = 1,
         .detune = 0.0f, .a = 0.001f, .d = 1.0f, .s = 1.0f, .r = 0.45f, .cutoff = 0.94f, .envAmt = 0.0f,
         .envDecay = 0.2f, .res = 0.0f, .retrig = true, .glide = 0.01f, .centre = 62.0f, .gain = 2.32f,
         .strum = 0.007f, .width = 0.85f, .pattern = Hold, .bus = StyleDef::FeltBoard, .deep = true},
        // Human SATB choir pad: glottal-pulse + breath-aspiration excitation
        // through pitch-tracked 5-formant SATB vocal tracts (bass/tenor/alto/
        // soprano, never chipmunked), three micro-detuned singers per chord
        // voice with independent delayed vibrato and breath bloom, into a
        // warm stereo cathedral hall. Pressure, filter and within-row Y morph
        // smoothly across Mmm/Ooh -> Oh -> Aah -> angelic Eh bloom.
        {.name = "CHOIR", .blurb = "lush SATB human choir pad", .osc = StyleDef::ChoirOsc, .unison = 1,
         .detune = 0.0f, .a = 0.130f, .d = 1.0f, .s = 1.0f, .r = 0.72f, .cutoff = 0.96f, .envAmt = 0.0f,
         .envDecay = 0.4f, .res = 0.0f, .spread = true, .glide = 0.065f, .centre = 60.0f,
         .gain = 0.99f, .width = 0.90f, .pattern = Hold, .bus = StyleDef::ChoirHall, .deep = true},
        // Shimmering clean chorus electric guitar (JC-120 / Fender Twin Reverb):
        // nickel-wound steel strings through a glassy Strat neck+middle single-coil
        // pickup comb, clean tube preamp & 2x12 cabinet, and mono-safe stereo BBD
        // dimension chorus. Soft touch plays warm neo-soul thumb chords; firm press
        // blooms into chimey edge-of-breakup sparkle; Y/Filter sweeps tone & chorus.
        {.name = "CLEAN", .blurb = "shimmering chorus clean electric guitar", .osc = StyleDef::CleanOsc, .unison = 1,
         .detune = 0.0f, .a = 0.0006f, .d = 1.0f, .s = 1.0f, .r = 0.36f, .cutoff = 0.96f, .envAmt = 0.0f,
         .envDecay = 0.2f, .res = 0.0f, .retrig = true, .glide = 0.01f, .centre = 61.0f, .gain = 2.04f,
         .strum = 0.019f, .width = 0.86f, .pattern = Hold, .bus = StyleDef::CleanAmp, .deep = true},
        // Warm brass ensemble: French horns in the lower/mid voices blended
        // with warm trombones and flugelhorns above, two staggered players per
        // note with slow micro-detune and centered low end in a warm concert
        // hall. Pressure swells dramatically from soft velvet horn pad to
        // majestic golden brass bloom; twist opens/closes mute warmth.
        {.name = "BRASS", .blurb = "warm French horn & brass swells", .osc = StyleDef::BrassOsc, .unison = 1,
         .detune = 0.0f, .a = 0.092f, .d = 1.0f, .s = 1.0f, .r = 0.58f, .cutoff = 0.96f, .envAmt = 0.0f,
         .envDecay = 0.4f, .res = 0.0f, .spread = true, .glide = 0.065f, .centre = 58.0f,
         .gain = 0.92f, .width = 0.85f, .pattern = Hold, .bus = StyleDef::Brass, .deep = true},
        // A Yamaha DX7 playing its factory E.PIANO 1 (ROM1A voice 11,
        // algorithm 5; dx7.h): three two-operator stacks, the 14:1 tine bell
        // over OP1, the 1:1 bark, the feedback stack's warm low partials, the
        // carriers detuned +3/0/-7 into the chorus. How hard the chord lands
        // is the DX7's key velocity, so it is the modulation index: soft is a
        // round sine-like Rhodes, hard barks and dings. The twist turns the
        // modulators' output levels (brilliance). Each note is struck the way
        // a keyboardist's hand lands, a few milliseconds bottom to top, and
        // sustains while held, decaying through the DX7's own envelopes;
        // every note goes through the DX7's 12-bit floating DAC.
        {.name = "FM EP", .blurb = "DX7 FM electric piano, tine & bell", .osc = StyleDef::FmEpOsc, .unison = 1,
         .detune = 0.0f, .a = 0.0006f, .d = 1.0f, .s = 1.0f, .r = 1.2f, .cutoff = 0.96f, .envAmt = 0.0f,
         .envDecay = 0.2f, .res = 0.0f, .retrig = true, .spread = true, .glide = 0.01f, .centre = 62.0f, .gain = 0.31f,
         .strum = 0.0035f, .width = 0.45f, .pattern = Hold, .bus = StyleDef::FmDac, .deep = true},
        // A dreadnought steel-string acoustic, strummed with a pick: six
        // phosphor-bronze strings in real chord shapes (open chords, barres,
        // a capo up the register), each a stiff two-polarisation waveguide,
        // struck in turn down from the bass or up from the treble on the
        // gate's grid, chucks on the backbeat for a short gate, through a
        // dreadnought body (A0 ~100 Hz, top ~200 Hz) and two mics.
        {.name = "ACOUSTIC", .blurb = "strummed steel-string dreadnought", .osc = StyleDef::AcousticOsc, .unison = 1,
         .detune = 0.0f, .a = 0.0005f, .d = 1.0f, .s = 1.0f, .r = 0.9f, .cutoff = 1.06f, .envAmt = 0.0f,
         .envDecay = 0.2f, .res = 0.0f, .retrig = true, .glide = 0.01f, .centre = 60.0f, .gain = 4.4f,
         .strum = 0.0058f, .width = 0.8f, .pattern = Eighths, .bus = StyleDef::AcousticBody, .deep = true},
        // High-gain rhythm guitar: steel strings picked hard near the bridge
        // into a bridge humbucker, a boosted three-stage tube preamp and a
        // closed 4x12, double-tracked and panned hard left and right. The 5
        // row plays power chords, the others E-shape barre chords with the
        // volume knob rolled back; a shorter gate palm-mutes into chugs.
        {.name = "DRIVE", .blurb = "high-gain double-tracked rhythm guitar", .osc = StyleDef::DriveOsc, .unison = 1,
         .detune = 0.0f, .a = 0.0006f, .d = 1.0f, .s = 1.0f, .r = 0.08f, .cutoff = 0.96f, .envAmt = 0.0f,
         .envDecay = 0.2f, .res = 0.0f, .retrig = true, .glide = 0.01f, .centre = 52.0f, .gain = 1.0f,
         .strum = 0.0065f, .width = 1.0f, .pattern = Hold, .bus = StyleDef::DriveRig, .deep = true},
        // Wurlitzer 200A: felt hammers on steel reeds read by an electrostatic
        // pickup, through its small preamp, LDR tremolo and oval speakers.
        // Pressure is the hammer's velocity (a soft touch near-sine, a hard
        // one the reed's bark), Y within the row the tremolo's depth, twist
        // how hard the amp is pushed and how bright the speakers are heard.
        {.name = "WURLI", .blurb = "Wurlitzer 200A, reed bark and tremolo", .osc = StyleDef::WurliOsc, .unison = 1,
         .detune = 0.0f, .a = 0.0005f, .d = 1.0f, .s = 1.0f, .r = 0.08f, .cutoff = 0.96f, .envAmt = 0.0f,
         .envDecay = 0.2f, .res = 0.0f, .retrig = true, .glide = 0.01f, .centre = 60.0f, .gain = 3.3f,
         .strum = 0.005f, .width = 0.4f, .pattern = Hold, .bus = StyleDef::WurliAmp, .deep = true},
        // Hohner Clavinet D6: tangent-struck steel strings with yarn damping,
        // two single-coil pickups. Pressure is the tangent's velocity (level
        // and brightness) and, pressed further, the bend of a key leaned
        // on; Y within the row the pickup switches (neck, both, bridge, out
        // of phase); twist the tone rockers from Soft to Brilliant. Every
        // release has the string's snap off the tangent: funk staccato.
        {.name = "CLAV", .blurb = "Clavinet D6, funky tangent-struck strings", .osc = StyleDef::ClavOsc, .unison = 1,
         .detune = 0.0f, .a = 0.0005f, .d = 1.0f, .s = 1.0f, .r = 0.03f, .cutoff = 0.96f, .envAmt = 0.0f,
         .envDecay = 0.2f, .res = 0.0f, .retrig = true, .glide = 0.01f, .centre = 62.0f, .gain = 1.45f,
         .strum = 0.004f, .width = 0.5f, .pattern = Hold, .bus = StyleDef::ClavRig, .deep = true},
        // The jazz vibraphone, four mallets on aluminium bars tuned 1:4:10,
        // each over its tube (see src/mallets.h). A chord is struck (the
        // mallets a few ms apart) and rings while it is held, the pedal
        // down; let go and the damper bar stops it. Pressure is the stroke,
        // height in the row the mallets (soft yarn low, hard cord high),
        // the twist the motor: turned fully down the discs stand open and
        // still, up from there the tremolo runs from slow ballad to fast.
        {.name = "VIBES", .blurb = "jazz vibraphone, motor and pedal", .osc = StyleDef::VibesOsc, .unison = 1,
         .detune = 0.0f, .a = 0.0006f, .d = 1.0f, .s = 1.0f, .r = 0.25f, .cutoff = 0.96f, .envAmt = 0.0f,
         .envDecay = 0.2f, .res = 0.0f, .retrig = true, .glide = 0.01f, .centre = 68.0f, .gain = 0.3f,
         .strum = 0.008f, .width = 0.8f, .pattern = Hold, .deep = true},
    };
    return defs[std::clamp(s, 0, StyleCount - 1)];
}

// A rhythm for a held chord, one bar long: '.' rest, 'x' a hit, 'X' an
// accented hit. Hits last up to two steps, scaled by the gate length.
struct GateDef {
    const char *name;
    int steps;
    const char *hits;
    bool smooth; // a swell per hit (the future-bass wub) rather than a hard gate
};

inline const GateDef &gateDef(int p) {
    static const GateDef defs[PatternCount] = {
        {"HOLD", 16, "................", false},
        {"OFFBEAT", 16, "..x...x...x...x.", false},
        {"8THS", 16, "X.x.X.x.X.x.X.x.", false},
        {"3·3·2", 16, "X..x..x.X..x..x.", false},
        {"CHARLESTON", 16, "X.....x.X.....x.", false},
        {"TRANCE", 16, "X.xx.xx.X.xx.xx.", false},
        {"16THS", 16, "XxxxXxxxXxxxXxxx", false},
        {"WUB", 12, "XxxXxxXxxXxx", true},
    };
    return defs[std::clamp(p, 0, PatternCount - 1)];
}

// Command layout. On: i[0] degree, i[1] colour, i[2] style, i[3] register
// (voicing steps up or down); f[0] velocity, f[1] pressure, f[2] big (a
// flat finger: octave doublings), f[3] filter (0..1, 0.5 the sound's own).
// Move: i[1] colour, i[3] register, f[1] pressure, f[2] big, f[3] filter.
// A chord carries its sound, so a loop keeps the sound it was played with,
// and its filter, so a sweep loops too.
//
// Rhythm belongs to the sound: each style keeps its own gate (pattern,
// length, swing), so an organ loop goes on stabbing the offbeat while a pad
// is played over it, and changing the organ's gate changes the loop's too.
// These are page settings, not performance, and never go into clips.
// Param: i[0] one of these, i[1] the style, f[0] the value.
enum ParamId : int {
    ParamPattern = 0, // a style's gate pattern
    ParamOverride,    // a held rail: this pattern over every sound while it is down (−1 none)
    ParamRate,        // extra rail fingers: every gate twice or four times as fast
    ParamLength,      // a style's gate length, 0..1
    ParamSwing,       // a style's swing, 0..0.4 of a sixteenth
};

// What the engine publishes for the page.
namespace pub {
constexpr int LaneStride = 16; // live lane at 0, replayed lane at 16
constexpr int Degree = 0, Colour = 1, Style = 2, Level = 3, Notes = 4, NoteCount = 10, Sounding = 11, Register = 12,
              Filter = 13;
constexpr int Rate = 46, Pump = 47;
constexpr int Columns = 48;  // per lane 8 apart: how loud each degree is sounding
constexpr int Pattern = 64;  // per style: the pattern sounding (override included)
constexpr int Gate = 96;     // per style: the gate's level now (moved past the patterns when the sounds outgrew 32..45)
static_assert(Pattern + StyleCount <= Gate && Gate + StyleCount <= kPartData);
}

// Lanes of play: the live one, then one per layer of the playing loop (each
// layer's chords are held and sound on their own, so a chord layered over
// the loop never cuts the loop's off). The page is shown two: the live
// lane, and the loop's chord of the moment as kReplayLane.
constexpr int kLiveLane = 0, kReplayLane = 1, kLanes = 1 + kClipLayers, kPubLanes = 2;
// The id of the page's carry-on markers: never a chord's (those count up
// from 1 and wrap below it).
constexpr int kCarryOnId = 0xFFFFF0;
inline int laneOf(int id) { return isReplay(id) ? kReplayLane + replayLayer(id) : kLiveLane; }

// --- harmony ----------------------------------------------------------------

// A chord as degrees of the key, root first.
struct Shape {
    int count = 0;
    int tones[4] = {};
};

inline double interval(const Tuning &t, int d, int k) { return t.degreeSemis(d + k) - t.degreeSemis(d); }

// The step above degree d whose interval comes closest to target semitones:
// the same code finds a third in a seven-note mode, a pentatonic scale or
// the overtone row.
inline int nearestStep(const Tuning &t, int d, double target) {
    int best = 1;
    double err = 1e9;
    for (int k = 1; k < 2 * t.degreesPerOctave(); ++k) {
        const double e = std::fabs(interval(t, d, k) - target);
        if (e < err - 1e-6) {
            err = e;
            best = k;
        }
    }
    return best;
}

// Insertion sort for the handful of notes in a chord (std::sort trips the
// compiler's bounds checks on arrays this small).
template <typename T>
void sortSmall(T *a, int n) {
    for (int i = 1; i < n; ++i)
        for (int j = i; j > 0 && a[j] < a[j - 1]; --j)
            std::swap(a[j], a[j - 1]);
}

inline bool near(double a, double b) { return std::fabs(a - b) < 0.3; }

// The degrees a colour makes on a degree of the current key. Everything
// stays in the key; the only choices are the ones a producer would make
// anyway: no diminished fifth in a plain chord (it becomes the seventh,
// the soft shell of a half-diminished chord), no minor ninth over the root
// (it becomes the eleventh), and a sus that clashes swaps sides.
inline Shape shapeOf(const Tuning &t, int degree, int colour) {
    const int n = t.degreesPerOctave();
    const int third = nearestStep(t, degree, 3.5), fifth = nearestStep(t, degree, 7.0);
    const int seventh = nearestStep(t, degree, 10.5), second = nearestStep(t, degree, 2.0);
    const int fourth = nearestStep(t, degree, 5.0);
    const bool dimFifth = near(interval(t, degree, fifth), 6.0);
    const int top = dimFifth ? seventh : fifth; // a plain chord's upper tone
    // The colour tone above the octave: the ninth unless it is a minor
    // ninth, then the eleventh.
    const int ninth = (near(interval(t, degree, second), 1.0) ? fourth : second) + n;
    Shape s;
    switch (colour) {
    case Power: {
        // A fifth and the octave; a degree without a perfect fifth takes its
        // fourth, which still rings like a power chord.
        const int f = dimFifth ? fourth : fifth;
        s.count = 3;
        s.tones[0] = degree, s.tones[1] = degree + f, s.tones[2] = degree + n;
        return s;
    }
    case Sus:
        if (near(interval(t, degree, fourth), 5.0) && !dimFifth)
            s.count = 3, s.tones[0] = degree, s.tones[1] = degree + fourth, s.tones[2] = degree + fifth;
        else if (near(interval(t, degree, fourth), 5.0))
            s.count = 3, s.tones[0] = degree, s.tones[1] = degree + fourth, s.tones[2] = degree + seventh;
        else if (near(interval(t, degree, second), 2.0))
            s.count = 3, s.tones[0] = degree, s.tones[1] = degree + second, s.tones[2] = degree + top;
        else
            s.count = 3, s.tones[0] = degree, s.tones[1] = degree + third, s.tones[2] = degree + top;
        return s;
    case Add9:
        s.count = 4, s.tones[0] = degree, s.tones[1] = degree + third, s.tones[2] = degree + top,
        s.tones[3] = degree + ninth;
        return s;
    case Seventh:
        s.count = 4, s.tones[0] = degree, s.tones[1] = degree + third, s.tones[2] = degree + fifth,
        s.tones[3] = degree + seventh;
        return s;
    case Triad:
    default:
        s.count = 3, s.tones[0] = degree, s.tones[1] = degree + third, s.tones[2] = degree + top;
        return s;
    }
}

// The notes of a chord as MIDI pitches, lowest first.
struct Voicing {
    int count = 0;
    float notes[4] = {};
    // For the sounds that bend (see Engine::bends): how far up each note's
    // next note of the key lies, in semitones (the sitar's meend, the
    // gamelan's norot); how far the pedal steel's pedals raise it (the third
    // to the fourth, the fifth to the sixth; nothing for the others) and
    // which pedal does (1 the B pedal on the third, 2 the A pedal on the
    // fifth); and how far its knee lever lowers the root, to the note of the
    // key under it (negative; nothing for the others).
    float lift[4] = {};
    float pedal[4] = {};
    uint8_t pedalOf[4] = {};
    float lower[4] = {};
    // DRIVE's fifth string: the fifth an octave up in its barre shapes (0: none).
    float driveTop = 0;
};

// Picks the voicing of a chord: every inversion in every octave, close or
// open, scored by how far the voices move from the last chord (the smaller,
// the smoother), how far the top voice jumps, how far the whole drifts from
// the register it should live in, and whether it stays above the bass's
// territory. Without a last chord it prefers root position at the centre.
inline Voicing voiceChord(const Tuning &t, const Shape &shape, double centre, bool spread, const Voicing *prev) {
    const double base = t.baseMidi();
    // Pitch classes, as semitones 0..12 above the key's base, root first.
    double pcs[4];
    int m = 0;
    const double rootPc = std::fmod(t.degreeSemis(shape.tones[0]) + 1200.0, 12.0);
    for (int i = 0; i < shape.count; ++i) {
        const double pc = std::fmod(t.degreeSemis(shape.tones[i]) + 1200.0, 12.0);
        bool dup = false;
        for (int j = 0; j < m; ++j)
            dup |= std::fabs(pcs[j] - pc) < 0.01;
        if (!dup)
            pcs[m++] = pc;
    }
    sortSmall(pcs, m);
    const bool power = m == 2; // root and fifth (and the octave)
    const double lo = 48.0, hi = 86.0;
    Voicing best;
    double bestCost = 1e18;
    auto consider = [&](double *notes, int count, bool rootBottom, double bias) {
        sortSmall(notes, count);
        double cost = bias;
        // Neighbouring voices a semitone apart rub; low in the chord they
        // turn to mud, so there they are as good as forbidden (an add9 puts
        // its ninth on top, a major seventh keeps its root below it).
        for (int i = 0; i + 1 < count; ++i)
            if (notes[i + 1] - notes[i] < 1.5)
                cost += notes[i] < 72.0 ? 40.0 : 4.0;
        if (notes[0] < lo)
            cost += 4.0 * (lo - notes[0]);
        if (notes[count - 1] > hi)
            cost += 4.0 * (notes[count - 1] - hi);
        double mean = 0;
        for (int i = 0; i < count; ++i)
            mean += notes[i];
        mean /= count;
        if (prev && prev->count > 0) {
            // Each voice to its nearest neighbour in the last chord, both ways
            // round, with leaps beyond a fourth costing double.
            auto move = [](double d) { return d <= 5.0 ? d : 5.0 + 2.0 * (d - 5.0); };
            for (int i = 0; i < count; ++i) {
                double d = 1e9;
                for (int j = 0; j < prev->count; ++j)
                    d = std::min(d, std::fabs(notes[i] - double(prev->notes[j])));
                cost += move(d);
            }
            for (int j = 0; j < prev->count; ++j) {
                double d = 1e9;
                for (int i = 0; i < count; ++i)
                    d = std::min(d, std::fabs(notes[i] - double(prev->notes[j])));
                cost += move(d);
            }
            cost += 0.6 * move(std::fabs(notes[count - 1] - double(prev->notes[prev->count - 1])));
            cost += 0.45 * std::fabs(mean - centre);
        } else {
            cost += 0.8 * std::fabs(mean - centre) + (rootBottom ? 0.0 : 2.5);
        }
        if (cost < bestCost) {
            bestCost = cost;
            best.count = count;
            for (int i = 0; i < count; ++i)
                best.notes[i] = float(notes[i]);
        }
    };
    for (int oct = 0; oct < 6; ++oct) {
        if (power) {
            // Root, fifth, octave; or the fifth underneath, which keeps a
            // run of power chords from leaping.
            const double r = base + rootPc + 12.0 * oct;
            const double f = base + (pcs[0] == rootPc ? pcs[1] : pcs[0]) + 12.0 * oct;
            const double fifthUp = f > r ? f : f + 12.0;
            double a[3] = {r, fifthUp, r + 12.0};
            consider(a, 3, true, 0.0);
            double b[3] = {fifthUp - 12.0, r, fifthUp};
            consider(b, 3, false, 0.0);
            continue;
        }
        for (int inv = 0; inv < m; ++inv) {
            double notes[4];
            double last = -1e9;
            for (int i = 0; i < m; ++i) {
                double p = base + pcs[(inv + i) % m] + 12.0 * oct;
                while (p <= last)
                    p += 12.0;
                notes[i] = last = p;
            }
            const bool rootBottom = std::fabs(std::fmod(notes[0] - base + 1200.0, 12.0) - rootPc) < 0.01;
            // Pads prefer open (drop-2) voicings, the second voice from the
            // top an octave down, but take a close one when it moves less.
            double close[4];
            std::copy(notes, notes + m, close);
            consider(close, m, rootBottom, spread ? 1.5 : 0.0);
            if (spread && m >= 3) {
                double open[4];
                std::copy(notes, notes + m, open);
                open[m - 2] -= 12.0;
                const bool openRoot = m - 2 == 0 ? std::fabs(std::fmod(open[0] - base + 1200.0, 12.0) - rootPc) < 0.01
                                                 : rootBottom;
                consider(open, m, openRoot, 0.0);
            }
        }
    }
    return best;
}

// DRIVE's chord shapes, as a rhythm guitarist frets them: the root on a
// low string (E2..D#3 at the middle register), the fifth and the octave
// over it, and the colour tones only above that octave, the E-shape
// barre chord (R 5 8 3 5, R 5 b7 3 5, R 5 3 5 9). The 5 row is the bare
// power chord, R 5 8. Through high gain the root-fifth-octave stack
// intermodulates into its own harmonic series; a third down low would
// beat against the root's difference tones (see drive.h).
inline Voicing driveVoicing(const Tuning &t, const Shape &shape, int colour, double rootMidi, int reg) {
    auto semis = [&](int k, bool wrap) {
        double d = t.degreeSemis(shape.tones[std::min(k, shape.count - 1)]) - t.degreeSemis(shape.tones[0]);
        if (wrap)
            d = std::fmod(d + 1200.0, 12.0);
        return d;
    };
    double r = rootMidi;
    const double want = 45.5 + 3.5 * double(std::clamp(reg, -4, 4));
    while (r > want + 6.0)
        r -= 12.0;
    while (r <= want - 6.0)
        r += 12.0;
    double n[4] = {0, 7, 12, 0};
    int count = 3;
    double fifth = 7.0;
    switch (colour) {
    case Power:
        n[1] = semis(1, true);
        break;
    case Sus:
        fifth = semis(2, true);
        n[1] = fifth, n[3] = 12.0 + semis(1, true), count = 4;
        break;
    case Add9:
        fifth = semis(2, true);
        n[1] = fifth, n[2] = 12.0 + semis(1, true), n[3] = 12.0 + std::max(semis(3, false), 13.0), count = 4;
        break;
    case Seventh:
        fifth = semis(2, true);
        n[1] = fifth, n[2] = semis(3, true), n[3] = 12.0 + semis(1, true), count = 4;
        break;
    case Triad:
    default:
        fifth = semis(2, true);
        n[1] = fifth, n[3] = 12.0 + semis(1, true), count = 4;
        break;
    }
    sortSmall(n, count);
    Voicing vc;
    vc.count = count;
    for (int i = 0; i < count; ++i)
        vc.notes[i] = float(r + n[i]);
    vc.driveTop = colour == Power ? 0.0f : float(r + fifth + 12.0);
    return vc;
}

// DRIVE's amp channel for a row: the lead channel's full gain for the
// power chord, the crunch channel for the full chords (on a high-gain amp
// the guitar's knob alone barely cleans a chord up; players switch).
inline float driveChannel(int colour) {
    switch (colour) {
    case Power: return 1.0f;
    case Sus: return 0.68f;
    default: return 0.50f;
    }
}

// DRIVE's volume knob for a row: wide open for the power chord, rolled
// back for the fuller chords (less gain, so their thirds stay clear).
inline float driveKnob(int colour) {
    switch (colour) {
    case Power: return 1.0f;
    case Sus: return 0.80f;
    case Triad: return 0.66f;
    default: return 0.60f;
    }
}

// --- sound ------------------------------------------------------------------

constexpr int kTable = 2048;

// A sine and the organ's drawbar wave, one cycle each, read with linear
// interpolation.
struct Tables {
    float sine[kTable + 1];
    float organ[kTable + 1];
    Tables() {
        // Harmonics one to eight as drawbars 8', 4', 2 2/3', 2', 1 3/5',
        // 1 1/3' and 1' (there is none for the seventh): the bright, slightly
        // hollow mix of the house organ.
        static const float bars[] = {1.0f, 0.75f, 0.55f, 0.45f, 0.18f, 0.22f, 0.0f, 0.3f};
        float peak = 0;
        for (int i = 0; i <= kTable; ++i) {
            const double ph = double(i) / kTable;
            sine[i] = float(std::sin(2.0 * M_PI * ph));
            double o = 0;
            for (int h = 0; h < 8; ++h)
                o += bars[h] * std::sin(2.0 * M_PI * ph * (h + 1));
            organ[i] = float(o);
            peak = std::max(peak, std::fabs(organ[i]));
        }
        for (float &v : organ)
            v /= peak;
    }
};

inline const Tables &tables() {
    static const Tables t;
    return t;
}

inline float lut(const float *t, float ph) {
    const float x = ph * float(kTable);
    const int i = int(x);
    const float f = x - float(i);
    return t[i] + f * (t[i + 1] - t[i]);
}

inline float wrap01(float x) { return x - std::floor(x); }

// An envelope with its coefficients worked out once, not per sample.
struct Env {
    enum Stage : uint8_t { Idle, Attack, Decay, Release } stage = Idle;
    float v = 0, s = 0.7f, ca = 0.1f, cd = 0.001f, cr = 0.001f;
    void set(float a, float d, float sus, float r, float rate) {
        ca = 1.0f - std::exp(-1.0f / (std::max(a, 0.0004f) * rate));
        cd = 1.0f - std::exp(-1.0f / (std::max(d, 0.001f) * rate));
        cr = 1.0f - std::exp(-1.0f / (std::max(r, 0.001f) * rate));
        s = sus;
    }
    void on() { stage = Attack; }
    void off() {
        if (stage != Idle)
            stage = Release;
    }
    inline float step() {
        switch (stage) {
        case Attack:
            v += (1.25f - v) * ca;
            if (v >= 1.0f) {
                v = 1.0f;
                stage = Decay;
            }
            break;
        case Decay:
            v += (s - v) * cd;
            break;
        case Release:
            v -= v * cr;
            if (v < 1e-5f) {
                v = 0;
                stage = Idle;
            }
            break;
        case Idle:
            break;
        }
        return v;
    }
};

// A style's rhythm for one block: the gate's level per sample, and where
// hits start and end (for the styles whose gate strikes).
struct GateBlock {
    bool active = false;
    bool smooth = false;
    float g[kBlock] = {};
    uint8_t hitOn[kBlock] = {}, hitOff[kBlock] = {}; // hitOn: 2 for an accented hit, 1 for the others
    // Where each of the pattern's four beats begins, hit or rest, and where
    // it has lasted as long as a hit would.
    uint8_t beatOn[kBlock] = {}, beatOff[kBlock] = {};
    // The acoustic's right hand: the step of the pattern each hit lands on,
    // the pattern's length in steps, and whether it has hits on the odd
    // sixteenths (the hand then swings in sixteenths, else in eighths).
    uint8_t hitStep[kBlock] = {};
    int steps = 16;
    bool sixteenths = false;
};

// The gates on which the accordion's left hand plays its Stradella buttons
// (the bass on the accents and on the beats, the chord on the other hits):
// the offbeat (a polka's oom-pa), the 3·3·2 (cumbia, tango's habanera), the
// Charleston, and the triplet wub (oom-pa-pa, a waltz a beat). On the
// others its bellows shake.
inline bool stradella(int pattern) {
    return pattern == Offbeat || pattern == Tresillo || pattern == Charleston || pattern == Wub;
}

// A plucked string (Karplus-Strong): a burst of noise one period long
// circulating through a delay line tuned to the note, a one-pole lowpass in
// the loop for the string's damping (a palm on the strings closes it) and
// an allpass for the fraction of a sample the tuning needs. It is heard
// through a pickup: the string a fifth of a period earlier subtracted, the
// comb that gives a single coil its quack.
struct PluckedString {
    static constexpr int kSize = 1024; // a period of up to 1023 samples: down to about 47 Hz
    static constexpr float kDead = 1.0f; // a mute this full is a dead stroke: a pitchless chk
    float line[kSize] = {};
    int w = 0, period = 100, pickup = 20;
    float apC = 0, apX = 0, apY = 0; // the fractional-delay allpass
    float lp = 0, damp = 0.8f, loss = 0.999f;
    float excLp = 0, excLp2 = 0, excAmp = 0, excBright = 0.5f;
    int excLeft = 0, excLength = 1;
    float mute = 0;      // the palm mute of the last pluck, 0..1
    float energy = 0;    // a running level, so a string that died out costs nothing

    void clear() {
        std::fill(std::begin(line), std::end(line), 0.0f);
        apX = apY = lp = excLp = excLp2 = 0;
        excLeft = 0;
        energy = 0;
    }
    // Tunes the loop to hz for this block: the delay, the damping and how
    // fast the string dies, all from the pitch and the palm.
    void tune(float hz, float rate) {
        hz = clampf(hz, 50.0f, rate * 0.2f);
        // Open, the loop keeps nearly everything and rings for seconds; under
        // the palm it loses its highs at once and dies in a tenth of one.
        const float open = 1.0f - mute;
        const bool dead = mute >= kDead;
        // A dead stroke: the fretting hand only rests on the strings, which
        // give back a thud and no note.
        damp = dead ? 0.15f : clampf(0.28f + 0.66f * open - 0.12f * (hz / 2000.0f), 0.12f, 0.96f);
        const float t60 = dead ? 0.012f : 0.09f + 2.6f * open * open * open;
        loss = std::pow(10.0f, -3.0f / (t60 * hz));
        // The lowpass delays the loop by its phase delay at the note; the
        // integer line and the allpass make up the rest of the period.
        const float wv = kTwoPi * hz / rate, b = 1.0f - damp;
        const float lpDelay = std::atan2(b * std::sin(wv), 1.0f - b * std::cos(wv)) / wv;
        const float total = rate / hz - lpDelay;
        period = std::clamp(int(total - 0.1f), 2, kSize - 1);
        const float frac = total - float(period);
        apC = (1.0f - frac) / (1.0f + frac);
        pickup = std::max(1, int(0.2f * float(period) + 0.5f));
    }
    void pluck(float amp, float bright, float palm) {
        mute = palm;
        // A darker pick is quieter noise; made up (at most twice), so the
        // palm changes the tone more than the level.
        excAmp = amp * std::min(2.0f, 1.0f / std::sqrt(bright / (2.0f - bright)));
        excBright = bright;
        // A dead stroke is a short dark burst; a note, a period of pick.
        excLength = palm >= kDead ? 4 * period : period;
        excLeft = excLength;
    }
    inline float step(Rng &rng) {
        float in = 0;
        if (excLeft > 0) {
            // The pick: noise through two one-poles (a band-limited scrape,
            // never a white hiss), darkened by the palm and a soft touch,
            // faded over the burst so it has no edge.
            excLp += (rng.bipolar() - excLp) * excBright;
            excLp2 += (excLp - excLp2) * excBright;
            in = excLp2 * excAmp * (0.4f + 0.6f * float(excLeft) / float(excLength));
            --excLeft;
        }
        const float x = line[(w - period) & (kSize - 1)];
        const float y = apC * (x - apY) + apX;
        apX = x;
        apY = y;
        lp += (y - lp) * damp;
        const float out = lp * loss + in;
        const float before = line[(w - pickup) & (kSize - 1)];
        line[w] = out;
        w = (w + 1) & (kSize - 1);
        return 0.75f * (out - before);
    }
};

// A string whose length can change while it rings: the sitar's and the
// pedal steel's. A plucked string like the guitar's (Karplus-Strong), but
// read at a fractional delay through a cubic interpolator that moves a
// little every sample, so a bend, a meend or a bar's slide retunes it
// without a step and without plucking it again. The pick is noise through
// a third-order low-pass (a state-variable filter, whose zero at the top of
// the band one-poles lack, and a one-pole), so it carries nothing of the
// pick's scrape above a few kilohertz into a loop that would keep it
// ringing.
// The sitar's string is heard through its bridge, the jawari: a wide,
// gently curved bridge the string grazes on one side of each swing. The
// graze is a narrow one-sided pulse a period (every harmonic of the note,
// the buzz). The bridge feeds the swing's energy back into the overtones,
// so the buzz outlasts the note under it: its level falls at half the
// rate (in decibels) of the string's own. The pulse is worked out at twice
// the rate and brought back down through a half-band filter, so its sharp
// edges fold no tones above 10 kHz back into the sound. And the point
// where the string leaves the curve walks along the bridge as the swing
// narrows, which acts on the sound as a comb (on its treble only, so the
// note keeps its body) whose teeth sit far apart at the pluck and close up
// over the next two or three seconds: its first peak sweeps from about
// 5 kHz down to 500 Hz, the sitar's "yowww", bright and nasal at the
// pluck, purer as it rings. (A length that follows the swing inside the
// loop would do the same in principle, but every fraction of a sample it
// moves costs the interpolator treble, and the string came out darker,
// not buzzing.)
struct BentString {
    static constexpr int kSize = 2048; // a period of up to about 2040 samples: down to about 24 Hz
    static constexpr int kComb = 128;  // the jawari's comb, up to 2.6 ms
    static constexpr int kHalf = 11;   // the half-band filter's taps, at twice the rate
    float line[kSize] = {};
    int w = 0;
    float delay = 100, delayStep = 0; // the loop's length now, and its move a sample
    bool fresh = true;
    float lp = 0, damp = 0.9f, loss = 0.999f;
    float excAmp = 0;
    Svf exc;
    OnePoleLp exc2;
    int excLeft = 0, excLength = 1;
    float energy = 0;
    // A hand laid on the string: for dampLeft samples every sample round
    // the loop loses a little, dampMul, so after a pass the whole wave has
    // lost what damp asked for, never in a jump.
    int dampLeft = 0;
    float dampMul = 1;
    // The jawari (the sitar only): the swing's level, the widest since the
    // pluck, how fast the level lets go; the comb, how far its sweep has
    // gone since the pluck and the treble it acts on; the string a sample
    // ago and the graze at twice the rate, for the half-band filter.
    float env = 0, widest = 1e-3f, envRel = 0.999f;
    DcBlock dc;
    float comb[kComb] = {};
    int combW = 0;
    float sweep = 0, sweepCoef = 0, combLow = 0, combLowCoef = 0.03f;
    int rewind = 0;
    float buzzLevel = 0, levelCoef = 0.007f;
    static constexpr float kRewind = 0.012f; // a sample, while rewinding: 1 % left after 8 ms
    float before = 0, half[kHalf] = {};
    float rate = 48000;

    void clear() {
        std::fill(std::begin(line), std::end(line), 0.0f);
        std::fill(std::begin(comb), std::end(comb), 0.0f);
        std::fill(std::begin(half), std::end(half), 0.0f);
        lp = 0;
        exc.reset();
        exc2.y = 0;
        excLeft = 0;
        energy = 0;
        env = 0;
        widest = 1e-3f;
        sweep = combLow = before = buzzLevel = 0;
        rewind = 0;
        dampLeft = 0;
        buzzLp1.reset();
        buzzLp2.reset();
        dc = DcBlock();
        fresh = true;
    }
    // Tunes the loop to hz over the next n samples. ring is the time to
    // die by 60 dB, bright the loop's lowpass (1 lets everything through).
    void tune(float hz, float r, float ring, float bright, int n) {
        rate = r;
        hz = clampf(hz, 30.0f, r * 0.2f);
        damp = bright;
        loss = std::pow(10.0f, -3.0f / (ring * hz));
        const float wv = kTwoPi * hz / r, b = 1.0f - damp;
        const float lpDelay = std::atan2(b * std::sin(wv), 1.0f - b * std::cos(wv)) / wv;
        const float to = clampf(r / hz - lpDelay, 3.0f, float(kSize - 8));
        if (fresh) {
            delay = to;
            fresh = false;
        }
        delayStep = (to - delay) / float(std::max(1, n));
        // The level follower holds over a period and a little more.
        envRel = std::exp(-1.0f / (std::max(0.02f, 2.5f / hz) * r));
        // The comb's sweep: most of the way in a second, all of it in three.
        sweepCoef = 1.0f - std::exp(-1.0f / (0.9f * r));
        combLowCoef = 1.0f - std::exp(-kTwoPi * 350.0f / r);
        levelCoef = 1.0f - std::exp(-1.0f / (0.003f * r));
        buzzLp1.set(kBuzzTop, 0.541f, r);
        buzzLp2.set(kBuzzTop, 1.307f, r);
    }
    inline float tap(int i) const { return line[(w - i) & (kSize - 1)]; }
    // The string d samples back, between samples (Catmull-Rom, as Delay::read).
    inline float read(float d) const {
        d = std::max(d, 2.0f);
        const int i = int(d);
        const float t = d - float(i);
        const float y0 = tap(i - 1), y1 = tap(i), y2 = tap(i + 1), y3 = tap(i + 2);
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }
    // A pick: a burst of noise share of a period long, low-passed at hz,
    // faded over the burst so it has no edge.
    void pluck(float amp, float share, float hz) {
        excAmp = amp;
        exc.set(hz, 0.707f, rate);
        exc2.set(hz, rate);
        excLength = std::max(8, int(delay * share));
        excLeft = excLength;
        widest = 1e-3f;
        rewind = int(0.008f * rate);
    }
    // Lays a hand on the string: its level falls to to (a share) over
    // samples (at least a period, so every part of the wave is touched once).
    void dampTo(float to, int samples) {
        dampLeft = std::max(samples, int(delay) + 1);
        dampMul = std::pow(to, delay / float(dampLeft));
    }
    inline float step(Rng &rng) {
        float in = 0;
        if (excLeft > 0) {
            in = exc2.step(exc.step(rng.bipolar()).low) * excAmp * float(excLeft) / float(excLength);
            --excLeft;
        }
        delay += delayStep;
        const float x = read(delay);
        lp += (x - lp) * damp;
        float held = lp * loss;
        if (dampLeft > 0) {
            --dampLeft;
            held *= dampMul;
        }
        const float out = held + in;
        line[w] = out;
        w = (w + 1) & (kSize - 1);
        return out;
    }
    // The graze on the bridge: a soft one-sided pulse at the crest of the
    // swing (a tanh, not a step).
    inline float graze(float x) const { return fastTanh(7.0f * (x / (env + 1e-5f) - 0.55f)); }
    // The string heard through the jawari (see above).
    inline float jawari(float x) {
        env = std::max(std::fabs(x), env * envRel);
        widest = std::max(widest, env);
        const float wide = env / widest;
        // The graze at twice the rate (the string halfway between this
        // sample and the last, then this one), through the half-band filter.
        std::copy(half + 2, half + kHalf, half);
        half[kHalf - 2] = graze(0.5f * (before + x));
        half[kHalf - 1] = graze(x);
        before = x;
        float g = kHalfCentre * half[kHalf / 2];
        for (int k = 0; k < kHalf / 2; k += 2)
            g += kHalfTaps[k / 2] * (half[k] + half[kHalf - 1 - k]);
        // (The buzz is every harmonic of the note; the jawari is heard in
        // the band from 2 to 8 kHz, and what is over it is only hiss in the
        // air: a fourth-order low-pass at 7.5 kHz keeps it there.)
        const float buzz = buzzLp2.step(buzzLp1.step(dc.step(g)).low).low;
        // (The buzz's level glides over a few milliseconds: a fresh pluck
        // resets the widest swing, and a step in the level mid-pulse would
        // tick.)
        const float root = std::sqrt(wide);
        buzzLevel += (kBuzz * widest * root * (0.5f + 0.5f * root) - buzzLevel) * levelCoef;
        const float s = x + buzzLevel * buzz;
        comb[combW] = s;
        combW = (combW + 1) & (kComb - 1);
        // The comb's delay: 0.1 ms at the pluck (its first peak near 5 kHz),
        // 1 ms two or three seconds on (near 500 Hz). A fresh pluck sends
        // it back to the start over 8 ms, never in a jump (a jump of its tap
        // would click across the band).
        if (rewind > 0) {
            --rewind;
            sweep -= sweep * kRewind;
        } else {
            sweep += (1.0f - sweep) * sweepCoef;
        }
        const float d = (0.0001f + 0.0009f * sweep) * rate;
        const int i = std::clamp(int(d), 1, kComb - 3);
        const float t = d - float(i);
        const float a0 = comb[(combW - i) & (kComb - 1)], a1 = comb[(combW - i - 1) & (kComb - 1)];
        const float back = a0 + t * (a1 - a0);
        combLow += (back - combLow) * combLowCoef;
        return s - kTeeth * (back - combLow);
    }
    static constexpr float kBuzz = 1.0f, kTeeth = 0.85f, kBuzzTop = 7500.0f;
    Svf buzzLp1, buzzLp2;
    // An 11-tap half-band low-pass (every other tap zero), its centre tap
    // and the outer ones from the edge in.
    static constexpr float kHalfCentre = 0.5f;
    static constexpr float kHalfTaps[3] = {0.0488f, -0.0832f, 0.2844f};
};

// The sitar's sympathetic strings (the tarab): a row of strings under the
// played ones, tuned to the notes of the key, never plucked, set ringing by
// whatever the played strings sound that they share a pitch or an overtone
// with, and ringing on after the chord is let go: the halo around a sitar.
// Each is tuned by an allpass for the fraction of a sample (a linear read
// would dull the upper strings and pull them flat) and loses little in its
// loop, so the halo shimmers. With them, the two chikari: high drone
// strings tuned to the key's tonic and its octave, struck after a rake and
// on the gate's off-hits, the sitar's rhythm strings. One set for the whole
// bus, so it costs the same for any number of chords.
struct Tarab {
    static constexpr int kStrings = 9, kSize = 1024;
    struct Str {
        float line[kSize] = {};
        int w = 0, whole = 100;
        float apC = 0, apX = 0, apY = 0;
        float lp = 0, damp = 0.9f, loss = 0.999f, pan = 0;
    };
    Str str[kStrings];
    BentString chik[2];
    float chikHz[2] = {523.0f, 1046.0f};
    int chikIn = -1, chikDamp = -1;
    float chikAmp = 0;
    float limEnv = 0, limAtk = 0.02f, limRel = 0.9997f; // the peaks' easing (see process)
    Svf droneLp, droneLp2;
    Rng rng{0x7ABAB5u};
    float rate = 48000;
    int idle = 1 << 30;
    static constexpr float kCouple = 0.0026f, kWet = 0.0f, kChikari = 0.5f, kChikPick = 1.6f;
    // How long the hand takes to stop the chikari before a stroke, and what
    // it leaves of their ring.
    static constexpr float kChikStop = 0.004f, kChikStopped = 0.12f, kChikRing = 0.8f;

    void init(float r) {
        rate = r;
        for (BentString &c : chik)
            c.clear();
        limAtk = 1.0f - std::exp(-1.0f / (0.001f * r));
        droneLp.set(6000.0f, 0.541f, r);
        droneLp2.set(6000.0f, 1.307f, r);
        limRel = std::exp(-1.0f / (0.08f * r));
    }
    // Tunes string k to midi (each to its own note of the scale).
    void tune(int k, float midi) {
        Str &s = str[k];
        const float hz = clampf(midiToHz(midi), 60.0f, rate * 0.2f);
        s.damp = 0.93f;
        s.loss = std::pow(10.0f, -3.0f / (4.0f * hz));
        const float wv = kTwoPi * hz / rate, b = 1.0f - s.damp;
        const float lpDelay = std::atan2(b * std::sin(wv), 1.0f - b * std::cos(wv)) / wv;
        const float total = std::min(float(kSize - 4), rate / hz - lpDelay);
        s.whole = std::max(2, int(total - 0.1f));
        const float frac = total - float(s.whole);
        s.apC = (1.0f - frac) / (1.0f + frac);
        s.pan = -0.7f + 1.4f * float(k) / float(kStrings - 1);
    }
    // The chikari on the key's tonic at midi and an octave over it.
    void tuneChikari(float midi) {
        chikHz[0] = midiToHz(midi);
        chikHz[1] = midiToHz(midi + 12.0f);
    }
    // Strikes the chikari at sample at of the coming blocks: the hand
    // stops them first, over a few milliseconds, so each stroke is heard
    // as a stroke and not as more of the ring under it.
    void strikeChikari(int at, float amp) {
        chikDamp = at;
        chikIn = at + int(kChikStop * rate);
        chikAmp = amp;
    }
    // Stops the chikari at sample at of the coming blocks, striking nothing.
    void stopChikari(int at) {
        chikDamp = at;
        chikIn = -1;
    }
    // Adds the dry bus, the chikari and the strings' ringing to out.
    void process(const float *inL, const float *inR, float *outL, float *outR, int n) {
        float in = 0;
        for (int i = 0; i < n; ++i)
            in += std::fabs(inL[i]) + std::fabs(inR[i]);
        idle = in > 1e-7f ? 0 : idle + n;
        if (idle > int(12.0f * rate)) // every string has died away
            return;
        // The chikari, a little right of centre (they sit beside the
        // played strings on the neck), feeding the sympathetic strings as
        // the played ones do.
        float drone[kBlock] = {};
        for (int c = 0; c < 2; ++c) {
            BentString &s = chik[c];
            const bool due = chikIn >= 0 && chikIn < n;
            if (s.energy < 1e-6f && s.excLeft == 0 && !due)
                continue;
            s.tune(chikHz[c], rate, kChikRing, 0.82f, n);
            float e = 0;
            for (int i = 0; i < n; ++i) {
                if (i == chikDamp)
                    s.dampTo(kChikStopped, int(kChikStop * rate));
                // A short, dark stroke (low-passed at 5 kHz): the
                // mizrab's flick on steel, never a click across the band.
                if (i == chikIn)
                    s.pluck(kChikPick * chikAmp * (c == 0 ? 1.0f : 0.7f), 1.0f, 5000.0f);
                const float x = s.step(rng);
                e = std::max(e, std::fabs(x));
                drone[i] += x;
            }
            s.energy = std::max(e, 0.9f * s.energy);
        }
        if (chikIn >= 0)
            chikIn = chikIn >= n ? chikIn - n : -1;
        if (chikDamp >= 0)
            chikDamp = chikDamp >= n ? chikDamp - n : -1;
        // The chikari heard through the sitar's gourd and its own bridge:
        // nothing of them above about 6 kHz, where their stroke would read
        // as a tick across the band.
        for (int i = 0; i < n; ++i)
            drone[i] = droneLp2.step(droneLp.step(drone[i]).low).low;
        float wetL[kBlock] = {}, wetR[kBlock] = {};
        for (Str &s : str) {
            const float gl = std::sqrt(0.5f * (1.0f - s.pan)), gr = std::sqrt(0.5f * (1.0f + s.pan));
            for (int i = 0; i < n; ++i) {
                const float x = s.line[(s.w - s.whole) & (kSize - 1)];
                const float y = s.apC * (x - s.apY) + s.apX;
                s.apX = x;
                s.apY = y;
                s.lp += (y - s.lp) * s.damp;
                const float out = s.lp * s.loss + kCouple * (inL[i] + inR[i] + kChikari * drone[i]);
                s.line[s.w] = out;
                s.w = (s.w + 1) & (kSize - 1);
                wetL[i] += out * gl;
                wetR[i] += out * gr;
            }
        }
        // A raked chord's strings, each buzzing in a narrow pulse at its
        // crest, stack into peaks far over the sound's body; past kKnee
        // they are eased down, so the sitar sits as loud as the other
        // sounds without its peaks reaching the studio's ceiling. The
        // easing is a gain that follows the peaks (in a millisecond, back
        // over 80 ms), not a curve bent into the wave, which would add
        // overtones of its own up to the top of the band.
        for (int i = 0; i < n; ++i) {
            const float d = kChikari * drone[i];
            const float l = inL[i] + 0.8f * d, r = inR[i] + 1.1f * d;
            const float a = std::max(std::fabs(l), std::fabs(r));
            limEnv = a > limEnv ? limEnv + (a - limEnv) * limAtk : limEnv * limRel;
            const float g = limEnv > kKnee ? knee(limEnv) / limEnv : 1.0f;
            outL[i] += g * l + kWet * wetL[i];
            outR[i] += g * r + kWet * wetR[i];
        }
    }
    // The level a peak of x is eased to: itself up to kKnee, then less and
    // less of what is over it.
    static float knee(float x) {
        const float a = std::fabs(x);
        if (a <= kKnee)
            return x;
        const float over = a - kKnee;
        return std::copysign(kKnee + over / (1.0f + over / kSoft), x);
    }
    static constexpr float kKnee = 0.6f, kSoft = 0.15f;
};

// One sounding chord: up to four voiced notes plus two doublings (the root
// an octave under, the top an octave over), each a stack of detuned
// oscillators, through one stereo filter and one pair of envelopes.
struct ChordVoice {
    static constexpr int kNotes = 6, kUnison = 7;
    enum Role : uint8_t { Core, Low, Top };

    struct Note {
        float midi = 60, target = 60;
        float amp = 0, ampTarget = 0, ampPrev = 0;
        Role role = Core;
        bool exists = true; // a doubling the voicing has room for
        int delay = 0;      // a strum: samples before this note speaks
        float onset = 1;    // a strummed note fades in over a couple of milliseconds once it speaks
        float phase[kUnison] = {};
        float phase2[2] = {}; // the piano's modulators, the organ's percussion, the tine's bell
        int pluckIn = -1;     // the guitar: samples until this string is plucked (−1: not waiting)
        int chokeIn = -1;     // the sitar's jhala: samples until the hand stops this string's ring
        float pluckAmp = 1, pluckMute = 0;
        PluckedString string;
        BentString wire;      // the sitar's and the pedal steel's string
        cello::ChamberDesk chamber; // the chamber string section's two-player desk
        nylonguitar::NylonString nylon; // the classical nylon acoustic guitar's string
        choir::ChoirSection choir; // the SATB human choir's three-singer section
        cleanguitar::CleanString clean; // the clean chorus electric guitar's string
        brass::BrassDesk brass;     // the warm brass ensemble's two-player desk
        dx7::Key fm;                // the FM EP: a DX7 key (two voices, rotating) a note
        acoustic::SteelString steel; // the acoustic's string (notes[k] is string k, E2 to E4)
        int8_t fret = -1;            // the acoustic: the fret this string is held at (its capo's included)
        bool pluckUp = false;        // the acoustic: the waiting stroke is an upstroke
        drive::DriveNote drive;     // the high-gain guitar's string, played by both takes
        wurlitzer::Key wurli;       // the Wurlitzer's reed (two, for a key changing under it)
        clavinet::Key clav;         // the Clavinet's string (two, likewise)
        float keyPress = 0;         // the Clavinet: the pressure the key was struck with (bends lean past it)
        mallets::ChordBar vibes;    // the vibraphone's bar (and the last one, damping)
        // The kalimba's tines and the gamelan's bars ring each on its own,
        // struck one at a time: the level, what a strike climbs to (over
        // half a millisecond, never a jump) and its fall a sample (faster
        // once a gamelan player damps it); the upper modes' levels, the
        // tine's pitch drop, the gamelan's resonator swelling the
        // fundamental in, and the side it was struck from.
        float ring = 0, ringPeak = 0, ringDecay = 1;
        int ringRise = 0;
        float m2 = 0, m3 = 0, m4 = 0, m5 = 0, drop = 0, bloom = 1, side = 0, sideTo = 0;
        float osc[10][2] = {}; // the gamelan's partials, each a rotating pair (cos, sin)
        // The kalimba's caps: how high this tine's swing still lifts them
        // (it lets go faster than the tine rings, so the rattle dies with
        // each pluck), and the tine's phase a sample ago, to find its crest.
        float capLift = 0, lastPhase = 0;
        float speak = 1;       // the accordion: how far the reed has started to speak
        int speakIn = 0;       // samples before it starts
        float lift = 0, pedal = 0, lower = 0; // see Voicing
        uint8_t pedalOf = 0;
        int feltSlot = -1; // slot in Engine::m_feltNotes for FeltOsc
    };

    bool active = false, releasing = false;
    int id = -1, lane = 0, style = 0, degree = 0, colour = 0, reg = 0;
    uint64_t born = 0;
    int delay = 0;      // samples before the chord starts (a replayed onset inside the block)
    float vel = 0.8f;
    float pressure = 0.5f, pressureSm = 0.5f, big = 0, bigSm = 0, filter = 0.5f, filterSm = 0.5f;
    float posY = 0.5f, posYSm = 0.5f; // vertical pad position: felt intimacy (0 close wool .. 1 open lid)
    float level = 0;
    float glideCoef = 0.1f;
    Note notes[kNotes];
    Env amp, filt;
    float strike = 0;   // the piano's hammer and FM brightness, the organ's percussion and click
    bool strikeRise = false; // a ringing chord struck again: the strike climbs back in 2 ms, never jumps
    float clickEnv = 0;
    Ladder ladL, ladR;
    Svf svfL, svfR, clickBp;
    float ratio[kUnison] = {}, panL[kUnison] = {}, panR[kUnison] = {};
    int unison = 1;
    float graceEnv = 0;  // keeps a chopping gate open for a fresh chord, so a tap always speaks
    int graceHold = 0;
    int minHold = 0;     // a struck chord rings at least this long before a gate may end it
    bool lateRelease = false; // let go before it spoke: release once it has rung its shortest
    float leslie = 0;    // the organ's slow rotor, the electric piano's tremolo
    bool upStroke = false;  // the guitar: the next strum goes up the strings
    int sinceStrum = 1 << 20; // the guitar: samples since the last strum began
    // The kalimba's thumbs and the gamelan's players: where each has got to
    // in its walk through the chord, the bar each struck last, and the hits
    // since the chord began.
    int walk[2] = {}, lastStruck[2] = {-1, -1}, hits = 0;
    // The gamelan's angsel: let go in the middle of its figure, it waits
    // for the next stroke (at most angselWait samples), then strikes it
    // together and chokes it angselChoke samples later.
    bool angselDue = false;
    int angselWait = 0, angselChoke = -1;
    // The accordion's bellows (the pressure, smoothed per sample, so a
    // sudden push never ticks) and its shake on the gate, with the flutter
    // of each turn; the valve's knock. Its left hand on a Stradella gate:
    // the bass button's and the chord buttons' levels and where each is
    // heading, the bass note (the root, MIDI) and the fifth over it
    // (semitones), the basses played since the chord began (they alternate
    // root and fifth), and the bass reeds' phases.
    float bellows = 0.5f, shake = 1, flutter = 0, knock = 0;
    float lhBass = 0, lhChord = 0, lhBassTo = 0, lhChordTo = 0;
    float bassMidi = 48, fifthSemis = 7;
    int basses = 0;
    bool bassOnFifth = false;
    float lhPhase[3] = {};
    // The bend of the sitar's meend and of the steel's B pedal (0..1), the
    // steel's A pedal and knee lever, the length of its swell (seconds),
    // and its bar: seconds held, for its vibrato, and the vibrato's phase.
    float bend = 0, bendA = 0, lever = 0, swell = 0.3f, held = 0, vib = 0;
    float sustRef = 0, sustGain = 1; // the steel's sustainer (see renderVoice)
    // The kalimba's caps: the tick of the last lift, falling in a couple of
    // milliseconds, its second low-pass, and the nail's tick.
    float capTick = 0, nail = 0;
    // The kalimba's box: the thumb's push on the tine, which knocks the
    // box's hollow (a pulse falling in a few milliseconds).
    float thump = 0;
    Svf bodyA, bodyB, buzzBp, buzzLp, capLp2, nailBp, hollow;
    OnePoleLp clickLp;
    Rng rng{0x1234567u};

    void init(uint32_t seed, float rate) {
        rng = Rng(seed);
        for (int k = 0; k < kNotes; ++k) {
            notes[k].chamber.init(rate, seed + uint32_t(k + 1) * 1013904223u);
            notes[k].choir.init(rate, seed + uint32_t(k + 7) * 1664525u);
            notes[k].brass.init(rate, seed + uint32_t(k + 1) * 1664525u + 0xB4A55u);
            notes[k].fm.init(rate, seed + uint32_t(k + 3) * 2246822519u + 0xD7u);
            notes[k].drive.init(seed + uint32_t(k + 3) * 2246822519u);
            notes[k].wurli.init(rate);
            notes[k].clav.init(rate);
        }
    }
};

// --- the shared effects -----------------------------------------------------

// The string machine's ensemble: three taps on one short delay, each swept
// by a slow and a fast sine a third of a turn apart from the others (the
// bucket-brigade chorus of the seventies' string machines), one side of the
// stereo from the first and second, the other from the third and second.
// The whole bus goes through it, so it costs the same for any number of
// chords. Ahead of it, a string section's fixed EQ: nothing under 250 Hz,
// a broad lift around 1.6 kHz where bowed strings bite (the low-pass at
// about 7 kHz is each chord's own filter, which the knob still turns).
struct Ensemble {
    Delay line;
    Svf hp, bell;
    float rate = 48000, slow = 0, fast = 0;
    int idle = 1 << 30;
    static constexpr float kBellQ = 0.7f, kBellGain = 0.585f; // +4 dB

    void init(float r) {
        rate = r;
        line.init(size_t(0.03f * r));
        hp.set(250.0f, 0.707f, r);
        bell.set(1600.0f, kBellQ, r);
    }
    // Adds the chorused bus to out.
    void process(const float *inL, const float *inR, float *outL, float *outR, int n) {
        float in = 0;
        for (int i = 0; i < n; ++i)
            in += std::fabs(inL[i]) + std::fabs(inR[i]);
        idle = in > 1e-7f ? 0 : idle + n;
        if (idle > int(0.05f * rate)) // the line's 30 ms have passed through
            return;
        const Tables &tb = tables();
        const float base = 0.0068f * rate, dSlow = 0.0015f * rate, dFast = 0.00012f * rate;
        const float incS = 0.63f / rate, incF = 5.7f / rate;
        for (int i = 0; i < n; ++i) {
            const float x = hp.step(0.5f * (inL[i] + inR[i])).high;
            const float m = x + kBellGain / kBellQ * bell.step(x).band;
            line.push(m);
            slow = wrap01(slow + incS);
            fast = wrap01(fast + incF);
            float t[3];
            for (int k = 0; k < 3; ++k) {
                const float off = float(k) * (1.0f / 3.0f);
                const float d = base + dSlow * lut(tb.sine, wrap01(slow + off)) + dFast * lut(tb.sine, wrap01(fast + off));
                t[k] = line.read(d);
            }
            outL[i] += 0.15f * m + 0.62f * t[0] + 0.45f * t[1];
            outR[i] += 0.15f * m + 0.62f * t[2] + 0.45f * t[1];
        }
    }
};

// The dub stab's echo: a ping-pong on the dotted eighth of the tempo, each
// pass through a high-pass, a low-pass, a soft clip and an allpass, so the
// repeats grow thinner, darker and more diffuse as they trail off (the
// first is nearly the stab, the tenth a wash), and one more allpass a side
// on the way out. Pressing harder throws it: the feedback climbs. The dry
// bus passes straight through.
struct DubEcho {
    Delay l, r;
    Smooth time, feedback;
    Svf hpL, hpR, lpL, lpR;
    Allpass apL1, apL2, apR1, apR2;
    float rate = 48000, wow = 0, throwTo = 0.66f;
    int idle = 1 << 30;
    static constexpr float kMaxSeconds = 1.5f, kFeedback = 0.66f, kThrown = 0.82f, kWet = 0.6f;

    void init(float rt) {
        rate = rt;
        l.init(size_t(kMaxSeconds * rt) + 64);
        r.init(size_t(kMaxSeconds * rt) + 64);
        time.setTime(0.3f, rt);
        time.reset(0.36f * rt);
        feedback.setTime(0.15f, rt);
        feedback.reset(kFeedback);
        for (Svf *f : {&hpL, &hpR})
            f->set(330.0f, 0.6f, rt);
        for (Svf *f : {&lpL, &lpR})
            f->set(2100.0f, 0.65f, rt);
        apL1.init(uint32_t(0.0071f * rt), 0.55f);
        apL2.init(uint32_t(0.0113f * rt), 0.5f);
        apR1.init(uint32_t(0.0083f * rt), 0.55f);
        apR2.init(uint32_t(0.0127f * rt), 0.5f);
    }
    // Adds the dry bus and its echoes to out.
    void process(const float *inL, const float *inR, float *outL, float *outR, int n, double secondsPerBeat) {
        float in = 0;
        for (int i = 0; i < n; ++i)
            in += std::fabs(inL[i]) + std::fabs(inR[i]);
        idle = in > 1e-7f ? 0 : idle + n;
        // Silent for twenty seconds: every repeat has died away.
        if (idle > int(20.0f * rate))
            return;
        const float target = clampf(float(0.75 * secondsPerBeat), 0.05f, kMaxSeconds - 0.01f) * rate;
        for (int i = 0; i < n; ++i) {
            const float t = time.step(target);
            wow = wrap01(wow + 0.4f / rate);
            const float mod = 0.0009f * rate * lut(tables().sine, wow);
            const float dl = l.read(t + mod), dr = r.read(t + 0.8f * mod);
            const float fb = feedback.step(throwTo);
            const float fl = apL1.step(fastTanh(1.15f * lpL.step(hpL.step(dr).high).low)) * fb;
            const float fr = apR1.step(fastTanh(1.15f * lpR.step(hpR.step(dl).high).low)) * fb;
            // The stab goes left first and every repeat crosses over, so
            // the left side always holds the louder repeat of each pair:
            // taking the left back by √fb and the right up by as much (a
            // little more, for what the loop's filters take on each pass)
            // makes each pair even, and the echo leans to neither side.
            l.push(0.5f * (inL[i] + inR[i]) + fl);
            r.push(fr);
            const float side = 0.85f * std::sqrt(fb);
            outL[i] += inL[i] + kWet * side * apL2.step(dl);
            outR[i] += inR[i] + kWet / side * apR2.step(dr);
        }
    }
};

// The guitar's bus: a compressor, as funk players keep on the floor (fast
// to catch the pick, a little slower to let go, four to one, the level
// made up), the round-off of a clean amp pushed a little (the pick's
// sharpest edges, which no compressor is fast enough for), then a speaker
// cabinet: two two-pole low-passes at 4.5 kHz, where a guitar's sound
// ends. The compressor hears the strings a
// millisecond and a half before they pass, so even a pick's first edge is
// caught.
struct GuitarAmp {
    static constexpr int kLookSize = 128;
    Svf cabL1, cabL2, cabR1, cabR2;
    float lookL[kLookSize] = {}, lookR[kLookSize] = {};
    int look = 72, pos = 0;
    float rate = 48000, env = 0, atk = 0.02f, rel = 0.0003f;
    int idle = 1 << 30;
    static constexpr float kThreshold = 0.1f, kSlope = 1.0f - 1.0f / 4.0f, kMakeup = 2.6f, kClip = 0.3f;

    void init(float r) {
        rate = r;
        atk = 1.0f - std::exp(-1.0f / (0.001f * r));
        rel = 1.0f - std::exp(-1.0f / (0.06f * r));
        look = std::min(kLookSize - 1, int(0.0015f * r));
        for (Svf *f : {&cabL1, &cabR1})
            f->set(4500.0f, 0.54f, r);
        for (Svf *f : {&cabL2, &cabR2})
            f->set(4500.0f, 1.31f, r);
    }
    // Adds the bus, squashed and through the cabinet, to out.
    void process(const float *inL, const float *inR, float *outL, float *outR, int n) {
        float in = 0;
        for (int i = 0; i < n; ++i)
            in += std::fabs(inL[i]) + std::fabs(inR[i]);
        idle = in > 1e-7f ? 0 : idle + n;
        if (idle > int(0.05f * rate))
            return;
        for (int i = 0; i < n; ++i) {
            const float x = std::max(std::fabs(inL[i]), std::fabs(inR[i]));
            env += (x - env) * (x > env ? atk : rel);
            const float g = (env > kThreshold ? std::pow(kThreshold / env, kSlope) : 1.0f) * kMakeup;
            lookL[pos] = inL[i];
            lookR[pos] = inR[i];
            const int at = (pos - look + kLookSize) % kLookSize;
            pos = (pos + 1) % kLookSize;
            const float yl = kClip * fastTanh(lookL[at] * g * (1.0f / kClip));
            const float yr = kClip * fastTanh(lookR[at] * g * (1.0f / kClip));
            outL[i] += cabL2.step(cabL1.step(yl).low).low;
            outR[i] += cabR2.step(cabR1.step(yr).low).low;
        }
    }
};

// The pedal steel's bus: the clean tube amp a steel is played through and
// the spring reverb built into it. The amp is voiced warm: a broad lift of
// 6 dB around 250 Hz (the body of the low strings and the chord's
// fundamentals), and its speaker rolling the top off from about 4.5 kHz,
// so the cry sits on a round tone rather than a glassy one. The spring is
// two springs (one a side, of different lengths), each a delay line with a
// chain of first-order allpasses in its loop: they hold the low frequencies
// back longer than the high ones, so every pass smears into the rising
// chirp a spring is known by, darker and thinner each time round (a
// low-pass and a high-pass in the loop), dying away in about a second and
// a half.
struct SpringAmp {
    static constexpr int kStages = 12;
    struct Coil {
        Delay line;
        float x1[kStages] = {}, y1[kStages] = {};
        Svf lp, hp;
        float length = 1000;
        float tail = 0;
        // One pass round the spring: in, smeared, delayed, filtered.
        inline float step(float in) {
            float x = in + kFeedback * hp.step(lp.step(tail).low).high;
            for (int k = 0; k < kStages; ++k) {
                const float y = kDisperse * (x - y1[k]) + x1[k];
                x1[k] = x;
                y1[k] = y;
                x = y;
            }
            line.push(x);
            tail = line.read(length);
            return tail;
        }
    };
    Coil coil[2];
    Svf bodyL, bodyR, topL, topR;
    float rate = 48000;
    int idle = 1 << 30;
    static constexpr float kBodyQ = 0.7f, kBody = 1.0f, kWet = 0.3f, kFeedback = 0.8f, kDisperse = 0.62f;

    void init(float r) {
        rate = r;
        bodyL.set(250.0f, kBodyQ, r);
        bodyR.set(250.0f, kBodyQ, r);
        topL.set(3600.0f, 0.6f, r);
        topR.set(3600.0f, 0.6f, r);
        const float lengths[2] = {0.0331f, 0.0413f};
        for (int c = 0; c < 2; ++c) {
            coil[c].line.init(size_t(0.05f * r));
            coil[c].length = lengths[c] * r;
            coil[c].lp.set(3800.0f, 0.6f, r);
            coil[c].hp.set(180.0f, 0.6f, r);
        }
    }
    // Adds the bus, through the amp and its spring, to out.
    void process(const float *inL, const float *inR, float *outL, float *outR, int n) {
        float in = 0;
        for (int i = 0; i < n; ++i)
            in += std::fabs(inL[i]) + std::fabs(inR[i]);
        idle = in > 1e-7f ? 0 : idle + n;
        if (idle > int(4.0f * rate)) // the spring has died away
            return;
        for (int i = 0; i < n; ++i) {
            float l = inL[i] + kBody / kBodyQ * bodyL.step(inL[i]).band;
            float r = inR[i] + kBody / kBodyQ * bodyR.step(inR[i]).band;
            l = topL.step(l).low;
            r = topR.step(r).low;
            const float m = 0.5f * (l + r);
            outL[i] += l + kWet * coil[0].step(m);
            outR[i] += r + kWet * coil[1].step(m);
        }
    }
};

// --- the engine -------------------------------------------------------------

// The organ's and the piano's balance of the copy in the middle and the
// detuned copy at the sides (scaled by the style's width).
constexpr float kMid = 0.74f, kSide = 0.5f;

class Engine : public PartEngine {
public:
    Engine() {
        for (int k = 0; k < StyleCount; ++k)
            m_rhythm[k].pattern = styleDef(k).pattern;
    }

    void init(float rate) override {
        m_rate = rate;
        (void)tables();
        for (size_t i = 0; i < m_voices.size(); ++i)
            m_voices[i].init(0xC40D5u + uint32_t(i) * 2654435761u, rate);
        for (Svf *f : {&m_hp1L, &m_hp1R})
            f->set(140.0f, 0.54f, rate);
        for (Svf *f : {&m_hp2L, &m_hp2R})
            f->set(140.0f, 1.31f, rate);
        m_ensemble.init(rate);
        m_echo.init(rate);
        m_amp.init(rate);
        m_tarab.init(rate);
        m_spring.init(rate);
        m_chamber.init(rate);
        m_nylonBody.init(rate);
        feltpiano::prepare(rate);
        m_feltNotes.resize(kFeltPool);
        for (size_t i = 0; i < m_feltNotes.size(); ++i) {
            m_feltNotes[i].init(rate, 0xFE17C0u + uint32_t(i) * 2654435761u);
            m_feltAge[i] = 0;
            m_feltGain[i] = styleDef(Felt).gain * 0.55f;
            m_feltStepped[i] = false;
        }
        m_feltBoard.init(rate);
        m_feltClock = 0;
        m_choirHall.init(rate);
        m_cleanRig.init(rate);
        m_brass.init(rate);
        m_fmRig.init(rate);
        m_acBody.init(rate);
        m_driveRig.init(rate);
        m_wurliTrem.init(rate);
        m_wurliAmpL.init(rate);
        m_wurliAmpR.init(rate);
        m_clavRigL.init(rate);
        m_clavRigR.init(rate);
        for (Svf *f : {&m_hpDeep1L, &m_hpDeep1R})
            f->set(70.0f, 0.54f, rate);
        for (Svf *f : {&m_hpDeep2L, &m_hpDeep2R})
            f->set(70.0f, 1.31f, rate);
        auto fall = [rate](float seconds) { return std::exp(-1.0f / (seconds * rate)); };
        m_fall2ms = fall(0.002f);
        m_fall3ms = fall(0.003f);
        m_fall25ms = fall(0.025f);
        m_capFall = fall(0.0007f);
        m_nailFall = fall(0.0005f);
        m_fall8ms = fall(0.008f);
        m_fall20ms = fall(0.02f);
        m_fall40ms = fall(0.04f);
        m_fall400ms = fall(0.4f);
        m_fall1600ms = fall(1.6f);
        m_fall120ms = fall(0.12f);
        m_fall50ms = fall(0.05f);
        m_tetekep = fall(0.05f);
        m_thumbDamp = fall(0.05f);
        m_airDecay = fall(0.05f);
        m_bloom = 1.0f - fall(0.06f);
        m_bellowsCoef = 1.0f - fall(0.06f);
        m_shakeCoef = 1.0f - fall(0.03f);
        m_buttonOn = 1.0f - fall(0.012f);
        m_buttonOff = 1.0f - fall(0.025f);
    }

    void command(const Command &c, AudioContext &ctx) override {
        // The page's beat markers for a held chord (see kCarryOn in
        // chords.cpp) tell Space the playing goes on; they carry no sound.
        if ((c.id & 0xFFFFFF) == kCarryOnId)
            return;
        const int lane = laneOf(c.id);
        Lane &L = m_lanes[lane];
        checkKey(ctx);
        switch (c.type) {
        case Command::On: {
            Entry e;
            e.id = c.id;
            // The page plays degrees 0 to 7; a song's clip comes from a file
            // that may say anything, and a degree far out of the keyboard
            // would overflow the harmony's sums and spin the doublings'
            // octave search, so it is kept to a few octaves of the key.
            e.degree = std::clamp(c.i[0], 0, 31);
            e.colour = std::clamp(c.i[1], 0, ColourCount - 1);
            e.style = std::clamp(c.i[2], 0, StyleCount - 1);
            e.reg = std::clamp(c.i[3], -4, 4);
            e.vel = clampf(c.f[0], 0.05f, 1.0f);
            e.pressure = clampf(c.f[1], 0.0f, 1.0f);
            e.big = clampf(c.f[2], 0.0f, 1.0f);
            e.filter = clampf(c.f[3], 0.0f, 1.0f);
            e.posY = c.f[5] > 0.5f ? clampf(c.f[4], 0.0f, 1.0f) : 0.5f;
            // The same id again (a clip restarting): its old voice gives way.
            if (const int had = find(L, c.id); had >= 0) {
                if (ChordVoice *old = voiceOf(lane, L.stack[had]))
                    release(*old, kDamp);
                remove(L, c.id);
            }
            // More chords than a lane holds: the oldest lets go.
            if (L.depth == int(std::size(L.stack))) {
                if (ChordVoice *old = voiceOf(lane, L.stack[0]))
                    release(*old);
                remove(L, L.stack[0].id);
            }
            L.stack[L.depth++] = e;
            int offset = ctx.offsetOf(c.t, kBlock);
            // A new chord is the lane's from now, even if a struck sound waits
            // for its gate's next hit to speak (the same chord struck again
            // is not a new one).
            if (column(e.degree) != column(L.shape.tones[0]) || L.shape.count == 0)
                m_onsetAt[lane] = ctx.transport().beatAt(offset);
            offset += waitForHit(e.style, ctx.transport(), offset);
            sound(lane, L.stack[L.depth - 1], offset, true, ctx);
            break;
        }
        case Command::Off: {
            const int at = find(L, c.id);
            if (at < 0) {
                // Not held (a clip stopping, a page leaving twice): just make sure
                // nothing with this id keeps sounding.
                for (auto &v : m_voices)
                    if (v.active && v.id == c.id && !v.releasing)
                        release(v);
                break;
            }
            // Its own chord lets go; any other still held rings on.
            const bool front = at == L.depth - 1;
            if (ChordVoice *mine = voiceOf(lane, L.stack[at]))
                release(*mine);
            remove(L, c.id);
            if (!front)
                break;
            if (L.depth > 0) {
                // The lane's chord of the moment is the newest still held.
                const Entry &top = L.stack[L.depth - 1];
                const ChordVoice *tv = voiceOf(lane, top);
                L.voice = tv ? int(tv - m_voices.data()) : -1;
                if (tv) {
                    L.shown = L.voice;
                    L.shape = top.shape;
                    L.last = top.vc;
                    L.hasLast = true;
                    L.lastReg = top.reg;
                    announce(lane, ctx);
                }
                tellNotes(lane, tv ? &top.vc : nullptr, top.vel, ctx.offsetOf(c.t, kBlock), ctx);
            } else {
                L.voice = -1;
                tellNotes(lane, nullptr, 0, ctx.offsetOf(c.t, kBlock), ctx);
                // The chord of the moment falls back to the newest still
                // held: the loop's under a live one, a layer's first layer
                // under the chord layered on it.
                if (!current(m_lanes[kLiveLane]) && loopLane() >= 0)
                    announce(loopLane(), ctx);
            }
            break;
        }
        case Command::Move: {
            const int at = find(L, c.id);
            if (at < 0)
                break;
            Entry &e = L.stack[at];
            const int colour = std::clamp(c.i[1], 0, ColourCount - 1), reg = std::clamp(c.i[3], -4, 4);
            const bool revoice = colour != e.colour || reg != e.reg;
            e.colour = colour;
            e.reg = reg;
            e.pressure = clampf(c.f[1], 0.0f, 1.0f);
            e.big = clampf(c.f[2], 0.0f, 1.0f);
            e.filter = clampf(c.f[3], 0.0f, 1.0f);
            e.posY = c.f[5] > 0.5f ? clampf(c.f[4], 0.0f, 1.0f) : 0.5f;
            if (revoice)
                sound(lane, e, 0, false, ctx);
            if (ChordVoice *v = voiceOf(lane, e)) {
                v->pressure = e.pressure;
                v->big = e.big;
                v->filter = e.filter;
                v->posY = e.posY;
            }
            break;
        }
        case Command::Param: {
            const float v = c.f[0];
            Rhythm &R = m_rhythm[std::clamp(c.i[1], 0, StyleCount - 1)];
            switch (c.i[0]) {
            case ParamPattern: R.pattern = std::clamp(int(std::lround(v)), 0, PatternCount - 1); break;
            case ParamOverride: m_override = std::clamp(int(std::lround(v)), -1, PatternCount - 1); break;
            case ParamRate: m_globalRate = std::clamp(int(std::lround(v)), 1, 4); break;
            case ParamLength: R.length = clampf(v, 0.1f, 1.0f); break;
            case ParamSwing: R.swing = clampf(v, 0.0f, 0.4f); break;
            default: break;
            }
            break;
        }
        default:
            break;
        }
    }

    void render(float *l, float *r, int n, AudioContext &ctx) override {
        checkKey(ctx);
        const Transport &tr = ctx.transport();
        bool used[StyleCount] = {};
        for (auto &v : m_voices)
            if (v.active)
                used[v.style] = true;
        for (int k = 0; k < StyleCount; ++k)
            computeGate(k, tr, n, used[k]);
        if (used[Pump])
            computePump(tr, n);
        // A different chord held live over a loop would sound two harmonies
        // at once while the studio announces one: the loop steps back
        // (−9 dB in about 30 ms) until the finger lifts, far enough for the
        // new chord to lead, not so far that the loop drops out while a
        // player tries out the next layer over it. The same chord over
        // the loop leaves it whole. When the live chord is the newcomer (the
        // player reharmonising the loop) the loop steps back after 30 ms,
        // long enough for a finger landing a hair before the loop reaches
        // the same chord. When the loop moved on under a chord already held,
        // it waits half a beat (an eighth note): a player layering the loop's
        // chords a little late is still on the loop's last chord for a moment.
        bool loopSounding = false;
        for (const auto &v : m_voices)
            loopSounding |= v.active && v.lane >= kReplayLane;
        const ChordVoice *live = current(m_lanes[kLiveLane]);
        const int ll = loopLane();
        const Shape &loopShape = m_lanes[ll >= 0 ? ll : kReplayLane].shape;
        const bool differ = live && loopSounding && loopShape.count > 0 &&
                            column(live->degree) != column(loopShape.tones[0]);
        m_differFor = differ ? m_differFor + double(n) * tr.beatsPerSample : 0.0;
        // Landing with the loop's chord, to a tenth of a beat, counts as new.
        const bool newcomer = m_onsetAt[kLiveLane] >= m_onsetAt[ll >= 0 ? ll : kReplayLane] - 0.1;
        const double wait = newcomer ? 0.03 / tr.secondsPerBeat() : 0.5;
        const bool clash = m_differFor > wait;
        const float k = 1.0f - std::exp(-float(n) / (0.01f * m_rate));
        const float loop0 = m_loopGain;
        m_loopGain += ((clash ? kLiveDuck : 1.0f) - m_loopGain) * k;
        // The loop's layers never step back for each other: each is a voice
        // of its own, held at its own level whatever the others play, so a
        // layer recorded over the loop adds a part instead of taking turns
        // with it.
        // Voices of a style with an effect of its own render to that
        // effect's bus; the effect then adds its bus to the mix.
        float mixL[kBlock] = {}, mixR[kBlock] = {}, deepL[kBlock] = {}, deepR[kBlock] = {};
        float busL[kBuses][kBlock] = {}, busR[kBuses][kBlock] = {};
        float dubPressure = -1;
        float feltIntimacySum = 0.0f, feltBloomMax = 0.0f;
        int feltHeldCount = 0;
        float cleanToneSum = 0.0f, cleanDriveMax = 0.0f, cleanChorusSum = 0.0f;
        int cleanHeldCount = 0;
        float driveToneSum = 0.0f, driveGainMax = 0.0f, driveKnobSum = 0.0f;
        int driveHeldCount = 0;
        float wurliDepthSum = 0.0f, wurliToneSum = 0.0f, wurliDriveMax = 0.0f;
        int wurliHeldCount = 0;
        float clavToneSum = 0.0f, clavDriveMax = 0.0f;
        int clavHeldCount = 0;
        m_feltStepped.fill(false);
        for (auto &v : m_voices)
            if (v.active) {
                const bool loop = v.lane >= kReplayLane;
                const StyleDef &vd = styleDef(v.style);
                const StyleDef::Bus bus = vd.bus;
                float *oL = bus != StyleDef::Dry ? busL[bus] : vd.deep ? deepL : mixL;
                float *oR = bus != StyleDef::Dry ? busR[bus] : vd.deep ? deepR : mixR;
                renderVoice(v, oL, oR, n, loop ? loop0 : 1.0f, loop ? m_loopGain : 1.0f);
                if (bus == StyleDef::Echo && !v.releasing)
                    dubPressure = std::max(dubPressure, v.pressureSm);
                if (bus == StyleDef::FeltBoard && !v.releasing) {
                    const float pressOpen = 0.16f * clampf((v.pressureSm - 0.65f) / 0.35f, 0.0f, 1.0f);
                    feltIntimacySum += clampf(feltIntimacyOf(v.posYSm, v.filterSm) - pressOpen, 0.0f, 1.0f);
                    feltBloomMax = std::max(feltBloomMax, clampf(std::pow(v.pressureSm, 1.35f), 0.0f, 1.0f));
                    ++feltHeldCount;
                }
                if (bus == StyleDef::CleanAmp && !v.releasing) {
                    const float yCtrl = clampf(v.posYSm + (v.filterSm - 0.5f) * 1.15f, 0.0f, 1.0f);
                    cleanToneSum += clampf(0.24f + 0.64f * yCtrl + 0.18f * v.pressureSm, 0.05f, 1.0f);
                    cleanChorusSum += clampf(0.28f + 0.64f * yCtrl, 0.18f, 0.96f);
                    cleanDriveMax = std::max(cleanDriveMax, clampf(v.pressureSm, 0.0f, 1.0f));
                    ++cleanHeldCount;
                }
                if (bus == StyleDef::DriveRig && !v.releasing) {
                    // Y in the row and the filter: the amp's tone; pressure
                    // digs in for more gain; the row sets the volume knob.
                    const float yCtrl = clampf(v.posYSm + (v.filterSm - 0.5f) * 1.15f, 0.0f, 1.0f);
                    driveToneSum += clampf(0.12f + 0.78f * yCtrl, 0.0f, 1.0f);
                    driveGainMax = std::max(driveGainMax, clampf((0.62f + 0.36f * v.pressureSm) * driveChannel(v.colour),
                                                                 0.0f, 1.0f));
                    driveKnobSum += driveKnob(v.colour);
                    ++driveHeldCount;
                }
                if (bus == StyleDef::WurliAmp && !v.releasing) {
                    wurliDepthSum += wurliDepthOf(v.posYSm);
                    wurliToneSum += v.filterSm;
                    wurliDriveMax = std::max(wurliDriveMax, clampf(0.18f + 0.5f * v.filterSm + 0.3f * v.pressureSm, 0.0f, 1.0f));
                    ++wurliHeldCount;
                }
                if (bus == StyleDef::ClavRig && !v.releasing) {
                    clavToneSum += v.filterSm;
                    clavDriveMax = std::max(clavDriveMax, clampf(0.15f + 0.4f * v.pressureSm, 0.0f, 1.0f));
                    ++clavHeldCount;
                }
            }
        // Drain any released/detached m_feltNotes slots (from morph() revoice or
        // chord voice stealing) so they damp out smoothly and auto-sleep with
        // zero hard-cutoff clicks and zero leaked zombie slots.
        for (size_t s = 0; s < m_feltNotes.size(); ++s) {
            if (!m_feltStepped[s] && m_feltNotes[s].active()) {
                const float g = m_feltGain[s];
                for (int i = 0; i < n; ++i) {
                    float nl = 0.0f, nr = 0.0f;
                    m_feltNotes[s].step(nl, nr);
                    busL[StyleDef::FeltBoard][i] += nl * g;
                    busR[StyleDef::FeltBoard][i] += nr * g;
                }
                m_feltNotes[s].finishBlock();
            }
        }
        if (feltHeldCount > 0) {
            m_feltIntimacy = feltIntimacySum / float(feltHeldCount);
            m_feltBloom = feltBloomMax;
        } else {
            m_feltBloom = 0.0f;
        }
        if (cleanHeldCount > 0) {
            m_cleanTone = cleanToneSum / float(cleanHeldCount);
            m_cleanChorus = cleanChorusSum / float(cleanHeldCount);
            m_cleanDrive = cleanDriveMax;
        }
        if (driveHeldCount > 0) {
            m_driveTone = driveToneSum / float(driveHeldCount);
            m_driveGain = driveGainMax;
            m_driveKnob = driveKnobSum / float(driveHeldCount);
        }
        if (wurliHeldCount > 0) {
            m_wurliDepth = wurliDepthSum / float(wurliHeldCount);
            m_wurliTone = wurliToneSum / float(wurliHeldCount);
            m_wurliDrive = wurliDriveMax;
        }
        if (clavHeldCount > 0) {
            m_clavTone = clavToneSum / float(clavHeldCount);
            m_clavDrive = clavDriveMax;
        }
        // The hardest-pressed dub chord sets how far its echo is thrown; with
        // none held, the echo keeps the last throw as it trails off.
        if (dubPressure >= 0)
            m_echo.throwTo = DubEcho::kFeedback + (DubEcho::kThrown - DubEcho::kFeedback) *
                                                      clampf((dubPressure - 0.55f) / 0.4f, 0.0f, 1.0f);
        m_ensemble.process(busL[StyleDef::Ensemble], busR[StyleDef::Ensemble], mixL, mixR, n);
        m_echo.process(busL[StyleDef::Echo], busR[StyleDef::Echo], mixL, mixR, n, tr.secondsPerBeat());
        m_amp.process(busL[StyleDef::Comp], busR[StyleDef::Comp], mixL, mixR, n);
        m_tarab.process(busL[StyleDef::Tarab], busR[StyleDef::Tarab], mixL, mixR, n);
        m_spring.process(busL[StyleDef::Spring], busR[StyleDef::Spring], deepL, deepR, n);
        m_chamber.process(busL[StyleDef::Chamber], busR[StyleDef::Chamber], deepL, deepR, n);
        m_nylonBody.process(busL[StyleDef::NylonBody], busR[StyleDef::NylonBody], deepL, deepR, n);
        m_feltBoard.process(busL[StyleDef::FeltBoard], busR[StyleDef::FeltBoard], deepL, deepR, n, m_feltIntimacy,
                            m_feltBloom);
        m_choirHall.process(busL[StyleDef::ChoirHall], busR[StyleDef::ChoirHall], deepL, deepR, n);
        m_cleanRig.process(busL[StyleDef::CleanAmp], busR[StyleDef::CleanAmp], deepL, deepR, n, m_cleanTone,
                           m_cleanDrive, m_cleanChorus);
        m_brass.process(busL[StyleDef::Brass], busR[StyleDef::Brass], deepL, deepR, n);
        m_fmRig.process(busL[StyleDef::FmDac], busR[StyleDef::FmDac], deepL, deepR, n);
        m_acBody.process(busL[StyleDef::AcousticBody], busR[StyleDef::AcousticBody], deepL, deepR, n);
        m_driveRig.process(busL[StyleDef::DriveRig], busR[StyleDef::DriveRig], deepL, deepR, n, m_driveTone,
                           m_driveGain, m_driveKnob);
        processWurli(busL[StyleDef::WurliAmp], busR[StyleDef::WurliAmp], deepL, deepR, n);
        processClav(busL[StyleDef::ClavRig], busR[StyleDef::ClavRig], deepL, deepR, n);
        // The vibraphone's motor: one shaft under every tube.
        m_vibesShaft += float(n) * m_vibesHz / m_rate;
        m_vibesShaft -= std::floor(m_vibesShaft);
        // Chords leave the low end to the bass: a fourth-order high-pass
        // under 140 Hz. The sounds that keep their own low end go through
        // one at 70 Hz instead: the steel's low strings and the gamelan's
        // jegogan are heard, and the sub is still the bass's.
        for (int i = 0; i < n; ++i) {
            l[i] += m_hp2L.step(m_hp1L.step(mixL[i]).high).high;
            r[i] += m_hp2R.step(m_hp1R.step(mixR[i]).high).high;
        }
        for (int i = 0; i < n; ++i) {
            l[i] += m_hpDeep2L.step(m_hpDeep1L.step(deepL[i]).high).high;
            r[i] += m_hpDeep2R.step(m_hpDeep1R.step(deepR[i]).high).high;
        }
    }

    void silence(bool hard) override {
        for (auto &L : m_lanes) {
            L.depth = 0;
            L.voice = -1;
        }
        m_override = -1;
        m_globalRate = 1;
        for (auto &v : m_voices) {
            if (!v.active)
                continue;
            if (hard) {
                freeFeltNotes(v);
                v.active = false;
                for (auto &nt : v.notes) {
                    nt.chamber.reset();
                    nt.choir.reset();
                    nt.clean.clear();
                    nt.brass.reset();
                    nt.fm.clear();
                    nt.steel.clear();
                    nt.drive.clear();
                    nt.wurli.clear();
                    nt.clav.clear();
                    nt.vibes.reset();
                }
            } else {
                release(v);
            }
        }
        if (hard) {
            for (auto &fn : m_feltNotes)
                fn.reset();
            m_feltBoard.clear();
            m_cleanRig.clear();
            m_chamber.clear();
            m_choirHall.clear();
            m_brass.clear();
            m_fmRig.clear();
            m_acBody.reset();
            m_driveRig.clear();
            m_wurliAmpL.clear();
            m_wurliAmpR.clear();
            m_clavRigL.clear();
            m_clavRigR.clear();
        }
    }

    void publish(float *data) override {
        // The loop is shown as its chord of the moment: the newest layer
        // holding one, else the newest ringing out.
        int shownLoop = loopLane();
        if (shownLoop < 0)
            for (int i = kReplayLane; i < kLanes; ++i) {
                const Lane &L = m_lanes[i];
                if (L.shown >= 0 && m_voices[size_t(L.shown)].active && m_voices[size_t(L.shown)].lane == i &&
                    (shownLoop < 0 || m_onsetAt[i] > m_onsetAt[shownLoop]))
                    shownLoop = i;
            }
        if (shownLoop < 0)
            shownLoop = kReplayLane;
        for (int pk = 0; pk < kPubLanes; ++pk) {
            const int k = pk == 0 ? kLiveLane : shownLoop;
            float *d = data + pk * pub::LaneStride;
            const Lane &L = m_lanes[k];
            const ChordVoice *v = L.shown >= 0 ? &m_voices[size_t(L.shown)] : nullptr;
            if (v && (!v->active || v->lane != k))
                v = nullptr;
            // A live chord let go is no longer the chord of the moment: the
            // page falls back to the loop's as soon as the finger lifts,
            // while its tail rings out.
            if (v && k == kLiveLane && v->releasing)
                v = nullptr;
            d[pub::Degree] = v ? float(v->degree) : -1.0f;
            d[pub::Colour] = v ? float(v->colour) : 0.0f;
            d[pub::Style] = v ? float(v->style) : 0.0f;
            d[pub::Level] = v ? std::min(1.0f, v->level * 3.0f) : 0.0f;
            d[pub::Register] = v ? float(v->reg) : 0.0f;
            d[pub::Filter] = v ? v->filter : 0.5f;
            int count = 0;
            float notes[ChordVoice::kNotes];
            // (Not the gamelan's spare bar, which plays the figure's passing
            // notes, nor its jegogan, the root far under the figure: the
            // chord shown is the gangsas'.)
            const bool spare = v && styleDef(v->style).osc == StyleDef::GamelanOsc;
            if (v)
                for (const auto &nt : v->notes)
                    if (nt.ampTarget > 0.05f && count < ChordVoice::kNotes && !(spare && nt.role != ChordVoice::Core))
                        notes[count++] = nt.target;
            sortSmall(notes, count);
            for (int i = 0; i < 6; ++i)
                d[pub::Notes + i] = i < count ? notes[i] : 0.0f;
            d[pub::NoteCount] = float(count);
            d[pub::Sounding] = L.voice >= 0 ? 1.0f : 0.0f;
            float cols[8] = {};
            for (const auto &w : m_voices)
                if (w.active && (pk == 0 ? w.lane == kLiveLane : w.lane >= kReplayLane)) {
                    const int c = ((w.degree % m_count) + m_count) % m_count;
                    if (c < 8)
                        cols[c] = std::max(cols[c], std::min(1.0f, w.level * 3.0f));
                }
            for (int c = 0; c < 8; ++c)
                data[pub::Columns + 8 * pk + c] = cols[c];
        }
        for (int s = 0; s < StyleCount; ++s) {
            data[pub::Gate + s] = m_rhythm[s].gateView;
            data[pub::Pattern + s] = float(m_override >= 0 ? m_override : m_rhythm[s].pattern);
        }
        data[pub::Rate] = float(m_globalRate);
        data[pub::Pump] = m_pumpView;
    }

    int voices() const override {
        int n = 0;
        for (const auto &v : m_voices)
            n += v.active;
        return n;
    }

    std::unique_ptr<PartEngine> twin() const override { return std::make_unique<Engine>(); }

private:
    // The chord a lane holds, as an export's MIDI hears it
    // (AudioContext::note): its voicing's notes, to the nearest semitone,
    // from the moment it is played until it is let go (the sound's own
    // rhythm, a stab's gate, is the sound's, not the notes').
    void tellNotes(int lane, const Voicing *vc, float vel, int offset, AudioContext &ctx) {
        for (int k = 0; k < 4; ++k) {
            const int now = vc && k < vc->count ? int(std::lround(vc->notes[k])) : -1;
            if (now != m_said[lane][k])
                ctx.note(lane * 4 + k, float(now), vel, offset);
            m_said[lane][k] = now;
        }
    }
    int m_said[kLanes][4] = {{-1, -1, -1, -1}, {-1, -1, -1, -1}, {-1, -1, -1, -1}, {-1, -1, -1, -1}, {-1, -1, -1, -1}};

    struct Entry {
        int id = -1, degree = 0, colour = Triad, style = Pad, reg = 0;
        float vel = 0.8f, pressure = 0.5f, big = 0, filter = 0.5f, posY = 0.5f;
        int voice = -1; // the voice sounding it while it is held
        Shape shape;    // and what it sounded there, for when it is the lane's chord again
        Voicing vc;
    };
    // The chords held in one lane (live, or a loop's), newest last: every one
    // sounds, a voice each, and the newest is the lane's chord of the moment
    // (lifting it hands that to the one under it).
    struct Lane {
        Entry stack[12];
        int depth = 0;
        int voice = -1; // the voice sounding the front chord while it is held
        int shown = -1; // the voice to show: the front, or the last one ringing out
        Shape shape;
        Voicing last;
        bool hasLast = false;
        int lastReg = 0;
        float lastBass = 0; // the steel's low string under the last chord, for the bar's slide
    };
    // A style's gate, and where it is in the bar.
    struct Rhythm {
        int pattern = Hold;
        float length = 0.55f, swing = 0;
        long lastHit = -1;
        float gateSm = 1;
        bool wasOn = false;
        long lastBeat = -1;
        bool beatWasOn = false;
        float gateView = 0;
        GateBlock gate;
    };

    static int find(const Lane &L, int id) {
        for (int i = 0; i < L.depth; ++i)
            if (L.stack[i].id == id)
                return i;
        return -1;
    }
    static void remove(Lane &L, int id) {
        const int at = find(L, id);
        if (at < 0)
            return;
        for (int i = at; i + 1 < L.depth; ++i)
            L.stack[i] = L.stack[i + 1];
        --L.depth;
    }
    // The voice sounding a held chord, if it still is.
    ChordVoice *voiceOf(int lane, const Entry &e) {
        if (e.voice < 0)
            return nullptr;
        ChordVoice &v = m_voices[size_t(e.voice)];
        return v.active && !v.releasing && v.id == e.id && v.lane == lane ? &v : nullptr;
    }
    ChordVoice *current(Lane &L) {
        if (L.voice < 0)
            return nullptr;
        ChordVoice &v = m_voices[size_t(L.voice)];
        return v.active && !v.releasing ? &v : nullptr;
    }
    const ChordVoice *current(const Lane &L) const {
        if (L.voice < 0)
            return nullptr;
        const ChordVoice &v = m_voices[size_t(L.voice)];
        return v.active && !v.releasing ? &v : nullptr;
    }

    // How long a chord takes to fall away when a new one takes its place.
    static constexpr float kDamp = 0.02f;
    // The loop's level under a different chord held live (−9 dB).
    static constexpr float kLiveDuck = 0.355f;

    // Lets a voice go: its own release, or a faster one (seconds) when given.
    void release(ChordVoice &v, float fast = 0) {
        // A gamelan let go in the middle of its kotekan does not just stop:
        // its players end together on the next stroke, an accent damped at
        // once (the angsel), and only then does it fade (see strikeTines).
        // A chord taking its place, or a fast release, cancels that.
        if (fast <= 0 && !v.releasing && v.delay <= 0 && styleDef(v.style).osc == StyleDef::GamelanOsc &&
            effectivePattern(v.style) != Hold) {
            v.releasing = true;
            v.angselDue = true;
            v.angselWait = int(kAngselWait * m_rate);
            return;
        }
        if (v.angselDue) {
            v.angselDue = false;
            for (auto &nt : v.notes)
                nt.pluckIn = -1;
        }
        if (fast > 0)
            v.amp.cr = std::max(v.amp.cr, 1.0f - std::exp(-1.0f / (fast * m_rate)));
        v.releasing = true;
        // A stab still waiting for its hit plays it anyway, for its shortest
        // ring, and then lets go: a tap between hits is heard on the next.
        if (v.delay > 0) {
            v.lateRelease = true;
            return;
        }
        v.amp.off();
        v.filt.off();
        if (styleDef(v.style).osc == StyleDef::FeltOsc)
            releaseFeltNotes(v, fast);
        // The acoustic's fretting hand lifts: the fretted strings stop, the
        // open ones ring on.
        if (styleDef(v.style).osc == StyleDef::AcousticOsc)
            for (auto &nt : v.notes)
                if (nt.fret != 0)
                    nt.steel.damp(fast > 0 ? fast : 0.09f);
        if (isKeys(styleDef(v.style)))
            releaseKeys(v, fast);
    }

    // The studio's key changed under held chords: they move to the new key
    // the way they would move to a new chord.
    void checkKey(AudioContext &ctx) {
        const Tuning &t = ctx.harmony().tuning;
        if (t.root() == m_keyRoot && t.familyIndex() == m_keyFamily && t.brightnessIndex() == m_keyBright &&
            t.just() == m_keyJust)
            return;
        const bool first = m_keyRoot < 0;
        m_keyRoot = t.root();
        m_keyFamily = t.familyIndex();
        m_keyBright = t.brightnessIndex();
        m_keyJust = t.just();
        m_count = t.degreesPerOctave();
        // The sitar's sympathetic strings retune to the key: its notes
        // upwards from the first at or above E4, as many as there are strings.
        double low = t.baseMidi();
        while (low < 64.0)
            low += 12.0;
        while (low >= 76.0)
            low -= 12.0;
        for (int k = 0; k < Tarab::kStrings; ++k)
            m_tarab.tune(k, float(low + t.degreeSemis(k) - t.degreeSemis(0)));
        // The felt piano's sympathetic strings follow the key (6 tones from E3 up).
        float feltKey[feltpiano::Soundboard::kSymp];
        double fLow = t.baseMidi();
        while (fLow < 52.0)
            fLow += 12.0;
        while (fLow >= 64.0)
            fLow -= 12.0;
        for (int k = 0; k < feltpiano::Soundboard::kSymp; ++k)
            feltKey[k] = float(fLow + t.degreeSemis(k) - t.degreeSemis(0));
        m_feltBoard.tuneKey(feltKey, feltpiano::Soundboard::kSymp);
        // The chikari: the tonic from C5 up, and its octave.
        m_tarab.tuneChikari(float(low < 72.0 ? low + 12.0 : low));
        if (first)
            return;
        for (int k = 0; k < kLanes; ++k) {
            Lane &L = m_lanes[k];
            for (int i = 0; i < L.depth; ++i)
                if (voiceOf(k, L.stack[i]))
                    sound(k, L.stack[i], 0, false, ctx, false);
        }
    }

    // The loop's lane whose chord is the loop's now: the newest held, or -1.
    int loopLane() const {
        int best = -1;
        for (int i = kReplayLane; i < kLanes; ++i)
            if (current(m_lanes[i]) && (best < 0 || m_onsetAt[i] > m_onsetAt[best]))
                best = i;
        return best;
    }

    // A degree as its column on the pad: the same chord in any octave.
    int column(int degree) const { return ((degree % m_count) + m_count) % m_count; }

    int effectivePattern(int style) const { return m_override >= 0 ? m_override : m_rhythm[style].pattern; }

    // A struck sound under a gate speaks on the gate's hits: a chord landing
    // between them waits (in samples, returned) for the next one, so an
    // organ on the offbeat never stabs the downbeat because a finger moved
    // there. A chord up to about 100 ms late for a hit strikes at once:
    // that is a player a little behind, not one aiming between the hits.
    int waitForHit(int style, const Transport &tr, int offset) const {
        const int pattern = effectivePattern(style);
        if (!styleDef(style).retrig || pattern == Hold)
            return 0;
        const GateDef &g = gateDef(pattern);
        const double stepsPerBeat = double(g.steps * m_globalRate) / kBeatsPerBar;
        const double pos = tr.beatAt(offset) * stepsPerBeat;
        const long k = long(std::floor(pos));
        long last = k;
        while (g.hits[((last % g.steps) + g.steps) % g.steps] == '.' && last > k - g.steps)
            --last;
        const double lateSeconds = (pos - double(last)) / stepsPerBeat * tr.secondsPerBeat();
        if (g.hits[((last % g.steps) + g.steps) % g.steps] != '.' && lateSeconds < 0.105)
            return 0;
        long next = k + 1;
        while (g.hits[next % g.steps] == '.' && next < k + g.steps)
            ++next;
        return int((double(next) - pos) / stepsPerBeat / tr.beatsPerSample);
    }

    // Plays one of the lane's held chords, in a voice of its own: a fresh
    // onset (a finger landing) or a change to the chord it already sounds (a
    // slide to another colour, a register step, a key change). The newest
    // held is the lane's chord of the moment: what the studio is told, what
    // the page shows and what the next chord voice-leads from.
    void sound(int lane, Entry &e, int offset, bool fresh, AudioContext &ctx, bool tell = true) {
        Lane &L = m_lanes[lane];
        const bool front = L.depth > 0 && &e == &L.stack[L.depth - 1];
        const Tuning &t = ctx.harmony().tuning;
        m_count = t.degreesPerOctave();
        const StyleDef &sd = styleDef(e.style);
        const Shape shape = shapeOf(t, e.degree, e.colour);
        const double centre = sd.centre + 3.5 * e.reg;
        const Voicing *prev = L.hasLast && L.lastReg == e.reg ? &L.last : nullptr;
        Voicing vc = voiceChord(t, shape, centre, sd.spread, prev);
        const double rootMidi = t.baseMidi() + t.degreeSemis(e.degree);
        if (sd.osc == StyleDef::DriveOsc)
            vc = driveVoicing(t, shape, e.colour, rootMidi, e.reg);
        bends(t, rootMidi, vc);
        ChordVoice *cur = voiceOf(lane, e);
        ChordVoice *now = nullptr;
        // (A guitarist changing chord strums the new shape: the acoustic
        // never glides from one chord to the next.)
        if (cur && cur->style == e.style && !fresh && sd.osc != StyleDef::AcousticOsc) {
            cur->degree = e.degree;
            cur->colour = e.colour;
            cur->reg = e.reg;
            cur->pressure = e.pressure;
            cur->big = e.big;
            cur->filter = e.filter;
            morph(*cur, vc, rootMidi);
            now = cur;
        } else {
            if (cur)
                release(*cur, kDamp);
            ChordVoice &v = allocate();
            start(v, e, lane, vc, rootMidi, offset);
            e.voice = int(&v - m_voices.data());
            now = &v;
        }
        e.shape = shape;
        e.vc = vc;
        // The accordion's left hand: its bass button on the root, in the
        // octave from G2, and the fifth of the key over it for the
        // alternating bass.
        {
            double bass = rootMidi;
            while (bass >= 55.0)
                bass -= 12.0;
            while (bass < 43.0)
                bass += 12.0;
            now->bassMidi = float(bass);
            double fifth = interval(t, e.degree, 1);
            for (int k = 2; k < m_count; ++k)
                if (std::fabs(interval(t, e.degree, k) - 7.0) < std::fabs(fifth - 7.0))
                    fifth = interval(t, e.degree, k);
            now->fifthSemis = float(fifth);
        }
        if (!front)
            return;
        L.voice = e.voice;
        if (L.voice >= 0 && sd.osc == StyleDef::SteelOsc)
            L.lastBass = m_voices[size_t(L.voice)].notes[4].target;
        L.shown = L.voice;
        L.last = vc;
        L.hasLast = true;
        L.lastReg = e.reg;
        // When the lane's chord last became a different one, for the loop's
        // step back (an On has set it already).
        if (!fresh && column(shape.tones[0]) != column(L.shape.tones[0]))
            m_onsetAt[lane] = ctx.transport().beatAt(offset);
        L.shape = shape;
        if (tell)
            announce(lane, ctx);
        tellNotes(lane, L.voice >= 0 ? &vc : nullptr, e.vel, offset, ctx);
    }

    // How far each note of a voicing may bend: up to the next note of the
    // key (the sitar's meend, at most two semitones), and, for the pedal
    // steel's pedals, the third up to the fourth and the fifth up to the
    // sixth (the next note of the key above each), the others not at all.
    static void bends(const Tuning &t, double rootMidi, Voicing &vc) {
        const int count = t.degreesPerOctave();
        for (int k = 0; k < vc.count; ++k) {
            const double m = vc.notes[k];
            double next = m + 2.0;
            for (int d = 0; d < 10 * count; ++d) {
                const double p = t.baseMidi() + t.degreeSemis(d);
                if (p > m + 0.5) {
                    next = std::min(next, p);
                    break;
                }
            }
            vc.lift[k] = float(next - m);
            const double above = std::fmod(m - rootMidi + 1200.0, 12.0);
            const bool third = above > 2.5 && above < 4.5, fifth = above > 6.5 && above < 7.5;
            vc.pedal[k] = third || fifth ? vc.lift[k] : 0.0f;
            vc.pedalOf[k] = third ? 1 : fifth ? 2 : 0;
            // The root's note of the key below: the knee lever's E-lower,
            // which turns the chord's root into its seventh.
            vc.lower[k] = 0;
            if (above < 0.5 || above > 11.5) {
                double prevNote = m - 2.0;
                for (int d = 10 * count; d > -10 * count; --d) {
                    const double p = t.baseMidi() + t.degreeSemis(d);
                    if (p < m - 0.5) {
                        prevNote = std::max(prevNote, p);
                        break;
                    }
                }
                vc.lower[k] = float(prevNote - m);
            }
        }
    }

    // The chord of the moment for Bass, Arp and Lead. A chord held live wins
    // over a loop's while the finger is down.
    void announce(int lane, AudioContext &ctx) {
        if (lane >= kReplayLane && (current(m_lanes[kLiveLane]) || lane != loopLane()))
            return;
        const Shape &s = m_lanes[lane].shape;
        if (s.count > 0)
            ctx.setChord(s.tones[0], s.tones, s.count);
    }

    ChordVoice &allocate() {
        for (auto &v : m_voices)
            if (!v.active)
                return v;
        // All busy: take the quietest one ringing out, else the oldest.
        ChordVoice *best = nullptr;
        for (auto &v : m_voices)
            if (v.releasing && (!best || v.level < best->level))
                best = &v;
        if (!best)
            for (auto &v : m_voices)
                if (!best || v.born < best->born)
                    best = &v;
        for (auto &L : m_lanes) {
            if (L.voice == int(best - m_voices.data()))
                L.voice = -1;
            for (int i = 0; i < L.depth; ++i)
                if (L.stack[i].voice == int(best - m_voices.data()))
                    L.stack[i].voice = -1;
        }
        freeFeltNotes(*best);
        return *best;
    }

    // The steel's low string: the chord's root in the octave from E2, where
    // an E9 neck's low strings lie (B2, D3, E3), under the chord.
    static float steelBass(double rootMidi) {
        double r = rootMidi;
        while (r >= 52.0)
            r -= 12.0;
        while (r < 40.0)
            r += 12.0;
        return float(r);
    }

    // The gamelan's jegogan: the chord's root in the octave from G2, an
    // octave or two under the gangsas' figure.
    static float jegoganOf(double rootMidi) {
        double r = rootMidi;
        while (r >= 55.0)
            r -= 12.0;
        while (r < 43.0)
            r += 12.0;
        return float(r);
    }

    // Where the doublings go: the root an octave under the lowest note (pads,
    // and any chord played with a flat finger), the top note an octave over
    // (a flat finger). 0 when there is no room.
    static void doublings(const Voicing &vc, double rootMidi, float &low, float &top) {
        double r = rootMidi;
        while (r > vc.notes[0] - 0.5)
            r -= 12.0;
        while (r < 48.0)
            r += 12.0;
        low = r < vc.notes[0] - 0.5 ? float(r) : 0.0f;
        top = vc.notes[vc.count - 1] + 12.0f <= 98.0f ? vc.notes[vc.count - 1] + 12.0f : 0.0f;
    }

    void start(ChordVoice &v, const Entry &e, int lane, const Voicing &vc, double rootMidi, int offset) {
        const StyleDef &sd = styleDef(e.style);
        v.active = true;
        v.releasing = false;
        v.id = e.id;
        v.lane = lane;
        v.style = e.style;
        v.degree = e.degree;
        v.colour = e.colour;
        v.reg = e.reg;
        v.born = ++m_age;
        v.delay = offset;
        v.vel = e.vel;
        v.pressure = v.pressureSm = e.pressure;
        v.big = v.bigSm = e.big;
        v.filter = v.filterSm = e.filter;
        v.posY = v.posYSm = e.posY;
        freeFeltNotes(v);
        v.level = 0;
        v.strike = 1;
        v.strikeRise = false;
        v.clickEnv = 1;
        v.graceEnv = 1;
        v.graceHold = int(0.06f * m_rate);
        v.minHold = int(0.11f * m_rate);
        v.lateRelease = false;
        v.glideCoef = 1.0f - std::exp(-float(kBlock) / (std::max(sd.glide, 0.005f) * m_rate));
        v.amp.set(sd.a, sd.d, sd.s, sd.r, m_rate);
        v.filt.set(0.001f, sd.envDecay, 0.0f, 0.3f, m_rate);
        v.amp.v = 0;
        v.filt.v = 0;
        v.amp.on();
        v.filt.on();
        v.ladL.reset();
        v.ladR.reset();
        v.svfL.reset();
        v.svfR.reset();
        v.clickBp.reset();
        // The hammer's, the key click's, the thumb's and the mallet's
        // noise; the accordion's, the air through an opening valve.
        v.clickBp.set(e.style == Piano       ? 2600.0f
                      : e.style == Keys      ? 1300.0f
                      : e.style == Kalimba   ? 1200.0f
                      : e.style == Gamelan   ? 1600.0f
                      : e.style == Accordion ? 2200.0f
                                             : 3400.0f,
                      e.style == Kalimba || e.style == Gamelan || e.style == Accordion ? 0.8f : 1.2f, m_rate);
        // (The thumb and the mallet are soft: nothing of them above about
        // 6 kHz.)
        v.clickLp.y = 0;
        v.clickLp.set(6000.0f, m_rate);
        // The kalimba's box (its air at 250 Hz, its wood at 1.1 kHz), its
        // bottle caps' rattle (a ringing band at 3.6 kHz, then a fourth-order
        // low-pass at 6 kHz) and its nail's tick (a broader band around
        // 3 kHz, through the same low-pass); the accordion's valve knock; the
        // gamelan's mallet, second-order low-passed at 5 kHz after its band.
        for (Svf *f : {&v.bodyA, &v.bodyB, &v.buzzBp, &v.buzzLp, &v.capLp2, &v.nailBp, &v.hollow})
            f->reset();
        // The kalimba box's hollow, its air under the sound hole: low and
        // ringing a little (a "boomp" under each pluck, some 90 ms long).
        v.hollow.set(kHollowHz, 6.0f, m_rate);
        v.thump = 0;
        v.bodyA.set(e.style == Accordion ? 350.0f : 250.0f, e.style == Accordion ? 1.5f : 3.0f, m_rate);
        v.bodyB.set(1100.0f, 2.5f, m_rate);
        v.buzzBp.set(3600.0f, 8.0f, m_rate);
        v.buzzLp.set(e.style == Gamelan ? 5000.0f : 6000.0f, e.style == Gamelan ? 0.707f : 0.541f, m_rate);
        v.capLp2.set(6000.0f, 1.307f, m_rate);
        v.nailBp.set(3000.0f, 1.2f, m_rate);
        v.capTick = 0;
        v.nail = 0;
        v.walk[0] = v.walk[1] = 0;
        v.angselDue = false;
        v.angselChoke = -1;
        v.lastStruck[0] = v.lastStruck[1] = -1;
        v.hits = 0;
        v.bellows = e.pressure;
        v.shake = 1;
        v.flutter = 0;
        v.knock = 1;
        // On a Stradella gate the left hand presses its bass button as the
        // chord starts, so even a tap between the gate's hits speaks; on any
        // other the right hand's chord sounds at once.
        const bool buttons = sd.osc == StyleDef::ReedOsc && stradella(effectivePattern(e.style));
        v.lhBass = 0;
        v.lhBassTo = buttons ? 1.0f : 0.0f;
        v.lhChord = v.lhChordTo = buttons ? 0.0f : 1.0f;
        v.basses = buttons ? 1 : 0;
        v.bassOnFifth = false;
        v.bend = v.bendA = v.lever = 0;
        v.sustRef = 0;
        v.sustGain = 1;
        v.held = 0;
        v.vib = 0;
        if (sd.osc == StyleDef::SteelOsc)
            swellIn(v, e.pressure);
        v.upStroke = false;
        v.sinceStrum = -1; // the guitar strums its first chord as it starts
        // The unison: detunes spread symmetrically with the outer pair
        // furthest, each saw panned its own way. The organ and the piano use
        // two copies a few cents apart, one each side.
        static const float spread7[] = {0.0f, -0.29f, 0.31f, -0.62f, 0.6f, -1.0f, 0.97f};
        static const float spread5[] = {0.0f, -0.42f, 0.4f, -1.0f, 0.95f};
        static const float spread4[] = {-0.22f, 0.24f, -1.0f, 0.93f};
        const bool saw = sd.osc == StyleDef::Saw;
        const float *sp = sd.unison >= 7 ? spread7 : sd.unison == 5 ? spread5 : spread4;
        v.unison = saw ? std::min(sd.unison, ChordVoice::kUnison) : 2;
        for (int u = 0; u < ChordVoice::kUnison; ++u) {
            // The organ and the piano: a centre copy in tune and a side copy
            // detuned (see renderVoice), so they widen without thinning in mono.
            const float d = saw ? (u < v.unison ? sp[u] : 0.0f) : (u == 0 ? 0.0f : 1.0f);
            v.ratio[u] = std::exp2(d * sd.detune / 1200.0f);
            const float pan = saw ? clampf(-d * sd.width * 1.05f, -1.0f, 1.0f) : (u == 0 ? -sd.width : sd.width);
            v.panL[u] = std::sqrt(0.5f * (1.0f - pan));
            v.panR[u] = std::sqrt(0.5f * (1.0f + pan));
        }
        float low = 0, top = 0;
        doublings(vc, rootMidi, low, top);
        // The guitar's strings all start at once and its strum plucks them
        // in turn (see strum), the same way on every hit of its gate; the
        // kalimba's tines and the gamelan's bars are struck one by one (see
        // strikeTines).
        const bool strings = sd.osc == StyleDef::PluckedOsc || sd.osc == StyleDef::SitarOsc ||
                             sd.osc == StyleDef::SteelOsc || sd.osc == StyleDef::KalimbaOsc ||
                             sd.osc == StyleDef::GamelanOsc || sd.osc == StyleDef::NylonOsc ||
                             sd.osc == StyleDef::FeltOsc || sd.osc == StyleDef::CleanOsc ||
                             sd.osc == StyleDef::FmEpOsc ||
                             sd.osc == StyleDef::AcousticOsc ||
                             sd.osc == StyleDef::DriveOsc || isKeys(sd);
        const float noteStrum = strings ? 0.0f : sd.strum;
        // A gamelan player damps the bars of the last chord as the new one is
        // struck (tetekep), and the pedal steel's bar lifts off the last
        // chord's strings: neither is left ringing under the new chord.
        if (sd.osc == StyleDef::GamelanOsc || sd.osc == StyleDef::SteelOsc || sd.osc == StyleDef::NylonOsc ||
            sd.osc == StyleDef::CleanOsc || sd.osc == StyleDef::AcousticOsc || sd.osc == StyleDef::DriveOsc)
            for (auto &o : m_voices)
                if (&o != &v && o.active && o.releasing && o.lane == lane && o.style == e.style)
                    release(o, sd.osc == StyleDef::SteelOsc   ? 0.03f
                               : sd.osc == StyleDef::NylonOsc ? 0.045f
                               : sd.osc == StyleDef::DriveOsc ? 0.02f
                                                              : 0.055f);
        // The bar slides into the chord from where it was: each string from
        // the last chord's nearest note, if it is within a fourth.
        const Lane &L = m_lanes[lane];
        const bool slide = sd.osc == StyleDef::SteelOsc && L.hasLast;
        for (int k = 0; k < ChordVoice::kNotes; ++k) {
            auto &nt = v.notes[k];
            nt.delay = 0;
            nt.onset = 1;
            nt.exists = true;
            nt.ampPrev = nt.amp = nt.ampTarget = 0;
            for (float &p : nt.phase)
                p = v.rng.unit();
            nt.phase2[0] = nt.phase2[1] = 0;
            nt.pluckIn = nt.chokeIn = -1;
            if (sd.osc == StyleDef::PluckedOsc)
                nt.string.clear();
            if (sd.osc == StyleDef::SitarOsc || sd.osc == StyleDef::SteelOsc)
                nt.wire.clear();
            if (sd.osc == StyleDef::ChamberOsc)
                nt.chamber.startFresh(k);
            if (sd.osc == StyleDef::NylonOsc)
                nt.nylon.clear();
            if (sd.osc == StyleDef::ChoirOsc)
                nt.choir.startFresh(k);
            if (sd.osc == StyleDef::CleanOsc)
                nt.clean.clear();
            if (sd.osc == StyleDef::BrassOsc)
                nt.brass.startFresh(k);
            if (sd.osc == StyleDef::FmEpOsc)
                nt.fm.keyOff(); // (a stolen voice's notes let go, then are struck again)
            if (sd.osc == StyleDef::AcousticOsc) {
                nt.steel.clear();
                nt.fret = -1;
                nt.pluckUp = false;
            }
            if (sd.osc == StyleDef::DriveOsc)
                nt.drive.clear();
            if (sd.osc == StyleDef::WurliOsc)
                nt.wurli.clear();
            if (sd.osc == StyleDef::ClavOsc) {
                nt.clav.clear();
                nt.clav.setPickup(v.posY, true);
            }
            if (sd.osc == StyleDef::VibesOsc) {
                nt.vibes.reset();
                nt.vibes.hit(0.6f + 0.4f * v.vel);
            }
            nt.ring = nt.ringPeak = 0;
            nt.ringRise = 0;
            nt.ringDecay = 1;
            nt.m2 = nt.m3 = nt.m4 = nt.m5 = nt.drop = 0;
            nt.bloom = 1;
            nt.side = nt.sideTo = 0;
            if (sd.osc == StyleDef::GamelanOsc)
                for (int j = 0; j < 10; ++j) {
                    const float ph = v.rng.unit();
                    nt.osc[j][0] = std::cos(kTwoPi * ph);
                    nt.osc[j][1] = std::sin(kTwoPi * ph);
                }
            // Each of the accordion's reeds speaks 8 to 22 ms after its valve
            // opens.
            nt.speak = sd.osc == StyleDef::ReedOsc ? 0.0f : 1.0f;
            nt.speakIn = sd.osc == StyleDef::ReedOsc ? int((0.008f + 0.014f * v.rng.unit()) * m_rate) : 0;
            nt.lift = nt.pedal = nt.lower = 0;
            nt.pedalOf = 0;
            nt.feltSlot = -1;
            nt.capLift = nt.lastPhase = 0;
            if (k < vc.count) {
                nt.role = ChordVoice::Core;
                nt.midi = nt.target = vc.notes[k];
                nt.lift = vc.lift[k];
                nt.pedal = vc.pedal[k];
                nt.pedalOf = vc.pedalOf[k];
                nt.lower = vc.lower[k];
                if (slide) {
                    float from = nt.target, best = 1e9f;
                    for (int j = 0; j < L.last.count; ++j)
                        if (std::fabs(L.last.notes[j] - nt.target) < best) {
                            best = std::fabs(L.last.notes[j] - nt.target);
                            from = L.last.notes[j];
                        }
                    if (best <= 5.0f)
                        nt.midi = from;
                }
                nt.amp = nt.ampPrev = nt.ampTarget = 1;
                nt.delay = int(noteStrum * float(k) * m_rate);
                nt.onset = nt.delay > 0 ? 0.0f : 1.0f;
            } else if (k == 4) {
                nt.role = ChordVoice::Low;
                // (The gamelan's is its spare bar, tuned as it is struck:
                // see strikeTines. The steel's and nylon's are their low bass
                // strings under the chord, E2..D#3.)
                const bool steel = sd.osc == StyleDef::SteelOsc;
                const bool nylon = sd.osc == StyleDef::NylonOsc;
                const bool clean = sd.osc == StyleDef::CleanOsc;
                nt.exists = (low > 0 || sd.osc == StyleDef::GamelanOsc || steel || nylon || clean) &&
                            sd.osc != StyleDef::DriveOsc;
                nt.midi = nt.target = (steel || nylon || clean) ? steelBass(rootMidi) : low > 0 ? low : vc.notes[0];
                if (slide && std::fabs(L.lastBass - nt.target) <= 5.0f)
                    nt.midi = L.lastBass;
                nt.amp = nt.ampPrev = nt.ampTarget = lowAmp(sd, v.big, nt.exists);
            } else if (k == 5) {
                nt.role = ChordVoice::Top;
                // (The gamelan's is its jegogan, the big bar under the
                // ensemble, on the chord's root: see strikeTines.)
                // (DRIVE's is its barre shape's fifth string: see driveVoicing.)
                const bool jegogan = sd.osc == StyleDef::GamelanOsc;
                const bool drive = sd.osc == StyleDef::DriveOsc;
                nt.exists = drive ? vc.driveTop > 0 : top > 0 || jegogan;
                nt.midi = nt.target = drive     ? (vc.driveTop > 0 ? vc.driveTop : vc.notes[vc.count - 1])
                                      : jegogan ? jegoganOf(rootMidi)
                                      : top > 0 ? top
                                                : vc.notes[vc.count - 1];
                nt.amp = nt.ampPrev = nt.ampTarget = topAmp(sd, v.big, nt.exists);
                nt.delay = int(noteStrum * float(vc.count) * m_rate);
                nt.onset = nt.delay > 0 ? 0.0f : 1.0f;
            } else {
                nt.role = ChordVoice::Core;
                nt.midi = nt.target = vc.notes[0];
            }
        }
        if (sd.osc == StyleDef::AcousticOsc)
            fretShape(v, vc, rootMidi, e.reg);
    }

    // The acoustic plays the chord as a guitarist's hand holds it: notes[k]
    // is string k (E2 A2 D3 G3 B3 E4), at the fret the chord book gives it
    // (see acoustic::findShape), muted strings silent. In a tuning off the
    // twelve equal semitones there is no fretboard to look up: the voicing's
    // notes over a bass root are played on the strings nearest them.
    void fretShape(ChordVoice &v, const Voicing &vc, double rootMidi, int reg) {
        int rel[4], n = 0;
        bool tempered = std::fabs(rootMidi - std::round(rootMidi)) < 0.08;
        for (int k = 0; k < vc.count && n < 4; ++k) {
            const double d = vc.notes[k] - rootMidi;
            tempered &= std::fabs(d - std::round(d)) < 0.08;
            rel[n++] = int(((long(std::lround(d)) % 12) + 12) % 12);
        }
        acoustic::Shape sh;
        if (tempered && n > 0)
            sh = m_shapes.get(int(((std::lround(rootMidi) % 12) + 12) % 12), rel, n, reg);
        for (int k = 0; k < ChordVoice::kNotes; ++k) {
            auto &nt = v.notes[k];
            nt.role = ChordVoice::Core;
            nt.delay = 0;
            nt.onset = 1;
            nt.fret = -1;
        }
        if (sh.valid) {
            for (int k = 0; k < acoustic::kStrings; ++k) {
                auto &nt = v.notes[k];
                const bool on = sh.fret[k] >= 0;
                nt.exists = on;
                nt.fret = int8_t(on ? sh.fret[k] - sh.capo : -1); // 0: open (at the capo)
                nt.midi = nt.target = on ? sh.midi[k] : float(acoustic::kOpenMidi[k]);
                nt.amp = nt.ampPrev = nt.ampTarget = on ? 1.0f : 0.0f;
            }
            m_acBody.setCapo(sh.capo);
            return;
        }
        // The fallback: the root low, the voicing over it.
        m_acBody.setCapo(0);
        float notes[ChordVoice::kNotes];
        int count = 0;
        notes[count++] = steelBass(rootMidi);
        for (int k = 0; k < vc.count && count < ChordVoice::kNotes; ++k)
            notes[count++] = vc.notes[k];
        sortSmall(notes, count);
        for (int k = 0; k < ChordVoice::kNotes; ++k) {
            auto &nt = v.notes[k];
            const bool on = k < count;
            nt.exists = on;
            nt.midi = nt.target = on ? notes[k] : 60.0f;
            nt.fret = on ? int8_t(std::clamp(int(std::lround(notes[k])) - acoustic::kOpenMidi[std::min(k, 5)], 1, 15))
                         : int8_t(-1);
            nt.amp = nt.ampPrev = nt.ampTarget = on ? 1.0f : 0.0f;
        }
    }

    // The doublings' levels. The steel's flat finger is the knee lever, not
    // a doubling: its low string is always there, a root under the chord.
    // The gamelan's spare bar and jegogan and the kalimba's low tine are
    // always open: they sound only when struck.
    static float lowAmp(const StyleDef &sd, float big, bool has) {
        if (sd.osc == StyleDef::VibesOsc)
            return 0.0f; // four mallets: the chord's own notes, no doublings
        if (sd.osc == StyleDef::SteelOsc)
            return has ? kSteelLow : 0.0f;
        if (sd.osc == StyleDef::NylonOsc)
            return has ? 1.18f : 0.0f;
        if (sd.osc == StyleDef::CleanOsc)
            return has ? 0.78f : 0.0f;
        if (sd.osc == StyleDef::GamelanOsc || sd.osc == StyleDef::KalimbaOsc)
            return has ? 1.0f : 0.0f;
        return has ? (sd.spread ? 0.5f : 0.0f) + 0.45f * big : 0.0f;
    }
    static float topAmp(const StyleDef &sd, float big, bool has) {
        if (sd.osc == StyleDef::VibesOsc)
            return 0.0f;
        if (sd.osc == StyleDef::GamelanOsc || sd.osc == StyleDef::DriveOsc)
            return has ? 1.0f : 0.0f;
        return has && sd.osc != StyleDef::SteelOsc ? 0.55f * big : 0.0f;
    }

    // The steel's volume pedal: a light touch swells the chord in slowly
    // (0.8 s), a firm one quickly (0.25 s). The envelope is squared as it
    // plays (see renderVoice), so the swell starts gently and arrives
    // smoothly, a foot easing the pedal down, not a soft attack.
    void swellIn(ChordVoice &v, float pressure) {
        const StyleDef &sd = styleDef(Steel);
        const float u = clampf((pressure - 0.2f) / 0.6f, 0.0f, 1.0f);
        v.swell = 0.8f - 0.55f * u;
        v.amp.set(v.swell / 1.61f, sd.d, sd.s, sd.r, m_rate);
    }

    // The voices of the sounding chord walk to the notes of the next one,
    // each to the nearest new note; a voice with nowhere to go fades out as it
    // glides, and a new note fades in where it belongs.
    void morph(ChordVoice &v, const Voicing &vc, double rootMidi) {
        int owned[4], used = 0;
        bool taken[4] = {};
        for (int k = 0; k < 4; ++k)
            if (v.notes[k].ampTarget > 0.01f)
                owned[used++] = k;
        bool assigned[4] = {};
        for (int i = 0; i < vc.count; ++i) {
            int best = -1;
            float dist = 1e9f;
            for (int j = 0; j < used; ++j)
                if (!taken[j] && std::fabs(v.notes[owned[j]].target - vc.notes[i]) < dist) {
                    dist = std::fabs(v.notes[owned[j]].target - vc.notes[i]);
                    best = j;
                }
            if (best >= 0) {
                taken[best] = true;
                auto &nt = v.notes[owned[best]];
                if (styleDef(v.style).osc == StyleDef::FeltOsc && std::fabs(nt.target - vc.notes[i]) > 0.25f) {
                    if (nt.feltSlot >= 0) {
                        m_feltNotes[size_t(nt.feltSlot)].release(0.040f);
                        nt.feltSlot = -1;
                    }
                    nt.pluckIn = 0;
                    nt.pluckAmp = 0.85f;
                }
                // The FM EP's hand moves to the new keys and strikes them.
                if (styleDef(v.style).osc == StyleDef::FmEpOsc && std::fabs(nt.target - vc.notes[i]) > 0.25f) {
                    nt.midi = vc.notes[i];
                    nt.pluckIn = 0;
                    nt.pluckAmp = 1.0f;
                }
                // A keyboard's chord moving: the fingers that change key
                // strike the new one (the key they leave lets its damper fall).
                if (isKeys(styleDef(v.style)) && std::fabs(nt.target - vc.notes[i]) > 0.25f) {
                    nt.pluckIn = 0;
                    nt.pluckAmp = 0.85f;
                }
                nt.target = vc.notes[i];
                nt.lift = vc.lift[i];
                nt.pedal = vc.pedal[i];
                nt.pedalOf = vc.pedalOf[i];
                nt.lower = vc.lower[i];
                if (styleDef(v.style).osc == StyleDef::ChamberOsc && dist > 0.5f)
                    nt.chamber.breathe();
                if (styleDef(v.style).osc == StyleDef::ChoirOsc && dist > 0.5f)
                    nt.choir.breathe();
                if (styleDef(v.style).osc == StyleDef::BrassOsc && dist > 0.5f)
                    nt.brass.breathe();
                if (styleDef(v.style).osc == StyleDef::VibesOsc && dist > 0.5f)
                    nt.vibes.hit(0.6f + 0.4f * v.vel);
                assigned[i] = true;
            }
        }
        for (int i = 0; i < vc.count; ++i) {
            if (assigned[i])
                continue;
            for (int k = 0; k < 4; ++k) {
                auto &nt = v.notes[k];
                if (nt.ampTarget > 0.01f || nt.amp > 0.02f)
                    continue;
                nt.midi = nt.target = vc.notes[i];
                nt.lift = vc.lift[i];
                nt.pedal = vc.pedal[i];
                nt.pedalOf = vc.pedalOf[i];
                nt.lower = vc.lower[i];
                nt.amp = nt.ampPrev = 0;
                nt.ampTarget = 1;
                nt.delay = 0;
                nt.pluckIn = 0; // a string fading in is plucked, a tine or bar struck (the others ignore it)
                nt.pluckAmp = 0.7f * v.vel;
                nt.pluckMute = 0;
                // An accordion's new reed speaks late, with its valve's knock
                // and a breath of air.
                nt.speak = 0;
                nt.speakIn = int((0.008f + 0.014f * v.rng.unit()) * m_rate);
                if (v.style == Accordion) {
                    v.knock = 1;
                    v.clickEnv = std::max(v.clickEnv, 0.6f);
                }
                if (styleDef(v.style).osc == StyleDef::ChamberOsc)
                    nt.chamber.startFresh(k);
                if (styleDef(v.style).osc == StyleDef::ChoirOsc)
                    nt.choir.startFresh(k);
                if (styleDef(v.style).osc == StyleDef::BrassOsc)
                    nt.brass.startFresh(k);
                if (styleDef(v.style).osc == StyleDef::VibesOsc)
                    nt.vibes.hit(0.6f + 0.4f * v.vel);
                break;
            }
        }
        for (int j = 0; j < used; ++j)
            if (!taken[j]) {
                auto &nt = v.notes[owned[j]];
                float closest = vc.notes[0];
                for (int i = 0; i < vc.count; ++i)
                    if (std::fabs(vc.notes[i] - nt.target) < std::fabs(closest - nt.target))
                        closest = vc.notes[i];
                nt.target = closest;
                nt.ampTarget = 0;
                if (styleDef(v.style).osc == StyleDef::FeltOsc && nt.feltSlot >= 0) {
                    m_feltNotes[size_t(nt.feltSlot)].release();
                    nt.feltSlot = -1;
                }
                if (styleDef(v.style).osc == StyleDef::WurliOsc)
                    nt.wurli.release();
                if (styleDef(v.style).osc == StyleDef::ClavOsc)
                    nt.clav.release();
            }
        float low = 0, top = 0;
        doublings(vc, rootMidi, low, top);
        auto &lo = v.notes[4], &hi = v.notes[5];
        const bool spare = styleDef(v.style).osc == StyleDef::GamelanOsc;
        const bool steel = styleDef(v.style).osc == StyleDef::SteelOsc;
        const bool nylon = styleDef(v.style).osc == StyleDef::NylonOsc;
        const bool clean = styleDef(v.style).osc == StyleDef::CleanOsc;
        const bool drive = styleDef(v.style).osc == StyleDef::DriveOsc;
        lo.exists = (low > 0 || spare || steel || nylon || clean) && !drive;
        if (steel || nylon || clean)
            lo.target = steelBass(rootMidi);
        else if (low > 0 && !spare)
            lo.target = low;
        hi.exists = drive ? vc.driveTop > 0 : top > 0 || spare;
        if (drive) {
            if (hi.exists)
                hi.target = vc.driveTop;
            // A guitarist changes chord by fretting the new shape and
            // strumming it: the whole chord is struck again, at once.
            v.sinceStrum = -1;
        } else if (spare)
            hi.target = jegoganOf(rootMidi);
        else if (hi.exists)
            hi.target = top;
        if (styleDef(v.style).osc == StyleDef::FmEpOsc)
            for (auto *d : {&lo, &hi})
                if (d->exists && d->ampTarget > 0.01f && std::fabs(d->target - d->midi) > 0.25f) {
                    d->midi = d->target;
                    d->pluckIn = 0;
                    d->pluckAmp = 1.0f;
                }
    }

    void computeGate(int style, const Transport &tr, int n, bool used) {
        Rhythm &R = m_rhythm[style];
        GateBlock &G = R.gate;
        const int pattern = effectivePattern(style);
        G.active = pattern != Hold;
        if (!G.active || !used) {
            R.gateSm = G.active ? 0.0f : 1.0f;
            R.gateView = 0;
            R.lastHit = -1;
            R.lastBeat = -1;
            R.wasOn = false;
            return;
        }
        const GateDef &g = gateDef(pattern);
        G.smooth = g.smooth;
        const int S = g.steps;
        G.steps = S;
        G.sixteenths = false;
        for (int k = 1; k < S; k += 2)
            G.sixteenths |= g.hits[k] != '.';
        const double stepsPerBeat = double(S * m_globalRate) / kBeatsPerBar;
        const float atk = 1.0f - std::exp(-1.0f / (0.0012f * m_rate));
        const float rel = 1.0f - std::exp(-1.0f / (0.005f * m_rate));
        const double sw = S == 16 ? double(R.swing) : 0.0;
        for (int i = 0; i < n; ++i) {
            double pos = tr.beatAt(i) * stepsPerBeat;
            if (sw > 0) {
                // Swing: every second sixteenth lands late.
                const double pair = std::floor(pos / 2.0) * 2.0, x = pos - pair;
                pos = pair + (x < 1.0 + sw ? x / (1.0 + sw) : 1.0 + (x - 1.0 - sw) / (1.0 - sw));
            }
            const long k = long(std::floor(pos));
            const int kp = int(((k % S) + S) % S);
            // The hit this moment belongs to: the last one at or before it.
            int back = 0;
            while (back < S && g.hits[(kp - back + S) % S] == '.')
                ++back;
            const long hitAbs = k - back;
            const int h = (kp - back + S) % S;
            int gap = 1;
            while (gap < S && g.hits[(h + gap) % S] == '.')
                ++gap;
            const double dur = std::min(2, gap) * double(R.length);
            const double elapsed = pos - double(hitAbs);
            const float accent = g.hits[h] == 'X' ? 1.0f : 0.8f;
            const bool on = elapsed < dur;
            G.hitOn[i] = on && hitAbs != R.lastHit ? (g.hits[h] == 'X' ? 2 : 1) : 0;
            G.hitStep[i] = uint8_t(h);
            const long beat = long(std::floor(pos * 4.0 / double(S)));
            G.beatOn[i] = beat != R.lastBeat && R.lastBeat >= 0;
            R.lastBeat = beat;
            const bool beatOn = pos - double(beat) * double(S) / 4.0 < 2.0 * double(R.length);
            G.beatOff[i] = !beatOn && R.beatWasOn;
            R.beatWasOn = beatOn;
            G.hitOff[i] = !on && R.wasOn;
            if (G.hitOn[i])
                R.lastHit = hitAbs;
            R.wasOn = on;
            if (g.smooth) {
                // A swell and fall over each hit: the future-bass wub.
                const float u = clampf(float(elapsed / std::max(0.05, double(gap) * R.length)), 0.0f, 1.0f);
                const float s = lut(tables().sine, 0.5f * u);
                R.gateSm += (accent * (0.12f + 0.88f * s * s) - R.gateSm) * atk;
            } else {
                const float target = on ? accent : 0.0f;
                R.gateSm += (target - R.gateSm) * (target > R.gateSm ? atk : rel);
            }
            G.g[i] = R.gateSm;
        }
        R.gateView = R.gateSm;
    }

    // A sidechain of its own, locked to the beat, for the pumping style: down
    // on every beat in five milliseconds, back up over most of the beat.
    void computePump(const Transport &tr, int n) {
        const double spb = tr.secondsPerBeat();
        for (int i = 0; i < n; ++i) {
            const double b = tr.beatAt(i);
            const float ph = float(b - std::floor(b));
            const float atk = std::min(1.0f, float(ph * spb) / 0.005f);
            float u = clampf((ph - 0.04f) / 0.6f, 0.0f, 1.0f);
            u = u * u * (3.0f - 2.0f * u);
            m_pump[i] = 1.0f - atk * (1.0f - u);
        }
        m_pumpView = 1.0f - m_pump[n - 1];
    }

    // The guitar's right hand: on each hit of its gate (and as a chord
    // starts) a strum across the sounding strings, a few milliseconds a
    // string, down from the low strings on the accents and alternating
    // down and up between them. The palm mutes it more the shorter the
    // gate, and more again on the unaccented strokes, the ghost scratches
    // of funk; a Hold gate lets the chord ring open.
    void strumOnHits(ChordVoice &v, const GateBlock &G, int from, int n) {
        const StyleDef &sd = styleDef(v.style);
        const bool gated = G.active && !v.releasing;
        const float len = m_rhythm[v.style].length;
        // The sitar, steel, nylon and clean electric guitar are struck open every time: no dead strokes.
        const bool guitar = sd.osc == StyleDef::PluckedOsc, sitar = sd.osc == StyleDef::SitarOsc,
                   nylon = sd.osc == StyleDef::NylonOsc, clean = sd.osc == StyleDef::CleanOsc,
                   ep = sd.osc == StyleDef::FmEpOsc,
                   drive = sd.osc == StyleDef::DriveOsc;
        const float palm = gated && guitar ? clampf((0.7f - len) / 0.6f, 0.0f, 0.75f) : 0.0f;
        // DRIVE's palm sits on the saddles more the shorter the gate: open
        // at a full-length gate, half-muted at the default, full chugs short.
        const float drivePalm = gated && drive ? clampf((0.9f - len) / 0.55f, 0.0f, 1.0f) : 0.0f;
        int since = v.sinceStrum;
        for (int i = from; i < n; ++i) {
            const bool first = since < 0;
            ++since;
            if (!first && !(gated && G.hitOn[i] && since > int(0.03f * m_rate)))
                continue;
            const bool accent = first || G.hitOn[i] == 2;
            since = 0;
            // The pedal steel is picked as the chord starts (and as the bar
            // slides to a new one), never on a gate.
            if (sd.osc == StyleDef::SteelOsc && !first)
                continue;
            // The sitar's gate is its right hand's rhythm, the jhala: the
            // accents rake the chord, the hits between them strike the
            // chikari alone, as hard as the rake (da, ra-ra-ra).
            if (sitar && !accent) {
                m_tarab.strikeChikari(i + int(0.004f * m_rate * v.rng.unit()), kJhala * (0.6f + 0.5f * v.vel));
                continue;
            }
            // (A keyboard has no upstroke: the chord goes down low to high.)
            v.upStroke = accent || ep || isKeys(sd) ? false : !v.upStroke;
            // The strings sounding, lowest first.
            int order[ChordVoice::kNotes], count = 0;
            for (int k = 0; k < ChordVoice::kNotes; ++k)
                if (v.notes[k].ampTarget > 0.01f && v.notes[k].exists)
                    order[count++] = k;
            for (int a = 1; a < count; ++a)
                for (int b = a; b > 0 && v.notes[order[b]].target < v.notes[order[b - 1]].target; --b)
                    std::swap(order[b], order[b - 1]);
            // A hand, not a sequencer: each stroke lands up to 5 ms behind the
            // hit (never ahead of it, so a loop's first stroke is never
            // early) and sweeps the strings a little faster or slower.
            // (A jhala's rakes are quick flicks, a quarter of the alap's
            // slow rake. On nylon, soft touches roll slowly across the strings
            // (~28 ms/string) while firmer or gated strums tighten naturally
            // to ~13–18 ms/string.)
            const float quick = sitar && gated ? 0.25f
                                : nylon        ? (gated ? 0.68f : 1.24f - 0.44f * v.pressureSm)
                                : clean        ? (gated ? 0.62f : 1.22f - 0.42f * v.pressureSm)
                                : drive        ? (gated ? 0.62f : 1.1f - 0.3f * v.pressureSm)
                                               : 1.0f;
            const float per =
                quick * (v.upStroke ? ((nylon || clean) ? 0.78f : 0.75f) : 1.0f) * sd.strum * m_rate *
                (nylon ? 0.85f + 0.3f * v.rng.unit()
                       : clean ? 0.86f + 0.28f * v.rng.unit()
                               : 0.8f + 0.4f * v.rng.unit());
            const int late = int(((nylon || clean) ? 0.002f : 0.005f) * m_rate * v.rng.unit());
            // A ghost stroke muted past about half is a dead one: the chk
            // between the chords. A little scatter, as a hand has, so some
            // ghosts still sound a note, and pressing hard (past three
            // quarters, so a light or medium touch keeps the chord-chk
            // alternation) lets more of them ring.
            float mute = clampf(palm + (accent ? -0.15f : 0.2f + 0.3f * (v.rng.unit() - 0.5f)), 0.0f, 0.92f);
            const float ring = 0.08f + 0.6f * clampf((v.pressureSm - 0.75f) / 0.25f, 0.0f, 1.0f);
            if (!accent && mute > 0.45f && v.rng.unit() >= ring)
                mute = PluckedString::kDead;
            if (!guitar)
                mute = 0;
            // DRIVE: the accents ring a little more open (chug-chug-BLANG);
            // and the second take's player is a few ms off the first, either
            // side of it, and sweeps the strings at their own speed.
            int lagA = 0, lagB = 0;
            float perB = 0;
            if (drive) {
                mute = clampf(drivePalm * (accent ? 0.72f : 1.0f), 0.0f, 1.0f);
                // A tight player (and an edited double): mostly within a ms or
                // two of the other take, at most ~3.5 ms. Any wider and the two
                // takes' lows lean out of phase on average: hollow in mono.
                const float u = v.rng.unit();
                const float off = (0.0002f + 0.0033f * u * u) * m_rate;
                (v.rng.unit() < 0.5f ? lagA : lagB) = int(off);
                perB = per * (0.12f * v.rng.bipolar());
            }
            // In a running jhala each rake first stops what the last one
            // left ringing (to kJhalaChoke of it, over kJhalaStop), so the
            // strokes pulse instead of piling up into a wash.
            const int stop = sitar && gated && !first ? int(kJhalaStop * m_rate) : 0;
            if (nylon)
                m_nylonBody.tap(0.048f * v.vel * (accent ? 1.0f : 0.65f), 0.28f + 0.45f * v.pressureSm);
            for (int r = 0; r < count; ++r) {
                auto &nt = v.notes[order[r]];
                const int rank = v.upStroke ? count - 1 - r : r;
                const int jitter = (nylon || clean) && rank > 0 ? int((v.rng.unit() - 0.5f) * 0.0024f * m_rate) : 0;
                nt.pluckIn = std::max(0, i - from + late + int(per * float(rank)) + jitter + stop);
                nt.chokeIn = stop > 0 ? nt.pluckIn - stop : -1;
                // An upstroke catches the top strings hardest; on nylon/clean
                // down-strums the bass root and top melody chime warmly.
                const float weight = v.upStroke ? 0.6f + 0.4f * float(r) / float(std::max(1, count - 1))
                                                : nylon ? (r == 0 ? 1.05f : r == count - 1 ? 0.98f : 0.90f)
                                                : clean ? (r == 0 ? 1.04f : r == count - 1 ? 1.00f : 0.90f)
                                                : ep    ? (r == count - 1 ? 1.06f : r == 0 ? 1.0f : 0.92f)
                                                        : 1.0f;
                nt.pluckAmp = (accent ? 1.0f : 0.72f) * weight * (stop > 0 ? kJhalaRake : 1.0f) *
                              (0.92f + 0.16f * v.rng.unit());
                nt.pluckMute = mute;
                if (drive)
                    nt.drive.setLags(lagA, lagB + int(perB * float(rank)) + (rank > 0 ? int(0.0012f * m_rate * v.rng.unit()) : 0));
            }
            // After a rake, the little finger catches the chikari; in a
            // jhala the rake stops them instead (they have their own
            // strokes between the rakes).
            if (sitar && stop > 0)
                m_tarab.stopChikari(i + late);
            else if (sitar)
                m_tarab.strikeChikari(i + late + int(per * float(count)) + int(0.07f * m_rate),
                                      0.35f * (0.6f + 0.5f * v.vel));
        }
        v.sinceStrum = since;
    }

    // The acoustic's right hand (docs/acoustic.md): the pick moves down and
    // up on the gate's grid, in sixteenths if the pattern has hits on them,
    // else in eighths, and strikes the strings where the gate hits: down
    // from the bass on the beats, up from the high E on the offbeats (an
    // upstroke catches the top three or four strings, all of them on an
    // accent). A softer touch sweeps slower and lighter; accents dig in
    // faster. A short gate (under 0.42) turns the backbeat's downstrokes
    // (2 and 4) into chucks, the strings deadened by the hand as they are
    // struck, and a very short one (under 0.3) stops the strings as each
    // hit ends. A chord struck on its own rolls a little slower.
    void strumAcoustic(ChordVoice &v, const GateBlock &G, int from, int n) {
        const StyleDef &sd = styleDef(v.style);
        const bool gated = G.active && !v.releasing;
        const float len = m_rhythm[v.style].length;
        int since = v.sinceStrum;
        int order[ChordVoice::kNotes], count = 0;
        for (int k = 0; k < ChordVoice::kNotes; ++k)
            if (v.notes[k].exists && v.notes[k].ampTarget > 0.01f)
                order[count++] = k;
        for (int i = from; i < n; ++i) {
            const bool first = since < 0;
            ++since;
            if (gated && !first && G.hitOff[i] && len < 0.3f)
                for (auto &nt : v.notes)
                    nt.steel.damp(0.035f);
            if (!first && !(gated && G.hitOn[i] && since > int(0.03f * m_rate)))
                continue;
            since = 0;
            if (count == 0)
                continue;
            const bool accent = first || G.hitOn[i] == 2;
            const int h = G.hitStep[i];
            const bool up = !first && (G.steps == 16 ? (G.sixteenths ? (h & 1) != 0 : (h & 3) == 2) : (h & 1) != 0);
            const bool chuck = !first && !up && G.steps == 16 && (h == 4 || h == 12) && len < 0.42f;
            const int take = up && !accent ? std::min(count, 3 + (v.rng.unit() < 0.5f ? 1 : 0)) : count;
            float per = sd.strum * m_rate * (0.75f + 0.55f * (1.0f - v.pressureSm)) * (up ? 0.8f : 1.0f) *
                        (accent ? 0.88f : 1.0f) * (0.88f + 0.24f * v.rng.unit());
            if (first && !gated)
                per *= 1.35f;
            if (chuck)
                per *= 0.15f; // the hand lands on every string at once
            const int late = int(0.003f * m_rate * v.rng.unit());
            const float strength = (accent ? 1.0f : 0.76f) * (up ? 0.82f : 1.0f);
            if (chuck)
                m_acBody.tap(0.25f * (0.5f + 0.5f * v.vel), 0.3f + 0.3f * v.pressureSm);
            // The hand on the strings stills the open ones ringing in
            // sympathy too; an open stroke lets them go again.
            m_acBody.dampSympathy(chuck);
            for (int r = 0; r < take; ++r) {
                const int k = up ? order[count - 1 - r] : order[r];
                auto &nt = v.notes[k];
                const int jitter = r > 0 ? int((v.rng.unit() - 0.5f) * 0.0012f * m_rate) : 0;
                nt.pluckIn = std::max(0, i - from + late + int(per * float(r)) + jitter);
                // A downstroke leans on the bass; an upstroke on the top string.
                const float weight = up ? 1.0f - 0.1f * float(r)
                                        : r == 0 ? 1.0f : 0.86f + 0.1f * float(r) / float(std::max(1, count - 1));
                nt.pluckAmp = strength * weight * (0.92f + 0.16f * v.rng.unit());
                nt.pluckMute = chuck ? 1.0f : 0.0f;
                nt.pluckUp = up;
            }
        }
        v.sinceStrum = since;
    }

    // The kalimba's thumbs and the gamelan's players: on each hit of the
    // gate (and as a chord starts) one tine or bar is struck, not the chord.
    // Without a gate, the chord is struck once, rolled up from the bottom.
    // The kalimba's tines lie alternately left and right of the middle, so
    // the chord's lowest tone, third and so on are the left thumb's and the
    // others the right's: the thumbs take turns, hit by hit, the left on the
    // chord's first hit (the beat, on its own gate) and walking up its tines,
    // the right walking down its own. The
    // gamelan plays kotekan: one figure of eight sixteenths through the
    // chord, its even steps struck by the polos (left), its odd ones by the
    // sangsih (right), each player damping the bar it struck before.
    void strikeTines(ChordVoice &v, const GateBlock &G, int from, int n) {
        const StyleDef &sd = styleDef(v.style);
        const bool gated = G.active && !v.releasing;
        const bool gamelan = sd.osc == StyleDef::GamelanOsc;
        if (v.angselDue) {
            // The angsel: on the next hit of the gate (or at once, if the
            // gate has gone), both players strike the chord's lowest and
            // highest bars hard, with the jegogan under them, and damp
            // them all a moment later.
            int count = 0, low = -1, high = -1;
            for (int k = 0; k < 4; ++k)
                if (v.notes[k].ampTarget > 0.01f) {
                    ++count;
                    if (low < 0 || v.notes[k].target < v.notes[low].target)
                        low = k;
                    if (high < 0 || v.notes[k].target > v.notes[high].target)
                        high = k;
                }
            for (int i = from; i < n; ++i) {
                if (G.active && !G.hitOn[i] && --v.angselWait > 0)
                    continue;
                v.angselDue = false;
                const int at = i - from;
                auto strike = [&](int k, float amp, float side) {
                    auto &nt = v.notes[k];
                    nt.pluckIn = at;
                    nt.pluckAmp = amp;
                    nt.sideTo = side;
                };
                if (count > 0) {
                    strike(low, kAngsel, -1.0f);
                    if (high != low)
                        strike(high, kAngsel, 1.0f);
                }
                strike(5, kJegogan, 0.0f);
                v.angselChoke = at + int(kAngselRing * m_rate);
                v.amp.off();
                v.filt.off();
                break;
            }
            return;
        }
        int since = v.sinceStrum;
        for (int i = from; i < n; ++i) {
            const bool first = since < 0;
            ++since;
            if (!first && !(gated && G.hitOn[i]))
                continue;
            since = 0;
            int order[4], count = 0;
            for (int k = 0; k < 4; ++k)
                if (v.notes[k].ampTarget > 0.01f)
                    order[count++] = k;
            for (int a = 1; a < count; ++a)
                for (int b = a; b > 0 && v.notes[order[b]].target < v.notes[order[b - 1]].target; --b)
                    std::swap(order[b], order[b - 1]);
            if (count == 0)
                continue;
            const int at = i - from;
            auto strike = [&](int k, int when, float amp, float side) {
                auto &nt = v.notes[k];
                nt.pluckIn = when;
                nt.pluckAmp = amp * (0.9f + 0.2f * v.rng.unit());
                nt.sideTo = side;
            };
            if (first && !gated) {
                for (int r = 0; r < count; ++r)
                    strike(order[r], at + int(sd.strum * m_rate * float(r)), 0.85f, (r & 1) ? 1.0f : -1.0f);
                if (gamelan)
                    strike(5, at, kJegogan, 0.0f);
                continue;
            }
            const bool accent = first || G.hitOn[i] == 2;
            const float amp = accent ? 1.0f : 0.72f;
            if (gamelan) {
                // A tone of the figure, counted up the chord from its lowest
                // (past the top: the note of the key above it), or the note
                // of the key above one; both of those on the spare bar
                // (slot 4), tuned as it is struck.
                auto bar = [&](int tone, bool neighbour) {
                    tone = std::clamp(tone, 0, count);
                    if (tone < count && !neighbour)
                        return order[tone];
                    const auto &under = v.notes[order[std::min(tone, count - 1)]];
                    auto &spare = v.notes[4];
                    spare.midi = spare.target = under.target + under.lift;
                    return 4;
                };
                const int step = v.hits++;
                // The jegogan marks the gong beat: the chord's first stroke,
                // and then the first of every bar's figure.
                const GateDef &gd = gateDef(effectivePattern(v.style));
                int perBar = 0;
                for (int h = 0; h < gd.steps; ++h)
                    perBar += gd.hits[h] != '.';
                if (step % std::max(1, perBar * m_globalRate) == 0)
                    strike(5, at, kJegogan, 0.0f);
                int player, k;
                if (effectivePattern(v.style) == Wub) {
                    // Norot, on the triplet gate: each tone of the chord in
                    // turn (up and back down) alternated with the note of the
                    // key above it, the polos on the tone and the sangsih on
                    // its neighbour, for two beats; the last two strokes
                    // already on the next tone, leading into it.
                    const int span = std::max(1, 2 * count - 2);
                    auto toneAt = [&](int g) {
                        const int w = g % span;
                        return w < count ? w : span - w;
                    };
                    const int g = step / 6, h = step % 6;
                    player = h & 1;
                    k = bar(toneAt(h < 4 ? g : g + 1), player == 1);
                } else {
                    // Nyog cag: the polos on the beat-side sixteenths walks a
                    // figure (low, middle, high, low); the sangsih, on the
                    // sixteenths between, anticipates the polos's next tone a
                    // step higher, so the two parts are one line moving every
                    // sixteenth (low, high, middle, above the top, high,
                    // middle, low, high), twice as fast as either.
                    static const int polos[4] = {0, 1, 2, 0};
                    player = step & 1;
                    k = player == 0 ? bar(polos[(step / 2) & 3], false) : bar(polos[((step + 1) / 2) & 3] + 1, false);
                }
                // Tetekep: the bar this player struck last is damped, unless
                // the other player has just struck it too.
                const int last = v.lastStruck[player];
                if (last >= 0 && last != k && last != v.lastStruck[1 - player])
                    v.notes[last].ringDecay = m_tetekep;
                v.lastStruck[player] = k;
                strike(k, at, amp, player ? 1.0f : -1.0f);
            } else {
                // A thumb with a single tine of the chord on its side (the
                // right one, over a triad) also has the long tine of the
                // chord's root an octave under it (the low doubling's slot,
                // where the kalimba's lowest tines sit, in the middle), so it
                // walks too rather than plucking one tine over and over.
                auto next = [&](int thumb) {
                    int side[5], m = 0;
                    for (int r = 0; r < count; ++r)
                        if ((r & 1) == thumb)
                            side[m++] = order[r];
                    if (m == 1 && v.notes[4].exists)
                        side[m++] = 4;
                    if (m == 0)
                        return order[0];
                    const int w = v.walk[thumb]++ % m;
                    return thumb == 0 ? side[w] : side[m - 1 - w];
                };
                // A thumb coming down on its next tine lands on the one it
                // plucked last and stops it, so the figure is heard as notes,
                // not a held chord (a thumb plucking the same tine again
                // simply plucks it).
                const int thumb = v.hits++ & 1;
                const int k = next(thumb), last = v.lastStruck[thumb];
                if (last >= 0 && last != k && last != v.lastStruck[1 - thumb])
                    v.notes[last].ringDecay = m_thumbDamp;
                v.lastStruck[thumb] = k;
                strike(k, at, (k == 4 ? 0.8f : 1.0f) * amp, thumb ? 1.0f : -1.0f);
            }
        }
        v.sinceStrum = since;
    }

    // The fretting hand lifts: the strings stop ringing.
    static void choke(ChordVoice &v) {
        for (auto &nt : v.notes)
            nt.string.mute = std::max(nt.string.mute, 0.95f);
    }

    // g0 and g1: a gain ramp over the block (the loop stepping back).
    void renderVoice(ChordVoice &v, float *outL, float *outR, int n, float g0, float g1) {
        int from = 0;
        if (v.delay > 0) {
            if (v.delay >= n) {
                v.delay -= n;
                return;
            }
            from = v.delay;
            v.delay = 0;
        }
        const StyleDef &sd = styleDef(v.style);
        const GateBlock &G = m_rhythm[v.style].gate;
        const float invRate = 1.0f / m_rate;
        v.pressureSm += (v.pressure - v.pressureSm) * 0.06f;
        v.bigSm += (v.big - v.bigSm) * 0.06f;
        v.filterSm += (v.filter - v.filterSm) * 0.15f;
        v.posYSm += (v.posY - v.posYSm) * 0.06f;
        const float fadeCoef = 1.0f - std::exp(-float(n) / (0.03f * m_rate));
        float topMidi = 0, cores = 0;
        for (auto &nt : v.notes) {
            if (nt.role == ChordVoice::Low)
                nt.ampTarget = lowAmp(sd, v.bigSm, nt.exists);
            else if (nt.role == ChordVoice::Top)
                nt.ampTarget = topAmp(sd, v.bigSm, nt.exists);
            // A silent voice jumps; a sounding one glides.
            if (nt.amp < 1e-3f && nt.ampPrev < 1e-3f)
                nt.midi = nt.target;
            else
                nt.midi += (nt.target - nt.midi) * v.glideCoef;
            nt.ampPrev = nt.amp;
            nt.amp += (nt.ampTarget - nt.amp) * fadeCoef;
            if (nt.role == ChordVoice::Core) {
                cores += nt.ampTarget;
                if (nt.ampTarget > 0)
                    topMidi = std::max(topMidi, nt.midi);
            }
        }

        // The strike, sample by sample: falling away as the chord rings,
        // climbing back over 2 ms when it is struck again (a jump would
        // click through the FM index and the percussion).
        float strikeAt[kBlock] = {};
        const bool struck =
            sd.osc == StyleDef::OrganOsc || sd.osc == StyleDef::PianoOsc || sd.osc == StyleDef::TineOsc;
        if (struck) {
            const float fall =
                std::exp(-1.0f / ((v.style == Piano ? 0.32f : sd.osc == StyleDef::TineOsc ? 0.5f : 0.11f) * m_rate));
            const float rise = 1.0f / (0.002f * m_rate);
            float st = v.strike;
            const bool strikes = G.active && sd.retrig && !v.releasing;
            for (int i = from; i < n; ++i) {
                // A gate hit strikes in its own block, from its own sample.
                if (strikes && G.hitOn[i])
                    v.strikeRise = true;
                if (v.strikeRise) {
                    st += rise;
                    if (st >= 1.0f) {
                        st = 1.0f;
                        v.strikeRise = false;
                    }
                } else {
                    st *= fall;
                }
                strikeAt[i] = st;
            }
            v.strike = st;
        }
        if (sd.osc == StyleDef::AcousticOsc)
            strumAcoustic(v, G, from, n);
        else if (sd.osc == StyleDef::PluckedOsc || sd.osc == StyleDef::SitarOsc || sd.osc == StyleDef::SteelOsc ||
                 sd.osc == StyleDef::NylonOsc || sd.osc == StyleDef::FeltOsc || sd.osc == StyleDef::CleanOsc ||
                 sd.osc == StyleDef::FmEpOsc || sd.osc == StyleDef::DriveOsc || isKeys(sd))
            strumOnHits(v, G, from, n);
        const bool tines = sd.osc == StyleDef::KalimbaOsc || sd.osc == StyleDef::GamelanOsc;
        if (tines)
            strikeTines(v, G, from, n);
        // The angsel's damp: the hands stop every bar at once.
        if (v.angselChoke >= 0) {
            if (v.angselChoke < n - from) {
                for (auto &nt : v.notes)
                    nt.ringDecay = m_tetekep;
                v.angselChoke = -1;
            } else {
                v.angselChoke -= n - from;
            }
        }
        // The sitar's meend: pressing past 0.6 bends, all the way by 0.9, the
        // string moving over about 70 ms (a hand pulling the string along
        // the fret). The steel's pedals, one after the other as the press
        // deepens: the B pedal (the third up to the fourth) from 0.55 to
        // 0.72, the A pedal (the fifth up to the sixth) from 0.72 to 0.9;
        // and its knee lever, the E-lower, with a flat finger (the root down
        // to the note of the key under it). A bend is taken from where the
        // pressure stands, not from where it landed, so a chord landed hard
        // sounds bent at once and resolves as the finger eases (the steel's
        // cry, played backwards).
        const bool steel = sd.osc == StyleDef::SteelOsc;
        if (sd.osc == StyleDef::SitarOsc || steel) {
            auto smooth = [](float x, float a, float b) {
                const float u = clampf((x - a) / (b - a), 0.0f, 1.0f);
                return u * u * (3.0f - 2.0f * u);
            };
            const float k = 1.0f - std::exp(-float(n) / (0.07f * m_rate));
            v.bend += ((steel ? smooth(v.pressureSm, 0.55f, 0.72f) : smooth(v.pressureSm, 0.6f, 0.9f)) - v.bend) * k;
            v.bendA += (smooth(v.pressureSm, 0.72f, 0.9f) - v.bendA) * k;
            v.lever += (smooth(v.bigSm, 0.35f, 0.75f) - v.lever) * k;
        }
        // The steel's bar: a vibrato that grows in as soon as the swell has
        // arrived, over half a second, a tenth of a semitone each way at
        // 5 Hz.
        float vibrato = 0;
        if (steel) {
            v.held += float(n) * invRate;
            v.vib = wrap01(v.vib + 5.0f * float(n) * invRate);
            vibrato = 0.1f * clampf((v.held - v.swell) / 0.5f, 0.0f, 1.0f) * lut(tables().sine, v.vib);
        }
        // The highest note of the chord sounding: the sitar's main string,
        // the one the meend pulls.
        int topNote = -1;
        for (int k = 0; k < 4; ++k)
            if (v.notes[k].ampTarget > 0.01f && (topNote < 0 || v.notes[k].target > v.notes[topNote].target))
                topNote = k;

        // The accordion's bellows and left hand, sample by sample: the
        // pressure smoothed over 60 ms (louder, and brighter, the harder the
        // push). On a Stradella gate (see stradella) the left hand plays
        // the buttons: each accent, and on the offbeat each beat, presses
        // the bass button (the root and the fifth by turns), each other hit
        // the chord button, every press speaking in about 12 ms and let go
        // in 25, the right hand holding the chord softly under them. On any
        // other gate the bellows shake in time: the sound swells by about
        // 4 dB on each hit (never a chop), and at each turn of the bellows
        // the reeds sag a few cents flat and a little darker for a moment,
        // with a breath of air.
        const bool accordion = sd.osc == StyleDef::ReedOsc;
        bool buttons = false;
        float rhAt[kBlock], bassAt[kBlock], belAt[kBlock], flutAt[kBlock];
        if (accordion) {
            const int pat = effectivePattern(v.style);
            buttons = G.active && stradella(pat);
            const bool play = G.active && !v.releasing;
            for (int i = from; i < n; ++i) {
                v.bellows += (v.pressure - v.bellows) * m_bellowsCoef;
                if (buttons) {
                    if (play && ((pat == Offbeat && G.beatOn[i]) || G.hitOn[i] == 2)) {
                        v.lhBassTo = 1;
                        v.lhChordTo = 0;
                        v.bassOnFifth = (v.basses++ & 1) != 0;
                        v.knock = std::max(v.knock, 0.5f);
                    } else if (play && G.hitOn[i]) {
                        v.lhChordTo = 1;
                        v.lhBassTo = 0;
                        v.knock = std::max(v.knock, 0.4f);
                    }
                    if (play && G.hitOff[i])
                        v.lhBassTo = v.lhChordTo = 0;
                    if (play && pat == Offbeat && G.beatOff[i])
                        v.lhBassTo = 0;
                    v.shake += (1.0f - v.shake) * m_shakeCoef;
                } else {
                    v.lhBassTo = 0;
                    v.lhChordTo = 1;
                    if (play) {
                        v.shake += (0.63f + 0.37f * std::min(1.0f, G.g[i]) - v.shake) * m_shakeCoef;
                        if (G.hitOn[i]) {
                            v.flutter = 1;
                            v.clickEnv = std::max(v.clickEnv, 0.4f);
                        }
                    } else {
                        v.shake += (1.0f - v.shake) * m_shakeCoef;
                    }
                }
                v.lhBass += (v.lhBassTo - v.lhBass) * (v.lhBassTo > v.lhBass ? m_buttonOn : m_buttonOff);
                v.lhChord += (v.lhChordTo - v.lhChord) * (v.lhChordTo > v.lhChord ? m_buttonOn : m_buttonOff);
                v.flutter *= m_fall40ms;
                rhAt[i] = v.lhChord;
                bassAt[i] = v.lhBass;
                belAt[i] = (0.4f + 0.9f * v.bellows) * v.shake;
                flutAt[i] = v.flutter;
            }
        }

        // Oscillators, before the envelope and the filter.
        float bL[kBlock] = {}, bR[kBlock] = {};
        // The kalimba: the caps' ticks as the tines lift them, and the
        // nail's, sample by sample.
        float lifted[kBlock] = {}, nailed[kBlock] = {};
        const float invN = 1.0f / float(n);
        const Tables &tb = tables();
        // On an acoustic piano, pressing a 4th key never suddenly turns down
        // the 3 keys already ringing: keep a constant per-note norm for FeltOsc
        // so Triad <-> Add9/7th morphs and detached drain notes are 100% clickless.
        const float noteNorm = sd.osc == StyleDef::FeltOsc ? 0.55f : 1.0f / std::sqrt(std::max(2.0f, cores));
        const bool driven = sd.osc == StyleDef::DriveOsc;
        for (auto &nt : v.notes) {
            if (nt.amp < 1e-4f && nt.ampPrev < 1e-4f && !(driven && nt.drive.active()))
                continue;
            int start = from;
            if (nt.delay > 0) {
                start = std::min(n, from + nt.delay);
                nt.delay = std::max(0, nt.delay - (n - from));
            }
            const float hz = midiToHz(nt.midi);
            const float a0 = nt.ampPrev * noteNorm, da = (nt.amp - nt.ampPrev) * noteNorm * invN;
            float nl[kBlock] = {}, nr[kBlock] = {};
            if (sd.osc == StyleDef::Saw) {
                const float uni = 1.0f / std::sqrt(float(v.unison));
                for (int u = 0; u < v.unison; ++u) {
                    float ph = nt.phase[u];
                    const float inc = std::min(hz * v.ratio[u] * invRate, 0.45f);
                    const float invInc = 1.0f / inc;
                    const float gl = v.panL[u] * uni, gr = v.panR[u] * uni;
                    for (int i = start; i < n; ++i) {
                        ph += inc;
                        if (ph >= 1.0f)
                            ph -= 1.0f;
                        float s = 2.0f * ph - 1.0f;
                        if (ph < inc) {
                            const float t = ph * invInc;
                            s -= t + t - t * t - 1.0f;
                        } else if (ph > 1.0f - inc) {
                            const float t = (ph - 1.0f) * invInc;
                            s -= t * t + t + t + 1.0f;
                        }
                        nl[i] += s * gl;
                        nr[i] += s * gr;
                    }
                    nt.phase[u] = ph;
                }
            } else if (sd.osc == StyleDef::OrganOsc) {
                // The drawbar wave in the middle, a copy a few cents off as the
                // stereo side (it widens the stab and leaves mono whole), and
                // the percussion: a decaying third harmonic that gives each
                // stab its bite.
                const float incL = hz * v.ratio[0] * invRate, incR = hz * v.ratio[1] * invRate;
                const float incP = std::min(3.0f * hz * invRate, 0.45f);
                float pl = nt.phase[0], pr = nt.phase[1], pp = nt.phase2[0];
                const float side = kSide * sd.width;
                for (int i = start; i < n; ++i) {
                    pl = wrap01(pl + incL);
                    pr = wrap01(pr + incR);
                    pp = wrap01(pp + incP);
                    const float mid = (lut(tb.organ, pl) + lut(tb.sine, pp) * 0.38f * strikeAt[i]) * kMid;
                    const float sd2 = lut(tb.organ, pr) * side;
                    nl[i] += mid + sd2;
                    nr[i] += mid - sd2;
                }
                nt.phase[0] = pl;
                nt.phase[1] = pr;
                nt.phase2[0] = pp;
            } else if (sd.osc == StyleDef::TineOsc) {
                // The electric piano: FM at 1:1 for the tine's bark, which
                // softens as the note rings, and a modulator fourteen times
                // the pitch whose bell rings only on the attack (it falls as
                // the strike to the sixth power). A carrier a few cents off
                // is the stereo side, as on the piano.
                const float incL = hz * v.ratio[0] * invRate, incR = hz * v.ratio[1] * invRate;
                const float incB = std::min(14.0f * hz * invRate, 0.45f);
                float pl = nt.phase[0], pr = nt.phase[1], pb = nt.phase2[0];
                const float bright = clampf(1.25f - (nt.midi - 60.0f) / 36.0f, 0.35f, 1.3f);
                const float idx0 = (0.25f + 1.4f * v.vel * v.vel) * bright / kTwoPi;
                // The bell thins out up the keyboard, where 14x would alias.
                const float bell0 =
                    (0.35f + 0.8f * v.vel) * bright * clampf((96.0f - nt.midi) / 24.0f, 0.0f, 1.0f) / kTwoPi;
                const float side = kSide * sd.width;
                // The pickup, driven: a hard hit pushes it into an odd-harmonic
                // edge (tanh, normalised so the level holds) and an
                // even-harmonic growl (x + k·x²) that stays through the
                // sustain; a soft touch reaches neither and stays round, a
                // medium one already growls.
                const float push = clampf((v.vel - 0.55f) / 0.4f, 0.0f, 1.0f), hit = push * push;
                const float bark0 = 1.8f * hit, drive = 1.0f + hit;
                const float driveNorm = 1.0f / fastTanh(drive);
                // The mean of the driven x², taken back off so the growl adds
                // no DC (fitted over drives 1..2).
                const float meanSq = 0.5f + 0.31f * (drive - 1.0f) - 0.12f * (drive - 1.0f) * (drive - 1.0f);
                for (int i = start; i < n; ++i) {
                    pl = wrap01(pl + incL);
                    pr = wrap01(pr + incR);
                    pb = wrap01(pb + incB);
                    const float st = strikeAt[i], s2 = st * st;
                    const float idx = idx0 * (0.3f + 0.7f * st);
                    const float bell = lut(tb.sine, pb) * bell0 * s2 * s2 * s2;
                    const float ml = lut(tb.sine, pl) * idx + bell, mr = lut(tb.sine, pr) * idx + bell;
                    const float k = bark0 * (0.6f + 0.4f * st);
                    const float cm = fastTanh(drive * lut(tb.sine, wrap01(pl + ml))) * driveNorm;
                    const float cs = fastTanh(drive * lut(tb.sine, wrap01(pr + mr))) * driveNorm;
                    const float mid = (cm + k * (cm * cm - meanSq)) * kMid, sd2 = (cs + k * (cs * cs - meanSq)) * side;
                    nl[i] += mid + sd2;
                    nr[i] += mid - sd2;
                }
                nt.phase[0] = pl;
                nt.phase[1] = pr;
                nt.phase2[0] = pb;
            } else if (sd.osc == StyleDef::StringOsc) {
                // The string machine: a saw and the saw an octave up, divided
                // from one phase as the old machines' octave dividers did, so
                // the two never beat; the ensemble on the bus gives the
                // movement and the width.
                const float inc = std::min(hz * invRate, 0.22f), inc2 = 2.0f * inc;
                float ph = nt.phase[0];
                for (int i = start; i < n; ++i) {
                    ph += inc;
                    if (ph >= 1.0f)
                        ph -= 1.0f;
                    const float p2 = ph < 0.5f ? 2.0f * ph : 2.0f * ph - 1.0f;
                    const float x = 0.6f * (2.0f * ph - 1.0f - polyBlep(ph, inc)) +
                                    0.6f * (2.0f * p2 - 1.0f - polyBlep(p2, inc2));
                    nl[i] += x;
                    nr[i] += x;
                }
                nt.phase[0] = ph;
            } else if (sd.osc == StyleDef::PluckedOsc) {
                // The guitar: a string per note, plucked when its strum
                // reaches it, low strings a little left and high ones right.
                auto &str = nt.string;
                const int k = int(&nt - v.notes);
                // (Low strings carry more energy, so the spread sits a
                // little right of centre to balance.)
                const float pan = (nt.role == ChordVoice::Low   ? -0.45f
                                   : nt.role == ChordVoice::Top ? 0.75f
                                                                : -0.35f + 0.33f * float(k)) *
                                  sd.width;
                const float gl = std::sqrt(0.5f * (1.0f - pan)), gr = std::sqrt(0.5f * (1.0f + pan));
                const bool waiting = nt.pluckIn >= 0 && nt.pluckIn < n - from;
                // A string that has died away costs nothing until it is
                // plucked again.
                if (str.energy > 1e-6f || str.excLeft > 0 || waiting) {
                    str.tune(hz, m_rate);
                    float e = 0;
                    for (int i = start; i < n; ++i) {
                        if (i - from == nt.pluckIn)
                            str.pluck(nt.pluckAmp,
                                      clampf(0.12f + 0.45f * v.vel * (1.0f - 0.7f * nt.pluckMute), 0.06f, 0.8f),
                                      nt.pluckMute);
                        const float x = str.step(v.rng);
                        e = std::max(e, std::fabs(x));
                        nl[i] += x * gl;
                        nr[i] += x * gr;
                    }
                    str.energy = e;
                }
                if (nt.pluckIn >= 0)
                    nt.pluckIn = nt.pluckIn >= n - from ? nt.pluckIn - (n - from) : -1;
            } else if (sd.osc == StyleDef::ReedOsc) {
                // The accordion: free reeds, each a narrow pulse (hollow and
                // nasal, a notch every fifth harmonic) with some saw for body.
                // The register switches: the musette's three 8' reeds, the
                // middle in tune and the other two a few hertz sharp and as
                // flat (at most 13 cents), so the note beats; below the
                // middle voicing, bassoon and clarinet, a 16' reed and one 8'
                // (no beating, dry and dark); above it the musette and a 4'
                // piccolo reed.
                const float c = std::min(0.0075f, 3.0f / hz);
                const float inc0 = std::min(hz * invRate, 0.3f);
                const float incs[5] = {inc0, inc0 * (1.0f + c), inc0 * (1.0f - c), 0.5f * inc0,
                                       std::min(2.0f * inc0, 0.3f)};
                const float musette = v.reg >= 0 ? 0.62f : 0.0f;
                const float levels[5] = {v.reg < 0 ? 0.8f : v.reg > 0 ? 0.56f : 0.62f, musette, musette,
                                         v.reg < 0 ? 0.7f : 0.0f, v.reg > 0 ? 0.8f : 0.0f};
                static const float duties[5] = {0.22f, 0.22f, 0.22f, 0.34f, 0.22f};
                const float pan = 0.6f * sd.width;
                const float sideL = std::sqrt(0.5f * (1.0f + pan)), sideR = std::sqrt(0.5f * (1.0f - pan));
                const float pans[5][2] = {{0.707f, 0.707f}, {sideL, sideR}, {sideR, sideL}, {0.8f, 0.6f}, {0.6f, 0.8f}};
                // A reed speaks a moment after its valve opens, swelling in
                // over about 15 ms and sagging a sixth of a semitone flat
                // until it does (the pitch a free reed has before it is fully
                // swinging).
                float spk[kBlock];
                const float speakCoef = 1.0f - std::exp(-1.0f / (0.015f * m_rate));
                for (int i = start; i < n; ++i) {
                    if (nt.speakIn > 0)
                        --nt.speakIn;
                    else
                        nt.speak += (1.0f - nt.speak) * speakCoef;
                    spk[i] = nt.speak;
                }
                // (On a Stradella gate the chord button sounds it a little
                // fuller, the left hand's chord reeds being several to a
                // button; and under the buttons the right hand holds the
                // chord softly, legato through the gaps between them, so a
                // polka or a waltz is never the left hand alone. A firm
                // press brings the right hand forward.)
                float lvl[kBlock];
                const float press = buttons ? kChordButton : 1.0f;
                const float firm = clampf((v.pressureSm - 0.6f) / 0.35f, 0.0f, 1.0f);
                const float right = buttons ? kRightHand * (1.0f + 1.6f * firm) : 0.0f;
                for (int i = start; i < n; ++i)
                    lvl[i] = spk[i] * (rhAt[i] * press + right * (1.0f - rhAt[i]));
                for (int u = 0; u < 5; ++u) {
                    if (levels[u] <= 0)
                        continue;
                    float ph = nt.phase[u];
                    const float duty = duties[u];
                    const float gl = pans[u][0] * levels[u], gr = pans[u][1] * levels[u];
                    for (int i = start; i < n; ++i) {
                        const float inc = incs[u] * (1.0f - 0.01f * (1.0f - spk[i]) - kFlutter * flutAt[i]);
                        ph += inc;
                        if (ph >= 1.0f)
                            ph -= 1.0f;
                        float p2 = ph + duty;
                        if (p2 >= 1.0f)
                            p2 -= 1.0f;
                        const float saw = 2.0f * ph - 1.0f - polyBlep(ph, inc);
                        const float saw2 = 2.0f * p2 - 1.0f - polyBlep(p2, inc);
                        const float x = (0.5f * (saw - saw2) + 0.3f * saw) * lvl[i];
                        nl[i] += x * gl;
                        nr[i] += x * gr;
                    }
                    nt.phase[u] = ph;
                }
            } else if (sd.osc == StyleDef::KalimbaOsc) {
                // The kalimba: a tine is a bar clamped at one end, its modes
                // at 1, 6.27 and 17.55 times the note. A pluck rings the
                // fundamental for a second or two (less up high); the
                // 6.27 mode speaks nearly as loud as it for the first 3 ms
                // (the metallic "t" of the attack) and leaves a faint tail
                // for 25 ms, and the 17.55 mode is gone in 2. The tine's
                // swing is a little lopsided (a touch of the second
                // harmonic, its mean taken back off), and it is struck about
                // 13 cents sharp, settling as the bend of the strike relaxes.
                // At the crest of each upward swing a tine that still swings
                // wide enough lifts the bottle caps, and they drop back with
                // a tick: a tick a period, at the tine's own pitch, the
                // rattle's buzz. How wide is enough is the caps' weight
                // (pressing harder loosens them); how long a pluck keeps
                // lifting them falls faster than the tine rings, so the
                // rattle dies with each pluck and leaves the tine singing.
                const bool due = nt.pluckIn >= 0 && nt.pluckIn < n - from;
                if (nt.ring > 1e-4f || nt.ringRise > 0 || due) {
                    const float inc = hz * invRate;
                    const float inc2 = std::min(6.27f * inc, 0.45f), inc3 = std::min(17.55f * inc, 0.45f);
                    const bool has2 = 6.27f * hz < 12000.0f, has3 = 17.55f * hz < 12000.0f;
                    const float ringFall =
                        std::exp(-1.0f / (clampf(1.2f - (nt.midi - 60.0f) / 30.0f, 0.4f, 1.2f) * m_rate));
                    nt.side += (nt.sideTo - nt.side) * 0.3f;
                    const float pan = 0.5f * nt.side * sd.width;
                    const float gl = std::sqrt(0.5f * (1.0f - pan)), gr = std::sqrt(0.5f * (1.0f + pan));
                    const float weight = 0.55f - 0.35f * v.pressureSm;
                    const float liftFall =
                        std::exp(-1.0f / ((0.04f + 0.36f * v.pressureSm * v.pressureSm) * m_rate));
                    // The nail: the tip of the thumb, unless the finger is
                    // laid flat (the thumb's soft pad).
                    const float nailTip = 1.0f - clampf((v.bigSm - 0.2f) / 0.5f, 0.0f, 1.0f);
                    float p1 = nt.phase[0], p2 = nt.phase[1], p3 = nt.phase[2];
                    for (int i = start; i < n; ++i) {
                        if (i - from == nt.pluckIn) {
                            nt.ringPeak = std::max(nt.ring, nt.pluckAmp);
                            nt.ringRise = 24;
                            nt.ringDecay = ringFall;
                            nt.m2 = nt.m3 = nt.m4 = nt.pluckAmp;
                            nt.drop = 1;
                            nt.capLift = 1;
                            v.clickEnv = 1;
                            v.thump = std::max(v.thump, nt.pluckAmp);
                            nailed[i] = std::max(nailed[i], nailTip * nt.pluckAmp);
                        }
                        if (nt.ringRise > 0) {
                            nt.ring += (nt.ringPeak - nt.ring) / float(nt.ringRise);
                            --nt.ringRise;
                        } else {
                            nt.ring *= nt.ringDecay;
                        }
                        nt.m2 *= m_fall3ms;
                        nt.m4 *= m_fall25ms;
                        nt.m3 *= m_fall2ms;
                        nt.drop *= m_fall40ms;
                        nt.capLift *= liftFall;
                        p1 = wrap01(p1 + inc * (1.0f + 0.0075f * nt.drop));
                        p2 = wrap01(p2 + inc2);
                        p3 = wrap01(p3 + inc3);
                        const float s1 = lut(tb.sine, p1);
                        const float s2 = lut(tb.sine, p2);
                        // (The upper modes climb in with the strike's half
                        // millisecond, as the fundamental does: a mode that
                        // started at its peak would click across the band.)
                        const float in = 1.0f - float(nt.ringRise) / 24.0f;
                        const float x = nt.ring * (s1 + 0.14f * (s1 * s1 - 0.5f)) +
                                        in * ((has2 ? (0.6f * nt.m2 + 0.07f * nt.m4) * s2 : 0.0f) +
                                              (has3 ? 0.04f * nt.m3 * lut(tb.sine, p3) : 0.0f));
                        // The crest of the swing (a quarter of the way round).
                        if (nt.lastPhase < 0.25f && p1 >= 0.25f) {
                            const float over = nt.ring * nt.capLift - weight;
                            if (over > 0)
                                lifted[i] = std::max(lifted[i], over * nt.amp);
                        }
                        nt.lastPhase = p1;
                        nl[i] += x * gl;
                        nr[i] += x * gr;
                    }
                    nt.phase[0] = p1;
                    nt.phase[1] = p2;
                    nt.phase[2] = p3;
                }
                if (nt.pluckIn >= 0)
                    nt.pluckIn = nt.pluckIn >= n - from ? nt.pluckIn - (n - from) : -1;
            } else if (sd.osc == StyleDef::GamelanOsc) {
                // The gamelan: two bars a note, the pengumbang a little low
                // and the pengisep as high, so the pair beats at a steady
                // six or so hertz across the range (the ombak; at most 11
                // cents each way); each a free bar's modes at 1, 2.76, 5.4,
                // 8.9 and 13 times, the upper ones dying first: 5.4 in
                // 400 ms, 8.9 in 120 and 13 in 50, the clang of the strike
                // that makes a gangsa shimmer and then sing. The resonator
                // tube under the bar swells the fundamental in over the
                // first 100 ms or so. Each partial is a rotating pair, four
                // multiplies a sample, and a bar that has died away (or
                // been damped) costs nothing.
                const bool due = nt.pluckIn >= 0 && nt.pluckIn < n - from;
                if (nt.ring > 1e-4f || nt.ringRise > 0 || due) {
                    constexpr int M = 5;
                    const float half = std::min(3.1f, hz * 0.0064f);
                    const float ratios[M] = {1.0f, 2.76f, 5.4f, 8.9f, 13.0f};
                    float rc[2 * M], rs[2 * M];
                    for (int j = 0; j < M; ++j)
                        for (int b = 0; b < 2; ++b) {
                            const float w = kTwoPi * std::min((hz + (b ? half : -half)) * ratios[j] * invRate, 0.45f);
                            rc[M * b + j] = std::cos(w);
                            rs[M * b + j] = std::sin(w);
                        }
                    // (A mode past 14 kHz is left out rather than folded.)
                    // The jegogan, the big bar under the ensemble, is struck
                    // with a padded mallet: its upper modes barely speak,
                    // and it hums on for many seconds.
                    const bool jegogan = &nt == &v.notes[5];
                    float level[M] = {0, 0.42f, 0.22f, 0.13f, 0.08f};
                    if (jegogan) {
                        level[1] = 0.2f;
                        level[2] = 0.05f;
                        level[3] = level[4] = 0;
                    }
                    for (int j = 2; j < M; ++j)
                        if (ratios[j] * hz > 14000.0f)
                            level[j] = 0;
                    const float ringFall = std::exp(
                        -1.0f / ((jegogan ? 4.5f : clampf(3.2f - (nt.midi - 60.0f) / 20.0f, 1.0f, 3.2f)) * m_rate));
                    // The polos left, the sangsih right; within a note, the
                    // pair of bars a little apart.
                    nt.side += (nt.sideTo - nt.side) * 0.3f;
                    const float pan = 0.55f * nt.side * sd.width;
                    const float gl = std::sqrt(0.5f * (1.0f - pan)), gr = std::sqrt(0.5f * (1.0f + pan));
                    const float spread = 0.25f * sd.width;
                    const float gU = std::sqrt(0.5f * (1.0f + spread)), gS = std::sqrt(0.5f * (1.0f - spread));
                    float (*o)[2] = nt.osc;
                    for (int i = start; i < n; ++i) {
                        if (i - from == nt.pluckIn) {
                            nt.ringPeak = std::max(nt.ring, nt.pluckAmp);
                            nt.ringRise = 24;
                            nt.ringDecay = ringFall;
                            v.clickEnv = std::max(v.clickEnv, (jegogan ? 0.3f : 1.0f) * nt.pluckAmp);
                        }
                        // A strike climbs over its half millisecond: the
                        // ring to its peak, the upper modes back to full and
                        // the resonator's share down to where it swells from
                        // (a bar struck while it rings would click if any of
                        // them jumped).
                        if (nt.ringRise > 0) {
                            const float r = 1.0f / float(nt.ringRise);
                            nt.ring += (nt.ringPeak - nt.ring) * r;
                            nt.m2 += (1.0f - nt.m2) * r;
                            nt.m3 += (1.0f - nt.m3) * r;
                            nt.m4 += (1.0f - nt.m4) * r;
                            nt.m5 += (1.0f - nt.m5) * r;
                            nt.bloom += (0.3f - nt.bloom) * r;
                            --nt.ringRise;
                        } else {
                            nt.ring *= nt.ringDecay;
                            nt.m2 *= m_fall1600ms;
                            nt.m3 *= m_fall400ms;
                            nt.m4 *= m_fall120ms;
                            nt.m5 *= m_fall50ms;
                            nt.bloom += (1.0f - nt.bloom) * m_bloom;
                        }
                        for (int j = 0; j < 2 * M; ++j) {
                            const float c = o[j][0], sn = o[j][1];
                            o[j][0] = c * rc[j] - sn * rs[j];
                            o[j][1] = c * rs[j] + sn * rc[j];
                        }
                        const float a[M] = {nt.bloom, level[1] * nt.m2, level[2] * nt.m3, level[3] * nt.m4,
                                            level[4] * nt.m5};
                        float u = 0, s2 = 0;
                        for (int j = 0; j < M; ++j) {
                            u += a[j] * o[j][1];
                            s2 += a[j] * o[M + j][1];
                        }
                        const float x = (jegogan ? kJegoganLevel : 0.72f) * nt.ring;
                        nl[i] += x * gl * (u * gU + s2 * gS);
                        nr[i] += x * gr * (u * gS + s2 * gU);
                    }
                    // (Rounding lets a rotating pair drift from the unit
                    // circle: put it back once a block.)
                    for (int j = 0; j < 2 * M; ++j) {
                        const float g = 1.5f - 0.5f * (o[j][0] * o[j][0] + o[j][1] * o[j][1]);
                        o[j][0] *= g;
                        o[j][1] *= g;
                    }
                }
                if (nt.pluckIn >= 0)
                    nt.pluckIn = nt.pluckIn >= n - from ? nt.pluckIn - (n - from) : -1;
            } else if (sd.osc == StyleDef::SteelOsc || sd.osc == StyleDef::SitarOsc) {
                // A string that bends: the sitar's, buzzing on the jawari,
                // its top string pulled up by the meend; the pedal steel's,
                // through a pickup near the bridge (most of the string a
                // ninth of a period earlier subtracted, a glassy comb that
                // still leaves the fundamental its body), its loop losing
                // its treble a little faster than the sitar's (round, not
                // bright), its third and fifth raised by the pedals and all
                // of them moved by the bar's vibrato. Low strings left, high
                // ones right.
                auto &str = nt.wire;
                const int k = int(&nt - v.notes);
                const float pan = (nt.role == ChordVoice::Low   ? -0.6f
                                   : nt.role == ChordVoice::Top ? 0.7f
                                                                : -0.4f + 0.3f * float(k)) *
                                  sd.width;
                const float gl = std::sqrt(0.5f * (1.0f - pan)), gr = std::sqrt(0.5f * (1.0f + pan));
                const bool waiting = nt.pluckIn >= 0 && nt.pluckIn < n - from;
                if (str.energy > 1e-6f || str.excLeft > 0 || waiting) {
                    const float pedals = nt.pedalOf == 1 ? v.bend : nt.pedalOf == 2 ? v.bendA : 0.0f;
                    const float bent = steel ? pedals * nt.pedal + v.lever * nt.lower + vibrato
                                             : (k == topNote ? v.bend * std::min(nt.lift, 2.0f) : 0.0f);
                    const float bhz = clampf(midiToHz(nt.midi + bent), 30.0f, m_rate * 0.2f);
                    // Steel strings sustain: the steel's ring for half a
                    // minute or more, the sitar's for twenty seconds, both
                    // through loops that lose little of their treble a pass
                    // (the jawari keeps the sitar's overtones fed). In a
                    // jhala the left hand lets the frets go between the
                    // rakes: a couple of seconds.
                    const float ring = steel ? kSteelRing : G.active ? kJhalaRing : kSitarRing;
                    const float bright = steel ? 0.94f
                                               : clampf(0.97f - 0.08f * (bhz / 1500.0f), 0.75f, 0.97f);
                    str.tune(bhz, m_rate, ring, bright, n - start);
                    const float pick = 0.11f * str.delay;
                    float e = 0;
                    for (int i = start; i < n; ++i) {
                        // The steel's pick is dark (a fingerpick under the
                        // volume pedal, nothing of it above about 3 kHz),
                        // the sitar's mizrab brighter (5 kHz).
                        if (i - from == nt.chokeIn)
                            str.dampTo(kJhalaChoke, int(kJhalaStop * m_rate));
                        if (i - from == nt.pluckIn) {
                            if (steel)
                                str.pluck(kSteelPick * nt.pluckAmp * (0.6f + 0.5f * v.vel), 0.5f, 3000.0f);
                            else
                                str.pluck(kSitarPick * nt.pluckAmp * (0.6f + 0.5f * v.vel), 1.0f, 5000.0f);
                        }
                        float x = str.step(v.rng);
                        e = std::max(e, std::fabs(x));
                        x = steel ? 0.8f * (x - kSteelComb * str.read(pick)) : str.jawari(x);
                        nl[i] += x * gl;
                        nr[i] += x * gr;
                    }
                    // (A pick shorter than the period leaves blocks of the
                    // line quiet while the wave goes round: the level is held
                    // over them, so a string is never taken for dead.)
                    str.energy = std::max(e, 0.9f * str.energy);
                }
                if (nt.pluckIn >= 0)
                    nt.pluckIn = nt.pluckIn >= n - from ? nt.pluckIn - (n - from) : -1;
                if (nt.chokeIn >= 0)
                    nt.chokeIn = nt.chokeIn >= n - from ? nt.chokeIn - (n - from) : -1;
            } else if (sd.osc == StyleDef::ChamberOsc) {
                const int k = int(&nt - v.notes);
                const bool bowed = !v.releasing && (!G.active || G.g[start] > 0.25f);
                nt.chamber.render(nl, nr, start, n, nt.midi, v.pressureSm, v.filterSm, v.vel, bowed, k, sd.width);
            } else if (sd.osc == StyleDef::ChoirOsc) {
                const int k = int(&nt - v.notes);
                const bool singing = !v.releasing && (!G.active || G.g[start] > 0.25f);
                nt.choir.render(nl, nr, start, n, nt.midi, v.pressureSm, v.filterSm, v.posYSm - 0.5f, v.vel, singing, k,
                                sd.width);
            } else if (sd.osc == StyleDef::NylonOsc) {
                // Classical nylon acoustic guitar: each chord note on its own
                // dual-polarisation nylon waveguide, spread low-to-high across
                // the stereo mic image, fed into the shared hollow body.
                auto &str = nt.nylon;
                const int k = int(&nt - v.notes);
                // Alternating balanced stereo mic placement across chord voices
                // (bass slightly left, inner/upper voices spread symmetrically L/R).
                static const float corePan[4] = {-0.76f, +0.74f, -0.48f, +0.82f};
                const float pan = (nt.role == ChordVoice::Low   ? -0.36f
                                   : nt.role == ChordVoice::Top ? +0.62f
                                                                : corePan[std::clamp(k, 0, 3)]) *
                                  sd.width;
                const float gl = std::sqrt(0.5f * (1.0f - pan)), gr = std::sqrt(0.5f * (1.0f + pan));
                const bool waiting = nt.pluckIn >= 0 && nt.pluckIn < n - from;
                if (str.active || waiting) {
                    const float bright =
                        clampf(0.05f + 0.92f * v.pressureSm + 0.14f * (v.vel - 0.6f), 0.03f, 1.0f);
                    for (int i = start; i < n; ++i) {
                        if (i - from == nt.pluckIn) {
                            const float pvel = clampf(nt.pluckAmp * (0.36f + 0.64f * v.vel), 0.16f, 1.12f);
                            str.pluck(nt.midi, pvel, bright, m_rate, v.rng.next());
                        }
                        const float x = str.step();
                        nl[i] += x * gl;
                        nr[i] += x * gr;
                    }
                }
                if (nt.pluckIn >= 0)
                    nt.pluckIn = nt.pluckIn >= n - from ? nt.pluckIn - (n - from) : -1;
            } else if (sd.osc == StyleDef::AcousticOsc) {
                // The steel-string acoustic: each string its own waveguide,
                // the bass strings a little left and the trebles right (the
                // pair of mics in front of the guitar), into the body.
                auto &str = nt.steel;
                const int k = int(&nt - v.notes);
                const float pan = (-0.42f + 0.168f * float(k)) * sd.width;
                const float gl = std::sqrt(0.5f * (1.0f - pan)), gr = std::sqrt(0.5f * (1.0f + pan));
                const bool waiting = nt.pluckIn >= 0 && nt.pluckIn < n - from;
                if (str.active || waiting) {
                    const float tone = clampf(0.1f + 1.0f * v.pressureSm + 0.12f * (v.vel - 0.6f), 0.0f, 1.0f);
                    for (int i = start; i < n; ++i) {
                        if (i - from == nt.pluckIn) {
                            acoustic::Stroke st;
                            // (Pressing harder strums harder: louder, and the pick lets go faster.)
                            st.vel = clampf(nt.pluckAmp * (0.3f + 0.42f * v.vel + 0.4f * v.pressureSm), 0.08f, 1.15f);
                            // (Upstrokes catch the trebles brighter; an accent digs in.)
                            st.tone = clampf(tone + (nt.pluckUp ? 0.08f : 0.0f) + 0.5f * (nt.pluckAmp - 0.8f),
                                             0.0f, 1.0f);
                            st.touch = acoustic::Touch::Pick;
                            st.up = nt.pluckUp;
                            st.mute = nt.pluckMute;
                            str.strike(nt.midi, st, m_rate, v.rng.next(), k);
                        }
                        const float x = str.step();
                        nl[i] += x * gl;
                        nr[i] += x * gr;
                    }
                }
                if (nt.pluckIn >= 0)
                    nt.pluckIn = nt.pluckIn >= n - from ? nt.pluckIn - (n - from) : -1;
            } else if (sd.osc == StyleDef::FeltOsc) {
                // Felt upright acoustic piano: each note of the chord has its
                // own coupled 2/3-string waveguide voice with soft woollen
                // hammer physics and mechanical realism. Pressure shapes
                // hammer velocity; within-row Y + Twist/filter shape felt intimacy.
                const bool waiting = nt.pluckIn >= 0 && nt.pluckIn < n - from;
                const bool ringing = nt.feltSlot >= 0 && m_feltNotes[size_t(nt.feltSlot)].active();
                const float pressOpen = 0.16f * clampf((v.pressureSm - 0.65f) / 0.35f, 0.0f, 1.0f);
                const float intimacy = clampf(feltIntimacyOf(v.posYSm, v.filterSm) - pressOpen, 0.0f, 1.0f);
                if (ringing)
                    m_feltNotes[size_t(nt.feltSlot)].setIntimacy(intimacy);
                if (ringing || waiting) {
                    const float touchVel =
                        std::pow(clampf(0.03f * v.vel + 0.97f * v.pressureSm, 0.04f, 1.0f), 0.56f);
                    const float hammerVel = clampf(touchVel * clampf(nt.pluckAmp, 0.4f, 1.15f), 0.05f, 1.0f);
                    for (int i = start; i < n; ++i) {
                        if (i - from == nt.pluckIn) {
                            if (nt.feltSlot < 0)
                                nt.feltSlot = allocFeltNote();
                            if (nt.feltSlot >= 0) {
                                m_feltAge[size_t(nt.feltSlot)] = ++m_feltClock;
                                m_feltNotes[size_t(nt.feltSlot)].strike(nt.target, hammerVel, intimacy);
                            }
                        }
                        if (nt.feltSlot >= 0 && m_feltNotes[size_t(nt.feltSlot)].active())
                            m_feltNotes[size_t(nt.feltSlot)].step(nl[i], nr[i]);
                    }
                    if (nt.feltSlot >= 0) {
                        m_feltStepped[size_t(nt.feltSlot)] = true;
                        m_feltGain[size_t(nt.feltSlot)] = sd.gain * g1 * nt.amp * nt.onset * noteNorm;
                        m_feltNotes[size_t(nt.feltSlot)].finishBlock();
                        if (!m_feltNotes[size_t(nt.feltSlot)].active())
                            nt.feltSlot = -1;
                    }
                }
                if (nt.pluckIn >= 0)
                    nt.pluckIn = nt.pluckIn >= n - from ? nt.pluckIn - (n - from) : -1;
            } else if (sd.osc == StyleDef::CleanOsc) {
                // Shimmering clean chorus electric guitar: each chord note on its
                // own dual-polarisation steel waveguide + Strat pos-4 pickup comb,
                // spread gently across the stereo field into the JC-120/Twin bus.
                auto &str = nt.clean;
                const int k = int(&nt - v.notes);
                static const float corePan[4] = {-0.07f, +0.07f, +0.03f, -0.03f};
                const float pan = (nt.role == ChordVoice::Low   ? 0.0f
                                   : nt.role == ChordVoice::Top ? 0.0f
                                                                : corePan[std::clamp(k, 0, 3)]) *
                                  sd.width;
                const float gl = std::sqrt(0.5f * (1.0f - pan)), gr = std::sqrt(0.5f * (1.0f + pan));
                const float yCtrl = clampf(v.posYSm + (v.filterSm - 0.5f) * 1.15f, 0.0f, 1.0f);
                const float puBlend = clampf(0.18f + 0.72f * yCtrl, 0.0f, 1.0f);
                str.setPickupBlend(puBlend);
                const bool waiting = nt.pluckIn >= 0 && nt.pluckIn < n - from;
                if (str.active || waiting) {
                    const float bright =
                        clampf(0.06f + 0.90f * v.pressureSm + 0.14f * (v.vel - 0.6f), 0.04f, 1.0f);
                    for (int i = start; i < n; ++i) {
                        if (i - from == nt.pluckIn) {
                            const float pvel = clampf(nt.pluckAmp * (0.30f + 0.70f * v.vel) *
                                                          (0.50f + 0.58f * v.pressureSm),
                                                      0.14f, 1.15f);
                            str.pluck(nt.midi, pvel, bright, m_rate, v.rng.next(), 0.58f);
                        }
                        const float x = str.step();
                        nl[i] += x * gl;
                        nr[i] += x * gr;
                    }
                }
                if (nt.pluckIn >= 0)
                    nt.pluckIn = nt.pluckIn >= n - from ? nt.pluckIn - (n - from) : -1;
            } else if (sd.osc == StyleDef::FmEpOsc) {
                // The DX7 E.PIANO 1: one six-operator voice a note. The key is
                // down while the chord is held (and, on a gate, while its hit
                // lasts): let go, the operators fall at their release rates.
                // Struck harder (the landing, and pressing on, which a
                // keyboardist's weight is) is the DX7's key velocity.
                auto &fm = nt.fm;
                const bool waiting = nt.pluckIn >= 0 && nt.pluckIn < n - from;
                if (fm.active() || waiting) {
                    const bool down = !v.releasing && (!G.active || G.g[start] > 0.25f);
                    if (!down)
                        fm.keyOff();
                    // A little of the keyboard across the stereo field: the
                    // DX7 is mono, the mic'd Rhodes it stands in for is not.
                    const float pan = clampf((nt.midi - 62.0f) / 24.0f, -1.0f, 1.0f) * sd.width;
                    const float gl = std::sqrt(0.5f * (1.0f - pan)), gr = std::sqrt(0.5f * (1.0f + pan));
                    // (A key about to be struck takes its pitch from the
                    // strike: the old note's release keeps its own.)
                    if (nt.pluckIn < 0 && std::fabs(nt.midi - fm.note()) > 1e-3f)
                        fm.setPitch(nt.midi);
                    const float bri = clampf((v.filterSm - 0.5f) * 1.6f + (v.posYSm - 0.5f) * 0.5f, -1.0f, 1.0f);
                    fm.setBrilliance(bri);
                    for (int i = start; i < n; ++i) {
                        if (i - from == nt.pluckIn) {
                            // (A touch's velocity runs 0.35..1; with the press it
                            // spans the DX7's whole 1..127: a feather is about 30,
                            // a full press 127. The hand's accent and weighting
                            // scale it, never past full.)
                            const float landed = clampf((v.vel - 0.35f) / 0.65f, 0.0f, 1.0f);
                            const float vel = clampf(std::min(nt.pluckAmp, 1.0f) *
                                                         (0.06f + 0.40f * landed + 0.60f * v.pressureSm),
                                                     0.03f, 1.0f);
                            fm.noteOn(dx7::ePiano1(), nt.midi, vel, bri);
                        }
                        const float x = fm.step();
                        nl[i] += x * gl;
                        nr[i] += x * gr;
                    }
                }
                if (nt.pluckIn >= 0)
                    nt.pluckIn = nt.pluckIn >= n - from ? nt.pluckIn - (n - from) : -1;
            } else if (sd.osc == StyleDef::DriveOsc) {
                // The high-gain guitar: each string played by both takes,
                // take A to the left amp's bus, take B to the right's. The
                // gate's end lifts the fretting hand (a staccato stop); a
                // string the chord no longer has, or a chord let go, is
                // damped by the hands, not left to feed the amp.
                auto &dn = nt.drive;
                const bool waiting = nt.pluckIn >= 0 && nt.pluckIn < n - from;
                if (dn.active() || waiting) {
                    const bool gone = nt.ampTarget < 0.01f || !nt.exists;
                    if ((v.releasing || gone) && !dn.released) {
                        dn.damp(v.releasing ? 0.035f : 0.02f);
                        dn.released = true;
                    }
                    // (Under the palm the chugs are shaped by the palm alone, legato:
                    // only open stabs are stopped by the fretting hand.)
                    const bool stops = G.active && !v.releasing && m_rhythm[v.style].length < 0.95f &&
                                       nt.pluckMute < 0.5f;
                    for (int i = start; i < n; ++i) {
                        if (stops && G.hitOff[i] && dn.active())
                            dn.damp(0.012f + 0.02f * m_rhythm[v.style].length);
                        if (i - from == nt.pluckIn && !gone) {
                            const float pvel = clampf(nt.pluckAmp * (0.4f + 0.6f * v.vel) * (0.62f + 0.5f * v.pressureSm),
                                                      0.12f, 1.2f);
                            const float bright = clampf(0.3f + 0.6f * v.pressureSm + 0.1f * (v.vel - 0.6f), 0.0f, 1.0f);
                            dn.strike(nt.target, pvel, bright, nt.pluckMute);
                        }
                        float a = 0.0f, b = 0.0f;
                        dn.step(m_rate, a, b);
                        nl[i] += a;
                        nr[i] += b;
                    }
                }
                if (nt.pluckIn >= 0)
                    nt.pluckIn = nt.pluckIn >= n - from ? nt.pluckIn - (n - from) : -1;
            } else if (sd.osc == StyleDef::WurliOsc || sd.osc == StyleDef::ClavOsc) {
                // The Wurlitzer's reed or the Clavinet's string, one a note,
                // each struck as the chord (or a hit of its gate) arrives:
                // the touch's speed and the finger's pressure are the
                // hammer's (or the tangent's) velocity.
                const bool wurli = sd.osc == StyleDef::WurliOsc;
                const int k = int(&nt - v.notes);
                static const float corePan[4] = {-0.06f, +0.06f, +0.02f, -0.02f};
                const float pan = (nt.role == ChordVoice::Core ? corePan[std::clamp(k, 0, 3)] : 0.0f) * sd.width;
                const float gl = std::sqrt(0.5f * (1.0f - pan)), gr = std::sqrt(0.5f * (1.0f + pan));
                const bool waiting = nt.pluckIn >= 0 && nt.pluckIn < n - from;
                if (!wurli) {
                    nt.clav.setPickup(v.posYSm);
                    nt.clav.tickSelector(n - start);
                    // Leaning on the key, past the pressure it was struck
                    // with, pulls the string sharp against the anvil (a hard
                    // strike alone stays in tune).
                    nt.keyPress = std::min(nt.keyPress, v.pressureSm);
                    const float lean = clampf((v.pressureSm - nt.keyPress - 0.06f) / 0.3f, 0.0f, 1.0f);
                    nt.clav.setBend(16.0f * lean * lean);
                }
                const bool sounding = wurli ? nt.wurli.active() : nt.clav.active();
                if (sounding || waiting) {
                    // (The Wurlitzer's curve reaches a little higher: a full
                    // press digs the reed into its bark.)
                    const float p = clampf(v.pressureSm, 0.03f, 1.0f), tv = clampf(v.vel, 0.0f, 1.0f);
                    const float touch = wurli ? std::pow(p, 1.3f) * (0.85f + 0.3f * tv)
                                              : std::pow(p, 1.4f) * (0.8f + 0.2f * tv);
                    for (int i = start; i < n; ++i) {
                        if (i - from == nt.pluckIn) {
                            const float hv = clampf(touch * clampf(nt.pluckAmp, 0.4f, 1.15f), 0.03f, 1.1f);
                            if (wurli)
                                nt.wurli.strike(nt.target, hv, 0x200Au);
                            else {
                                nt.clav.strike(nt.target, hv, 0xD6u, false);
                                nt.keyPress = v.pressureSm;
                            }
                        }
                        const float x = (wurli ? kWurliLevel * nt.wurli.step() : kClavLevel * nt.clav.step());
                        nl[i] += x * gl;
                        nr[i] += x * gr;
                    }
                }
                if (nt.pluckIn >= 0)
                    nt.pluckIn = nt.pluckIn >= n - from ? nt.pluckIn - (n - from) : -1;
            } else if (sd.osc == StyleDef::BrassOsc) {
                const int k = int(&nt - v.notes);
                const bool blown = !v.releasing && (!G.active || G.g[start] > 0.25f);
                nt.brass.render(nl, nr, start, n, nt.midi, v.pressureSm, v.filterSm, v.vel, blown, k, sd.width);
            } else if (sd.osc == StyleDef::VibesOsc) {
                // The pedal is down while the chord is held (and the gate
                // open); each hit of a gate restrikes the bars.
                const bool down = !v.releasing && (!G.active || G.g[start] > 0.25f);
                if (G.active && !v.releasing)
                    for (int i = start; i < n; ++i)
                        if (G.hitOn[i]) {
                            nt.vibes.hit(0.6f + 0.4f * v.vel, i - start);
                            break;
                        }
                const bool motor = v.filterSm > 0.1f;
                const float motorHz = 1.2f + 8.8f * std::pow(clampf((v.filterSm - 0.1f) / 0.9f, 0.0f, 1.0f), 1.4f);
                if (motor)
                    m_vibesHz = motorHz;
                const float pan = clampf((nt.target - 70.0f) / 20.0f, -0.6f, 0.6f) * sd.width;
                const float hard = clampf(0.15f + 0.8f * v.posYSm + 0.15f * v.pressureSm, 0.0f, 1.0f);
                nt.vibes.render(nl, nr, start, n, nt.target, v.pressureSm, hard, down, sd.r, motor, motorHz,
                                m_vibesShaft, pan, m_rate, v.rng.next());
            } else {
                // Two-operator FM at 1:1, its index falling with the strike, so
                // a chord starts bright and hammered and mellows as it rings,
                // with an octave modulator for the attack's clang; a second
                // carrier a few cents off as the stereo side.
                const float incL = hz * v.ratio[0] * invRate, incR = hz * v.ratio[1] * invRate;
                const float incM = std::min(hz * 2.0f * invRate, 0.45f);
                float pl = nt.phase[0], pr = nt.phase[1], pm = nt.phase2[0];
                // High notes are less bright, as on the real thing.
                const float bright = clampf(1.4f - (nt.midi - 60.0f) / 40.0f, 0.4f, 1.4f);
                const float idx0 = (0.7f + 2.3f * v.vel) * bright / kTwoPi;
                const float side = kSide * sd.width;
                for (int i = start; i < n; ++i) {
                    pl = wrap01(pl + incL);
                    pr = wrap01(pr + incR);
                    pm = wrap01(pm + incM);
                    const float idx = idx0 * (0.18f + strikeAt[i]);
                    const float mod = lut(tb.sine, pm) * 0.35f * strikeAt[i] / kTwoPi;
                    const float ml = lut(tb.sine, pl) * idx + mod, mr = lut(tb.sine, pr) * idx + mod;
                    const float mid = lut(tb.sine, wrap01(pl + ml)) * kMid, sd2 = lut(tb.sine, wrap01(pr + mr)) * side;
                    nl[i] += mid + sd2;
                    nr[i] += mid - sd2;
                }
                nt.phase[0] = pl;
                nt.phase[1] = pr;
                nt.phase2[0] = pm;
            }
            const float onsetStep = 1.0f / (0.002f * m_rate);
            for (int i = start; i < n; ++i) {
                const float a = (a0 + da * float(i)) * nt.onset;
                if (nt.onset < 1.0f)
                    nt.onset = std::min(1.0f, nt.onset + onsetStep);
                bL[i] += nl[i] * a;
                bR[i] += nr[i] * a;
            }
        }

        // The accordion's bass button: the bass reed on the note and a reed
        // an octave over it (the low reeds alone would sit under the page's
        // high-pass), the root and the fifth of the key by turns.
        if (buttons) {
            float bassMidi = v.bassMidi + (v.bassOnFifth ? v.fifthSemis : 0.0f);
            if (bassMidi > 56.0f)
                bassMidi -= 12.0f;
            const float inc0 = midiToHz(bassMidi) * invRate;
            const float incs[2] = {inc0, 2.0f * inc0};
            static const float duties[2] = {0.34f, 0.22f}, levels[2] = {0.75f, 0.5f};
            for (int u = 0; u < 2; ++u) {
                float ph = v.lhPhase[u];
                for (int i = from; i < n; ++i) {
                    const float inc = incs[u] * (1.0f - kFlutter * flutAt[i]);
                    ph += inc;
                    if (ph >= 1.0f)
                        ph -= 1.0f;
                    float p2 = ph + duties[u];
                    if (p2 >= 1.0f)
                        p2 -= 1.0f;
                    const float saw = 2.0f * ph - 1.0f - polyBlep(ph, inc);
                    const float saw2 = 2.0f * p2 - 1.0f - polyBlep(p2, inc);
                    const float x = (0.5f * (saw - saw2) + 0.3f * saw) * bassAt[i] * levels[u] * kBass;
                    bL[i] += x;
                    bR[i] += x;
                }
                v.lhPhase[u] = ph;
            }
        }

        // Envelopes, gate, filter, pump.
        const float knob = (v.filterSm - 0.5f) * 0.9f;
        const float build = 0.07f * float(m_globalRate - 1);
        const float keyTrack = topMidi > 0 ? 0.12f * (topMidi - 64.0f) / 24.0f : 0.0f;
        // (The accordion's bellows brighten it sample by sample, below;
        // the choir's filter/pressure morph its 5-formant vocal tracts directly.)
        const bool choir = sd.osc == StyleDef::ChoirOsc;
        const float base = choir ? (0.94f + 0.10f * (v.filterSm - 0.5f) + build)
                                 : (sd.cutoff + knob + (accordion ? 0.0f : 0.16f * (v.pressureSm - 0.5f)) + build +
                                    keyTrack);
        const float accent = 0.6f + 0.6f * v.vel;
        // The accordion's gate shakes the bellows rather than cutting the
        // sound (below).
        const bool chop = G.active && !sd.retrig && !accordion;
        // The tines, the bars, the sitar and the nylon guitar ring on between
        // the gate's hits: the hits strike/strum them, they never VCA-chop them.
        const bool strikeGate = G.active && sd.retrig && !tines && sd.osc != StyleDef::SitarOsc &&
                                sd.osc != StyleDef::NylonOsc && sd.osc != StyleDef::CleanOsc &&
                                sd.osc != StyleDef::FmEpOsc &&
                                sd.osc != StyleDef::AcousticOsc &&
                                sd.osc != StyleDef::DriveOsc;
        const bool ladder = sd.osc == StyleDef::Saw;
        const bool mono = sd.osc == StyleDef::StringOsc; // one filter does for both sides
        const float clickLevel = v.style == Piano     ? 0.16f
                                 : v.style == Keys    ? 0.035f
                                 : v.style == Kalimba ? 0.03f
                                 : v.style == Gamelan ? 0.05f
                                                      : 0.1f;
        const bool click = struck;
        const bool kalimba = sd.osc == StyleDef::KalimbaOsc, gamelan = sd.osc == StyleDef::GamelanOsc;
        // The kalimba's bottle caps: how hard they rattle (pressing harder
        // loosens them; how far a tine must swing to lift them is set in its
        // oscillator).
        const float rattle = kRattle * (0.5f + v.pressureSm);
        const bool guitar = sd.osc == StyleDef::PluckedOsc;
        const bool felt = sd.osc == StyleDef::FeltOsc;
        const bool clean = sd.osc == StyleDef::CleanOsc;
        const bool keys = isKeys(sd);
        const float graceDecay = std::exp(-1.0f / (0.008f * m_rate));
        const float clickDecay = std::exp(-1.0f / (0.0035f * m_rate));
        // (The steel's pressure is its pedals, the accordion's its bellows,
        // chamber strings swell with bow pressure, nylon uses pressure for
        // flesh-to-nail tone, felt for hammer dynamics, clean guitar for thumb-to-chime.)
        const bool chamber = sd.osc == StyleDef::ChamberOsc;
        const bool nylon = sd.osc == StyleDef::NylonOsc;
        const bool brass = sd.osc == StyleDef::BrassOsc;
        const bool fmep = sd.osc == StyleDef::FmEpOsc;
        const bool vibes = sd.osc == StyleDef::VibesOsc;
        const float pressed = accordion || steel || felt || fmep || vibes ? 1.0f
                              : chamber                  ? 0.85f + 0.30f * v.pressureSm
                              : choir                    ? 0.86f + 0.28f * v.pressureSm
                              : nylon                    ? 0.80f + 0.38f * v.pressureSm
                              : clean                    ? 0.78f + 0.42f * v.pressureSm
                              : brass                    ? 0.88f + 0.16f * v.pressureSm
                              : sd.osc == StyleDef::AcousticOsc ? 0.95f + 0.1f * v.pressureSm
                              : driven                   ? 1.0f
                                                         : 0.82f + 0.36f * v.pressureSm;
        // (The DX7 sets its own loudness from key velocity, per operator.)
        const float gain = felt || fmep || driven || keys || vibes ? sd.gain : sd.gain * (0.5f + 0.5f * v.vel) * pressed;
        // The organ's rotor, slow; the electric piano's tremolo, a stereo
        // pan at a few hertz (it keeps the mono sum whole). Each moves
        // smoothly across the block.
        const float rotDepth = v.style == Organ ? 0.13f : v.style == Keys ? 0.24f : 0.0f;
        const float rot0 = rotDepth * lut(tb.sine, v.leslie);
        v.leslie = wrap01(v.leslie + float(n) * (v.style == Keys ? 4.4f : 0.85f) * invRate);
        const float rot1 = rotDepth * lut(tb.sine, v.leslie);
        float peak = 0;
        const float sustain = steel ? v.sustGain : 1.0f;
        for (int i = from; i < n; ++i) {
            if (v.minHold > 0 && --v.minHold == 0 &&
                (v.lateRelease || (strikeGate && !v.releasing && G.g[i] < 0.3f))) {
                v.amp.off();
                v.filt.off();
                if (guitar)
                    choke(v);
                if (felt)
                    releaseFeltNotes(v);
                if (keys)
                    releaseKeys(v);
            }
            if (strikeGate && !v.releasing) {
                if (G.hitOn[i]) {
                    v.amp.on();
                    v.filt.on();
                    v.clickEnv = 1; // (the strike already began climbing at this sample)
                }
                if (v.minHold == 0 && G.hitOff[i]) {
                    v.amp.off();
                    v.filt.off();
                    if (guitar)
                        choke(v);
                    if (felt)
                        releaseFeltNotes(v);
                    if (keys)
                        releaseKeys(v);
                }
            }
            float a = v.amp.step();
            if (steel)
                a *= a; // the volume pedal's swell (see swellIn)
            if (felt || keys || vibes)
                a = 1.0f; // the felt piano, the reeds, the strings and the vibraphone carry their own decay and dampers
            const float fe = v.filt.step();
            // The accordion's bellows (worked out above).
            const float bellows = accordion ? belAt[i] : 1.0f;
            if (((i - from) & 7) == 0) {
                // A wub opens the filter as it swells: the chord talks.
                const float wub = chop && G.smooth ? 0.32f * (G.g[i] - 0.55f) : 0.0f;
                const float bel = accordion ? 0.24f * (v.bellows - 0.5f) + 0.3f * (v.shake - 1.0f) - 0.08f * flutAt[i]
                                            : 0.0f;
                const float c = clampf(base + sd.envAmt * fe * accent + wub + bel, 0.0f, 1.12f);
                const float hz = std::min(60.0f * std::exp2(c * 8.1f), m_rate * 0.42f);
                if (ladder) {
                    v.ladL.set(hz, sd.res, m_rate);
                    v.ladR.set(hz, sd.res, m_rate);
                } else {
                    v.svfL.set(hz, 0.75f, m_rate);
                    if (!mono)
                        v.svfR.set(hz, 0.75f, m_rate);
                }
            }
            float xl = bL[i], xr = bR[i];
            if (kalimba) {
                // The box: its air and its wood, a little of each, rung by the
                // tines, and its hollow, knocked by each pluck.
                const float m = 0.5f * (xl + xr);
                const float body = 0.2f * v.bodyA.step(m).band + 0.12f * v.bodyB.step(m).band +
                                   kHollow * v.hollow.step(v.thump + 0.05f * m).band;
                v.thump *= m_fall3ms;
                // The thumb's soft thump (through the low-pass below too);
                // the caps, a tick each time a tine drops them (the knock of
                // the metal landing, the same each time, so the ticks a
                // period apart buzz at the tine's pitch, and a scrape of
                // noise falling away in under a millisecond), ringing in
                // their own narrow band at 3.6 kHz; and the nail's tick,
                // brighter and broader. Caps and nail come after the box (it
                // does not ring with them) and through a fourth-order
                // low-pass at 6 kHz: a rattle, never a hiss across the band.
                const float nz = v.rng.bipolar();
                const float thumb = v.clickBp.step(nz).band * v.clickEnv * clickLevel;
                v.capTick = std::max(v.capTick * m_capFall, lifted[i]);
                v.nail = std::max(v.nail * m_nailFall, nailed[i]);
                const float drop = kKnock * lifted[i] + nz * v.capTick;
                const float ticks = v.buzzBp.step(drop * rattle).band + v.nailBp.step(nz * v.nail * kNail).band;
                const float caps = v.capLp2.step(v.buzzLp.step(ticks + thumb).low).low;
                xl += body + caps;
                xr += body + caps;
                v.clickEnv *= clickDecay;
            } else if (gamelan) {
                // The mallet: a wooden thock, low-passed at 5 kHz (second
                // order, after its band), nothing of it reaching the top of
                // the band.
                if (v.clickEnv > 1e-4f) {
                    const float c =
                        v.buzzLp.step(v.clickBp.step(v.rng.bipolar()).band).low * v.clickEnv * clickLevel;
                    xl += c;
                    xr += c;
                    v.clickEnv *= clickDecay;
                }
            } else if (accordion) {
                // Air through the valves as they open (and as the bellows
                // turn), a faint breath under the reeds as long as they
                // blow, and each valve's knock as it opens.
                const float nz = v.rng.bipolar();
                const float air = v.clickBp.step(nz).band * (0.05f * v.clickEnv + 0.008f * v.bellows);
                const float thud = v.bodyA.step(nz * v.knock).band * 0.05f;
                xl += air + thud;
                xr += air + thud;
                v.clickEnv *= m_airDecay;
                v.knock *= clickDecay;
            } else if (click && v.clickEnv > 1e-4f) {
                // The hammer, or the organ's key click.
                const float c = v.clickBp.step(v.rng.bipolar()).band * v.clickEnv * clickLevel;
                xl += c;
                xr += c;
                v.clickEnv *= clickDecay;
            }
            if (ladder) {
                xl = v.ladL.step(xl);
                xr = v.ladR.step(xr);
            } else if (felt || clean || fmep || driven || keys || vibes) {
                // Tone (within-row Y + Twist + -/+) shapes the felt muffler rail/soundboard
                // or the clean electric pickup/Twin tone stack directly without level collapse.
            } else if (mono) {
                xl = xr = v.svfL.step(xl).low;
            } else {
                xl = v.svfL.step(xl).low;
                xr = v.svfR.step(xr).low;
            }
            float g = a * gain * bellows * sustain * (g0 + (g1 - g0) * float(i) * invN);
            if (chop) {
                if (v.graceHold > 0)
                    --v.graceHold;
                else
                    v.graceEnv *= graceDecay;
                g *= std::max(G.g[i], v.graceEnv);
            }
            if (sd.pump > 0)
                g *= 1.0f - sd.pump * (1.0f - m_pump[i]);
            const float rot = rot0 + (rot1 - rot0) * float(i) * invN;
            xl *= g * (1.0f + rot);
            xr *= g * (1.0f - rot);
            outL[i] += xl;
            outR[i] += xr;
            peak = std::max(peak, std::fabs(xl) + std::fabs(xr));
        }
        v.level = v.level * 0.9f + 0.1f * peak;
        // The steel's sustainer, a slow compressor on the strings' level:
        // the level the swell arrived at is the reference, let go over
        // about eight seconds; while the chord is held, half of whatever
        // the strings have fallen under it (in decibels) is made up, at
        // most 4 dB, moving over a few hundred milliseconds, so a long
        // chord holds its bloom as a steel through a sustain pedal does.
        if (steel) {
            const float raw = peak / std::max(1e-6f, v.sustGain);
            const bool swelling = v.amp.stage == Env::Attack;
            v.sustRef = swelling ? raw : std::max(raw, v.sustRef * std::exp(-float(n) / (8.0f * m_rate)));
            const float want = swelling || v.releasing ? 1.0f : clampf(std::sqrt(v.sustRef / std::max(1e-6f, raw)), 1.0f, 1.58f);
            v.sustGain += (want - v.sustGain) * (1.0f - std::exp(-float(n) / (0.3f * m_rate)));
        }
        if (felt) {
            bool any = false;
            for (const auto &nt : v.notes)
                if ((nt.feltSlot >= 0 && m_feltNotes[size_t(nt.feltSlot)].active()) || nt.pluckIn >= 0)
                    any = true;
            if (v.releasing && !any) {
                freeFeltNotes(v);
                v.active = false;
            }
        } else if (keys) {
            bool any = false;
            for (const auto &nt : v.notes)
                if (nt.pluckIn >= 0 || (sd.osc == StyleDef::WurliOsc ? nt.wurli.active() : nt.clav.active()))
                    any = true;
            if (v.releasing && !any)
                v.active = false;
        } else if (vibes) {
            bool any = false;
            for (const auto &nt : v.notes)
                any = any || nt.vibes.active();
            if (v.releasing && !any)
                v.active = false;
        } else if (v.releasing && v.amp.stage == Env::Idle) {
            v.active = false;
        }
    }

    // The two keyboards that carry their own physics, struck per note.
    static bool isKeys(const StyleDef &sd) { return sd.osc == StyleDef::WurliOsc || sd.osc == StyleDef::ClavOsc; }
    // The pickup current and the string's wave, to the level of the
    // page's other keyboards (see styleDef's gain for the fine match).
    static constexpr float kWurliLevel = 0.24f, kClavLevel = 0.04f;
    // The Wurlitzer's VIBRATO knob from Y within the row: none along the
    // bottom quarter, full at the top.
    static float wurliDepthOf(float posY) { return clampf((posY - 0.2f) / 0.75f, 0.0f, 1.0f); }

    void releaseKeys(ChordVoice &v, float fast = 0.0f) {
        for (auto &nt : v.notes) {
            nt.pluckIn = -1;
            nt.wurli.release(fast);
            nt.clav.release(fast);
        }
    }

    // The 200A's amp, one for every chord: its preamp, its tremolo (shared,
    // so the whole chord throbs together) and its speakers. Mono, as the
    // instrument is: both sides through the same tremolo.
    void processWurli(const float *inL, const float *inR, float *outL, float *outR, int n) {
        bool any = false;
        for (int i = 0; i < n && !any; ++i)
            any = inL[i] != 0.0f || inR[i] != 0.0f;
        if (!any && m_wurliQuiet > m_rate)
            return;
        m_wurliQuiet = any ? 0 : m_wurliQuiet + n;
        m_wurliAmpL.set(m_wurliDrive, m_wurliTone);
        m_wurliAmpR.set(m_wurliDrive, m_wurliTone);
        for (int i = 0; i < n; ++i) {
            m_wurliDepthSm += (m_wurliDepth - m_wurliDepthSm) * 0.0005f;
            const float t = m_wurliTrem.step(m_wurliDepthSm);
            outL[i] += kWurliOut * m_wurliAmpL.process(inL[i], t);
            outR[i] += kWurliOut * m_wurliAmpR.process(inR[i], t);
        }
    }
    void processClav(const float *inL, const float *inR, float *outL, float *outR, int n) {
        bool any = false;
        for (int i = 0; i < n && !any; ++i)
            any = inL[i] != 0.0f || inR[i] != 0.0f;
        if (!any && m_clavQuiet > m_rate)
            return;
        m_clavQuiet = any ? 0 : m_clavQuiet + n;
        m_clavRigL.set(m_clavTone, m_clavDrive);
        m_clavRigR.set(m_clavTone, m_clavDrive);
        for (int i = 0; i < n; ++i) {
            outL[i] += kClavOut * m_clavRigL.process(inL[i]);
            outR[i] += kClavOut * m_clavRigR.process(inR[i]);
        }
    }
    // (The Clavinet's strings go in at a level its preamp only colours, and
    // come back up after it, so its ghost notes stay ghost notes.)
    static constexpr float kWurliOut = 1.0f, kClavOut = 4.0f;

    static constexpr int kFeltPool = 36;

    // Maps within-row vertical position (0..1) and Twist/filter (0..1, 0.5 neutral)
    // onto full felt muffler intimacy (1 = thick wool .. 0 = open upright lid).
    static float feltIntimacyOf(float posY, float filter) {
        const float open = clampf(posY + (filter - 0.5f) * 1.35f, 0.0f, 1.0f);
        return clampf(1.0f - open, 0.0f, 1.0f);
    }

    int allocFeltNote() {
        if (m_feltNotes.empty())
            return -1;
        for (size_t i = 0; i < m_feltNotes.size(); ++i)
            if (!m_feltNotes[i].active())
                return int(i);
        // Pool full: steal quietest unstepped releasing note, else quietest releasing, else oldest.
        int best = -1;
        float quiet = 1e9f;
        for (size_t i = 0; i < m_feltNotes.size(); ++i)
            if (m_feltNotes[i].releasing() && !m_feltStepped[i] && m_feltNotes[i].level() < quiet) {
                quiet = m_feltNotes[i].level();
                best = int(i);
            }
        if (best < 0) {
            for (size_t i = 0; i < m_feltNotes.size(); ++i)
                if (m_feltNotes[i].releasing() && m_feltNotes[i].level() < quiet) {
                    quiet = m_feltNotes[i].level();
                    best = int(i);
                }
        }
        if (best < 0) {
            uint64_t oldest = ~0ull;
            for (size_t i = 0; i < m_feltNotes.size(); ++i)
                if (m_feltAge[i] < oldest) {
                    oldest = m_feltAge[i];
                    best = int(i);
                }
        }
        if (best >= 0) {
            for (auto &voice : m_voices)
                for (auto &nt : voice.notes)
                    if (nt.feltSlot == best)
                        nt.feltSlot = -1;
        }
        return best;
    }

    void releaseFeltNotes(ChordVoice &v, float fast = 0.0f) {
        for (auto &nt : v.notes) {
            nt.pluckIn = -1;
            if (nt.feltSlot >= 0 && size_t(nt.feltSlot) < m_feltNotes.size())
                m_feltNotes[size_t(nt.feltSlot)].release(fast);
        }
    }

    void freeFeltNotes(ChordVoice &v) {
        for (auto &nt : v.notes) {
            if (nt.feltSlot >= 0 && size_t(nt.feltSlot) < m_feltNotes.size())
                m_feltNotes[size_t(nt.feltSlot)].release(0.030f);
            nt.feltSlot = -1;
        }
    }

    float m_rate = 48000;
    uint64_t m_age = 0;
    // Room for every layer of a loop and the live lane to hold a chord with
    // the last ones ringing out, so a layer never takes another's voice.
    std::array<ChordVoice, 16> m_voices;
    Lane m_lanes[kLanes];
    Rhythm m_rhythm[StyleCount];
    int m_override = -1, m_globalRate = 1;
    int m_keyRoot = -1, m_keyFamily = 0, m_keyBright = 0;
    bool m_keyJust = false;
    int m_count = 7;
    float m_pump[kBlock] = {};
    float m_pumpView = 0;
    float m_loopGain = 1;
    double m_differFor = 0; // beats the live chord has differed from the loop's
    double m_onsetAt[kLanes] = {-1e9, -1e9, -1e9, -1e9, -1e9}; // the beat each lane's chord began
    static_assert(kLanes == 5);
    Svf m_hp1L, m_hp1R, m_hp2L, m_hp2R;
    Ensemble m_ensemble;
    DubEcho m_echo;
    GuitarAmp m_amp;
    Tarab m_tarab;
    SpringAmp m_spring;
    cello::ChamberHall m_chamber;
    nylonguitar::Body m_nylonBody;
    std::vector<feltpiano::Note> m_feltNotes;
    std::array<uint64_t, kFeltPool> m_feltAge{};
    std::array<float, kFeltPool> m_feltGain{};
    std::array<bool, kFeltPool> m_feltStepped{};
    uint64_t m_feltClock = 0;
    feltpiano::Soundboard m_feltBoard;
    float m_feltIntimacy = 0.50f, m_feltBloom = 0.35f;
    choir::CathedralHall m_choirHall;
    cleanguitar::ChordRig m_cleanRig;
    float m_cleanTone = 0.55f, m_cleanDrive = 0.45f, m_cleanChorus = 0.55f;
    brass::BrassHall m_brass;
    dx7::EpRig m_fmRig;
    acoustic::Body m_acBody;          // the dreadnought's body, its sympathetic strings and its room
    acoustic::ShapeCache m_shapes;    // the chord book, filled as chords are played
    drive::DriveRig m_driveRig;
    float m_driveTone = 0.5f, m_driveGain = 0.8f, m_driveKnob = 1.0f;
    wurlitzer::Tremolo m_wurliTrem;
    wurlitzer::Amp m_wurliAmpL, m_wurliAmpR;
    float m_wurliDepth = 0.35f, m_wurliDepthSm = 0.35f, m_wurliTone = 0.5f, m_wurliDrive = 0.4f;
    int m_wurliQuiet = 1 << 30;
    clavinet::Rig m_clavRigL, m_clavRigR;
    float m_clavTone = 0.5f, m_clavDrive = 0.3f;
    int m_clavQuiet = 1 << 30;
    float m_vibesShaft = 0, m_vibesHz = 4.5f;
    Svf m_hpDeep1L, m_hpDeep1R, m_hpDeep2L, m_hpDeep2R;
    // Falls a sample, worked out once: the kalimba's upper modes and its
    // strike's pitch drop, the gamelan's upper modes, a damped bar, the
    // accordion's air; and the gamelan's resonator bloom, the bellows' and
    // their shake's smoothing.
    float m_fall8ms = 0, m_fall20ms = 0, m_fall40ms = 0, m_fall400ms = 0, m_fall1600ms = 0, m_tetekep = 0;
    float m_thumbDamp = 0;
    float m_airDecay = 0, m_bloom = 0, m_bellowsCoef = 0, m_shakeCoef = 0, m_buttonOn = 0, m_buttonOff = 0;
    float m_fall2ms = 0, m_fall3ms = 0, m_fall25ms = 0, m_capFall = 0, m_nailFall = 0, m_fall120ms = 0, m_fall50ms = 0;
    // The kalimba's caps' and nail's levels.
    static constexpr float kRattle = 0.05f, kNail = 0.05f, kKnock = 6.0f;
    // The gamelan's jegogan: how hard it is struck and how loud it sounds.
    static constexpr float kJegogan = 1.0f, kJegoganLevel = 0.3f;
    // Its angsel: how long it waits at most for the next stroke, how hard
    // that stroke is, and how long it rings before the hands damp it.
    static constexpr float kAngselWait = 0.5f, kAngsel = 1.6f, kAngselRing = 0.13f;
    // The kalimba box's hollow: where it sings and how loud.
    static constexpr float kHollowHz = 150.0f, kHollow = 0.1f;
    // The accordion: how far a turn of the bellows sags its reeds (a share
    // of the pitch, about 7 cents) and its bass button's level.
    static constexpr float kFlutter = 0.004f, kBass = 1.4f, kChordButton = 1.35f;
    // The right hand's chord under the Stradella buttons: about 12 dB under
    // the chord button at a medium touch.
    static constexpr float kRightHand = 0.45f;
    // The bending strings: how long they ring (seconds to fall 60 dB) and
    // how hard they are picked, set so each sits at the piano's loudness.
    // (The steel's low string's level, and how much of the string a ninth
    // of a period back its pickup takes off: not all, so the fundamental
    // keeps its body.)
    static constexpr float kSteelLow = 0.9f, kSteelComb = 0.6f, kSteelRing = 60.0f, kSteelPick = 2.75f;
    static constexpr float kSitarRing = 22.0f, kSitarPick = 3.0f;
    // The sitar's jhala: how long its strings ring under it, what a rake
    // leaves of the last one's ring and how long the hand takes to stop it,
    // how hard the chikari are struck between the rakes, and the rakes
    // themselves (harder than the alap's).
    static constexpr float kJhalaRing = 0.45f, kJhalaChoke = 0.15f, kJhalaStop = 0.006f, kJhala = 2.0f,
                           kJhalaRake = 1.0f;
};

}
