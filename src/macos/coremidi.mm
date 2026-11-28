#include "coremidi.h"

#include <CoreFoundation/CoreFoundation.h>
#include <CoreMIDI/CoreMIDI.h>

#include <cstdio>
#include <cstring>

namespace tf {

namespace {

std::string endpointName(MIDIEndpointRef ep) {
    CFStringRef name = nullptr;
    if (MIDIObjectGetStringProperty(ep, kMIDIPropertyDisplayName, &name) != noErr || !name)
        MIDIObjectGetStringProperty(ep, kMIDIPropertyName, &name);
    if (!name)
        return "MIDI";
    char buf[256] = {};
    CFStringGetCString(name, buf, sizeof(buf), kCFStringEncodingUTF8);
    CFRelease(name);
    return buf;
}

std::string endpointUid(MIDIEndpointRef ep) {
    SInt32 uid = 0;
    if (MIDIObjectGetIntegerProperty(ep, kMIDIPropertyUniqueID, &uid) == noErr && uid != 0)
        return std::to_string(uid);
    return endpointName(ep);
}

void onMidiRead(const MIDIPacketList *pktList, void *refCon, void *) {
    if (auto *self = static_cast<CoreMidiIO *>(refCon))
        self->handlePacketList(pktList);
}

}

CoreMidiIO::CoreMidiIO() = default;

CoreMidiIO::~CoreMidiIO() {
    closeInput();
    closeOutput();
    if (m_client) {
        MIDIClientDispose(m_client);
        m_client = 0;
    }
}

bool CoreMidiIO::ensureClient() {
    if (m_client)
        return true;
    MIDIClientRef c = 0;
    if (MIDIClientCreate(CFSTR("tenfold"), nullptr, nullptr, &c) != noErr || !c) {
        m_error = "Cannot open CoreMIDI client.";
        return false;
    }
    m_client = c;
    m_error.clear();
    return true;
}

std::vector<DeviceInfo> CoreMidiIO::listOutputs() const {
    std::vector<DeviceInfo> out;
    out.push_back({"", "Virtual port (tenfold)", true});
    const ItemCount n = MIDIGetNumberOfDestinations();
    for (ItemCount i = 0; i < n; ++i) {
        MIDIEndpointRef ep = MIDIGetDestination(i);
        if (!ep || ep == m_virtualDst)
            continue;
        out.push_back({endpointUid(ep), endpointName(ep), false});
    }
    return out;
}

std::vector<DeviceInfo> CoreMidiIO::listInputs() const {
    std::vector<DeviceInfo> out;
    out.push_back({"", "Virtual port (tenfold)", true});
    const ItemCount n = MIDIGetNumberOfSources();
    for (ItemCount i = 0; i < n; ++i) {
        MIDIEndpointRef ep = MIDIGetSource(i);
        if (!ep || ep == m_virtualSrc)
            continue;
        out.push_back({endpointUid(ep), endpointName(ep), false});
    }
    return out;
}

bool CoreMidiIO::openOutput(const std::string &portId) {
    closeOutput();
    std::lock_guard lock(m_lock);
    if (!ensureClient())
        return false;
    MIDIEndpointRef vsrc = 0;
    if (MIDISourceCreate(m_client, CFSTR("tenfold"), &vsrc) == noErr)
        m_virtualSrc = vsrc;
    MIDIPortRef op = 0;
    if (MIDIOutputPortCreate(m_client, CFSTR("tenfold out"), &op) == noErr)
        m_outPort = op;
    m_destEndpoint = 0;
    if (!portId.empty()) {
        const ItemCount n = MIDIGetNumberOfDestinations();
        for (ItemCount i = 0; i < n; ++i) {
            MIDIEndpointRef ep = MIDIGetDestination(i);
            if (ep && endpointUid(ep) == portId) {
                m_destEndpoint = ep;
                break;
            }
        }
    }
    m_outOpen = (m_virtualSrc != 0 || m_outPort != 0);
    return m_outOpen.load();
}

void CoreMidiIO::closeOutput() {
    std::lock_guard lock(m_lock);
    m_outOpen = false;
    m_destEndpoint = 0;
    if (m_outPort) {
        MIDIPortDispose(m_outPort);
        m_outPort = 0;
    }
    if (m_virtualSrc) {
        MIDIEndpointDispose(m_virtualSrc);
        m_virtualSrc = 0;
    }
}

bool CoreMidiIO::openInput(const std::string &portId, std::function<void(const MidiMessage &)> onMessage) {
    closeInput();
    std::lock_guard lock(m_lock);
    if (!ensureClient())
        return false;
    m_onMessage = std::move(onMessage);
    MIDIEndpointRef vdst = 0;
    if (MIDIDestinationCreate(m_client, CFSTR("tenfold"), onMidiRead, this, &vdst) == noErr)
        m_virtualDst = vdst;
    MIDIPortRef ip = 0;
    if (MIDIInputPortCreate(m_client, CFSTR("tenfold in"), onMidiRead, this, &ip) == noErr)
        m_inPort = ip;
    m_srcEndpoint = 0;
    if (m_inPort && !portId.empty()) {
        const ItemCount n = MIDIGetNumberOfSources();
        for (ItemCount i = 0; i < n; ++i) {
            MIDIEndpointRef ep = MIDIGetSource(i);
            if (ep && endpointUid(ep) == portId) {
                if (MIDIPortConnectSource(m_inPort, ep, nullptr) == noErr)
                    m_srcEndpoint = ep;
                break;
            }
        }
    }
    m_inOpen = (m_virtualDst != 0 || m_inPort != 0);
    return m_inOpen.load();
}

void CoreMidiIO::closeInput() {
    std::lock_guard lock(m_lock);
    m_inOpen = false;
    if (m_inPort && m_srcEndpoint)
        MIDIPortDisconnectSource(m_inPort, m_srcEndpoint);
    m_srcEndpoint = 0;
    if (m_inPort) {
        MIDIPortDispose(m_inPort);
        m_inPort = 0;
    }
    if (m_virtualDst) {
        MIDIEndpointDispose(m_virtualDst);
        m_virtualDst = 0;
    }
    m_onMessage = nullptr;
}

void CoreMidiIO::send(const MidiMessage &msg) {
    if (!m_outOpen.load() || msg.len == 0)
        return;
    std::lock_guard lock(m_lock);
    uint8_t buf[64];
    auto *list = reinterpret_cast<MIDIPacketList *>(buf);
    MIDIPacket *pkt = MIDIPacketListInit(list);
    MIDIPacketListAdd(list, sizeof(buf), pkt, 0, msg.len, msg.data);
    if (m_virtualSrc)
        MIDIReceived(m_virtualSrc, list);
    if (m_outPort && m_destEndpoint)
        MIDISend(m_outPort, m_destEndpoint, list);
}

std::string CoreMidiIO::error() const {
    std::lock_guard lock(m_lock);
    return m_error;
}

void CoreMidiIO::handlePacketList(const void *raw) {
    const auto *pktList = static_cast<const MIDIPacketList *>(raw);
    if (!pktList)
        return;
    std::function<void(const MidiMessage &)> cb;
    {
        std::lock_guard lock(m_lock);
        cb = m_onMessage;
    }
    if (!cb)
        return;
    const MIDIPacket *pkt = &pktList->packet[0];
    for (UInt32 i = 0; i < pktList->numPackets; ++i) {
        const double t = monotonicSeconds();
        const Byte *d = pkt->data;
        const UInt16 len = pkt->length;
        UInt16 pos = 0;
        while (pos < len) {
            const uint8_t st = d[pos];
            if (st < 0x80) {
                ++pos;
                continue;
            }
            uint8_t mlen = 1;
            if (st >= 0xF8) {
                mlen = 1;
            } else if ((st & 0xF0) == 0xC0 || (st & 0xF0) == 0xD0) {
                mlen = 2;
            } else if ((st & 0xF0) >= 0x80 && (st & 0xF0) <= 0xE0) {
                mlen = 3;
            } else {
                break; // SysEx or unsupported common
            }
            if (pos + mlen > len)
                break;
            MidiMessage msg;
            msg.t = t;
            msg.len = mlen;
            for (uint8_t k = 0; k < mlen; ++k)
                msg.data[k] = d[pos + k];
            cb(msg);
            pos += mlen;
        }
        pkt = MIDIPacketNext(pkt);
    }
}

}
