#include "../src/runtime/direct_ring_skip_ack.hpp"
#include <cstdint>
#include <cstdio>
using namespace OutRunVrDirectRingSkipAck;
constexpr auto wrapBefore = [](std::uint32_t a, std::uint32_t b) noexcept {
    return a != b && static_cast<std::int32_t>(a - b) < 0;
};
#define REQUIRE(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "DirectGPU ACK ownership: %s failed (line %d)\n", \
        #condition, __LINE__); return 1; } } while (false)
int main()
{
    const FrameIdentity chosen{2, 8, 40, 900};
    REQUIRE(CanAcknowledge({0xffffffffu, 8, 40, 900}, chosen,
        0xfffffffeu, wrapBefore));
    REQUIRE(!CanAcknowledge({3, 8, 40, 900}, chosen, 0, wrapBefore));
    REQUIRE(!CanAcknowledge({0xffffffffu, 8, 39, 900}, chosen,
        0xfffffffeu, wrapBefore));
    REQUIRE(!CanAcknowledge({0xffffffffu, 8, 40, 901}, chosen,
        0xfffffffeu, wrapBefore));
    REQUIRE(!CanAcknowledge({0xffffffffu, 8, 40, 900}, chosen,
        0xffffffffu, wrapBefore));

    const FrameIdentity copied{41, 8, 40, 900};
    const FrameIdentity newer{42, 8, 40, 900};
    const FrameIdentity reset{43, 9, 40, 900};
    const FrameIdentity restarted{1, 1, 41, 901};
    REQUIRE(CanAcknowledge(copied, newer, 40, wrapBefore));
    REQUIRE(!CanObserveEpoch(reset, copied, wrapBefore));
    REQUIRE(CanObserveEpoch(copied, reset, wrapBefore));
    REQUIRE(CanObserveEpoch(reset, restarted, wrapBefore));
    REQUIRE(CanObserveEpoch({40, 0xffffffffu, 40, 900},
        {41, 1, 40, 900}, wrapBefore));
    REQUIRE(!CanObserveEpoch(reset, {44, 0, 40, 900}, wrapBefore));
    SlotReadOwnership source;
    REQUIRE(source.CanStart(copied, wrapBefore));
    source.Start(copied);
    // The image was queued for copy, but projection failed and did not
    // advance "last displayed". The skip policy must consult ownership.
    REQUIRE(!source.CanStart(copied, wrapBefore));
    REQUIRE(!source.CanStart(newer, wrapBefore));
    REQUIRE(!source.CanStart(reset, wrapBefore));
    REQUIRE(!source.CanPublish());
    source.ObserveCompletion();
    REQUIRE(source.CanPublish());
    // IPC publish failure cannot lose the completion or free the slot.
    REQUIRE(!source.CanStart(newer, wrapBefore));
    source.MarkAcknowledged(copied);
    REQUIRE(!source.CanStart(copied, wrapBefore));
    REQUIRE(!source.CanStart({40, 8, 40, 900}, wrapBefore));
    REQUIRE(source.CanStart(newer, wrapBefore));
    source.Start(newer);
    source.Abandon();
    REQUIRE(!source.CanPublish());
    REQUIRE(!source.CanStart(newer, wrapBefore));
    REQUIRE(!source.CanStart({44, 8, 40, 900}, wrapBefore));
    REQUIRE(source.CanStart(reset, wrapBefore));
    REQUIRE(source.CanStart(restarted, wrapBefore));
    source.MarkAcknowledged(reset);
    REQUIRE(!source.CanStart({44, 8, 40, 900}, wrapBefore));
    REQUIRE(source.CanStart({44, 9, 40, 900}, wrapBefore));

    // All four slots are occupied by independent copies with no display.
    // Skip can release none of them; one completed EVENT frees only its slot.
    SlotReadOwnership ring[4];
    for (std::uint32_t i = 0; i < 4; ++i)
        ring[i].Start({50 + i, 9, 40, 900});
    ring[2].ObserveCompletion();
    REQUIRE(ring[2].CanPublish());
    for (std::uint32_t i = 0; i < 4; ++i)
        REQUIRE(!ring[i].CanStart({54 + i, 9, 40, 900}, wrapBefore));
    ring[2].MarkAcknowledged({52, 9, 40, 900});
    for (std::uint32_t i = 0; i < 4; ++i)
        REQUIRE(ring[i].CanStart({54 + i, 9, 40, 900}, wrapBefore) == (i == 2));
    // A fully saturated old run cannot ACK into a replacement run's live
    // mapping. Observe the replacement epoch despite slot admission failure,
    // then retire the old completed EVENTs without publishing ACKs into it.
    FrameIdentity active{60, 9, 40, 900};
    SlotReadOwnership oldRun[4];
    for (std::uint32_t i = 0; i < 4; ++i)
    {
        oldRun[i].Start({60 + i, 9, 40, 900});
        oldRun[i].ObserveCompletion();
        REQUIRE(oldRun[i].CanPublish());
    }
    REQUIRE(CanObserveEpoch(active, restarted, wrapBefore));
    active = restarted;
    REQUIRE(!oldRun[0].CanStart(restarted, wrapBefore));
    unsigned oldRunAcks = 0;
    for (auto& old : oldRun)
    {
        if (SlotReadOwnership::SameRun(old.frame, active) &&
            old.frame.generation == active.generation)
            ++oldRunAcks;
        else
            old.Abandon();
    }
    REQUIRE(oldRunAcks == 0);
    for (std::uint32_t i = 0; i < 4; ++i)
        REQUIRE(oldRun[i].CanStart({1 + i, 1, 41, 901}, wrapBefore));
    std::puts("DirectGPU slot ownership cases passed");
}
