#pragma once

// Live MIDI Out (with MPE support and 24 PPQN MIDI clock) and MIDI In routing.
// Drains Studio::popLiveNote() off the audio thread and translates into MIDI 1.0
// or MPE (Lower Zone Ch 2..15, ±48 semitone pitch bend, CC74 timbre/slide,
// channel pressure; Drums on Ch 16 in MPE mode or Ch 10 in standard mode).

#include <cstdint>
#include <functional>
#include <map>
#include <vector>

#include "platform.h"
#include "studio.h"

namespace tf {

class MidiRouter {
public:
    using SendFn = std::function<void(const MidiMessage &)>;

    explicit MidiRouter(SendFn send = {});

    void setSend(SendFn send) { m_send = std::move(send); }
    void setMpe(bool on);
    bool mpe() const { return m_mpe; }

    // Sends MPE Configuration Message (Lower Zone: 14 member channels Ch 2..15,
    // ±48 semitone pitch bend range) when MPE is enabled.
    void sendSetup();

    // Processes one live note or expression event from Studio::popLiveNote().
    void processNote(const Studio::LiveNote &ev);

    // Flushes timed Note Offs (drums/arp hits) and emits 24 PPQN MIDI Clock
    // pulses synced to `currentSample` / `currentBeat`.
    void tick(uint64_t currentSample, double currentBeat, bool playing);

    // Ends every sounding note cleanly (Note Off + All Notes Off CC123).
    void allNotesOff();

    static int standardChannelForPart(int part);

private:
    struct VoiceKey {
        int part = 0;
        int key = 0;
        bool operator<(const VoiceKey &o) const {
            return part != o.part ? part < o.part : key < o.key;
        }
    };
    struct ActiveVoice {
        int channel = 0;       // 0-based (0..15)
        int note = 60;         // base integer MIDI note sent on Note On
        uint64_t seq = 0;      // for LRU voice stealing
        int lastBend = 8192;
        int lastSlide = -1;
        int lastPressure = -1;
    };
    struct TimedOff {
        uint64_t offSample = 0;
        int channel = 0;
        int note = 0;
    };

    void sendRaw(uint8_t b0);
    void sendRaw(uint8_t b0, uint8_t b1);
    void sendRaw(uint8_t b0, uint8_t b1, uint8_t b2);
    int allocateMpeChannel();
    void sendPitchBend(int ch, float semis, float rangeSemis, int &lastBend);

    SendFn m_send;
    bool m_mpe = true;
    uint64_t m_seq = 0;
    std::map<VoiceKey, ActiveVoice> m_active;
    std::vector<TimedOff> m_timed;
    int64_t m_lastClockTick = -1;
    bool m_wasPlaying = false;
};

}
