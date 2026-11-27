#pragma once

// Live MIDI I/O on Linux through the ALSA sequencer (automatically bridged to
// PipeWire, JACK, DAWs and USB MIDI hardware).

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "platform.h"

namespace tf {

class AlsaMidi : public MidiIO {
public:
    AlsaMidi();
    ~AlsaMidi() override;

    std::vector<DeviceInfo> listOutputs() const override;
    std::vector<DeviceInfo> listInputs() const override;
    bool openOutput(const std::string &portId) override;
    void closeOutput() override;
    bool outputOpen() const override { return m_outOpen.load(); }
    bool openInput(const std::string &portId, std::function<void(const MidiMessage &)> onMessage) override;
    void closeInput() override;
    bool inputOpen() const override { return m_inOpen.load(); }
    void send(const MidiMessage &msg) override;
    std::string error() const override;

private:
    bool ensureSeq();
    void inputLoop();

    void *m_seq = nullptr; // snd_seq_t *
    int m_client = -1;
    int m_outPort = -1;
    int m_inPort = -1;
    int m_destClient = -1, m_destPort = -1;
    int m_srcClient = -1, m_srcPort = -1;

    std::atomic<bool> m_outOpen{false};
    std::atomic<bool> m_inOpen{false};
    std::atomic<bool> m_inRun{false};
    std::thread m_inThread;
    mutable std::mutex m_lock;
    std::function<void(const MidiMessage &)> m_onMessage;
    std::string m_error;
};

}
