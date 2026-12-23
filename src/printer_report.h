#pragma once
#include <ArduinoJson.h>
#include "events.h"
#include <cstdint>
#include <cstring>

namespace panda::bambu {
constexpr int64_t staleMs = 30000;

enum class Phase { Unknown, Idle, Preparing, Printing, Inspecting, Pause, Attention, Failed, Cancelled, Finished };
inline const char *label(Phase phase) {
    switch (phase) {
    case Phase::Idle: return "Bereit";
    case Phase::Preparing: return "Vorbereitung";
    case Phase::Printing: return "Druck läuft";
    case Phase::Inspecting: return "Erste Schicht wird geprüft";
    case Phase::Pause: return "Pausiert";
    case Phase::Attention: return "Eingriff erforderlich";
    case Phase::Failed: return "Druck fehlgeschlagen";
    case Phase::Cancelled: return "Abgebrochen";
    case Phase::Finished: return "Druck beendet";
    default: return "Unbekannt";
    }
}

struct Report {
    char state[20]{}, job[32]{};
    int stage = -1, percent = -1, minutes = -1, layer = -1, layers = -1, door = -1;
    int64_t error = -1, last = -1;
    bool knownStart = false, printing = false, cancelled = false;

    bool is(const char *s) const { return !strcmp(state, s); }
    bool active() const { return is("RUNNING") || is("PREPARE") || is("PAUSE"); }
    bool stale(int64_t now) const { return last >= 0 && now - last >= staleMs; }
    Phase phase() const {
        if (is("IDLE")) return Phase::Idle;
        if (is("FAILED") || is("FINISH")) {
            if (cancelled) return Phase::Cancelled;
            return is("FAILED") ? Phase::Failed : Phase::Finished;
        }
        if (is("PAUSE")) {
            if (stage == 5 || stage == 6 || stage == 30) return Phase::Attention;
            if (!cancelled && (error > 0 || stage == 20 || stage == 21 ||
                               stage == 28 || stage == 33 || stage == 34)) return Phase::Failed;
            return Phase::Pause;
        }
        if (active() && stage == 10) return Phase::Inspecting;
        if (is("PREPARE")) return Phase::Preparing;
        if (!is("RUNNING")) return Phase::Unknown;
        return printing ? Phase::Printing : Phase::Preparing;
    }
};

inline Event eventFor(Phase phase) {
    switch (phase) {
    case Phase::Preparing: return Event::Prepare;
    case Phase::Printing: case Phase::Inspecting: return Event::Print;
    case Phase::Pause: return Event::Pause;
    case Phase::Attention: return Event::Attention;
    case Phase::Failed: return Event::Error;
    case Phase::Finished: return Event::Finish;
    case Phase::Cancelled: return Event::Cancel;
    default: return Event::None;
    }
}

inline StripLock stripLock(const Report &r) {
    if (r.phase() == Phase::Unknown) return StripLock::AwaitStatus;
    if (!r.active()) return StripLock::Free;
    if (r.stage == 10) return StripLock::Inspecting;
    // On reconnect, a partial RUNNING report could be in the middle of a scan.
    // Waiting for its layer must not latch the scan guard for all of preparation.
    if (r.layer < 0 && !r.knownStart && !r.printing) return StripLock::AwaitStatus;
    if (r.layer == 1 || (r.printing && r.layer < 2)) return StripLock::FirstLayer;
    return StripLock::Free;
}

inline void updateTimeline(Timeline &t, const Report &before, const Report &r) {
    if (before.stale(r.last) || (*before.job && *r.job && strcmp(before.job, r.job))) t = {};
    t.observe(eventFor(r.phase()), r.active(), r.door, r.last);
    t.lock = stripLock(r);
    // Layer number and scan stage can arrive in separate MQTT deltas.
    // Require a fresh report after the guard interval before releasing WLED.
    if (!r.active()) t.clearAfter = -1;
    else if (t.lock == StripLock::FirstLayer || t.lock == StripLock::Inspecting)
        t.clearAfter = r.last + 3000;
    else if (t.clearAfter >= 0) {
        if (r.layer < 2 || r.last < t.clearAfter) t.lock = StripLock::FirstLayer;
        else t.clearAfter = -1;
    }
}

// X1 firmware reports integers both as JSON numbers and decimal strings.
// Preserve negative, signed home_flag values until extracting the door bit.
inline int64_t integer(JsonVariantConst v, int64_t low, int64_t high, int64_t unknown = -1) {
    int64_t n = 0;
    if (v.is<int64_t>()) n = v.as<int64_t>();
    else if (auto s = v.as<const char *>()) {
        const bool neg = *s == '-';
        if (neg) ++s;
        if (!*s) return unknown;
        while (*s) {
            if (*s < '0' || *s > '9' || n > UINT32_MAX) return unknown;
            n = n * 10 + *s++ - '0';
        }
        if (neg) n = -n;
    } else return unknown;
    return n >= low && n <= high ? n : unknown;
}

enum class Result { Partial, Ignored, Invalid, Updated };
class Receiver {
    static constexpr int limit = 24576;
    char data[limit];
    int used = 0, expected = 0;
    StaticJsonDocument<1024> filter;
    StaticJsonDocument<1536> doc;

    Result parse(Report &r, int64_t now) {
        if (memchr(data, 0, used) ||
            deserializeJson(doc, data, used, DeserializationOption::Filter(filter),
                            DeserializationOption::NestingLimit(16))) return Result::Invalid;
        JsonObjectConst p = doc["print"].as<JsonObjectConst>();
        if (p.isNull() || !p.size()) return Result::Ignored;
        const char *command = p["command"] | "";
        if (*command && strcmp(command, "push_status")) return Result::Ignored;
        if (p.size() == 1 && p.containsKey("command")) return Result::Ignored;
        if (r.stale(now)) r = {};
        const bool wasActive = r.active(), wasIdle = r.is("IDLE"), hadState = *r.state != 0;
        auto job = p["subtask_id"].as<const char *>();
        const bool changed = job && *job && *r.job && strcmp(job, r.job);
        if (p.containsKey("gcode_state")) {
            const char *s = p["gcode_state"] | "";
            strcpy(r.state, strlen(s) < sizeof(r.state) ? s : "");
        }
        const bool start = r.active() && !wasActive && hadState;
        if (changed || start || (r.is("IDLE") && !wasIdle)) {
            r.knownStart = start;
            r.printing = r.cancelled = false;
            r.stage = r.percent = r.minutes = r.layer = r.layers = -1;
            r.error = -1;
            r.job[0] = 0;
        }
        if (job && strlen(job) < sizeof(r.job)) strcpy(r.job, job);
        if (p.containsKey("stg_cur")) r.stage = integer(p["stg_cur"], 0, 254);
        else if (p["stage"].containsKey("_id")) r.stage = integer(p["stage"]["_id"], 0, 254);
        if (p.containsKey("mc_percent")) r.percent = integer(p["mc_percent"], 0, 100);
        if (p.containsKey("mc_remaining_time")) r.minutes = integer(p["mc_remaining_time"], 0, 1000000);
        const bool waitingForFirstLayer = r.knownStart && !r.printing && r.layer < 0;
        if (p.containsKey("layer_num")) r.layer = integer(p["layer_num"], 0, 1000000);
        if (p.containsKey("total_layer_num")) r.layers = integer(p["total_layer_num"], 0, 1000000);
        if (p.containsKey("home_flag")) {
            auto flags = integer(p["home_flag"], INT32_MIN, UINT32_MAX, INT64_MIN);
            r.door = flags == INT64_MIN ? -1 : int((uint32_t(flags) >> 23) & 1);
        }
        if (p.containsKey("print_error")) {
            r.error = integer(p["print_error"], 0, UINT32_MAX);
            if (r.error == 50348044 && (wasActive || r.active() || r.is("FAILED"))) r.cancelled = true;
        }
        // A new job can skip PREPARE and repeat the previous last layer,
        // even when both jobs have the same number of layers.
        if (r.is("PREPARE")) {
            r.knownStart = true;
            r.printing = false;
            r.layer = -1;
        }
        if (waitingForFirstLayer && r.layer > 1 && (start || r.layer == r.layers)) r.layer = -1;
        if (r.active() && r.layers > 0 && r.layer > r.layers) r.layer = -1;
        // The X1C already reported RUNNING, stage 0 and 48% on layer 0.
        // Latch the first actual layer across later heating and tool changes.
        if (r.is("RUNNING") && r.layer >= 0) r.printing = r.layer > 0;
        r.last = now;
        return Result::Updated;
    }

public:
    Receiver() {
        for (auto k : {"command", "gcode_state", "subtask_id", "stg_cur", "mc_percent",
                       "mc_remaining_time", "layer_num", "total_layer_num", "home_flag", "print_error"})
            filter["print"][k] = true;
        filter["print"]["stage"]["_id"] = true;
    }

    Result append(Report &r, const char *part, int size, int offset, int total, int64_t now) {
        if (offset == 0) {
            if (used) r = {};
            expected = total;
            used = 0;
        }
        if (total <= 0 || total > limit || total != expected || offset != used ||
            !part || size <= 0 || size > total - used) {
            used = expected = 0;
            r = {};
            return Result::Invalid;
        }
        memcpy(data + used, part, size);
        used += size;
        if (used < expected) return Result::Partial;
        auto result = parse(r, now);
        used = expected = 0;
        if (result == Result::Invalid) r = {};
        return result;
    }
};
} // namespace panda::bambu
