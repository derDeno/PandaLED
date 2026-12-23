#pragma once

#include "profile.h"
#include <algorithm>

namespace panda {

using Time = int64_t; // monotonic milliseconds
constexpr size_t maxPixels = 300;
using Pixels = std::array<Color, maxPixels>;

class Button {
    bool raw_ = false, stable_ = false, armed_ = false;
    Time changed_ = -1, pressed_ = 0;

public:
    Action sample(bool down, Time now, const Settings &cfg = Settings{}) {
        if (changed_ < 0 || down != raw_) {
            raw_ = down;
            changed_ = now;
        }
        if (now - changed_ < profile::debounceMs) return Action::None;
        if (!armed_) {
            // A switch held during reset must first be released.
            armed_ = !down;
            return Action::None;
        }
        if (down == stable_) return Action::None;
        stable_ = down;
        if (down) {
            pressed_ = changed_;
            return Action::None;
        }
        return changed_ - pressed_ >= cfg.holdMs ? cfg.longPress : cfg.shortPress;
    }
};

inline Color scale(Color c, unsigned numerator, unsigned denominator) {
    return {uint8_t(c.r * numerator / denominator), uint8_t(c.g * numerator / denominator),
            uint8_t(c.b * numerator / denominator), uint8_t(c.w * numerator / denominator)};
}

// Estimate 1 mA idle per pixel plus 20 mA per fully lit color channel.
// Apply a common scale to the entire frame so the hue stays consistent.
inline void limit(Pixels &pixels, unsigned count = profile::pixels) {
    unsigned sum = 0;
    for (auto c : pixels) sum += c.r + c.g + c.b + c.w;
    const unsigned allowed = (profile::stripBudgetMa - count) * 255 / 20;
    if (sum > allowed) {
        for (auto &c : pixels) c = scale(c, allowed, sum);
    }
}

struct Frame {
    Pixels pixels{};
    Levels levels{}; // physical R, G, B, WW, CW
};

class Lighting {
    Settings cfg_{};
    Color color_ = profile::workLight;
    unsigned brightness_ = profile::brightness;
    bool stripOn_ = false;
    Levels levels_{};
    Time start_ = 0, stripStart_ = 0;
    bool stripBoot_ = false, towerBoot_ = false;
    Time beepStart_ = 0;
    unsigned beeps_ = 0;

    void toggleAnalog() {
        if (levels_ != Levels{}) {
            levels_ = {};
        } else if (cfg_.mode == Mode::Tower) {
            if (!tower(2) && !tower(1)) tower(0);
        } else if (cfg_.mode == Mode::RgbCct) {
            pwm(cfg_.scene);
        }
    }

public:
    explicit Lighting(Mode mode = Mode::Tower) { cfg_.mode = mode; }

    void configure(const Settings &cfg) {
        off();
        cfg_ = cfg;
        if (!cfg_.validMapping()) cfg_.analog = false;
        color_ = cfg.work;
        brightness_ = cfg.brightness;
    }

    bool on() const { return stripOn_; }
    bool rgbw() const { return cfg_.rgbw; }
    bool stripBooting() const { return stripBoot_; }
    bool towerBooting() const { return towerBoot_; }
    bool buzzing() const { return beeps_ != 0; }
    bool idle() const { return !stripOn_ && !animating() && levels_ == Levels{}; }
    bool booting() const { return stripBoot_ || towerBoot_; }
    Color color() const { return color_; }
    unsigned brightness() const { return brightness_; }
    void stripOff() { stripOn_ = stripBoot_ = false; }

    void off() {
        stripOn_ = stripBoot_ = false;
        analogOff();
    }

    void lampsOff() {
        towerBoot_ = false;
        levels_ = {};
    }

    void analogOff() {
        beeps_ = 0;
        lampsOff();
    }

    bool beep(Time now, unsigned count) {
        if (cfg_.mode != Mode::Tower || !cfg_.analog ||
            cfg_.buzzerPin == Terminal::Unused || count > 3) return false;
        // A new trigger must not extend an active pulse. Zero always cancels.
        if (count && beeps_) return false;
        beepStart_ = now;
        beeps_ = count;
        return true;
    }

    void boot(Time now, bool strip = true, bool tower = true) {
        off();
        start_ = stripStart_ = now;
        stripBoot_ = strip && cfg_.stripMs != 0;
        towerBoot_ = tower && cfg_.analog && cfg_.mode == Mode::Tower && cfg_.stepMs != 0;
    }

    void startStripAnimation(Time now) {
        stripStart_ = now;
        stripBoot_ = cfg_.stripMs != 0;
    }

    void light(Color color, unsigned percent) {
        color_ = color;
        brightness_ = std::min(percent, 100u);
        stripOn_ = true;
        stripBoot_ = false;
    }

    bool tower(size_t lamp) {
        if (!cfg_.analog || cfg_.mode != Mode::Tower || lamp >= cfg_.lamps.size() ||
            cfg_.lamps[lamp] == Terminal::Unused) return false;
        towerBoot_ = false;
        levels_ = {};
        levels_[static_cast<size_t>(cfg_.lamps[lamp])] = 255;
        return true;
    }

    bool pwm(const Levels &values) {
        if (!cfg_.analog || cfg_.mode != Mode::RgbCct) return false;
        levels_ = {};
        for (size_t i = 0; i < values.size(); ++i)
            if (cfg_.channels[i] != Terminal::Unused)
                levels_[static_cast<size_t>(cfg_.channels[i])] = values[i];
        return true;
    }

    void act(Action action) {
        if (action == Action::Off || action == Action::Restart) off();
        if (action == Action::ToggleStrip || action == Action::ToggleBoth) {
            stripBoot_ = false;
            stripOn_ = !stripOn_;
        }
        if (action == Action::ToggleAnalog || action == Action::ToggleBoth) toggleAnalog();
    }

    bool animating() const { return stripBoot_ || towerBoot_ || beeps_; }

    void render(Time now, Frame &frame, bool inhibitStrip = false) {
        const Time age = std::max<Time>(0, now - start_);
        const Time stripAge = std::max<Time>(0, now - stripStart_);
        if (stripAge >= cfg_.stripMs) stripBoot_ = false;
        if (age >= Time(cfg_.stepMs) * 3) towerBoot_ = false;
        frame.levels = levels_;
        if (beeps_) {
            const Time period = cfg_.beepMs + cfg_.gapMs;
            const Time elapsed = now - beepStart_;
            if (elapsed >= beeps_ * period - cfg_.gapMs) {
                beeps_ = 0;
            } else if (elapsed % period < cfg_.beepMs) {
                frame.levels[static_cast<size_t>(cfg_.buzzerPin)] = 255;
            }
        }
        if (towerBoot_) {
            const auto step = std::max(1u, cfg_.stepMs);
            if (age % step < step * 3 / 4) {
                const auto lamp = cfg_.lamps[age / step];
                if (lamp != Terminal::Unused) frame.levels[static_cast<size_t>(lamp)] = 255;
            }
        }
        frame.pixels.fill({});
        // Last gate before SPI, including tests, SW3, serial and boot frames.
        if (inhibitStrip) return;
        if (stripOn_) std::fill_n(frame.pixels.begin(), cfg_.pixels, scale(color_, brightness_, 100));
        if (stripBoot_) {
            constexpr int tail = 6;
            const int head = int(stripAge * (int(cfg_.pixels) + tail) / std::max(1u, cfg_.stripMs));
            for (int d = 0; d < tail; ++d) {
                const int i = head - d;
                if (i >= 0 && i < int(cfg_.pixels))
                    frame.pixels[i] = scale(cfg_.comet, (tail - d) * cfg_.brightness, tail * 100);
            }
        }
        limit(frame.pixels, cfg_.pixels);
    }
};

} // namespace panda
