#pragma once
#include <cstdint>

// XR types come from the host TU. This single-threaded receipt never owns a
// swapchain image: xrEndFrame resolves the latest release of the same handle.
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

    struct Tick
    {
        XrSession session{};
        XrSpace local{};
        XrSwapchain chain{};
        const void* device{};
        const void* context{};
        std::uint64_t basis{}, output{}, release{};
        std::uint32_t pid{}, run{};
        std::uint64_t nowMs{};
        XrTime displayTime{};
        bool eligible{};

        bool Matches(const Tick& other) const noexcept
        {
            return eligible && session == other.session && local == other.local &&
                chain == other.chain && device == other.device && context == other.context &&
                basis == other.basis && output == other.output && release == other.release &&
                pid == other.pid && run == other.run;
        }
    };

    struct Receipt
    {
        XrResult result{};
        std::uint64_t before{}, after{};
        bool layer{}, local{}, samePath{};
        std::uint32_t frameId{}, source{};

        bool Accepted() const noexcept
        {
            return result == XR_SUCCESS && after == before + 1 &&
                layer && local && samePath && !frameId && !source;
        }
    };

    class Bridge
    {
        Tick origin{};
        XrCompositionLayerQuad last{};
        std::uint64_t lastMs{}, lastSerial{};
        XrTime lastDisplayTime{};

    public:
        bool Armed() const noexcept { return origin.eligible; }
        void Reset() noexcept { origin.eligible = false; }

        bool TryHold(const Tick& tick, std::uint64_t previous,
            XrCompositionLayerQuad& quad) const noexcept
        {
            // Bound by BOTH clocks from the original accepted menu image,
            // never by a rolling deadline refreshed by the hold itself.
            constexpr std::uint64_t maxMs = 500;
            if (!Armed() || !tick.Matches(origin) || previous != lastSerial ||
                tick.nowMs < lastMs || tick.nowMs - origin.nowMs >= maxMs ||
                tick.displayTime <= lastDisplayTime ||
                tick.displayTime - origin.displayTime >= static_cast<XrTime>(maxMs * 1000000))
                return false;
            quad = last;
            return true;
        }

        void Observe(const Tick& tick, const XrCompositionLayerQuad& quad,
            const Receipt& receipt, bool menu, bool held) noexcept
        {
            if (menu == held || !receipt.Accepted() || !tick.eligible ||
                !tick.session || !tick.local || !tick.chain || !tick.device || !tick.context ||
                !tick.release || !tick.output || !tick.pid || !tick.run || tick.displayTime <= 0 ||
                quad.type != XR_TYPE_COMPOSITION_LAYER_QUAD || quad.next ||
                quad.space != tick.local || quad.eyeVisibility != XR_EYE_VISIBILITY_BOTH ||
                quad.subImage.swapchain != tick.chain || quad.subImage.imageArrayIndex != 0)
            {
                Reset();
                return;
            }
            if (menu)
            {
                origin = tick;
                last = quad; // no pointers into a previous frame's stack
            }
            else
            {
                XrCompositionLayerQuad prior{};
                if (!TryHold(tick, receipt.before, prior))
                {
                    Reset();
                    return;
                }
            }
            lastSerial = receipt.after;
            lastMs = tick.nowMs;
            lastDisplayTime = tick.displayTime;
        }
    };
}
