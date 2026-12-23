#pragma once
#include <array>
#include <cstdint>
#include <cstring>

namespace panda {
struct BoardIdentity {
    static constexpr char revision[] = "1.5";
    static constexpr unsigned recordBytes = 17;
    using Words = std::array<uint32_t, (recordBytes + 3) / 4>;

    char serial[recordBytes + 1]{};
    bool revisionKnown = false;

    // Legacy BLOCK3 contains "serial|revision" in little-endian register order.
    // An unprovisioned prototype uses the build revision. Reject other pinouts.
    bool decode(const Words &words) {
        *this = {};
        char record[recordBytes + 1]{};
        for (unsigned i = 0; i < recordBytes; ++i)
            record[i] = char((words[i / 4] >> (8 * (i % 4))) & 0xff);
        const char *separator = std::strchr(record, '|');
        if (!separator) return true;
        if (std::strcmp(separator + 1, revision) != 0) return false;
        revisionKnown = true;
        for (auto p = record; p != separator; ++p)
            if (*p < ' ' || *p > '~') return true;
        std::memcpy(serial, record, separator - record);
        return true;
    }
};
} // namespace panda
