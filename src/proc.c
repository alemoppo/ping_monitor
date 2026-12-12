#include "proc.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <tlhelp32.h>
#include <iphlpapi.h>
#include <stdio.h>
#include <string.h>

int is_valid_ip(const char* s) {
    if (!s || !s[0]) return 0;

    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_flags = AI_NUMERICHOST;

    int ok = (getaddrinfo(s, NULL, &hints, &res) == 0);
    if (res) freeaddrinfo(res);
    return ok;
}

static int add_unique(char ips[PROC_MAX_IPS][PROC_IP_LEN], int* count, const char* ip) {
    if (*count >= PROC_MAX_IPS) return 0;
    for (int i = 0; i < *count; i++) {
        if (strcmp(ips[i], ip) == 0) return 0;
    }
    snprintf(ips[*count],PROC_IP_LEN,"%s",ip);
    (*count)++;
    return 1;
}

static int is_useful_ipv4(DWORD addr) {
    unsigned int b0 = addr & 0xff;
    unsigned int b1 = (addr >> 8) & 0xff;
    if (b0 == 0) return 0;
    if (b0 == 127) return 0;
    if (b0 == 255) return 0;
    if (b0 >= 224 && b0 <= 239) return 0;
    if (b0 == 169 && b1 == 254) return 0;
    return 1;
}

static void addr_to_str(DWORD addr, char* out, size_t len) {
    struct in_addr in;
    in.s_addr = addr;
    if (!InetNtopA(AF_INET, &in, out, (DWORD)len))
        out[0] = '\0';
}

static int name_matches(const char* exe, const char* input) {
    if (_stricmp(exe, input) == 0) return 1;
    char with_exe[260];
    snprintf(with_exe, sizeof(with_exe), "%s.exe", input);
    return _stricmp(exe, with_exe) == 0;
}

int resolve_process_ips(const char* process_name, char ips[PROC_MAX_IPS][PROC_IP_LEN], int* count) {
    *count = 0;
    if (!process_name || !process_name[0]) return 0;

    DWORD pids[256];
    int npid = 0;

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;

    PROCESSENTRY32 pe;
    pe.dwSize = sizeof(pe);
    if (Process32First(snap, &pe)) {
        do {
            if (name_matches(pe.szExeFile, process_name)) {
                if (npid < 256) pids[npid++] = pe.th32ProcessID;
            }
        } while (Process32Next(snap, &pe));
    }
    CloseHandle(snap);

    if (npid == 0) return -1;

    char found[PROC_MAX_IPS][PROC_IP_LEN];
    int nfound = 0;

    ULONG size = 0;
    if (GetExtendedTcpTable(NULL, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) == ERROR_INSUFFICIENT_BUFFER && size > 0) {
        MIB_TCPTABLE_OWNER_PID* tbl = (MIB_TCPTABLE_OWNER_PID*)malloc(size);
        if (tbl) {
            if (GetExtendedTcpTable(tbl, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) == NO_ERROR) {
                for (DWORD i = 0; i < tbl->dwNumEntries; i++) {
                    MIB_TCPROW_OWNER_PID* r = &tbl->table[i];
                    if (r->dwState != MIB_TCP_STATE_ESTAB || !is_useful_ipv4(r->dwRemoteAddr)) continue;
                    int match = 0;
                    for (int k = 0; k < npid; k++) {
                        if (r->dwOwningPid == pids[k]) { match = 1; break; }
                    }
                    if (!match) continue;
                    char buf[PROC_IP_LEN];
                    addr_to_str(r->dwRemoteAddr, buf, sizeof(buf));
                    if (buf[0]) add_unique(found, &nfound, buf);
                }
            }
            free(tbl);
        }
    }

    // The Windows UDP owner table only contains local bindings.
    for (int i = 0; i < nfound; i++)
        memcpy(ips[i], found[i], PROC_IP_LEN);
    *count = nfound;
    return nfound;
}

int default_gateway(char ip[PROC_IP_LEN]) {
    MIB_IPFORWARDROW route{};
    if (GetBestRoute(inet_addr("8.8.8.8"),0,&route) != NO_ERROR || !route.dwForwardNextHop)
        return 0;
    addr_to_str(route.dwForwardNextHop, ip, PROC_IP_LEN);
    return ip[0] != 0;
}
