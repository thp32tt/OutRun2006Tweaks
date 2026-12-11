#pragma once

// R32 final DirectGPU submission fast path.
//
// main_r23 already rendered a validated DirectGPU source into the incoming
// OpenXR projection before xrEndFrame. R24 deliberately rebuilt that image from
// SafeEye, which added two full-eye CopyResource operations, a synchronous 8 ms
// fence budget and a second pair of projection blits. R32 submits the already
// verified incoming projection once and places a D3D11 EVENT after the source
// sampling commands. Producer-ring ACK is published asynchronously only after
// that event completes. Any uncertainty falls through to R26/R24, preserving
// SafeEye A/B and visible fallback behavior.
//
// Review-2 hardening removes the unconditional per-frame D3D11 Flush. A Flush is
// issued only when a producer slot is actually blocked by a still-pending ACK,
// so normal command batching is preserved without weakening reuse safety.

#include "r26_recenter_hardening.hpp"
#include "direct_ack_device_epoch.hpp"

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
        // EVENT completion is monotonic until this query is re-armed.
        bool completionObserved = false;
        OutRunVR::SharedRenderFrameState frame{};
    };

    inline std::array<PendingAck, OutRunVR::RenderFrameRingSize> Pending{};
    inline std::array<std::uint32_t, OutRunVR::RenderFrameRingSize> AckedFrame{};
    inline std::array<std::uint32_t, OutRunVR::RenderFrameRingSize> AckedGeneration{};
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
    inline bool FirstDeferredFlushLogged = false;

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
            pending.completionObserved = false;
            pending.frame = {};
        }
        PendingAckCount = 0;
        AckedFrame.fill(0);
        AckedGeneration.fill(0);
        AckFaultGeneration = 0;
        AckFaultRunGeneration = 0;
        AckFaultGamePid = 0;
        ActiveAckGeneration = 0;
        ActiveAckRunGeneration = 0;
        ActiveAckGamePid = 0;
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
        AckedFrame.fill(0);
        AckedGeneration.fill(0);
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

    inline void PollCompletedAcks() noexcept
    {
        if (!OutRunVrFinalTest::Context || PendingAckCount == 0)
            return;
        for (auto& pending : Pending)
        {
            if (!pending.armed || !pending.fence)
                continue;
            // A failed ACK publication retries without polling a completed EVENT.
            HRESULT hr = S_OK;
            if (!pending.completionObserved)
            {
                hr = OutRunVrFinalTest::Context->GetData(
                    pending.fence, nullptr, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH);
                if (hr == S_FALSE)
                    continue;
                if (SUCCEEDED(hr))
                    pending.completionObserved = true;
            }
            if (FAILED(hr))
            {
                // Completion is unknowable, so never ACK this producer frame.
                // Disable fast-submit for its transport generation and let the
                // SafeEye fallback perform a separately fenced copy/ACK.
                const std::uint32_t generation =
                    pending.frame.reserved[
                        OutRunVR::RenderFrameDirectGenerationIndex];
                const std::uint32_t runGeneration =
                    pending.frame.reserved[
                        OutRunVR::RenderFrameRunGenerationIndex];
                const std::uint32_t gamePid = pending.frame.clientPid;
                if (generation && runGeneration && gamePid)
                {
                    AckFaultGeneration = generation;
                    AckFaultRunGeneration = runGeneration;
                    AckFaultGamePid = gamePid;
                }
                ++AckQueryErrors;
                pending.armed = false;
                pending.completionObserved = false;
                --PendingAckCount;
                pending.flushIssued = false;
                pending.frame = {};
                pending.fence->Release();
                pending.fence = nullptr;
                continue;
            }
            const std::uint32_t completedGeneration =
                pending.frame.reserved[
                    OutRunVR::RenderFrameDirectGenerationIndex];
            const std::uint32_t completedRunGeneration =
                pending.frame.reserved[
                    OutRunVR::RenderFrameRunGenerationIndex];
            const std::uint32_t completedGamePid = pending.frame.clientPid;
            if (ActiveAckGeneration != 0 &&
                (completedGeneration != ActiveAckGeneration ||
                 completedRunGeneration != ActiveAckRunGeneration ||
                 completedGamePid != ActiveAckGamePid))
            {
                // Late completion from a superseded shared-eye generation or
                // game run is safe to forget, but must never publish into the
                // active run's ACK state or stall its producer ring.
                pending.armed = false;
                pending.completionObserved = false;
                --PendingAckCount;
                pending.flushIssued = false;
                pending.frame = {};
                ++AckCompleted;
                continue;
            }
            if (!OutRunVrD3D9ExDirectPassthrough::PublishCompletedFrame(
                    pending.frame))
            {
                ++AckPublishRetry;
                continue;
            }
            const std::uint32_t slot =
                pending.frame.reserved[OutRunVR::RenderFrameDirectSlotIndex];
            const std::uint32_t generation =
                pending.frame.reserved[OutRunVR::RenderFrameDirectGenerationIndex];
            if (slot < AckedFrame.size())
            {
                AckedFrame[slot] = pending.frame.frameId;
                AckedGeneration[slot] = generation;
            }
            pending.armed = false;
                pending.completionObserved = false;
                --PendingAckCount;
            pending.flushIssued = false;
            pending.frame = {};
            ++AckCompleted;
            if (!FirstAsyncAckLogged)
            {
                FirstAsyncAckLogged = true;
                std::cerr
                    << "[R32 direct] asynchronous GPU-consumption ACK active; producer slots are released without an xrEndFrame CPU fence wait\n";
            }
        }
    }

    inline bool ArmConsumptionFence(
        const OutRunVR::SharedRenderFrameState& frame) noexcept
    {
        if (!OutRunVrFinalTest::Context)
            return false;
        const std::uint32_t slot =
            frame.reserved[OutRunVR::RenderFrameDirectSlotIndex];
        const std::uint32_t generation =
            frame.reserved[OutRunVR::RenderFrameDirectGenerationIndex];
        const std::uint32_t runGeneration =
            frame.reserved[OutRunVR::RenderFrameRunGenerationIndex];
        const std::uint32_t gamePid = frame.clientPid;
        if (slot >= Pending.size() || !generation || !runGeneration || !gamePid)
            return false;

        // Every pending EVENT must belong to the active D3D11 context before
        // same-frame shortcuts, old ACKs or newly armed queries are examined.
        if (!SyncAckDeviceOwner())
            return false;
        // EndFrame reads the verified bundle twice: once to classify pending
        // completions, then again for the actual projection submission. A game
        // restart can publish a new run between those reads while reusing the
        // same slot/frame/transport-generation values. Rebind the ACK cache to
        // the exact frame we are about to protect before consulting any cached
        // completion or pending-EVENT state.
        ObserveAckIdentity(frame);
        if (ActiveAckGeneration != generation ||
            ActiveAckRunGeneration != runGeneration ||
            ActiveAckGamePid != gamePid ||
            !EnsureFence(slot))
            return false;

        if (AckedGeneration[slot] == generation &&
            AckedFrame[slot] == frame.frameId)
            return true;
        if (AckedGeneration[slot] != 0 && AckedGeneration[slot] != generation)
        {
            AckedGeneration[slot] = 0;
            AckedFrame[slot] = 0;
        }

        auto& pending = Pending[slot];
        if (pending.armed &&
            pending.frame.frameId == frame.frameId &&
            pending.frame.reserved[
                OutRunVR::RenderFrameDirectGenerationIndex] == generation &&
            pending.frame.reserved[
                OutRunVR::RenderFrameRunGenerationIndex] ==
                frame.reserved[OutRunVR::RenderFrameRunGenerationIndex] &&
            pending.frame.clientPid == frame.clientPid)
        {
            // R42: xrWaitFrame can submit the same already-rendered projection
            // more than once before the first EVENT is observed complete. The
            // existing EVENT already protects the only shared-source sampling
            // commands for this producer frame, so do not demote a harmless
            // cached projection tick into the synchronous SafeEye fallback.
            ++AckSameFramePendingReuse;
            return true;
        }
        if (pending.armed)
        {
            PollCompletedAcks();
            if (pending.armed && !pending.flushIssued)
            {
                OutRunVrFinalTest::Context->Flush();
                pending.flushIssued = true;
                ++AckFlushEscalations;
                if (!FirstDeferredFlushLogged)
                {
                    FirstDeferredFlushLogged = true;
                    std::cerr
                        << "[R32 direct] D3D11 Flush is deferred until actual direct-ring slot pressure; steady frames keep driver batching intact\n";
                }
                PollCompletedAcks();
            }
            if (pending.armed)
            {
                ++AckSlotBusy;
                return false;
            }
        }

        if (AckedGeneration[slot] == generation &&
            AckedFrame[slot] == frame.frameId)
            return true;

        OutRunVrFinalTest::Context->End(pending.fence);
        pending.frame = frame;
        pending.armed = true;
        pending.flushIssued = false;
        pending.completionObserved = false;
        ++PendingAckCount;
        ++AckArmed;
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
        // replacement can occur without an OpenXR session destruction; old
        // EVENT queries and ACKedFrame identities then become invalid.
        const bool ackDeviceReady = SyncAckDeviceOwner();
        // Learn the newest committed DirectGPU run identity before polling
        // older EVENT queries. ArmConsumptionFence rebinds once more to the
        // exact submission snapshot to close the double-ReadFresh TOCTOU window.
        OutRunVrR23VerifiedBundle::Snapshot observed{};
        if (ackDeviceReady &&
            OutRunVrR23VerifiedBundle::ReadFresh(observed) &&
            observed.kind ==
                OutRunVrR23VerifiedBundle::SourceKind::DirectGpu &&
            MetadataValid(observed.frame))
        {
            ObserveAckIdentity(observed.frame);
        }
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
        const bool ackReady =
            ackDeviceReady && fastEligible &&
            ArmConsumptionFence(verified.frame);
        if (fastEligible && ackReady)
        {
            const XrResult result =
                OutRunVrFinalTest::EndFrame(session, endInfo);
            const bool submitted = XR_SUCCEEDED(result) &&
                endInfo && endInfo->layerCount > 0;
            OutRunVrR23RuntimeHardening::RecordFinalSubmission(
                verified.frameId, verified.kind, submitted);
            ++FastDirectSubmits;
            if (submitted)
                OutRunVrR26RecenterHardening::
                    CompletePendingGameRequestAfterVisibleProjection();
            if (!FirstFastSubmitLogged)
            {
                FirstFastSubmitLogged = true;
                std::cerr
                    << "[R32 direct] verified incoming DirectGPU projection submitted once; rendered projection is presentation-authoritative while its exact producer slot stays protected by asynchronous GPU ACK; redundant SafeEye copy + second projection removed; R42 same-frame pending EVENT reuse prevents cached XR ticks from entering SafeEye fallback build="
                    << BuildId << "\n";
            }
            MaybeLogPerf();
            return result;
        }

        if (fastEligible && !ackReady)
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