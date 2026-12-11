#pragma once
#include <cstdint>

namespace OutRunVrHostRecovery
{
    enum class Drain { Complete, DeviceRemoved, Unproven };
    enum class Poll { Ready, Pending, Error };

    // Only used after the submission loop has stopped, never on a render tick.
    template<class Probe, class Removed, class Clock, class Pause>
    Drain WaitForCompletion(Probe probe, Removed removed, Clock now, Pause pause) noexcept
    {
        const auto start = now();
        for (;;)
        {
            const auto status = probe();
            if (status == Poll::Ready) return Drain::Complete;
            if (removed()) return Drain::DeviceRemoved;
            if (status != Poll::Pending || now() - start >= 250) return Drain::Unproven;
            pause();
        }
    }

    inline constexpr bool CaptureStartupAllowed(bool directEnabled, bool bound) noexcept
    {
        return directEnabled || bound;
    }

    struct CaptureRetry
    {
        std::uint64_t nextMs = 0;
        bool Ready(std::uint64_t now) const noexcept { return now >= nextMs; }
        bool Defer(std::uint64_t now) noexcept
        {
            const bool first = nextMs == 0;
            nextMs = now + 500;
            return first;
        }
        bool Recovered() noexcept
        {
            const bool wasDeferred = nextMs != 0;
            nextMs = 0;
            return wasDeferred;
        }
    };
}
