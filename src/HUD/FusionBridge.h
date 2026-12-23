#pragma once
#include "FusionHost.h"
#include <atomic>

namespace mwbui {
    inline std::atomic<const HostV1*> host{};
    inline const HostV1* Active()
    {
        const auto* api = host.load();
        return api && api->active() ? api : nullptr;
    }
}
