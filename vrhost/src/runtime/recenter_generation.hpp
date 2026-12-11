#pragma once
#include <cstdint>

namespace OutRunVrRecenterGeneration
{
    // A synthetic request may invalidate caches a frame before the LOCAL
    // replacement succeeds. Observe the committed generation, not the request
    // or the bool return (true also means there was nothing pending).
    template<class ReadGeneration, class Apply, class Invalidate>
    bool ApplyAndInvalidate(bool alreadyInvalidatedThisFrame,
        ReadGeneration&& readGeneration, Apply&& apply,
        Invalidate&& invalidate)
    {
        const std::uint64_t before = readGeneration();
        const bool applied = apply();
        const std::uint64_t after = readGeneration();
        if (before != after && !alreadyInvalidatedThisFrame)
            invalidate();
        return applied;
    }

    // Automatic focus-return must not pin the theater to an inferred/untracked
    // headset pose while the runtime is still resuming. An explicit in-game
    // recenter retains its existing valid-pose semantics.
    constexpr bool FocusPoseReady(bool automaticFocusOnly, bool visible,
        bool orientationTracked, bool positionTracked) noexcept
    {
        return !automaticFocusOnly ||
            (visible && orientationTracked && positionTracked);
    }
}
