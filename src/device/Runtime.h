#pragma once
#include "Session.h"
#include "simulator/Simulator.h"
#include "profiles/Transfer.h"
#include <atomic>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>
#include <condition_variable>

namespace ew {
class Runtime {
  public:
    Runtime();
    ~Runtime();
    void connect(bool simulate, Port port = {});
    void disconnect();
    bool command(Command kind, uint32_t value = 0);
    SessionView view();
    SettingsView settingsView();
    bool loadSettings();
    bool saveSettings(const SettingsWords &words, bool verifyOnly = false);
    bool captureStrain();
    void cancelSettings();
    std::vector<std::string> drainLog();
    void fault(Fault f);
    void load(int counts);
    void recording(const std::filesystem::path &csv, bool raw);
    void stopRecording();
    bool isRecording();
    bool idle() const {
        return !running_;
    }

  private:
    void run(bool simulate, Port port);
    void record(const Json &report);
    std::mutex mutex_;
    Session session_;
    SettingsTransfer settings_;
    std::thread worker_;
    std::atomic<bool> closing_{false}, running_{false};
    Fault fault_ = Fault::None;
    bool faultChanged_ = false;
    int load_ = 0;
    Simulator simulator_;
    struct RecordingItem {
        enum Kind { Start, Row, Stop } kind;
        std::filesystem::path path;
        bool raw = false;
        std::string csv, json;
    };
    void recorderLoop();
    std::mutex recordingMutex_;
    std::condition_variable recordingWake_;
    std::deque<RecordingItem> recordingQueue_;
    std::thread recordingWorker_;
    std::atomic<bool> recordingActive_{false};
    bool recordingQuit_ = false;
    std::string recordingError_;
};
} // namespace ew
