#pragma once
#include "settings.h"

namespace panda {
// One local X1 Carbon. An empty address means the pairing has been removed.
struct PrinterConfig {
    char ip[16]{}, serial[33]{}, code[9]{};
    bool enabled{};
};

inline bool printerAddress(const char *text) {
    unsigned octets[4]{};
    for (unsigned i = 0; i < 4; ++i) {
        const char *start = text;
        while (*text >= '0' && *text <= '9') {
            octets[i] = octets[i] * 10 + (*text++ - '0');
            if (octets[i] > 255 || text - start > 3) return false;
        }
        if (text == start || (*start == '0' && text - start > 1)) return false;
        if (i < 3 && *text++ != '.') return false;
    }
    return !*text && (octets[0] == 10 ||
        (octets[0] == 172 && octets[1] >= 16 && octets[1] <= 31) ||
        (octets[0] == 192 && octets[1] == 168));
}

inline bool readPrinter(const cJSON *o, PrinterConfig &out, const PrinterConfig *existing = nullptr) {
    if (!cJSON_IsObject(o) || cJSON_GetArraySize(o) != 4 ||
        !cJSON_IsBool(field(o, "enabled")) || !cJSON_IsString(field(o, "code"))) return false;
    auto ip = str(o, "ip"), serial = str(o, "serial"), code = str(o, "code");
    if (!printerAddress(ip) || strlen(serial) < 8 || strlen(serial) >= sizeof(out.serial) ||
        strspn(serial, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ") != strlen(serial)) return false;
    if (!*code && existing && !strcmp(serial, existing->serial)) code = existing->code;
    if (strlen(code) != 8) return false;
    for (auto p = code; *p; ++p) if (*p < 33 || *p > 126) return false;
    PrinterConfig next{};
    strcpy(next.ip, ip);
    strcpy(next.serial, serial);
    strcpy(next.code, code);
    next.enabled = cJSON_IsTrue(field(o, "enabled"));
    out = next;
    return true;
}

inline void writePrinter(cJSON *o, const PrinterConfig &p, bool includeSecret = false) {
    cJSON_AddStringToObject(o, "ip", p.ip);
    cJSON_AddStringToObject(o, "serial", p.serial);
    cJSON_AddBoolToObject(o, "enabled", p.enabled);
    if (includeSecret) cJSON_AddStringToObject(o, "code", p.code);
}
} // namespace panda
