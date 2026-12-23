#include "device.h"
#include "captive_dns.h"
#include "hostnames.h"
#include <esp_event.h>
#include <esp_log.h>
#include <esp_mac.h>
#include <esp_netif.h>
#include <esp_random.h>
#include <esp_wifi.h>
#include <lwip/sockets.h>
#include <mdns.h>

namespace panda {
Credentials saved;
bool setup;
char apName[32], apKey[17];

namespace {
esp_netif_t *station;
char stationMac[18]{};
Hostnames names;
// Publish only pointers to immutable names to the HTTP server.
std::atomic<const char *> activeHost{""};
std::atomic<unsigned> connectionId{}, checkedId{};
std::atomic<bool> connected{}, dnsReady{};
Time trialStart = -1;
char trialSsid[33]{}, trialPassword[64]{};
bool temporaryPortal;

void event(void *, esp_event_base_t base, int32_t id, void *data) {
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        auto ip = static_cast<ip_event_got_ip_t *>(data)->ip_info.ip;
        char line[96];
        snprintf(line, sizeof(line), "WLAN verbunden (http://" IPSTR "/)", IP2STR(&ip));
        logLine(line);
        ++connectionId;
        connected = true;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        if (connected.exchange(false)) logLine("WLAN getrennt", true);
    }
}

void dns(void *ctx) {
    auto ap = static_cast<esp_netif_t *>(ctx);
    for (;;) {
        int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        sockaddr_in local{};
        local.sin_family = AF_INET;
        local.sin_port = htons(53);
        local.sin_addr.s_addr = inet_addr("192.168.4.1");
        struct ifreq iface{};
        if (fd >= 0 && esp_netif_is_netif_up(ap) &&
            esp_netif_get_netif_impl_name(ap, iface.ifr_name) == ESP_OK &&
            !strncmp(iface.ifr_name, "ap", 2) &&
            setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, &iface, sizeof(iface)) == 0 &&
            bind(fd, reinterpret_cast<sockaddr *>(&local), sizeof(local)) == 0) {
            dnsReady = true;
            uint8_t packet[512];
            for (;;) {
                sockaddr_in peer{};
                socklen_t len = sizeof(peer);
                auto addr = reinterpret_cast<sockaddr *>(&peer);
                int n = recvfrom(fd, packet, sizeof(packet), 0, addr, &len);
                if (n < 0) break;
                size_t size = captive_dns::reply(packet, n, sizeof(packet),
                    reinterpret_cast<const uint8_t *>(&local.sin_addr.s_addr));
                if (size) sendto(fd, packet, size, 0, addr, len);
            }
            dnsReady = false;
        }
        if (fd >= 0) close(fd);
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

bool connectTo(const char *ssid, const char *password) {
    wifi_config_t cfg{};
    memcpy(cfg.sta.ssid, ssid, strlen(ssid));
    memcpy(cfg.sta.password, password, strlen(password));
    cfg.sta.threshold.authmode = *password ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    cfg.sta.pmf_cfg.capable = true;
    return esp_wifi_set_config(WIFI_IF_STA, &cfg) == ESP_OK && esp_wifi_connect() == ESP_OK;
}

bool nameOccupied(uint32_t ownIp) {
    mdns_result_t *answers = nullptr;
    const auto err = mdns_query(Hostnames::preferred, nullptr, nullptr, MDNS_TYPE_ANY,
                                1200, 4, &answers);
    bool occupied = false;
    for (auto r = answers; r; r = r->next) {
        if (r->esp_netif != station || !r->ttl) continue;
        for (auto a = r->addr; a; a = a->next) {
            if (a->addr.type != ESP_IPADDR_TYPE_V4 || a->addr.u_addr.ip4.addr != ownIp)
                occupied = true;
        }
    }
    mdns_query_results_free(answers);
    if (err != ESP_OK) logLine("mDNS-Abfrage fehlgeschlagen", true);
    return occupied;
}

bool publishName(const char *name) {
    if (!name || (!setup && mdns_hostname_set(name) != ESP_OK)) {
        activeHost.store("");
        logLine("mDNS nicht verfügbar. Bitte IP-Adresse verwenden.", true);
        return false;
    }
    if (esp_netif_set_hostname(station, name) != ESP_OK)
        logLine("WLAN-Hostname konnte nicht gesetzt werden", true);
    activeHost.store(name);
    if (!setup) {
        char line[64];
        snprintf(line, sizeof(line), "WebUI unter http://%s.local/", name);
        logLine(line);
    }
    return true;
}

// Keep blocking mDNS queries off the event loop and the HTTP task.
void updateMdns() {
    const auto id = connectionId.load();
    const auto requested = activeHost.load();
    if (!setup && *requested) {
        char actual[MDNS_NAME_BUF_LEN]{};
        if (mdns_hostname_get(actual) != ESP_OK) return;
        const auto next = names.afterProbe(requested, actual);
        if (next != requested && !publishName(next)) {
            mdns_free();
            checkedId.store(id);
        }
        return;
    }
    if (id == checkedId.load()) return;
    esp_netif_ip_info_t info{};
    if (esp_netif_get_ip_info(station, &info) != ESP_OK || !info.ip.addr) return;

    const char *name = nullptr;
    if (mdns_init() == ESP_OK)
        name = names.select(nameOccupied(info.ip.addr));
    if (!connected || id != connectionId.load()) return;

    // During setup only predict the post-reboot name, never advertise the portal.
    if (publishName(name) && !setup &&
        mdns_service_add(nullptr, "_http", "_tcp", 80, nullptr, 0) != ESP_OK)
        logLine("HTTP-Dienst konnte nicht angekündigt werden", true);
    checkedId.store(id);
}

void retry(void *) {
    unsigned delay = 2;
    Time nextRetry = nowMs() + 2000;
    for (;;) {
        if (temporaryPortal && nowMs() > 600000) {
            restartSoon();
            break;
        }
        if (connected) {
            delay = 2;
            nextRetry = nowMs() + 2000;
            updateMdns();
        } else if (!setup && nowMs() >= nextRetry) {
            esp_wifi_connect();
            delay = std::min(delay * 2, 30u);
            nextRetry = nowMs() + delay * 1000;
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
    vTaskDelete(nullptr);
}
}

const char *hostname() { return activeHost.load(); }

bool requestSetup() {
    const uint8_t once = 1;
    if (!store("portal", &once, sizeof(once))) return false;
    restartSoon();
    return true;
}

bool tryWifi(const char *ssid, const char *password) {
    if (!setup || !validWifi(ssid, password)) return false;
    trialStart = -1;
    esp_wifi_disconnect();
    connected = false;
    strcpy(trialSsid, ssid);
    strcpy(trialPassword, password);
    if (!connectTo(ssid, password)) return false;
    trialStart = nowMs();
    logLine("WLAN-Test gestartet");
    return true;
}

bool testedWifi(const char *ssid, const char *password) {
    wifi_ap_record_t record{};
    esp_netif_ip_info_t info{};
    return setup && trialStart >= 0 && connected && checkedId.load() == connectionId.load() &&
        !strcmp(ssid, trialSsid) && !strcmp(password, trialPassword) &&
        esp_wifi_sta_get_ap_info(&record) == ESP_OK &&
        !strcmp(reinterpret_cast<char *>(record.ssid), trialSsid) &&
        esp_netif_get_ip_info(station, &info) == ESP_OK && info.ip.addr;
}

Json scanWifi() {
    auto list = json(cJSON_CreateArray());
    if (esp_wifi_scan_start(nullptr, true) != ESP_OK) return json(nullptr);
    uint16_t count = 20;
    static wifi_ap_record_t records[20];
    if (esp_wifi_scan_get_ap_records(&count, records) != ESP_OK) {
        esp_wifi_clear_ap_list();
        return json(nullptr);
    }
    for (unsigned i = 0; i < count; ++i) {
        auto &net = records[i];
        if (!net.ssid[0]) continue;
        auto obj = cJSON_CreateObject();
        cJSON_AddStringToObject(obj, "ssid", reinterpret_cast<char *>(net.ssid));
        cJSON_AddNumberToObject(obj, "rssi", net.rssi);
        cJSON_AddBoolToObject(obj, "locked", net.authmode != WIFI_AUTH_OPEN);
        cJSON_AddItemToArray(list.get(), obj);
    }
    return list;
}

void networkStatus(cJSON *obj) {
    esp_netif_ip_info_t info{};
    char ip[16]{};
    wifi_ap_record_t record{};
    const bool online = connected && esp_netif_get_ip_info(station, &info) == ESP_OK &&
        info.ip.addr && esp_wifi_sta_get_ap_info(&record) == ESP_OK;
    if (online) snprintf(ip, sizeof(ip), IPSTR, IP2STR(&info.ip));
    cJSON_AddStringToObject(obj, "ip", ip);
    if (!setup) cJSON_AddStringToObject(obj, "mac", stationMac);
    cJSON_AddStringToObject(obj, "ap", apName);
    cJSON_AddBoolToObject(obj, "setup", setup);
    cJSON_AddBoolToObject(obj, "temporary", temporaryPortal);
    cJSON_AddNumberToObject(obj, "rssi", online ? record.rssi : 0);
    cJSON_AddStringToObject(obj, "ssid", setup ? trialSsid : saved.ssid);
    if (setup) {
        auto state = trialStart < 0 ? "idle" : testedWifi(trialSsid, trialPassword) ? "ready" :
                     nowMs() - trialStart > 20000 ? "failed" : "testing";
        cJSON_AddStringToObject(obj, "trial", state);
    }
    cJSON_AddStringToObject(obj, "host", hostname());
}

bool networkReady() { return !setup || dnsReady; }
bool wifiOnline() { return !setup && connected.load(); }

bool startNetwork() {
    uint8_t once{};
    const bool configured = !saved.ssid[32] && !saved.password[63] &&
        validWifi(saved.ssid, saved.password);
    temporaryPortal = configured && load("portal", &once, sizeof(once)) && once;
    setup = !configured || temporaryPortal;
    once = 0;
    if (temporaryPortal && !store("portal", &once, sizeof(once))) return false;
    uint8_t mac[6]{};
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK) return false;
    snprintf(stationMac, sizeof(stationMac), "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    names.init(mac);
    snprintf(apName, sizeof(apName), "PandaLED-%02X%02X%02X", mac[3], mac[4], mac[5]);
    if (esp_netif_init() != ESP_OK || esp_event_loop_create_default() != ESP_OK) return false;
    station = esp_netif_create_default_wifi_sta();
    auto ap = setup ? esp_netif_create_default_wifi_ap() : nullptr;
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    if (!station || (setup && !ap) || esp_wifi_init(&init) != ESP_OK ||
        esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK ||
        esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, event, nullptr) != ESP_OK ||
        esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, event, nullptr) != ESP_OK ||
        esp_wifi_set_mode(setup ? WIFI_MODE_APSTA : WIFI_MODE_STA) != ESP_OK) return false;

    if (!load("apKey", apKey, sizeof(apKey)) || apKey[16] || !apKey[0]) {
        constexpr char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
        for (int i = 0; i < 16; ++i) apKey[i] = alphabet[esp_random() % 32];
        apKey[16] = 0;
        if (!store("apKey", apKey, sizeof(apKey))) return false;
    }
    if (setup) {
        wifi_config_t cfg{};
        strcpy(reinterpret_cast<char *>(cfg.ap.ssid), apName);
        strcpy(reinterpret_cast<char *>(cfg.ap.password), apKey);
        cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;
        cfg.ap.channel = 6;
        cfg.ap.max_connection = 3;
        if (esp_wifi_set_config(WIFI_IF_AP, &cfg) != ESP_OK) return false;
    }
    if (esp_netif_set_hostname(station, Hostnames::preferred) != ESP_OK)
        logLine("WLAN-Hostname konnte nicht gesetzt werden", true);
    if (esp_wifi_start() != ESP_OK) return false;
    if (setup) {
        if (xTaskCreate(dns, "portal_dns", 3584, ap, 4, nullptr) != pdPASS) return false;
        logLine("Einrichtung unter http://192.168.4.1/");
        // Serial only. Never put provisioning secrets into the web log.
        printf("PandaLED setup WiFi: %s  WPA2: %s\n", apName, apKey);
    } else {
        if (!connectTo(saved.ssid, saved.password)) return false;
    }
    return xTaskCreate(retry, "wifi_retry", 5120, nullptr, 3, nullptr) == pdPASS;
}
} // namespace panda
