#include "alsamidi.h"

#include <alsa/asoundlib.h>
#include <poll.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace tf {

namespace {

bool parsePortId(const std::string &id, int &client, int &port) {
    const size_t colon = id.find(':');
    if (colon == std::string::npos || colon == 0 || colon + 1 >= id.size())
        return false;
    client = std::atoi(id.c_str());
    port = std::atoi(id.c_str() + colon + 1);
    return client >= 0 && port >= 0;
}

std::vector<DeviceInfo> enumeratePorts(int selfClient, unsigned int needCap) {
    std::vector<DeviceInfo> out;
    out.push_back({"", "Virtual port (tenfold)", true});
    snd_seq_t *seq = nullptr;
    if (snd_seq_open(&seq, "default", SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK) < 0 || !seq)
        return out;
    snd_seq_client_info_t *cinfo = nullptr;
    snd_seq_port_info_t *pinfo = nullptr;
    snd_seq_client_info_alloca(&cinfo);
    snd_seq_port_info_alloca(&pinfo);
    snd_seq_client_info_set_client(cinfo, -1);
    while (snd_seq_query_next_client(seq, cinfo) >= 0) {
        const int cid = snd_seq_client_info_get_client(cinfo);
        if (cid == SND_SEQ_CLIENT_SYSTEM || cid == selfClient)
            continue;
        const char *cname = snd_seq_client_info_get_name(cinfo);
        snd_seq_port_info_set_client(pinfo, cid);
        snd_seq_port_info_set_port(pinfo, -1);
        while (snd_seq_query_next_port(seq, pinfo) >= 0) {
            const unsigned int caps = snd_seq_port_info_get_capability(pinfo);
            if ((caps & needCap) != needCap)
                continue;
            if (caps & SND_SEQ_PORT_CAP_NO_EXPORT)
                continue;
            const int pid = snd_seq_port_info_get_port(pinfo);
            const char *pname = snd_seq_port_info_get_name(pinfo);
            const std::string id = std::to_string(cid) + ":" + std::to_string(pid);
            std::string label = cname ? cname : "MIDI";
            if (pname && std::strcmp(pname, label.c_str()) != 0) {
                label += " — ";
                label += pname;
            }
            out.push_back({id, label, false});
        }
    }
    snd_seq_close(seq);
    return out;
}

}

AlsaMidi::AlsaMidi() = default;

AlsaMidi::~AlsaMidi() {
    closeInput();
    closeOutput();
    if (m_seq) {
        snd_seq_close(static_cast<snd_seq_t *>(m_seq));
        m_seq = nullptr;
    }
}

bool AlsaMidi::ensureSeq() {
    if (m_seq)
        return true;
    snd_seq_t *seq = nullptr;
    if (snd_seq_open(&seq, "default", SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK) < 0 || !seq) {
        m_error = "Cannot open ALSA MIDI sequencer.";
        return false;
    }
    snd_seq_set_client_name(seq, "tenfold");
    m_seq = seq;
    m_client = snd_seq_client_id(seq);
    m_error.clear();
    return true;
}

std::vector<DeviceInfo> AlsaMidi::listOutputs() const {
    return enumeratePorts(m_client, SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE);
}

std::vector<DeviceInfo> AlsaMidi::listInputs() const {
    return enumeratePorts(m_client, SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ);
}

bool AlsaMidi::openOutput(const std::string &portId) {
    closeOutput();
    std::lock_guard lock(m_lock);
    if (!ensureSeq())
        return false;
    auto *seq = static_cast<snd_seq_t *>(m_seq);
    m_outPort = snd_seq_create_simple_port(seq, "tenfold out",
                                           SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ,
                                           SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
    if (m_outPort < 0) {
        m_error = "Cannot create MIDI output port.";
        return false;
    }
    m_destClient = m_destPort = -1;
    if (!portId.empty()) {
        int c = -1, p = -1;
        if (parsePortId(portId, c, p)) {
            if (snd_seq_connect_to(seq, m_outPort, c, p) == 0) {
                m_destClient = c;
                m_destPort = p;
            }
        }
    }
    m_outOpen = true;
    return true;
}

void AlsaMidi::closeOutput() {
    std::lock_guard lock(m_lock);
    m_outOpen = false;
    if (m_seq && m_outPort >= 0) {
        auto *seq = static_cast<snd_seq_t *>(m_seq);
        if (m_destClient >= 0)
            snd_seq_disconnect_to(seq, m_outPort, m_destClient, m_destPort);
        snd_seq_delete_simple_port(seq, m_outPort);
        m_outPort = -1;
        m_destClient = m_destPort = -1;
    }
}

bool AlsaMidi::openInput(const std::string &portId, std::function<void(const MidiMessage &)> onMessage) {
    closeInput();
    {
        std::lock_guard lock(m_lock);
        if (!ensureSeq())
            return false;
        auto *seq = static_cast<snd_seq_t *>(m_seq);
        m_inPort = snd_seq_create_simple_port(seq, "tenfold in",
                                              SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE,
                                              SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
        if (m_inPort < 0) {
            m_error = "Cannot create MIDI input port.";
            return false;
        }
        m_srcClient = m_srcPort = -1;
        if (!portId.empty()) {
            int c = -1, p = -1;
            if (parsePortId(portId, c, p)) {
                if (snd_seq_connect_from(seq, m_inPort, c, p) == 0) {
                    m_srcClient = c;
                    m_srcPort = p;
                }
            }
        }
        m_onMessage = std::move(onMessage);
    }
    m_inRun = true;
    m_inOpen = true;
    m_inThread = std::thread([this] { inputLoop(); });
    return true;
}

void AlsaMidi::closeInput() {
    m_inRun = false;
    if (m_inThread.joinable())
        m_inThread.join();
    std::lock_guard lock(m_lock);
    m_inOpen = false;
    m_onMessage = nullptr;
    if (m_seq && m_inPort >= 0) {
        auto *seq = static_cast<snd_seq_t *>(m_seq);
        if (m_srcClient >= 0)
            snd_seq_disconnect_from(seq, m_inPort, m_srcClient, m_srcPort);
        snd_seq_delete_simple_port(seq, m_inPort);
        m_inPort = -1;
        m_srcClient = m_srcPort = -1;
    }
}

void AlsaMidi::send(const MidiMessage &msg) {
    if (!m_outOpen.load() || msg.len == 0)
        return;
    std::lock_guard lock(m_lock);
    if (!m_seq || m_outPort < 0)
        return;
    auto *seq = static_cast<snd_seq_t *>(m_seq);
    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    snd_seq_ev_set_source(&ev, m_outPort);
    snd_seq_ev_set_subs(&ev);
    snd_seq_ev_set_direct(&ev);

    const uint8_t status = msg.data[0];
    const uint8_t hi = status & 0xF0;
    const uint8_t ch = status & 0x0F;
    if (status == 0xF8) {
        ev.type = SND_SEQ_EVENT_CLOCK;
    } else if (status == 0xFA) {
        ev.type = SND_SEQ_EVENT_START;
    } else if (status == 0xFC) {
        ev.type = SND_SEQ_EVENT_STOP;
    } else if (hi == 0x90 && msg.len >= 3) {
        snd_seq_ev_set_noteon(&ev, ch, msg.data[1], msg.data[2]);
    } else if (hi == 0x80 && msg.len >= 3) {
        snd_seq_ev_set_noteoff(&ev, ch, msg.data[1], msg.data[2]);
    } else if (hi == 0xB0 && msg.len >= 3) {
        snd_seq_ev_set_controller(&ev, ch, msg.data[1], msg.data[2]);
    } else if (hi == 0xD0 && msg.len >= 2) {
        snd_seq_ev_set_chanpress(&ev, ch, msg.data[1]);
    } else if (hi == 0xE0 && msg.len >= 3) {
        const int bend = (int(msg.data[1]) | (int(msg.data[2]) << 7)) - 8192;
        snd_seq_ev_set_pitchbend(&ev, ch, bend);
    } else {
        return;
    }
    snd_seq_event_output_direct(seq, &ev);
}

std::string AlsaMidi::error() const {
    std::lock_guard lock(m_lock);
    return m_error;
}

void AlsaMidi::inputLoop() {
    auto *seq = static_cast<snd_seq_t *>(m_seq);
    if (!seq)
        return;
    const int npfd = snd_seq_poll_descriptors_count(seq, POLLIN);
    if (npfd <= 0)
        return;
    std::vector<pollfd> pfds(static_cast<size_t>(npfd));
    snd_seq_poll_descriptors(seq, pfds.data(), unsigned(npfd), POLLIN);

    while (m_inRun.load()) {
        if (poll(pfds.data(), nfds_t(npfd), 40) <= 0)
            continue;
        snd_seq_event_t *ev = nullptr;
        while (snd_seq_event_input(seq, &ev) >= 0 && ev) {
            MidiMessage msg;
            msg.t = monotonicSeconds();
            switch (ev->type) {
            case SND_SEQ_EVENT_NOTEON:
                msg.data[0] = uint8_t(0x90 | (ev->data.note.channel & 0x0F));
                msg.data[1] = ev->data.note.note & 0x7F;
                msg.data[2] = ev->data.note.velocity & 0x7F;
                msg.len = 3;
                break;
            case SND_SEQ_EVENT_NOTEOFF:
                msg.data[0] = uint8_t(0x80 | (ev->data.note.channel & 0x0F));
                msg.data[1] = ev->data.note.note & 0x7F;
                msg.data[2] = ev->data.note.velocity & 0x7F;
                msg.len = 3;
                break;
            case SND_SEQ_EVENT_CONTROLLER:
                msg.data[0] = uint8_t(0xB0 | (ev->data.control.channel & 0x0F));
                msg.data[1] = uint8_t(ev->data.control.param & 0x7F);
                msg.data[2] = uint8_t(ev->data.control.value & 0x7F);
                msg.len = 3;
                break;
            case SND_SEQ_EVENT_CHANPRESS:
                msg.data[0] = uint8_t(0xD0 | (ev->data.control.channel & 0x0F));
                msg.data[1] = uint8_t(ev->data.control.value & 0x7F);
                msg.len = 2;
                break;
            case SND_SEQ_EVENT_PITCHBEND: {
                const int val = ev->data.control.value + 8192;
                msg.data[0] = uint8_t(0xE0 | (ev->data.control.channel & 0x0F));
                msg.data[1] = uint8_t(val & 0x7F);
                msg.data[2] = uint8_t((val >> 7) & 0x7F);
                msg.len = 3;
                break;
            }
            case SND_SEQ_EVENT_START:
                msg.data[0] = 0xFA;
                msg.len = 1;
                break;
            case SND_SEQ_EVENT_STOP:
                msg.data[0] = 0xFC;
                msg.len = 1;
                break;
            default:
                break;
            }
            snd_seq_free_event(ev);
            if (msg.len > 0) {
                std::function<void(const MidiMessage &)> cb;
                {
                    std::lock_guard lock(m_lock);
                    cb = m_onMessage;
                }
                if (cb)
                    cb(msg);
            }
        }
    }
}

}
