#include "device/Runtime.h"
#include <fstream>
#include <iostream>
#include <thread>
using namespace ew;
int wmain(int argc, wchar_t **argv) {
    const bool wasd = argc == 4 && std::wstring_view(argv[3]) == L"--wasd";
    if (argc != 3 && !wasd) {
        std::cerr << "Usage: ew_hardware_test COM5 output-directory [--wasd]\n"
                     "Backs up settings, stages and aborts edits, then verifies after reconnect.\n";
        return 2;
    }
    Runtime runtime;
    std::ofstream log;
    try {
        std::filesystem::path output(argv[2]);
        std::filesystem::create_directories(output);
        log.open(output / "hardware-test.log", std::ios::binary);
        auto report = [&](const std::string &message) {
            std::cout << message << std::endl;
            log << utcNow() << " " << message << std::endl;
        };
        auto wait = [&](auto predicate, int timeout = 15000) {
            auto start = monotonicMs();
            while (!predicate()) {
                if (monotonicMs() - start > static_cast<uint64_t>(timeout))
                    throw std::runtime_error("Hardware test wait timed out: " + runtime.view().action +
                                             " / " + runtime.settingsView().message);
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            for (auto &line : runtime.drainLog())
                log << line << '\n';
        };
        auto ports = enumeratePorts();
        auto found =
            std::find_if(ports.begin(), ports.end(), [&](const Port &p) { return p.name == argv[1]; });
        if (found == ports.end())
            throw std::runtime_error("Requested COM port not enumerated");
        Port port = *found;
        runtime.connect(false, port);
        wait([&] { return fresh(runtime.view(), monotonicMs()) && !runtime.view().pending; });
        auto v = runtime.view();
        if (!v.profilesSupported)
            throw std::runtime_error("Controller lacks schema-2 profile support");
        report("Connected " + utf8(port.name) + " UID " + v.uid + " firmware " + v.firmware);
        auto load = [&] {
            if (!runtime.loadSettings())
                throw std::runtime_error("Cannot start read");
            wait([&] { return !runtime.settingsView().busy; });
            auto s = runtime.settingsView();
            if (!s.loaded || !s.error.empty())
                throw std::runtime_error(s.error);
            return s;
        };
        auto before = load();
        auto saved = exportSettings(before.saved, v.firmware, v.uid);
        saved["status"] = before.status;
        std::ofstream backup(output / "saved-before.json", std::ios::binary);
        backup << saved.dump(2) << '\n';
        backup.close();
        if (!backup)
            throw std::runtime_error("Backup failed; no write attempted");
        std::ofstream live(output / "live-before.json");
        live << exportSettings(before.live, v.firmware, v.uid).dump(2);
        live.close();
        if (!live || before.status.at("editing").get<bool>())
            throw std::runtime_error("LIVE backup failed or controller already editing. Staging skipped.");
        report("Backed up all 992 SAVED and LIVE words; CRC " + std::to_string(settingsCrc(before.saved)));
        auto stage = [&](const SettingsWords &draft) {
            if (!runtime.saveSettings(draft, true))
                throw std::runtime_error("Cannot start staged verification: " + runtime.settingsView().error);
            wait([&] { return !runtime.settingsView().busy; });
            if (!runtime.settingsView().error.empty())
                throw std::runtime_error(runtime.settingsView().error);
            report("VALIDATE, full EDIT comparison and ABORT passed. EDIT CRC " +
                   std::to_string(settingsCrc(draft)));
        };
        if (wasd) {
            if (!supportsJoystickWasd(v.firmware))
                throw std::runtime_error("Joystick WASD requires firmware 1.6.0 or later");
            for (auto mode : {3u, 4u}) {
                auto draft = before.saved;
                for (size_t slot = 0; slot < ProfileCount; ++slot) {
                    const auto b = profileBase(slot);
                    if (draft[b] != 0)
                        draft[b + 1] |= 4;
                    draft[b + 2] = mode;
                }
                report("Staging joystick mode " + std::to_string(mode) +
                       " in all five slots, preserving thresholds and enabling Keyboard only on HID slots");
                stage(draft);
                std::ofstream(output / ("verified-mode-" + std::to_string(mode) + ".json"))
                    << exportSettings(draft, v.firmware, v.uid).dump(2);
            }
        } else {
            auto draft = before.saved;
            draft[832] = 4;
            draft[834] = 32;
            draft[835] = 61;
            draft[836] = 120;
            draft[837] = 3550;
            draft[838] = 3250;
            draft[839] = 42;
            for (auto b : {irBase(0), irBase(1)})
                std::fill_n(draft.begin() + b, IrSize, 0);
            const uint32_t nec[] = {2, 0xFACED00D, 2, 75, 0, 40000};
            const uint32_t raw[] = {3, 0, 3, 80, 5, 36000, 0, 0, 4500, 4500, 560, 1690, 560};
            std::copy(std::begin(nec), std::end(nec), draft.begin() + irBase(0));
            std::copy(std::begin(raw), std::end(raw), draft.begin() + irBase(1));
            report("Staging GME32128, battery/sleep/motor settings, NEC32 and raw IR without committing");
            stage(draft);
        }
        auto aborted = load();
        if (aborted.saved != before.saved || aborted.live != before.live || runtime.view().errors ||
            aborted.status["generation"] != before.status["generation"] || aborted.status["editing"] != false)
            throw std::runtime_error("ABORT did not preserve flash state");
        report("BEGIN / changed SET / VALIDATE / 992-word EDIT readback / ABORT passed; flash unchanged");
        if (aborted.status["migrated"] != before.status["migrated"])
            throw std::runtime_error("Unexpected schema migration");
        report("Migration flag preserved. No SAVE issued.");
        wait([&] { return fresh(runtime.view(), monotonicMs()) && !runtime.view().pending; });
        if (runtime.view().interval != v.interval)
            throw std::runtime_error("Telemetry interval not restored");
        if (!runtime.command(Command::Stop))
            throw std::runtime_error("STOP failed to start");
        wait([&] { return !runtime.view().pending; });
        runtime.disconnect();
        wait([&] { return runtime.idle(); });
        runtime.connect(false, port);
        wait([&] { return fresh(runtime.view(), monotonicMs()) && !runtime.view().pending; });
        auto reopened = load();
        if (runtime.view().uid != v.uid || runtime.view().firmware != v.firmware)
            throw std::runtime_error("Reconnect identity or firmware changed");
        if (reopened.saved != before.saved || reopened.live != before.live ||
            reopened.status["generation"] != before.status["generation"] ||
            reopened.status["migrated"] != before.status["migrated"] || runtime.view().errors)
            throw std::runtime_error("Reconnect settings differ from backup");
        auto final = exportSettings(reopened.saved, v.firmware, v.uid);
        final["status"] = reopened.status;
        std::ofstream(output / "saved-after.json") << final.dump(2);
        report("Reconnect verified unchanged settings and running profile; telemetry and STOP passed");
        runtime.disconnect();
        wait([&] { return runtime.idle(); });
        report("PASS. No reset, firmware flash, calibration change, pairing change, or haptic actuation "
               "performed.");
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        if (log)
            log << "FAIL " << e.what() << '\n';
        runtime.disconnect();
        return 1;
    }
}
