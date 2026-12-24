#pragma once
#include <cstdint>

namespace mwbui {
    struct Choice {
        const char* name;
        const char* damage;
        std::uint32_t form, count;
        bool current;
    };

    // Callers own all strings until return. No allocator or game objects cross the DLL boundary.
    struct HostV1 {
        std::uint32_t size;
        bool (*active)();
        void (*weapon)(const char* name, const char* mode, int capacity, int clip, int reserve, bool always);
        void (*check)(int level, int kind, float x, float y, bool atCounter);
        bool (*open)(const Choice*, std::uint32_t count, bool toggle);
        int (*poll)();  // 0 pending, 1 confirm, -1 cancel
        int (*close)(bool confirm);
    };
    struct HostV2 : HostV1 {
        bool (*update)(const Choice*, std::uint32_t);
    };
    using Bind = bool (*)(const HostV1*);
    using BindV2 = bool (*)(const HostV2*);
}
