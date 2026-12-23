#pragma once
#include "printer_config.h"

namespace panda {
struct Credentials {
    char ssid[33]{}, password[64]{};
    uint8_t salt[16]{}, digest[32]{};
};

inline bool validAdminPassword(const char *password) {
    if (strlen(password) > 96) return false;
    // Count UTF-8 code points, so four bytes need not mean four characters.
    unsigned characters = 0;
    for (auto p = password; *p; ++p)
        if ((*p & 0xc0) != 0x80) ++characters;
    return characters >= 4;
}

inline bool validWifi(const char *ssid, const char *password) {
    auto n = strlen(password);
    return *ssid && strlen(ssid) <= 32 && (!n || (n >= 8 && n <= 63));
}

namespace backup {
constexpr char format[] = "PandaLED-v1.5";
constexpr char digits[] = "0123456789abcdef";

template<size_t N>
inline void addHex(cJSON *obj, const char *key, const uint8_t (&data)[N]) {
    char text[2*N+1]{};
    for (size_t i = 0; i < N; ++i) {
        text[2*i] = digits[data[i] >> 4];
        text[2*i+1] = digits[data[i] & 15];
    }
    cJSON_AddStringToObject(obj, key, text);
}
template<size_t N>
inline bool readHex(const char *text, uint8_t (&out)[N]) {
    if (strlen(text) != 2*N) return false;
    for (size_t i = 0; i < N; ++i) {
        auto hi = strchr(digits, text[2*i]), lo = strchr(digits, text[2*i+1]);
        if (!hi || !lo) return false;
        out[i] = uint8_t((hi-digits)*16 + (lo-digits));
    }
    return true;
}

inline Json create(const Settings &profile, const Credentials &cfg, const PrinterConfig &printer = {}) {
    auto doc = json();
    auto root = doc.get();
    cJSON_AddStringToObject(root, "format", format);
    cJSON_AddNumberToObject(root, "version", *printer.ip ? 2 : 1);
    cJSON_AddItemToObject(root, "profile", encode(profile).release());
    auto wifi = cJSON_AddObjectToObject(root, "wifi");
    cJSON_AddStringToObject(wifi, "ssid", cfg.ssid);
    cJSON_AddStringToObject(wifi, "password", cfg.password);
    auto admin = cJSON_AddObjectToObject(root, "admin");
    addHex(admin, "salt", cfg.salt);
    addHex(admin, "digest", cfg.digest);
    if (*printer.ip) writePrinter(cJSON_AddObjectToObject(root, "printer"), printer, true);
    else cJSON_AddNullToObject(root, "printer");
    return doc;
}

inline bool parse(const cJSON *root, Settings &profile, Credentials &cfg, PrinterConfig *printer = nullptr) {
    unsigned version;
    auto wifi = field(root, "wifi"), admin = field(root, "admin");
    auto ssid = str(wifi, "ssid"), pass = str(wifi, "password");
    Credentials next{};
    PrinterConfig paired{};
    if (!cJSON_IsObject(root) || cJSON_GetArraySize(root) != 6 ||
        strcmp(str(root, "format"), format) || !number(field(root, "version"), 1, 2, version) ||
        (version == 1 ? !cJSON_IsNull(field(root, "printer")) :
            (!printer || !readPrinter(field(root, "printer"), paired))) ||
        !cJSON_IsObject(wifi) || cJSON_GetArraySize(wifi) != 2 ||
        !cJSON_IsString(field(wifi, "password")) || !validWifi(ssid, pass) ||
        !cJSON_IsObject(admin) || cJSON_GetArraySize(admin) != 2 ||
        !readHex(str(admin, "salt"), next.salt) || !readHex(str(admin, "digest"), next.digest) ||
        !decode(field(root, "profile"), profile)) return false;
    strcpy(next.ssid, ssid);
    strcpy(next.password, pass);
    cfg = next;
    if (printer) *printer = paired;
    return true;
}
} // namespace backup
} // namespace panda
