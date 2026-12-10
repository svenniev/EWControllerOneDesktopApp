#pragma once
#include "protocol/Protocol.h"
#include <memory>
#include <string>
#include <vector>
namespace ew {
struct Port {
    std::wstring name, friendly, instance;
    std::string uid, vidpid;
    bool likely = false;
};
std::vector<Port> enumeratePorts();
std::string utf8(const std::wstring &s);
std::wstring wide(const std::string &s);
std::string winError(const char *what);
class Transport {
  public:
    virtual ~Transport() = default;
    virtual void open(const std::wstring &port) = 0;
    virtual std::string read(Millis now) = 0;
    virtual void write(std::string_view bytes, Millis now) = 0;
    virtual void close() noexcept = 0;
};
std::unique_ptr<Transport> makeSerial();
} // namespace ew
