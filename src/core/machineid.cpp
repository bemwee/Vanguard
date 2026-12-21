#include "machineid.h"
#include <cctype>
#include <cstdio>
#include <vector>
#include "config.h"
#include "crypto.h"
#include "util.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#pragma comment(lib, "advapi32.lib")
#else
#include <unistd.h>
#endif

namespace vg {

std::string machineIdFrom(const std::string& raw) {
    std::string h = hexEncode(sha256("vanguard-salt-v11|" + raw)).substr(0, 12);
    for (char& c : h)
        c = (char)toupper((unsigned char)c);
    return "VM-" + h;
}

bool validMachineId(const std::string& id) {
    if (id.size() != 15 || id.compare(0, 3, "VM-") != 0)
        return false;
    for (size_t i = 3; i < id.size(); i++) {
        char c = id[i];
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F')))
            return false;
    }
    return true;
}

std::string rawMachineInfo() {
    std::vector<std::string> parts;
#ifdef _WIN32
    char guid[128] = {0};
    DWORD n = sizeof guid;
    if (RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography", "MachineGuid",
                     RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, guid, &n) == ERROR_SUCCESS)
        parts.push_back(guid);
    DWORD serial = 0;
    if (GetVolumeInformationA("C:\\", nullptr, 0, &serial, nullptr, nullptr, nullptr, 0)) {
        char b[16];
        std::snprintf(b, sizeof b, "%08lX", (unsigned long)serial);
        parts.push_back(b);
    }
    char name[256] = {0};
    DWORD nl = sizeof name;
    if (GetComputerNameA(name, &nl))
        parts.push_back(name);
#else
    std::string id;
    if (readFile("/etc/machine-id", id))
        parts.push_back(trim(id));
    char host[256] = {0};
    if (gethostname(host, sizeof host - 1) == 0)
        parts.push_back(host);
#endif
    std::string out;
    for (const auto& p : parts) {
        if (p.empty())
            continue;
        if (!out.empty())
            out += "|";
        out += p;
    }
    return out;
}

std::string machineId() {
    std::string raw = rawMachineInfo();
    // nothing readable (very rare): keep one random id per install, so it still stays the
    if (raw.empty()) {
        // same
        std::string file = pathJoin(dataDir(), "machine.id"), saved;
        if (!readFile(file, saved) || trim(saved).size() < 16) {
            saved = randomHex(16);
            makeDirs(dataDir());
            atomicWrite(file, saved);
        }
        raw = "install|" + trim(saved);
    }
    return machineIdFrom(raw);
}

// namespace vg
}  // namespace vg
