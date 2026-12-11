#include "../../vrhost/src/runtime/recenter_generation.hpp"
#include "../../src/vr/game/quest_cockpit_v2_sky_transition.hpp"
#include <cassert>
#include <cstdint>
#include <limits>
#include <iostream>

int main()
{
    using OutRunVrRecenterGeneration::ApplyAndInvalidate;
    using OutRunVrRecenterGeneration::FocusPoseReady;
    std::uint64_t generation = 1;
    std::uint64_t anchorGeneration = 0;
    bool anchorValid = false;
    unsigned invalidations = 0;
    auto read = [&] { return generation; };
    auto invalidate = [&] { anchorValid = false; ++invalidations; };
    auto capture = [&] { anchorGeneration = generation; anchorValid = true; };
    auto unchanged = [] { return true; };
    auto fail = [] { return false; };
    auto commit = [&] { ++generation; return true; };

    // Initial menu, then synthetic focus request: the first attempt fails,
    // old LOCAL remains live and a quad may be constructed in that space.
    capture();
    invalidate();
    assert(!ApplyAndInvalidate(true, read, fail, invalidate));
    capture();
    assert(anchorValid && anchorGeneration == 1 && invalidations == 1);
    // Regression: the old host ignored this later successful apply. Prove
    // that the exact production wrapper invalidates the cached old anchor.
    assert(ApplyAndInvalidate(false, read, commit, invalidate));
    assert(!anchorValid && invalidations == 2 && generation == 2);
    capture();
    assert(anchorGeneration == 2);
    assert(ApplyAndInvalidate(false, read, unchanged, invalidate));
    assert(anchorValid && invalidations == 2);
    // When the synthetic event and success are in one frame, do not
    // double-invalidate or bump the shared game reference epoch twice.
    invalidate();
    assert(ApplyAndInvalidate(true, read, commit, invalidate));
    assert(!anchorValid && invalidations == 3 && generation == 3);
    capture();
    assert(anchorGeneration == 3);
    assert(!ApplyAndInvalidate(false, read, fail, invalidate));
    assert(anchorValid && invalidations == 3);  // no committed move

    assert(!FocusPoseReady(true, false, true, true));
    assert(!FocusPoseReady(true, true, false, true));
    assert(!FocusPoseReady(true, true, true, false));
    assert(FocusPoseReady(true, true, true, true));
    assert(FocusPoseReady(false, false, false, false)); // explicit game request

    using namespace OutRunVR::QuestSkyTransition;
    constexpr std::uint32_t none = 0xffffffffu;
    const Record incoming{1, 0, 0.8f, 0.0f, 12, none, none};
    const Record outgoing{1, 0, 0.4f, 0.0f, 13, none, none};
    const Record inactive{0, 0, 0.0f, 0.0f, none, none, none};
    const Record threshold{1, 0, 0.1f, 0.0f, 12, none, none};
    const Record missing{1, 0, 0.8f, 0.0f, none, none, none};
    const Record invalid{1, 0, std::numeric_limits<float>::quiet_NaN(),
        0.0f, 12, none, none};
    const Record secondGroup{0, 1, 0.0f, 0.8f, none, none, 15};
    const Record bothGroups{1,1,0.8f,0.3f,11,none,12};
    const Record olderBoth{1,1,0.4f,0.7f,13,none,14};
    const Record faintIncoming{1,0,0.2f,0.0f,11,none,none};
    for (std::uint32_t state=0; state<=0x24u; ++state)
    {
        const bool transition = state == 0x0du || state == 0x0eu ||
            state == 0x0fu || state == 0x10u || state == 0x13u ||
            state == 0x14u || state == 0x15u;
        assert(EligiblePhase(state) == transition);
        const auto p = Plan(true, state, incoming, outgoing);
        assert(p.Active() == transition);
        assert(p.incomingMask == 0 && p.outgoingMask == (transition ? 1 : 0));
        assert(!Plan(false, state, incoming, outgoing).Active());
        assert(!Plan(true, state, inactive, outgoing).Active());
        assert(!Plan(true, state, incoming, inactive).Active());
        assert(!Plan(true, state, threshold, outgoing).Active());
        assert(!Plan(true, state, missing, outgoing).Active());
        assert(!Plan(true, state, invalid, outgoing).Active());
        assert(!Plan(true, state, incoming, invalid).Active());
        assert(!Plan(true, state, secondGroup, outgoing).Active()); // different groups
        const auto low = Plan(true, state, faintIncoming, outgoing);
        assert(low.incomingMask == (transition ? 1 : 0) && low.outgoingMask == 0);
        const auto tie = Plan(true, state, outgoing, outgoing);
        assert(tie.incomingMask == 0 && tie.outgoingMask == (transition ? 1 : 0));
        const auto split = Plan(true, state, bothGroups, olderBoth);
        assert(split.incomingMask == (transition ? 2 : 0));
        assert(split.outgoingMask == (transition ? 1 : 0));
        const auto unmatched = Plan(true, state, incoming, olderBoth);
        assert(unmatched.outgoingMask == (transition ? 1 : 0));
        assert(unmatched.incomingMask == 0); // preserve older B
    }
    std::cout << "v0.03 hotfix: delayed/immediate recenter, tracked focus and 37-state exact sky overlap checks PASS\n";
}
