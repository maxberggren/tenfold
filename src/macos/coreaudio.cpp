#include "coreaudio.h"

#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include "dsp.h"
#include "microphone.h"
#include "studio.h"

namespace tf {

namespace {

constexpr UInt32 kBufferFrames = 128;
constexpr UInt32 kMaxFrames = 8192;

AudioObjectID defaultDevice(bool input) {
    AudioObjectPropertyAddress where{input ? kAudioHardwarePropertyDefaultInputDevice
                                           : kAudioHardwarePropertyDefaultOutputDevice,
                                     kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    AudioObjectID device = kAudioObjectUnknown;
    UInt32 size = sizeof(device);
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &where, 0, nullptr, &size, &device) != noErr)
        return kAudioObjectUnknown;
    return device;
}

UInt32 deviceNumber(AudioObjectID device, AudioObjectPropertySelector what, bool input) {
    AudioObjectPropertyAddress where{what, input ? kAudioDevicePropertyScopeInput : kAudioDevicePropertyScopeOutput,
                                     kAudioObjectPropertyElementMain};
    UInt32 value = 0, size = sizeof(value);
    if (AudioObjectGetPropertyData(device, &where, 0, nullptr, &size, &value) != noErr)
        return 0;
    return value;
}

double deviceRate(AudioObjectID device) {
    AudioObjectPropertyAddress where{kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal,
                                     kAudioObjectPropertyElementMain};
    Float64 rate = 0;
    UInt32 size = sizeof(rate);
    if (AudioObjectGetPropertyData(device, &where, 0, nullptr, &size, &rate) != noErr)
        return 0;
    return rate;
}

std::string deviceName(AudioObjectID device) {
    AudioObjectPropertyAddress where{kAudioObjectPropertyName, kAudioObjectPropertyScopeGlobal,
                                     kAudioObjectPropertyElementMain};
    CFStringRef name = nullptr;
    UInt32 size = sizeof(name);
    if (AudioObjectGetPropertyData(device, &where, 0, nullptr, &size, &name) != noErr || !name)
        return "?";
    char buffer[256] = {};
    CFStringGetCString(name, buffer, sizeof(buffer), kCFStringEncodingUTF8);
    CFRelease(name);
    return buffer;
}

// What the device adds to the buffer itself, each way: its own latency,
// its safety offset and its buffer, in milliseconds.
float deviceMs(AudioObjectID device, bool input) {
    const double rate = deviceRate(device);
    if (rate <= 0)
        return 0;
    const UInt32 frames = deviceNumber(device, kAudioDevicePropertyLatency, input) +
                          deviceNumber(device, kAudioDevicePropertySafetyOffset, input) +
                          deviceNumber(device, kAudioDevicePropertyBufferFrameSize, input);
    return float(1000.0 * frames / rate);
}

constexpr UInt32 fourcc(const char (&c)[5]) {
    return UInt32(uint8_t(c[0])) << 24 | UInt32(uint8_t(c[1])) << 16 | UInt32(uint8_t(c[2])) << 8 | UInt32(uint8_t(c[3]));
}

bool contains(const std::string &name, const char *word) {
    std::string a = name, b = word;
    for (auto *s : {&a, &b})
        for (char &c : *s)
            c = char(std::tolower(static_cast<unsigned char>(c)));
    return a.find(b) != std::string::npos;
}

// What the default output is, speakers or headphones, as well as CoreAudio
// says (StudioView::Output). The built-in output names its data source:
// the internal speakers ('ispk') or the headphone jack ('hdpn'); on Apple
// silicon the jack is a device of its own ("External Headphones"), so the
// name decides where the data source says nothing. Bluetooth goes by its
// name (AirPods, "Headphones", a "Speaker"); anything else (USB, HDMI,
// AirPlay, a virtual device) is Unknown.
int outputKind(AudioObjectID device) {
    if (device == kAudioObjectUnknown)
        return StudioView::OutputUnknown;
    AudioObjectPropertyAddress where{kAudioDevicePropertyTransportType, kAudioObjectPropertyScopeGlobal,
                                     kAudioObjectPropertyElementMain};
    UInt32 transport = 0, size = sizeof(transport);
    AudioObjectGetPropertyData(device, &where, 0, nullptr, &size, &transport);
    const std::string name = deviceName(device);
    auto byName = [&]() {
        if (contains(name, "headphone") || contains(name, "airpods") || contains(name, "headset") ||
            contains(name, "earbud") || contains(name, "buds"))
            return int(StudioView::OutputHeadphones);
        if (contains(name, "speaker"))
            return int(StudioView::OutputSpeakers);
        return int(StudioView::OutputUnknown);
    };
    if (transport == kAudioDeviceTransportTypeBuiltIn) {
        AudioObjectPropertyAddress src{kAudioDevicePropertyDataSource, kAudioDevicePropertyScopeOutput,
                                       kAudioObjectPropertyElementMain};
        UInt32 source = 0;
        size = sizeof(source);
        if (AudioObjectGetPropertyData(device, &src, 0, nullptr, &size, &source) == noErr) {
            if (source == fourcc("ispk"))
                return StudioView::OutputSpeakers;
            if (source == fourcc("hdpn"))
                return StudioView::OutputHeadphones;
            return StudioView::OutputUnknown; // a line out, a digital out
        }
        // No data source (Apple silicon): "MacBook Pro Speakers" or
        // "External Headphones".
        return byName();
    }
    if (transport == kAudioDeviceTransportTypeBluetooth || transport == kAudioDeviceTransportTypeBluetoothLE)
        return byName();
    return StudioView::OutputUnknown;
}

std::string deviceUid(AudioObjectID device) {
    AudioObjectPropertyAddress where{kAudioDevicePropertyDeviceUID, kAudioObjectPropertyScopeGlobal,
                                     kAudioObjectPropertyElementMain};
    CFStringRef uid = nullptr;
    UInt32 size = sizeof(uid);
    if (AudioObjectGetPropertyData(device, &where, 0, nullptr, &size, &uid) != noErr || !uid)
        return {};
    char buffer[256] = {};
    CFStringGetCString(uid, buffer, sizeof(buffer), kCFStringEncodingUTF8);
    CFRelease(uid);
    return buffer;
}

bool deviceHasScope(AudioObjectID device, bool input) {
    AudioObjectPropertyAddress where{kAudioDevicePropertyStreamConfiguration,
                                     input ? kAudioDevicePropertyScopeInput : kAudioDevicePropertyScopeOutput,
                                     kAudioObjectPropertyElementMain};
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(device, &where, 0, nullptr, &size) != noErr || size == 0)
        return false;
    std::vector<uint8_t> raw(size);
    auto *list = reinterpret_cast<AudioBufferList *>(raw.data());
    if (AudioObjectGetPropertyData(device, &where, 0, nullptr, &size, list) != noErr)
        return false;
    UInt32 channels = 0;
    for (UInt32 i = 0; i < list->mNumberBuffers; ++i)
        channels += list->mBuffers[i].mNumberChannels;
    return channels > 0;
}

std::vector<AudioObjectID> allDevices() {
    AudioObjectPropertyAddress where{kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal,
                                     kAudioObjectPropertyElementMain};
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &where, 0, nullptr, &size) != noErr || size == 0)
        return {};
    std::vector<AudioObjectID> devs(size / sizeof(AudioObjectID));
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &where, 0, nullptr, &size, devs.data()) != noErr)
        return {};
    return devs;
}

AudioObjectID findDeviceByUid(const std::string &uid, bool input) {
    if (uid.empty())
        return defaultDevice(input);
    for (AudioObjectID dev : allDevices()) {
        if (deviceHasScope(dev, input) && deviceUid(dev) == uid)
            return dev;
    }
    return defaultDevice(input);
}

const AudioObjectPropertyAddress kDefaultOutput{kAudioHardwarePropertyDefaultOutputDevice,
                                                kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
const AudioObjectPropertyAddress kDefaultInput{kAudioHardwarePropertyDefaultInputDevice,
                                               kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
const AudioObjectPropertyAddress kDevicesList{kAudioHardwarePropertyDevices,
                                              kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
const AudioObjectPropertyAddress kDataSource{kAudioDevicePropertyDataSource, kAudioDevicePropertyScopeOutput,
                                             kAudioObjectPropertyElementMain};

OSStatus onOutputChanged(AudioObjectID, UInt32, const AudioObjectPropertyAddress *, void *self) {
    static_cast<CoreAudioOut *>(self)->watchOutput();
    return noErr;
}

OSStatus onInputOrDevicesChanged(AudioObjectID, UInt32, const AudioObjectPropertyAddress *, void *self) {
    auto *ca = static_cast<CoreAudioOut *>(self);
    ca->watchOutput();
    // Restart input off the CoreAudio notification thread to avoid deadlocks.
    std::thread([ca] { ca->handleInputChange(); }).detach();
    return noErr;
}

OSStatus onRender(void *self, AudioUnitRenderActionFlags *, const AudioTimeStamp *, UInt32, UInt32 frames,
                  AudioBufferList *io) {
    if (io && io->mNumberBuffers > 0 && io->mBuffers[0].mData)
        static_cast<CoreAudioOut *>(self)->render(static_cast<float *>(io->mBuffers[0].mData), int(frames));
    return noErr;
}

OSStatus onCapture(void *self, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *timestamp, UInt32,
                   UInt32 frames, AudioBufferList *) {
    static_cast<CoreAudioOut *>(self)->capture(flags, timestamp, frames);
    return noErr;
}

AudioStreamBasicDescription floatFormat(double rate, UInt32 channels) {
    AudioStreamBasicDescription f{};
    f.mSampleRate = rate;
    f.mFormatID = kAudioFormatLinearPCM;
    f.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    f.mChannelsPerFrame = channels;
    f.mBitsPerChannel = 32;
    f.mFramesPerPacket = 1;
    f.mBytesPerFrame = 4 * channels;
    f.mBytesPerPacket = 4 * channels;
    return f;
}

}

CoreAudioOut::CoreAudioOut(Studio *studio) : m_studio(studio), m_rate(studio->sampleRate()) {}

CoreAudioOut::~CoreAudioOut() { stop(); }

std::string CoreAudioOut::inputError() const {
    std::lock_guard lock(m_errorLock);
    return m_inputError;
}

bool CoreAudioOut::start() {
    if (m_output)
        return true;
    std::string outUid;
    {
        std::lock_guard lock(m_cfgLock);
        outUid = m_outputId;
    }
    const bool specificOut = !outUid.empty();
    AudioComponentDescription what{kAudioUnitType_Output,
                                   specificOut ? kAudioUnitSubType_HALOutput : kAudioUnitSubType_DefaultOutput,
                                   kAudioUnitManufacturer_Apple, 0, 0};
    AudioComponent component = AudioComponentFindNext(nullptr, &what);
    AudioUnit unit = nullptr;
    if (!component || AudioComponentInstanceNew(component, &unit) != noErr) {
        m_error = "Cannot open the sound output.";
        return false;
    }
    AudioObjectID outDev = findDeviceByUid(outUid, false);
    if (specificOut && outDev != kAudioObjectUnknown) {
        if (AudioUnitSetProperty(unit, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0, &outDev,
                                 sizeof(outDev)) != noErr) {
            AudioComponentInstanceDispose(unit);
            m_error = "Cannot select the chosen sound output.";
            return false;
        }
    }
    // The studio's own rate in, interleaved stereo: the unit converts to
    // whatever the device runs at.
    AudioStreamBasicDescription format = floatFormat(m_rate, 2);
    AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &format, sizeof(format));
    AURenderCallbackStruct callback{onRender, this};
    AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &callback,
                         sizeof(callback));
    UInt32 maxFrames = kMaxFrames;
    AudioUnitSetProperty(unit, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &maxFrames,
                         sizeof(maxFrames));
    // Requested buffer frames (64..512), so the player can trade latency for stability.
    UInt32 frames = UInt32(std::clamp(m_targetQuantum.load(), 32, 2048));
    AudioUnitSetProperty(unit, kAudioDevicePropertyBufferFrameSize, kAudioUnitScope_Global, 0, &frames,
                         sizeof(frames));
    if (AudioUnitInitialize(unit) != noErr) {
        AudioComponentInstanceDispose(unit);
        m_error = "Cannot start the sound output.";
        return false;
    }
    m_output = unit;
    if (outDev != kAudioObjectUnknown)
        m_outMs = deviceMs(outDev, false);

    // Watch output, input, and hot-plugged device changes.
    m_stopping = false;
    AudioObjectAddPropertyListener(kAudioObjectSystemObject, &kDefaultOutput, onOutputChanged, this);
    AudioObjectAddPropertyListener(kAudioObjectSystemObject, &kDefaultInput, onInputOrDevicesChanged, this);
    AudioObjectAddPropertyListener(kAudioObjectSystemObject, &kDevicesList, onInputOrDevicesChanged, this);
    watchOutput();

    if (!std::getenv("TENFOLD_NO_MIC")) {
        std::lock_guard lock(m_inputOpLock);
        if (!startInput()) {
            m_inputFailed = true;
            m_studio->setInput(StudioView::InputFailed);
        }
    }
    if (AudioOutputUnitStart(unit) != noErr) {
        m_error = "Cannot start the sound output.";
        stop();
        return false;
    }
    m_running = true;
    return true;
}

void CoreAudioOut::stopInput() {
    if (m_input) {
        auto unit = static_cast<AudioUnit>(m_input);
        m_input = nullptr;
        AudioOutputUnitStop(unit);
        AudioUnitUninitialize(unit);
        AudioComponentInstanceDispose(unit);
    }
}

void CoreAudioOut::handleInputChange() {
    if (m_stopping.load() || !m_running.load() || std::getenv("TENFOLD_NO_MIC"))
        return;
    std::lock_guard lock(m_inputOpLock);
    if (m_stopping.load() || !m_running.load())
        return;
    stopInput();
    m_inputFailed = false;
    m_captured = 0;
    m_seen = 0;
    m_quiet = 0;
    if (!startInput()) {
        m_inputFailed = true;
        m_studio->setInput(StudioView::InputFailed);
    }
}

bool CoreAudioOut::startInput() {
    auto fail = [this](const char *why) {
        std::lock_guard lock(m_errorLock);
        m_inputError = why;
        return false;
    };
    if (microphoneDenied())
        return fail("tenfold may not use the microphone: allow it in System Settings > Privacy & Security > Microphone");
    askForMicrophone([this](bool granted) {
        if (granted)
            handleInputChange();
    });
    std::string inUid;
    {
        std::lock_guard lock(m_cfgLock);
        inUid = m_inputId;
    }
    const AudioObjectID device = findDeviceByUid(inUid, true);
    if (device == kAudioObjectUnknown)
        return fail("there is no microphone");
    AudioComponentDescription what{kAudioUnitType_Output, kAudioUnitSubType_HALOutput, kAudioUnitManufacturer_Apple,
                                   0, 0};
    AudioComponent component = AudioComponentFindNext(nullptr, &what);
    AudioUnit unit = nullptr;
    if (!component || AudioComponentInstanceNew(component, &unit) != noErr)
        return fail("the microphone won't open");
    UInt32 on = 1, off = 0;
    AudioUnitSetProperty(unit, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Input, 1, &on, sizeof(on));
    AudioUnitSetProperty(unit, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Output, 0, &off, sizeof(off));
    AudioObjectID current = device;
    if (AudioUnitSetProperty(unit, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0, &current,
                             sizeof(current)) != noErr) {
        AudioComponentInstanceDispose(unit);
        return fail("the microphone won't open");
    }
    // The input unit doesn't change the rate, only the format: mono floats
    // at the device's own rate, converted to the studio's here.
    m_inRate = deviceRate(device);
    if (m_inRate <= 0)
        m_inRate = m_rate;
    AudioStreamBasicDescription format = floatFormat(m_inRate, 1);
    AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 1, &format, sizeof(format));
    AURenderCallbackStruct callback{onCapture, this};
    AudioUnitSetProperty(unit, kAudioOutputUnitProperty_SetInputCallback, kAudioUnitScope_Global, 0, &callback,
                         sizeof(callback));
    UInt32 frames = UInt32(std::clamp(m_targetQuantum.load(), 32, 2048));
    AudioUnitSetProperty(unit, kAudioDevicePropertyBufferFrameSize, kAudioUnitScope_Global, 0, &frames,
                         sizeof(frames));
    m_in.assign(kMaxFrames, 0.0f);
    m_out.assign(size_t(kMaxFrames * (double(m_rate) / m_inRate) + 4), 0.0f);
    if (AudioUnitInitialize(unit) != noErr) {
        AudioComponentInstanceDispose(unit);
        return fail("the microphone won't start");
    }
    m_inMs = deviceMs(device, true);
    m_studio->setInput(StudioView::InputConnecting, m_inMs, m_outMs);
    if (AudioOutputUnitStart(unit) != noErr) {
        AudioUnitUninitialize(unit);
        AudioComponentInstanceDispose(unit);
        return fail("the microphone won't start");
    }
    m_input = unit;
    return true;
}

void CoreAudioOut::watchOutput() {
    // (A change told while stop() takes the listeners off adds none back.)
    if (m_stopping.load())
        return;
    const AudioObjectID device = defaultDevice(false);
    AudioObjectID old;
    {
        std::lock_guard lock(m_watchLock);
        if (m_stopping.load())
            return;
        old = m_watched;
        m_watched = device;
    }
    // (Outside the lock, as in stop().)
    if (old != device) {
        if (old != kAudioObjectUnknown)
            AudioObjectRemovePropertyListener(old, &kDataSource, onOutputChanged, this);
        if (device != kAudioObjectUnknown)
            AudioObjectAddPropertyListener(device, &kDataSource, onOutputChanged, this);
    }
    m_studio->setOutput(outputKind(device));
}

void CoreAudioOut::stop() {
    if (m_output) {
        m_stopping = true;
        // (Not under the lock: removing a listener waits for its callback,
        // which may be waiting for the lock.)
        AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &kDefaultOutput, onOutputChanged, this);
        AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &kDefaultInput, onInputOrDevicesChanged, this);
        AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &kDevicesList, onInputOrDevicesChanged, this);
        AudioObjectID watched;
        {
            std::lock_guard lock(m_watchLock);
            watched = m_watched;
            m_watched = kAudioObjectUnknown;
        }
        if (watched != kAudioObjectUnknown)
            AudioObjectRemovePropertyListener(watched, &kDataSource, onOutputChanged, this);
    }
    {
        std::lock_guard lock(m_inputOpLock);
        stopInput();
    }
    if (m_output) {
        auto unit = static_cast<AudioUnit>(m_output);
        AudioOutputUnitStop(unit);
        AudioUnitUninitialize(unit);
        AudioComponentInstanceDispose(unit);
        m_output = nullptr;
    }
    m_running = false;
}

std::vector<DeviceInfo> CoreAudioOut::listOutputs() const {
    std::vector<DeviceInfo> out;
    out.push_back({"", "System default", true});
    const AudioObjectID def = defaultDevice(false);
    for (AudioObjectID dev : allDevices()) {
        if (!deviceHasScope(dev, false))
            continue;
        const std::string uid = deviceUid(dev);
        if (!uid.empty())
            out.push_back({uid, deviceName(dev), dev == def});
    }
    return out;
}

std::vector<DeviceInfo> CoreAudioOut::listInputs() const {
    std::vector<DeviceInfo> out;
    out.push_back({"", "System default", true});
    const AudioObjectID def = defaultDevice(true);
    for (AudioObjectID dev : allDevices()) {
        if (!deviceHasScope(dev, true))
            continue;
        const std::string uid = deviceUid(dev);
        if (!uid.empty())
            out.push_back({uid, deviceName(dev), dev == def});
    }
    return out;
}

bool CoreAudioOut::configure(const std::string &outputId, const std::string &inputId, int bufferFrames) {
    const int q = std::clamp(bufferFrames, 32, 2048);
    bool changed = false;
    {
        std::lock_guard lock(m_cfgLock);
        changed = (m_outputId != outputId || m_inputId != inputId || m_targetQuantum.load() != q);
        m_outputId = outputId;
        m_inputId = inputId;
        m_targetQuantum = q;
    }
    if (!changed)
        return true;
    if (m_running.load()) {
        stop();
        return start();
    }
    return true;
}

std::string CoreAudioOut::outputDevice() const {
    std::lock_guard lock(m_cfgLock);
    return m_outputId;
}

std::string CoreAudioOut::inputDevice() const {
    std::lock_guard lock(m_cfgLock);
    return m_inputId;
}

void CoreAudioOut::render(float *interleaved, int frames) {
    if (!m_flushed) {
        flushDenormals();
        m_flushed = true;
    }
    if (!m_clockSet) {
        // The engine's clock starts now, on the clock the trackpad's
        // frames are stamped with.
        m_studio->setTimeOrigin(monotonicSeconds());
        m_clockSet = true;
    }
    // The microphone is live while it keeps delivering: a second without a
    // sample and the page says so.
    if (m_input) {
        const uint64_t got = m_captured.load(std::memory_order_acquire);
        if (got != m_seen) {
            m_seen = got;
            m_quiet = 0;
        } else {
            m_quiet += uint64_t(frames);
        }
        const int state = m_inputFailed.load(std::memory_order_relaxed) ? StudioView::InputFailed
                          : m_quiet < uint64_t(m_rate) && got > 0      ? StudioView::InputLive
                                                                        : StudioView::InputConnecting;
        m_studio->setInput(state, m_inMs, m_outMs);
    }
    m_studio->render(interleaved, frames);
    m_quantum.store(frames, std::memory_order_relaxed);
}

void CoreAudioOut::capture(void *flags, const void *timestamp, unsigned frames) {
    if (!m_input || frames == 0 || frames > m_in.size())
        return;
    AudioBufferList list{};
    list.mNumberBuffers = 1;
    list.mBuffers[0].mNumberChannels = 1;
    list.mBuffers[0].mDataByteSize = frames * sizeof(float);
    list.mBuffers[0].mData = m_in.data();
    if (AudioUnitRender(static_cast<AudioUnit>(m_input), static_cast<AudioUnitRenderActionFlags *>(flags),
                        static_cast<const AudioTimeStamp *>(timestamp), 1, frames, &list) != noErr)
        return;
    const int n = int(frames);
    if (std::fabs(m_inRate - double(m_rate)) < 0.5) {
        m_studio->pushInput(m_in.data(), n);
    } else {
        // Linear interpolation between the device's samples, carrying the
        // position and the last sample from one buffer to the next.
        const double step = m_inRate / double(m_rate);
        double pos = m_phase;
        int made = 0;
        while (pos <= double(n - 1) && made < int(m_out.size())) {
            const int i = int(std::floor(pos));
            const float frac = float(pos - i);
            const float a = i < 0 ? m_last : m_in[size_t(i)];
            const float b = i + 1 < n ? m_in[size_t(i + 1)] : a;
            m_out[size_t(made++)] = a + (b - a) * frac;
            pos += step;
        }
        m_phase = pos - double(n);
        m_last = m_in[size_t(n - 1)];
        if (made > 0)
            m_studio->pushInput(m_out.data(), made);
    }
    m_captured.fetch_add(frames, std::memory_order_release);
}

int reportCoreAudioLatency(bool json) {
    const AudioObjectID out = defaultDevice(false), in = defaultDevice(true);
    const float outMs = out != kAudioObjectUnknown ? deviceMs(out, false) : 0;
    const float inMs = in != kAudioObjectUnknown ? deviceMs(in, true) : 0;
    const double outRate = out != kAudioObjectUnknown ? deviceRate(out) : 0;
    if (json) {
        std::printf("{\n  \"output\": \"%s\",\n  \"output_ms\": %.2f,\n  \"input\": \"%s\",\n  \"input_ms\": %.2f,\n"
                    "  \"rate\": %.0f\n}\n",
                    out != kAudioObjectUnknown ? deviceName(out).c_str() : "", outMs,
                    in != kAudioObjectUnknown ? deviceName(in).c_str() : "", inMs, outRate);
    } else {
        std::printf("output   %s, %.2f ms at %.0f Hz (latency, safety offset and buffer)\n",
                    out != kAudioObjectUnknown ? deviceName(out).c_str() : "none", outMs, outRate);
        std::printf("input    %s, %.2f ms\n", in != kAudioObjectUnknown ? deviceName(in).c_str() : "none", inMs);
        std::printf("so, from the mic to that output, about %.1f ms plus tenfold's own buffer\n", outMs + inMs);
    }
    return out != kAudioObjectUnknown ? 0 : 1;
}

}
