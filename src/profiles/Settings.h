#pragma once
#include "protocol/Protocol.h"
#include <span>

namespace ew {
constexpr size_t SettingsCount = 832, CalibrationCount = 32, ProfileCount = 5, ProfileSize = 160;
using SettingsWords = std::array<uint32_t, SettingsCount>;
constexpr size_t profileBase(size_t slot) {
    return CalibrationCount + slot * ProfileSize;
}
struct SettingField {
    const char *name;
    uint32_t minimum, maximum;
    const char *units;
};
extern const std::array<SettingField, 20> profileFields;
extern const std::array<const char *, 22> inputNames;
extern const std::array<const char *, 8> ledNames;
extern const std::array<const char *, 5> slotNames;
struct SettingsError {
    size_t word;
    std::string message;
};
SettingsWords defaultSettings();
std::optional<SettingsError> validateSettings(const SettingsWords &words);
uint32_t settingsCrc(std::span<const uint32_t> words);
std::string profileName(const SettingsWords &words, size_t slot);
void setProfileName(SettingsWords &words, size_t slot, std::string_view name);
std::string settingName(size_t word);
bool keyboardUsage(uint32_t usage);
std::vector<std::pair<uint32_t, std::string>> keyboardTargets();
std::vector<std::pair<uint32_t, std::string>> gamepadTargets();
bool identityChanged(const SettingsWords &a, const SettingsWords &b, size_t slot);
Json exportSettings(const SettingsWords &words, const std::string &firmware, const std::string &uid);
Json exportProfile(const SettingsWords &words, size_t slot, const std::string &firmware);
SettingsWords importSettings(const Json &data);
void importProfile(SettingsWords &destination, size_t slot, const Json &data);
enum class SettingsVerb {
    Status,
    GetLive,
    GetSaved,
    GetEdit,
    Begin,
    Set,
    Validate,
    Defaults,
    CaptureStrain,
    Save,
    Abort
};
struct SettingsCommand {
    SettingsVerb verb;
    uint32_t offset = 0, value = 0;
};
std::string settingsCommandLine(uint32_t id, const SettingsCommand &command);
std::string settingsResponseType(SettingsVerb verb);
struct SettingsDraft {
    SettingsWords words = defaultSettings();
    uint64_t revision = 0;
    bool dirty = false;
    std::string uid;
    void set(size_t offset, uint32_t value) {
        if (words.at(offset) != value) {
            words[offset] = value;
            changed();
        }
    }
    void changed() {
        ++revision;
        dirty = true;
    }
};
} // namespace ew
