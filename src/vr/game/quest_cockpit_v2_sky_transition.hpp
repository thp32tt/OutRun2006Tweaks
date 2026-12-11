#pragma once
#include <cmath>
#include <cstdint>

namespace OutRunVR::QuestSkyTransition
{
    // The verified 4521C0 sky records have two independently drawable
    // groups. Reuse the original admission threshold; absent object IDs,
    // flags or invalid alphas do not establish an incoming sky.
    struct Record
    {
        std::uint32_t flagsA, flagsB;
        float alphaA, alphaB;
        std::uint32_t objectA, objectB, objectC;
    };

    inline bool Finite(const Record& record) noexcept
    {
        return std::isfinite(record.alphaA) && std::isfinite(record.alphaB);
    }

    inline bool Drawable(const Record& record) noexcept
    {
        constexpr std::uint32_t None = 0xffffffffu;
        constexpr float OriginalThreshold = 0.100000001f;
        return Finite(record) &&
            ((record.flagsA != 0u && record.alphaA > OriginalThreshold &&
              (record.objectA != None || record.objectB != None)) ||
             (record.flagsB != 0u && record.alphaB > OriginalThreshold &&
              record.objectC != None));
    }

    // Raw GameState values are the pinned game ABI (validated against the
    // named enums at the call site). The exact sky producer plus two drawable
    // records is required; ordinary single-sky gameplay stays untouched.
    constexpr bool EligiblePhase(std::uint32_t state) noexcept
    {
        switch (state)
        {
        case 0x0d: // START
        case 0x0e: // WARP
        case 0x0f: // RESTART
        case 0x10: // GAME (course-to-course cross-fade)
        case 0x13: // GOAL
        case 0x14: // TIMEUP
        case 0x15: // LINK_TIMEUP
            return true;
        default:
            return false;
        }
    }

    inline bool SuppressOutgoing(bool enabled, std::uint32_t state,
        const Record& incoming, const Record& outgoing) noexcept
    {
        return enabled && EligiblePhase(state) &&
            Drawable(incoming) && Drawable(outgoing);
    }
}
