#include "ping.h"
#include <iphlpapi.h>
#include <icmpapi.h>
#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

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
    static const std::string path = [] {
        char system_dir[MAX_PATH];
        UINT size = GetSystemDirectoryA(system_dir,MAX_PATH);
        if (!size || size >= MAX_PATH) return std::string{};
        return std::string(system_dir,size)+"\\ping.exe";
    }();
    if (path.empty() || ip.empty() || WaitForSingleObject(stop,0)!=WAIT_TIMEOUT) return error;
    char cmd[NI_MAXHOST+32];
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
        CreateProcessA(path.c_str(),cmd,nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi);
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
    } else if (TerminateProcess(pi.hProcess,1)) {
        WaitForSingleObject(pi.hProcess,INFINITE);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(read);
    return result;
}

struct Probe::IcmpRequest {
    const int family;
    const HANDLE icmp;
    const HANDLE ready = CreateEventW(nullptr,FALSE,FALSE,nullptr);
    sockaddr_in6 source{}, destination{};
    char payload[16] = "Ping Monitor";
    alignas(std::max_align_t) unsigned char reply[256];

    explicit IcmpRequest(int family)
        : family(family), icmp(family==AF_INET ? IcmpCreateFile() : Icmp6CreateFile()) {
        source.sin6_family = AF_INET6;
    }

    ~IcmpRequest() {
        if (icmp != INVALID_HANDLE_VALUE) IcmpCloseHandle(icmp);
        if (ready) CloseHandle(ready);
    }

    static void CALLBACK completed(PTP_CALLBACK_INSTANCE, void* context, PTP_WAIT wait, TP_WAIT_RESULT) {
        CloseThreadpoolWait(wait);
        delete static_cast<IcmpRequest*>(context);
    }
};

Probe::Probe() = default;
Probe::~Probe() = default;

Sample Probe::send(const char* host, bool native, HANDLE stop) {
    const Sample stopped{0,0,Status::Local};
    if (WaitForSingleObject(stop,0)!=WAIT_TIMEOUT) return stopped;
    if (resolved_host!=host || GetTickCount64() >= refresh_at) {
        resolved_host = host;
        bool ok = resolve_host(host,address);
        refresh_at = GetTickCount64() + (ok ? 60000 : 5000);
        char ip[NI_MAXHOST];
        numeric_address.clear();
        if (ok && !getnameinfo(reinterpret_cast<const sockaddr*>(&address),
                address.ss_family==AF_INET ? sizeof(sockaddr_in) : sizeof(sockaddr_in6),
                ip,sizeof ip,nullptr,0,NI_NUMERICHOST)) numeric_address = ip;
    }
    if (WaitForSingleObject(stop,0)!=WAIT_TIMEOUT) return stopped;
    if (!address.ss_family) return {0,0,Status::Dns};
    if (!native) return legacy(numeric_address,stop);
    if (!request || request->family != address.ss_family)
        request = std::make_unique<IcmpRequest>(address.ss_family);
    auto& echo = *request;
    if (echo.icmp == INVALID_HANDLE_VALUE || !echo.ready) {
        request.reset();
        return legacy(numeric_address,stop);
    }

    auto& buf = echo.reply;
    std::memset(buf,0,sizeof buf);
    bool ipv4 = echo.family == AF_INET;
    if (!ipv4) std::memcpy(&echo.destination,&address,sizeof echo.destination);
    ResetEvent(echo.ready);
    DWORD count = ipv4
        ? IcmpSendEcho2(echo.icmp,echo.ready,nullptr,nullptr,
                        reinterpret_cast<const sockaddr_in*>(&address)->sin_addr.s_addr,
                        echo.payload,sizeof echo.payload,nullptr,buf,sizeof buf,3000)
        : Icmp6SendEcho2(echo.icmp,echo.ready,nullptr,nullptr,&echo.source,&echo.destination,
                         echo.payload,sizeof echo.payload,nullptr,buf,sizeof buf,3000);
    DWORD status = count ? IP_SUCCESS : GetLastError();
    if (status == ERROR_IO_PENDING) {
        HANDLE events[] = {stop,echo.ready};
        if (WaitForMultipleObjects(2,events,FALSE,INFINITE) != WAIT_OBJECT_0+1) {
            // Closing the ICMP handle can block until the timeout. Give the
            // thread pool ownership of the handle and buffers until completion.
            if (auto wait = CreateThreadpoolWait(IcmpRequest::completed,&echo,nullptr)) {
                HANDLE ready = echo.ready;
                request.release();
                SetThreadpoolWait(wait,ready,nullptr);
            } else {
                WaitForSingleObject(echo.ready,INFINITE);
            }
            return stopped;
        }
        count = ipv4 ? IcmpParseReplies(buf,sizeof buf) : Icmp6ParseReplies(buf,sizeof buf);
        status = count ? IP_SUCCESS : GetLastError();
    } else if (status == ERROR_NOT_SUPPORTED || status == ERROR_ACCESS_DENIED) {
        return legacy(numeric_address,stop);
    }
    DWORD rtt = 0;
    if (count) {
#ifdef _WIN64
        using IPv4Reply = ICMP_ECHO_REPLY32;
#else
        using IPv4Reply = ICMP_ECHO_REPLY;
#endif
        if (ipv4) {
            IPv4Reply reply;
            memcpy(&reply,buf,sizeof reply);
            status = reply.Status;
            rtt = reply.RoundTripTime;
        } else {
            ICMPV6_ECHO_REPLY reply;
            memcpy(&reply,buf,sizeof reply);
            status = reply.Status;
            rtt = reply.RoundTripTime;
        }
    }
    if (count && status == IP_SUCCESS) return {0,int(rtt),Status::Ok};
    if (status == IP_REQ_TIMED_OUT || status == ERROR_TIMEOUT) return {0,0,Status::Timeout};
    if ((status>=IP_DEST_NET_UNREACHABLE && status<=IP_DEST_PORT_UNREACHABLE) ||
        status==IP_TTL_EXPIRED_TRANSIT || status==IP_BAD_ROUTE || status==IP_DEST_UNREACHABLE)
        return {0,0,Status::Unreachable};
    return {0,0,Status::Local};
}
