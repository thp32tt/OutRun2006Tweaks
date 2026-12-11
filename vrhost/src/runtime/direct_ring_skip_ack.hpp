#pragma once
#include <cstdint>

// Only a frame provably older than the selected DirectGPU frame may be
// acknowledged without GPU consumption. Matching the transport generation
// alone is insufficient after a game restart or a recycled producer slot.
namespace OutRunVrDirectRingSkipAck
{
    struct FrameIdentity
    {
        std::uint32_t frameId{};
        std::uint32_t generation{};
        std::uint32_t runGeneration{};
        std::uint32_t gamePid{};
    };

    // Generations are monotonic within a game run, including wraparound.
    // A candidate in another run still needs the live Frame.v2 PID/run check.
    template<class Before>
    constexpr bool CanObserveEpoch(const FrameIdentity& active,
        const FrameIdentity& candidate, Before before) noexcept
    {
        if (!candidate.frameId || !candidate.generation ||
            !candidate.runGeneration || !candidate.gamePid)
            return false;
        return !active.generation || active.runGeneration != candidate.runGeneration ||
            active.gamePid != candidate.gamePid ||
            active.generation == candidate.generation ||
            before(active.generation, candidate.generation);
    }

    // Retain the slot watermark across a D3D11 context/device change.
    // Neither loss of the EVENT nor a failed ACK write proves producer reuse.
    enum class ProducerReadState { Empty, Pending, Completed, Acknowledged, Quarantined };

    struct SlotReadOwnership
    {
        FrameIdentity frame{};
        ProducerReadState state = ProducerReadState::Empty;

        static constexpr bool SameRun(const FrameIdentity& a,
            const FrameIdentity& b) noexcept
        {
            return a.runGeneration == b.runGeneration && a.gamePid == b.gamePid;
        }

        constexpr bool Owns(const FrameIdentity& candidate) const noexcept
        {
            return state != ProducerReadState::Empty && SameRun(frame, candidate) &&
                frame.generation == candidate.generation &&
                frame.frameId == candidate.frameId;
        }

        template<class Before>
        constexpr bool CanStart(const FrameIdentity& candidate,
            Before before) const noexcept
        {
            if (!candidate.frameId || !candidate.generation ||
                !candidate.runGeneration || !candidate.gamePid ||
                state == ProducerReadState::Pending ||
                state == ProducerReadState::Completed)
                return false;
            if (state == ProducerReadState::Empty || !SameRun(frame, candidate))
                return true;
            if (frame.generation != candidate.generation)
                return before(frame.generation, candidate.generation);
            return state == ProducerReadState::Acknowledged &&
                before(frame.frameId, candidate.frameId);
        }

        constexpr void Start(const FrameIdentity& candidate) noexcept
        {
            frame = candidate;
            state = ProducerReadState::Pending;
        }

        constexpr void ObserveCompletion() noexcept
        {
            if (state == ProducerReadState::Pending)
                state = ProducerReadState::Completed;
        }

        constexpr bool CanPublish() const noexcept
        {
            return state == ProducerReadState::Completed;
        }

        constexpr void MarkAcknowledged(const FrameIdentity& candidate) noexcept
        {
            frame = candidate;
            state = ProducerReadState::Acknowledged;
        }

        constexpr void Abandon() noexcept
        {
            if (state == ProducerReadState::Pending ||
                state == ProducerReadState::Completed)
                state = ProducerReadState::Quarantined;
        }
    };

    template <class FrameBefore>
    constexpr bool CanAcknowledge(const FrameIdentity& candidate,
        const FrameIdentity& selected, std::uint32_t lastDisplayed,
        FrameBefore before) noexcept
    {
        return candidate.frameId != 0 && selected.frameId != 0 &&
            candidate.generation != 0 &&
            candidate.generation == selected.generation &&
            candidate.runGeneration != 0 &&
            candidate.runGeneration == selected.runGeneration &&
            candidate.gamePid != 0 && candidate.gamePid == selected.gamePid &&
            before(candidate.frameId, selected.frameId) &&
            (lastDisplayed == 0 || before(lastDisplayed, candidate.frameId));
    }

    // Compiled by the real R23 Windows host as well as the portable fixture.
    constexpr auto StrictBefore = [](std::uint32_t lhs,
        std::uint32_t rhs) noexcept { return lhs < rhs; };
    static_assert(CanAcknowledge({9, 3, 7, 100}, {12, 3, 7, 100}, 8, StrictBefore));
    static_assert(!CanAcknowledge({13, 3, 7, 100}, {12, 3, 7, 100}, 8, StrictBefore));
    static_assert(!CanAcknowledge({9, 3, 6, 100}, {12, 3, 7, 100}, 8, StrictBefore));
    static_assert(!CanAcknowledge({9, 3, 7, 101}, {12, 3, 7, 100}, 8, StrictBefore));
    static_assert(!CanAcknowledge({9, 2, 7, 100}, {12, 3, 7, 100}, 8, StrictBefore));
    static_assert(!CanAcknowledge({9, 3, 7, 100}, {12, 3, 7, 100}, 9, StrictBefore));
}
