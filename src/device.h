#pragma once
#include "backup.h"
#include "events.h"
#include "board_identity.h"
#include <atomic>
#include <mutex>
#include <esp_timer.h>
#include <esp_system.h>

namespace panda {
inline Time nowMs() { return esp_timer_get_time() / 1000; }
inline std::mutex control;
inline Settings settings;
inline Lighting lights;
inline Automation automation;
inline Frame frame;
inline bool dirty = true, updating = false, dark = false;
inline bool clearPending = false;
inline bool deferStrip = false;
inline Time testUntil = 0, restartAt = 0;
inline unsigned presses = 0;
inline bool down = false;
inline BoardIdentity board;
inline const char *lastAction = "–";

void logLine(const char *text, bool warning = false);
Json readLogs();
bool storageInit();
bool saveSettings(const Settings &s);
bool startNetwork();
bool startWeb();
bool requestSetup();
void restartSoon();
void boardFault();
void confirmBoot();
bool store(const char *key, const void *value, size_t size);
bool load(const char *key, void *value, size_t size);
bool clearStorage();

extern PrinterConfig printer;
bool saveConfig(const Settings &s, const Credentials &cfg, const PrinterConfig &paired = printer);
bool wifiOnline();
void startPrinter();
void configurePrinter(const PrinterConfig &cfg);
void printerStatus(cJSON *out);
Timeline printerTimeline(Time now);
extern Credentials saved;
extern bool setup;
extern char apName[32], apKey[17];
const char *hostname();
bool tryWifi(const char *ssid, const char *password);
Json scanWifi();
void networkStatus(cJSON *out);
bool networkReady();
bool testedWifi(const char *ssid, const char *password);
} // namespace panda
