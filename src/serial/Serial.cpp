#include "Serial.h"
#include <windows.h>
#include <setupapi.h>
#include <devguid.h>
#include <cfgmgr32.h>
#include <algorithm>
#include <stdexcept>
#include <regex>
#include <mutex>
#include <atomic>

namespace ew {
std::string utf8(const std::wstring &s) {
    if (s.empty())
        return {};
    int n =
        WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string r(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), r.data(), n, nullptr, nullptr);
    return r;
}
std::wstring wide(const std::string &s) {
    if (s.empty())
        return {};
    int n =
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring r(n, 0);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), r.data(), n);
    return r;
}
std::string winError(const char *what) {
    DWORD code = GetLastError();
    wchar_t *msg = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                       FORMAT_MESSAGE_IGNORE_INSERTS,
                   nullptr, code, 0, reinterpret_cast<wchar_t *>(&msg), 0, nullptr);
    std::string s =
        std::string(what) + " (" + std::to_string(code) + "): " + (msg ? utf8(msg) : "Windows error");
    if (msg)
        LocalFree(msg);
    return s;
}
std::vector<Port> enumeratePorts() {
    std::vector<Port> result;
    HDEVINFO set = SetupDiGetClassDevsW(&GUID_DEVCLASS_PORTS, nullptr, nullptr, DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE)
        throw std::runtime_error(winError("Enumerate COM ports"));
    SP_DEVINFO_DATA data{};
    data.cbSize = sizeof(data);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &data); ++i) {
        Port p;
        wchar_t buffer[2048]{};
        DWORD type = 0, bytes = sizeof(buffer);
        HKEY key = SetupDiOpenDevRegKey(set, &data, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
        if (key == INVALID_HANDLE_VALUE)
            continue;
        auto status =
            RegQueryValueExW(key, L"PortName", nullptr, &type, reinterpret_cast<BYTE *>(buffer), &bytes);
        RegCloseKey(key);
        if (status != ERROR_SUCCESS || type != REG_SZ)
            continue;
        p.name = buffer;
        if (!std::regex_match(p.name, std::wregex(L"COM[0-9]+")))
            continue;
        if (SetupDiGetDeviceRegistryPropertyW(set, &data, SPDRP_FRIENDLYNAME, nullptr,
                                              reinterpret_cast<BYTE *>(buffer), sizeof(buffer), nullptr))
            p.friendly = buffer;
        else
            p.friendly = p.name;
        if (SetupDiGetDeviceInstanceIdW(set, &data, buffer, 2048, nullptr))
            p.instance = buffer;
        std::wstring ids = p.instance;
        if (SetupDiGetDeviceRegistryPropertyW(set, &data, SPDRP_HARDWAREID, nullptr,
                                              reinterpret_cast<BYTE *>(buffer), sizeof(buffer), nullptr))
            ids += L" " + std::wstring(buffer);
        DEVINST ancestor = data.DevInst;
        for (int n = 0; n < 5; ++n) {
            if (CM_Get_Device_IDW(ancestor, buffer, 2048, 0) == CR_SUCCESS) {
                std::wstring id = buffer;
                ids += L" " + id;
                auto pos = id.find_last_of(L'\\');
                auto tail = pos == std::wstring::npos ? id : id.substr(pos + 1);
                std::wsmatch serial;
                if (std::regex_match(tail, serial, std::wregex(L"([0-9A-Fa-f]{24})(-[0-4]-[0-7])?")))
                    p.uid = utf8(serial[1].str());
            }
            DEVINST parent{};
            if (CM_Get_Parent(&parent, ancestor, 0) != CR_SUCCESS)
                break;
            ancestor = parent;
        }
        wchar_t vidpid[32]{};
        swprintf_s(vidpid, L"VID_%04X&PID_%04X", EW_USB_VID, EW_USB_PID);
        p.likely = ids.find(vidpid) != std::wstring::npos;
        std::wsmatch match;
        if (std::regex_search(ids, match, std::wregex(L"VID_([0-9A-Fa-f]{4})&PID_([0-9A-Fa-f]{4})")))
            p.vidpid = utf8(match[1].str() + L":" + match[2].str());
        if (p.uid.empty())
            p.uid = utf8(p.instance.substr(p.instance.find_last_of(L'\\') + 1));
        result.push_back(std::move(p));
    }
    SetupDiDestroyDeviceInfoList(set);
    std::sort(result.begin(), result.end(), [](const Port &a, const Port &b) {
        if (a.likely != b.likely)
            return a.likely > b.likely;
        return a.name < b.name;
    });
    return result;
}
namespace {
// Retain storage for an exceptionally broken driver that refuses cancellation.
// Fixed capacity prevents repeated reconnects from leaking unbounded memory.
// Normal completions are reaped on the next open; shutdown never waits forever.
std::atomic<int> ioSlots{0};
struct SerialIo {
    OVERLAPPED op{};
    std::array<char, 4096> bytes{};
    bool pending = false;
    SerialIo() {
        if (ioSlots.fetch_add(1) >= 16) {
            --ioSlots;
            throw std::runtime_error(
                "COM driver still has cancelled I/O pending; restart the application after reconnecting USB");
        }
        op.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!op.hEvent) {
            --ioSlots;
            throw std::runtime_error(winError("Create COM event"));
        }
    }
    ~SerialIo() {
        CloseHandle(op.hEvent);
        --ioSlots;
    }
};
struct RetiredIo {
    std::mutex mutex;
    std::vector<std::unique_ptr<SerialIo>> ops;
};
RetiredIo &retired() {
    static auto *pool = new RetiredIo;
    return *pool;
}
void reapIo() {
    auto &pool = retired();
    std::lock_guard lock(pool.mutex);
    std::erase_if(pool.ops, [](auto &io) { return WaitForSingleObject(io->op.hEvent, 0) == WAIT_OBJECT_0; });
}
void retireIo(std::unique_ptr<SerialIo> io) {
    if (!io)
        return;
    if (!io->pending || WaitForSingleObject(io->op.hEvent, 100) == WAIT_OBJECT_0)
        return;
    auto &pool = retired();
    std::lock_guard lock(pool.mutex);
    pool.ops.push_back(std::move(io));
}
class Serial final : public Transport {
    HANDLE handle_ = INVALID_HANDLE_VALUE;
    std::unique_ptr<SerialIo> read_, write_;
    DWORD transfer(bool writing, DWORD count, DWORD timeout) {
        auto &io = *(writing ? write_ : read_);
        DWORD done = 0;
        if (!io.pending) {
            ResetEvent(io.op.hEvent);
            BOOL ok = writing ? WriteFile(handle_, io.bytes.data(), count, &done, &io.op)
                              : ReadFile(handle_, io.bytes.data(), count, &done, &io.op);
            if (ok)
                return done;
            if (GetLastError() != ERROR_IO_PENDING)
                throw std::runtime_error(winError(writing ? "COM write" : "COM read"));
            io.pending = true;
        }
        DWORD wait = WaitForSingleObject(io.op.hEvent, timeout);
        if (wait == WAIT_TIMEOUT) {
            if (writing) {
                CancelIoEx(handle_, &io.op);
                throw std::runtime_error("COM write timed out: outcome unknown");
            }
            return 0;
        }
        if (wait != WAIT_OBJECT_0)
            throw std::runtime_error(winError("Wait for COM I/O"));
        io.pending = false;
        if (!GetOverlappedResult(handle_, &io.op, &done, FALSE))
            throw std::runtime_error(winError("COM I/O"));
        return done;
    }

  public:
    Serial() {
        reapIo();
        read_ = std::make_unique<SerialIo>();
        write_ = std::make_unique<SerialIo>();
    }
    ~Serial() override {
        close();
    }
    void open(const std::wstring &port) override {
        if (!std::regex_match(port, std::wregex(L"COM[0-9]+")))
            throw std::runtime_error("Invalid COM port name");
        handle_ = CreateFileW((L"\\\\.\\" + port).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                              OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (handle_ == INVALID_HANDLE_VALUE)
            throw std::runtime_error(winError("Open COM port"));
        try {
            DCB dcb{};
            dcb.DCBlength = sizeof(dcb);
            if (!GetCommState(handle_, &dcb))
                throw std::runtime_error(winError("GetCommState"));
            dcb.BaudRate = CBR_115200;
            dcb.ByteSize = 8;
            dcb.Parity = NOPARITY;
            dcb.StopBits = ONESTOPBIT;
            dcb.fBinary = TRUE;
            dcb.fParity = FALSE;
            dcb.fOutxCtsFlow = dcb.fOutxDsrFlow = FALSE;
            dcb.fDsrSensitivity = FALSE;
            dcb.fOutX = dcb.fInX = FALSE;
            dcb.fDtrControl = DTR_CONTROL_ENABLE;
            dcb.fRtsControl = RTS_CONTROL_DISABLE;
            dcb.fAbortOnError = FALSE;
            dcb.fErrorChar = dcb.fNull = FALSE;
            COMMTIMEOUTS timeouts{};
            timeouts.ReadIntervalTimeout = MAXDWORD;
            timeouts.ReadTotalTimeoutMultiplier = MAXDWORD;
            timeouts.ReadTotalTimeoutConstant = 10;
            timeouts.WriteTotalTimeoutConstant = 100;
            if (!SetCommState(handle_, &dcb) || !SetCommTimeouts(handle_, &timeouts) ||
                !PurgeComm(handle_, PURGE_RXABORT | PURGE_RXCLEAR | PURGE_TXABORT | PURGE_TXCLEAR) ||
                !EscapeCommFunction(handle_, SETDTR))
                throw std::runtime_error(winError("Configure COM port"));
        } catch (...) {
            close();
            throw;
        }
    }
    std::string read(Millis) override {
        DWORD errors = 0;
        COMSTAT status{};
        if (!ClearCommError(handle_, &errors, &status) || errors)
            throw std::runtime_error("COM communication error; connection closed");
        auto n = transfer(false, static_cast<DWORD>(read_->bytes.size()), 10);
        return std::string(read_->bytes.data(), n);
    }
    void write(std::string_view bytes, Millis) override {
        auto started = monotonicMs();
        while (!bytes.empty()) {
            if (monotonicMs() - started > 100)
                throw std::runtime_error("Partial COM write timed out: outcome unknown");
            auto count = std::min(bytes.size(), write_->bytes.size());
            std::copy_n(bytes.data(), count, write_->bytes.data());
            auto n = transfer(true, static_cast<DWORD>(count), 100);
            if (!n)
                throw std::runtime_error("COM write made no progress");
            bytes.remove_prefix(n);
        }
    }
    void close() noexcept override {
        if (handle_ != INVALID_HANDLE_VALUE) {
            CancelIoEx(handle_, nullptr);
            EscapeCommFunction(handle_, CLRDTR);
            CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
        }
        retireIo(std::move(read_));
        retireIo(std::move(write_));
    }
};
} // namespace
std::unique_ptr<Transport> makeSerial() {
    return std::make_unique<Serial>();
}
} // namespace ew
