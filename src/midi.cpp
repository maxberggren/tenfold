#include "midi.h"

#include <algorithm>
#include <cmath>

namespace tf {

namespace {

constexpr int kDrumsPart = 0;
// MPE Lower Zone: Master = Ch 1 (0), Members = Ch 2..15 (1..14), Drums = Ch 16 (15).
constexpr int kMpeFirstCh = 1;
constexpr int kMpeLastCh = 14;
constexpr int kMpeMemberCount = kMpeLastCh - kMpeFirstCh + 1; // 14 channels (>10 fingers)
constexpr int kMpeDrumsCh = 15;
constexpr float kMpeBendRange = 48.0f;
constexpr float kStdBendRange = 2.0f;

}

MidiRouter::MidiRouter(SendFn send) : m_send(std::move(send)) {}

void MidiRouter::setMpe(bool on) {
    if (m_mpe == on)
        return;
    allNotesOff();
    m_mpe = on;
    sendSetup();
}

int MidiRouter::standardChannelForPart(int part) {
    // Drums on GM Ch 10 (index 9), melodic parts on Ch 2..9 (indices 1..8).
    if (part == kDrumsPart)
        return 9;
    return std::clamp(part, 1, 8);
}

void MidiRouter::sendRaw(uint8_t b0) {
    if (!m_send)
        return;
    MidiMessage m;
    m.data[0] = b0;
    m.len = 1;
    m_send(m);
}

void MidiRouter::sendRaw(uint8_t b0, uint8_t b1) {
    if (!m_send)
        return;
    MidiMessage m;
    m.data[0] = b0;
    m.data[1] = b1;
    m.len = 2;
    m_send(m);
}

void MidiRouter::sendRaw(uint8_t b0, uint8_t b1, uint8_t b2) {
    if (!m_send)
        return;
    MidiMessage m;
    m.data[0] = b0;
    m.data[1] = b1;
    m.data[2] = b2;
    m.len = 3;
    m_send(m);
}

void MidiRouter::sendSetup() {
    if (!m_send)
        return;
    if (m_mpe) {
        // MPE Configuration Message (RPN 0x00 0x06 on Master Ch 1) = 14 member channels.
        sendRaw(0xB0, 101, 0);
        sendRaw(0xB0, 100, 6);
        sendRaw(0xB0, 6, uint8_t(kMpeMemberCount));
        sendRaw(0xB0, 38, 0);
        // Set Pitch Bend Sensitivity to ±48 semitones on all member channels.
        for (int ch = kMpeFirstCh; ch <= kMpeLastCh; ++ch) {
            sendRaw(uint8_t(0xB0 | ch), 101, 0);
            sendRaw(uint8_t(0xB0 | ch), 100, 0);
            sendRaw(uint8_t(0xB0 | ch), 6, uint8_t(int(kMpeBendRange)));
            sendRaw(uint8_t(0xB0 | ch), 38, 0);
        }
    } else {
        // Disable MPE Lower Zone (member count = 0).
        sendRaw(0xB0, 101, 0);
        sendRaw(0xB0, 100, 6);
        sendRaw(0xB0, 6, 0);
        sendRaw(0xB0, 38, 0);
    }
}

int MidiRouter::allocateMpeChannel() {
    bool used[16] = {};
    for (const auto &[k, v] : m_active)
        if (v.channel >= kMpeFirstCh && v.channel <= kMpeLastCh)
            used[v.channel] = true;
    for (int ch = kMpeFirstCh; ch <= kMpeLastCh; ++ch)
        if (!used[ch])
            return ch;
    // All 14 channels busy: steal the oldest active voice.
    auto oldest = m_active.end();
    for (auto it = m_active.begin(); it != m_active.end(); ++it) {
        if (it->second.channel < kMpeFirstCh || it->second.channel > kMpeLastCh)
            continue;
        if (oldest == m_active.end() || it->second.seq < oldest->second.seq)
            oldest = it;
    }
    if (oldest != m_active.end()) {
        const int ch = oldest->second.channel;
        sendRaw(uint8_t(0x80 | ch), uint8_t(oldest->second.note), 0);
        m_active.erase(oldest);
        return ch;
    }
    return kMpeFirstCh;
}

void MidiRouter::sendPitchBend(int ch, float semis, float rangeSemis, int &lastBend) {
    const float norm = std::clamp(semis / rangeSemis, -1.0f, 1.0f);
    const int val = std::clamp(int(std::lround(8192.0f + norm * 8191.0f)), 0, 16383);
    if (val == lastBend)
        return;
    lastBend = val;
    sendRaw(uint8_t(0xE0 | (ch & 0x0F)), uint8_t(val & 0x7F), uint8_t((val >> 7) & 0x7F));
}

void MidiRouter::processNote(const Studio::LiveNote &ev) {
    if (!m_send)
        return;
    // Expression-only update (from Command::Move in MPE mode).
    if (ev.midi <= -1.5f) {
        if (!m_mpe)
            return;
        auto it = m_active.find({ev.part, ev.key});
        if (it == m_active.end())
            return;
        ActiveVoice &v = it->second;
        if (ev.slide >= 0.0f) {
            const int cc74 = std::clamp(int(std::lround(ev.slide * 127.0f)), 0, 127);
            if (cc74 != v.lastSlide) {
                v.lastSlide = cc74;
                sendRaw(uint8_t(0xB0 | v.channel), 74, uint8_t(cc74));
            }
        }
        if (ev.pressure >= 0.0f) {
            const int cp = std::clamp(int(std::lround(ev.pressure * 127.0f)), 0, 127);
            if (cp != v.lastPressure) {
                v.lastPressure = cp;
                sendRaw(uint8_t(0xD0 | v.channel), uint8_t(cp));
            }
        }
        return;
    }

    const bool isDrum = ev.part == kDrumsPart;

    // One-shot timed hit (drums or arp step) with lengthSamples > 0.
    if (ev.lengthSamples > 0 && ev.midi >= 0.0f) {
        const int note = std::clamp(int(std::lround(ev.midi)), 0, 127);
        const int vel = std::clamp(int(std::lround(ev.velocity * 127.0f)), 1, 127);
        const int ch = m_mpe ? (isDrum ? kMpeDrumsCh : kMpeFirstCh) : standardChannelForPart(ev.part);
        sendRaw(uint8_t(0x90 | ch), uint8_t(note), uint8_t(vel));
        m_timed.push_back({ev.sample + uint64_t(ev.lengthSamples), ch, note});
        return;
    }

    const VoiceKey vk{ev.part, ev.key};
    auto it = m_active.find(vk);

    // Note Off.
    if (ev.midi < 0.0f) {
        if (it != m_active.end()) {
            sendRaw(uint8_t(0x80 | it->second.channel), uint8_t(it->second.note), 0);
            m_active.erase(it);
        }
        return;
    }

    // Note On or continuous pitch glide on an existing voice.
    const int baseNote = std::clamp(int(std::lround(ev.midi)), 0, 127);
    const int vel = std::clamp(int(std::lround(ev.velocity * 127.0f)), 1, 127);

    if (it != m_active.end()) {
        ActiveVoice &v = it->second;
        const float delta = ev.midi - float(v.note);
        if (m_mpe && !isDrum && std::fabs(delta) <= kMpeBendRange) {
            // Smooth MPE glide without retriggering Note On!
            sendPitchBend(v.channel, delta, kMpeBendRange, v.lastBend);
            return;
        }
        if (v.note == baseNote) {
            if (!isDrum)
                sendPitchBend(v.channel, delta, m_mpe ? kMpeBendRange : kStdBendRange, v.lastBend);
            return;
        }
        // Pitch jumped cleanly to a new note on the same lane: end old note first.
        sendRaw(uint8_t(0x80 | v.channel), uint8_t(v.note), 0);
        m_active.erase(it);
    }

    const int ch = m_mpe ? (isDrum ? kMpeDrumsCh : allocateMpeChannel()) : standardChannelForPart(ev.part);
    ActiveVoice v;
    v.channel = ch;
    v.note = baseNote;
    v.seq = ++m_seq;
    // Pre-set pitch bend before Note On (MPE spec recommends center/initial bend first).
    if (!isDrum) {
        const float frac = ev.midi - float(baseNote);
        const float range = m_mpe ? kMpeBendRange : kStdBendRange;
        v.lastBend = -1; // force initial pitch bend write on MPE channel
        if (m_mpe || std::fabs(frac) > 0.01f)
            sendPitchBend(ch, frac, range, v.lastBend);
        if (m_mpe) {
            v.lastSlide = 64;
            sendRaw(uint8_t(0xB0 | ch), 74, 64);
        }
    }
    sendRaw(uint8_t(0x90 | ch), uint8_t(baseNote), uint8_t(vel));
    m_active[vk] = v;
}

void MidiRouter::tick(uint64_t currentSample, double currentBeat, bool playing) {
    if (!m_send)
        return;
    // Drain expired timed Note Offs.
    for (size_t i = 0; i < m_timed.size();) {
        if (currentSample >= m_timed[i].offSample) {
            sendRaw(uint8_t(0x80 | m_timed[i].channel), uint8_t(m_timed[i].note), 0);
            m_timed[i] = m_timed.back();
            m_timed.pop_back();
        } else {
            ++i;
        }
    }
    // MIDI transport Start/Stop + 24 PPQN Clock.
    if (playing != m_wasPlaying) {
        sendRaw(playing ? 0xFA : 0xFC);
        m_wasPlaying = playing;
        m_lastClockTick = int64_t(std::floor(currentBeat * 24.0));
    }
    const int64_t tickNow = int64_t(std::floor(currentBeat * 24.0));
    if (m_lastClockTick < 0) {
        m_lastClockTick = tickNow;
    } else if (tickNow > m_lastClockTick) {
        const int64_t pulses = std::min<int64_t>(tickNow - m_lastClockTick, 12);
        for (int64_t i = 0; i < pulses; ++i)
            sendRaw(0xF8);
        m_lastClockTick = tickNow;
    }
}

void MidiRouter::allNotesOff() {
    for (const auto &[k, v] : m_active)
        sendRaw(uint8_t(0x80 | v.channel), uint8_t(v.note), 0);
    m_active.clear();
    for (const auto &t : m_timed)
        sendRaw(uint8_t(0x80 | t.channel), uint8_t(t.note), 0);
    m_timed.clear();
    for (int ch = 0; ch < 16; ++ch)
        sendRaw(uint8_t(0xB0 | ch), 123, 0);
}

}
