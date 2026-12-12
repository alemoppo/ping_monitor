#include "ping.h"
#include <iphlpapi.h>
#include <icmpapi.h>
#include <algorithm>
#include <cctype>
#include <cstdlib>

bool valid_host(const std::string& s) {
    if (s.empty() || s.size() >= 128 || s[0]=='-' || s[0]=='.') return false;
    return s.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-._:%") == std::string::npos;
}

bool resolve_host(const char* host, sockaddr_storage& dest) {
    dest = {};
    if (!valid_host(host)) return false;
    addrinfo hints{}, *list = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host,nullptr,&hints,&list)) return false;
    for (auto p=list;p;p=p->ai_next) {
        if ((p->ai_family == AF_INET || p->ai_family == AF_INET6) && p->ai_addrlen <= sizeof dest) {
            memcpy(&dest,p->ai_addr,p->ai_addrlen);
            if (p->ai_family == AF_INET) break;
        }
    }
    freeaddrinfo(list);
    return dest.ss_family != AF_UNSPEC;
}

Sample parse_legacy(const std::string& text) {
    for (auto token : {"time=", "time<", "durata=", "durata<"}) {
        size_t pos = text.find(token);
        if (pos == std::string::npos) continue;
        const char* value = text.c_str()+pos+strlen(token);
        char* end = nullptr;
        long ms = strtol(value,&end,10);
        if (value == end || ms < 0 || ms > 60000) break;
        while (*end == ' ') ++end;
        if (strncmp(end,"ms",2)) break;
        return {0, strchr(token,'<') ? 0 : int(ms), Status::Ok};
    }
    if (text.find("Richiesta scaduta") != std::string::npos || text.find("Request timed out") != std::string::npos)
        return {0,0,Status::Timeout};
    if (text.find("unreachable") != std::string::npos || text.find("non raggiungibile") != std::string::npos)
        return {0,0,Status::Unreachable};
    return {0,0,Status::Parse};
}

static Sample legacy(const std::string& ip, HANDLE stop) {
    const Sample error{0,0,Status::Local};
    char path[MAX_PATH], cmd[512];
    UINT len = GetSystemDirectoryA(path,MAX_PATH);
    if (!len || len >= MAX_PATH-10) return error;
    strcat(path,"\\ping.exe");
    snprintf(cmd,sizeof cmd,"ping.exe -n 1 -w 3000 %s",ip.c_str());
    SECURITY_ATTRIBUTES sa{sizeof sa,nullptr,TRUE};
    HANDLE read,write;
    if (!CreatePipe(&read,&write,&sa,0)) return error;
    STARTUPINFOA si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = write;
    PROCESS_INFORMATION pi{};
    bool started = SetHandleInformation(read,HANDLE_FLAG_INHERIT,0) &&
        CreateProcessA(path,cmd,nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi);
    CloseHandle(write);
    if (!started) { CloseHandle(read); return error; }
    HANDLE wait[] = {stop,pi.hProcess};
    Sample result = error;
    if (WaitForMultipleObjects(2,wait,FALSE,5000) == WAIT_OBJECT_0+1) {
        char buf[4096];
        DWORD available = 0, bytes = 0;
        if (PeekNamedPipe(read,nullptr,0,nullptr,&available,nullptr) && available &&
            ReadFile(read,buf,std::min<DWORD>(sizeof buf,available),&bytes,nullptr))
            result = parse_legacy(std::string(buf,bytes));
    } else TerminateProcess(pi.hProcess,1);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(read);
    return result;
}

Probe::~Probe() {
    if (icmp != INVALID_HANDLE_VALUE) IcmpCloseHandle(icmp);
}
std::string Probe::endpoint() const {
    char ip[NI_MAXHOST]{};
    if (!address.ss_family || getnameinfo(reinterpret_cast<const sockaddr*>(&address),
            address.ss_family==AF_INET ? sizeof(sockaddr_in) : sizeof(sockaddr_in6),
            ip,sizeof ip,nullptr,0,NI_NUMERICHOST)) return {};
    return ip;
}

Sample Probe::send(const char* host, bool native, HANDLE stop) {
    if (GetTickCount64() >= refresh_at) {
        bool ok = resolve_host(host,address);
        refresh_at = GetTickCount64() + (ok ? 60000 : 5000);
    }
    if (!address.ss_family) return {0,0,Status::Dns};
    if (WaitForSingleObject(stop,0)!=WAIT_TIMEOUT) return {0,0,Status::Local};
    if (!native) return legacy(endpoint(),stop);
    if (family != address.ss_family || icmp == INVALID_HANDLE_VALUE) {
        if (icmp != INVALID_HANDLE_VALUE) IcmpCloseHandle(icmp);
        family = address.ss_family;
        icmp = family == AF_INET ? IcmpCreateFile() : Icmp6CreateFile();
    }
    if (icmp == INVALID_HANDLE_VALUE) return {0,0,Status::Local};
    alignas(ICMP_ECHO_REPLY) unsigned char buf[256]{};
    char payload[16] = "Ping Monitor";
    DWORD status, rtt;
    if (family == AF_INET) {
        auto ip = reinterpret_cast<sockaddr_in*>(&address)->sin_addr.s_addr;
        auto reply = reinterpret_cast<ICMP_ECHO_REPLY*>(buf);
        DWORD count = IcmpSendEcho(icmp,ip,payload,sizeof payload,nullptr,buf,sizeof buf,3000);
        status = count ? reply->Status : GetLastError();
        rtt = reply->RoundTripTime;
    } else {
        sockaddr_in6 src{};
        src.sin6_family = AF_INET6;
        auto dst = reinterpret_cast<sockaddr_in6*>(&address);
        auto reply = reinterpret_cast<ICMPV6_ECHO_REPLY*>(buf);
        DWORD count = Icmp6SendEcho2(icmp,nullptr,nullptr,nullptr,&src,dst,payload,sizeof payload,
                                     nullptr,buf,sizeof buf,3000);
        status = count ? reply->Status : GetLastError();
        rtt = reply->RoundTripTime;
    }
    if (status == IP_SUCCESS) return {0,int(rtt),Status::Ok};
    if (status == IP_REQ_TIMED_OUT || status == ERROR_TIMEOUT) return {0,0,Status::Timeout};
    if ((status>=IP_DEST_NET_UNREACHABLE && status<=IP_DEST_PORT_UNREACHABLE) ||
        status==IP_TTL_EXPIRED_TRANSIT || status==IP_BAD_ROUTE)
        return {0,0,Status::Unreachable};
    return {0,0,Status::Local};
}
