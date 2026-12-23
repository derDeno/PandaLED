#include "device.h"
#include "console.h"
#include "sessions.h"
#include <esp_app_desc.h>
#include <esp_http_server.h>
#include <esp_ota_ops.h>
#include <esp_random.h>
#include <esp_flash.h>
#include <esp_chip_info.h>
#include <esp_app_format.h>
#include <lwip/sockets.h>
#include <psa/crypto.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string_view>

#if !CONFIG_SECURE_SIGNED_ON_UPDATE || !CONFIG_SECURE_SIGNED_APPS_RSA_SCHEME || !CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
#error "Regenerate sdkconfig from sdkconfig.defaults for signed OTA with rollback"
#endif
#if CONFIG_SECURE_BOOT
#error "PandaLED does not provision hardware secure boot"
#endif

namespace panda {
namespace {
using Req = httpd_req_t *;
constexpr uint8_t page[] = {
#include "../.pio/ui.inc"
};
Sessions sessions;
Time nextLogin = 0;
constexpr char sessionKey[] = "sessions1";
constexpr char clearCookie[] = "pled=; Path=/api; Max-Age=0; HttpOnly; SameSite=Strict";

esp_err_t reply(Req r, const char *data, const char *status = "200 OK") {
    httpd_resp_set_status(r, status);
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_sendstr(r, data);
}
esp_err_t sendJson(Req r, Json obj) {
    auto buf = cJSON_PrintUnformatted(obj.get());
    if (!buf) return reply(r, "{}", "503 Busy");
    auto result = reply(r, buf);
    cJSON_free(buf);
    return result;
}
esp_err_t fail(Req r, const char *msg, const char *code = "400 Bad Request") {
    auto obj = json();
    cJSON_AddStringToObject(obj.get(), "error", msg);
    auto buf = cJSON_PrintUnformatted(obj.get());
    reply(r, buf ? buf : "{}", code);
    cJSON_free(buf);
    return ESP_FAIL; // close even when a rejected upload still has a request body
}

bool derive(const char *password, const uint8_t salt[16], uint8_t digest[32]) {
    auto op = psa_key_derivation_operation_init();
    const auto pwd = reinterpret_cast<const uint8_t *>(password);
    bool ok = psa_key_derivation_setup(&op, PSA_ALG_PBKDF2_HMAC(PSA_ALG_SHA_256)) == PSA_SUCCESS &&
        psa_key_derivation_input_integer(&op, PSA_KEY_DERIVATION_INPUT_COST, 20000) == PSA_SUCCESS &&
        psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_SALT, salt, 16) == PSA_SUCCESS &&
        psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_PASSWORD, pwd, strlen(password)) == PSA_SUCCESS &&
        psa_key_derivation_output_bytes(&op, digest, 32) == PSA_SUCCESS;
    psa_key_derivation_abort(&op);
    return ok;
}
bool changePassword(Credentials &cfg, const char *password) {
    if (!validAdminPassword(password)) return false;
    esp_fill_random(cfg.salt, 16);
    return derive(password, cfg.salt, cfg.digest);
}
bool equal(const uint8_t *a, const uint8_t *b, size_t size) {
    volatile uint8_t diff = 0;
    for (size_t i = 0; i < size; ++i) diff = diff | (a[i] ^ b[i]);
    return !diff;
}
bool verifyAdmin(const char *password) {
    nextLogin = nowMs() + 2000;
    uint8_t hash[32];
    if (strlen(password) <= 96 && derive(password, saved.salt, hash) &&
        equal(hash, saved.digest, sizeof(hash))) {
        nextLogin = 0;
        return true;
    }
    logLine("Anmeldung fehlgeschlagen", true);
    return false;
}
bool saveSessions(const Sessions &next) {
    if (!store(sessionKey, &next, sizeof(next))) return false;
    sessions = next;
    return true;
}

bool clearSessions(Req r) {
    if (!saveSessions({})) return false;
    httpd_resp_set_hdr(r, "Set-Cookie", clearCookie);
    return true;
}

struct BrowserSession {
    char token[49]{};
    char cookie[128]{};
    Sessions::Digest digest{};

    bool hash() {
        size_t length = 0;
        return psa_hash_compute(PSA_ALG_SHA_256, reinterpret_cast<const uint8_t *>(token),
            sizeof(token)-1, digest.data(), digest.size(), &length) == PSA_SUCCESS && length == digest.size();
    }

    int lookup(Req r) {
        size_t size = sizeof(token);
        if (setup || httpd_req_get_cookie_val(r, "pled", token, &size) != ESP_OK ||
            size != sizeof(token) || strspn(token, backup::digits) != sizeof(token)-1 || !hash()) return -1;
        return sessions.find(digest);
    }

    // The header storage must outlive httpd_resp_send().
    bool remember(Req r) {
        snprintf(cookie, sizeof(cookie), "pled=%s; Path=/api; Max-Age=31536000; HttpOnly; SameSite=Strict", token);
        return httpd_resp_set_hdr(r, "Set-Cookie", cookie) == ESP_OK;
    }
};

esp_err_t login(Req r, const char *password, int previous) {
    if (nowMs() < nextLogin) return fail(r, "Bitte kurz warten.", "429 Too Many Requests");
    if (!verifyAdmin(password))
        return fail(r, "Passwort ungültig.", "401 Unauthorized");
    BrowserSession browser;
    uint8_t random[24];
    esp_fill_random(random, sizeof(random));
    for (unsigned i = 0; i < sizeof(random); ++i) {
        browser.token[2*i] = backup::digits[random[i] >> 4];
        browser.token[2*i+1] = backup::digits[random[i] & 15];
    }
    if (!browser.hash()) return fail(r, "Anmeldung fehlgeschlagen.", "500 Internal Server Error");
    auto next = sessions;
    if (previous >= 0) next.remove(previous);
    next.add(browser.digest, saved.salt);
    if (!saveSessions(next) || !browser.remember(r))
        return fail(r, "Anmeldung konnte nicht gespeichert werden.", "500 Internal Server Error");
    return reply(r, "{}");
}
bool localHost(Req r) {
    sockaddr_storage local{};
    socklen_t len = sizeof(local);
    if (getsockname(httpd_req_to_sockfd(r), reinterpret_cast<sockaddr *>(&local), &len)) return false;
    in_addr address{};
    if (local.ss_family == AF_INET) address = reinterpret_cast<sockaddr_in *>(&local)->sin_addr;
#if CONFIG_LWIP_IPV6
    else if (local.ss_family == AF_INET6) {
        auto &addr = reinterpret_cast<sockaddr_in6 *>(&local)->sin6_addr;
        if (!IN6_IS_ADDR_V4MAPPED(&addr)) return false;
        memcpy(&address, addr.s6_addr + 12, 4);
    }
#endif
    else return false;
    if (setup && address.s_addr != inet_addr("192.168.4.1")) return false;
    char host[96]{}, ip[16]{}, domain[48]{};
    if (httpd_req_get_hdr_value_str(r, "Host", host, sizeof(host)) != ESP_OK) return false;
    if (auto port = strchr(host, ':')) *port = 0;
    auto name = hostname();
    snprintf(domain, sizeof(domain), "%s.local", name);
    inet_ntoa_r(address, ip, sizeof(ip));
    return !strcmp(host, ip) || (!setup && *name && (!strcasecmp(host, name) || !strcasecmp(host, domain)));
}
esp_err_t landing(Req r) {
    if (!localHost(r) || (setup && strcmp(r->uri, "/"))) {
        if (!setup) return fail(r, "Unbekannter Host", "403 Forbidden");
        if (!strcmp(r->uri, "/hotspot-detect.html") || !strcmp(r->uri, "/library/test/success.html")) {
            httpd_resp_set_type(r, "text/html");
            httpd_resp_set_hdr(r, "Cache-Control", "no-store");
            return httpd_resp_sendstr(r, "<meta http-equiv='refresh' content='0;url=http://192.168.4.1/'>"
                                         "<a href='http://192.168.4.1/'>PandaLED</a>");
        }
        httpd_resp_set_status(r, "302 Found");
        httpd_resp_set_hdr(r, "Location", "http://192.168.4.1/");
        httpd_resp_set_hdr(r, "Cache-Control", "no-store");
        return httpd_resp_sendstr(r, "<a href='http://192.168.4.1/'>PandaLED</a>");
    }
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    httpd_resp_set_hdr(r, "Content-Encoding", "gzip");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    httpd_resp_set_hdr(r, "X-Frame-Options", "DENY");
    httpd_resp_set_hdr(r, "Referrer-Policy", "no-referrer");
    return httpd_resp_send(r, reinterpret_cast<const char *>(page), sizeof(page));
}

Json status() {
    auto result = json();
    auto o = result.get();
    networkStatus(o);
    printerStatus(o);
    auto desc = esp_app_get_description();
    cJSON_AddStringToObject(o, "version", desc->version);
    cJSON_AddStringToObject(o, "project", desc->project_name);
    cJSON_AddStringToObject(o, "idf", desc->idf_ver);
    cJSON_AddStringToObject(o, "serial", board.serial);
    cJSON_AddStringToObject(o, "revision", board.revision);
    cJSON_AddBoolToObject(o, "revisionKnown", board.revisionKnown);
    cJSON_AddStringToObject(o, "slot", esp_ota_get_running_partition()->label);
    cJSON_AddNumberToObject(o, "uptime", nowMs()/1000);
    cJSON_AddNumberToObject(o, "heap", esp_get_free_heap_size());
    cJSON_AddNumberToObject(o, "minHeap", esp_get_minimum_free_heap_size());
    cJSON_AddNumberToObject(o, "reset", esp_reset_reason());
    cJSON_AddNumberToObject(o, "budget", profile::stripBudgetMa);
    uint32_t flash = 0;
    esp_flash_get_physical_size(nullptr, &flash);
    cJSON_AddNumberToObject(o, "flash", flash);
    std::lock_guard lock(control);
    cJSON_AddBoolToObject(o, "on", lights.on() && !automation.blocked());
    cJSON_AddBoolToObject(o, "boot", lights.stripBooting() && !automation.blocked());
    cJSON_AddNumberToObject(o, "stripLock", int(automation.lock));
    cJSON_AddStringToObject(o, "stripEvent", automation.source(true));
    cJSON_AddStringToObject(o, "analogEvent", automation.source(false));
    cJSON_AddBoolToObject(o, "towerBoot", lights.towerBooting());
    cJSON_AddBoolToObject(o, "buzzing", lights.buzzing());
    cJSON_AddNumberToObject(o, "color", rgb(lights.color()));
    cJSON_AddNumberToObject(o, "white", lights.color().w);
    cJSON_AddNumberToObject(o, "brightness", lights.brightness());
    cJSON_AddBoolToObject(o, "down", down);
    cJSON_AddNumberToObject(o, "presses", presses);
    cJSON_AddStringToObject(o, "source", lastAction);
    cJSON_AddNumberToObject(o, "remaining", std::max<Time>(0, testUntil - nowMs()));
    auto a = cJSON_AddArrayToObject(o, "levels");
    for (auto v : frame.levels) cJSON_AddItemToArray(a, cJSON_CreateNumber(v));
    return result;
}

bool command(const char *text, bool test) {
    std::lock_guard lock(control);
    if (updating || restartAt) return false;
    if (automation.blocked() && (!strncmp(text, "light", 5) || !strcmp(text, "boot strip") ||
                                 !strcmp(text, "boot") || !strcmp(text, "toggle"))) return false;
    if (!webCommand(text, test, lights, nowMs(), testUntil)) return false;
    deferStrip = false;
    automation.manual(!strcmp(text, "off") || !strcmp(text, "strip off"),
                      !strcmp(text, "off") || !strcmp(text, "analog off"));
    lastAction = test ? "Test" : "WebUI";
    dirty = true;
    char line[90];
    snprintf(line, sizeof(line), "%s (%s)", lastAction, text);
    logLine(line);
    return true;
}

bool receive(Req r, void *target, size_t size) {
    auto out = static_cast<char *>(target);
    while (size) {
        auto n = httpd_req_recv(r, out, size);
        if (n <= 0) return false;
        size -= n;
        out += n;
    }
    return true;
}

esp_err_t upload(Req r) {
    auto partition = esp_ota_get_next_update_partition(nullptr);
    if (!partition || r->content_len < 8192 || r->content_len > partition->size ||
        r->content_len % 4096 != 0) return fail(r, "Ungültige Größe. Signierte firmware.bin auswählen.");
    static uint8_t buf[4096];
    if (!receive(r, buf, sizeof(buf))) return ESP_FAIL;
    esp_app_desc_t desc;
    memcpy(&desc, buf + sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t), sizeof(desc));
    if (buf[0] != ESP_IMAGE_HEADER_MAGIC || desc.magic_word != ESP_APP_DESC_MAGIC_WORD ||
        strncmp(desc.project_name, esp_app_get_description()->project_name, sizeof(desc.project_name)))
        return fail(r, "Bitte die Firmware für PandaLED V1.5 auswählen.");
    {
        std::lock_guard lock(control);
        if (restartAt || updating) return fail(r, "Gerät beschäftigt.");
        updating = dirty = true;
        dark = false;
        lights.off();
        testUntil = 0;
    }
    auto failed = [r]() {
        { std::lock_guard lock(control); updating = false; }
        logLine("OTA abgebrochen, bisherige Firmware bleibt aktiv", true);
        return fail(r, "Update fehlgeschlagen. Datei, Signatur und Verbindung prüfen.");
    };
    bool ready = false;
    for (int i = 0; i < 100 && !ready; ++i) {
        vTaskDelay(pdMS_TO_TICKS(10));
        std::lock_guard lock(control);
        ready = dark;
    }
    esp_ota_handle_t ota;
    if (!ready || esp_ota_begin(partition, OTA_WITH_SEQUENTIAL_WRITES, &ota) != ESP_OK) return failed();
    auto start = nowMs();
    for (size_t n = 0; n < r->content_len; n += sizeof(buf)) {
        if (nowMs() - start > 180000 || (n && !receive(r, buf, sizeof(buf))) ||
            esp_ota_write(ota, buf, sizeof(buf)) != ESP_OK) {
            esp_ota_abort(ota);
            return failed();
        }
    }
    if (esp_ota_end(ota) != ESP_OK || esp_ota_set_boot_partition(partition) != ESP_OK) return failed();
    logLine("OTA geprüft, starte neu");
    restartSoon();
    return reply(r, "{}");
}

// Bound cJSON recursion on the HTTP task, including during setup.
bool boundedJson(const char *p) {
    int depth = 0;
    bool quoted = false;
    for (; *p; ++p) {
        if (quoted && *p == '\\' && p[1]) { ++p; continue; }
        if (*p == '"') quoted = !quoted;
        if (quoted) continue;
        if ((*p == '{' || *p == '[') && ++depth > 8) return false;
        if ((*p == '}' || *p == ']') && --depth < 0) return false;
    }
    return !quoted && !depth;
}

esp_err_t restore(Req r, const cJSON *request, bool apply) {
    Settings profile;
    Credentials cfg{};
    PrinterConfig paired;
    if (!backup::parse(field(request, "backup"), profile, cfg, &paired))
        return fail(r, "Ungültige oder inkompatible PandaLED-Sicherung.");
    if (!apply) return sendJson(r, encode(profile));
    if (!cJSON_IsTrue(field(request, "confirm"))) return fail(r, "Bestätigung fehlt.");
    if (setup) {
        if (!testedWifi(cfg.ssid, cfg.password))
            return fail(r, "Bitte zuerst das WLAN testen.");
    } else if (cJSON_IsTrue(field(request, "keepWifi"))) {
        memcpy(cfg.ssid, saved.ssid, sizeof(cfg.ssid));
        memcpy(cfg.password, saved.password, sizeof(cfg.password));
    }
    if (!clearSessions(r) || !saveConfig(profile, cfg, paired)) return fail(r, "Speichern fehlgeschlagen.");
    restartSoon();
    return reply(r, "{}");
}

esp_err_t api(Req r) {
    char marker[12]{};
    if (!localHost(r) || httpd_req_get_hdr_value_str(r, "X-Panda", marker, sizeof(marker)) != ESP_OK ||
        strcmp(marker, "LED")) return fail(r, "Zugriff verweigert", "403 Forbidden");
    {
        std::lock_guard lock(control);
        if (restartAt) return fail(r, "Gerät startet neu.", "503 Restarting");
    }
    std::string_view path(r->uri);
    BrowserSession browser;
    const int session = browser.lookup(r);
    if (path == "/api/ota") {
        if (session < 0) return fail(r, "Bitte anmelden", "401 Unauthorized");
        return upload(r);
    }
    if (!r->content_len || r->content_len > 4096) return fail(r, "Ungültige Anfragegröße");
    std::unique_ptr<char[]> buffer(new(std::nothrow) char[r->content_len+1]{});
    auto body = buffer.get();
    if (!body || !receive(r, body, r->content_len) ||
        strlen(body) != r->content_len || strstr(body, "\\u0000") || !boundedJson(body))
        return fail(r, "Ungültige Anfrage");
    auto input = json(cJSON_ParseWithOpts(body, nullptr, true));
    buffer.reset();
    auto o = input.get();
    if (!cJSON_IsObject(o)) return fail(r, "Ungültiges JSON");
    if (path == "/api/hello") {
        auto result = json();
        cJSON_AddBoolToObject(result.get(), "setup", setup);
        cJSON_AddBoolToObject(result.get(), "signedIn", session >= 0);
        if (setup) networkStatus(result.get());
        else if (session >= 0) {
            browser.remember(r);
            // Only a verified cookie may unlock the initial page data.
            if (cJSON_IsTrue(field(o, "dashboard"))) {
                auto current = status();
                auto profile = encode(settings);
                if (!cJSON_AddItemToObject(result.get(), "status", current.get()))
                    return fail(r, "Status nicht verfügbar.", "503 Busy");
                current.release();
                if (!cJSON_AddItemToObject(result.get(), "profile", profile.get()))
                    return fail(r, "Profil nicht verfügbar.", "503 Busy");
                profile.release();
            }
        }
        return sendJson(r, std::move(result));
    }
    if (path == "/api/backup-check" || path == "/api/restore") {
        if (!setup && session < 0) return fail(r, "Bitte anmelden", "401 Unauthorized");
        return restore(r, o, path == "/api/restore");
    }
    if (setup) {
        if (path == "/api/scan") {
            auto list = scanWifi();
            if (!list) return fail(r, "WLAN-Suche nicht möglich. Bitte erneut versuchen.");
            return sendJson(r, std::move(list));
        }
        auto ssid = str(o, "ssid"), password = str(o, "password");
        if (path == "/api/try" && tryWifi(ssid, password)) return reply(r, "{}");
        if (path == "/api/save" && testedWifi(ssid, password)) {
            Credentials cfg{};
            strcpy(cfg.ssid, ssid);
            strcpy(cfg.password, password);
            if (!changePassword(cfg, str(o, "admin"))) return fail(r, "Das Admin-Passwort braucht mindestens vier Zeichen und darf höchstens 96 Byte lang sein.");
            if (!clearSessions(r) || !saveConfig(settings, cfg)) return fail(r, "Speichern fehlgeschlagen.");
            restartSoon();
            return reply(r, "{}");
        }
        return fail(r, "Bitte WLAN-Daten prüfen und Verbindung testen.");
    }
    if (path == "/api/login") return login(r, str(o, "admin"), session);
    if (session < 0) return fail(r, "Bitte anmelden", "401 Unauthorized");
    if (path == "/api/logout") {
        auto next = sessions;
        next.remove(session);
        if (!saveSessions(next)) return fail(r, "Abmelden fehlgeschlagen.", "500 Internal Server Error");
        httpd_resp_set_hdr(r, "Set-Cookie", clearCookie);
    }
    else if (path == "/api/status") return sendJson(r, status());
    else if (path == "/api/logs") return sendJson(r, readLogs());
    else if (path == "/api/profile") return sendJson(r, encode(settings));
    else if (path == "/api/printer" || path == "/api/printer-remove") {
        PrinterConfig next{};
        if (path == "/api/printer") {
            if (!readPrinter(o, next, &printer))
                return fail(r, "Private IPv4-Adresse, Seriennummer und achtstelligen LAN-Zugangscode prüfen.");
        } else if (!cJSON_IsTrue(field(o, "confirm"))) return fail(r, "Bestätigung fehlt.");
        if (!saveConfig(settings, saved, next)) return fail(r, "Speichern fehlgeschlagen.");
        printer = next;
        configurePrinter(next);
    }
    else if (path == "/api/backup") {
        if (nowMs() < nextLogin) return fail(r, "Bitte kurz warten.", "429 Too Many Requests");
        if (!verifyAdmin(str(o, "admin"))) return fail(r, "Admin-Passwort ungültig.", "403 Forbidden");
        auto result = backup::create(settings, saved, printer);
        Settings profile;
        Credentials cfg{};
        PrinterConfig paired;
        if (!backup::parse(result.get(), profile, cfg, &paired) || strcmp(paired.code, printer.code))
            return fail(r, "Sicherung fehlgeschlagen.");
        return sendJson(r, std::move(result));
    }
    else if (path == "/api/command") {
        if (!command(str(o, "command"), cJSON_IsTrue(field(o, "test"))))
            return fail(r, "Befehl abgelehnt. Ausgang, Belegung oder laufenden Signalton prüfen.");
    } else if (path == "/api/check" || path == "/api/profile-save") {
        Settings s;
        if (!decode(o, s)) return fail(r, "Profil ungültig. Version, Werte und doppelte Klemmen prüfen.");
        if (path == "/api/check") return sendJson(r, encode(s));
        if (!saveSettings(s)) return fail(r, "Speichern fehlgeschlagen.");
    } else if (path == "/api/password") {
        auto cfg = saved;
        if (!changePassword(cfg, str(o, "admin")))
            return fail(r, "Das Admin-Passwort braucht mindestens vier Zeichen und darf höchstens 96 Byte lang sein.");
        if (!clearSessions(r) || !saveConfig(settings, cfg))
            return fail(r, "Passwort konnte nicht gespeichert werden.");
        saved = cfg;
    } else if (path == "/api/ap-key") {
        auto result = json();
        cJSON_AddStringToObject(result.get(), "key", apKey);
        return sendJson(r, std::move(result));
    } else if (path == "/api/restart") restartSoon();
    else if (path == "/api/setup") {
        if (!requestSetup()) return fail(r, "Einrichtung fehlgeschlagen.");
    } else if (path == "/api/profile-reset") {
        if (!saveSettings(Settings{})) return fail(r, "Zurücksetzen fehlgeschlagen.");
    } else if (path == "/api/reset" || path == "/api/wifi-reset") {
        if (strcmp(str(o, "confirm"), "RESET")) return fail(r, "Bestätigung fehlt.");
        Credentials blank{};
        if (!clearSessions(r) || !(path == "/api/reset" ? clearStorage() : saveConfig(settings, blank)))
            return fail(r, "Zurücksetzen fehlgeschlagen.");
        restartSoon();
    } else return fail(r, "Unbekannte Aktion", "404 Not Found");
    return reply(r, "{}");
}
} // namespace

bool startWeb() {
    if (psa_crypto_init() != PSA_SUCCESS) return false;
    if (setup || !load(sessionKey, &sessions, sizeof(sessions)) || !sessions.matches(saved.salt))
        sessions = {};
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.uri_match_fn = httpd_uri_match_wildcard;
    cfg.lru_purge_enable = true;
    cfg.stack_size = 14336;
    cfg.max_open_sockets = 5;
    cfg.recv_wait_timeout = 10;
    httpd_handle_t server{};
    if (httpd_start(&server, &cfg) != ESP_OK) return false;
    httpd_uri_t route{};
    route.uri = "/*";
    route.method = HTTP_GET;
    route.handler = landing;
    if (httpd_register_uri_handler(server, &route) != ESP_OK) return false;
    route.uri = "/api/*";
    route.method = HTTP_POST;
    route.handler = api;
    if (httpd_register_uri_handler(server, &route) != ESP_OK) return false;
    logLine("WebUI bereit");
    return true;
}
} // namespace panda
