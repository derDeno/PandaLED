#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace panda {

struct Color {
    uint8_t r, g, b, w = 0;
    constexpr bool operator==(const Color &c) const {
        return r == c.r && g == c.g && b == c.b && w == c.w;
    }
};

enum class Action { None, ToggleStrip, ToggleAnalog, ToggleBoth, Off, Restart };
enum class Mode { Disabled, Tower, RgbCct };
enum class Terminal { Red, Green, Blue, Warm, Cool, Unused };
using Levels = std::array<uint8_t, 5>;

namespace profile {
// V1.5 bench presets. Match these to the installed loads before flashing.
inline constexpr size_t pixels = 79;
inline constexpr bool grb = true;
inline constexpr unsigned stripBudgetMa = 500;
inline constexpr Color workLight{255, 255, 255};
inline constexpr unsigned brightness = 50; // percent before current limiting
inline constexpr Color comet{70, 165, 255};
inline constexpr unsigned stripBootMs = 1200; // 0 disables the animation

// Tower lights in startup order (red, yellow, green). The active buzzer
// has a separate switched output and is never part of the lamp test.
inline constexpr std::array<Terminal, 3> tower{
    Terminal::Red, Terminal::Blue, Terminal::Green};
inline constexpr unsigned towerStepMs = 400; // 75% on, 25% off. 0 disables the test.
inline constexpr Terminal buzzer = Terminal::Cool; // CW, gray wire on the V1.5 test tower
inline constexpr unsigned beepMs = 120;
inline constexpr unsigned beepGapMs = 150;
inline constexpr std::array<Terminal, 5> rgbCct{
    Terminal::Red, Terminal::Green, Terminal::Blue, Terminal::Warm, Terminal::Cool};
inline constexpr Levels analogScene{0, 0, 0, 40, 40};

inline constexpr Action shortPress = Action::ToggleStrip;
inline constexpr Action longPress = Action::Restart;
inline constexpr unsigned holdMs = 3000;
inline constexpr unsigned debounceMs = 30;

template<size_t N>
constexpr bool unique(const std::array<Terminal, N> &map) {
    unsigned used = 0;
    for (auto terminal : map) {
        if (terminal == Terminal::Unused) continue;
        const auto i = static_cast<unsigned>(terminal);
        if (i >= 5 || (used & (1u << i))) return false;
        used |= 1u << i;
    }
    return true;
}
static_assert(unique(std::array{tower[0], tower[1], tower[2], buzzer}) && unique(rgbCct),
              "The buzzer and each lamp require separate terminals");
static_assert(beepMs >= 30 && beepMs <= 500 && beepGapMs >= 30 && beepGapMs <= 1000);
static_assert(pixels > 0 && pixels <= 300 && stripBudgetMa > pixels && stripBudgetMa <= 20000);
static_assert(brightness > 0 && brightness <= 100);
static_assert(holdMs >= 500 && debounceMs >= 10 && debounceMs < holdMs);
static_assert(shortPress != Action::Restart, "Restart requires a long press");
static_assert(stripBootMs <= 10000 && towerStepMs <= 5000);
} // namespace profile

enum class Event : uint8_t { Prepare, Print, Pause, Attention, Error, Cancel, Finish, Open, Close, None };
constexpr size_t eventCount = size_t(Event::None);
inline constexpr const char *eventKeys[] = {"prepare","print","pause","attention","error","cancel","finish","open","close"};
static_assert(std::size(eventKeys) == eventCount);
enum class Effect : uint8_t { Ignore, Off, Steady, Blink };
struct Pattern {
    Effect effect = Effect::Ignore;
    uint16_t halfPeriod = 500;
    uint16_t seconds = 0; // zero follows the current phase
};
struct EventRule {
    Pattern strip, analog;
    Color color;
    uint8_t brightness;
    uint8_t lamp; // logical red, yellow, green
    Levels levels; // logical RGB+CCT values
    bool beep = false;
};
struct EventProfile {
    bool enabled = true;
    std::array<EventRule, eventCount> rules{{
        {{Effect::Steady}, {Effect::Steady}, {255,255,255}, 30, 1, {100,70,0,0,0}},
        {{Effect::Steady}, {Effect::Steady}, {255,255,255}, 50, 2, {0,100,0,0,0}},
        {{Effect::Steady}, {Effect::Steady}, {255,255,255}, 50, 1, {100,70,0,0,0}},
        {{Effect::Blink}, {Effect::Blink}, {255,185,0}, 50, 1, {100,70,0,0,0}, true},
        {{Effect::Blink}, {Effect::Steady}, {255,0,0}, 50, 0, {120,0,0,0,0}, true},
        {{Effect::Off,500,5}, {Effect::Off,500,5}, {255,100,0}, 50, 1, {100,45,0,0,0}},
        {{Effect::Steady,500,120}, {Effect::Blink,500,30}, {0,255,0}, 50, 2, {0,100,0,0,0}},
        {{Effect::Steady}, {Effect::Ignore}, {255,255,255}, 50, 1, {0,0,0,40,40}},
        {{Effect::Ignore,500,3}, {Effect::Ignore,500,3}, {255,255,255}, 50, 1, {0,0,0,40,40}}
    }};
};

// Both maps are retained. Only the selected load can drive CN2.
struct Settings {
    char name[49] = "PandaLED";
    unsigned pixels = profile::pixels;
    bool grb = profile::grb;
    bool rgbw = false;
    unsigned brightness = profile::brightness;
    Color work = profile::workLight, comet = profile::comet;
    unsigned stripMs = profile::stripBootMs, stepMs = profile::towerStepMs;
    unsigned holdMs = profile::holdMs;
    Action shortPress = profile::shortPress, longPress = profile::longPress;
    Mode mode = Mode::Tower;
    bool analog = true;
    Terminal buzzerPin = profile::buzzer;
    unsigned beepMs = profile::beepMs, gapMs = profile::beepGapMs;
    std::array<Terminal, 3> lamps = profile::tower;
    std::array<Terminal, 5> channels = profile::rgbCct;
    Levels scene = profile::analogScene;
    EventProfile events;
    bool validMapping() const {
        return profile::unique(std::array{lamps[0], lamps[1], lamps[2], buzzerPin}) &&
               profile::unique(channels);
    }
};
} // namespace panda
