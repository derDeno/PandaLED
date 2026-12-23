#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace panda {
struct Hostnames {
    static constexpr char preferred[] = "pandaled";
    char fallback[sizeof("pandaled-ffffff")]{};

    void init(const uint8_t (&mac)[6]) {
        std::snprintf(fallback, sizeof(fallback), "%s-%02x%02x%02x", preferred,
                      mac[3], mac[4], mac[5]);
    }

    const char *select(bool occupied) const { return occupied ? fallback : preferred; }

    // The responder may rename the host during probing, e.g. on concurrent boots.
    const char *afterProbe(const char *requested, const char *actual) const {
        if (!std::strcmp(requested, actual)) return requested;
        return !std::strcmp(requested, preferred) ? fallback : nullptr;
    }
};
} // namespace panda
