#pragma once
#include "protocol/Protocol.h"
#include <atomic>
#include <filesystem>
#include <mutex>
#include <thread>
#include <deque>

namespace ew {
struct Firmware {
    std::filesystem::path path;
    uint64_t size = 0;
    std::string sha256;
    uint32_t sp = 0, reset = 0;
};
Firmware validateFirmware(const std::filesystem::path &file);
void validateVectors(const std::vector<uint8_t> &bytes);
std::wstring quoteWindowsArg(const std::wstring &arg);
std::vector<std::wstring> flashArguments(const Firmware &f, const std::string &serial);
std::vector<std::string> parseProbes(const std::string &output);
bool verificationEvidence(const std::string &output);
bool compatibleCli(const std::string &help);
struct ProcessResult {
    unsigned long exitCode = 0;
    bool cancelled = false, timeout = false;
    std::string output;
};
ProcessResult runProcess(const std::filesystem::path &exe, const std::vector<std::wstring> &args,
                         std::atomic<bool> &cancel, Millis timeout,
                         const std::function<void(std::string)> &output = {});
struct FlashView {
    bool busy = false, success = false, cliValid = false;
    std::string phase = "Select STM32CubeProgrammer CLI and a generated .bin", error;
    std::vector<std::string> probes;
    std::optional<Firmware> firmware;
    std::string cliVersion;
    std::deque<std::string> log;
};
class FlashService {
  public:
    explicit FlashService(bool simulate) : simulate_(simulate) {}
    ~FlashService();
    FlashView view();
    void inspect(const std::filesystem::path &cli);
    void select(const std::filesystem::path &bin);
    void upload(const std::filesystem::path &cli, const Firmware &firmware, std::string serial,
                const std::filesystem::path &logDir);
    void cancel() {
        cancel_ = true;
    }
    bool idle();

  private:
    void start(std::function<void()> work);
    void phase(std::string text);
    void append(std::string text);
    bool simulate_;
    std::atomic<bool> cancel_{false};
    std::mutex mutex_;
    std::thread worker_;
    FlashView view_;
};
} // namespace ew
