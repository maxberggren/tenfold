#pragma once

// Live MIDI I/O on macOS through CoreMIDI (virtual source/destination "tenfold"
// plus optional direct hardware output/input endpoint connections).

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "platform.h"

namespace tf {

class CoreMidiIO : public MidiIO {
public:
    CoreMidiIO();
    ~CoreMidiIO() override;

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

    void handlePacketList(const void *pktList);

private:
    bool ensureClient();

    unsigned m_client = 0;
    unsigned m_virtualSrc = 0;
    unsigned m_virtualDst = 0;
    unsigned m_outPort = 0;
    unsigned m_inPort = 0;
    unsigned m_destEndpoint = 0;
    unsigned m_srcEndpoint = 0;

    std::atomic<bool> m_outOpen{false};
    std::atomic<bool> m_inOpen{false};
    mutable std::mutex m_lock;
    std::function<void(const MidiMessage &)> m_onMessage;
    std::string m_error;
};

}
