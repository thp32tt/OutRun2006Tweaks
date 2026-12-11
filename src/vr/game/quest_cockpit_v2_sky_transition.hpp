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

    inline std::uint8_t DrawableMask(const Record& record) noexcept
    {
        constexpr std::uint32_t None = 0xffffffffu;
        constexpr float OriginalThreshold = 0.100000001f;
        if (!Finite(record)) return 0;
        const bool a = record.flagsA != 0u && record.alphaA > OriginalThreshold &&
            (record.objectA != None || record.objectB != None);
        const bool b = record.flagsB != 0u && record.alphaB > OriginalThreshold &&
            record.objectC != None;
        return static_cast<std::uint8_t>((a ? 1u : 0u) | (b ? 2u : 0u));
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

    struct SuppressionPlan
    {
        std::uint8_t incomingMask = 0; // clear these incoming flags during Draw
        std::uint8_t outgoingMask = 0; // clear these outgoing flags during Draw
        constexpr bool Active() const noexcept
        {
            return (incomingMask | outgoingMask) != 0;
        }
    };

    inline SuppressionPlan Plan(bool enabled, std::uint32_t state,
        const Record& incoming, const Record& outgoing) noexcept
    {
        if (!enabled || !EligiblePhase(state) ||
            !Finite(incoming) || !Finite(outgoing))
            return {};
        // Overlap must be within the SAME original group. If a destination
        // only has group B, dropping the older group's A base sky would leave
        // a hole. Keep non-overlapping groups entirely native.
        const auto overlap = DrawableMask(incoming) & DrawableMask(outgoing);
        SuppressionPlan result{};
        const auto select = [&](std::uint8_t bit, float inAlpha, float outAlpha)
        {
            if ((overlap & bit) == 0) return;
            // Prefer the more visible record; a low-alpha destination must
            // not erase an opaque outgoing sky prematurely. Stable tie goes
            // to the destination. Original alpha values are never forced.
            if (inAlpha >= outAlpha)
                result.outgoingMask |= bit;
            else
                result.incomingMask |= bit;
        };
        // 4521C0 checks +0x00 and +0x04 independently, but one flag
        // enables BOTH draws. Keep native group A when suppressing its
        // weaker record would also remove a slot absent from the winner.
        const auto coversGroupA = [](const Record& winner, const Record& loser) {
            constexpr std::uint32_t None = 0xffffffffu;
            return (loser.objectA == None || winner.objectA != None) &&
                   (loser.objectB == None || winner.objectB != None);
        };
        const bool incomingWinsA = incoming.alphaA >= outgoing.alphaA;
        if (incomingWinsA ? coversGroupA(incoming, outgoing) :
                            coversGroupA(outgoing, incoming))
            select(1u, incoming.alphaA, outgoing.alphaA);
        select(2u, incoming.alphaB, outgoing.alphaB);
        return result;
    }
}
