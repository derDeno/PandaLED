#pragma once
#include "lighting.h"
#include <cJSON.h>
#include <cstring>
#include <memory>

namespace panda {
using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;
inline Json json(cJSON *p = cJSON_CreateObject()) { return Json(p, cJSON_Delete); }
inline cJSON *field(const cJSON *obj, const char *name) {
    return cJSON_GetObjectItemCaseSensitive(obj, name);
}
inline const char *str(const cJSON *obj, const char *name) {
    auto s = cJSON_GetStringValue(field(obj, name));
    return s ? s : "";
}
inline bool number(const cJSON *v, unsigned min, unsigned max, unsigned &out) {
    if (!cJSON_IsNumber(v) || v->valuedouble != v->valueint ||
        v->valueint < int(min) || v->valueint > int(max)) return false;
    out = unsigned(v->valueint);
    return true;
}
inline unsigned rgb(Color c) { return (c.r << 16) | (c.g << 8) | c.b; }
inline Color color(unsigned n) { return {uint8_t(n >> 16), uint8_t(n >> 8), uint8_t(n)}; }
inline const char *modeName(Mode mode) { return mode == Mode::Tower ? "tower" : "rgbcct"; }

inline void encodeEvents(cJSON *root, const EventProfile &profile) {
    auto events = cJSON_AddObjectToObject(root, "events");
    cJSON_AddBoolToObject(events, "enabled", profile.enabled);
    for (size_t i = 0; i < eventCount; ++i) {
        const auto &r = profile.rules[i];
        auto item = cJSON_AddObjectToObject(events, eventKeys[i]);
        const int strip[] = {int(r.strip.effect), int(rgb(r.color)), r.color.w, r.brightness,
                             r.strip.halfPeriod, r.strip.seconds};
        const int analog[] = {int(r.analog.effect), r.lamp, r.levels[0], r.levels[1], r.levels[2],
                              r.levels[3], r.levels[4], r.analog.halfPeriod, r.analog.seconds};
        cJSON_AddItemToObject(item, "strip", cJSON_CreateIntArray(strip, std::size(strip)));
        cJSON_AddItemToObject(item, "analog", cJSON_CreateIntArray(analog, std::size(analog)));
        cJSON_AddBoolToObject(item, "beep", r.beep);
    }
}

inline bool decodeEvents(const cJSON *events, EventProfile &profile) {
    if (!cJSON_IsObject(events) || cJSON_GetArraySize(events) != int(eventCount)+1 ||
        !cJSON_IsBool(field(events, "enabled"))) return false;
    profile.enabled = cJSON_IsTrue(field(events, "enabled"));
    for (size_t i = 0; i < eventCount; ++i) {
        auto &r = profile.rules[i];
        auto item = field(events, eventKeys[i]);
        auto strip = field(item, "strip"), analog = field(item, "analog");
        if (!cJSON_IsObject(item) || cJSON_GetArraySize(item) != 3 ||
            !cJSON_IsArray(strip) || cJSON_GetArraySize(strip) != 6 ||
            !cJSON_IsArray(analog) || cJSON_GetArraySize(analog) != 9 ||
            !cJSON_IsBool(field(item, "beep"))) return false;
        auto event = Event(i);
        r.beep = cJSON_IsTrue(field(item, "beep"));
        if (r.beep && event != Event::Attention && event != Event::Error) return false;
        const bool timed = event == Event::Finish || event == Event::Cancel || event == Event::Close;
        auto pattern = [timed](const cJSON *a, int pos, Pattern &p) {
            unsigned effect, ms, seconds;
            if (!number(cJSON_GetArrayItem(a, 0), 0, 3, effect) ||
                !number(cJSON_GetArrayItem(a, pos), 150, 5000, ms) ||
                !number(cJSON_GetArrayItem(a, pos+1), timed ? 1 : 0, 3600, seconds)) return false;
            p = {Effect(effect), uint16_t(ms), uint16_t(seconds)};
            return true;
        };
        unsigned value, white, brightness, lamp;
        if (!pattern(strip, 4, r.strip) || !pattern(analog, 7, r.analog) ||
            !number(cJSON_GetArrayItem(strip, 1), 0, 0xffffff, value) ||
            !number(cJSON_GetArrayItem(strip, 2), 0, 255, white) ||
            !number(cJSON_GetArrayItem(strip, 3), 1, 100, brightness) ||
            !number(cJSON_GetArrayItem(analog, 1), 0, 2, lamp)) return false;
        r.color = color(value);
        r.color.w = uint8_t(white);
        r.brightness = uint8_t(brightness);
        r.lamp = uint8_t(lamp);
        for (int j = 0; j < 5; ++j) {
            if (!number(cJSON_GetArrayItem(analog, j+2), 0, 255, value)) return false;
            r.levels[j] = uint8_t(value);
        }
    }
    return true;
}

inline Json encode(const Settings &s) {
    auto result = json();
    auto o = result.get();
    cJSON_AddNumberToObject(o, "version", 4);
    encodeEvents(o, s.events);
    cJSON_AddStringToObject(o, "mode", modeName(s.mode));
    cJSON_AddStringToObject(o, "name", s.name);
    cJSON_AddNumberToObject(o, "pixels", s.pixels);
    cJSON_AddBoolToObject(o, "grb", s.grb);
    cJSON_AddBoolToObject(o, "rgbw", s.rgbw);
    cJSON_AddNumberToObject(o, "workWhite", s.work.w);
    cJSON_AddNumberToObject(o, "cometWhite", s.comet.w);
    cJSON_AddNumberToObject(o, "brightness", s.brightness);
    cJSON_AddNumberToObject(o, "work", rgb(s.work));
    cJSON_AddNumberToObject(o, "comet", rgb(s.comet));
    cJSON_AddNumberToObject(o, "stripMs", s.stripMs);
    cJSON_AddNumberToObject(o, "stepMs", s.stepMs);
    cJSON_AddNumberToObject(o, "holdMs", s.holdMs);
    cJSON_AddNumberToObject(o, "shortPress", int(s.shortPress));
    cJSON_AddNumberToObject(o, "longPress", int(s.longPress));
    cJSON_AddBoolToObject(o, "analog", s.analog);
    cJSON_AddNumberToObject(o, "buzzerPin", int(s.buzzerPin));
    cJSON_AddNumberToObject(o, "beepMs", s.beepMs);
    cJSON_AddNumberToObject(o, "gapMs", s.gapMs);
    auto list = [o](const char *key, auto items) {
        auto a = cJSON_AddArrayToObject(o, key);
        for (auto v : items) cJSON_AddItemToArray(a, cJSON_CreateNumber(int(v)));
    };
    list("lamps", s.lamps);
    list("channels", s.channels);
    list("scene", s.scene);
    return result;
}

inline bool decode(const cJSON *o, Settings &out) {
    Settings s;
    unsigned version, work, comet, one, two;
    auto num = [o](const char *key, unsigned low, unsigned high, unsigned &dest) {
        return number(field(o, key), low, high, dest);
    };
    auto flag = [o](const char *key, bool &dest) {
        auto v = field(o, key);
        dest = cJSON_IsTrue(v);
        return cJSON_IsBool(v);
    };
    auto list = [o](const char *key, auto &items, unsigned max) {
        auto a = field(o, key);
        if (!cJSON_IsArray(a) || cJSON_GetArraySize(a) != int(items.size())) return false;
        int i = 0;
        for (auto &item : items) {
            unsigned n;
            if (!number(cJSON_GetArrayItem(a, i++), 0, max, n)) return false;
            item = static_cast<std::remove_reference_t<decltype(item)>>(n);
        }
        return true;
    };
    auto name = str(o, "name");
    if (!cJSON_IsObject(o) || !num("version", 1, 4, version) ||
        cJSON_GetArraySize(o) != (version == 4 ? 24 : version == 3 ? 23 : 20) ||
        (version == 4 && !decodeEvents(field(o, "events"), s.events)) ||
        !*name || strlen(name) >= sizeof(s.name) ||
        !num("pixels", 1, maxPixels, s.pixels) || !flag("grb", s.grb) ||
        !num("brightness", 1, 100, s.brightness) ||
        !num("work", 0, 0xffffff, work) || !num("comet", 0, 0xffffff, comet) ||
        !num("stripMs", 0, 10000, s.stripMs) || !num("stepMs", 0, 3000, s.stepMs) ||
        !num("holdMs", 500, 8000, s.holdMs) || !num("shortPress", 0, 4, one) ||
        !num("longPress", 0, 5, two) || !flag("analog", s.analog) ||
        !num("beepMs", 30, 500, s.beepMs) || !num("gapMs", 30, 1000, s.gapMs) ||
        !list("lamps", s.lamps, version == 1 ? 2 : 5) ||
        !list("channels", s.channels, version == 1 ? 4 : 5) ||
        !list("scene", s.scene, 255)) return false;
    if (!strcmp(str(o, "mode"), "rgbcct")) s.mode = Mode::RgbCct;
    else if (strcmp(str(o, "mode"), "tower")) return false;
    if (version == 1) {
        bool enabled;
        if (!flag("buzzer", enabled)) return false;
        s.buzzerPin = enabled ? Terminal::Warm : Terminal::Unused;
    } else {
        unsigned pin;
        if (!num("buzzerPin", 0, 5, pin)) return false;
        s.buzzerPin = Terminal(pin);
    }
    if (!s.validMapping()) return false;
    memcpy(s.name, name, strlen(name) + 1);
    s.work = color(work);
    s.comet = color(comet);
    if (version >= 3) {
        unsigned white, tail;
        if (!flag("rgbw", s.rgbw) || !num("workWhite", 0, 255, white) ||
            !num("cometWhite", 0, 255, tail) || (!s.rgbw && (white || tail))) return false;
        s.work.w = uint8_t(white);
        s.comet.w = uint8_t(tail);
    }
    if (s.work == Color{} || s.comet == Color{}) return false;
    s.shortPress = Action(one);
    s.longPress = Action(two);
    out = s;
    return true;
}
} // namespace panda
