#pragma once

#include <cstddef>
#include <cstdint>

namespace OutRunStartup
{
    inline constexpr bool ContainsImageRange(
        std::uintptr_t imageBase, std::uintptr_t regionStart,
        std::size_t regionSize, std::uintptr_t address,
        std::size_t bytes) noexcept
    {
        if (!imageBase || regionStart < imageBase || address < regionStart || !bytes)
            return false;
        const std::uintptr_t offset = address - regionStart;
        return offset < regionSize && bytes <= regionSize - offset;
    }
}
