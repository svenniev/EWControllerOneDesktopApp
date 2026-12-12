#include "Runtime.h"
#include <chrono>
namespace ew {
Runtime::Runtime() {
    session_.onReport = [this](const Json &report, Millis) { record(report); };
    recordingWorker_ = std::thread(&Runtime::recorderLoop, this);
}
Runtime::~Runtime() {
    disconnect();
    if (worker_.joinable())
        worker_.join();
    {
        std::lock_guard lock(recordingMutex_);
        recordingQuit_ = true;
    }
    recordingWake_.notify_one();
    if (recordingWorker_.joinable())
        recordingWorker_.join();
}
void Runtime::connect(bool simulate, Port port) {
    if (running_)
        return;
    if (worker_.joinable())
        worker_.join();
    {
        std::lock_guard lock(mutex_);
        session_.open(simulate ? "SIMULATOR0000000000000001" : port.uid, monotonicMs());
        fault_ = Fault::None;
        faultChanged_ = false;
    }
    closing_ = false;
    running_ = true;
    worker_ = std::thread(&Runtime::run, this, simulate, std::move(port));
}
void Runtime::disconnect() {
    closing_ = true;
}
bool Runtime::command(Command kind, uint32_t value) {
    std::lock_guard lock(mutex_);
    if (settings_.view.busy && kind != Command::Stop)
        return false;
    return session_.request(kind, value, monotonicMs());
}
SettingsView Runtime::settingsView() {
    std::lock_guard lock(mutex_);
    return settings_.view;
}
bool Runtime::loadSettings() {
    std::lock_guard lock(mutex_);
    return settings_.load(session_);
}
bool Runtime::saveSettings(const SettingsWords &words, bool verifyOnly) {
    std::lock_guard lock(mutex_);
    return settings_.save(session_, words, verifyOnly);
}
bool Runtime::captureStrain() {
    std::lock_guard lock(mutex_);
    return settings_.capture(session_);
}
void Runtime::cancelSettings() {
    std::lock_guard lock(mutex_);
    settings_.cancel();
}
SessionView Runtime::view() {
    std::lock_guard lock(mutex_);
    return session_.view;
}
std::vector<std::string> Runtime::drainLog() {
    std::lock_guard lock(mutex_);
    std::vector<std::string> l(session_.logs.begin(), session_.logs.end());
    session_.logs.clear();
    {
        std::lock_guard rec(recordingMutex_);
        if (!recordingError_.empty()) {
            l.push_back(recordingError_);
            recordingError_.clear();
        }
    }
    return l;
}
void Runtime::fault(Fault f) {
    std::lock_guard lock(mutex_);
    fault_ = f;
    faultChanged_ = true;
}
void Runtime::load(int counts) {
    std::lock_guard lock(mutex_);
    load_ = counts;
}
void Runtime::recording(const std::filesystem::path &path, bool raw) {
    std::lock_guard lock(recordingMutex_);
    if (recordingQueue_.size() >= 4096)
        throw std::runtime_error("Recording queue full; wait for disk");
    recordingQueue_.push_back({RecordingItem::Start, path, raw, {}, {}});
    recordingActive_ = true;
    recordingWake_.notify_one();
}
void Runtime::stopRecording() {
    std::lock_guard lock(recordingMutex_);
    if (recordingActive_) {
        recordingActive_ = false;
        recordingQueue_.push_back({RecordingItem::Stop, {}, {}, {}, {}});
        recordingWake_.notify_one();
    }
}
bool Runtime::isRecording() {
    return recordingActive_;
}
void Runtime::record(const Json &report) {
    if (!recordingActive_)
        return;
    std::lock_guard lock(recordingMutex_);
    if (!recordingActive_)
        return;
    if (recordingQueue_.size() >= 4095) {
        recordingActive_ = false;
        recordingError_ =
            "Recording stopped: disk cannot keep up; bounded queue exhausted, recording is incomplete";
        recordingQueue_.push_back({RecordingItem::Stop, {}, {}, {}, {}});
    } else
        recordingQueue_.push_back(
            {RecordingItem::Row, {}, false, csvRow(report, utcNow()), report.dump() + "\n"});
    recordingWake_.notify_one();
}
void Runtime::recorderLoop() {
    std::ofstream csv, raw;
    Millis flushAt = monotonicMs();
    auto error = [&](std::string message) {
        std::lock_guard lock(recordingMutex_);
        recordingActive_ = false;
        recordingError_ = std::move(message);
    };
    auto finish = [&] {
        if (csv.is_open()) {
            csv.flush();
            if (!csv)
                error("CSV flush failed: recording may be incomplete");
            csv.close();
        }
        if (raw.is_open()) {
            raw.flush();
            if (!raw)
                error("NDJSON flush failed: recording may be incomplete");
            raw.close();
        }
        csv.clear();
        raw.clear();
    };
    for (;;) {
        std::optional<RecordingItem> item;
        {
            std::unique_lock lock(recordingMutex_);
            recordingWake_.wait_for(lock, std::chrono::milliseconds(250),
                                    [&] { return recordingQuit_ || !recordingQueue_.empty(); });
            if (!recordingQueue_.empty()) {
                item = std::move(recordingQueue_.front());
                recordingQueue_.pop_front();
            } else if (recordingQuit_)
                break;
        }
        if (item) {
            if (item->kind == RecordingItem::Start) {
                finish();
                csv.open(item->path, std::ios::binary);
                if (item->raw) {
                    auto p = item->path;
                    p.replace_extension(".ndjson");
                    raw.open(p, std::ios::binary);
                }
                if (!csv || (item->raw && !raw)) {
                    error("Recording stopped: cannot create CSV/NDJSON; check path permissions");
                    finish();
                } else
                    csv << csvHeader();
            } else if (item->kind == RecordingItem::Stop)
                finish();
            else if (csv.is_open()) {
                csv << item->csv;
                if (raw.is_open())
                    raw << item->json;
                if (!csv || (raw.is_open() && !raw)) {
                    error("Recording stopped: disk write failed");
                    finish();
                }
            }
        }
        if (monotonicMs() - flushAt >= 1000) {
            flushAt = monotonicMs();
            if (csv.is_open())
                csv.flush();
            if (raw.is_open())
                raw.flush();
            if ((csv.is_open() && !csv) || (raw.is_open() && !raw)) {
                error("Recording stopped: disk flush failed");
                finish();
            }
        }
    }
    finish();
}
void Runtime::run(bool simulate, Port port) {
    std::unique_ptr<Transport> serial;
    Transport *transport = nullptr;
    try {
        if (!simulate)
            serial = makeSerial();
        transport = simulate ? static_cast<Transport *>(&simulator_) : serial.get();
        if (simulate)
            simulator_.fault(Fault::None);
        transport->open(port.name);
        {
            std::lock_guard lock(mutex_);
            session_.opened(monotonicMs());
        }
        for (;;) {
            auto now = monotonicMs();
            std::optional<std::string> outbound;
            bool done = false;
            {
                std::lock_guard lock(mutex_);
                if (simulate) {
                    auto *sim = static_cast<Simulator *>(transport);
                    if (faultChanged_) {
                        sim->fault(fault_);
                        faultChanged_ = false;
                    }
                    sim->load(load_);
                }
                if (closing_)
                    session_.close(now);
                session_.tick(now);
                settings_.tick(session_, now);
                outbound = session_.takeWrite();
                done = session_.readyToClose(now) || session_.view.state == State::Error;
            }
            if (outbound)
                transport->write(*outbound, now);
            if (done)
                break;
            auto bytes = transport->read(now);
            if (!bytes.empty()) {
                std::lock_guard lock(mutex_);
                session_.feed(bytes, monotonicMs());
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        transport->close();
        std::lock_guard lock(mutex_);
        if (session_.view.state != State::Error)
            session_.closed();
        settings_.disconnected(session_);
    } catch (const std::exception &e) {
        if (transport)
            transport->close();
        std::lock_guard lock(mutex_);
        session_.fail(e.what());
        settings_.disconnected(session_);
    }
    running_ = false;
}
} // namespace ew
