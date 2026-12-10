#include <windows.h>
#include <bcrypt.h>
#include "Flash.h"
#include "serial/Serial.h"
#include <fstream>
#include <iomanip>
#include <regex>
#include <sstream>

namespace ew {
namespace {
struct Handle {
    HANDLE h = INVALID_HANDLE_VALUE;
    ~Handle() {
        if (h && h != INVALID_HANDLE_VALUE)
            CloseHandle(h);
    }
};
std::string lower(std::string text) {
    for (auto &c : text)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}
uint32_t word(const std::vector<uint8_t> &b, size_t i) {
    return b[i] | (uint32_t(b[i + 1]) << 8) | (uint32_t(b[i + 2]) << 16) | (uint32_t(b[i + 3]) << 24);
}
} // namespace
void validateVectors(const std::vector<uint8_t> &bytes) {
    if (bytes.size() < 8 || bytes.size() > 512 * 1024)
        throw std::runtime_error("BIN must contain 8..524288 bytes");
    auto sp = word(bytes, 0), reset = word(bytes, 4);
    if ((sp & 7) || sp < 0x20000000 || sp > 0x20030000)
        throw std::runtime_error(
            "Initial stack pointer must be 8-byte aligned in CPU1 SRAM (0x20000000..0x20030000)");
    if (!(reset & 1) || (reset & ~1u) < 0x08000008 ||
        static_cast<uint64_t>(reset & ~1u) + 2 > 0x08000000ULL + bytes.size())
        throw std::runtime_error("Reset vector must be Thumb code inside the supplied BIN image");
}
Firmware validateFirmware(const std::filesystem::path &file) {
    if (lower(utf8(file.extension().wstring())) != ".bin")
        throw std::runtime_error("Select the generated BIN; ELF/HEX address ranges are not supported");
    Firmware f;
    f.path = std::filesystem::canonical(file);
    f.size = std::filesystem::file_size(f.path);
    if (f.size < 8 || f.size > 512 * 1024)
        throw std::runtime_error("BIN must contain 8..524288 bytes");
    std::ifstream stream(f.path, std::ios::binary);
    std::vector<uint8_t> bytes(static_cast<size_t>(f.size));
    if (!stream.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("Could not read complete BIN");
    validateVectors(bytes);
    f.sp = word(bytes, 0);
    f.reset = word(bytes, 4);
    BCRYPT_ALG_HANDLE alg{};
    BCRYPT_HASH_HANDLE hash{};
    std::array<UCHAR, 32> digest{};
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
        throw std::runtime_error("BCrypt SHA-256 provider failed");
    auto status = BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0);
    if (status >= 0)
        status = BCryptHashData(hash, bytes.data(), static_cast<ULONG>(bytes.size()), 0);
    if (status >= 0)
        status = BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0);
    if (hash)
        BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (status < 0)
        throw std::runtime_error("BCrypt SHA-256 failed");
    std::ostringstream out;
    for (auto n : digest)
        out << std::hex << std::setfill('0') << std::setw(2) << int(n);
    f.sha256 = out.str();
    return f;
}
std::wstring quoteWindowsArg(const std::wstring &arg) {
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        if (c == L'"')
            out.append(slashes * 2 + 1, L'\\');
        else
            out.append(slashes, L'\\');
        out += c;
        slashes = 0;
    }
    out.append(slashes * 2, L'\\');
    out += L'"';
    return out;
}
std::vector<std::wstring> flashArguments(const Firmware &f, const std::string &serial) {
    if (!std::regex_match(serial, std::regex("[A-Za-z0-9_-]{1,128}")))
        throw std::runtime_error("Choose a valid enumerated ST-LINK serial");
    return {L"-c", L"port=SWD", L"sn=" + wide(serial), L"mode=UR", L"-w", f.path.wstring(), L"0x08000000",
            L"-v", L"-rst"};
}
std::vector<std::string> parseProbes(const std::string &output) {
    std::vector<std::string> probes;
    std::regex pattern(R"((?:ST-LINK\s+SN|Serial\s+number)\s*:\s*([A-Za-z0-9_-]+))", std::regex::icase);
    for (std::sregex_iterator i(output.begin(), output.end(), pattern), end; i != end; ++i) {
        auto s = (*i)[1].str();
        if (std::find(probes.begin(), probes.end(), s) == probes.end())
            probes.push_back(s);
    }
    return probes;
}
bool verificationEvidence(const std::string &output) {
    auto s = lower(output);
    return (s.find("download verified successfully") != std::string::npos ||
            s.find("verification...ok") != std::string::npos ||
            s.find("verification successful") != std::string::npos) &&
           s.find("error:") == std::string::npos && s.find("verification failed") == std::string::npos;
}
bool compatibleCli(const std::string &help) {
    return help.find("STM32CubeProgrammer v2.23.") != std::string::npos &&
           help.find("--write") != std::string::npos && help.find("--verify") != std::string::npos &&
           help.find("-rst") != std::string::npos && help.find("sn=<serialNumber>") != std::string::npos &&
           help.find("UR/") != std::string::npos;
}
ProcessResult runProcess(const std::filesystem::path &exe, const std::vector<std::wstring> &args,
                         std::atomic<bool> &cancel, Millis timeout,
                         const std::function<void(std::string)> &output) {
    if (!std::filesystem::is_regular_file(exe))
        throw std::runtime_error("CLI executable is missing");
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    Handle rd, wr, input, process, thread, job;
    if (!CreatePipe(&rd.h, &wr.h, &sa, 0) || !SetHandleInformation(rd.h, HANDLE_FLAG_INHERIT, 0))
        throw std::runtime_error(winError("Create process pipe"));
    input.h =
        CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = input.h;
    si.hStdOutput = si.hStdError = wr.h;
    std::wstring line = quoteWindowsArg(exe.wstring());
    for (auto &arg : args)
        line += L" " + quoteWindowsArg(arg);
    job.h = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
    info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job.h || !SetInformationJobObject(job.h, JobObjectExtendedLimitInformation, &info, sizeof(info)))
        throw std::runtime_error(winError("Create process job"));
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED,
                        nullptr, exe.parent_path().c_str(), &si, &pi))
        throw std::runtime_error(winError("Start CLI"));
    process.h = pi.hProcess;
    thread.h = pi.hThread;
    if (!AssignProcessToJobObject(job.h, process.h)) {
        TerminateProcess(process.h, 1);
        throw std::runtime_error(winError("Assign CLI job"));
    }
    ResumeThread(thread.h);
    CloseHandle(wr.h);
    wr.h = INVALID_HANDLE_VALUE;
    ProcessResult result;
    auto started = monotonicMs();
    bool exited = false;
    while (true) {
        DWORD available = 0;
        if (PeekNamedPipe(rd.h, nullptr, 0, nullptr, &available, nullptr) && available) {
            char chunk[4096];
            DWORD read = 0;
            if (ReadFile(rd.h, chunk, std::min<DWORD>(available, sizeof(chunk)), &read, nullptr) && read) {
                std::string text(chunk, read);
                if (output)
                    output(text);
                result.output += text;
                if (result.output.size() > 256 * 1024)
                    result.output.erase(0, result.output.size() - 256 * 1024);
            }
        } else if (exited)
            break;
        if (!exited && (cancel || monotonicMs() - started > timeout)) {
            result.cancelled = cancel;
            result.timeout = !cancel;
            TerminateJobObject(job.h, 2);
            WaitForSingleObject(process.h, 1000);
            exited = true;
        }
        if (!exited)
            exited = WaitForSingleObject(process.h, 10) == WAIT_OBJECT_0;
    }
    GetExitCodeProcess(process.h, &result.exitCode);
    return result;
}
FlashService::~FlashService() {
    cancel();
    if (worker_.joinable())
        worker_.join();
}
FlashView FlashService::view() {
    std::lock_guard lock(mutex_);
    return view_;
}
bool FlashService::idle() {
    std::lock_guard lock(mutex_);
    return !view_.busy;
}
void FlashService::phase(std::string text) {
    std::lock_guard lock(mutex_);
    view_.phase = std::move(text);
}
void FlashService::append(std::string text) {
    std::lock_guard lock(mutex_);
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (line.size() > 2048)
            line.resize(2048);
        if (view_.log.size() >= 1000)
            view_.log.pop_front();
        view_.log.push_back(line);
    }
}
void FlashService::start(std::function<void()> work) {
    if (!idle())
        return;
    if (worker_.joinable())
        worker_.join();
    cancel_ = false;
    {
        std::lock_guard lock(mutex_);
        view_.busy = true;
        view_.success = false;
        view_.error.clear();
    }
    worker_ = std::thread([this, work = std::move(work)] {
        try {
            work();
        } catch (const std::exception &e) {
            std::lock_guard lock(mutex_);
            view_.error = e.what();
            view_.phase = "Failed: " + view_.error;
        }
        std::lock_guard lock(mutex_);
        view_.busy = false;
    });
}
void FlashService::inspect(const std::filesystem::path &cli) {
    {
        std::lock_guard lock(mutex_);
        view_.cliValid = false;
        view_.probes.clear();
    }
    start([this, cli] {
        if (simulate_) {
            std::lock_guard lock(mutex_);
            view_.cliValid = true;
            view_.cliVersion = "Simulator (no programmer process)";
            view_.probes = {"SIMULATED-STLINK"};
            view_.phase = "Mock programmer available; select probe explicitly";
            return;
        }
        phase("Checking installed CLI help and enumerating ST-LINK probes");
        auto help = runProcess(cli, {L"--help"}, cancel_, 15000);
        append(help.output);
        if (help.cancelled || help.timeout || help.exitCode || !compatibleCli(help.output))
            throw std::runtime_error(
                "CLI help is incompatible. Supported and locally checked: STM32CubeProgrammer 2.23.x");
        auto probes = runProcess(cli, {L"-l", L"st-link-only"}, cancel_, 15000);
        append(probes.output);
        if (probes.cancelled || probes.timeout || probes.exitCode)
            throw std::runtime_error(
                "Probe enumeration failed or cancelled; check ST-LINK driver and USB connection");
        std::lock_guard lock(mutex_);
        view_.cliValid = true;
        view_.cliVersion = "STM32CubeProgrammer 2.23.x (help validated)";
        view_.probes = parseProbes(probes.output);
        view_.phase = view_.probes.empty() ? "No ST-LINK probes found" : "Select the intended ST-LINK serial";
    });
}
void FlashService::select(const std::filesystem::path &bin) {
    {
        std::lock_guard lock(mutex_);
        view_.firmware.reset();
    }
    start([this, bin] {
        phase("Validating BIN vectors and SHA-256");
        auto f = validateFirmware(bin);
        std::lock_guard lock(mutex_);
        view_.firmware = f;
        view_.phase = "BIN plausible. Review exact file, hash, address and probe before Upload";
    });
}
void FlashService::upload(const std::filesystem::path &cli, const Firmware &firmware, std::string serial,
                          const std::filesystem::path &logDir) {
    start([this, cli, firmware, serial = std::move(serial), logDir] {
        std::filesystem::create_directories(logDir);
        auto stamp = utcNow();
        for (auto &c : stamp)
            if (c == ':' || c == '.')
                c = '-';
        std::ofstream audit(logDir / ("upload-" + stamp + ".log"), std::ios::binary);
        if (!audit)
            throw std::runtime_error("Cannot create timestamped upload log");
        audit << utcNow() << "\nSHA256 " << firmware.sha256 << "\nProbe " << serial << "\nFile "
              << utf8(firmware.path.wstring()) << "\nAddress 0x08000000\n";
        try {
            Handle locked;
            locked.h = CreateFileW(firmware.path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                   OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (locked.h == INVALID_HANDLE_VALUE)
                throw std::runtime_error("Cannot lock selected BIN against changes");
            if (validateFirmware(firmware.path).sha256 != firmware.sha256)
                throw std::runtime_error("BIN changed after selection; select and review it again");
            auto args = flashArguments(firmware, serial);
            for (auto &a : args)
                audit << utf8(quoteWindowsArg(a)) << ' ';
            audit << '\n';
            if (simulate_) {
                for (auto p :
                     {"Connecting (mock)", "Writing (mock)", "Verifying (mock)", "Resetting (mock)"}) {
                    phase(p);
                    append(p);
                    audit << p << '\n';
                    for (int i = 0; i < 30 && !cancel_; ++i)
                        std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    if (cancel_)
                        throw std::runtime_error("Incomplete - reflash required (mock cancellation)");
                }
                audit << "MOCK exit=0 verification=simulated\n";
            } else {
                phase("Connecting / checking target identity");
                auto pre = runProcess(cli, {L"-c", L"port=SWD", L"sn=" + wide(serial), L"mode=UR"}, cancel_,
                                      20000, [&](std::string s) {
                                          append(s);
                                          audit << s;
                                      });
                if (pre.cancelled || pre.timeout || pre.exitCode ||
                    (pre.output.find("STM32WB55") == std::string::npos &&
                     pre.output.find("STM32WB5") == std::string::npos))
                    throw std::runtime_error(
                        "Target identity not confirmed as STM32WB55 family. No write was started");
                phase("Writing / Verifying / Resetting (CLI progress)");
                auto result = runProcess(cli, args, cancel_, 120000, [&](std::string s) {
                    append(s);
                    audit << s;
                    auto l = lower(s);
                    if (l.find("verif") != std::string::npos)
                        phase("Verifying");
                    if (l.find("reset") != std::string::npos)
                        phase("Resetting");
                });
                audit << "\nexit=" << result.exitCode << " cancelled=" << result.cancelled
                      << " timeout=" << result.timeout << '\n';
                if (result.cancelled || result.timeout)
                    throw std::runtime_error("Incomplete - reflash required. Cancellation/timeout cannot "
                                             "roll back a partial write");
                if (result.exitCode || !verificationEvidence(result.output))
                    throw std::runtime_error(
                        "Upload failed or explicit verification evidence missing; inspect log and reflash");
            }
            audit.flush();
            if (!audit)
                throw std::runtime_error(
                    "Upload completed but audit log write failed; inspect target before proceeding");
            std::lock_guard lock(mutex_);
            view_.success = true;
            view_.phase = simulate_ ? "Mock upload verified; no hardware was programmed"
                                    : "Upload verified. Reconnect for a new INFO handshake; hardware tests "
                                      "remain unperformed";
        } catch (const std::exception &e) {
            audit << "\nFailure: " << e.what() << '\n';
            throw;
        }
    });
}
} // namespace ew
