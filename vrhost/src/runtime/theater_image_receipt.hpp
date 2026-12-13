#pragma once
#include <cstdint>

// All writers of the session's theater chain pass through the same
// checked Acquire/Release pair. A write in flight has no usable receipt.
namespace OutRunVrStartupQuad
{
    struct ImageReceipt
    {
        std::uint64_t writes = 0, serial = 0;

        void Acquired() noexcept
        {
            serial = 0; // no reuse between acquire and a checked release
            if (++writes == 0) ++writes;
        }

        void Released() noexcept { serial = writes; }
    };
}
