#pragma once

// R32 final DirectGPU submission fast path.
//
// main_r23 already rendered a validated DirectGPU source into the incoming
// OpenXR projection before xrEndFrame. R24 deliberately rebuilt that image from
// SafeEye, which added two full-eye CopyResource operations, a synchronous 8 ms
// fence budget and a second pair of projection blits. R32 submits the already
// verified incoming projection once. A D3D11 EVENT protects the shared copy
// even if projection cannot be rendered. The producer-ring ACK is published only after
// that event completes. Any uncertainty falls through to R26/R24, preserving
// SafeEye A/B and visible fallback behavior.
//
// Review-2 hardening removes the unconditional per-frame D3D11 Flush. A Flush is
// issued only when a producer slot is blocked or a pending EVENT did not
// progress after one frame, covering frames with no successful projection.

#include "r26_recenter_hardening.hpp"
#include "direct_ack_device_epoch.hpp"
#include "direct_ring_skip_ack.hpp"

#ifdef xrEndFrame
#undef xrEndFrame
#endif
#ifdef xrDestroySession
#undef xrDestroySession
#endif

#include <array>
#include <cstdint>
#include <iostream>

namespace OutRunVrR32DirectSubmit
{
    inline constexpr const char* BuildId =
        "R45-direct-recenter-live-projection-20260920";

    enum class FastRejectReason : std::uint8_t
    {
        None,
        NoEndInfo,
        PendingRecenter,
        PendingGameRequest,
        NonProjectionLayer,
        BundleNotFresh,
        NotDirectGpu,
        FrameIncomplete,
        MetadataInvalid,
        ProjectionMismatch,
        TransportDisabled,
        GenerationFault,
        AckBusy,
        Count
    };

    struct PendingAck
    {
        ID3D11Query* fence = nullptr;
        bool armed = false;
        bool flushIssued = false;
        ULONGLONG queuedAtMs = 0;
        OutRunVrDirectRingSkipAck::SlotReadOwnership ownership{};
        OutRunVR::SharedRenderFrameState frame{};
    };

    inline std::array<PendingAck, OutRunVR::RenderFrameRingSize> Pending{};
    inline constexpr ULONGLONG IdleAckFlushMs = 16;
    // Immediate-context thread only; skip idle ACK ring scans.
    inline std::uint32_t PendingAckCount = 0;
    // Retain strong COM owners: pointer addresses cannot alias a new device
    // after a destroyed device/context is recycled by the graphics runtime.
    inline ID3D11Device* AckFenceDevice = nullptr;
    inline ID3D11DeviceContext* AckFenceContext = nullptr;
    inline std::uint64_t FastDirectSubmits = 0;
    inline std::uint64_t FastDirectRejects = 0;
    inline std::uint64_t AckArmed = 0;
    inline std::uint64_t AckCompleted = 0;
    inline std::uint64_t AckPublishRetry = 0;
    inline std::uint64_t AckSlotBusy = 0;
    inline std::uint64_t AckFlushEscalations = 0;
    inline std::uint64_t AckQueryErrors = 0;
    inline std::uint64_t AckSameFramePendingReuse = 0;
    inline std::array<std::uint64_t,
        static_cast<std::size_t>(FastRejectReason::Count)> RejectReasons{};
    inline std::uint32_t AckFaultGeneration = 0;
    inline std::uint32_t AckFaultRunGeneration = 0;
    inline std::uint32_t AckFaultGamePid = 0;
    inline std::uint32_t ActiveAckGeneration = 0;
    inline std::uint32_t ActiveAckRunGeneration = 0;
    inline std::uint32_t ActiveAckGamePid = 0;
    inline ULONGLONG LastPerfLogMs = 0;
    inline bool FirstFastSubmitLogged = false;
    inline bool FirstAsyncAckLogged = false;

    struct PerfSnapshot
    {
        std::uint64_t fastSubmit = 0;
        std::uint64_t reject = 0;
        std::uint64_t ackArmed = 0;
        std::uint64_t ackCompleted = 0;
        std::uint64_t ackRetry = 0;
        std::uint64_t ackSlotBusy = 0;
        std::uint64_t flushEscalations = 0;
        std::uint64_t ackQueryError = 0;
        std::uint64_t sameFramePendingReuse = 0;
        std::array<std::uint64_t,
            static_cast<std::size_t>(FastRejectReason::Count)> rejectReasons{};
        std::uint64_t safeCacheHit = 0;
        std::uint64_t safeCacheMiss = 0;
        std::uint64_t safeSwap = 0;
        std::uint64_t timeoutPreserve = 0;
    };
    inline PerfSnapshot Perf{};

    inline void ReleasePending() noexcept
    {
        for (auto& pending : Pending)
        {
            if (pending.fence)
            {
                pending.fence->Release();
                pending.fence = nullptr;
            }
            pending.armed = false;
            pending.flushIssued = false;
            pending.queuedAtMs = 0;
            pending.ownership.Abandon();
            pending.frame = {};
        }
        PendingAckCount = 0;
        AckFaultGeneration = 0;
        AckFaultRunGeneration = 0;
        AckFaultGamePid = 0;
        AckSameFramePendingReuse = 0;
        RejectReasons.fill(0);
        if (AckFenceContext)
        {
            AckFenceContext->Release();
            AckFenceContext = nullptr;
        }
        if (AckFenceDevice)
        {
            AckFenceDevice->Release();
            AckFenceDevice = nullptr;
        }
    }

    // The SafeEye/producer cache has its own device-epoch fence. The final
    // OpenXR asynchronous ACK owner also needs one: an EVENT created on an
    // old D3D11 device or issued on an old immediate context cannot release
    // a freshly rebound producer slot. Drop old ACKs WITHOUT publishing
    // them, rebuild queries, and fail closed while either owner is absent.
    inline bool SyncAckDeviceOwner() noexcept
    {
        auto* device = OutRunVrFinalTest::Device;
        auto* context = OutRunVrFinalTest::Context;
        if (OutRunVrDirectAckDeviceEpoch::Changed(
                AckFenceDevice, AckFenceContext, device, context))
        {
            // Old released projection/texture identity cannot cross devices.
            OutRunVrR23VerifiedBundle::Invalidate();
            ReleasePending();
            if (!OutRunVrDirectAckDeviceEpoch::Ready(device, context))
                return false;
            device->AddRef();
            context->AddRef();
            AckFenceDevice = device;
            AckFenceContext = context;
        }
        return OutRunVrDirectAckDeviceEpoch::Ready(device, context);
    }

    inline auto FrameIdentity(const OutRunVR::SharedRenderFrameState& frame) noexcept
    {
        return OutRunVrDirectRingSkipAck::FrameIdentity{
            frame.frameId,
            frame.reserved[OutRunVR::RenderFrameDirectGenerationIndex],
            frame.reserved[OutRunVR::RenderFrameRunGenerationIndex],
            frame.clientPid
        };
    }

    inline constexpr auto Before = [](std::uint32_t a, std::uint32_t b) noexcept {
        return static_cast<std::int32_t>(a - b) < 0;
    };

    inline bool CanObserveFrame(
        const OutRunVR::SharedRenderFrameState& frame) noexcept
    {
        using namespace OutRunVrD3D9ExDirectPassthrough;
        return OutRunVrDirectRingSkipAck::CanObserveEpoch(
            {0, ActiveAckGeneration, ActiveAckRunGeneration, ActiveAckGamePid},
            FrameIdentity(frame), Before) &&
            EnsureFrameRing() &&
            OutRunVR::RenderFrameRunIdentityMatches(*FrameRing, frame);
    }

    inline void ObserveAckIdentity(
        const OutRunVR::SharedRenderFrameState& frame) noexcept
    {
        const std::uint32_t generation =
            frame.reserved[OutRunVR::RenderFrameDirectGenerationIndex];
        const std::uint32_t runGeneration =
            frame.reserved[OutRunVR::RenderFrameRunGenerationIndex];
        const std::uint32_t gamePid = frame.clientPid;
        if (!generation || !runGeneration || !gamePid)
            return;
        if (ActiveAckGeneration == generation &&
            ActiveAckRunGeneration == runGeneration &&
            ActiveAckGamePid == gamePid)
            return;

        ActiveAckGeneration = generation;
        ActiveAckRunGeneration = runGeneration;
        ActiveAckGamePid = gamePid;
    }

    inline bool EnsureFence(std::uint32_t slot) noexcept
    {
        if (slot >= Pending.size() || !OutRunVrFinalTest::Device)
            return false;
        auto& pending = Pending[slot];
        if (pending.fence)
            return true;
        D3D11_QUERY_DESC desc{};
        desc.Query = D3D11_QUERY_EVENT;
        return SUCCEEDED(OutRunVrFinalTest::Device->CreateQuery(
            &desc, &pending.fence)) && pending.fence;
    }

    inline void RetirePending(PendingAck& pending) noexcept
    {
        pending.armed = false;
        pending.flushIssued = false;
        pending.queuedAtMs = 0;
        pending.frame = {};
        --PendingAckCount;
    }

    inline bool PublishCompleted(PendingAck& pending) noexcept
    {
        if (!pending.ownership.CanPublish())
            return false;
        const auto identity = FrameIdentity(pending.frame);
        if (identity.generation != ActiveAckGeneration ||
            identity.runGeneration != ActiveAckRunGeneration ||
            identity.gamePid != ActiveAckGamePid)
        {
            // Old textures are not the active run's textures. Never reset
            // the producer's ACK array back to the obsolete epoch.
            pending.ownership.Abandon();
            RetirePending(pending);
            return false;
        }
        if (!OutRunVrD3D9ExDirectPassthrough::PublishCompletedFrame(
                pending.frame))
        {
            ++AckPublishRetry;
            return false;
        }
        pending.ownership.MarkAcknowledged(identity);
        RetirePending(pending);
        ++AckCompleted;
        if (!FirstAsyncAckLogged)
        {
            FirstAsyncAckLogged = true;
            std::cerr
                << "[R32 direct] producer ACK uses GPU completion independently of projection submission\n";
        }
        return true;
    }

    inline void PollCompletedAcks() noexcept
    {
        if (!OutRunVrFinalTest::Context || PendingAckCount == 0)
            return;
        const auto now = GetTickCount64();
        for (auto& pending : Pending)
        {
            if (!pending.armed || !pending.fence)
                continue;
            if (!pending.ownership.CanPublish())
            {
                const HRESULT hr = OutRunVrFinalTest::Context->GetData(
                    pending.fence, nullptr, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH);
                if (hr == S_FALSE)
                {
                    // A failed blit or a hidden tick may never send these
                    // commands to the driver via a compositor submission.
                    if (!pending.flushIssued && now - pending.queuedAtMs >= IdleAckFlushMs)
                    {
                        OutRunVrFinalTest::Context->Flush();
                        pending.flushIssued = true;
                        ++AckFlushEscalations;
                    }
                    continue;
                }
                if (hr != S_OK)
                {
                    const auto identity = FrameIdentity(pending.frame);
                    AckFaultGeneration = identity.generation;
                    AckFaultRunGeneration = identity.runGeneration;
                    AckFaultGamePid = identity.gamePid;
                    ++AckQueryErrors;
                    pending.ownership.Abandon();
                    RetirePending(pending);
                    pending.fence->Release();
                    pending.fence = nullptr;
                    continue;
                }
                pending.ownership.ObserveCompletion();
            }
            PublishCompleted(pending);
        }
    }

    inline bool BeginProducerRead(
        const OutRunVR::SharedRenderFrameState& frame) noexcept
    {
        const auto slot = frame.reserved[OutRunVR::RenderFrameDirectSlotIndex];
        const auto identity = FrameIdentity(frame);
        if (slot >= Pending.size() || !CanObserveFrame(frame) ||
            !SyncAckDeviceOwner())
            return false;
        // Learn the live producer epoch even if every slot still belongs to
        // the old run. Otherwise PollCompletedAcks retries ACKs that the new
        // run rejects forever instead of retiring the obsolete EVENTs.
        ObserveAckIdentity(frame);
        auto& pending = Pending[slot];
        if (!pending.ownership.CanStart(identity, Before))
        {
            ++AckSlotBusy;
            return false;
        }
        if (!EnsureFence(slot))
            return false;
        pending.ownership.Start(identity);
        pending.frame = frame;
        return true;
    }

    inline void EndProducerRead(
        const OutRunVR::SharedRenderFrameState& frame) noexcept
    {
        // Both copies are immediate-context commands between successful Begin
        // and End on the sole host graphics thread. Reserve the EVENT before
        // the first read; do not depend on a later OpenXR acquire/draw/submit.
        auto& pending = Pending[frame.reserved[OutRunVR::RenderFrameDirectSlotIndex]];
        OutRunVrFinalTest::Context->End(pending.fence);
        pending.armed = true;
        pending.queuedAtMs = GetTickCount64();
        ++PendingAckCount;
        ++AckArmed;
    }

    inline bool CompleteSynchronousProducerRead(
        const OutRunVR::SharedRenderFrameState& frame) noexcept
    {
        const auto slot = frame.reserved[OutRunVR::RenderFrameDirectSlotIndex];
        if (slot >= Pending.size() || !Pending[slot].armed ||
            !Pending[slot].ownership.Owns(FrameIdentity(frame)))
            return false;
        // The SafeEye fence is issued after the common EVENT on the same queue.
        Pending[slot].ownership.ObserveCompletion();
        return PublishCompleted(Pending[slot]);
    }

    inline bool PublishSkippedFrame(
        const OutRunVR::SharedRenderFrameState& frame) noexcept
    {
        const auto slot = frame.reserved[OutRunVR::RenderFrameDirectSlotIndex];
        const auto identity = FrameIdentity(frame);
        if (slot >= Pending.size() || !CanObserveFrame(frame))
            return false;
        ObserveAckIdentity(frame);
        if (!Pending[slot].ownership.CanStart(identity, Before) ||
            !OutRunVrD3D9ExDirectPassthrough::PublishCompletedFrame(frame))
            return false;
        Pending[slot].ownership.MarkAcknowledged(identity);
        return true;
    }

    inline bool MetadataValid(
        const OutRunVR::SharedRenderFrameState& frame) noexcept
    {
        const std::uint32_t slot =
            frame.reserved[OutRunVR::RenderFrameDirectSlotIndex];
        const std::uint32_t generation =
            frame.reserved[OutRunVR::RenderFrameDirectGenerationIndex];
        const std::uint32_t width =
            frame.reserved[OutRunVR::RenderFrameDirectWidthIndex];
        const std::uint32_t height =
            frame.reserved[OutRunVR::RenderFrameDirectHeightIndex];
        const auto format =
            OutRunVrD3D9ExDirectPassthrough::ExpectedDeclaredFormat(
                frame.reserved[OutRunVR::RenderFrameDirectFormatIndex]);
        return slot < Pending.size() && generation != 0 && width != 0 &&
            height != 0 && width == frame.backbufferWidth &&
            height == frame.backbufferHeight && format != DXGI_FORMAT_UNKNOWN;
    }

    inline bool CanFastSubmit(
        const XrFrameEndInfo* endInfo,
        OutRunVrR23VerifiedBundle::Snapshot& verified,
        FastRejectReason& reject) noexcept
    {
        using OutRunVrR23VerifiedBundle::SourceKind;
        reject = FastRejectReason::None;
        if (!endInfo) { reject = FastRejectReason::NoEndInfo; return false; }
        if (OutRunVrR26RecenterHardening::PendingFocusRecenter)
        { reject = FastRejectReason::PendingRecenter; return false; }
        // R45: a game recenter request must not disable the only fresh
        // DirectGPU presentation path. R44/R42 fell through to R24 cached-image
        // fallback here; R26 then refused to mark a cached fallback as applied,
        // leaving PendingGameRequestId set forever and permanently disabling
        // fast submit. The synthetic LOCAL-change event is consumed before this
        // frame is rendered, so a successful fresh projection is a valid
        // post-recenter visible submission and completes the request below.
        if (OutRunVrReviewHardening::HasIncomingNonProjectionLayer(endInfo))
        { reject = FastRejectReason::NonProjectionLayer; return false; }
        if (!OutRunVrR23VerifiedBundle::ReadFresh(verified))
        { reject = FastRejectReason::BundleNotFresh; return false; }
        if (verified.kind != SourceKind::DirectGpu)
        { reject = FastRejectReason::NotDirectGpu; return false; }
        if (!OutRunVrSbsCaptureOverride::FrameComplete(verified.frame))
        { reject = FastRejectReason::FrameIncomplete; return false; }
        if (!MetadataValid(verified.frame))
        { reject = FastRejectReason::MetadataInvalid; return false; }
        if (!OutRunVrR24BlackScreenGuard::ProjectionMatchesSnapshot(
                endInfo, verified))
        { reject = FastRejectReason::ProjectionMismatch; return false; }
        if (!OutRunVrR21RuntimeHardening::DirectTransportRequested())
        { reject = FastRejectReason::TransportDisabled; return false; }

        const std::uint32_t generation =
            verified.frame.reserved[OutRunVR::RenderFrameDirectGenerationIndex];
        const std::uint32_t runGeneration =
            verified.frame.reserved[OutRunVR::RenderFrameRunGenerationIndex];
        const std::uint32_t gamePid = verified.frame.clientPid;
        if (generation != 0 && runGeneration != 0 && gamePid != 0 &&
            AckFaultGeneration == generation &&
            AckFaultRunGeneration == runGeneration &&
            AckFaultGamePid == gamePid)
        { reject = FastRejectReason::GenerationFault; return false; }

        // main_r23 has already staged this exact immutable slot and rendered the
        // verified projection. R42 permits repeated submission of that same
        // projection while its original async EVENT is still pending.
        return true;
    }

    inline void CapturePerfSnapshot() noexcept
    {
        Perf.fastSubmit = FastDirectSubmits;
        Perf.reject = FastDirectRejects;
        Perf.ackArmed = AckArmed;
        Perf.ackCompleted = AckCompleted;
        Perf.ackRetry = AckPublishRetry;
        Perf.ackSlotBusy = AckSlotBusy;
        Perf.flushEscalations = AckFlushEscalations;
        Perf.ackQueryError = AckQueryErrors;
        Perf.sameFramePendingReuse = AckSameFramePendingReuse;
        Perf.rejectReasons = RejectReasons;
        Perf.safeCacheHit = OutRunVrD3D9ExDirectPassthrough::R32SharedCacheHits;
        Perf.safeCacheMiss = OutRunVrD3D9ExDirectPassthrough::R32SharedCacheMisses;
        Perf.safeSwap = OutRunVrD3D9ExDirectPassthrough::R32SafeSwaps;
        Perf.timeoutPreserve = OutRunVrD3D9ExDirectPassthrough::R32SafeTimeoutPreserves;
    }

    inline void MaybeLogPerf() noexcept
    {
        const ULONGLONG now = GetTickCount64();
        if (LastPerfLogMs == 0)
        {
            LastPerfLogMs = now;
            CapturePerfSnapshot();
            return;
        }
        if (now - LastPerfLogMs < 5000)
            return;
        LastPerfLogMs = now;
        std::cerr
            << "[R32 direct PERF 5s] fastSubmit=" << FastDirectSubmits - Perf.fastSubmit
            << " reject=" << FastDirectRejects - Perf.reject
            << " ackArmed=" << AckArmed - Perf.ackArmed
            << " ackCompleted=" << AckCompleted - Perf.ackCompleted
            << " ackRetry=" << AckPublishRetry - Perf.ackRetry
            << " ackSlotBusy=" << AckSlotBusy - Perf.ackSlotBusy
            << " deferredFlush=" << AckFlushEscalations - Perf.flushEscalations
            << " ackQueryError=" << AckQueryErrors - Perf.ackQueryError
            << " sameFrameAckReuse="
            << AckSameFramePendingReuse - Perf.sameFramePendingReuse
            << " rejectReason[projection="
            << RejectReasons[static_cast<std::size_t>(
                FastRejectReason::ProjectionMismatch)] -
               Perf.rejectReasons[static_cast<std::size_t>(
                FastRejectReason::ProjectionMismatch)]
            << ",ackBusy="
            << RejectReasons[static_cast<std::size_t>(
                FastRejectReason::AckBusy)] -
               Perf.rejectReasons[static_cast<std::size_t>(
                FastRejectReason::AckBusy)]
            << ",bundle="
            << RejectReasons[static_cast<std::size_t>(
                FastRejectReason::BundleNotFresh)] -
               Perf.rejectReasons[static_cast<std::size_t>(
                FastRejectReason::BundleNotFresh)]
            << ",recenter="
            << RejectReasons[static_cast<std::size_t>(
                FastRejectReason::PendingRecenter)] -
               Perf.rejectReasons[static_cast<std::size_t>(
                FastRejectReason::PendingRecenter)]
            << "]"
            << " safeCacheHit="
            << OutRunVrD3D9ExDirectPassthrough::R32SharedCacheHits - Perf.safeCacheHit
            << " safeCacheMiss="
            << OutRunVrD3D9ExDirectPassthrough::R32SharedCacheMisses - Perf.safeCacheMiss
            << " safeSwap="
            << OutRunVrD3D9ExDirectPassthrough::R32SafeSwaps - Perf.safeSwap
            << " timeoutPreserve="
            << OutRunVrD3D9ExDirectPassthrough::R32SafeTimeoutPreserves - Perf.timeoutPreserve
            << "\n";
        CapturePerfSnapshot();
    }

    inline XrResult XRAPI_CALL EndFrame(
        XrSession session, const XrFrameEndInfo* endInfo, bool shouldRender) noexcept
    {
        // Reconcile GPU query ownership BEFORE polling. A Device/Context
        // replacement can occur without an OpenXR session destruction. Old
        // EVENT queries are discarded but their unproved slots stay quarantined.
        const bool ackDeviceReady = SyncAckDeviceOwner();
        if (ackDeviceReady)
            PollCompletedAcks();

        // The current xrWaitFrame, not an IPC visibility snapshot or an
        // empty incoming layer list, decides whether presentation is allowed.
        // Finish existing GPU reads but do not start a copy, manufacture a
        // fallback layer, or acknowledge a visible recenter on this tick.
        if (!shouldRender)
        {
            const XrResult result =
                OutRunVrR23RuntimeHardening::SubmitNoLayer(session, endInfo);
            return OutRunVrR23RuntimeHardening::RecordFinalSubmissionResult(
                result, 0, OutRunVrR23VerifiedBundle::SourceKind::None, false);
        }

        OutRunVrR23VerifiedBundle::Snapshot verified{};
        FastRejectReason reject = FastRejectReason::None;
        const bool fastEligible = CanFastSubmit(endInfo, verified, reject);
        // The verified bundle is minted only after the production copy
        // and a successful projection render. The released OpenXR image no
        // longer reads the producer slot, which may already contain a newer
        // frame when this cached projection is resubmitted.
        if (fastEligible && ackDeviceReady)
        {
            const auto slot = verified.frame.reserved[
                OutRunVR::RenderFrameDirectSlotIndex];
            if (Pending[slot].armed &&
                Pending[slot].ownership.Owns(FrameIdentity(verified.frame)))
                ++AckSameFramePendingReuse;
            const auto ticket = OutRunVrR26RecenterHardening::PendingGameSubmissionTicket();
            const XrResult result =
                OutRunVrFinalTest::EndFrame(session, endInfo);
            const bool submitted = result == XR_SUCCESS && OutRunVrFinalTest::LastFrameHadLayer;
            OutRunVrR23RuntimeHardening::RecordFinalSubmission(
                verified.frameId, verified.kind, submitted);
            ++FastDirectSubmits;
            if (submitted)
                OutRunVrR26RecenterHardening::
                    CompletePendingGameRequestAfterVisibleProjection(ticket);
            if (!FirstFastSubmitLogged)
            {
                FirstFastSubmitLogged = true;
                std::cerr
                    << "[R32 direct] verified incoming DirectGPU projection submitted once; rendered projection is presentation-authoritative while its exact producer slot stays protected by asynchronous copy-time GPU ACK; no redundant shared-eye copy build="
                    << BuildId << "\n";
            }
            MaybeLogPerf();
            return result;
        }

        if (fastEligible && !ackDeviceReady)
            reject = FastRejectReason::AckBusy;
        if (reject != FastRejectReason::None)
        {
            ++FastDirectRejects;
            const auto index = static_cast<std::size_t>(reject);
            if (index < RejectReasons.size())
                ++RejectReasons[index];
        }
        const XrResult result =
            OutRunVrR26RecenterHardening::EndFrame(session, endInfo);
        MaybeLogPerf();
        return result;
    }

    // Direct-only START explicitly refused an expired/invalid LOCAL hold.
    // Do not let R26 turn this empty tick into a desktop capture. Preserve
    // the same GPU retirement and single final receipt as a hidden frame.
    inline XrResult EndEmptyStartupFrame(
        XrSession session, const XrFrameEndInfo* endInfo) noexcept
    {
        if (SyncAckDeviceOwner()) PollCompletedAcks();
        const XrResult result =
            OutRunVrR23RuntimeHardening::SubmitNoLayer(session, endInfo);
        return OutRunVrR23RuntimeHardening::RecordFinalSubmissionResult(
            result, 0, OutRunVrR23VerifiedBundle::SourceKind::None, false);
    }

    // Compatibility entry for the legacy two-argument interception.
    inline XrResult XRAPI_CALL EndFrame(
        XrSession session, const XrFrameEndInfo* endInfo) noexcept
    {
        return EndFrame(session, endInfo,
            OutRunVrR21RuntimeHardening::HostShouldRenderReadonly());
    }

    inline XrResult XRAPI_CALL DestroySession(XrSession session) noexcept
    {
        const XrResult result =
            OutRunVrR26RecenterHardening::DestroySession(session);
        if (XR_SUCCEEDED(result))
        {
            ReleasePending();
            OutRunVrD3D9ExDirectPassthrough::R32ResetDirectCaches();
        }
        return result;
    }
}

#ifdef EnsureSafeFrame
#undef EnsureSafeFrame
#endif
#define xrEndFrame OutRunVrR32DirectSubmit::EndFrame
#define xrDestroySession OutRunVrR32DirectSubmit::DestroySession