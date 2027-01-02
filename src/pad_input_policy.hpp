#pragma once
#include <algorithm>
#include <array>
#include <cmath>

// No game or platform dependencies: used by the Windows input/texture code
// and Linux portable regression tests.
namespace PadInputPolicy {
    constexpr bool requiresDInput(bool hasFfb, bool classifiedGamepad) noexcept {
        // Unknown FFB devices and wheels keep the conservative legacy path.
        return hasFfb && !classifiedGamepad;
    }

    constexpr bool shouldFillMissing(bool xbox, bool recoveryRequested,
        bool completeSnapshot, bool hasRawDevices, bool actionSpecified) noexcept {
        return xbox && recoveryRequested && !completeSnapshot && !hasRawDevices && !actionSpecified;
    }

    inline float shapeSteering(float value, float deadzone) noexcept {
        if (!std::isfinite(value)) return 0.f;
        if (!std::isfinite(deadzone)) deadzone = .2f;
        const float dz = std::clamp(deadzone, 0.f, .95f);
        const float magnitude = (std::min)(std::fabs(value), 1.f);
        if (magnitude <= dz) return 0.f;
        const float x = (magnitude - dz) / (1.f - dz);
        // Gentle near-centre response; retain full steering lock.
        return std::copysign(x * (.55f + .45f * x * x), value);
    }
    // Search every existing per-device location before common sprites. The
    // caller supplies the OS file query, not the case-sensitive path-cache.
    template<class Path, class Exists>
    Path choosePadAtlas(const Path& base, const Path& pack, const Path& family,
        const Path& indexed, const Path& plain, Exists exists)
    {
        const std::array<Path,6> candidates{
            base / pack / family / indexed, base / pack / family / plain,
            base / family / pack / indexed, base / family / pack / plain,
            base / family / indexed, base / family / plain};
        for (const auto& candidate : candidates)
            if (exists(candidate)) return candidate;
        return {};
    }
}
