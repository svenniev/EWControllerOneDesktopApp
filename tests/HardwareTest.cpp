#include "device/Runtime.h"
#include <fstream>
#include <iostream>
#include <thread>
using namespace ew;
int wmain(int argc, wchar_t **argv) {
    if (argc != 3) {
        std::cerr << "Usage: ew_hardware_test COM5 output-directory\nReads/backups all settings, stages and "
                     "aborts a one-word change, saves identical settings, verifies after reconnect.\n";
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
            throw std::runtime_error("Controller lacks schema-1 profile support");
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
        std::ofstream(output / "live-before.json") << exportSettings(before.live, v.firmware, v.uid).dump(2);
        report("Backed up all 832 SAVED and LIVE words; CRC " + std::to_string(settingsCrc(before.saved)));
        auto draft = before.saved;
        draft[profileBase(4) + 120] ^= 1;
        if (!runtime.saveSettings(draft, true))
            throw std::runtime_error("Cannot start staged verification");
        wait([&] { return !runtime.settingsView().busy; });
        if (!runtime.settingsView().error.empty())
            throw std::runtime_error(runtime.settingsView().error);
        auto aborted = load();
        if (aborted.saved != before.saved || aborted.status["generation"] != before.status["generation"] ||
            aborted.status["editing"] != false)
            throw std::runtime_error("ABORT did not preserve flash state");
        report("BEGIN / changed SET / VALIDATE / 832-word EDIT readback / ABORT passed; flash unchanged");
        if (!runtime.saveSettings(before.saved))
            throw std::runtime_error("Cannot start identical settings save");
        wait([&] { return !runtime.settingsView().busy; }, 20000);
        auto after = runtime.settingsView();
        if (!after.error.empty() || after.saved != before.saved || after.status["persisted"] != true)
            throw std::runtime_error("Identical settings SAVE verification failed: " + after.error);
        if (before.status["persisted"] == true && after.status["generation"] != before.status["generation"])
            throw std::runtime_error("Unexpected generation increment for identical saved settings");
        report("SAVE of byte-identical settings and STATUS/SAVED readback passed; generation " +
               after.status["generation"].dump());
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
        if (reopened.saved != before.saved || reopened.live != before.live)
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
