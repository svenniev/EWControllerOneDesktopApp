#include <windows.h>
#include <shellapi.h>
#include "protocol/Protocol.h"
#include "device/Session.h"
#include "device/Runtime.h"
#include "simulator/Simulator.h"
#include "flash/Flash.h"
#include <fstream>
#include <iostream>
#include <set>
#include <cmath>
using namespace ew;
int checks = 0;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        ++checks;                                                                                            \
        if (!(x))                                                                                            \
            throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) + " " #x);       \
    } while (false)
template <class F> void throws(F f) {
    bool caught = false;
    try {
        f();
    } catch (...) {
        caught = true;
    }
    CHECK(caught);
}
Json reply(uint32_t id, bool ok = true) {
    return {{"type", "reply"},
            {"v", 1},
            {"id", id},
            {"ok", ok},
            {"result", ok ? "ok" : "calibration_unavailable"}};
}
Json info(uint32_t id = 1) {
    return {{"type", "info"},
            {"v", 1},
            {"id", id},
            {"ok", true},
            {"firmware", "1.0.0"},
            {"board", "EWControllerOne"},
            {"report_ms", 50},
            {"sysclk_hz", 64000000},
            {"calibration_persistent", false}};
}
void feed(Session &s, const Json &j, Millis now) {
    s.feed(j.dump() + "\n", now);
}
void handshake(Session &s) {
    s.open("TEST", 1000);
    s.opened(1000);
    CHECK(s.takeWrite() == "1 INFO\n");
    feed(s, info(), 1010);
    CHECK(s.takeWrite() == "2 REPORT 50\n");
    feed(s, reply(2), 1020);
    CHECK(s.view.state == State::Connected);
    feed(s, nominalReport(), 1030);
}
void parser() {
    auto line = nominalReport().dump() + "\r\n";
    for (size_t split = 0; split <= line.size(); ++split) {
        LineDecoder d;
        int count = 0;
        auto cb = [&](std::string_view l) {
            std::string error;
            CHECK(parseMessage(l, error));
            ++count;
        };
        d.feed(std::string_view(line).substr(0, split), cb);
        d.feed(std::string_view(line).substr(split), cb);
        CHECK(count == 1);
        CHECK(d.buffered() == 0);
    }
    LineDecoder d;
    int count = 0;
    std::string errors;
    auto cb = [&](std::string_view l) {
        if (parseMessage(l, errors))
            ++count;
    };
    d.feed("noise\n{broken}\n" + line + line, cb);
    CHECK(count == 2);
    d.feed(std::string(100000, 'x'), cb);
    CHECK(d.buffered() == 0);
    CHECK(d.errors == 1);
    d.feed("\n" + line, cb);
    CHECK(count == 3);
    d.feed("{\"type\":", cb);
    CHECK(d.buffered() > 0);
    d.reset();
    CHECK(d.buffered() == 0);
    d.feed("{}\rX\n\n[]\n", cb);
    CHECK(count == 3);
    auto r = nominalReport();
    r["accel"] = {-32768, 32767, 0};
    r["paw_delta"] = {-128, 127};
    r["seq"] = UINT32_MAX;
    r["ms"] = UINT32_MAX;
    r["paw_total"] = {UINT32_MAX, 0};
    r["extra"] = "ignored";
    CHECK(parseMessage(r.dump(), errors));
    for (auto field : {"adc_valid", "matrix_ghost", "strain_ready", "paw_valid", "fault_n"})
        for (auto bad : {Json(true), Json(2), Json(-1), Json(1.0), Json("1")}) {
            auto x = r;
            x[field] = bad;
            CHECK(!parseMessage(x.dump(), errors));
        }
    for (auto field :
         {"accel", "gyro", "bq", "analog", "haptic", "paw_delta", "paw_total", "imu_int", "paw_id"}) {
        auto x = r;
        x[field].push_back(0);
        CHECK(!parseMessage(x.dump(), errors));
        x = r;
        x[field] = "wrong";
        CHECK(!parseMessage(x.dump(), errors));
    }
    for (auto [key, value] : std::vector<std::pair<std::string, Json>>{{"seq", -1},
                                                                       {"seq", 4294967296ULL},
                                                                       {"battery_raw", 4096},
                                                                       {"strain_raw", -1},
                                                                       {"imu_address", 128},
                                                                       {"scroll_angle", 16384},
                                                                       {"temp_raw", 32768},
                                                                       {"strain_mn", 2147483648LL}}) {
        auto x = r;
        x[key] = value;
        CHECK(!parseMessage(x.dump(), errors));
    }
    auto x = r;
    x["accel"][0] = -32769;
    CHECK(!parseMessage(x.dump(), errors));
    x = r;
    x["paw_delta"][0] = 128;
    CHECK(!parseMessage(x.dump(), errors));
    x = r;
    x["haptic"][0] = 5;
    CHECK(parseMessage(x.dump(), errors));
    x["haptic"][0] = 100;
    CHECK(parseMessage(x.dump(), errors));
    x["haptic"][0] = 101;
    CHECK(!parseMessage(x.dump(), errors));
    x = r;
    x.erase("strain_ready");
    CHECK(!parseMessage(x.dump(), errors));
    x = r;
    x["v"] = 2;
    CHECK(!parseMessage(x.dump(), errors));
    CHECK(errors == "unsupported protocol version");
    x = info();
    x["ok"] = 1;
    CHECK(!parseMessage(x.dump(), errors));
    x = info();
    x["calibration_persistent"] = 0;
    CHECK(!parseMessage(x.dump(), errors));
}
void sessions() {
    Session s;
    handshake(s);
    CHECK(s.view.authorized);
    CHECK(!s.view.profilesSupported);
    CHECK(!s.requestSettings({SettingsVerb::Status}, 1035));
    CHECK(!s.view.pending);
    CHECK(s.request(Command::Left, 250, 1040));
    CHECK(s.takeWrite() == "3 HAPTIC L 250\n");
    CHECK(!s.request(Command::Right, 250, 1041));
    feed(s, reply(99), 1050);
    CHECK(s.view.pending);
    auto r = nominalReport();
    r["seq"] = 1;
    r["ms"] = 50;
    feed(s, r, 1060);
    CHECK(s.view.pending);
    CHECK(s.view.reports == 2);
    feed(s, info(3), 1070);
    CHECK(s.view.pending);
    feed(s, reply(3), 1080);
    CHECK(!s.view.pending);
    CHECK(s.request(Command::Right, 2000, 1085));
    s.takeWrite();
    s.tick(2086);
    CHECK(!s.view.pending);
    CHECK(s.view.action.find("stale") != std::string::npos);
    bool unknown = false;
    for (auto &l : s.logs)
        if (l.find("outcome unknown") != std::string::npos)
            unknown = true;
    CHECK(unknown);
    CHECK(!s.takeWrite());
    CHECK(!canHaptic(s.view, 2086));
    r["seq"] = 2;
    r["ms"] = 100;
    feed(s, r, 2090);
    CHECK(s.view.state == State::Connected);
    s.close(2100);
    CHECK(s.takeWrite() == "5 STOP\n");
    CHECK(!s.readyToClose(2349));
    CHECK(s.readyToClose(2350));
    s.closed();
    CHECK(!s.view.pending);
    s.open("TEST", 2400);
    s.opened(2400);
    CHECK(s.takeWrite() == "1 INFO\n");
    CHECK(!s.takeWrite());
    Session wrong;
    wrong.open("X", 1000);
    wrong.opened(1000);
    auto i = info();
    i["board"] = "Other";
    feed(wrong, i, 1010);
    CHECK(wrong.view.state == State::Error);
    CHECK(!wrong.request(Command::Left, 250, 1020));
    Session timeout;
    timeout.open("X", 1000);
    timeout.opened(1000);
    timeout.takeWrite();
    timeout.tick(2000);
    CHECK(timeout.view.state == State::Error);
    Session invalid;
    handshake(invalid);
    r = nominalReport();
    r["seq"] = 1;
    r["ms"] = 50;
    r["adc_valid"] = 0;
    feed(invalid, r, 1100);
    CHECK(fresh(invalid.view, 1100));
    CHECK(!canTare(invalid.view, 1100));
    CHECK(canHaptic(invalid.view, 1100));
    r["fault_n"] = 0;
    r["seq"] = 2;
    r["ms"] = 100;
    feed(invalid, r, 1150);
    CHECK(!canHaptic(invalid.view, 1150));
    invalid.fail("unplug");
    CHECK(!invalid.view.pending);
    CHECK(!invalid.takeWrite());
    Session reboot;
    handshake(reboot);
    r = nominalReport();
    r["seq"] = 500;
    r["ms"] = 25000;
    feed(reboot, r, 1200);
    r["seq"] = 0;
    r["ms"] = 0;
    feed(reboot, r, 1250);
    CHECK(reboot.view.generation == 2);
    CHECK(!reboot.view.authorized);
    CHECK(reboot.takeWrite()->find("INFO") != std::string::npos);
    Session version;
    handshake(version);
    r["v"] = 2;
    feed(version, r, 1100);
    CHECK(version.view.state == State::Error);
    Session reportsOff;
    handshake(reportsOff);
    CHECK(reportsOff.request(Command::Report, 0, 1100));
    reportsOff.takeWrite();
    feed(reportsOff, reply(3), 1110);
    reportsOff.tick(1700);
    CHECK(reportsOff.view.state == State::Stale);
    CHECK(reportsOff.request(Command::Report, 50, 1710));
    CHECK(reportsOff.takeWrite() == "4 REPORT 50\n");
    feed(reportsOff, reply(4), 1720);
    feed(reportsOff, nominalReport(), 1730);
    CHECK(fresh(reportsOff.view, 1730));
    for (int n = 0; n < 1500; ++n)
        reportsOff.feed("malformed\n", 1740);
    CHECK(reportsOff.logs.size() == 1000);
    CHECK(reportsOff.view.errors == 1500);
}
void telemetry() {
    CHECK(acceleration(16384) == 1);
    CHECK(std::abs(angularRate(13107) - 99.998474) < 0.001);
    CHECK(temperature(128) == 26);
    CHECK(scrollDegrees(8192) == 180);
    CHECK(scrollDegrees(16383) < 360);
    CHECK(moduloDelta(0, UINT32_MAX) == 1);
    CHECK(moduloDelta(UINT32_MAX, 0) == -1);
    CHECK(moduloDelta(0x80000000, 0) == -2147483648LL);
    Motion m;
    auto r = nominalReport();
    r["paw_total"] = {UINT32_MAX, 0};
    m.update(r);
    r["paw_total"] = {1, UINT32_MAX};
    m.update(r);
    CHECK(m.x == 2 && m.y == -1);
    r["paw_delta"] = {100, 100};
    m.update(r);
    CHECK(m.x == 2);
    r["paw_valid"] = 0;
    m.update(r);
    r["paw_total"] = {200, 200};
    r["paw_valid"] = 1;
    m.update(r);
    CHECK(m.x == 2);
    m.update(r, true);
    CHECK(m.x == 0 && m.y == 0);
    CHECK(std::string(buttonLabels[0]) == "D-pad Up");
    CHECK(std::string(buttonLabels[8]) == "D-pad Down");
    CHECK(std::string(buttonLabels[15]) == "Joystick press");
    CHECK(batteryState(r) == "Charging / Power good");
    r["bq"][4] = 1;
    CHECK(batteryState(r) == "Not charging / Power good");
    r["bq"][3] = 1;
    CHECK(batteryState(r) == "No input");
    std::set<std::string> names;
    for (auto &c : csvColumns())
        CHECK(names.insert(c.name).second);
    CHECK(names.count("strain_scale_un"));
    CHECK(names.count("paw_total_x"));
    CHECK(names.count("bq_pgood_n"));
    CHECK(csvRow(r, "TIME").starts_with("TIME,"));
    CHECK(csvHeader().find("host_utc") == 0);
}
void calibration() {
    CHECK(forceMilliNewtons(1, 0) == 1u);
    CHECK(forceMilliNewtons(1, 1) == 1000u);
    CHECK(forceMilliNewtons(100, 2) == 981u);
    CHECK(forceMilliNewtons(100000, 0) == 100000u);
    CHECK(!forceMilliNewtons(0, 0));
    CHECK(!forceMilliNewtons(-1, 1));
    CHECK(!forceMilliNewtons(100001, 0));
    CHECK(!forceMilliNewtons(INFINITY, 1));
    CHECK(!forceMilliNewtons(NAN, 2));
    CHECK(strainScale(2048, 1920, 1000) == -7812);
    CHECK(!strainScale(2048, 2055, 1000));
    CHECK(!strainScale(0, 128, 1000));
    CHECK(!strainScale(2048, 4095, 1000));
    Session s;
    handshake(s);
    CHECK(!canTare(s.view, 1349));
    CHECK(canTare(s.view, 1350));
    auto r = nominalReport();
    r["seq"] = 1;
    r["ms"] = 50;
    r["adc_valid"] = 0;
    feed(s, r, 1360);
    CHECK(!canTare(s.view, 1400));
    r["adc_valid"] = 1;
    r["strain_tared"] = 1;
    r["seq"] = 2;
    r["ms"] = 100;
    feed(s, r, 1400);
    CHECK(!canTare(s.view, 1719));
    r["seq"] = 3;
    r["ms"] = 450;
    feed(s, r, 1750);
    CHECK(canTare(s.view, 1750));
    CHECK(!canCalibrate(s.view, 1750, 1500));
    r["seq"] = 4;
    r["ms"] = 550;
    feed(s, r, 1820);
    CHECK(canCalibrate(s.view, 1820, 1500));
}
void simulator() {
    Simulator sim;
    sim.open({});
    sim.write("1 INFO\n", 1000);
    auto out = sim.read(1000);
    CHECK(out.find("EWControllerOne") != std::string::npos);
    sim.read(1350);
    sim.write("2 STRAIN TARE\n", 1350);
    sim.load(-128);
    sim.read(1700);
    sim.write("3 STRAIN CAL 1000\n", 1700);
    sim.read(1750);
    CHECK(sim.report()["strain_calibrated"] == 1);
    CHECK(sim.report()["strain_scale_un"] == -7812);
    sim.close();
    sim.open({});
    sim.read(1760);
    CHECK(sim.report()["strain_calibrated"] == 1);
    sim.write("4 HAPTIC L 250\n", 1750);
    sim.read(1800);
    CHECK(sim.report()["haptic"][0] == 10 && sim.report()["haptic"][1] == 0);
    sim.read(2050);
    CHECK(sim.report()["haptic"][0] == 0);
    sim.write("5 HAPTIC R 2000\n", 2050);
    sim.read(2100);
    CHECK(sim.report()["haptic"][1] == 10);
    sim.write("6 STOP\n", 2100);
    CHECK(sim.report()["haptic"][1] == 0);
    sim.fault(Fault::MotorFault);
    sim.write("7 HAPTIC L 250\n", 2150);
    CHECK(sim.read(2150).find("motor_unavailable_or_range") != std::string::npos);
    sim.fault(Fault::Reboot);
    sim.read(2200);
    CHECK(sim.report()["strain_calibrated"] == 0);
    CHECK(sim.report()["strain_tared"] == 0);
    sim.fault(Fault::InvalidAdc);
    sim.read(2250);
    CHECK(sim.report()["adc_valid"] == 0 && sim.report()["strain_ready"] == 0);
    sim.fault(Fault::None);
    sim.read(2300);
    CHECK(sim.report()["strain_ready"] == 0);
    sim.read(2650);
    CHECK(sim.report()["strain_ready"] == 1);
    auto before = sim.report();
    sim.fault(Fault::MissingSensor);
    sim.read(2700);
    CHECK(sim.report()["paw_valid"] == 0);
    CHECK(sim.report()["paw_total"] == before["paw_total"]);
    CHECK(sim.report()["accel"] == before["accel"]);
    sim.fault(Fault::None);
    sim.write("8 REPORT 0\n", 2750);
    sim.write("9 HAPTIC L 100\n", 2750);
    sim.read(2800);
    CHECK(sim.report()["haptic"][0] == 10);
    sim.read(2900);
    CHECK(sim.report()["haptic"][0] == 0);
    sim.fault(Fault::Disconnect);
    throws([&] { sim.read(2700); });
    sim.close();
    CHECK(commandLine(10, Command::Left, 1) == "10 HAPTIC L 1\n");
    CHECK(commandLine(UINT32_MAX, Command::Right, 2000) == "4294967295 HAPTIC R 2000\n");
    throws([] { commandLine(1, Command::Left, 0); });
    throws([] { commandLine(1, Command::Right, 2001); });
    throws([] { commandLine(1, Command::Report, 19); });
    CHECK(commandLine(1, Command::Report, 0) == "1 REPORT 0\n");
}
void flashTests() {
    for (const std::wstring arg :
         {L"", L"simple", L"C:\\folder with spaces\\firmware.bin", L"日本語 árvíz.bin", L"a\"b\\",
          L"a& echo $(bad); %PATH%", L"trailing\\\\"}) {
        auto line = L"test.exe " + quoteWindowsArg(arg);
        int count = 0;
        auto argv = CommandLineToArgvW(line.c_str(), &count);
        CHECK(argv && count == 2);
        CHECK(arg == argv[1]);
        LocalFree(argv);
    }
    std::vector<uint8_t> bin(256, 0);
    auto vectors = [&](uint32_t sp, uint32_t reset) {
        for (int i = 0; i < 4; ++i) {
            bin[i] = static_cast<uint8_t>(sp >> (i * 8));
            bin[i + 4] = static_cast<uint8_t>(reset >> (i * 8));
        }
    };
    vectors(0x20030000, 0x08000009);
    validateVectors(bin);
    vectors(0x20030008, 0x08000009);
    throws([&] { validateVectors(bin); });
    vectors(0x20000004, 0x08000009);
    throws([&] { validateVectors(bin); });
    vectors(0x20000000, 0x08000101);
    throws([&] { validateVectors(bin); });
    vectors(0x20000000, 0x08000008);
    throws([&] { validateVectors(bin); });
    throws([] { validateVectors({}); });
    throws([] { validateVectors(std::vector<uint8_t>(524289)); });
    vectors(0x20030000, 0x08000009);
    auto dir = std::filesystem::current_path() / "test-artifacts";
    std::filesystem::create_directories(dir);
    auto file = dir / L"firmware space árvíz.bin";
    std::ofstream f(file, std::ios::binary);
    f.write(reinterpret_cast<char *>(bin.data()), static_cast<std::streamsize>(bin.size()));
    f.close();
    auto fw = validateFirmware(file);
    CHECK(fw.sha256.size() == 64);
    CHECK(fw.size == 256);
    auto args = flashArguments(fw, "SERIAL123");
    CHECK(args.size() == 9);
    CHECK(args[0] == L"-c" && args[1] == L"port=SWD" && args[2] == L"sn=SERIAL123" && args[3] == L"mode=UR" &&
          args[4] == L"-w" && args[6] == L"0x08000000" && args[7] == L"-v" && args[8] == L"-rst");
    throws([&] { flashArguments(fw, "serial -e all"); });
    CHECK(parseProbes("ST-LINK SN : ABC123\nST-LINK SN : DEF456\n").size() == 2);
    CHECK(verificationEvidence("Download verified successfully"));
    CHECK(!verificationEvidence("Download complete"));
    CHECK(!verificationEvidence("Download verified successfully\nError: verification failed"));
    FlashService service(true);
    service.inspect("does-not-exist.exe");
    while (!service.idle())
        Sleep(5);
    CHECK(service.view().cliValid);
    CHECK(service.view().probes.size() == 1);
    service.upload("must-not-launch.exe", fw, "SIMULATED-STLINK", dir);
    while (!service.idle())
        Sleep(5);
    CHECK(service.view().success);
    service.upload("must-not-launch.exe", fw, "SIMULATED-STLINK", dir);
    Sleep(50);
    service.cancel();
    while (!service.idle())
        Sleep(5);
    CHECK(!service.view().success);
    CHECK(service.view().phase.find("Incomplete") != std::string::npos);
    std::atomic<bool> cancel = false;
    throws([&] { runProcess("nonexistent.exe", {}, cancel, 100); });
}
void integration() {
    Runtime rt;
    auto begin = monotonicMs();
    rt.connect(true);
    while (monotonicMs() - begin < 2500 && !canTare(rt.view(), monotonicMs()))
        Sleep(10);
    CHECK(canTare(rt.view(), monotonicMs()));
    CHECK(rt.command(Command::Left, 250));
    rt.disconnect();
    while (!rt.idle() && monotonicMs() - begin < 3500)
        Sleep(5);
    CHECK(rt.idle());
    CHECK(rt.view().state == State::Disconnected);
    auto logs = rt.drainLog();
    bool stop = false;
    for (auto &l : logs)
        if (l.find("STOP") != std::string::npos)
            stop = true;
    CHECK(stop);
    rt.connect(true);
    begin = monotonicMs();
    while (monotonicMs() - begin < 2000 && !fresh(rt.view(), monotonicMs()))
        Sleep(10);
    CHECK(fresh(rt.view(), monotonicMs()));
    CHECK(rt.view().telemetry->raw["haptic"] == Json::array({0, 0}));
    rt.disconnect();
}
void processTests() {
    wchar_t module[32768]{};
    GetModuleFileNameW(nullptr, module, 32768);
    std::atomic<bool> cancel = false;
    std::wstring argument = L"Unicode \u65e5\u672c\u8a9e space \"quote\" & ; $(no-shell) \\";
    auto success = runProcess(module, {L"--child", L"verify", argument}, cancel, 3000);
    CHECK(success.exitCode == 0);
    CHECK(verificationEvidence(success.output));
    CHECK(success.output.find(utf8(argument)) != std::string::npos);
    auto failure = runProcess(module, {L"--child", L"fail"}, cancel, 3000);
    CHECK(failure.exitCode == 7);
    CHECK(!verificationEvidence(failure.output));
    auto timeout = runProcess(module, {L"--child", L"hang"}, cancel, 80);
    CHECK(timeout.timeout && !timeout.cancelled);
    std::thread trigger([&] {
        Sleep(80);
        cancel = true;
    });
    auto stopped = runProcess(module, {L"--child", L"hang"}, cancel, 3000);
    trigger.join();
    CHECK(stopped.cancelled && !stopped.timeout);
    cancel = false;
    auto large = runProcess(module, {L"--child", L"large"}, cancel, 3000);
    CHECK(large.exitCode == 0);
    CHECK(large.output.size() <= 256 * 1024);
    CHECK(verificationEvidence(large.output));
}
void recordings() {
    auto dir = std::filesystem::current_path() / "test-artifacts";
    auto file = dir / "stream.csv";
    {
        Runtime rt;
        rt.recording(file, true);
        rt.connect(true);
        auto begin = monotonicMs();
        while (rt.view().reports < 5 && monotonicMs() - begin < 2000)
            Sleep(10);
        CHECK(rt.view().reports >= 5);
        rt.fault(Fault::InvalidAdc);
        Sleep(100);
        rt.stopRecording();
        rt.disconnect();
    }
    std::ifstream csv(file), raw(dir / "stream.ndjson");
    std::string line;
    size_t rows = 0, rawRows = 0;
    bool invalid = false;
    std::getline(csv, line);
    CHECK(line.starts_with("host_utc,"));
    while (std::getline(csv, line))
        ++rows;
    while (std::getline(raw, line)) {
        auto j = Json::parse(line);
        ++rawRows;
        if (j["adc_valid"] == 0)
            invalid = true;
    }
    CHECK(rows == rawRows);
    CHECK(rows >= 5);
    CHECK(invalid);
    {
        Runtime rt;
        rt.recording(dir / "nonexistent-parent" / "fail.csv", false);
        auto begin = monotonicMs();
        while (rt.isRecording() && monotonicMs() - begin < 2000)
            Sleep(10);
        CHECK(!rt.isRecording());
        auto logs = rt.drainLog();
        CHECK(std::any_of(logs.begin(), logs.end(), [](const std::string &s) {
            return s.find("cannot create CSV") != std::string::npos;
        }));
    }
}
int wmain(int argc, wchar_t **argv) {
    if (argc > 2 && std::wstring(argv[1]) == L"--child") {
        std::wstring mode = argv[2];
        if (mode == L"hang") {
            Sleep(10000);
            return 0;
        }
        if (mode == L"fail") {
            std::cout << "Error: verification failed\n";
            return 7;
        }
        if (mode == L"large")
            for (int i = 0; i < 400; ++i)
                std::cout << std::string(1024, 'x') << '\n';
        if (argc > 3)
            std::cout << utf8(argv[3]) << '\n';
        std::cout << "Download verified successfully\n";
        return 0;
    }
    try {
        parser();
        std::cout << "Parser/schema passed\n";
        sessions();
        telemetry();
        calibration();
        std::cout << "Session/telemetry/calibration passed\n";
        simulator();
        flashTests();
        processTests();
        integration();
        recordings();
        std::cout << checks << " checks passed; simulated only, no hardware access\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
