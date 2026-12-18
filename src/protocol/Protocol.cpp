#include "Protocol.h"
#include "profiles/Settings.h"
#include <chrono>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace ew {
Millis monotonicMs() {
    return static_cast<Millis>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::steady_clock::now().time_since_epoch())
                                   .count());
}
std::string utcNow() {
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
    gmtime_s(&tm, &time);
    std::ostringstream out;
    out << std::put_time(&tm, "%Y-%m-%dT%H:%M:%S") << '.' << std::setfill('0') << std::setw(3)
        << std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000
        << 'Z';
    return out.str();
}
void LineDecoder::feed(std::string_view bytes, const std::function<void(std::string_view)> &line) {
    for (unsigned char ch : bytes) {
        if (ch == '\n') {
            if (!discarding_) {
                if (!buffer_.empty() && buffer_.back() == '\r')
                    buffer_.pop_back();
                line(buffer_);
            }
            buffer_.clear();
            discarding_ = false;
        } else if (!discarding_) {
            if (buffer_.size() >= 4096) {
                buffer_.clear();
                discarding_ = true;
                ++errors;
            } else
                buffer_.push_back(static_cast<char>(ch));
        }
    }
}
namespace {
void integer(const Json &j, const char *key, int64_t lo, int64_t hi) {
    const auto &v = j.at(key);
    if (!v.is_number_integer() || (v.is_number_unsigned() && v.get<uint64_t>() > static_cast<uint64_t>(hi)))
        throw std::runtime_error(std::string(key) + ": integer type/range");
    auto n = v.get<int64_t>();
    if (n < lo || n > hi)
        throw std::runtime_error(std::string(key) + ": integer range");
}
void array(const Json &j, const char *key, size_t length, int64_t lo, int64_t hi) {
    const auto &v = j.at(key);
    if (!v.is_array() || v.size() != length)
        throw std::runtime_error(std::string(key) + ": array length");
    for (const auto &n : v)
        integer(Json{{"n", n}}, "n", lo, hi);
}
void string(const Json &j, const char *key) {
    if (!j.at(key).is_string())
        throw std::runtime_error(std::string(key) + ": string required");
}
void boolean(const Json &j, const char *key) {
    if (!j.at(key).is_boolean())
        throw std::runtime_error(std::string(key) + ": boolean required");
}
} // namespace
std::optional<Message> parseMessage(std::string_view line, std::string &error) {
    try {
        if (line.empty() || line.size() > 4096)
            throw std::runtime_error("empty/overlong frame");
        for (unsigned char c : line)
            if (c < 32 || c == 127)
                throw std::runtime_error("control byte in frame");
        // The wire contract is flat, apart from short numeric arrays. Bound nesting before JSON allocation.
        int depth = 0;
        bool quoted = false, escape = false;
        for (char c : line) {
            if (quoted) {
                if (escape)
                    escape = false;
                else if (c == '\\')
                    escape = true;
                else if (c == '"')
                    quoted = false;
            } else if (c == '"')
                quoted = true;
            else if (c == '{' || c == '[') {
                if (++depth > 8)
                    throw std::runtime_error("excessive nesting");
            } else if (c == '}' || c == ']')
                --depth;
        }
        auto j = Json::parse(line);
        if (!j.is_object())
            throw std::runtime_error("object required");
        integer(j, "v", 1, UINT32_MAX);
        if (j["v"] != 1) {
            error = "unsupported protocol version";
            return {};
        }
        string(j, "type");
        Message result{j, j["type"].get<std::string>(), 0};
        if (result.type == "info" || result.type == "reply") {
            integer(j, "id", 0, UINT32_MAX);
            boolean(j, "ok");
            result.id = j["id"].get<uint32_t>();
            if (result.type == "info") {
                string(j, "board");
                if (j.contains("firmware"))
                    string(j, "firmware");
                integer(j, "report_ms", 0, 1000);
                if (j["report_ms"] != 0 && j["report_ms"].get<int>() < 20)
                    throw std::runtime_error("report interval");
                integer(j, "sysclk_hz", 1, UINT32_MAX);
                boolean(j, "calibration_persistent");
                if (j.contains("settings_schema"))
                    integer(j, "settings_schema", 0, UINT32_MAX);
                if (j.contains("profile_slots"))
                    integer(j, "profile_slots", 0, UINT32_MAX);
            } else {
                string(j, "result");
                if (j.contains("bad_word"))
                    integer(j, "bad_word", 0, UINT32_MAX);
            }
        } else if (result.type == "settings" || result.type == "settings_data") {
            integer(j, "id", 0, UINT32_MAX);
            boolean(j, "ok");
            result.id = j["id"].get<uint32_t>();
            if (j["ok"] != true)
                throw std::runtime_error("Settings failure must use a reply envelope");
            if (result.type == "settings") {
                for (auto key : {"schema", "words", "generation", "saved_crc", "edit_crc"})
                    integer(j, key, 0, UINT32_MAX);
                integer(j, "active_slot", 0, 4);
                for (auto key : {"migrated", "ble_keys_ready", "ble_keys_persisted"})
                    if (j.contains(key))
                        boolean(j, key);
                for (auto key : {"persisted", "editing", "restart_required"})
                    boolean(j, key);
            } else {
                integer(j, "offset", 0, SettingsCount - 1);
                auto &a = j.at("data");
                if (!a.is_array() || a.empty() || a.size() > 16 ||
                    a.size() > SettingsCount - j["offset"].get<size_t>())
                    throw std::runtime_error("settings_data bounds");
                for (auto &n : a)
                    integer(Json{{"n", n}}, "n", 0, UINT32_MAX);
            }
        } else if (result.type == "report") {
            for (auto key :
                 {"seq", "ms", "dropped", "imu_errors", "scroll_errors", "paw_errors", "paw_overflows"})
                integer(j, key, 0, UINT32_MAX);
            for (auto key : {"buttons", "battery_mv", "vdda_mv"})
                integer(j, key, 0, UINT16_MAX);
            for (auto key : {"battery_raw", "strain_raw"})
                integer(j, key, 0, 4095);
            for (auto key : {"matrix_ghost", "adc_valid", "imu_valid", "led_ok", "fault_n", "scroll_valid",
                             "scroll_push_n", "scroll_pressed", "strain_ready", "strain_tared",
                             "strain_calibrated", "paw_valid", "paw_motion_n"})
                integer(j, key, 0, 1);
            for (auto key : {"imu_id", "paw_status", "paw_quality"})
                integer(j, key, 0, UINT8_MAX);
            integer(j, "imu_address", 0, 127);
            integer(j, "temp_raw", INT16_MIN, INT16_MAX);
            integer(j, "scroll_angle", 0, 16383);
            for (auto key : {"strain_zero", "strain_scale_un", "strain_mn"})
                integer(j, key, INT32_MIN, INT32_MAX);
            array(j, "bq", 5, 0, 1);
            array(j, "imu_int", 2, 0, 1);
            array(j, "accel", 3, INT16_MIN, INT16_MAX);
            array(j, "gyro", 3, INT16_MIN, INT16_MAX);
            array(j, "analog", 4, 0, 4095);
            array(j, "haptic", 2, 0, 100);
            if (j.contains("haptic_ccr"))
                array(j, "haptic_ccr", 2, 0, UINT32_MAX);
            if (j.contains("haptic_pins"))
                array(j, "haptic_pins", 2, 0, 1);
            for (auto key : {"motion_wake_ready", "oled_active", "ir_ready", "ir_busy"})
                if (j.contains(key))
                    integer(j, key, 0, 1);
            for (auto key : {"idle_ms", "sleep_count", "wake_count", "oled_errors", "ir_frames", "ir_errors"})
                if (j.contains(key))
                    integer(j, key, 0, UINT32_MAX);
            if (j.contains("power_state"))
                integer(j, "power_state", 0, 2);
            if (j.contains("wake_reason"))
                integer(j, "wake_reason", 0, 7);
            if (j.contains("battery_percent"))
                integer(j, "battery_percent", 0, 100);
            array(j, "paw_id", 2, 0, UINT8_MAX);
            array(j, "paw_delta", 2, INT8_MIN, INT8_MAX);
            array(j, "paw_total", 2, 0, UINT32_MAX);
        } else
            throw std::runtime_error("unknown message type");
        error.clear();
        return result;
    } catch (const std::exception &e) {
        error = e.what();
        return {};
    }
}
Json nominalReport() {
    return Json{{"type", "report"},
                {"v", 1},
                {"seq", 0},
                {"ms", 0},
                {"dropped", 0},
                {"buttons", 0},
                {"matrix_ghost", 0},
                {"adc_valid", 1},
                {"battery_raw", 2545},
                {"battery_mv", 4100},
                {"battery_percent", 90},
                {"power_state", 0},
                {"idle_ms", 0},
                {"sleep_count", 0},
                {"wake_count", 0},
                {"wake_reason", 0},
                {"motion_wake_ready", 0},
                {"oled_active", 0},
                {"oled_errors", 0},
                {"ir_ready", 1},
                {"ir_busy", 0},
                {"ir_frames", 0},
                {"ir_errors", 0},
                {"haptic_ccr", {0, 0}},
                {"haptic_pins", {0, 0}},
                {"vdda_mv", 3300},
                {"bq", {1, 0, 0, 0, 0}},
                {"imu_valid", 1},
                {"imu_id", 103},
                {"imu_address", 104},
                {"imu_errors", 0},
                {"imu_int", {1, 0}},
                {"accel", {0, 0, 16384}},
                {"gyro", {0, 0, 0}},
                {"temp_raw", 256},
                {"led_ok", 1},
                {"analog", {2048, 2048, 0, 0}},
                {"haptic", {0, 0}},
                {"fault_n", 1},
                {"scroll_valid", 1},
                {"scroll_angle", 0},
                {"scroll_push_n", 1},
                {"scroll_pressed", 0},
                {"scroll_errors", 0},
                {"strain_raw", 2048},
                {"strain_ready", 1},
                {"strain_tared", 0},
                {"strain_calibrated", 0},
                {"strain_zero", 0},
                {"strain_scale_un", 0},
                {"strain_mn", 0},
                {"paw_valid", 1},
                {"paw_id", {48, 208}},
                {"paw_motion_n", 1},
                {"paw_status", 0},
                {"paw_quality", 80},
                {"paw_delta", {0, 0}},
                {"paw_total", {0u, 0u}},
                {"paw_errors", 0},
                {"paw_overflows", 0}};
}
const char *commandName(Command c) {
    switch (c) {
    case Command::Settings:
        return "SETTINGS";
    case Command::Info:
        return "INFO";
    case Command::Ping:
        return "PING";
    case Command::Report:
        return "REPORT";
    case Command::Left:
        return "HAPTIC L";
    case Command::Right:
        return "HAPTIC R";
    case Command::Stop:
        return "STOP";
    case Command::Tare:
        return "STRAIN TARE";
    case Command::Calibrate:
        return "STRAIN CAL";
    }
    return "";
}
std::string commandLine(uint32_t id, Command kind, uint32_t value) {
    if (kind == Command::Settings)
        throw std::invalid_argument("Use structured settings command");
    if (!id)
        throw std::invalid_argument("Host request ID must be nonzero");
    bool arg = kind == Command::Report || kind == Command::Left || kind == Command::Right ||
               kind == Command::Calibrate;
    if (kind == Command::Report && value != 0 && (value < 20 || value > 1000))
        throw std::invalid_argument("REPORT range");
    if ((kind == Command::Left || kind == Command::Right) && (value < 1 || value > 2000))
        throw std::invalid_argument("HAPTIC range");
    if (kind == Command::Calibrate && (value < 1 || value > 100000))
        throw std::invalid_argument("CAL range");
    return std::to_string(id) + " " + commandName(kind) + (arg ? " " + std::to_string(value) : "") + "\n";
}
int64_t moduloDelta(uint32_t newer, uint32_t older) {
    uint32_t d = newer - older;
    return d >= 0x80000000u ? static_cast<int64_t>(d) - 0x100000000LL : d;
}
double acceleration(int raw) {
    return raw / 16384.0;
}
double angularRate(int raw) {
    return raw / 131.072;
}
double temperature(int raw) {
    return 25 + raw / 128.0;
}
double scrollDegrees(int raw) {
    return raw * 360.0 / 16384;
}
std::string batteryState(const Json &r) {
    if (r["bq"][3] == 1)
        return "No input";
    if (r["bq"][4] == 0 && r["bq"][2] == 0)
        return "Charging / Power good";
    return "Not charging / Power good";
}
std::optional<uint32_t> forceMilliNewtons(double amount, int unit) {
    if (!std::isfinite(amount) || amount <= 0 || unit < 0 || unit > 2)
        return {};
    double converted = amount * (unit == 1 ? 1000.0 : unit == 2 ? 9.80665 : 1.0);
    if (!std::isfinite(converted) || converted < 0.5 || converted >= 100000.5)
        return {};
    auto n = std::llround(converted);
    if (n < 1 || n > 100000)
        return {};
    return static_cast<uint32_t>(n);
}
std::optional<int32_t> strainScale(int zero, int raw, uint32_t known) {
    int span = raw - zero;
    if (zero <= 0 || zero >= 4095 || raw <= 0 || raw >= 4095 || std::abs(span) < 8 || known < 1 ||
        known > 100000)
        return {};
    return static_cast<int32_t>(static_cast<int64_t>(known) * 1000 / span);
}
const std::array<const char *, 16> buttonLabels = {
    "D-pad Up",   "A", "Select / Back", "Right trigger", "D-pad Right", "B", "Start",     "Left trigger",
    "D-pad Down", "X", "Function",      "Right side",    "D-pad Left",  "Y", "Left side", "Joystick press"};
void Motion::update(const Json &r, bool reboot) {
    if (reboot)
        reset();
    if (r["paw_valid"] == 0) {
        baseline = false;
        return;
    }
    auto nx = r["paw_total"][0].get<uint32_t>(), ny = r["paw_total"][1].get<uint32_t>();
    if (baseline) {
        x += moduloDelta(nx, previousX);
        y += moduloDelta(ny, previousY);
    }
    previousX = nx;
    previousY = ny;
    baseline = true;
}
const std::vector<CsvColumn> &csvColumns() {
    static const auto cols = [] {
        std::vector<CsvColumn> c;
        const auto schema = nominalReport();
        for (const auto &[key, value] : schema.items()) {
            if (key == "type")
                continue;
            if (!value.is_array())
                c.push_back({key, key, -1});
            else {
                std::vector<std::string> names;
                if (key == "bq")
                    names = {"en1", "en2", "nce", "pgood_n", "chg_n"};
                else if (key == "analog")
                    names = {"joystick_x", "joystick_y", "left", "right"};
                else if (key == "accel" || key == "gyro")
                    names = {"x", "y", "z"};
                else if (key == "haptic" || key == "haptic_ccr" || key == "haptic_pins")
                    names = {"left", "right"};
                else if (key == "paw_delta" || key == "paw_total")
                    names = {"x", "y"};
                else
                    names = {"1", "2"};
                for (size_t i = 0; i < value.size(); ++i)
                    c.push_back({key + "_" + names[i], key, static_cast<int>(i)});
            }
        }
        return c;
    }();
    return cols;
}
std::string csvHeader() {
    std::string line = "host_utc";
    for (auto &c : csvColumns())
        line += "," + c.name;
    return line + "\n";
}
std::string csvRow(const Json &r, std::string_view utc) {
    std::string line(utc);
    for (auto &c : csvColumns()) {
        line += ",";
        if (r.contains(c.key))
            line += (c.index < 0 ? r.at(c.key) : r.at(c.key).at(c.index)).dump();
    }
    return line + "\n";
}
} // namespace ew
