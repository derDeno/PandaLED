#pragma once
#include <array>
#include <cstdint>
#include <cstring>

namespace panda {
// Only the HTTP task uses this table. Persist on login and revocation, never on polling.
struct Sessions {
    using Digest = std::array<uint8_t, 32>;
    static constexpr unsigned capacity = 8;
    uint8_t adminSalt[16]{};
    Digest entries[capacity]{};

    int find(const Digest &key) const {
        for (unsigned i = 0; i < capacity; ++i) {
            uint8_t diff = 0, used = 0;
            for (unsigned j = 0; j < key.size(); ++j) {
                diff |= entries[i][j] ^ key[j];
                used |= entries[i][j];
            }
            if (used && !diff) return int(i);
        }
        return -1;
    }

    void remove(unsigned index) {
        for (unsigned i = index; i + 1 < capacity; ++i) entries[i] = entries[i+1];
        entries[capacity-1] = {};
    }

    void add(const Digest &key, const uint8_t (&salt)[16]) {
        memcpy(adminSalt, salt, sizeof(adminSalt));
        for (unsigned i = capacity - 1; i > 0; --i) entries[i] = entries[i-1];
        entries[0] = key;
    }

    bool matches(const uint8_t (&salt)[16]) const {
        return !memcmp(adminSalt, salt, sizeof(adminSalt));
    }
};
} // namespace panda
