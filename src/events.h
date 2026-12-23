#pragma once
#include "lighting.h"

namespace panda {
struct Scene {
    Event event = Event::None;
    Time since = -1;
    bool same(Scene other) const { return event == other.event && since == other.since; }
    bool alert() const { return event == Event::Error || event == Event::Attention; }
};

enum class StripLock { Free, AwaitStatus, FirstLayer, Inspecting };

// MQTT owns the timeline. Only this small snapshot crosses into the output task.
struct Timeline {
    Scene phase, door, job;
    StripLock lock = StripLock::Free;
    bool active = false;
    int doorState = -1;
    Time alertAt = -1;
    Time clearAfter = -1;
    void observe(Event next, bool running, int open, Time now) {
        if (next == Event::None && !running &&
            (phase.event == Event::Finish || phase.event == Event::Cancel)) {
            // Keep afterglow through IDLE without restarting its clock.
            next = phase.event;
        }
        if (phase.event != next) {
            // A terminal report after boot or reconnect is history.
            if (running || active || next == Event::None) {
                phase = {next, now};
                if (phase.alert() && active) alertAt = now;
            }
        }
        active = running;
        if (!running) job = {};
        else if ((next == Event::Prepare || next == Event::Print) && next != job.event)
            job = {next, now};
        if (doorState != open) {
            door = {open == 1 ? Event::Open : open == 0 && doorState == 1 ? Event::Close : Event::None, now};
            doorState = open;
        }
    }

    Scene select(const EventProfile &profile, bool strip, Time now) const {
        if (!profile.enabled) return {};
        auto matches = [&](Scene s) {
            if (s.event == Event::None) return false;
            const auto &r = profile.rules[size_t(s.event)];
            const auto &p = strip ? r.strip : r.analog;
            return p.effect != Effect::Ignore && (!p.seconds || now - s.since < p.seconds * 1000);
        };
        if (phase.alert() && matches(phase)) return phase;
        if (matches(door)) return door;
        if (matches(phase)) return phase;
        return matches(job) ? job : Scene{};
    }
};

class Automation {
    struct Output {
        Scene scene;
        bool manual = false, lit = false;

        bool apply(Scene next, const Settings &cfg, bool strip, Time now, Lighting &lights) {
            const bool changed = !scene.same(next);
            if (changed) {
                const bool owned = !manual && scene.event != Event::None;
                scene = next;
                manual = lit = false;
                if (next.event == Event::None) {
                    if (owned) {
                        if (strip) lights.stripOff();
                        else lights.analogOff();
                    }
                    return owned;
                }
            }
            if (manual || next.event == Event::None) return false;
            const auto &rule = cfg.events.rules[size_t(next.event)];
            const auto &p = strip ? rule.strip : rule.analog;
            const bool on = p.effect == Effect::Steady ||
                (p.effect == Effect::Blink && ((now - next.since) / p.halfPeriod) % 2 == 0);
            if (!changed && lit == on) return false;
            lit = on;
            if (strip) {
                auto color = rule.color;
                if (!cfg.rgbw) color.w = 0;
                if (on && !(color == Color{})) lights.light(color, rule.brightness);
                else lights.stripOff();
            } else {
                lights.lampsOff(); // A blink edge must not shorten the buzzer pulse.
                if (on && cfg.mode == Mode::Tower) lights.tower(rule.lamp);
                if (on && cfg.mode == Mode::RgbCct) lights.pwm(rule.levels);
            }
            return true;
        }
    } strip_, analog_;
    Time lastBeep_ = -1;
    bool testing_ = false;
public:
    StripLock lock = StripLock::Free;
    bool blocked() const { return lock != StripLock::Free; }
    void resetOutputs() { strip_ = {}; analog_ = {}; testing_ = false; }
    void stopTest() {
        if (!testing_) return;
        testing_ = false;
        // Keep explicit off overrides when a test is stopped from the dashboard.
        if (!strip_.manual) strip_ = {};
        if (!analog_.manual) analog_ = {};
    }
    void manual(bool strip, bool analog) {
        if (strip) strip_.manual = true;
        if (analog) analog_.manual = true;
    }
    const char *source(bool strip) const {
        const auto &out = strip ? strip_ : analog_;
        return testing_ || out.manual || out.scene.event == Event::None ? "" : eventKeys[size_t(out.scene.event)];
    }

    bool tick(Time now, const Settings &cfg, const Timeline &t, Lighting &lights, bool test) {
        bool changed = lock != t.lock;
        lock = t.lock;
        const bool beep = t.alertAt > lastBeep_ && t.phase.alert() && t.phase.since == t.alertAt;
        lastBeep_ = std::max(lastBeep_, t.alertAt);
        if (test) {
            testing_ = true;
            return changed;
        }
        stopTest();
        changed |= strip_.apply(t.select(cfg.events, true, now), cfg, true, now, lights);
        changed |= analog_.apply(cfg.analog ? t.select(cfg.events, false, now) : Scene{}, cfg, false, now, lights);
        if (beep && cfg.events.enabled && cfg.events.rules[size_t(t.phase.event)].beep)
            changed |= lights.beep(now, 1);
        return changed;
    }
};
} // namespace panda
