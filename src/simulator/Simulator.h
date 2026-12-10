#pragma once
#include "serial/Serial.h"
namespace ew {
enum class Fault {
    None,
    MissingSensor,
    InvalidAdc,
    Stale,
    Malformed,
    WrongProtocol,
    MotorFault,
    Reboot,
    Disconnect,
    Fragmented,
    LostReply
};
class Simulator final : public Transport {
  public:
    void open(const std::wstring &) override;
    std::string read(Millis now) override;
    void write(std::string_view bytes, Millis now) override;
    void close() noexcept override;
    void fault(Fault value);
    void load(int counts) {
        load_ = counts;
    }
    const Json &report() const {
        return report_;
    }
    const std::vector<std::string> &commands() const {
        return commands_;
    }

  private:
    void generate(Millis now);
    void reply(uint32_t id, bool ok, std::string result);
    void queue(const Json &j);
    Json report_ = nominalReport();
    std::string output_;
    LineDecoder decoder_;
    bool open_ = false;
    Fault fault_ = Fault::None;
    Millis boot_ = 0, lastReport_ = 0, adcSince_ = 0, lastSample_ = 0;
    uint32_t interval_ = 50;
    std::array<Millis, 2> motors_{};
    int load_ = 0;
    std::vector<std::string> commands_;
};
} // namespace ew
