#pragma once
#include <cstdint>

namespace OutRunVR::FieldSky
{
    // Bounded in both rate and total bytes, including during transition thrash.
    struct SampleBudget
    {
        unsigned lines = 0;
        std::uint64_t tick = 0, key = 0;
        bool Allow(std::uint64_t now, std::uint64_t next) noexcept
        {
            if (lines >= 240 || (lines &&
                now - tick < (key == next ? 1000u : 100u)))
                return false;
            ++lines;
            tick = now;
            key = next;
            return true;
        }
    };
}
