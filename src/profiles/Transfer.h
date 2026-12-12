#pragma once
#include "device/Session.h"
#include <functional>

namespace ew {
struct SettingsView {
    bool busy = false, loaded = false, uncertain = false;
    uint64_t revision = 0, captureRevision = 0;
    size_t completed = 0, total = 0;
    std::string message = "Connect in diagnostic COM mode to read settings", error, uid;
    std::optional<size_t> badWord;
    Json status;
    SettingsWords saved = defaultSettings(), live = defaultSettings();
    std::array<uint32_t, 3> captured{};
};
class SettingsTransfer {
  public:
    SettingsView view;
    bool load(Session &session);
    bool save(Session &session, const SettingsWords &desired, bool verifyOnly = false);
    bool capture(Session &session);
    void cancel() {
        cancel_ = true;
    }
    void tick(Session &session, Millis now);
    void disconnected(Session &session);

  private:
    struct Step {
        SettingsCommand command{SettingsVerb::Status};
        bool report = false;
        uint32_t interval = 0;
        std::function<void(const Json &)> accept;
        std::string label;
    };
    std::deque<Step> steps_;
    std::optional<Step> active_;
    uint32_t request_ = 0, interval_ = 50;
    uint64_t connection_ = 0;
    bool cancel_ = false, cleaning_ = false, saveSent_ = false, mayEdit_ = false;
    std::string success_;
    SettingsWords desired_{}, baseline_{}, scratch_{};
    std::optional<SettingsWords> uncertainTarget_;
    std::string uncertainUid_;
    bool start(Session &session, const std::string &message);
    void add(SettingsCommand command, const std::string &label,
             std::function<void(const Json &)> accept = {});
    void status();
    void read(SettingsVerb source, SettingsWords &destination, std::function<void()> done = {});
    void restore();
    void reconcile();
    void fail(const std::string &message);
};
} // namespace ew
