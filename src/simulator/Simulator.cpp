#include "Simulator.h"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>
namespace ew {
void Simulator::open(const std::wstring &) {
    open_ = true;
    output_.clear();
    decoder_.reset();
    motors_ = {};
    commands_.clear();
    lastReport_ = 0;
}
void Simulator::close() noexcept {
    open_ = false;
    output_.clear();
    motors_ = {};
    report_["haptic"] = {0, 0};
}
void Simulator::fault(Fault value) {
    fault_ = value;
    if (value == Fault::Reboot) {
        report_ = nominalReport();
        boot_ = 0;
        adcSince_ = 0;
        motors_ = {};
        interval_ = 50;
        fault_ = Fault::None;
    }
}
void Simulator::queue(const Json &j) {
    if (output_.size() < 8192)
        output_ += j.dump() + "\n";
    else
        report_["dropped"] = report_["dropped"].get<uint32_t>() + 1;
}
void Simulator::reply(uint32_t id, bool ok, std::string result) {
    if (fault_ != Fault::LostReply)
        queue(Json{{"type", "reply"}, {"v", 1}, {"id", id}, {"ok", ok}, {"result", result}});
}
void Simulator::write(std::string_view bytes, Millis now) {
    if (!open_)
        throw std::runtime_error("Simulator is disconnected");
    decoder_.feed(bytes, [&](std::string_view line) {
        if (commands_.size() >= 128)
            commands_.erase(commands_.begin());
        commands_.emplace_back(line);
        std::istringstream in{std::string(line)};
        uint32_t id = 0;
        std::string cmd, sub, extra;
        uint32_t value = 0;
        if (!(in >> id >> cmd)) {
            reply(0, false, "syntax");
            return;
        }
        if (cmd == "INFO") {
            queue(Json{{"type", "info"},
                       {"v", fault_ == Fault::WrongProtocol ? 2 : 1},
                       {"id", id},
                       {"ok", true},
                       {"firmware", "1.0.0-simulator"},
                       {"board", "EWControllerOne"},
                       {"report_ms", interval_},
                       {"sysclk_hz", 64000000},
                       {"calibration_persistent", false}});
            return;
        }
        if (cmd == "PING") {
            reply(id, true, "ok");
            return;
        }
        if (cmd == "REPORT") {
            if (!(in >> value) || (in >> extra) || (value != 0 && (value < 20 || value > 1000)))
                reply(id, false, "command_or_range");
            else {
                interval_ = value;
                reply(id, true, "ok");
            }
            return;
        }
        if (cmd == "STOP") {
            motors_ = {};
            report_["haptic"] = {0, 0};
            reply(id, true, "ok");
            return;
        }
        if (cmd == "HAPTIC") {
            if (!(in >> sub >> value) || (in >> extra) || (sub != "L" && sub != "R") || value < 1 ||
                value > 2000 || fault_ == Fault::MotorFault) {
                reply(id, false, "motor_unavailable_or_range");
                return;
            }
            motors_[sub == "L" ? 0 : 1] = now + value;
            reply(id, true, "ok");
            return;
        }
        if (cmd == "STRAIN") {
            in >> sub;
            int raw = report_["strain_raw"];
            if (fault_ == Fault::InvalidAdc || report_["strain_ready"] == 0 || raw <= 0 || raw >= 4095) {
                reply(id, false, "calibration_unavailable");
                return;
            }
            if (sub == "TARE" && !(in >> extra)) {
                report_["strain_zero"] = raw;
                report_["strain_tared"] = 1;
                report_["strain_calibrated"] = 0;
                report_["strain_scale_un"] = 0;
                report_["strain_mn"] = 0;
                reply(id, true, "ok");
                return;
            }
            if (sub == "CAL" && (in >> value) && !(in >> extra) && report_["strain_tared"] == 1) {
                auto scale = strainScale(report_["strain_zero"], raw, value);
                if (scale) {
                    report_["strain_scale_un"] = *scale;
                    report_["strain_calibrated"] = 1;
                    reply(id, true, "ok");
                    return;
                }
            }
            reply(id, false, "calibration_unavailable");
            return;
        }
        reply(id, false, "command_or_range");
    });
}
void Simulator::generate(Millis now) {
    const auto previous = report_;
    if (!boot_)
        boot_ = now;
    if (!adcSince_)
        adcSince_ = now;
    double t = (now - boot_) / 1000.0;
    report_["ms"] = static_cast<uint32_t>(now - boot_);
    report_["buttons"] = 1u << ((static_cast<uint32_t>(t * 2)) % 16);
    report_["matrix_ghost"] = (static_cast<int>(t) % 15 == 14) ? 1 : 0;
    report_["analog"] = {
        static_cast<int>(2048 + 1700 * std::sin(t)), static_cast<int>(2048 + 1700 * std::cos(t)),
        static_cast<int>(2048 + 2000 * std::sin(t * 0.4)), static_cast<int>(2048 + 2000 * std::cos(t * 0.6))};
    report_["accel"] = {static_cast<int>(std::sin(t) * 4000), static_cast<int>(std::cos(t) * 4000), 16384};
    report_["gyro"] = {static_cast<int>(std::sin(t) * 1000), static_cast<int>(std::cos(t) * 1000),
                       static_cast<int>(std::sin(t * 0.5) * 2000)};
    report_["temp_raw"] = static_cast<int>(256 + 32 * std::sin(t));
    report_["imu_int"] = {static_cast<int>(report_["seq"].get<uint32_t>() % 2), 0};
    report_["scroll_angle"] = static_cast<int>(((now - boot_) * 24 / 10) % 16384);
    int pressed = static_cast<int>(t) % 4 == 0 ? 1 : 0;
    report_["scroll_pressed"] = pressed;
    report_["scroll_push_n"] = 1 - pressed;
    int dx = static_cast<int>(std::cos(t) * 6), dy = static_cast<int>(std::sin(t) * 6);
    report_["paw_delta"] = {dx, dy};
    report_["paw_total"] = {report_["paw_total"][0].get<uint32_t>() + static_cast<uint32_t>(dx),
                            report_["paw_total"][1].get<uint32_t>() + static_cast<uint32_t>(dy)};
    report_["paw_motion_n"] = 0;
    report_["paw_status"] = 128;
    report_["fault_n"] = fault_ == Fault::MotorFault ? 0 : 1;
    if (fault_ == Fault::MotorFault)
        motors_ = {};
    report_["haptic"] = {motors_[0] > now ? 10 : 0, motors_[1] > now ? 10 : 0};
    report_["adc_valid"] = fault_ == Fault::InvalidAdc ? 0 : 1;
    if (fault_ == Fault::InvalidAdc)
        adcSince_ = now;
    report_["strain_ready"] = fault_ != Fault::InvalidAdc && now - adcSince_ >= 320 ? 1 : 0;
    if (fault_ != Fault::InvalidAdc)
        report_["strain_raw"] = std::clamp(2048 + load_, 0, 4095);
    if (report_["strain_calibrated"] == 1)
        report_["strain_mn"] = static_cast<int32_t>(
            (static_cast<int64_t>(report_["strain_raw"].get<int>()) - report_["strain_zero"].get<int>()) *
            report_["strain_scale_un"].get<int>() / 1000);
    for (auto key : {"imu_valid", "paw_valid", "scroll_valid"})
        report_[key] = fault_ == Fault::MissingSensor ? 0 : 1;
    if (fault_ == Fault::MissingSensor)
        for (auto key : {"imu_errors", "paw_errors", "scroll_errors"})
            report_[key] = report_[key].get<uint32_t>() + 1;
    report_["bq"] = {1, 0, 0, static_cast<int>(t) % 30 >= 20 ? 1 : 0, static_cast<int>(t) % 30 >= 10 ? 1 : 0};
    report_["v"] = fault_ == Fault::WrongProtocol ? 2 : 1;
    if (fault_ == Fault::InvalidAdc)
        for (auto key : {"analog", "battery_raw", "battery_mv", "vdda_mv", "strain_raw", "strain_mn"})
            report_[key] = previous[key];
    if (fault_ == Fault::MissingSensor)
        for (auto key : {"accel", "gyro", "temp_raw", "scroll_angle", "paw_delta", "paw_total", "paw_quality",
                         "paw_status"})
            report_[key] = previous[key];
}
std::string Simulator::read(Millis now) {
    if (!open_ || fault_ == Fault::Disconnect)
        throw std::runtime_error("Simulated USB unplug");
    if (now - lastSample_ >= 5) {
        lastSample_ = now;
        generate(now);
    }
    if (interval_ && now - lastReport_ >= interval_) {
        lastReport_ = now;
        report_["seq"] = report_["seq"].get<uint32_t>() + 1;
        if (fault_ == Fault::Malformed) {
            if (output_.size() < 8192)
                output_ += "{broken JSON}\n";
        }
        if (fault_ != Fault::Stale)
            queue(report_);
    }
    auto count = fault_ == Fault::Fragmented ? std::min<size_t>(23, output_.size()) : output_.size();
    std::string result = output_.substr(0, count);
    output_.erase(0, count);
    return result;
}
} // namespace ew
