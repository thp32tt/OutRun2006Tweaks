#pragma once

#include <cstdint>

namespace OutRunVrPrimaryProjection
{
    // Sole host graphics thread. An OpenXR subImage contains a swapchain,
    // not an image index: another release changes what old views will sample.
    template<typename Handle>
    struct ReleaseProof
    {
        std::uint64_t serial = 0;
        Handle released{};

        void BeginWrite() noexcept
        {
            released = {};
            if (++serial == 0) ++serial; // zero is never a receipt
        }

        void CompletePair(Handle handle) noexcept { released = handle; }

        bool Matches(std::uint64_t receipt, Handle left, Handle right) const noexcept
        {
            return receipt && receipt == serial && released != Handle{} &&
                left == released && right == released;
        }
    };

    template<typename Handle>
    inline ReleaseProof<Handle> Pixels;
}
