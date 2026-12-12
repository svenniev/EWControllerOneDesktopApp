#pragma once
#include "protocol/Protocol.h"
#include <deque>
#include <memory>
#include "profiles/Settings.h"

namespace ew {
enum class State { Disconnected, Opening, Handshaking, Connected, Stale, Closing, Error };
const char *stateName(State s);
struct TelemetrySnapshot {
    Json raw;
    Millis arrival = 0;
    uint64_t number = 0;
    int64_t travelX = 0, travelY = 0;
};
struct SessionView {
    State state = State::Disconnected;
    std::shared_ptr<const TelemetrySnapshot> telemetry;
    std::string firmware, uid, action = "Choose a COM port or start the simulator";
    bool authorized = false, pending = false;
    bool profilesSupported = false, calibrationPersistent = false, settingsBusy = false;
    uint32_t settingsSchema = 0;
    uint32_t interval = 50;
    uint64_t errors = 0, reports = 0, gaps = 0, generation = 0;
    double rate = 0;
    Millis validAdcSince = 0;
    uint64_t tareSuccess = 0, calSuccess = 0;
    Millis tareAt = 0, calAt = 0;
};
struct Request {
    uint32_t id;
    Command kind;
    uint32_t value;
    Millis sent;
    std::string expected = "reply";
    Millis timeout = 1000;
};
struct Completion {
    uint32_t id;
    bool timedOut;
    Json data;
};
class Session {
  public:
    void open(std::string uid, Millis now);
    void opened(Millis now);
    void feed(std::string_view bytes, Millis now);
    void tick(Millis now);
    bool request(Command c, uint32_t value, Millis now);
    bool requestSettings(const SettingsCommand &command, Millis now);
    std::optional<Completion> completion(uint32_t id) const;
    uint32_t pendingId() const {
        return pending_ ? pending_->id : 0;
    }
    void close(Millis now);
    void closed();
    void fail(std::string reason);
    std::optional<std::string> takeWrite();
    SessionView view;
    std::deque<std::string> logs;
    std::function<void(const Json &, Millis)> onReport;
    bool readyToClose(Millis now) const;

  private:
    void send(Command c, uint32_t value, Millis now);
    void message(const Message &m, Millis now);
    void log(std::string text);
    uint32_t nextId_ = 1;
    std::optional<Request> pending_;
    std::optional<std::string> write_;
    LineDecoder decoder_;
    Motion motion_;
    Millis openedAt_ = 0, closeAt_ = 0, rateAt_ = 0;
    uint64_t rateCount_ = 0;
    bool stopQueued_ = false, stopDone_ = false;
    std::deque<Completion> completions_;
    void completed(uint32_t id, bool timeout, Json data);
};
bool fresh(const SessionView &view, Millis now);
bool canHaptic(const SessionView &view, Millis now);
bool canTare(const SessionView &view, Millis now);
bool canCalibrate(const SessionView &view, Millis now, Millis loadAt);
} // namespace ew
