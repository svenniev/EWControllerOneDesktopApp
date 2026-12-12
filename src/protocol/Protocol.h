#pragma once
#include <nlohmann/json.hpp>
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ew {
using Json = nlohmann::json;
using Millis = uint64_t;
Millis monotonicMs();
std::string utcNow();
class LineDecoder {
  public:
    void feed(std::string_view bytes, const std::function<void(std::string_view)> &line);
    void reset() {
        buffer_.clear();
        discarding_ = false;
        errors = 0;
    }
    size_t buffered() const {
        return buffer_.size();
    }
    uint64_t errors = 0;

  private:
    std::string buffer_;
    bool discarding_ = false;
};
struct Message {
    Json data;
    std::string type;
    uint32_t id = 0;
};
std::optional<Message> parseMessage(std::string_view line, std::string &error);
Json nominalReport();
enum class Command { Info, Ping, Report, Left, Right, Stop, Tare, Calibrate, Settings };
std::string commandLine(uint32_t id, Command kind, uint32_t value = 0);
const char *commandName(Command kind);
int64_t moduloDelta(uint32_t newer, uint32_t older);
double acceleration(int raw);
double angularRate(int raw);
double temperature(int raw);
double scrollDegrees(int raw);
std::string batteryState(const Json &report);
std::optional<uint32_t> forceMilliNewtons(double amount, int unit);
std::optional<int32_t> strainScale(int zero, int raw, uint32_t known);
extern const std::array<const char *, 16> buttonLabels;
struct Motion {
    int64_t x = 0, y = 0;
    bool baseline = false;
    uint32_t previousX = 0, previousY = 0;
    void reset() {
        *this = {};
    }
    void update(const Json &report, bool reboot = false);
};
struct CsvColumn {
    std::string name, key;
    int index = -1;
};
const std::vector<CsvColumn> &csvColumns();
std::string csvHeader();
std::string csvRow(const Json &report, std::string_view utc);
} // namespace ew
