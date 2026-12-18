#include "profiles/Transfer.h"
#include "simulator/Simulator.h"
#include "flash/Flash.h"
#include <iostream>
#include <fstream>
#include <set>
#include <bit>
using namespace ew;
static int checks = 0;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        ++checks;                                                                                            \
        if (!(x))                                                                                            \
            throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) + " " #x);       \
    } while (false)
template <class F> void rejects(F f) {
    bool rejected = false;
    try {
        f();
    } catch (...) {
        rejected = true;
    }
    CHECK(rejected);
}
struct Rig {
    Session session;
    Simulator simulator;
    SettingsTransfer transfer;
    Millis now = 10000;
    std::vector<std::string> commands;
    Rig() {
        simulator.open(L"");
        session.open("SIM-TEST", now);
        session.opened(now);
        for (int i = 0; i < 100; ++i)
            step();
        CHECK(session.view.profilesSupported);
    }
    void step() {
        now += 5;
        session.tick(now);
        transfer.tick(session, now);
        if (auto cmd = session.takeWrite()) {
            commands.push_back(*cmd);
            simulator.write(*cmd, now);
        }
        session.feed(simulator.read(now), now);
    }
    void finish() {
        for (int i = 0; i < 20000 && transfer.view.busy; ++i)
            step();
        CHECK(!transfer.view.busy);
    }
    void load() {
        CHECK(transfer.load(session));
        finish();
        CHECK(transfer.view.error.empty());
        CHECK(transfer.view.loaded);
    }
    size_t count(std::string token) {
        return std::count_if(commands.begin(), commands.end(),
                             [&](const auto &c) { return c.find(token) != std::string::npos; });
    }
};
void schema() {
    auto defaults = defaultSettings();
    CHECK(!validateSettings(defaults));
    auto j = exportSettings(defaults, "1.5.0", "ORACLE");
    std::filesystem::create_directories("test-artifacts");
    std::ofstream("test-artifacts/default-settings.json") << j.dump(2);
    CHECK(importSettings(j) == defaults);
    CHECK(settingsCrc(defaults) != 0);
    for (size_t slot = 0; slot < 5; ++slot) {
        auto b = profileBase(slot);
        CHECK(b == 32 + 160 * slot);
        CHECK(profileName(defaults, slot) == "EW Controller One");
        CHECK(defaults[b + 1] == (slot == 4 ? 0u : slot == 0 || slot == 2 ? 3u : 1u));
        CHECK(defaults[b + 32 + 7 * 4] & 64);
        CHECK(defaults[b + 32 + 3 * 4] & 128);
        CHECK(defaults[b + 32 + 7 * 4 + 3] == 1);
        CHECK(defaults[b + 32 + 3 * 4 + 3] == 2);
        CHECK(defaults[b + 124] == 0x0C0C00);
        CHECK(defaults[b + 125] == 0x00000C);
        CHECK(defaults[b + 126] == 0x0C0000);
        CHECK(defaults[b + 127] == 0x000C00);
        for (size_t i = 0; i < 20; ++i) {
            auto invalid = defaults;
            invalid[b + i] = profileFields[i].maximum + 1;
            auto e = validateSettings(invalid);
            CHECK(e && e->word == b + i);
        }
        for (size_t i = 20; i < 32; ++i) {
            auto invalid = defaults;
            invalid[b + i] = 1;
            CHECK(validateSettings(invalid)->word == b + i);
        }
        for (size_t i = 136; i < 160; ++i) {
            auto invalid = defaults;
            invalid[b + i] = 1;
            CHECK(validateSettings(invalid)->word == b + i);
        }
        auto copy = defaults;
        setProfileName(copy, slot, "1234567890123456789");
        CHECK(profileName(copy, slot) == "1234567890123456789");
        CHECK((copy[b + 132] >> 24) == 0);
        CHECK(copy[b + 133] == 0);
        CHECK(identityChanged(copy, defaults, slot));
        setProfileName(copy, slot, "A");
        CHECK(copy[b + 128] == 65 && copy[b + 129] == 0);
        rejects([&] { setProfileName(copy, slot, "12345678901234567890"); });
        rejects([&] { setProfileName(copy, slot, ""); });
        rejects([&] { setProfileName(copy, slot, "\x7f"); });
    }
    for (size_t i = 21; i < 32; ++i) {
        auto c = defaults;
        c[i] = 1;
        CHECK(validateSettings(c)->word == i);
    }
    auto c = defaults;
    c[19] = std::bit_cast<uint32_t>(int32_t(-7812));
    c[18] = 2100;
    c[20] = 3;
    CHECK(!validateSettings(c));
    CHECK(importSettings(exportSettings(c, "1.5.0", "x")) == c);
    CHECK(!identityChanged(c, defaults, 0));
    auto p = exportProfile(defaults, 3, "1.5.0");
    importProfile(c, 0, p);
    CHECK(c[18] == 2100 && std::bit_cast<int32_t>(c[19]) == -7812);
    CHECK(std::equal(c.begin() + 32, c.begin() + 192, defaults.begin() + 512));
    for (auto invalid : {Json(-1), Json(4294967296ULL), Json(1.0), Json(true), Json("1")}) {
        auto d = j;
        d["words"][0] = invalid;
        rejects([&] { importSettings(d); });
    }
    for (auto key : {"schema", "crc32"}) {
        auto d = j;
        d[key] = 3;
        rejects([&] { importSettings(d); });
    }
    auto d = j;
    d["words"].erase(d["words"].begin());
    rejects([&] { importSettings(d); });
    d = j;
    d["words"][21] = 1;
    auto v = d["words"].get<SettingsWords>();
    d["crc32"] = settingsCrc(v);
    rejects([&] { importSettings(d); });
    for (auto word : {size_t(0), size_t(3), size_t(16), size_t(18), size_t(20)}) {
        auto bad = defaults;
        bad[word] = UINT32_MAX;
        CHECK(validateSettings(bad));
    }
    for (size_t i = 0; i < 22; ++i) {
        auto bad = defaults;
        size_t b = 32 + 32 + 4 * i;
        bad[b] = 1u << 19;
        CHECK(validateSettings(bad)->word == b);
        bad = defaults;
        bad[b + 1] = 0xA5;
        CHECK(validateSettings(bad)->word == b + 1);
        bad = defaults;
        bad[b + 2] = 256;
        CHECK(validateSettings(bad)->word == b + 2);
        bad = defaults;
        bad[b + 3] = 8;
        CHECK(validateSettings(bad)->word == b + 3);
    }
    CHECK(std::string(inputNames[3]) == "Right trigger" && std::string(buttonLabels[3]) == "Right trigger");
    CHECK(std::string(inputNames[7]) == "Left trigger" && std::string(buttonLabels[7]) == "Left trigger");
    auto keys = keyboardTargets();
    std::set<uint32_t> usages;
    for (auto &[key, label] : keys) {
        CHECK(keyboardUsage(key));
        CHECK(!label.empty());
        CHECK(usages.insert(key).second);
    }
    for (uint32_t i = 0; i < 256; ++i)
        CHECK(usages.contains(i) == keyboardUsage(i));
    auto targets = gamepadTargets();
    CHECK(targets.size() == 31);
    uint32_t mask = 0;
    for (auto &[bit, label] : targets) {
        CHECK(!(mask & bit));
        mask |= bit;
    }
    CHECK(mask == ~(1u << 19));
    CHECK(settingsCommandLine(UINT32_MAX, {SettingsVerb::Set, 991, UINT32_MAX}).size() <= 96);
    rejects([] { settingsCommandLine(1, {SettingsVerb::GetSaved, 991, 2}); });
    rejects([] { settingsCommandLine(1, {SettingsVerb::GetSaved, 0, 17}); });
    std::vector<uint8_t> image(480 * 1024, 0);
    image[2] = 3;
    image[3] = 0x20;
    image[4] = 9;
    image[7] = 8;
    validateVectors(image);
    image.push_back(0);
    rejects([&] { validateVectors(image); });
}
void boardSettings() {
    auto base = defaultSettings();
    CHECK(irBase(0) == 848 && irBase(1) == 920);
    auto checkBad = [&](size_t index, uint32_t value) {
        auto bad = base;
        bad[index] = value;
        auto e = validateSettings(bad);
        CHECK(e && e->word == index);
    };
    checkBad(832, 5);
    checkBad(833, 64);
    checkBad(834, 48);
    checkBad(835, 62);
    checkBad(836, 86401);
    checkBad(837, 3300);
    checkBad(837, 4201);
    checkBad(838, 2799);
    checkBad(839, 101);
    for (size_t i = 840; i < 848; ++i)
        checkBad(i, 1);
    auto settings = base;
    settings[832] = 4;
    CHECK(validateSettings(settings)->word == 834);
    settings[834] = 32;
    settings[835] = 61;
    settings[836] = 86400;
    settings[837] = 4200;
    settings[838] = 2800;
    settings[839] = 0;
    CHECK(!validateSettings(settings));
    settings[832] = 3;
    CHECK(validateSettings(settings)->word == 834);
    settings[832] = 2;
    CHECK(parseIrCode("0xE0E040BF") == base[849]);
    CHECK(parseIrCode("ffffffff") == UINT32_MAX);
    for (auto invalid : {"", "0x", "-1", "1G", "100000000", "123xyz"})
        rejects([&] { parseIrCode(invalid); });
    for (auto invalid : {"", "560, 560", "0", "99", "20001", "1e3", "560ms"})
        rejects([&] { parseEnvelope(invalid); });
    CHECK(parseEnvelope("100  560,\r\n20000").size() == 3);
    auto pulses = irEnvelope(base, 0);
    CHECK(pulses.size() == 67 && pulses[0] == 4500 && pulses[1] == 4500 && pulses.back() == 560);
    CHECK(irEnvelope(base, 1).empty());
    settings[848] = 2;
    settings[849] = 0x80000000;
    pulses = irEnvelope(settings, 0);
    CHECK(pulses[0] == 9000 && pulses[3] == 1690 && pulses[5] == 560 && pulses[65] == 560);
    for (auto b : {irBase(0), irBase(1)}) {
        checkBad(b, 4);
        checkBad(b + 2, 0);
        checkBad(b + 2, 5);
        checkBad(b + 3, 19);
        checkBad(b + 3, 501);
        checkBad(b + 4, 1);
        checkBad(b + 5, 29999);
        checkBad(b + 5, 56001);
        for (size_t i = 6; i < 72; ++i)
            checkBad(b + i, 1);
        auto raw = base;
        raw[b] = 3;
        raw[b + 2] = 4;
        raw[b + 3] = 500;
        raw[b + 5] = 56000;
        CHECK(validateIr(raw, (b - 848) / 72)->word == b + 4);
        raw[b + 4] = 63;
        std::fill_n(raw.begin() + b + 8, 63, 100);
        CHECK(!validateSettings(raw));
        raw[b + 4] = 64;
        CHECK(validateSettings(raw)->word == b + 4);
        raw[b + 4] = 63;
        raw[b + 71] = 100;
        CHECK(validateSettings(raw)->word == b + 71);
        raw[b + 71] = 0;
        raw[b + 8] = 20001;
        CHECK(validateSettings(raw)->word == b + 8);
        std::fill_n(raw.begin() + b + 8, 10, 20000);
        CHECK(validateSettings(raw)->word == b + 4);
        raw[b + 8] = 14700;
        CHECK(!validateSettings(raw));
    }
    auto legacy = exportSettings(base, "1.4.0", "LEGACY");
    legacy["schema"] = 1;
    legacy.erase("word_count");
    legacy["words"] = std::vector<uint32_t>(base.begin(), base.begin() + 832);
    legacy["crc32"] = settingsCrc(std::span(base).first(832));
    CHECK(importSettings(legacy) == base);
    auto draft = settings;
    draft[37] = 1700;
    CHECK(importSettings(legacy, draft) == settings);
    legacy["word_count"] = 992;
    rejects([&] { importSettings(legacy); });
    legacy["word_count"] = 832;
    legacy["words"][37] = 1400;
    rejects([&] { importSettings(legacy); });
    auto profile = exportProfile(base, 0, "1.4.0");
    profile["schema"] = 1;
    importProfile(draft, 0, profile);
    CHECK(draft == settings);

    Rig rig;
    SettingsDraft offline;
    offline.set(839, 70);
    offline.changed(irBase(0), IrSize);
    offline.mergeUntouched(settings);
    CHECK(offline.words[832] == 2 && offline.words[839] == 70 && offline.words[848] == 1);
    offline.adopt(settings, "PCB");
    CHECK(!offline.dirty && offline.edited.none() && offline.uid == "PCB");
    rig.simulator.migrateLegacy();
    rig.load();
    CHECK(rig.transfer.view.status["migrated"] == true && rig.transfer.view.status["persisted"] == true);
    CHECK(rig.count("SETTINGS SAVE ") == 0);
    CHECK(rig.transfer.save(rig.session, base));
    rig.finish();
    CHECK(rig.transfer.view.error.empty() && rig.transfer.view.status["migrated"] == false);
    CHECK(rig.transfer.view.status["generation"] == 1 &&
          rig.transfer.view.status["restart_required"] == false);
    CHECK(rig.count("SETTINGS SET ") == 0);
    CHECK(rig.transfer.save(rig.session, base));
    rig.finish();
    CHECK(rig.transfer.view.status["generation"] == 1);
    settings[920] = 3;
    settings[924] = 63;
    std::fill_n(settings.begin() + 928, 63, 100);
    CHECK(rig.transfer.save(rig.session, settings));
    rig.finish();
    CHECK(rig.transfer.view.error.empty() && rig.transfer.view.saved == settings);
    CHECK(rig.transfer.view.live == base && rig.transfer.view.status["restart_required"] == true);
    CHECK(rig.count("SETTINGS SET 990 100") == 1);
}
void joystickKeyboard() {
    CHECK(!supportsJoystickWasd("1.5.7"));
    CHECK(!supportsJoystickWasd(""));
    CHECK(!supportsJoystickWasd("unknown"));
    CHECK(!supportsJoystickWasd("1.6"));
    CHECK(supportsJoystickWasd("1.6.0"));
    CHECK(supportsJoystickWasd("1.10.0"));
    CHECK(supportsJoystickWasd("2.0.0"));
    Rig rig;
    rig.load();
    const auto factory = rig.transfer.view.saved;
    auto expected = factory;
    for (size_t slot = 0; slot < ProfileCount; ++slot) {
        const auto b = profileBase(slot);
        CHECK(expected[b + 2] == 0 && expected[b + 3] == 512);
        auto bad = factory;
        bad[b + 2] = 5;
        CHECK(!rig.transfer.save(rig.session, bad));
        CHECK(rig.transfer.view.badWord == b + 2);
        for (auto threshold : {0u, 1u, 2047u, 2048u}) {
            bad[b + 2] = 4;
            bad[b + 3] = threshold;
            CHECK(validateSettings(bad).has_value() == (threshold == 0 || threshold == 2048));
        }
    }
    CHECK(rig.count("SETTINGS BEGIN") == 0);
    for (auto mode : {1u, 2u, 3u, 4u, 0u}) {
        auto previous = expected;
        for (size_t slot = 0; slot < ProfileCount; ++slot) {
            auto b = profileBase(slot);
            expected[b + 2] = mode;
            CHECK(!identityChanged(previous, expected, slot));
            auto copy = previous;
            auto profile = exportProfile(expected, slot, "1.6.0");
            importProfile(copy, slot, profile);
            auto onlyMode = previous;
            onlyMode[b + 2] = mode;
            CHECK(copy == onlyMode);
        }
        CHECK(importSettings(exportSettings(expected, "1.6.0", "SIM")) == expected);
        auto sets = rig.count("SETTINGS SET ");
        CHECK(rig.transfer.save(rig.session, expected));
        rig.finish();
        CHECK(rig.transfer.view.error.empty());
        CHECK(rig.count("SETTINGS SET ") == sets + ProfileCount);
        CHECK(rig.transfer.view.saved == expected && rig.transfer.view.live == previous);
        rig.simulator.fault(Fault::Reboot);
        for (int i = 0; i < 100; ++i)
            rig.step();
        rig.load();
        CHECK(rig.transfer.view.live == expected && rig.transfer.view.saved == expected);
        CHECK(!rig.transfer.view.status.at("restart_required").get<bool>());
    }
    // Schema and count stay the same even on targets that cannot store WASD.
    auto wasd = factory;
    wasd[profileBase(2) + 2] = 3;
    wasd[profileBase(4) + 2] = 4;
    for (auto firmware : {"1.5.7", "", "unknown"}) {
        rig.session.view.firmware = firmware;
        auto before = rig.commands.size();
        CHECK(!rig.transfer.save(rig.session, wasd));
        CHECK(rig.transfer.view.error.find("B button") != std::string::npos);
        CHECK(rig.transfer.view.error.find("Y button") != std::string::npos);
        CHECK(rig.commands.size() == before);
        CHECK(rig.transfer.save(rig.session, factory, true));
        rig.finish();
        CHECK(rig.transfer.view.error.empty());
    }
    rig.session.view.firmware = "1.10.0";
    CHECK(rig.transfer.save(rig.session, wasd, true));
    rig.finish();
    CHECK(rig.transfer.view.error.empty() && rig.transfer.view.saved == factory);
}
void parser() {
    Json status = {{"type", "settings"},
                   {"v", 1},
                   {"id", 42},
                   {"ok", true},
                   {"schema", 1},
                   {"words", 832},
                   {"generation", UINT32_MAX},
                   {"persisted", true},
                   {"editing", false},
                   {"saved_crc", UINT32_MAX},
                   {"edit_crc", 0},
                   {"active_slot", 4},
                   {"restart_required", true},
                   {"extra", 123}};
    std::string error;
    CHECK(parseMessage(status.dump(), error));
    for (auto key : {"schema", "words", "generation", "saved_crc", "edit_crc", "active_slot"}) {
        auto bad = status;
        bad[key] = -1;
        CHECK(!parseMessage(bad.dump(), error));
        bad[key] = 1.5;
        CHECK(!parseMessage(bad.dump(), error));
    }
    for (auto key : {"persisted", "editing", "restart_required"}) {
        auto bad = status;
        bad[key] = 1;
        CHECK(!parseMessage(bad.dump(), error));
    }
    status["words"] = 992;
    status["schema"] = 2;
    status["migrated"] = true;
    CHECK(parseMessage(status.dump(), error));
    auto invalid = status;
    invalid["migrated"] = 1;
    CHECK(!parseMessage(invalid.dump(), error));
    auto report = nominalReport();
    report["future"] = "";
    report["future"] = std::string(2047 - report.dump().size(), 'x');
    auto wire = report.dump() + "\r\n";
    CHECK(wire.size() == 2049);
    LineDecoder reportDecoder;
    int seen = 0;
    for (char c : wire)
        reportDecoder.feed(std::string_view(&c, 1), [&](std::string_view s) {
            CHECK(parseMessage(s, error));
            ++seen;
        });
    CHECK(seen == 1);
    for (auto key : {"power_state", "battery_percent", "wake_reason", "ir_ready", "oled_active", "ir_frames",
                     "haptic_ccr", "haptic_pins"}) {
        auto bad = report;
        bad[key] = -1;
        CHECK(!parseMessage(bad.dump(), error));
        CHECK(csvHeader().find(key) != std::string::npos);
        report.erase(key);
    }
    CHECK(parseMessage(report.dump(), error));
    auto csv = csvRow(report, "UTC");
    CHECK(std::count(csv.begin(), csv.end(), ',') == std::ssize(csvColumns()));
    Json data = {{"type", "settings_data"}, {"v", 1}, {"id", 42}, {"ok", true}, {"offset", 976},
                 {"data", Json::array()}};
    for (int i = 0; i < 16; ++i)
        data["data"].push_back(UINT32_MAX);
    CHECK(parseMessage(data.dump(), error));
    for (auto badval : {Json(-1), Json(true), Json(4294967296ULL), Json(1.5)}) {
        auto bad = data;
        bad["data"][0] = badval;
        CHECK(!parseMessage(bad.dump(), error));
    }
    data["offset"] = 977;
    CHECK(!parseMessage(data.dump(), error));
    data["offset"] = 976;
    data["data"].push_back(1);
    CHECK(!parseMessage(data.dump(), error));
    auto line = status.dump() + "\n";
    for (size_t split = 0; split <= line.size(); ++split) {
        LineDecoder decoder;
        int n = 0;
        auto cb = [&](std::string_view s) {
            CHECK(parseMessage(s, error));
            ++n;
        };
        decoder.feed(std::string_view(line).substr(0, split), cb);
        decoder.feed(std::string_view(line).substr(split), cb);
        CHECK(n == 1);
    }
}
void transactions() {
    Rig rig;
    rig.simulator.fault(Fault::Fragmented);
    rig.load();
    CHECK(!rig.transfer.view.status["persisted"].get<bool>());
    CHECK(rig.transfer.view.saved == defaultSettings());
    CHECK(rig.count("GET SAVED") == 62);
    CHECK(rig.count("GET LIVE") == 62);
    CHECK(rig.session.view.interval == 50);
    auto desired = rig.transfer.view.saved;
    desired[32 + 5] = 1250;
    desired[32 + 120] = 0x123456;
    desired[32 + 32 + 4] = 0xF0000000;
    desired[32 + 32 + 5] = 4;
    desired[32 + 32 + 6] = 0xA5;
    desired[32 + 32 + 7] = 7;
    rig.simulator.fault(Fault::None);
    CHECK(rig.transfer.save(rig.session, desired));
    rig.finish();
    CHECK(rig.transfer.view.error.empty());
    CHECK(rig.transfer.view.saved == desired);
    CHECK(rig.transfer.view.live == defaultSettings());
    CHECK(rig.transfer.view.status["restart_required"] == true);
    CHECK(rig.transfer.view.status["generation"] == 1);
    CHECK(rig.session.view.interval == 50);
    CHECK(rig.count("SETTINGS SAVE ") == 1);
    CHECK(rig.transfer.save(rig.session, desired));
    rig.finish();
    CHECK(rig.transfer.view.status["generation"] == 1);
    CHECK(rig.transfer.view.error.empty());
    desired[32 + 5] = 1400;
    rig.simulator.fault(Fault::LostSaveReply);
    auto before = rig.now;
    CHECK(rig.transfer.save(rig.session, desired));
    rig.finish();
    CHECK(rig.now - before >= 10000);
    CHECK(rig.transfer.view.error.empty());
    CHECK(!rig.transfer.view.uncertain);
    CHECK(rig.transfer.view.saved == desired);
    CHECK(rig.transfer.view.status["generation"] == 2);
    CHECK(rig.count("SETTINGS SAVE ") == 3);
    auto baseline = desired;
    desired[32 + 5] = 1500;
    rig.simulator.fault(Fault::EditMismatch);
    CHECK(rig.transfer.save(rig.session, desired));
    rig.finish();
    CHECK(rig.transfer.view.error.find("EDIT readback") != std::string::npos);
    CHECK(rig.count("SETTINGS SAVE ") == 3);
    CHECK(rig.count("SETTINGS ABORT") > 0);
    CHECK(rig.session.view.interval == 50);
    rig.simulator.fault(Fault::FlashFailure);
    CHECK(rig.transfer.save(rig.session, desired));
    rig.finish();
    CHECK(rig.transfer.view.error.find("settings_flash") != std::string::npos);
    CHECK(!rig.transfer.view.uncertain);
    rig.simulator.fault(Fault::None);
    rig.load();
    CHECK(rig.transfer.view.saved == baseline);
    CHECK(rig.transfer.save(rig.session, desired));
    auto previous = rig.count("SETTINGS SET 37 1500");
    for (int i = 0; i < 2000 && rig.count("SETTINGS SET 37 1500") == previous; ++i)
        rig.step();
    CHECK(rig.count("SETTINGS SET 37 1500") == previous + 1);
    rig.transfer.cancel();
    rig.finish();
    CHECK(rig.transfer.view.error.find("Cancelled") != std::string::npos);
    rig.load();
    CHECK(rig.transfer.view.saved == baseline);
    CHECK(rig.transfer.save(rig.session, desired, true));
    rig.finish();
    CHECK(rig.transfer.view.error.empty());
    rig.load();
    CHECK(rig.transfer.view.saved == baseline);
    CHECK(rig.transfer.capture(rig.session));
    rig.finish();
    CHECK(rig.transfer.view.captureRevision == 1);
    CHECK(rig.transfer.view.error.empty());
    CHECK(rig.transfer.view.captured[2] == 0);
    CHECK(rig.transfer.save(rig.session, desired));
    for (int i = 0; i < 20; ++i)
        rig.step();
    rig.session.fail("unplug");
    rig.transfer.tick(rig.session, rig.now);
    CHECK(!rig.transfer.view.busy && !rig.transfer.view.loaded);
    CHECK(rig.transfer.view.error.find("interrupted") != std::string::npos);
    Rig cancel;
    cancel.load();
    auto proposed = cancel.transfer.view.saved;
    proposed[37] = 1300;
    CHECK(cancel.transfer.save(cancel.session, proposed));
    cancel.transfer.cancel();
    cancel.finish();
    CHECK(cancel.count("SETTINGS SAVE") == 0);
    CHECK(cancel.session.view.interval == 50);
    Rig corrupt;
    corrupt.load();
    auto target = corrupt.transfer.view.saved;
    target[37] = 1700;
    corrupt.simulator.fault(Fault::SavedMismatch);
    CHECK(corrupt.transfer.save(corrupt.session, target));
    corrupt.finish();
    CHECK(corrupt.transfer.view.uncertain);
    CHECK(corrupt.transfer.view.error.find("CRC mismatch") != std::string::npos);
    CHECK(!corrupt.transfer.save(corrupt.session, target));
    corrupt.simulator.fault(Fault::None);
    corrupt.load();
    CHECK(!corrupt.transfer.view.uncertain && corrupt.transfer.view.saved == target);
    Rig unplug;
    unplug.load();
    target = unplug.transfer.view.saved;
    target[37] = 1900;
    unplug.simulator.fault(Fault::LostSaveReply);
    CHECK(unplug.transfer.save(unplug.session, target));
    for (int i = 0; i < 2000 && !unplug.count("SETTINGS SAVE "); ++i)
        unplug.step();
    CHECK(unplug.count("SETTINGS SAVE ") == 1);
    unplug.session.fail("unplug after commit");
    unplug.transfer.tick(unplug.session, unplug.now);
    CHECK(unplug.transfer.view.uncertain && !unplug.transfer.view.busy);
    unplug.simulator.close();
    unplug.simulator.fault(Fault::None);
    unplug.simulator.open(L"");
    unplug.session.open("SIM-TEST", unplug.now);
    unplug.session.opened(unplug.now);
    for (int i = 0; i < 100; ++i)
        unplug.step();
    unplug.load();
    CHECK(!unplug.transfer.view.uncertain && unplug.transfer.view.saved == target);
    CHECK(unplug.count("SETTINGS SAVE ") == 1);
    Rig wrong;
    wrong.load();
    CHECK(wrong.session.requestSettings({SettingsVerb::Status}, wrong.now));
    auto id = wrong.session.pendingId();
    wrong.session.takeWrite();
    wrong.session.feed(Json{{"type", "reply"}, {"v", 1}, {"id", id}, {"ok", true}, {"result", "ok"}}.dump() +
                           "\n",
                       wrong.now);
    CHECK(wrong.session.view.pending);
    wrong.session.feed(Json{{"type", "reply"},
                            {"v", 1},
                            {"id", id},
                            {"ok", false},
                            {"result", "settings_range"},
                            {"bad_word", 37}}
                               .dump() +
                           "\n",
                       wrong.now);
    CHECK(!wrong.session.view.pending);
    CHECK(wrong.session.completion(id)->data["bad_word"] == 37);
}
int main() {
    try {
        schema();
        boardSettings();
        joystickKeyboard();
        parser();
        transactions();
        std::cout << checks << " profile checks passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
