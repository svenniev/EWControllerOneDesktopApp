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
    auto j = exportSettings(defaults, "1.4.0", "ORACLE");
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
    CHECK(importSettings(exportSettings(c, "1.4.0", "x")) == c);
    CHECK(!identityChanged(c, defaults, 0));
    auto p = exportProfile(defaults, 3, "1.4.0");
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
        d[key] = 2;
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
    CHECK(settingsCommandLine(UINT32_MAX, {SettingsVerb::Set, 831, UINT32_MAX}).size() <= 96);
    rejects([] { settingsCommandLine(1, {SettingsVerb::GetSaved, 831, 2}); });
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
    Json data = {{"type", "settings_data"}, {"v", 1}, {"id", 42}, {"ok", true}, {"offset", 816},
                 {"data", Json::array()}};
    for (int i = 0; i < 16; ++i)
        data["data"].push_back(UINT32_MAX);
    CHECK(parseMessage(data.dump(), error));
    for (auto badval : {Json(-1), Json(true), Json(4294967296ULL), Json(1.5)}) {
        auto bad = data;
        bad["data"][0] = badval;
        CHECK(!parseMessage(bad.dump(), error));
    }
    data["offset"] = 817;
    CHECK(!parseMessage(data.dump(), error));
    data["offset"] = 816;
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
    CHECK(rig.count("GET SAVED") == 52);
    CHECK(rig.count("GET LIVE") == 52);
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
    rig.simulator.fault(Fault::None);
    rig.load();
    CHECK(rig.transfer.view.saved == baseline);
    CHECK(rig.transfer.save(rig.session, desired));
    while (!rig.count("SETTINGS SET 37 1500"))
        rig.step();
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
        parser();
        transactions();
        std::cout << checks << " profile checks passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
