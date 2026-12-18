#include "Settings.h"
#include <algorithm>
#include <bit>
#include <stdexcept>
#include <sstream>
#include <iomanip>
#include <map>
#include <charconv>
#include <numeric>

namespace ew {
const std::array<SettingField, 20> profileFields = {
    {{"Transport", 0, 2, ""},
     {"Enabled HID devices", 0, 7, "mask"},
     {"Joystick keyboard", 0, 4, ""},
     {"Joystick threshold", 1, 2047, "HID units from centre"},
     {"Trackball gamepad mode", 0, 3, ""},
     {"Optical mouse gain", 1, 16000, "/1000"},
     {"Ball stick gain", 1, 256, "HID units/count"},
     {"Relaxation", 1, 5000, "ms"},
     {"Pressure functions", 0, 7, "mask"},
     {"Pressure threshold", 1, 4095, "normalized"},
     {"Pressure hysteresis", 0, 4094, "below threshold"},
     {"Full-pressure sensitivity", 1, 1000, "/1000"},
     {"Pressure scroll divisor", 1, 1000, "counts/step"},
     {"Gyro mode", 0, 3, ""},
     {"Gyro activation source", 0, 17, "physical input"},
     {"Gyro gain", 1, 100, "pixels/degree"},
     {"Flick threshold", 1, 240, "degrees/s"},
     {"Flick dwell", 1, 1000, "ms"},
     {"Flick cooldown", 1, 5000, "ms; at least pulse duration"},
     {"Emulated press duration", 20, 2000, "ms"}}};
const std::array<const char *, 22> inputNames = {"D-pad Up",      "A",
                                                 "Select / Back", "Right trigger",
                                                 "D-pad Right",   "B",
                                                 "Start",         "Left trigger",
                                                 "D-pad Down",    "X",
                                                 "Function",      "Right side",
                                                 "D-pad Left",    "Y",
                                                 "Left side",     "Left stick click",
                                                 "Scroll press",  "Pressure threshold",
                                                 "Flick left",    "Flick right",
                                                 "Flick up",      "Flick down"};
const std::array<const char *, 8> ledNames = {"D-pad", "Back", "Start", "Function", "Y", "X", "B", "A"};
const std::array<const char *, 5> slotNames = {"No key", "A button", "B button", "X button", "Y button"};
bool supportsJoystickWasd(std::string_view firmware) {
    // Both 1.5 and 1.6 use schema 2. Require a known version before writing WASD.
    constexpr std::string_view suffix = "-simulator";
    if (firmware.ends_with(suffix))
        firmware.remove_suffix(suffix.size());
    std::array<unsigned, 3> version{};
    for (size_t i = 0; i < version.size(); ++i) {
        if (firmware.empty())
            return false;
        auto end = firmware.data() + firmware.size();
        auto [next, ec] = std::from_chars(firmware.data(), end, version[i]);
        if (ec != std::errc{})
            return false;
        if (i == 2)
            return next == end && version >= std::array<unsigned, 3>{1, 6, 0};
        if (next == end || *next != '.')
            return false;
        firmware.remove_prefix(next - firmware.data() + 1);
    }
    return false;
}
std::string joystickCompatibilityError(const SettingsWords &words, bool supportsWasd) {
    if (supportsWasd)
        return {};
    std::string affected;
    for (size_t slot = 0; slot < ProfileCount; ++slot) {
        if (words[profileBase(slot) + 2] < 3)
            continue;
        if (!affected.empty())
            affected += ", ";
        affected += slotNames[slot];
    }
    if (affected.empty())
        return {};
    return "WASD requires firmware 1.6.0 or later. Upgrade or select None or arrows in " + affected + ".";
}
bool keyboardUsage(uint32_t k) {
    return k == 0 || (k >= 4 && k <= 0xA4) || (k >= 0xB0 && k <= 0xDD) || (k >= 0xE0 && k <= 0xE7);
}
uint32_t settingsCrc(std::span<const uint32_t> words) {
    uint32_t crc = UINT32_MAX;
    for (auto w : words)
        for (int b = 0; b < 4; ++b) {
            crc ^= (w >> (8 * b)) & 255;
            for (int n = 0; n < 8; ++n)
                crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320u : 0);
        }
    return ~crc;
}
std::string profileName(const SettingsWords &words, size_t slot) {
    std::string result;
    for (size_t i = 0; i < 32; ++i) {
        char c = static_cast<char>((words.at(profileBase(slot) + 128 + i / 4) >> (8 * (i % 4))) & 255);
        if (!c)
            break;
        result += c;
    }
    return result;
}
void setProfileName(SettingsWords &words, size_t slot, std::string_view name) {
    if (slot >= 5 || name.empty() || name.size() > 19 ||
        std::any_of(name.begin(), name.end(), [](unsigned char c) { return c < 32 || c > 126; }))
        throw std::invalid_argument("Device name must be 1..19 printable ASCII characters");
    auto b = profileBase(slot) + 128;
    std::fill_n(words.begin() + b, 8, 0);
    for (size_t i = 0; i < name.size(); ++i)
        words[b + i / 4] |= uint32_t(static_cast<unsigned char>(name[i])) << (8 * (i % 4));
}
SettingsWords defaultSettings() {
    SettingsWords s{};
    for (size_t c = 0; c < 4; ++c) {
        s[c * 4 + 1] = 2048;
        s[c * 4 + 2] = 4095;
    }
    s[16] = 4095;
    constexpr unsigned physical[] = {1, 5, 9, 13, 14, 11, 7, 3, 2, 6, 15, 16, 0, 8, 12, 4, 10};
    for (size_t slot = 0; slot < 5; ++slot) {
        auto b = profileBase(slot);
        auto *p = s.data() + b;
        const uint32_t values[] = {slot == 4  ? 0u
                                   : slot < 2 ? 1u
                                              : 2u,
                                   slot == 4                  ? 0u
                                   : (slot == 0 || slot == 2) ? 3u
                                                              : 1u,
                                   0,
                                   512,
                                   (slot == 1 || slot == 3) ? 3u : 0u,
                                   1000,
                                   32,
                                   60,
                                   0,
                                   2048,
                                   128,
                                   100,
                                   64,
                                   slot == 0 ? 2u : 0u,
                                   10,
                                   12,
                                   100,
                                   30,
                                   500,
                                   100};
        std::copy(std::begin(values), std::end(values), p);
        for (unsigned i = 0; i < 17; ++i)
            p[32 + 4 * physical[i]] = 1u << i;
        p[32 + 4 * 2] |= 1u << 17;
        p[32 + 4 * 6] |= 1u << 18;
        p[32 + 4 * 0] |= 1u << 20;
        p[32 + 4 * 4] |= 1u << 21;
        p[32 + 4 * 8] |= 1u << 22;
        p[32 + 4 * 12] |= 1u << 23;
        p[32 + 4 * 7 + 3] = 1;
        p[32 + 4 * 3 + 3] = 2;
        p[32 + 4 * 16 + 3] = 4;
        if (slot == 0) {
            p[32 + 4 * 14 + 3] = 1;
            p[32 + 4 * 11 + 3] = 2;
        }
        for (unsigned i = 0; i < 8; ++i)
            p[120 + i] = i < 4    ? 0x0C000C
                         : i == 4 ? 0x0C0C00
                         : i == 5 ? 0x00000C
                         : i == 6 ? 0x0C0000
                                  : 0x000C00;
        setProfileName(s, slot, "EW Controller One");
    }
    const uint32_t globals[] = {0, 128, 64, 60, 90, 3500, 3300, 50};
    std::copy(std::begin(globals), std::end(globals), s.begin() + LegacyCount);
    for (auto b : {irBase(0), irBase(1)}) {
        s[b + 2] = 1;
        s[b + 3] = 45;
        s[b + 5] = 38000;
    }
    s[848] = 1;
    s[849] = 0xE0E040BFu;
    return s;
}
std::string settingName(size_t w) {
    if (w < 16) {
        const char *channels[] = {"Raw ADC0 (inverted HID Y)", "Raw ADC1 (inverted HID X)",
                                  "Left analog (ADC2)", "Right analog (ADC3)"};
        const char *fields[] = {"minimum", "centre", "maximum", "deadzone"};
        return std::string(channels[w / 4]) + " " + fields[w % 4];
    }
    if (w < 21) {
        const char *names[] = {"Pressure unloaded endpoint", "Pressure full endpoint", "Strain tare ADC",
                               "Signed strain scale", "Strain calibration flags"};
        return names[w - 16];
    }
    if (w < 32)
        return "Reserved calibration word " + std::to_string(w);
    if (w >= SettingsCount)
        return "Unknown word " + std::to_string(w);
    if (w >= irBase(0)) {
        const char *names[] = {"protocol",        "display code", "frame count", "gap",
                               "raw pulse count", "carrier",      "reserved",    "reserved"};
        auto slot = (w - irBase(0)) / IrSize, i = w - irBase(slot);
        return "IR hotkey " + std::to_string(slot + 1) + " / " +
               (i < 8 ? std::string(names[i]) : "duration " + std::to_string(i - 7));
    }
    if (w >= LegacyCount) {
        const char *names[] = {"OLED model",
                               "OLED width",
                               "OLED height",
                               "OLED address",
                               "Sleep timeout",
                               "Low battery threshold",
                               "Critical battery threshold",
                               "Motor duty cap"};
        return w < 840 ? names[w - LegacyCount] : "Reserved global word " + std::to_string(w);
    }
    size_t slot = (w - 32) / 160, rel = (w - 32) % 160;
    std::string prefix = std::string(slotNames[slot]) + " / ";
    if (rel < 20)
        return prefix + profileFields[rel].name;
    if (rel >= 32 && rel < 120) {
        const char *kinds[] = {"gamepad mask", "keyboard usage", "modifiers", "mouse buttons"};
        return prefix + inputNames[(rel - 32) / 4] + " / " + kinds[(rel - 32) % 4];
    }
    if (rel >= 120 && rel < 128)
        return prefix + "LED " + ledNames[rel - 120];
    if (rel >= 128 && rel < 136)
        return prefix + "Device name";
    return prefix + "Reserved word " + std::to_string(rel);
}
std::optional<SettingsError> validateSettings(const SettingsWords &s) {
    auto error = [](size_t w, std::string why) {
        return std::optional<SettingsError>{{w, settingName(w) + ": " + why}};
    };
    for (size_t c = 0; c < 4; ++c) {
        auto b = c * 4;
        if (!(s[b] < s[b + 1] && s[b + 1] < s[b + 2] && s[b + 2] <= 4095))
            return error(b, "require 0 <= min < centre < max <= 4095");
        if (s[b + 3] >= s[b + 1] - s[b] || s[b + 3] >= s[b + 2] - s[b + 1])
            return error(b + 3, "deadzone must be smaller than both half-ranges");
    }
    if (s[16] > 4095 || s[17] >= s[16])
        return error(16, "full must be below unloaded, both 0..4095");
    if (s[18] > 4095 || s[20] > 3 || s[20] == 2)
        return error(18, "invalid tare/flags (allowed flags: 0, 1, 3)");
    auto signedScale = std::bit_cast<int32_t>(s[19]);
    if (signedScale < -100000000 || signedScale > 100000000 || ((s[20] & 2) && !s[19]))
        return error(19, "signed scale must be within +/-100000000 and nonzero when calibrated");
    for (size_t i = 21; i < 32; ++i)
        if (s[i])
            return error(i, "reserved; must be zero");
    for (size_t slot = 0; slot < 5; ++slot) {
        size_t b = profileBase(slot);
        for (size_t i = 0; i < 20; ++i) {
            auto f = profileFields[i];
            if (s[b + i] < f.minimum || s[b + i] > f.maximum)
                return error(b + i,
                             "outside " + std::to_string(f.minimum) + ".." + std::to_string(f.maximum));
        }
        if (s[b] == 0 ? s[b + 1] != 0 : s[b + 1] == 0)
            return error(b + 1, "diagnostic requires no devices; USB/BLE require at least one");
        if (s[b + 10] >= s[b + 9])
            return error(b + 10, "hysteresis must be below threshold");
        if (s[b + 18] < s[b + 19])
            return error(b + 18, "cooldown must be at least the press duration");
        for (size_t i = 20; i < 32; ++i)
            if (s[b + i])
                return error(b + i, "reserved; must be zero");
        for (size_t i = 0; i < 22; ++i) {
            size_t o = b + 32 + 4 * i;
            if (s[o] & (1u << 19))
                return error(o, "gamepad bit 19 is reserved");
            if (!keyboardUsage(s[o + 1]))
                return error(o + 1, "unsupported Keyboard/Keypad usage");
            if (s[o + 2] > 255)
                return error(o + 2, "modifier mask must be 0..255");
            if (s[o + 3] > 7)
                return error(o + 3, "mouse mask must be 0..7");
        }
        for (size_t i = 120; i < 128; ++i)
            if (s[b + i] > 0xFFFFFF)
                return error(b + i, "RGB must be 0x000000..0xFFFFFF");
        bool ended = false;
        for (size_t i = 0; i < 32; ++i) {
            uint32_t ch = (s[b + 128 + i / 4] >> (8 * (i % 4))) & 255;
            if (!ch) {
                if (!i)
                    return error(b + 128, "name is required");
                ended = true;
            } else if (ended || i >= 19 || ch < 32 || ch > 126)
                return error(b + 128 + i / 4, "1..19 ASCII characters followed by zero padding required");
        }
        for (size_t i = 136; i < 160; ++i)
            if (s[b + i])
                return error(b + i, "reserved; must be zero");
    }
    if (s[832] > 4)
        return error(832, "unknown display");
    if (s[833] != 128)
        return error(833, "width must be 128");
    if ((s[834] != 32 && s[834] != 64) || (s[832] == 3 && s[834] != 64) || (s[832] == 4 && s[834] != 32))
        return error(834, "choose 32 or 64 pixels to match the preset");
    if (s[835] != 60 && s[835] != 61)
        return error(835, "expected 0x3C or 0x3D");
    if (s[836] > 86400)
        return error(836, "maximum 86400 seconds");
    if (s[838] < 2800)
        return error(838, "minimum 2800 mV");
    if (s[837] > 4200 || s[837] <= s[838])
        return error(837, "must be above critical and at most 4200 mV");
    if (s[839] > 100)
        return error(839, "maximum 100 percent");
    for (size_t i = 840; i < 848; ++i)
        if (s[i])
            return error(i, "must be zero");
    for (size_t i = 0; i < 2; ++i)
        if (auto e = validateIr(s, i))
            return e;
    return {};
}
std::optional<SettingsError> validateIr(const SettingsWords &s, size_t slot) {
    if (slot >= 2)
        throw std::out_of_range("Unknown IR hotkey");
    const auto b = irBase(slot);
    auto error = [&](size_t i, const char *why) {
        return SettingsError{b + i, settingName(b + i) + ": " + why};
    };
    if (s[b] > 3)
        return error(0, "unknown protocol");
    if (s[b + 2] < 1 || s[b + 2] > 4)
        return error(2, "use 1 to 4 frames");
    if (s[b + 3] < 20 || s[b + 3] > 500)
        return error(3, "use 20 to 500 ms");
    auto n = s[b + 4];
    if (s[b] == 3 ? (!(n & 1) || n > 63) : n != 0)
        return error(4, "raw requires an odd count of 1 to 63, otherwise zero");
    if (s[b + 5] < 30000 || s[b + 5] > 56000)
        return error(5, "use 30000 to 56000 Hz");
    for (size_t i = 6; i < 8; ++i)
        if (s[b + i])
            return error(i, "must be zero");
    uint32_t total = 0;
    for (size_t i = 0; i < 64; ++i) {
        auto t = s[b + 8 + i];
        if (i < n ? (t < 100 || t > 20000) : t != 0)
            return error(i + 8, "use 100 to 20000 us per duration and zero unused entries");
        total += t;
    }
    if (total > 200000)
        return error(4, "frame exceeds 200000 us");
    return {};
}
uint32_t parseIrCode(std::string_view text) {
    if (text.starts_with("0x") || text.starts_with("0X"))
        text.remove_prefix(2);
    uint32_t result{};
    auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), result, 16);
    if (text.size() > 8 || ec != std::errc{} || end != text.data() + text.size())
        throw std::invalid_argument("Enter 1 to 8 hex digits, optionally prefixed with 0x.");
    return result;
}
std::vector<uint32_t> parseEnvelope(std::string_view text) {
    std::vector<uint32_t> pulses;
    uint32_t total = 0;
    while (!text.empty()) {
        auto i = text.find_first_not_of(" ,\t\r\n;");
        if (i == text.npos)
            break;
        text.remove_prefix(i);
        uint32_t t{};
        auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), t);
        if (ec != std::errc{} || t < 100 || t > 20000)
            throw std::invalid_argument("Duration " + std::to_string(pulses.size() + 1) +
                                        " must be 100 to 20000 us.");
        text.remove_prefix(end - text.data());
        if (!text.empty() && text.find_first_of(" ,\t\r\n;") != 0)
            throw std::invalid_argument("Separate durations with commas or spaces.");
        if (pulses.size() >= 63)
            throw std::invalid_argument("Use at most 63 durations.");
        total += t;
        if (total > 200000)
            throw std::invalid_argument("Raw frame exceeds 200000 us.");
        pulses.push_back(t);
    }
    if (!(pulses.size() & 1))
        throw std::invalid_argument("Enter an odd number of durations, starting and ending with a mark.");
    return pulses;
}
std::vector<uint32_t> irEnvelope(const SettingsWords &s, size_t slot) {
    if (auto error = validateIr(s, slot))
        throw std::invalid_argument(error->message);
    auto b = irBase(slot);
    if (!s[b])
        return {};
    if (s[b] == 3)
        return {s.begin() + b + 8, s.begin() + b + 8 + s[b + 4]};
    std::vector<uint32_t> pulses = {s[b] == 1 ? 4500u : 9000u, 4500};
    for (int bit = 31; bit >= 0; --bit) {
        pulses.push_back(560);
        pulses.push_back((s[b + 1] & (1u << bit)) ? 1690 : 560);
    }
    pulses.push_back(560);
    return pulses;
}
bool identityChanged(const SettingsWords &a, const SettingsWords &b, size_t slot) {
    auto n = profileBase(slot);
    return a[n + 1] != b[n + 1] || !std::equal(a.begin() + n + 128, a.begin() + n + 136, b.begin() + n + 128);
}
namespace {
uint32_t u32(const Json &j) {
    if (!j.is_number_integer() ||
        (j.is_number_unsigned() ? j.get<uint64_t>() > UINT32_MAX
                                : j.get<int64_t>() < 0 || j.get<int64_t>() > UINT32_MAX))
        throw std::runtime_error("Expected an unsigned uint32 integer");
    return j.get<uint32_t>();
}
std::vector<uint32_t> imported(const Json &j, size_t count) {
    if (!j.is_object() || !j.contains("schema") || (u32(j.at("schema")) != 1 && u32(j.at("schema")) != 2))
        throw std::runtime_error("Unsupported settings schema");
    auto &a = j.at("words");
    if (!a.is_array() || a.size() != count || (j.contains("word_count") && u32(j.at("word_count")) != count))
        throw std::runtime_error("Incorrect settings word count");
    std::vector<uint32_t> result;
    for (auto &w : a)
        result.push_back(u32(w));
    if (settingsCrc(result) != u32(j.at("crc32")))
        throw std::runtime_error("Import CRC32 mismatch");
    return result;
}
} // namespace
Json exportSettings(const SettingsWords &words, const std::string &firmware, const std::string &uid) {
    if (auto e = validateSettings(words))
        throw std::runtime_error(e->message);
    return {{"schema", 2},    {"word_count", SettingsCount}, {"firmware", firmware},   {"uid", uid},
            {"words", words}, {"crc32", settingsCrc(words)}, {"kind", "full-settings"}};
}
Json exportProfile(const SettingsWords &words, size_t slot, const std::string &firmware) {
    if (auto e = validateSettings(words))
        throw std::runtime_error(e->message);
    auto b = profileBase(slot);
    std::vector<uint32_t> p(words.begin() + b, words.begin() + b + 160);
    return {{"schema", 2}, {"word_count", ProfileSize}, {"firmware", firmware}, {"kind", "profile"},
            {"words", p},  {"crc32", settingsCrc(p)}};
}
SettingsWords importSettings(const Json &j, SettingsWords w) {
    auto v = imported(j, u32(j.at("schema")) == 1 ? LegacyCount : SettingsCount);
    std::copy(v.begin(), v.end(), w.begin());
    if (auto e = validateSettings(w))
        throw std::runtime_error(e->message);
    return w;
}
void importProfile(SettingsWords &destination, size_t slot, const Json &j) {
    if (slot >= 5)
        throw std::runtime_error("Invalid slot");
    auto v = imported(j, 160);
    auto temp = destination;
    std::copy(v.begin(), v.end(), temp.begin() + profileBase(slot));
    if (auto e = validateSettings(temp))
        throw std::runtime_error(e->message);
    destination = temp;
}
std::string settingsResponseType(SettingsVerb v) {
    return v == SettingsVerb::Status ? "settings"
           : v == SettingsVerb::GetLive || v == SettingsVerb::GetSaved || v == SettingsVerb::GetEdit
               ? "settings_data"
               : "reply";
}
std::string settingsCommandLine(uint32_t id, const SettingsCommand &c) {
    if (!id)
        throw std::invalid_argument("Nonzero request ID required");
    std::string s = std::to_string(id) + " SETTINGS ";
    switch (c.verb) {
    case SettingsVerb::Status:
        s += "STATUS";
        break;
    case SettingsVerb::Begin:
        s += "BEGIN";
        break;
    case SettingsVerb::Abort:
        s += "ABORT";
        break;
    case SettingsVerb::Validate:
        s += "VALIDATE";
        break;
    case SettingsVerb::Defaults:
        s += "DEFAULTS";
        break;
    case SettingsVerb::CaptureStrain:
        s += "CAPTURE_STRAIN";
        break;
    case SettingsVerb::Save:
        s += "SAVE " + std::to_string(c.value);
        break;
    case SettingsVerb::Set:
        if (c.offset >= SettingsCount)
            throw std::invalid_argument("SET offset");
        s += "SET " + std::to_string(c.offset) + " " + std::to_string(c.value);
        break;
    default:
        if (c.offset >= SettingsCount || c.value < 1 || c.value > 16 || c.value > SettingsCount - c.offset)
            throw std::invalid_argument("GET bounds");
        s += "GET " +
             std::string(c.verb == SettingsVerb::GetLive    ? "LIVE"
                         : c.verb == SettingsVerb::GetSaved ? "SAVED"
                                                            : "EDIT") +
             " " + std::to_string(c.offset) + " " + std::to_string(c.value);
        break;
    }
    if (s.size() > 95)
        throw std::invalid_argument("Command too long");
    return s + '\n';
}
std::vector<std::pair<uint32_t, std::string>> gamepadTargets() {
    std::vector<std::pair<uint32_t, std::string>> out;
    const char *labels[] = {"A",
                            "B",
                            "X",
                            "Y",
                            "Left shoulder",
                            "Right shoulder",
                            "Left trigger",
                            "Right trigger",
                            "Back",
                            "Start",
                            "Left stick click",
                            "Scroll / right stick click",
                            "D-pad Up",
                            "D-pad Down",
                            "D-pad Left",
                            "D-pad Right",
                            "Function"};
    for (unsigned i = 0; i < 17; ++i)
        out.emplace_back(1u << i, "Button " + std::to_string(i + 1) + " (default " + labels[i] + ")");
    const char *rest[] = {"Select",          "Start",           "Reserved",       "Hat Up",
                          "Hat Right",       "Hat Down",        "Hat Left",       "Left stick X -",
                          "Left stick X +",  "Left stick Y -",  "Left stick Y +", "Right stick X -",
                          "Right stick X +", "Right stick Y -", "Right stick Y +"};
    for (unsigned i = 17; i < 32; ++i)
        if (i != 19)
            out.emplace_back(1u << i, rest[i - 17]);
    return out;
}
std::vector<std::pair<uint32_t, std::string>> keyboardTargets() {
    std::vector<std::pair<uint32_t, std::string>> out{{0, "Disabled"}};
    for (uint32_t k = 4; k <= 0xE7; ++k) {
        if (!keyboardUsage(k))
            continue;
        std::string n;
        if (k <= 0x1D)
            n = std::string(1, static_cast<char>('A' + k - 4));
        else if (k <= 0x26)
            n = std::to_string(k - 0x1D);
        else if (k == 0x27)
            n = "0";
        else if (k >= 0x3A && k <= 0x45)
            n = "F" + std::to_string(k - 0x39);
        else if (k >= 0x68 && k <= 0x73)
            n = "F" + std::to_string(k - 0x68 + 13);
        // USB HID Usage Tables, Keyboard/Keypad page 0x07 (not Consumer page).
        else if (k >= 0x74 && k <= 0x86) {
            const char *labels[] = {"Execute",
                                    "Help",
                                    "Menu",
                                    "Select",
                                    "Stop",
                                    "Again",
                                    "Undo",
                                    "Cut",
                                    "Copy",
                                    "Paste",
                                    "Find",
                                    "Keyboard Mute",
                                    "Keyboard Volume Up",
                                    "Keyboard Volume Down",
                                    "Locking Caps Lock",
                                    "Locking Num Lock",
                                    "Locking Scroll Lock",
                                    "Keypad Comma",
                                    "Keypad Equal (AS/400)"};
            n = labels[k - 0x74];
        } else if (k >= 0x87 && k <= 0x8F)
            n = "International " + std::to_string(k - 0x86);
        else if (k >= 0x90 && k <= 0x98)
            n = "Language " + std::to_string(k - 0x8F);
        else if (k >= 0x99 && k <= 0xA4) {
            const char *labels[] = {"Alternate Erase",
                                    "SysReq / Attention",
                                    "Cancel",
                                    "Clear",
                                    "Prior",
                                    "Return",
                                    "Separator",
                                    "Out",
                                    "Oper",
                                    "Clear / Again",
                                    "CrSel / Props",
                                    "ExSel"};
            n = labels[k - 0x99];
        } else if (k >= 0xB0 && k <= 0xDD) {
            const char *labels[] = {"Keypad 00",
                                    "Keypad 000",
                                    "Thousands Separator",
                                    "Decimal Separator",
                                    "Currency Unit",
                                    "Currency Sub-unit",
                                    "Keypad (",
                                    "Keypad )",
                                    "Keypad {",
                                    "Keypad }",
                                    "Keypad Tab",
                                    "Keypad Backspace",
                                    "Keypad A",
                                    "Keypad B",
                                    "Keypad C",
                                    "Keypad D",
                                    "Keypad E",
                                    "Keypad F",
                                    "Keypad XOR",
                                    "Keypad ^",
                                    "Keypad %",
                                    "Keypad <",
                                    "Keypad >",
                                    "Keypad &",
                                    "Keypad &&",
                                    "Keypad |",
                                    "Keypad ||",
                                    "Keypad :",
                                    "Keypad #",
                                    "Keypad Space",
                                    "Keypad @",
                                    "Keypad !",
                                    "Keypad Memory Store",
                                    "Keypad Memory Recall",
                                    "Keypad Memory Clear",
                                    "Keypad Memory Add",
                                    "Keypad Memory Subtract",
                                    "Keypad Memory Multiply",
                                    "Keypad Memory Divide",
                                    "Keypad +/-",
                                    "Keypad Clear",
                                    "Keypad Clear Entry",
                                    "Keypad Binary",
                                    "Keypad Octal",
                                    "Keypad Decimal",
                                    "Keypad Hexadecimal"};
            n = labels[k - 0xB0];
        } else {
            static const std::map<uint32_t, const char *> names = {
                {0x28, "Enter"},          {0x29, "Escape"},
                {0x2A, "Backspace"},      {0x2B, "Tab"},
                {0x2C, "Space"},          {0x2D, "Minus"},
                {0x2E, "Equals"},         {0x2F, "Left bracket"},
                {0x30, "Right bracket"},  {0x31, "Backslash"},
                {0x32, "Non-US hash"},    {0x33, "Semicolon"},
                {0x34, "Quote"},          {0x35, "Grave"},
                {0x36, "Comma"},          {0x37, "Period"},
                {0x38, "Slash"},          {0x39, "Caps Lock"},
                {0x46, "Print Screen"},   {0x47, "Scroll Lock"},
                {0x48, "Pause"},          {0x49, "Insert"},
                {0x4A, "Home"},           {0x4B, "Page Up"},
                {0x4C, "Delete"},         {0x4D, "End"},
                {0x4E, "Page Down"},      {0x4F, "Right arrow"},
                {0x50, "Left arrow"},     {0x51, "Down arrow"},
                {0x52, "Up arrow"},       {0x53, "Num Lock"},
                {0x54, "Keypad /"},       {0x55, "Keypad *"},
                {0x56, "Keypad -"},       {0x57, "Keypad +"},
                {0x58, "Keypad Enter"},   {0x62, "Keypad 0"},
                {0x63, "Keypad decimal"}, {0x64, "Non-US backslash"},
                {0x65, "Application"},    {0x66, "Power"},
                {0x67, "Keypad ="},       {0xE0, "Left Ctrl"},
                {0xE1, "Left Shift"},     {0xE2, "Left Alt"},
                {0xE3, "Left GUI"},       {0xE4, "Right Ctrl"},
                {0xE5, "Right Shift"},    {0xE6, "Right Alt"},
                {0xE7, "Right GUI"}};
            auto it = names.find(k);
            if (it != names.end())
                n = it->second;
            else if (k >= 0x59 && k <= 0x61)
                n = "Keypad " + std::to_string(k - 0x58);
            else
                n = "Keyboard/Keypad usage";
        }
        std::ostringstream s;
        s << n << " (0x" << std::hex << std::uppercase << std::setw(2) << std::setfill('0') << k << ")";
        out.emplace_back(k, s.str());
    }
    return out;
}
} // namespace ew
