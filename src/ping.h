#pragma once
#include "model.h"
#include <memory>
#include <string>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

bool valid_host(const std::string& input);
bool resolve_host(const char* host, sockaddr_storage& dest);
Sample parse_legacy(const std::string& text);
class Probe {
    struct IcmpRequest;
    std::unique_ptr<IcmpRequest> request;
    sockaddr_storage address{};
    std::string resolved_host, numeric_address;
    ULONGLONG refresh_at = 0;
public:
    Probe();
    Probe(const Probe&) = delete;
    ~Probe();
    Sample send(const char* host, bool native, HANDLE stop);
    const std::string& endpoint() const { return numeric_address; }
};
