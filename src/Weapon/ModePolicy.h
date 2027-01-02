#pragma once

#include <cstdint>

namespace ModePolicy
{
    enum class Restriction { None, Ammo, Low };

    [[nodiscard]] constexpr Restriction Check(bool RestrictedAmmo, std::uint32_t Loaded, std::uint32_t Capacity,
        std::uint32_t Rounds, std::uint32_t Percent)
    {
        if (RestrictedAmmo)
            return Restriction::Ammo;
        if ((Rounds && Loaded <= Rounds) ||
            (Percent && Capacity && std::uint64_t{ Loaded } * 100 <= std::uint64_t{ Capacity } * Percent))
            return Restriction::Low;
        return Restriction::None;
    }

    enum class Action { None, Restore, SelectSemi };

    [[nodiscard]] constexpr Action Evaluate(bool Compatible, bool Recheck, bool HasSelector, bool Automatic, Restriction Limit)
    {
        if (!Compatible)
            return Recheck && HasSelector ? Action::Restore : Action::None;
        return Automatic && Limit != Restriction::None ? Action::SelectSemi : Action::None;
    }
}
