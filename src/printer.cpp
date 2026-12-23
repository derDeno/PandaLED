#include "device.h"
#include "bambu_ca.h"
#include "printer_report.h"
#include <esp_mac.h>
#include <esp_random.h>
#include <mqtt_client.h>
#include <cstdio>

namespace panda {
namespace {
using namespace bambu;
enum class Link { Off, Wifi, Connecting, Subscribing, Listening, Offline, Auth, Certificate, Refused, Memory };
struct Status {
    Link link = Link::Off;
    Report report;
    Timeline timeline;
    unsigned reports = 0, rejected = 0;
    Time retryAt = 0;
};
std::mutex guard;
Status live;
PrinterConfig requested;
unsigned revision = 0;
bool available = false;
char clientId[24];

const char *describe(Link link) {
    switch (link) {
    case Link::Off: return "Deaktiviert";
    case Link::Wifi: return "Warte auf WLAN";
    case Link::Connecting: return "Verbindung wird aufgebaut …";
    case Link::Subscribing: return "Status wird abonniert …";
    case Link::Listening: return "Verbunden";
    case Link::Auth: return "Anmeldung abgelehnt. LAN-Zugangscode prüfen.";
    case Link::Certificate: return "Zertifikat ungültig. IP und Seriennummer prüfen.";
    case Link::Refused: return "Statusabo abgelehnt";
    case Link::Memory: return "Zu wenig freier Speicher";
    default: return "Drucker nicht erreichbar";
    }
}

// Owned by the supervisor until esp_mqtt_client_destroy has joined the MQTT task.
struct Session {
    PrinterConfig cfg;
    unsigned version = 0;
    char topic[56]{};
    int subscription = -1;
    std::unique_ptr<Receiver> rx;
    Report current;
    bool ended = false; // protected by guard

    void failed(Link why) {
        std::lock_guard lock(guard);
        if (version != revision || ended) return;
        ended = true;
        live.link = why;
        live.report = {};
        logLine(describe(why), true);
    }

    void onEvent(esp_mqtt_event_handle_t e) {
        switch (e->event_id) {
        case MQTT_EVENT_CONNECTED: {
            subscription = esp_mqtt_client_subscribe_single(e->client, topic, 0);
            if (subscription < 0) return failed(Link::Refused);
            std::lock_guard lock(guard);
            if (version == revision && !ended) live.link = Link::Subscribing;
            break;
        }
        case MQTT_EVENT_SUBSCRIBED: {
            if (e->msg_id != subscription || (e->error_handle &&
                e->error_handle->error_type == MQTT_ERROR_TYPE_SUBSCRIBE_FAILED)) return failed(Link::Refused);
            std::lock_guard lock(guard);
            if (version != revision || ended) return;
            live.link = Link::Listening;
            logLine("X1C verbunden, Statusabo bestätigt");
            break;
        }
        case MQTT_EVENT_DATA: {
            if (e->retain || (e->current_data_offset == 0 && (!e->topic ||
                e->topic_len != int(strlen(topic)) || memcmp(e->topic, topic, e->topic_len)))) return;
            const auto outcome = rx->append(current, e->data, e->data_len,
                                            e->current_data_offset, e->total_data_len, nowMs());
            if (outcome == Result::Ignored || outcome == Result::Partial) return;
            std::lock_guard lock(guard);
            if (version != revision || ended || live.link != Link::Listening) return;
            if (outcome == Result::Invalid) {
                live.timeline = {};
                if (e->current_data_offset == 0 || live.report.last >= 0) {
                    if (!live.rejected++) logLine("X1C-Meldung ungültig oder zu groß", true);
                }
            } else {
                ++live.reports;
                updateTimeline(live.timeline, live.report, current);
                if (live.report.phase() != current.phase()) {
                    char line[80];
                    snprintf(line, sizeof(line), "X1C meldet „%s“", label(current.phase()));
                    logLine(line);
                }
                if (current.door >= 0 && live.report.door != current.door)
                    logLine(current.door ? "Druckertür offen" : "Druckertür geschlossen");
            }
            live.report = current;
            break;
        }
        case MQTT_EVENT_ERROR:
            if (auto err = e->error_handle) {
                if (err->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED &&
                    (err->connect_return_code == MQTT_CONNECTION_REFUSE_BAD_USERNAME ||
                     err->connect_return_code == MQTT_CONNECTION_REFUSE_NOT_AUTHORIZED)) return failed(Link::Auth);
                if (err->esp_tls_cert_verify_flags) return failed(Link::Certificate);
            }
            failed(Link::Offline);
            break;
        case MQTT_EVENT_DISCONNECTED: failed(Link::Offline); break;
        default: break;
        }
    }

    esp_mqtt_client_handle_t connect() {
        rx.reset(new(std::nothrow) Receiver);
        if (!rx) { failed(Link::Memory); return nullptr; }
        snprintf(topic, sizeof(topic), "device/%s/report", cfg.serial);
        esp_mqtt_client_config_t options{};
        options.broker.address.hostname = cfg.ip;
        options.broker.address.port = 8883;
        options.broker.address.transport = MQTT_TRANSPORT_OVER_SSL;
        options.broker.verification.certificate = bambuCa;
        options.broker.verification.common_name = cfg.serial;
        options.credentials.client_id = clientId;
        options.credentials.username = "bblp";
        options.credentials.authentication.password = cfg.code;
        options.session.protocol_ver = MQTT_PROTOCOL_V_3_1_1;
        options.session.keepalive = 30;
        options.network.disable_auto_reconnect = true;
        options.network.timeout_ms = 6000;
        options.task.stack_size = 9216;
        options.task.priority = 3;
        options.buffer.size = 2048;
        options.buffer.out_size = 512;
        auto client = esp_mqtt_client_init(&options);
        auto callback = [](void *ctx, esp_event_base_t, int32_t, void *event) {
            static_cast<Session *>(ctx)->onEvent(static_cast<esp_mqtt_event_handle_t>(event));
        };
        if (!client || esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, callback, this) != ESP_OK ||
            esp_mqtt_client_start(client) != ESP_OK) {
            failed(Link::Memory);
            if (client) esp_mqtt_client_destroy(client);
            return nullptr;
        }
        return client;
    }
};

bool online() {
    std::lock_guard lock(control);
    return wifiOnline() && !updating && !restartAt;
}

void supervise(void *) {
    unsigned previous = 0;
    int delaySeconds = 2;
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(300));
        Session session;
        const bool ready = online();
        {
            std::lock_guard lock(guard);
            if (!requested.enabled) continue;
            if (revision != previous) {
                previous = revision;
                delaySeconds = 2;
            }
            if (live.link == Link::Auth || live.link == Link::Certificate || live.link == Link::Refused) continue;
            if (!ready) { live.link = Link::Wifi; continue; }
            if (live.retryAt > nowMs()) continue;
            session.cfg = requested;
            session.version = revision;
            live = {};
            live.link = Link::Connecting;
        }
        const Time start = nowMs();
        if (auto client = session.connect()) {
            while (true) {
                vTaskDelay(pdMS_TO_TICKS(250));
                if (!online()) break;
                std::lock_guard lock(guard);
                if (session.version != revision || session.ended) break;
                if (live.link != Link::Listening && nowMs() - start > 20000) break;
            }
            esp_mqtt_client_destroy(client);
        }
        std::lock_guard lock(guard);
        if (session.version != revision) continue;
        if (!session.ended) live.link = Link::Offline;
        live.report = {};
        if (live.link == Link::Offline || live.link == Link::Memory) {
            if (live.reports && nowMs() - start > 30000) delaySeconds = 2;
            live.retryAt = nowMs() + delaySeconds * 1000 + esp_random() % 1000;
            delaySeconds = std::min(delaySeconds * 2, 60);
        }
    }
}
} // namespace

void configurePrinter(const PrinterConfig &cfg) {
    std::lock_guard lock(guard);
    ++revision;
    requested = cfg;
    live = {};
    if (cfg.enabled) live.link = available ? Link::Connecting : Link::Memory;
}

void startPrinter() {
    uint8_t mac[6]{};
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) == ESP_OK) {
        snprintf(clientId, sizeof(clientId), "pled-%02x%02x%02x%02x%02x%02x",
                 mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        available = xTaskCreate(supervise, "printer", 5120, nullptr, 2, nullptr) == pdPASS;
    }
    configurePrinter(printer);
}

Timeline printerTimeline(Time now) {
    std::lock_guard lock(guard);
    if (live.link == Link::Listening && live.report.last >= 0 && !live.report.stale(now))
        return live.timeline;
    Timeline waiting;
    if (requested.enabled) waiting.lock = StripLock::AwaitStatus;
    return waiting;
}

void printerStatus(cJSON *out) {
    Status s;
    {
        std::lock_guard lock(guard);
        s = live;
    }
    const auto now = nowMs();
    auto o = cJSON_AddObjectToObject(out, "printer");
    writePrinter(o, printer);
    cJSON_AddStringToObject(o, "link", *printer.ip ? describe(s.link) : "Noch nicht eingerichtet");
    cJSON_AddBoolToObject(o, "subscribed", s.link == Link::Listening);
    cJSON_AddNumberToObject(o, "retry", std::max<Time>(0, s.retryAt - now + 999)/1000);
    cJSON_AddNumberToObject(o, "reports", s.reports);
    cJSON_AddNumberToObject(o, "rejected", s.rejected);
    const auto &r = s.report;
    if (r.last < 0) return;
    cJSON_AddNumberToObject(o, "age", (now - r.last)/1000);
    if (r.stale(now)) {
        cJSON_AddBoolToObject(o, "stale", true);
        return;
    }
    cJSON_AddStringToObject(o, "phase", label(r.phase()));
    if (r.door >= 0) cJSON_AddBoolToObject(o, "open", r.door);
    if (r.stage >= 0) cJSON_AddNumberToObject(o, "stage", r.stage);
    if (r.error >= 0) cJSON_AddNumberToObject(o, "error", r.error);
    if (r.active()) {
        if (r.percent >= 0) cJSON_AddNumberToObject(o, "percent", r.percent);
        if (r.minutes >= 0) cJSON_AddNumberToObject(o, "minutes", r.minutes);
        if (r.layer >= 0) cJSON_AddNumberToObject(o, "layer", r.layer);
        if (r.layers > 0) cJSON_AddNumberToObject(o, "layers", r.layers);
    }
}
} // namespace panda
