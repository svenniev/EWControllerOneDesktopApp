#include "Session.h"
#include <algorithm>

namespace ew {
const char *stateName(State s) {
    switch (s) {
    case State::Disconnected:
        return "Disconnected";
    case State::Opening:
        return "Opening";
    case State::Handshaking:
        return "Handshaking";
    case State::Connected:
        return "Connected";
    case State::Stale:
        return "Stale";
    case State::Closing:
        return "Closing";
    case State::Error:
        return "Error";
    }
    return "Unknown";
}
bool fresh(const SessionView &v, Millis now) {
    return v.state == State::Connected && v.authorized && v.telemetry &&
           now - v.telemetry->arrival <= std::max(500u, 3 * v.interval);
}
bool canHaptic(const SessionView &v, Millis now) {
    return fresh(v, now) && !v.pending && !v.settingsBusy && v.telemetry->raw["fault_n"] == 1;
}
bool canTare(const SessionView &v, Millis now) {
    return fresh(v, now) && !v.pending && !v.settingsBusy && v.telemetry->raw["adc_valid"] == 1 &&
           v.telemetry->raw["strain_ready"] == 1 && v.validAdcSince && now - v.validAdcSince >= 320;
}
bool canCalibrate(const SessionView &v, Millis now, Millis loadAt) {
    return canTare(v, now) && v.telemetry->raw["strain_tared"] == 1 && loadAt && now - loadAt >= 320 &&
           v.telemetry->arrival >= loadAt + 320;
}
void Session::log(std::string text) {
    view.action = text;
    if (logs.size() == 1000)
        logs.pop_front();
    logs.push_back(utcNow() + "  " + std::move(text));
}
void Session::open(std::string uid, Millis now) {
    auto generation = view.generation + 1;
    view = {};
    view.generation = generation;
    view.uid = std::move(uid);
    view.state = State::Opening;
    decoder_.reset();
    completions_.clear();
    motion_.reset();
    pending_.reset();
    write_.reset();
    nextId_ = 1;
    stopQueued_ = stopDone_ = false;
    openedAt_ = rateAt_ = now;
    rateCount_ = 0;
    log("Opening connection; actuators locked until INFO validation");
}
void Session::opened(Millis now) {
    view.state = State::Handshaking;
    send(Command::Info, 0, now);
}
void Session::send(Command c, uint32_t value, Millis now) {
    uint32_t id = nextId_++;
    if (!nextId_)
        nextId_ = 1;
    write_ = commandLine(id, c, value);
    pending_ = Request{id, c, value, now, c == Command::Info ? "info" : "reply", 1000};
    view.pending = true;
    log("Sent " + std::to_string(id) + " " + commandName(c));
}
bool Session::request(Command c, uint32_t value, Millis now) {
    if (c == Command::Settings)
        return false;
    if (c == Command::Stop) {
        if (!view.authorized || view.state == State::Closing || view.state == State::Error)
            return false;
        stopQueued_ = true;
        if (!pending_) {
            stopQueued_ = false;
            send(c, 0, now);
        }
        return true;
    }
    const bool safe = c == Command::Report || c == Command::Ping || c == Command::Info;
    if (pending_ || (!fresh(view, now) && !(safe && view.authorized &&
                                            (view.state == State::Connected || view.state == State::Stale))))
        return false;
    if ((c == Command::Left || c == Command::Right) && !canHaptic(view, now))
        return false;
    if ((c == Command::Tare || c == Command::Calibrate) && !canTare(view, now))
        return false;
    if (c == Command::Calibrate && view.telemetry->raw["strain_tared"] == 0)
        return false;
    try {
        send(c, value, now);
        return true;
    } catch (const std::exception &e) {
        log(e.what());
        return false;
    }
}
void Session::completed(uint32_t id, bool timeout, Json data) {
    if (completions_.size() >= 32)
        completions_.pop_front();
    completions_.push_back({id, timeout, std::move(data)});
}
std::optional<Completion> Session::completion(uint32_t id) const {
    for (auto it = completions_.rbegin(); it != completions_.rend(); ++it)
        if (it->id == id)
            return *it;
    return {};
}
bool Session::requestSettings(const SettingsCommand &c, Millis now) {
    if (pending_ || !view.authorized || !view.profilesSupported ||
        (view.state != State::Connected && view.state != State::Stale))
        return false;
    uint32_t id = nextId_++;
    if (!nextId_)
        nextId_ = 1;
    write_ = settingsCommandLine(id, c);
    pending_ = Request{id,
                       Command::Settings,
                       0,
                       now,
                       settingsResponseType(c.verb),
                       c.verb == SettingsVerb::Save ? 10000u : 1000u};
    view.pending = true;
    log("Sent " + write_->substr(0, write_->size() - 1));
    return true;
}
void Session::feed(std::string_view bytes, Millis now) {
    auto errors = decoder_.errors;
    decoder_.feed(bytes, [&](std::string_view line) {
        std::string error;
        auto m = parseMessage(line, error);
        if (!m) {
            ++view.errors;
            if (error == "unsupported protocol version")
                fail("Unsupported protocol: actuators disabled; reconnect required");
            else
                log("Rejected frame: " + error.substr(0, 180));
            return;
        }
        message(*m, now);
    });
    view.errors += decoder_.errors - errors;
}
void Session::message(const Message &m, Millis now) {
    if (view.state == State::Error || view.state == State::Disconnected)
        return;
    if (m.type == "report") {
        bool reboot = false;
        if (view.telemetry) {
            const auto &old = view.telemetry->raw;
            reboot = moduloDelta(m.data["ms"].get<uint32_t>(), old["ms"].get<uint32_t>()) < 0 ||
                     moduloDelta(m.data["seq"].get<uint32_t>(), old["seq"].get<uint32_t>()) < 0;
            uint32_t distance = m.data["seq"].get<uint32_t>() - old["seq"].get<uint32_t>();
            if (!reboot && distance > 1)
                view.gaps += distance - 1;
        }
        if (reboot) {
            ++view.generation;
            view.authorized = false;
            view.validAdcSince = 0;
            view.tareSuccess = view.calSuccess = 0;
            pending_.reset();
            write_.reset();
            view.pending = false;
            stopQueued_ = false;
            log("MCU reboot detected; pending outcome unknown; fresh INFO handshake");
            if (view.state != State::Closing) {
                view.state = State::Handshaking;
                send(Command::Info, 0, now);
            }
        }
        motion_.update(m.data, reboot);
        if (m.data["adc_valid"] == 0 || m.data["strain_ready"] == 0)
            view.validAdcSince = 0;
        else if (!view.validAdcSince)
            view.validAdcSince = now;
        ++view.reports;
        view.telemetry = std::make_shared<const TelemetrySnapshot>(
            TelemetrySnapshot{m.data, now, view.reports, motion_.x, motion_.y});
        if (view.state == State::Stale && view.authorized)
            view.state = State::Connected;
        if (onReport)
            onReport(m.data, now);
        return;
    }
    if (!pending_ || m.id != pending_->id) {
        log("Ignored unmatched " + m.type + " id " + std::to_string(m.id));
        return;
    }
    auto req = *pending_;
    if (m.type != req.expected && !(m.type == "reply" && m.data["ok"] == false)) {
        log("Ignored reply with wrong type");
        return;
    }
    pending_.reset();
    view.pending = false;
    completed(req.id, false, m.data);
    if (m.data["ok"] != true) {
        log(std::string(commandName(req.kind)) + " rejected: " + m.data.value("result", "unspecified error"));
        if (view.state == State::Handshaking)
            fail(view.action);
        if (req.kind == Command::Stop)
            stopDone_ = true;
        return;
    }
    if (req.kind == Command::Info) {
        if (m.data["board"] != "EWControllerOne") {
            fail("INFO identifies an incompatible board/contract; no actuation permitted");
            return;
        }
        view.firmware = m.data.value("firmware", std::string{});
        view.calibrationPersistent = m.data["calibration_persistent"].get<bool>();
        view.settingsSchema = m.data.value("settings_schema", 0u);
        view.profilesSupported = view.settingsSchema == 2 && m.data.value("profile_slots", 0u) == 5;
        view.authorized = true;
        if (view.state == State::Handshaking) {
            send(Command::Report, 50, now);
            return;
        }
    }
    if (req.kind == Command::Report) {
        view.interval = req.value;
        if (view.state == State::Handshaking) {
            view.state = State::Connected;
            openedAt_ = now;
        }
    }
    if (req.kind == Command::Tare) {
        ++view.tareSuccess;
        view.tareAt = now;
        view.calSuccess = 0;
        view.calAt = 0;
    }
    if (req.kind == Command::Calibrate) {
        ++view.calSuccess;
        view.calAt = now;
    }
    if (req.kind == Command::Stop)
        stopDone_ = true;
    log(std::string(commandName(req.kind)) + " succeeded");
}
void Session::tick(Millis now) {
    if (pending_ && now - pending_->sent >= pending_->timeout) {
        auto c = pending_->kind;
        completed(pending_->id, true, Json());
        pending_.reset();
        write_.reset();
        view.pending = false;
        log(std::string(commandName(c)) + " timed out: outcome unknown; action will not be replayed");
        if (view.state == State::Handshaking) {
            fail(view.action);
            return;
        }
    }
    if (stopQueued_ && !pending_ && view.authorized) {
        stopQueued_ = false;
        send(Command::Stop, 0, now);
    }
    if (view.state == State::Connected &&
        now - (view.telemetry ? view.telemetry->arrival : openedAt_) > std::max(500u, view.interval * 3)) {
        view.state = State::Stale;
        view.validAdcSince = 0;
        log("Telemetry stale; haptics and calibration disabled");
    }
    if (now - rateAt_ >= 1000) {
        view.rate = (view.reports - rateCount_) * 1000.0 / (now - rateAt_);
        rateAt_ = now;
        rateCount_ = view.reports;
    }
}
void Session::close(Millis now) {
    if (view.state == State::Disconnected || view.state == State::Closing)
        return;
    view.state = State::Closing;
    closeAt_ = now;
    stopDone_ = false;
    // Closing is a cancellation boundary: pending actuator outcome is never assumed or replayed.
    if (pending_)
        log("Pending request cancelled on close; outcome unknown");
    pending_.reset();
    write_.reset();
    view.pending = false;
    stopQueued_ = false;
    if (view.authorized)
        send(Command::Stop, 0, now);
    else
        stopDone_ = true;
}
bool Session::readyToClose(Millis now) const {
    return view.state == State::Closing && (stopDone_ || now - closeAt_ >= 250);
}
void Session::closed() {
    pending_.reset();
    write_.reset();
    view.pending = view.authorized = false;
    view.state = State::Disconnected;
    view.validAdcSince = 0;
    log("Disconnected; DTR dropped and transport closed");
}
void Session::fail(std::string reason) {
    view.state = State::Error;
    view.authorized = view.pending = false;
    pending_.reset();
    write_.reset();
    stopQueued_ = false;
    view.validAdcSince = 0;
    log(std::move(reason));
}
std::optional<std::string> Session::takeWrite() {
    auto w = std::move(write_);
    write_.reset();
    return w;
}
} // namespace ew
