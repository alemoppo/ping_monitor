#pragma once
#include "model.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

bool valid_host(const std::string& input);
bool resolve_host(const char* host, sockaddr_storage& dest);
Sample parse_legacy(const std::string& text);
class Probe {
    HANDLE icmp = INVALID_HANDLE_VALUE;
    sockaddr_storage address{};
    ULONGLONG refresh_at = 0;
    int family = 0;
public:
    Probe() = default;
    Probe(const Probe&) = delete;
    ~Probe();
    Sample send(const char* host, bool native, HANDLE stop);
    std::string endpoint() const;
};
