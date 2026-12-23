#include "console.h"

#include <cassert>
#include <cstdio>

using namespace panda;

static void checkButton() {
    Button b;
    constexpr Time hold = profile::holdMs;
    // Held across reset, contact bounce and the first release must be ignored.
    for (Time t = 0; t <= hold + 100; t += 10)
        assert(b.sample(t < hold, t) == Action::None);
    auto key = [&](Time t, bool down) { return b.sample(down, t + hold + 200); };
    assert(key(0, true) == Action::None);
    assert(key(10, false) == Action::None);
    assert(key(60, false) == Action::None);
    assert(key(100, true) == Action::None);
    assert(key(130, true) == Action::None);
    assert(key(200, false) == Action::None);
    assert(key(210, true) == Action::None);
    assert(key(220, false) == Action::None);
    assert(key(249, false) == Action::None);
    assert(key(250, false) == profile::shortPress);
    assert(key(300, false) == Action::None);
    for (Time t = 400; t < 400 + hold; t += 10) assert(key(t, true) == Action::None);
    assert(key(400 + hold, false) == Action::None);
    assert(key(430 + hold, false) == profile::longPress);
    assert(key(500 + hold, false) == Action::None);

    // The first sample can be much later than power-on.
    Button boot;
    for (Time t = 5000; t <= 9000; t += 10)
        assert(boot.sample(t >= 5010 && t < 8990, t) == Action::None);
    assert(boot.sample(false, 9030) == Action::None);
    assert(boot.sample(true, 9100) == Action::None);
    assert(boot.sample(true, 9130) == Action::None);
    assert(boot.sample(false, 9100 + hold - 1) == Action::None);
    assert(boot.sample(false, 9130 + hold - 1) == profile::shortPress);
}

static void checkLimit() {
    Pixels pixels{};
    pixels.front() = Color{255, 0, 0};
    limit(pixels);
    assert((pixels.front() == Color{255, 0, 0}));
    pixels.fill(Color{255, 255, 255});
    limit(pixels);
    unsigned sum = 0;
    for (auto c : pixels) {
        assert(c.r == c.b && c.g == c.r && c.r > 0);
        sum += c.r + c.g + c.b;
    }
    assert(profile::pixels * 255 + sum * 20 <= profile::stripBudgetMa * 255);
}

static void checkAnimation() {
    Lighting lights(Mode::Tower);
    Frame frame;
    constexpr Time base = 1LL << 33;
    lights.boot(base);
    lights.render(base, frame);
    assert(frame.pixels.front() == scale(profile::comet, profile::brightness, 100));
    assert(frame.pixels.back() == Color{});
    bool reachedEnd = false;
    for (Time t = 0; t <= 1200; t += 10) {
        lights.render(base + t, frame);
        Levels expected{};
        if (t < 1200 && t % 400 < 300) expected[size_t(profile::tower[t / 400])] = 255;
        assert(frame.levels == expected);
        if (!(frame.pixels[profile::pixels - 1] == Color{})) reachedEnd = true;
    }
    assert(reachedEnd && !lights.animating() && frame.pixels == Pixels{});
    lights.boot(base + 2000);
    lights.act(Action::ToggleStrip);
    lights.render(base + 2450, frame);
    assert(frame.levels[size_t(profile::tower[1])] == 255);
    const auto steady = frame.pixels;
    assert(steady != Pixels{});
    unsigned sum = 0;
    for (size_t i = 0; i < steady.size(); ++i) {
        const auto c = steady[i];
        assert(c == (i < profile::pixels ? steady.front() : Color{}));
        sum += c.r + c.g + c.b;
    }
    assert(sum * 20 <= (profile::stripBudgetMa - profile::pixels) * 255);
    lights.render(base + 3300, frame);
    assert(frame.levels == Levels{} && frame.pixels == steady);
    lights.act(Action::ToggleStrip);
    lights.render(base + 3400, frame);
    assert(frame.pixels == Pixels{});
    lights.boot(base + 4000);
    lights.act(Action::Restart);
    lights.render(base + 4100, frame);
    assert(!lights.animating() && frame.pixels == Pixels{} && frame.levels == Levels{});
}

static void checkBuzzer() {
    Lighting tower(Mode::Tower);
    Frame frame;
    constexpr Time start = 1LL << 33;
    constexpr Time pulse = profile::beepMs;
    constexpr Time period = pulse + profile::beepGapMs;
    constexpr size_t buzzer = static_cast<size_t>(Terminal::Cool);
    assert(!tower.beep(start, 4));
    assert(tower.tower(0));
    tower.act(Action::ToggleStrip);
    assert(tower.beep(start, 3));
    for (Time t = 0; t <= 2 * period + pulse; ++t) {
        if (t == 50) assert(!tower.beep(start + t, 3));
        if (t == period) assert(tower.tower(2));
        tower.render(start + t, frame);
        Levels expected{};
        expected[t < period ? 0 : 1] = 255; // R then G
        if (t % period < pulse) expected[buzzer] = 255;
        assert(frame.levels == expected && frame.pixels != Pixels{});
    }
    assert(!tower.animating());
    for (auto action : {Action::Off, Action::Restart}) {
        assert(tower.beep(start, 1));
        tower.act(action);
        tower.render(start + 10, frame);
        assert(frame.levels == Levels{} && !tower.animating());
    }
    assert(tower.beep(start, 2));
    const Time reboot = start + 10;
    tower.boot(reboot);
    tower.render(reboot + 10, frame);
    assert(!frame.levels[buzzer]);
    tower.render(reboot + 1200, frame);
    assert(!tower.animating() && frame.levels == Levels{});
}

static void checkConsole() {
    Lighting tower(Mode::Tower), rgb(Mode::RgbCct), disabled(Mode::Disabled);
    Frame frame;
    Console console;
    using Result = Console::Result;
    auto send = [&](Lighting &lights, std::string_view command) {
        for (char c : command) assert(console.feed(c, lights, 0) == Result::Pending);
        return console.feed('\r', lights, 0) == Result::Applied;
    };
    assert(send(tower, "boot"));
    assert(send(tower, "tower green"));
    assert(!send(tower, "pwm 1 2 3 4 5"));
    tower.render(10, frame);
    assert(frame.levels[size_t(profile::tower[2])] == 255 && frame.pixels != Pixels{});
    assert(send(tower, "light 10 0 0 50"));
    assert(!send(tower, "beep 0") && !send(tower, "beep 4") && !send(tower, "beep on"));
    assert(send(tower, "beep 2"));
    tower.render(0, frame);
    assert((frame.levels == Levels{0, 255, 0, 0, 255}));
    assert(send(tower, "beep off"));
    tower.render(0, frame);
    assert((frame.levels == Levels{0, 255, 0, 0, 0}));
    assert(send(tower, "beep"));
    assert(send(tower, "analog off"));
    tower.render(20, frame);
    assert(frame.levels == Levels{} && frame.pixels != Pixels{});
    assert(!tower.animating());
    for (auto line : {"light 0 0 0 10", "light -1 0 0 20", "light 256 0 0 20",
                      "light 10 20 30 101", "light 20 30", "light 1 2 3 10 extra",
                      "off                                                             x"})
        assert(!send(tower, line));
    tower.render(500, frame);
    assert((frame.pixels[0] == Color{5, 0, 0}));
    assert(send(tower, "off"));
    assert(console.feed('\n', tower, 500) == Result::Pending);
    tower.render(510, frame);
    assert(frame.pixels == Pixels{} && frame.levels == Levels{});
    for (auto *lights : {&rgb, &disabled}) {
        lights->boot(0);
        lights->render(100, frame);
        assert(frame.levels == Levels{});
        assert(!send(*lights, "tower red"));
        assert(!send(*lights, "beep 3") && !send(*lights, "beep off"));
    }
    assert(!send(disabled, "pwm 1 2 3 4 5"));
    assert(send(rgb, "pwm 1 2 3 4 255"));
    assert(!send(rgb, "pwm 0 0 0 0"));
    rgb.render(0, frame);
    assert((frame.levels == Levels{1, 2, 3, 4, 255}));
    rgb.act(Action::ToggleAnalog);
    rgb.render(10, frame);
    assert(frame.levels == Levels{});
    rgb.act(Action::ToggleBoth);
    rgb.render(20, frame);
    assert(frame.levels == profile::analogScene && frame.pixels != Pixels{});
}

static void checkWebCommands() {
    Lighting lights;
    lights.configure(Settings{});
    Time until = 0;
    assert(!webCommand("tower green", false, lights, 1, until));
    assert(!webCommand("toggle", false, lights, 1, until));
    assert(!webCommand("off\nboot", true, lights, 1, until));
    assert(lights.idle() && !until);
    assert(webCommand("tower green", true, lights, 3, until));
    assert(webCommand("light 255 255 255 10", true, lights, 4, until));
    assert(webCommand("strip off", false, lights, 5000, until));
    assert(!lights.on() && !lights.idle() && until == 20004);
    assert(webCommand("light 255 0 0 10", true, lights, 6000, until));
    assert(webCommand("analog off", false, lights, 7500, until));
    assert(lights.on() && until == 26000);
    assert(webCommand("off", false, lights, 9000, until));
    assert(lights.idle() && !until);
}

int main() {
    checkWebCommands();
    checkButton();
    checkLimit();
    checkAnimation();
    checkBuzzer();
    checkConsole();
    std::puts("PASS: button, boot, current limit, tower lights, buzzer, PWM and serial controls");
}
