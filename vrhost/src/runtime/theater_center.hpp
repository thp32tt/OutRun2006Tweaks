#pragma once
#include <cmath>
#include <cstdint>

// Included after R26. This owns only the flat theater object, never the
// application LOCAL transform, cockpit, pose publication or recenter IPC.
namespace OutRunVrTheaterCenter
{
    // CurrentPresentationMode can arrive a word before ClientGameState.
    // Never spend the one-shot on the old race camera, START/loading,
    // GAMEEXIT / reset, or a synthetic Theater hold awaiting stereo.
    constexpr bool IsMenu(std::uint32_t state) noexcept
    {
        return state < 0x0du || (state >= 0x16u && state < 0x1cu) ||
            (state >= 0x1fu && state <= 0x24u);
    }

    // Given a validated LOCAL pose, keep the viewer's heading and eye
    // height. A tilted HMD must not pitch the screen or lift its center.
    inline bool LevelHeading(XrPosef& head) noexcept
    {
        const auto f = OutRunVrR26RecenterHardening::RotateVector(head.orientation, {0.f,0.f,-1.f});
        if (f.x*f.x + f.z*f.z < 1.e-8f) return false;
        const float halfYaw = .5f * std::atan2(-f.x, -f.z);
        head.orientation = {0.f, std::sin(halfYaw), 0.f, std::cos(halfYaw)};
        return true;
    }

    inline XrPosef Plane(XrPosef head, float meters) noexcept
    {
        const auto forward = OutRunVrR26RecenterHardening::RotateVector(
            head.orientation, {0.f, 0.f, -meters});
        head.position.x += forward.x;
        head.position.y += forward.y;
        head.position.z += forward.z;
        return head;
    }

    struct Latch
    {
        bool pending = true;
        bool returning = false;
        bool sampled = false;
        bool candidate = false;
        bool proposed = false;
        bool valid = false;
        bool accepted = false;
        bool keepHeading = false;
        XrPosef center{};
        XrSpace space = XR_NULL_HANDLE;
        std::uint64_t generation = 0;

        void Enter(bool fromGame) noexcept
        {
            // A look to the side at GAMEEXIT is not a recenter. Carry only
            // the heading of a primary menu the user actually saw. Never
            // carry the old position, texture, provisional sample or ticket.
            const bool keep = fromGame && accepted && valid && !pending;
            const auto previousSpace = space;
            const auto previousGeneration = generation;
            const auto previousHeading = center.orientation;
            *this = Latch{};
            returning = fromGame;
            if (keep)
            {
                keepHeading = true;
                space = previousSpace;
                generation = previousGeneration;
                center.orientation = previousHeading;
            }
            OutRunVrR26RecenterHardening::InvalidateFallbackAnchor();
        }

        // A fallback or an in-flight game render is not the first real
        // menu. Give it one provisional fixed anchor while we wait. Sample
        // again once, on the first actual game-owned front-end screen.
        bool Prepare(XrSpace local, std::uint64_t gen, bool refresh,
            bool ready, bool explicitRequest, bool liveMenu, XrPosef head) noexcept
        {
            sampled = candidate = false;
            if (explicitRequest || space != local || generation != gen || (refresh && valid))
                keepHeading = false;
            if (refresh || space != local || generation != gen)
            {
                // The previous menu receipt belongs to the old LOCAL basis.
                // On re-wear the first tracked tick may still have cached,
                // missing or in-flight pixels. Keep its provisional plane fixed
                // until a live menu can claim this one-shot. A committed manual
                // request below still owns the anchor, even on a cached tick.
                accepted = valid = proposed = false;
                pending = true;
            }
            if (!ready || !local ||
                !OutRunVrR26RecenterHardening::NormalizeRigidPose(head)) return false;
            const bool propose = pending && liveMenu && !explicitRequest;
            if (!valid || (propose && !proposed))
            {
                // On a same-LOCAL return the accepted heading, not the
                // current gaze, owns yaw. Looking straight up/down cannot
                // supply a *new* heading, but still supplies a tracked seat.
                if (keepHeading) head.orientation = center.orientation;
                else if (!LevelHeading(head)) return valid;
                space = local;
                generation = gen;
                center = head;
                proposed = propose;
                sampled = valid = true;
            }
            if (explicitRequest) pending = false; // never override a completed F10
            candidate = propose;
            return true;
        }

        // Only a confirmed zero-layer proposal is eligible here. Keep the
        // same-LOCAL heading and any provisional plane while waiting for
        // fresh pixels; a real recenter/generation change still wins in Prepare.
        void RetryUnseenSample() noexcept
        {
            if (pending && proposed) proposed = false;
        }

        template<class Compositor>
        void Bind(Compositor& c) const noexcept
        {
            // These two independent caches previously performed independent
            // xrLocateSpace calls. R26 can retire its cache on a visible F10
            // receipt. Repopulate it from the FIXED sample, not the new HMD.
            using namespace OutRunVrR26RecenterHardening;
            c.theaterAnchor_ = Plane(center, 1.f);
            c.theaterAnchorValid_ = true;
            FallbackAnchor = Plane(center, 1.5f);
            FallbackAnchorValid = true;
        }

        void Finish(bool acceptedPrimary) noexcept
        {
            if (candidate && acceptedPrimary) pending = false;
            if (acceptedPrimary && valid && !pending) accepted = true;
            candidate = false;
        }
    };
}
