#include "Transfer.h"
#include <algorithm>
#include <stdexcept>
namespace ew {
bool SettingsTransfer::start(Session &s, const std::string &message) {
    if (view.busy || s.view.pending || !s.view.authorized || !s.view.profilesSupported)
        return false;
    if (s.view.state != State::Connected && s.view.state != State::Stale)
        return false;
    steps_.clear();
    active_.reset();
    request_ = 0;
    cancel_ = cleaning_ = saveSent_ = mayEdit_ = false;
    interval_ = s.view.interval;
    connection_ = s.view.generation;
    view.busy = s.view.settingsBusy = true;
    view.message = message;
    view.error.clear();
    view.badWord.reset();
    view.completed = view.total = 0;
    view.uid = s.view.uid;
    steps_.push_back({{}, true, 0, {}, "Pausing telemetry"});
    ++view.total;
    return true;
}
void SettingsTransfer::add(SettingsCommand c, const std::string &label,
                           std::function<void(const Json &)> accept) {
    steps_.push_back({c, false, 0, std::move(accept), label});
    ++view.total;
}
void SettingsTransfer::status() {
    add({SettingsVerb::Status}, "Reading settings status", [this](const Json &j) {
        if (j.at("schema") != 2 || j.at("words") != SettingsCount || !j.contains("migrated")) {
            view.loaded = false;
            throw std::runtime_error("Unsupported settings schema or size; writes disabled");
        }
        view.status = j;
    });
}
void SettingsTransfer::read(SettingsVerb source, SettingsWords &destination, std::function<void()> done) {
    for (size_t offset = 0; offset < SettingsCount; offset += 16) {
        add({source, static_cast<uint32_t>(offset), 16},
            "Reading " + std::to_string(offset + 16) + " / " + std::to_string(SettingsCount) + " words",
            [&, offset, done](const Json &j) {
                if (j.at("offset") != offset || j.at("data").size() != 16)
                    throw std::runtime_error("Readback offset/count mismatch");
                for (size_t i = 0; i < 16; ++i)
                    destination[offset + i] = j["data"][i].get<uint32_t>();
                if (offset + 16 == SettingsCount && done)
                    done();
            });
    }
}
void SettingsTransfer::restore() {
    steps_.push_back({{}, true, interval_, {}, "Restoring telemetry"});
    ++view.total;
}
bool SettingsTransfer::load(Session &s) {
    if (!start(s, "Reading saved and running settings"))
        return false;
    view.loaded = false;
    status();
    read(SettingsVerb::GetSaved, baseline_, [this] {
        if (settingsCrc(baseline_) != view.status.at("saved_crc").get<uint32_t>())
            throw std::runtime_error("Saved settings CRC mismatch");
        if (auto e = validateSettings(baseline_)) {
            view.badWord = e->word;
            throw std::runtime_error(e->message);
        }
    });
    read(SettingsVerb::GetLive, scratch_, [this] {
        if (auto e = validateSettings(scratch_))
            throw std::runtime_error("Invalid LIVE settings: " + e->message);
        view.saved = baseline_;
        view.live = scratch_;
        view.loaded = true;
        ++view.revision;
        success_ = "Saved and running settings read successfully";
        view.uncertain = false;
        if (uncertainTarget_ && uncertainUid_ == view.uid) {
            if (view.saved == *uncertainTarget_ && view.status.value("persisted", false) &&
                !view.status.value("migrated", true)) {
                view.uncertain = false;
                uncertainTarget_.reset();
                success_ = "Previous upload verified in flash. Reset the controller to activate.";
            } else {
                view.uncertain = false;
                uncertainTarget_.reset();
                success_ = "Previous upload was not saved; current flash settings recovered. Review before "
                           "retrying.";
            }
        }
    });
    restore();
    return true;
}
bool SettingsTransfer::save(Session &s, const SettingsWords &desired, bool verifyOnly) {
    if (!view.loaded || view.uncertain || view.uid != s.view.uid)
        return false;
    if (auto e = validateSettings(desired)) {
        view.error = e->message;
        view.badWord = e->word;
        return false;
    }
    if (auto error = joystickCompatibilityError(desired, supportsJoystickWasd(s.view.firmware));
        !error.empty()) {
        view.error = error;
        view.badWord.reset();
        return false;
    }
    const auto expected = view.saved;
    if (!start(s, verifyOnly ? "Checking staged settings without saving" : "Uploading configuration"))
        return false;
    desired_ = desired;
    status();
    read(SettingsVerb::GetSaved, baseline_, [this, expected, verifyOnly] {
        if (baseline_ != expected || settingsCrc(baseline_) != view.status.at("saved_crc").get<uint32_t>())
            throw std::runtime_error(
                "Flash settings changed since read. Reload and review before uploading.");
        if (view.status.value("editing", false))
            throw std::runtime_error(
                "Device already has an edit transaction. Cancel it or reconnect before uploading.");
        add({SettingsVerb::Begin}, "Starting edit transaction");
        for (size_t i = 0; i < SettingsCount; ++i)
            if (desired_[i] != baseline_[i])
                add({SettingsVerb::Set, static_cast<uint32_t>(i), desired_[i]}, "Staging " + settingName(i));
        add({SettingsVerb::Validate}, "Validating on controller");
        read(SettingsVerb::GetEdit, scratch_, [this, verifyOnly] {
            if (scratch_ != desired_)
                throw std::runtime_error("EDIT readback differs from requested settings; SAVE withheld");
            if (verifyOnly) {
                add({SettingsVerb::Abort}, "Aborting verified staging");
                success_ = "Staged settings validated and read back; aborted without saving";
                restore();
            } else {
                add({SettingsVerb::Save, 0, settingsCrc(scratch_)}, "Saving flash (up to 10 seconds)");
                reconcile();
            }
        });
    });
    return true;
}
void SettingsTransfer::reconcile() {
    status();
    read(SettingsVerb::GetSaved, scratch_, [this] {
        if (settingsCrc(scratch_) != view.status.at("saved_crc").get<uint32_t>())
            throw std::runtime_error(
                "SAVED readback CRC mismatch: save outcome remains uncertain. Read settings again.");
        if (scratch_ != desired_ || !view.status.value("persisted", false) ||
            view.status.value("migrated", true) || view.status.value("editing", true)) {
            view.uncertain = false;
            uncertainTarget_.reset();
            throw std::runtime_error(
                "Upload not confirmed in flash; saved settings differ. Reload and review before retrying.");
        }
        view.saved = scratch_;
        view.loaded = true;
        view.uncertain = false;
        uncertainTarget_.reset();
        ++view.revision;
        success_ =
            "Configuration verified in flash. Reset the controller to activate the selected startup profile.";
    });
    restore();
}
bool SettingsTransfer::capture(Session &s) {
    if (!view.loaded || view.uncertain || view.uid != s.view.uid ||
        !start(s, "Capturing RAM strain calibration into the desktop draft"))
        return false;
    add({SettingsVerb::Begin}, "Starting capture transaction");
    add({SettingsVerb::CaptureStrain}, "Capturing strain calibration");
    read(SettingsVerb::GetEdit, scratch_, [this] {
        std::copy_n(scratch_.begin() + 18, 3, view.captured.begin());
        ++view.captureRevision;
    });
    add({SettingsVerb::Abort}, "Closing capture without saving");
    success_ = "Strain calibration captured into draft. Upload explicitly to persist it.";
    restore();
    return true;
}
void SettingsTransfer::fail(const std::string &message) {
    view.error = message;
    view.message = message;
    steps_.clear();
    active_.reset();
    request_ = 0;
    cleaning_ = true;
    if (mayEdit_)
        add({SettingsVerb::Abort}, "Aborting edit transaction");
    restore();
}
void SettingsTransfer::disconnected(Session &s) {
    if (view.busy) {
        view.error = saveSent_ ? "Disconnected during save: outcome unknown. Reconnect and read settings to "
                                 "reconcile; do not replay automatically."
                               : "Settings operation interrupted; desktop draft retained.";
        view.message = view.error;
    }
    view.busy = s.view.settingsBusy = false;
    view.loaded = false;
    steps_.clear();
    active_.reset();
    request_ = 0;
}
void SettingsTransfer::tick(Session &s, Millis now) {
    if (!view.busy)
        return;
    if (s.view.generation != connection_ || !s.view.authorized || s.view.state == State::Closing ||
        s.view.state == State::Error || s.view.state == State::Disconnected) {
        disconnected(s);
        return;
    }
    if (active_) {
        auto result = s.completion(request_);
        if (!result)
            return;
        auto step = *active_;
        active_.reset();
        request_ = 0;
        ++view.completed;
        if (result->timedOut) {
            if (!step.report && step.command.verb == SettingsVerb::Save) {
                view.uncertain = true;
                view.message = "SAVE reply missing; checking STATUS and SAVED without replaying SAVE";
            } else if (cleaning_) {
                view.error += "; cleanup/telemetry restore timed out";
            } else {
                fail("Settings command timed out; operation stopped without replay");
            }
        } else if (!result->data.value("ok", false)) {
            if (!step.report && step.command.verb == SettingsVerb::Save) {
                view.uncertain = false;
                uncertainTarget_.reset();
            }
            if (result->data.contains("bad_word") && result->data.at("bad_word") < SettingsCount)
                view.badWord = result->data["bad_word"].get<size_t>();
            auto message = result->data.value("result", std::string("Settings command rejected"));
            if (view.badWord)
                message += " at " + settingName(*view.badWord);
            if (cleaning_)
                view.error += "; cleanup: " + message;
            else
                fail(message);
        } else {
            if (!step.report && step.command.verb == SettingsVerb::Abort)
                mayEdit_ = false;
            try {
                if (step.accept)
                    step.accept(result->data);
            } catch (const std::exception &e) {
                fail(e.what());
            }
        }
    }
    if (cancel_ && !cleaning_ && !saveSent_) {
        cancel_ = false;
        fail("Cancelled; flash settings were not changed");
    }
    if (steps_.empty()) {
        view.busy = s.view.settingsBusy = false;
        if (view.error.empty())
            view.message = success_;
        else
            view.message = view.error;
        return;
    }
    if (s.view.pending)
        return;
    auto step = steps_.front();
    if (step.report ? s.request(Command::Report, step.interval, now) : s.requestSettings(step.command, now)) {
        steps_.pop_front();
        active_ = std::move(step);
        request_ = s.pendingId();
        view.message = active_->label;
        if (!active_->report && active_->command.verb == SettingsVerb::Begin)
            mayEdit_ = true;
        if (!active_->report && active_->command.verb == SettingsVerb::Save) {
            saveSent_ = true;
            view.uncertain = true;
            uncertainTarget_ = desired_;
            uncertainUid_ = view.uid;
        }
    }
}
} // namespace ew
