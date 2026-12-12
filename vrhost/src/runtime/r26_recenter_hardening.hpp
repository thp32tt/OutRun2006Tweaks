#pragma once

// R26/R28 Quest/VDXR theater recenter bridge.
//
// Runtime reference-space changes and focus-return events normalize into the
// existing LOCAL theater-anchor invalidation path. R28 keeps an F10 request
// pending until a visible frame has actually been submitted. When the normal
// host has no layer yet (the startup/menu failure mode), R28 reuses R19's live
// captured texture but submits it on a persistent LOCAL anchor instead of the
// old head-locked VIEW-space fallback, so F10 has a visible effect before the
// first 3D gameplay/car-select projection ever appears.

#include <openxr/openxr.h>
#include "vr/ipc/recenter_request.hpp"
#include "recenter_generation.hpp"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <mutex>

#ifdef xrPollEvent
#undef xrPollEvent
#endif
#ifdef xrEndFrame
#undef xrEndFrame
#endif
#ifdef xrDestroySession
#undef xrDestroySession
#endif

namespace OutRunVrR26RecenterHardening
{
    // Serializes the rare F10 accept/apply/complete/abandon transactions.
    // The XR frame loop owns spatial state. Idle frames take no ownership lock.
    inline std::mutex GameOwnershipMutex;
    inline bool HostExiting = false;
    inline bool PendingFocusRecenter = false;
    inline XrSession PendingFocusSession = XR_NULL_HANDLE;
    inline constexpr std::uint32_t ApplicationRecenterSourceGame = 1u << 0;
    inline constexpr std::uint32_t ApplicationRecenterSourceFocus = 1u << 1;
    inline std::atomic<LONG> PendingGameRequestId{ 0 };
    inline std::atomic<DWORD> PendingGameRequesterPid{ 0 };
    inline std::atomic<bool> PendingApplicationRecenter{ false };
    inline std::atomic<std::uint32_t> PendingApplicationRecenterSources{ 0 };
    inline std::atomic<std::uint64_t> ApplicationSpaceGeneration{ 0 };
    inline std::atomic<std::uint64_t> PendingGameTargetGeneration{ 0 };
    // LOCAL offsets are relative to the runtime's *natural* origin, not
    // relative to the previous application-created LOCAL handle.
    inline XrPosef NaturalFromApplication{{0,0,0,1},{}};
    struct TimedOrigin
    {
        XrTime when{};
        bool runtimeLocal = false;
        bool valid = false;
        XrPosef previousFromNext{};
    };
    inline bool FallbackAnchorValid = false;
    inline XrPosef FallbackAnchor{};
    inline std::uint64_t ReferenceChangesNormalized = 0;
    inline std::uint64_t FocusRecentersQueued = 0;
    inline std::uint64_t GameRequestsReceived = 0;
    inline std::uint64_t GameRequestsApplied = 0;
    inline std::uint64_t StaleGameRequestsDropped = 0;
    inline std::uint64_t StaleAcceptedGameRequestsDropped = 0;
    inline std::uint64_t SessionGameRequestsRequeued = 0;
    inline std::uint64_t AnchoredStartupFallbacks = 0;
    inline bool FirstReferenceChangeLogged = false;
    inline bool FirstFocusRecenterLogged = false;
    inline bool FirstStaleGameRequestLogged = false;
    inline bool FirstStaleAcceptedGameRequestLogged = false;
    inline bool FirstSessionGameRequestRequeuedLogged = false;
    inline bool FirstAnchoredFallbackLogged = false;

    inline XrVector3f RotateVector(const XrQuaternionf& q,
        const XrVector3f& v) noexcept
    {
        const XrVector3f u{ q.x, q.y, q.z };
        const XrVector3f t{
            2.0f * (u.y * v.z - u.z * v.y),
            2.0f * (u.z * v.x - u.x * v.z),
            2.0f * (u.x * v.y - u.y * v.x)
        };
        return {
            v.x + q.w * t.x + (u.y * t.z - u.z * t.y),
            v.y + q.w * t.y + (u.z * t.x - u.x * t.z),
            v.z + q.w * t.z + (u.x * t.y - u.y * t.x)
        };
    }

    inline void InvalidateFallbackAnchor() noexcept
    {
        FallbackAnchorValid = false;
        FallbackAnchor = {};
    }

    inline void RequeuePendingGameRequestLocked() noexcept
    {
        // If this session dies after the host accepted an F10 request but before
        // a visible post-recenter submission, return that request to the shared
        // channel. Otherwise receivedId would keep suppressing it forever even
        // though appliedId never advanced. The next session will revalidate the
        // requester PID before accepting it again.
        const LONG pending =
            PendingGameRequestId.exchange(0, std::memory_order_acq_rel);
        if (pending != 0)
        {
            auto& channel = OutRunVR::RecenterIpc::SharedChannel();
            if (channel.RequeueReceived(pending))
            {
                ++SessionGameRequestsRequeued;
                if (!FirstSessionGameRequestRequeuedLogged)
                {
                    FirstSessionGameRequestRequeuedLogged = true;
                    std::cerr
                        << "[R46 recenter] session teardown requeued accepted F10 requestId="
                        << pending
                        << " because no visible applied completion was published\n";
                }
            }
        }

        PendingGameRequesterPid.store(0, std::memory_order_release);
        PendingGameTargetGeneration.store(0, std::memory_order_release);
    }

    inline void AbandonPendingGameRequestOnHostExit() noexcept
    {
        std::lock_guard<std::mutex> lock(GameOwnershipMutex);
        HostExiting = true;
        RequeuePendingGameRequestLocked();
    }

    inline void ResetSessionState() noexcept
    {
        std::lock_guard<std::mutex> lock(GameOwnershipMutex);
        RequeuePendingGameRequestLocked();
        PendingFocusRecenter = false;
        PendingFocusSession = XR_NULL_HANDLE;
        PendingApplicationRecenter.store(false, std::memory_order_release);
        PendingApplicationRecenterSources.store(0, std::memory_order_release);
        ApplicationSpaceGeneration.store(0, std::memory_order_release);
        NaturalFromApplication = XrPosef{{0,0,0,1},{}};
        InvalidateFallbackAnchor();
    }

    inline void QueueApplicationRecenter(std::uint32_t source) noexcept
    {
        PendingApplicationRecenterSources.fetch_or(
            source, std::memory_order_acq_rel);
        PendingApplicationRecenter.store(true, std::memory_order_release);
        InvalidateFallbackAnchor();
    }

    // Focus is an instruction to refresh theater anchors. It is NOT a
    // driver's request to aim straight ahead in the current head direction.
    // Keep manual receipt/ownership intact even if both events arrive together.
    inline void ConsumeGameplayFocus() noexcept
    {
        if (!(PendingApplicationRecenterSources.load(std::memory_order_acquire) &
              ApplicationRecenterSourceFocus)) return;
        std::lock_guard<std::mutex> lock(GameOwnershipMutex);
        const auto remaining = PendingApplicationRecenterSources.fetch_and(
            ~ApplicationRecenterSourceFocus, std::memory_order_acq_rel) &
            ~ApplicationRecenterSourceFocus;
        PendingApplicationRecenter.store(remaining != 0, std::memory_order_release);
    }

    inline bool NormalizeRigidPose(XrPosef& p) noexcept
    {
        auto& q = p.orientation;
        const float n = q.x*q.x + q.y*q.y + q.z*q.z + q.w*q.w;
        if (!std::isfinite(n) || std::fabs(n - 1.f) > 0.01f ||
            !std::isfinite(p.position.x) || !std::isfinite(p.position.y) ||
            !std::isfinite(p.position.z)) return false;
        const float k = 1.f / std::sqrt(n);
        q = {q.x*k, q.y*k, q.z*k, q.w*k};
        return true;
    }

    inline bool RebaseOffset(XrPosef& nextFromApp, XrPosef oldFromNext) noexcept
    {
        // OpenXR poseInPreviousSpace specifies oldNatural <- newNatural
        // without app offsets. Invert, then compose with oldNatural <- app.
        if (!NormalizeRigidPose(oldFromNext)) return false;
        const auto& q = oldFromNext.orientation;
        const XrQuaternionf a{-q.x,-q.y,-q.z,q.w};
        const auto b = nextFromApp.orientation;
        const auto p = nextFromApp.position;
        const auto t = oldFromNext.position;
        nextFromApp.position = RotateVector(a,{p.x-t.x,p.y-t.y,p.z-t.z});
        nextFromApp.orientation = {
            a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,
            a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,
            a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w,
            a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};
        return NormalizeRigidPose(nextFromApp);
    }

    // Commit exactly one replacement for a complete chain of supported
    // transforms. Neither base LOCAL nor F10's request generation is retired.
    inline bool RebindGameplayLocal(XrSession session, XrSpace& localSpace,
        const XrPosef& nextFromApp) noexcept
    {
        const XrSpace base = OutRunVrFinalTest::BaseLocalSpace;
        if (base == XR_NULL_HANDLE || session == XR_NULL_HANDLE ||
            localSpace == XR_NULL_HANDLE) return false;
        XrReferenceSpaceCreateInfo info{ XR_TYPE_REFERENCE_SPACE_CREATE_INFO };
        info.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
        info.poseInReferenceSpace = nextFromApp;
        XrSpace next = XR_NULL_HANDLE;
        if (XR_FAILED(::xrCreateReferenceSpace(session, &info, &next)) ||
            next == XR_NULL_HANDLE) return false;
        const XrSpace previous = localSpace;
        OutRunVrFinalTest::LocalSpace = localSpace = next;
        NaturalFromApplication = nextFromApp;
        if (previous != base && previous != next) ::xrDestroySpace(previous);
        return true;
    }

    inline bool RequesterMatchesCurrentGameProcess(
        DWORD requesterPid, DWORD& currentGamePid) noexcept
    {
        currentGamePid = OutRunVrSbsCaptureOverride::FindGamePid();
        return requesterPid != 0 && currentGamePid != 0 &&
            requesterPid == currentGamePid;
    }

    inline bool ClearPendingGameRequest(LONG requestId) noexcept
    {
        LONG expected = requestId;
        if (requestId == 0 ||
            !PendingGameRequestId.compare_exchange_strong(
                expected, 0, std::memory_order_acq_rel,
                std::memory_order_acquire))
            return false;
        PendingGameRequesterPid.store(0, std::memory_order_release);
        PendingGameTargetGeneration.store(0, std::memory_order_release);
        return true;
    }

    inline void DropAcceptedGameRequest(
        LONG requestId, DWORD requesterPid, DWORD currentGamePid) noexcept
    {
        if (!ClearPendingGameRequest(requestId))
            return;
        const std::uint32_t previousSources =
            PendingApplicationRecenterSources.fetch_and(
                ~ApplicationRecenterSourceGame, std::memory_order_acq_rel);
        const std::uint32_t remainingSources =
            previousSources & ~ApplicationRecenterSourceGame;
        if (remainingSources == 0)
            PendingApplicationRecenter.store(false, std::memory_order_release);

        ++StaleAcceptedGameRequestsDropped;
        if (!FirstStaleAcceptedGameRequestLogged)
        {
            FirstStaleAcceptedGameRequestLogged = true;
            std::cerr
                << "[R28 recenter] accepted F10 request lost process ownership requestId="
                << requestId << " requesterPid=" << requesterPid
                << " currentGamePid=" << currentGamePid
                << "; pending game recenter ownership dropped\n";
        }
    }

    inline bool PendingGameRequestOwnedByCurrentProcess(
        LONG requestId) noexcept
    {
        if (requestId == 0 ||
            PendingGameRequestId.load(std::memory_order_acquire) != requestId)
            return false;

        const DWORD requesterPid =
            PendingGameRequesterPid.load(std::memory_order_acquire);
        DWORD currentGamePid = 0;
        if (RequesterMatchesCurrentGameProcess(
                requesterPid, currentGamePid))
            return true;

        // Process enumeration can momentarily miss a still-starting game.
        // Defer while no live game is visible, but fail closed once a
        // replacement PID is known (or requester metadata is malformed).
        if (!requesterPid || currentGamePid != 0)
            DropAcceptedGameRequest(
                requestId, requesterPid, currentGamePid);
        return false;
    }

    inline bool ApplicationRecenterAppliedForPendingGameRequest() noexcept
    {
        const std::uint64_t target =
            PendingGameTargetGeneration.load(std::memory_order_acquire);
        return target != 0 &&
            ApplicationSpaceGeneration.load(std::memory_order_acquire) == target;
    }

    // Apply a real application-space recenter. The new LOCAL space is created
    // relative to the immutable runtime LOCAL origin at the current HMD pose,
    // making the current headset pose the application's new origin. Keeping the
    // original base LOCAL alive also makes repeated recenter requests stable.
    inline bool ApplyPendingApplicationRecenter(XrSession session,
        XrSpace viewSpace, XrSpace& localSpace, XrTime displayTime,
        bool automaticFocusVisible = true) noexcept
    {
        if (!PendingApplicationRecenter.load(std::memory_order_acquire))
            return true;

        std::lock_guard<std::mutex> lock(GameOwnershipMutex);
        if (HostExiting) return false;
        const std::uint32_t pendingSources =
            PendingApplicationRecenterSources.load(std::memory_order_acquire);
        const bool focusPending = (pendingSources & ApplicationRecenterSourceFocus) != 0;
        const LONG requestId = PendingGameRequestId.load(std::memory_order_acquire);
        // A focus move can supersede a manual LOCAL before its visible
        // submission. Revalidate that request too, even if previously applied.
        const bool gameOwned = requestId && PendingGameRequestOwnedByCurrentProcess(requestId);
        const bool applyManual = gameOwned && (pendingSources & ApplicationRecenterSourceGame) != 0;
        // An already applied F10 can follow a real focus generation, but must
        // not cause another LOCAL mutation while only ineligible focus waits.
        if (!applyManual && !(focusPending && automaticFocusVisible))
            return !PendingApplicationRecenter.load(std::memory_order_acquire);
        const XrSpace base = OutRunVrFinalTest::BaseLocalSpace != XR_NULL_HANDLE
            ? OutRunVrFinalTest::BaseLocalSpace : localSpace;
        if (session == XR_NULL_HANDLE || viewSpace == XR_NULL_HANDLE ||
            base == XR_NULL_HANDLE || displayTime == 0)
            return false;

        XrSpaceLocation location{ XR_TYPE_SPACE_LOCATION };
        if (XR_FAILED(::xrLocateSpace(viewSpace, base, displayTime, &location)))
            return false;
        constexpr XrSpaceLocationFlags need =
            XR_SPACE_LOCATION_ORIENTATION_VALID_BIT |
            XR_SPACE_LOCATION_POSITION_VALID_BIT;
        if ((location.locationFlags & need) != need)
            return false;
        const bool applyFocus = focusPending &&
            OutRunVrRecenterGeneration::FocusPoseReady(
                true, automaticFocusVisible,
                (location.locationFlags & XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT) != 0,
                (location.locationFlags & XR_SPACE_LOCATION_POSITION_TRACKED_BIT) != 0);
        if (!applyManual && !applyFocus)
            return false;

        XrReferenceSpaceCreateInfo create{ XR_TYPE_REFERENCE_SPACE_CREATE_INFO };
        create.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
        create.poseInReferenceSpace = location.pose;
        // Keep the host's recenter axis consistent with the game. The menu
        // itself still captures the full head pose after locate. Do not
        // silently bake headset pitch/roll into the race horizon.
        if (!NormalizeRigidPose(create.poseInReferenceSpace)) return false;
        const auto forward = RotateVector(create.poseInReferenceSpace.orientation,
            {0.f,0.f,-1.f});
        if (forward.x*forward.x + forward.z*forward.z < 1.e-8f) return false;
        const float halfYaw = .5f * std::atan2(-forward.x,-forward.z);
        create.poseInReferenceSpace.orientation = {0.f,std::sin(halfYaw),0.f,std::cos(halfYaw)};
        XrSpace recentered = XR_NULL_HANDLE;
        if (XR_FAILED(::xrCreateReferenceSpace(session, &create, &recentered)) ||
            recentered == XR_NULL_HANDLE)
            return false;

        const XrSpace previous = localSpace;
        localSpace = recentered;
        OutRunVrFinalTest::LocalSpace = recentered;
        NaturalFromApplication = create.poseInReferenceSpace;
        std::uint64_t generation =
            ApplicationSpaceGeneration.fetch_add(1, std::memory_order_acq_rel) + 1;
        if (generation == 0)
            generation =
                ApplicationSpaceGeneration.fetch_add(1, std::memory_order_acq_rel) + 1;
        // Only a verified manual application mints its completion receipt.
        // A focus-only LOCAL never spends or satisfies an unverifiable F10.
        PendingGameTargetGeneration.store(gameOwned ? generation : 0, std::memory_order_release);
        std::uint32_t remaining = focusPending && !applyFocus ? ApplicationRecenterSourceFocus : 0;
        if (!gameOwned && PendingGameRequestId.load(std::memory_order_acquire) != 0)
            remaining |= ApplicationRecenterSourceGame;
        PendingApplicationRecenterSources.store(remaining, std::memory_order_release);
        PendingApplicationRecenter.store(remaining != 0, std::memory_order_release);
        InvalidateFallbackAnchor();

        // Never destroy the immutable runtime LOCAL. Old application-created
        // recenter spaces can be retired immediately after all future locates
        // are redirected to the new handle.
        if (previous != XR_NULL_HANDLE && previous != base)
            ::xrDestroySpace(previous);

        std::cerr
            << "[R46 recenter] application LOCAL origin recreated generation="
            << generation << " current headset pose is now application center\n";
        return true;
    }

    inline bool EnsureFallbackAnchor(XrSession session,
        XrTime displayTime) noexcept
    {
        if (FallbackAnchorValid)
            return true;
        if (session == XR_NULL_HANDLE || displayTime == 0 ||
            OutRunVrFinalTest::LocalSpace == XR_NULL_HANDLE ||
            !OutRunVrSbsCaptureOverride::EnsureViewSpace(session) ||
            OutRunVrSbsCaptureOverride::ViewSpace == XR_NULL_HANDLE)
            return false;

        XrSpaceLocation location{ XR_TYPE_SPACE_LOCATION };
        if (XR_FAILED(::xrLocateSpace(
                OutRunVrSbsCaptureOverride::ViewSpace,
                OutRunVrFinalTest::LocalSpace, displayTime, &location)))
            return false;
        constexpr XrSpaceLocationFlags need =
            XR_SPACE_LOCATION_ORIENTATION_VALID_BIT |
            XR_SPACE_LOCATION_POSITION_VALID_BIT;
        if ((location.locationFlags & need) != need)
            return false;

        FallbackAnchor = location.pose;
        const XrVector3f forward = RotateVector(
            location.pose.orientation, { 0.0f, 0.0f, -1.5f });
        FallbackAnchor.position.x += forward.x;
        FallbackAnchor.position.y += forward.y;
        FallbackAnchor.position.z += forward.z;
        FallbackAnchorValid = true;
        return true;
    }

    inline bool TrySubmitAnchoredStartupFallback(XrSession session,
        const XrFrameEndInfo* endInfo, XrResult& result) noexcept
    {
        if (!endInfo || endInfo->layerCount != 0 ||
            !EnsureFallbackAnchor(session, endInfo->displayTime))
            return false;

        XrCompositionLayerQuad quad{};
        if (!OutRunVrSbsCaptureOverride::RenderTheaterOverride(session, quad))
            return false;

        // R19 renders the correct live texture but normally returns a VIEW-space
        // head-locked quad. Keep its swapchain/size and replace only its spatial
        // interpretation with the current LOCAL anchor.
        quad.space = OutRunVrFinalTest::LocalSpace;
        quad.pose = FallbackAnchor;
        const XrCompositionLayerBaseHeader* layer =
            reinterpret_cast<const XrCompositionLayerBaseHeader*>(&quad);
        XrFrameEndInfo patched = *endInfo;
        patched.layerCount = 1;
        patched.layers = &layer;
        result = OutRunVrFinalTest::EndFrame(session, &patched);
        OutRunVrR23RuntimeHardening::RecordFinalSubmissionResult(
            result, 0, OutRunVrR23VerifiedBundle::SourceKind::None, true);
        if (XR_SUCCEEDED(result))
        {
            ++AnchoredStartupFallbacks;
            if (!FirstAnchoredFallbackLogged)
            {
                FirstAnchoredFallbackLogged = true;
                std::cerr
                    << "[R28 recenter] startup/menu no-layer fallback is now LOCAL-anchored and recenterable before first gameplay projection\n";
            }
        }
        return true;
    }

    inline void WriteSyntheticLocalChange(XrEventDataBuffer* eventData,
        XrSession session) noexcept
    {
        XrEventDataReferenceSpaceChangePending synthetic{
            XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING };
        synthetic.session = session;
        synthetic.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
        synthetic.changeTime = 0;
        synthetic.poseValid = XR_FALSE;
        std::memset(eventData, 0, sizeof(*eventData));
        std::memcpy(eventData, &synthetic, sizeof(synthetic));
    }

    inline void DiscardStaleGameRequest(
        OutRunVR::RecenterIpc::Channel& channel,
        LONG requestId, DWORD requesterPid, DWORD currentGamePid) noexcept
    {
        channel.MarkReceived(requestId);
        ++StaleGameRequestsDropped;
        if (!FirstStaleGameRequestLogged)
        {
            FirstStaleGameRequestLogged = true;
            std::cerr
                << "[R28 recenter] stale F10 request discarded requestId="
                << requestId << " requesterPid=" << requesterPid
                << " currentGamePid=" << currentGamePid
                << "; request owner is not the live OR2006C2C process\n";
        }
    }

    inline XrResult XRAPI_CALL PollEvent(XrInstance instance,
        XrEventDataBuffer* eventData) noexcept
    {
        if (eventData)
        {
            LONG requestId = 0;
            DWORD requesterPid = 0;
            auto& channel = OutRunVR::RecenterIpc::SharedChannel();
            if (channel.Pending(requestId, requesterPid))
            {
                std::lock_guard<std::mutex> lock(GameOwnershipMutex);
                // Re-read while serialized with terminal abandonment; a
                // snapshot taken before the lock is not an ownership grant.
                if (HostExiting || !channel.Pending(requestId, requesterPid))
                    return XR_EVENT_UNAVAILABLE;
                DWORD currentGamePid = 0;
                if (!RequesterMatchesCurrentGameProcess(
                        requesterPid, currentGamePid))
                {
                    // A missing process snapshot can be transient during
                    // startup, so leave that request pending for a later poll.
                    // A zero requester or a different live game PID is stale
                    // and must not recenter a replacement game process.
                    if (!requesterPid || currentGamePid != 0)
                        DiscardStaleGameRequest(
                            channel, requestId, requesterPid, currentGamePid);
                }
                else
                {
                    // Received means only that the host accepted ownership. Applied
                    // is deliberately deferred until EndFrame succeeds after the
                    // LOCAL anchor invalidation/rebuild cycle.
                    PendingGameRequesterPid.store(
                        requesterPid, std::memory_order_release);
                    PendingGameTargetGeneration.store(
                        0, std::memory_order_release);

                    // Publish host-local ownership before acknowledging the
                    // shared request. If session teardown occurs after the ACK,
                    // ResetSessionState can now always see this requestId and
                    // requeue it. If teardown/crash happens before the ACK, the
                    // shared request was never suppressed and remains pending.
                    PendingGameRequestId.store(
                        requestId, std::memory_order_release);
                    QueueApplicationRecenter(ApplicationRecenterSourceGame);
                    WriteSyntheticLocalChange(eventData, XR_NULL_HANDLE);
                    channel.MarkReceived(requestId);
                    ++GameRequestsReceived;
                    std::cerr
                        << "[R28 recenter] F10 request received requestId="
                        << requestId << " pid=" << requesterPid
                        << "; pending until visible post-reanchor submission\n";
                    return XR_SUCCESS;
                }
            }
        }

        if (PendingFocusRecenter && eventData)
        {
            QueueApplicationRecenter(ApplicationRecenterSourceFocus);
            WriteSyntheticLocalChange(eventData, PendingFocusSession);
            PendingFocusRecenter = false;
            PendingFocusSession = XR_NULL_HANDLE;
            return XR_SUCCESS;
        }

        const XrResult result = ::xrPollEvent(instance, eventData);
        if (result != XR_SUCCESS || !eventData)
            return result;

        if (eventData->type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING)
        {
            // Preserve the original space type. Every space may refresh menu
            // caches at changeTime, but STAGE/VIEW are NOT LOCAL transforms.
            ++ReferenceChangesNormalized;
            if (!FirstReferenceChangeLogged)
            {
                FirstReferenceChangeLogged = true;
                std::cerr
                    << "[R26 recenter] OpenXR reference-space changes now reanchor the theater regardless of runtime space type\n";
            }
        }
        else if (eventData->type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED)
        {
            const auto* state =
                reinterpret_cast<const XrEventDataSessionStateChanged*>(eventData);
            if (state->state == XR_SESSION_STATE_FOCUSED)
            {
                PendingFocusRecenter = true;
                PendingFocusSession = state->session;
                ++FocusRecentersQueued;
                if (!FirstFocusRecenterLogged)
                {
                    FirstFocusRecenterLogged = true;
                    std::cerr
                        << "[R26 recenter] session FOCUSED queues a theater reanchor for Quest/VDXR recenter and focus return\n";
                }
            }
        }

        return result;
    }

    inline const char* IncomingPath(const XrFrameEndInfo* endInfo) noexcept
    {
        if (!endInfo || endInfo->layerCount == 0 || !endInfo->layers)
            return "no-layer";
        for (std::uint32_t i = 0; i < endInfo->layerCount; ++i)
        {
            const auto* layer = endInfo->layers[i];
            if (!layer) continue;
            if (layer->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION)
                return "projection";
            if (layer->type == XR_TYPE_COMPOSITION_LAYER_QUAD)
                return "theater-quad";
        }
        return "other-layer";
    }

    struct GameSubmissionTicket
    {
        LONG requestId;
        std::uint64_t generation;
    };

    inline GameSubmissionTicket PendingGameSubmissionTicket() noexcept
    {
        const LONG id = PendingGameRequestId.load(std::memory_order_acquire);
        if (!id) return {};
        std::lock_guard<std::mutex> lock(GameOwnershipMutex);
        return {PendingGameRequestId.load(std::memory_order_acquire),
            PendingGameTargetGeneration.load(std::memory_order_acquire)};
    }

    inline bool CompletePendingGameRequestAfterVisibleProjection(GameSubmissionTicket ticket) noexcept
    {
        if (!ticket.requestId || !ticket.generation || !OutRunVrFinalTest::LastSubmittedInLocal)
            return false;
        std::lock_guard<std::mutex> lock(GameOwnershipMutex);
        if (!PendingGameRequestOwnedByCurrentProcess(ticket.requestId) ||
            ticket.generation != PendingGameTargetGeneration.load(std::memory_order_acquire) ||
            !ApplicationRecenterAppliedForPendingGameRequest() ||
            !ClearPendingGameRequest(ticket.requestId))
            return false;
        auto& channel = OutRunVR::RecenterIpc::SharedChannel();
        channel.MarkApplied(ticket.requestId);
        ++GameRequestsApplied;
        InvalidateFallbackAnchor();
        return true;
    }

    inline XrResult XRAPI_CALL EndFrame(XrSession session,
        const XrFrameEndInfo* endInfo) noexcept
    {
        const auto ticket = PendingGameSubmissionTicket();

        const auto serialBefore =
            OutRunVrR23RuntimeHardening::SubmissionSerial.load(std::memory_order_acquire);
        XrResult result = XR_SUCCESS;
        bool anchoredStartup = false;
        if (endInfo && endInfo->layerCount == 0)
            anchoredStartup = TrySubmitAnchoredStartupFallback(
                session, endInfo, result);

        const std::uint64_t liveBefore =
            OutRunVrR24BlackScreenGuard::LiveTheaterFallbacks;
        const std::uint64_t flatBefore =
            OutRunVrR24BlackScreenGuard::DirectFlatFallbacks;
        const std::uint64_t cachedBefore =
            OutRunVrR24BlackScreenGuard::CachedLayerFallbacks;
        const std::uint64_t emergencyBefore =
            OutRunVrR24BlackScreenGuard::EmergencyLayerFallbacks;

        if (!anchoredStartup)
            result = OutRunVrR24BlackScreenGuard::EndFrame(session, endInfo);

        const bool r24ViewFallback = !anchoredStartup &&
            (OutRunVrR24BlackScreenGuard::LiveTheaterFallbacks != liveBefore ||
             OutRunVrR24BlackScreenGuard::DirectFlatFallbacks != flatBefore ||
             OutRunVrR24BlackScreenGuard::CachedLayerFallbacks != cachedBefore ||
             OutRunVrR24BlackScreenGuard::EmergencyLayerFallbacks != emergencyBefore);

        // An incoming layer is only an intention. R24/R23 can discard it
        // and successfully end the frame with zero actual layers.
        const bool visibleSubmission =
            OutRunVrR23RuntimeHardening::SubmissionSerial.load(std::memory_order_acquire) != serialBefore &&
            OutRunVrR23RuntimeHardening::LastSubmittedLayer.load(std::memory_order_relaxed);
        if (ticket.requestId && visibleSubmission && result == XR_SUCCESS && !r24ViewFallback &&
            (anchoredStartup || (endInfo && endInfo->layerCount > 0)) &&
            CompletePendingGameRequestAfterVisibleProjection(ticket))
        {
            std::cerr << "[R28 recenter] requestId=" << ticket.requestId
                << " path=" << (anchoredStartup ? "local-live-fallback" : IncomingPath(endInfo))
                << " visible LOCAL generation=" << ticket.generation << "\n";
        }
        else if (ticket.requestId && r24ViewFallback)
        {
            // Do not claim completion for a head-locked R24 emergency/fallback
            // quad. Keep the request pending until a LOCAL/projection path or the
            // anchored startup fallback is actually submitted.
            InvalidateFallbackAnchor();
        }

        return result;
    }

    inline XrResult XRAPI_CALL DestroySession(XrSession session) noexcept
    {
        // Preserve accepted/pending recenter ownership while the parent
        // session is still live. A failed downstream destroy is retryable and
        // must not requeue/clear the current session's recenter state.
        const XrResult result =
            OutRunVrR24BlackScreenGuard::DestroySession(session);
        if (XR_SUCCEEDED(result))
            ResetSessionState();
        return result;
    }
}

#define xrPollEvent OutRunVrR26RecenterHardening::PollEvent
#define xrEndFrame OutRunVrR26RecenterHardening::EndFrame
#define xrDestroySession OutRunVrR26RecenterHardening::DestroySession
