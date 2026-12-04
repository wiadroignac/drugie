#include "drugie/core/Id.hpp"

#include <mutex>
#include <random>

namespace drugie::core {

ObjectId generateId() {
    static std::mutex mutex;
    static std::mt19937_64 engine{[] {
        std::random_device rd;
        std::seed_seq seq{rd(), rd(), rd(), rd(), rd(), rd(), rd(), rd()};
        return std::mt19937_64{seq};
    }()};

    static constexpr char kHex[] = "0123456789abcdef";
    std::lock_guard lock(mutex);
    ObjectId id(32, '0');
    for (int half = 0; half < 2; ++half) {
        auto bits = engine();
        for (int i = 0; i < 16; ++i) {
            id[half * 16 + i] = kHex[bits & 0xF];
            bits >>= 4;
        }
    }
    return id;
}

bool isValidId(const ObjectId& id) {
    if (id == kRootId) return true;
    if (id.size() != 32) return false;
    for (char c : id) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

}  // namespace drugie::core
