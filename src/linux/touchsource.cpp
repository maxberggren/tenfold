#include "touchsource.h"

#include "touchpads.h"

#include <algorithm>

#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cmath>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace tf {

namespace {

bool onPath(const char *program) {
    const char *path = std::getenv("PATH");
    std::string dirs = path ? path : "/usr/bin:/bin";
    size_t start = 0;
    while (start <= dirs.size()) {
        const size_t end = std::min(dirs.find(':', start), dirs.size());
        const std::string dir = dirs.substr(start, end - start);
        if (!dir.empty() && access((dir + "/" + program).c_str(), X_OK) == 0)
            return true;
        start = end + 1;
    }
    return false;
}

}

TouchSource::TouchSource(FrameSink *sink, std::string devicePath) : m_gesture(sink), m_path(std::move(devicePath)) {}

bool TouchSource::found() const {
    std::lock_guard lock(m_lock);
    return !m_path.empty();
}

bool TouchSource::needsPermission() const {
    std::string path;
    {
        std::lock_guard lock(m_lock);
        path = m_path;
    }
    return !path.empty() && access(path.c_str(), R_OK) != 0;
}

std::vector<DeviceInfo> TouchSource::listDevices() const {
    std::vector<DeviceInfo> out;
    const auto pads = Device::findTouchpads();
    for (int i = 0; i < pads.size(); ++i) {
        std::string label = pads[i].name.toStdString();
        if (label.empty())
            label = pads[i].path.toStdString();
        if (pads[i].internal)
            label += " (built-in)";
        out.push_back({pads[i].path.toStdString(), label, i == 0});
    }
    return out;
}

std::string TouchSource::deviceId() const {
    std::lock_guard lock(m_lock);
    return m_path;
}

bool TouchSource::selectDevice(const std::string &id) {
    const auto pads = Device::findTouchpads();
    std::string resolved;
    if (id.empty()) {
        if (!pads.isEmpty())
            resolved = pads.first().path.toStdString();
    } else {
        for (const auto &p : pads)
            if (p.path.toStdString() == id) {
                resolved = id;
                break;
            }
        if (resolved.empty() && !pads.isEmpty())
            resolved = pads.first().path.toStdString();
    }
    std::string current;
    {
        std::lock_guard lock(m_lock);
        m_preferredId = id;
        current = m_path;
    }
    if (resolved == current && m_status.load() != Failed)
        return true;
    const bool wasActive = m_status.load() == Grabbed || m_wantGrab;
    stop();
    {
        std::lock_guard lock(m_lock);
        m_path = resolved;
        m_error.clear();
    }
    m_status = Idle;
    if (wasActive && !resolved.empty()) {
        start();
        grab(true);
    }
    return !resolved.empty();
}

bool TouchSource::rescan() {
    const auto pads = Device::findTouchpads();
    std::string current, pref;
    {
        std::lock_guard lock(m_lock);
        current = m_path;
        pref = m_preferredId;
    }
    bool currentExists = false;
    std::string prefMatch;
    for (const auto &p : pads) {
        const std::string path = p.path.toStdString();
        if (path == current)
            currentExists = true;
        if (!pref.empty() && path == pref)
            prefMatch = path;
    }
    std::string target = current;
    if (!prefMatch.empty())
        target = prefMatch;
    else if (!currentExists)
        target = pads.isEmpty() ? std::string() : pads.first().path.toStdString();

    if (target == current) {
        // If previously failed because device wasn't plugged in yet, allow retry.
        if (!target.empty() && m_status.load() == Failed && !m_thread.joinable()) {
            std::lock_guard lock(m_lock);
            m_error.clear();
            m_status = Idle;
            return true;
        }
        return false;
    }
    const bool wasGrabbed = m_status.load() == Grabbed || m_wantGrab;
    stop();
    {
        std::lock_guard lock(m_lock);
        m_path = target;
        m_error.clear();
    }
    m_status = Idle;
    if (wasGrabbed && !target.empty()) {
        start();
        grab(true);
    }
    return true;
}

Contacts::Calibration TouchSource::calibration() const {
    std::lock_guard lock(m_calLock);
    return m_contacts.calibration();
}

void TouchSource::setCalibration(const Contacts::Calibration &c) {
    std::lock_guard lock(m_calLock);
    if (c.learned <= 0 && c.fingerSize <= 0 && c.pressureTypical <= 0)
        m_contacts.resetCalibration();
    else
        m_contacts.setCalibration(c);
}

TouchSource::~TouchSource() { stop(); }

std::string TouchSource::error() const {
    std::lock_guard lock(m_lock);
    return m_error;
}

std::string TouchSource::name() const {
    std::lock_guard lock(m_lock);
    return m_name;
}

void TouchSource::start() {
    if (m_thread.joinable())
        return;
    std::string devicePath;
    {
        std::lock_guard lock(m_lock);
        devicePath = m_path;
    }
    if (devicePath.empty()) {
        std::lock_guard lock(m_lock);
        m_error = "No trackpad found.";
        m_status = Failed;
        return;
    }
    char self[4096] = {};
    const ssize_t len = readlink("/proc/self/exe", self, sizeof(self) - 1);
    if (len <= 0) {
        std::lock_guard lock(m_lock);
        m_error = "cannot find my own binary";
        m_status = Failed;
        return;
    }
    // Readable already (the input group, or the optional udev rule): no
    // password. Otherwise the helper runs as root through pkexec, which asks
    // for the password once per run of the app.
    const bool direct = access(devicePath.c_str(), R_OK) == 0;
    m_viaPassword = !direct;
    if (!direct && !onPath("pkexec")) {
        std::lock_guard lock(m_lock);
        m_error = "Reading the trackpad needs your password, and pkexec (polkit) isn't installed. "
                  "Install polkit, or let your user read touchpads (the README says how).";
        m_status = Failed;
        return;
    }

    int toChild[2], fromChild[2];
    if (pipe2(toChild, O_CLOEXEC) != 0 || pipe2(fromChild, O_CLOEXEC) != 0) {
        std::lock_guard lock(m_lock);
        m_error = std::strerror(errno);
        m_status = Failed;
        return;
    }
    const pid_t pid = fork();
    if (pid == 0) {
        dup2(toChild[0], STDIN_FILENO);
        dup2(fromChild[1], STDOUT_FILENO);
        // Direct: this very program again, through /proc/self/exe, which
        // still runs it when the file on disk was replaced since it started
        // (an update, a rebuild): its path would then name the new one, or
        // nothing. (pkexec needs the path, which polkit checks.)
        if (direct)
            execl("/proc/self/exe", self, "helper", devicePath.c_str(), (char *)nullptr);
        else
            execlp("pkexec", "pkexec", self, "helper", devicePath.c_str(), (char *)nullptr);
        _exit(127);
    }
    close(toChild[0]);
    close(fromChild[1]);
    if (pid < 0) {
        close(toChild[1]);
        close(fromChild[0]);
        std::lock_guard lock(m_lock);
        m_error = std::strerror(errno);
        m_status = Failed;
        return;
    }
    m_pid = pid;
    m_in = toChild[1];
    m_out = fromChild[0];
    {
        std::lock_guard lock(m_lock);
        m_error.clear();
    }
    m_status = Starting;
    m_thread = std::thread([this] { run(); });
}

void TouchSource::stop() {
    if (m_in >= 0) {
        // Closing stdin is how the helper knows to let go of the pad; it runs
        // as root, so it can't simply be killed from here.
        close(m_in);
        m_in = -1;
    }
    if (m_thread.joinable())
        m_thread.join();
    if (m_pid > 0) {
        int status = 0;
        for (int i = 0; i < 30 && waitpid(m_pid, &status, WNOHANG) == 0; ++i)
            usleep(50000);
        m_pid = -1;
    }
    if (m_status != Failed)
        m_status = Idle;
}

void TouchSource::send(const char *line) {
    if (m_in < 0)
        return;
    const std::string s = std::string(line) + "\n";
    if (write(m_in, s.data(), s.size()) < 0) {
        // The helper is gone; the reader thread reports why.
    }
}

void TouchSource::grab(bool on) {
    m_wantGrab = on;
    if (m_status == Ready || m_status == Grabbed)
        send(on ? "grab" : "ungrab");
}

void TouchSource::run() {
    FILE *in = fdopen(m_out, "r");
    char *line = nullptr;
    size_t cap = 0;
    while (in && getline(&line, &cap, in) > 0)
        handle(line);
    std::free(line);
    if (in)
        std::fclose(in);
    m_out = -1;
    int status = 0;
    if (m_pid > 0 && waitpid(m_pid, &status, 0) == m_pid) {
        m_pid = -1;
        const int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        std::lock_guard lock(m_lock);
        if (m_status == Starting) {
            // pkexec: 126 when the password dialog is dismissed, 127 when not
            // allowed, which is also what it says when no polkit agent is
            // running to show the dialog.
            if (code == 126)
                m_error = "The password prompt was closed.";
            else if (code == 127)
                m_error = m_viaPassword ? "Not allowed to read the trackpad, or no polkit agent is running to ask for the password."
                                        : "Not allowed to read the trackpad.";
            else if (m_error.empty())
                m_error = "Could not read the trackpad.";
            m_status = Failed;
        } else if (m_in >= 0) {
            if (m_error.empty())
                m_error = "Stopped reading the trackpad.";
            m_status = Failed;
        }
    }
    // Lift every finger that was down, so no voice hangs.
    Frame empty;
    empty.t = monotonicSeconds();
    m_gesture->frame(empty);
}

void TouchSource::handle(char *line) {
    if (line[0] == 'f' && line[1] == ' ') {
        char *p = line + 2;
        Frame f;
        f.t = double(std::strtoll(p, &p, 10)) * 1e-6;
        f.button = std::strtol(p, &p, 10) != 0;
        const float xr = float(std::max(1, m_xmax - m_xmin)), yr = float(std::max(1, m_ymax - m_ymin));
        {
            std::lock_guard calLock(m_calLock);
            m_contacts.beginFrame();
            while (*p == ' ' && f.count < int(f.touches.size())) {
                ++p;
                int v[7];
                for (int i = 0; i < 7; ++i) {
                    v[i] = int(std::strtol(p, &p, 10));
                    if (*p == ',')
                        ++p;
                }
                const float x = (float(v[1]) - float(m_xmin)) / xr;
                const float y = 1.0f - std::clamp((float(v[2]) - float(m_ymin)) / yr, 0.0f, 1.0f);
                float angle = 0;
                if (m_omax > m_omin) {
                    const float mid = 0.5f * float(m_omin + m_omax), half = 0.5f * float(m_omax - m_omin);
                    angle = (float(v[5]) - mid) / half * 1.5707963f;
                }
                f.touches[f.count++] =
                    m_contacts.touch(v[0], x, y, float(v[3]), float(v[4]), angle, float(v[6] - m_pmin));
            }
        }
        ++m_frames;
        // Only a grabbed pad is an instrument. Given back, it's a pointer
        // again, and pointing must not play.
        if (m_status == Grabbed)
            m_gesture->frame(f);
        return;
    }
    if (std::strncmp(line, "info ", 5) == 0) {
        int v[12] = {};
        char *p = line + 5;
        for (int i = 0; i < 12; ++i)
            v[i] = int(std::strtol(p, &p, 10));
        while (*p == ' ')
            ++p;
        std::string name(p);
        while (!name.empty() && (name.back() == '\n' || name.back() == '\r'))
            name.pop_back();
        m_xmin = v[0];
        m_xmax = std::max(v[0] + 1, v[1]);
        m_ymin = v[2];
        m_ymax = std::max(v[2] + 1, v[3]);
        m_majorMax = v[4];
        m_omin = v[7];
        m_omax = v[8];
        m_pmin = v[9];
        m_pmax = v[10];
        {
            std::lock_guard calLock(m_calLock);
            m_contacts.setScale(float(m_majorMax), m_pmax > m_pmin ? float(m_pmax - m_pmin) : 0.0f);
        }
        const float w = float(m_xmax - m_xmin) / float(v[5] > 0 ? v[5] : 1);
        const float h = float(m_ymax - m_ymin) / float(v[6] > 0 ? v[6] : 1);
        const float aspect = h > 0 ? w / h : 1.6f;
        m_aspect = aspect;
        m_gesture->setAspect(aspect);
        {
            std::lock_guard lock(m_lock);
            m_name = name;
        }
        m_status = Ready;
        if (m_wantGrab)
            send("grab");
        return;
    }
    if (std::strncmp(line, "ok grab", 7) == 0) {
        m_status = Grabbed;
        return;
    }
    if (std::strncmp(line, "ok ungrab", 9) == 0) {
        m_status = Ready;
        // Lift every finger that was down when the pad was given back.
        Frame empty;
        empty.t = monotonicSeconds();
        m_gesture->frame(empty);
        return;
    }
    if (std::strncmp(line, "err ", 4) == 0) {
        std::lock_guard lock(m_lock);
        m_error = std::string(line + 4);
        while (!m_error.empty() && m_error.back() == '\n')
            m_error.pop_back();
    }
}

}
