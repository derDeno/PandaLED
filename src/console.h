#pragma once

#include "lighting.h"
#include <string_view>

namespace panda {

// Volatile bench controls. Never accept arbitrary pin numbers or partial commands.
class Console {
    char line_[64]{};
    size_t size_ = 0;
    bool invalid_ = false;
    bool strip_ = false, analog_ = false;

    template<size_t N>
    static bool values(std::string_view text, std::array<uint8_t, N> &out) {
        for (auto &v : out) {
            while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
            if (text.empty()) return false;
            unsigned number = 0;
            while (!text.empty() && text.front() != ' ') {
                if (text.front() < '0' || text.front() > '9') return false;
                number = number * 10 + unsigned(text.front() - '0');
                if (number > 255) return false;
                text.remove_prefix(1);
            }
            v = uint8_t(number);
        }
        return text.find_first_not_of(' ') == std::string_view::npos;
    }

    static bool execute(std::string_view line, Lighting &lights, Time now) {
        if (line == "off") lights.off();
        else if (line == "analog off") lights.analogOff();
        else if (line == "boot") lights.boot(now);
        else if (line == "boot strip") lights.boot(now, true, false);
        else if (line == "boot tower") lights.boot(now, false, true);
        else if (line == "strip off") lights.stripOff();
        else if (line == "toggle") lights.act(Action::ToggleStrip);
        else if (line == "tower red") return lights.tower(0);
        else if (line == "tower yellow") return lights.tower(1);
        else if (line == "tower green") return lights.tower(2);
        else if (line == "beep") return lights.beep(now, 1);
        else if (line == "beep off") return lights.beep(now, 0);
        else if (line.size() == 6 && line.substr(0, 5) == "beep " &&
                 line[5] >= '1' && line[5] <= '3')
            return lights.beep(now, line[5] - '0');
        else if (line.substr(0, 4) == "pwm ") {
            Levels levels{};
            return values(line.substr(4), levels) && lights.pwm(levels);
        } else if (line.substr(0, 7) == "lightw ") {
            std::array<uint8_t, 5> v{};
            if (!lights.rgbw() || !values(line.substr(7), v) || !v[4] || v[4] > 100 ||
                !(v[0] || v[1] || v[2] || v[3])) return false;
            lights.light({v[0], v[1], v[2], v[3]}, v[4]);
        } else if (line.substr(0, 6) == "light ") {
            std::array<uint8_t, 4> v{};
            if (!values(line.substr(6), v) || v[3] > 100 || !v[3] || !(v[0] || v[1] || v[2]))
                return false;
            lights.light({v[0], v[1], v[2]}, v[3]);
        } else return false;
        return true;
    }

public:
    enum class Result { Pending, Applied, Rejected };
    bool affectsStrip() const { return strip_; }
    bool affectsAnalog() const { return analog_; }

    Result feed(char c, Lighting &lights, Time now) {
        if (c != '\n' && c != '\r') {
            if (size_ == sizeof(line_) || c < ' ' || c > '~') invalid_ = true;
            else line_[size_++] = c;
            return Result::Pending;
        }
        if (!size_ && !invalid_) return Result::Pending;
        const std::string_view command{line_, size_};
        const bool ok = !invalid_ && execute(command, lights, now);
        const bool both = command == "off" || command.substr(0,4) == "boot";
        strip_ = both || command == "toggle" || command == "strip off" || command.substr(0,5) == "light";
        analog_ = both || (!strip_ && command.substr(0,4) != "beep");
        size_ = 0;
        invalid_ = false;
        return ok ? Result::Applied : Result::Rejected;
    }
};

inline bool webCommand(std::string_view text, bool test, Lighting &lights, Time now, Time &until) {
    const bool stop = text == "off" || text == "strip off" || text == "analog off" || text == "beep off";
    if ((!test && !stop) || text.empty() || text.size() > 63 ||
        text.find_first_of("\r\n") != std::string_view::npos) return false;
    Console console;
    for (auto c : text) console.feed(c, lights, now);
    if (console.feed('\n', lights, now) != Console::Result::Applied) return false;
    // Stopping one output must never extend or cancel a test on the other.
    if (lights.idle()) until = 0;
    else if (!stop) until = now + 20000;
    return true;
}
} // namespace panda
