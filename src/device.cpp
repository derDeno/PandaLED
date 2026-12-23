#include "device.h"
#include <esp_log.h>
#include <esp_ota_ops.h>
#include <nvs_flash.h>
#include <cstdio>

namespace panda {
PrinterConfig printer;
namespace {
nvs_handle_t handle;
// Keep WLAN, the admin verifier and the light profile in one NVS update.
struct ConfigV1 { Credentials access; char profile[640]; };
struct ConfigV2 { ConfigV1 previous; PrinterConfig printer; };
struct ConfigV3 { Credentials access; PrinterConfig printer; char profile[2560]; };
std::mutex logLock;
struct Entry { uint32_t seconds; bool warning; char text[96]; };
Entry logs[48];
unsigned next = 0;
}

void logLine(const char *text, bool warning) {
    std::lock_guard lock(logLock);
    auto &entry = logs[next++ % std::size(logs)];
    entry.seconds = nowMs() / 1000;
    entry.warning = warning;
    snprintf(entry.text, sizeof(entry.text), "%s", text);
    ESP_LOGI("PandaLED", "%s", entry.text);
}

Json readLogs() {
    auto list = json(cJSON_CreateArray());
    std::lock_guard lock(logLock);
    for (unsigned i = std::min<unsigned>(next, std::size(logs)); i; --i) {
        auto &e = logs[(next - i) % std::size(logs)];
        auto row = cJSON_CreateObject();
        cJSON_AddNumberToObject(row, "time", e.seconds);
        cJSON_AddBoolToObject(row, "warning", e.warning);
        cJSON_AddStringToObject(row, "text", e.text);
        cJSON_AddItemToArray(list.get(), row);
    }
    return list;
}
bool load(const char *key, void *value, size_t size) {
    size_t n = size;
    return nvs_get_blob(handle, key, value, &n) == ESP_OK && n == size;
}
bool store(const char *key, const void *value, size_t size) {
    return nvs_set_blob(handle, key, value, size) == ESP_OK && nvs_commit(handle) == ESP_OK;
}
bool clearStorage() {
    return nvs_erase_all(handle) == ESP_OK && nvs_commit(handle) == ESP_OK;
}
bool saveConfig(const Settings &s, const Credentials &cfg, const PrinterConfig &paired) {
    std::unique_ptr<ConfigV3> data(new(std::nothrow) ConfigV3{cfg, paired, {}});
    if (!data) return false;
    auto obj = encode(s);
    Settings check;
    return decode(obj.get(), check) &&
        cJSON_PrintPreallocated(obj.get(), data->profile, sizeof(data->profile), false) &&
        store("config3", data.get(), sizeof(*data));
}
bool saveSettings(const Settings &s) {
    if (!saveConfig(s, saved)) return false;
    std::lock_guard lock(control);
    settings = s;
    lights.configure(s);
    deferStrip = false;
    automation.resetOutputs();
    clearPending = true;
    dirty = true;
    testUntil = 0;
    logLine("Lichtprofil gespeichert");
    return true;
}
bool storageInit() {
    if (nvs_flash_init() != ESP_OK || nvs_open("pled", NVS_READWRITE, &handle) != ESP_OK)
        return false;
    std::unique_ptr<ConfigV3> data(new(std::nothrow) ConfigV3{});
    if (!data) return false;
    bool hasProfile = load("config3", data.get(), sizeof(*data));
    if (!hasProfile) {
        ConfigV2 legacy{};
        hasProfile = load("config2", &legacy, sizeof(legacy));
        if (hasProfile) data->printer = legacy.printer;
        else hasProfile = load("config1", &legacy.previous, sizeof(legacy.previous));
        data->access = legacy.previous.access;
        memcpy(data->profile, legacy.previous.profile, sizeof(legacy.previous.profile));
    } else {
        nvs_erase_key(handle, "config2");
        nvs_erase_key(handle, "config1");
        nvs_commit(handle);
    }
    if (hasProfile) {
        saved = data->access;
        printer = data->printer;
        // Retire the old keys only after a reboot with the new record.
        auto wifi = nvs_erase_key(handle, "wifi");
        auto profileKey = nvs_erase_key(handle, "profile");
        if (wifi == ESP_OK || profileKey == ESP_OK) nvs_commit(handle);
    } else {
        if (!load("wifi", &saved, sizeof(saved))) saved = {};
        hasProfile = load("profile", data->profile, sizeof(ConfigV1::profile));
    }
    if (hasProfile) {
        auto obj = json(cJSON_ParseWithLength(data->profile, sizeof(data->profile)));
        if (!decode(obj.get(), settings)) {
            settings.analog = false;
            logLine("Profil ungültig, Analogausgang deaktiviert", true);
        }
    }
    lights.configure(settings);
    return true;
}
void restartSoon() {
    std::lock_guard lock(control);
    restartAt = nowMs() + 900;
    lights.off();
    dirty = true;
}
void boardFault() {
    logLine("Lokaler Selbsttest fehlgeschlagen", true);
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY)
        esp_ota_mark_app_invalid_rollback_and_reboot();
}
void confirmBoot() {
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
        if (esp_ota_mark_app_valid_cancel_rollback() != ESP_OK) boardFault();
        else logLine("OTA bestätigt");
    }
}
} // namespace panda
