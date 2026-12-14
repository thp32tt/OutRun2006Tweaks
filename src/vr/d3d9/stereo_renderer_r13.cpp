// R13 hardening wrapper. The validated R9 renderer remains source-of-truth;
// cmake marks stereo_renderer.cpp HEADER_FILE_ONLY and compiles this TU.
//
// Review hardening added here keeps unsafe MRT/occlusion transitions single-
// execution: once such a main-backbuffer draw appears after stereo has started,
// the rest of that Present is rendered only into the already-seeded mono safety
// shadow and restored before Present. This avoids replaying side-effecting MRT
// or query draws while still producing a complete mono fallback.

#include "r13_bridge.hpp"
#include "stereo_renderer.cpp"
#include "../game/render_semantics.hpp"

namespace OutRunVRStereo
{
    struct R13GpuCompletionSnapshot
    {
        std::uint32_t completedFrameId[OutRunVR::RenderFrameRingSize]{};
    };

    namespace
    {
        SafetyHookInline R13ResetR9Hook{};
        SafetyHookInline R13ResolveDirectHook{};
        SafetyHookInline R13PresentR9Hook{};
        SafetyHookInline R13DrawPrimitiveR9Hook{};
        SafetyHookInline R13DrawIndexedPrimitiveR9Hook{};
        SafetyHookInline R13DrawPrimitiveUPR9Hook{};
        SafetyHookInline R13DrawIndexedPrimitiveUPR9Hook{};

        constexpr std::uint32_t R13InstallPending = 0;
        constexpr std::uint32_t R13InstallReady = 1;
        constexpr std::uint32_t R13InstallFailed = 2;
        std::atomic<std::uint32_t> R13InstallState{R13InstallPending};
        std::atomic<bool> R13OverlayReady{false};

        std::uint64_t R13SafeAckBackpressure = 0;
        bool R13FirstSafeAckBlockLogged = false;
        bool R13FirstAckMappingLogged = false;
        bool R13ForceMonoShadow = false;
        std::uint64_t R13UnsafeTransitionFrames = 0;
        bool R13FirstUnsafeTransitionLogged = false;
        std::uint64_t R13DrawTimeZeroDisparityDraws = 0;
        bool R13FirstDrawTimeZeroDisparityLogged = false;
        bool R13FirstDrawTimeStateReadFailureLogged = false;

        enum class R13EffectClass : std::uint8_t
        {
            Unknown,
            World,
            Flat
        };
        struct R13EffectSnapshot
        {
            R13EffectClass classification = R13EffectClass::Unknown;
            bool zKnown = false;
            bool zEnabled = false;
        };
        thread_local bool R13EffectOverrideActive = false;
        thread_local R13EffectSnapshot R13EffectOverride{};
        struct R13EffectOverrideScope
        {
            bool previousActive = false;
            R13EffectSnapshot previous{};
            explicit R13EffectOverrideScope(
                const R13EffectSnapshot& snapshot) noexcept
                : previousActive(R13EffectOverrideActive),
                  previous(R13EffectOverride)
            {
                R13EffectOverride = snapshot;
                R13EffectOverrideActive = true;
            }
            ~R13EffectOverrideScope()
            {
                R13EffectOverride = previous;
                R13EffectOverrideActive = previousActive;
            }
        };

        HANDLE R13AckMapping = nullptr;
        const OutRunVR::R13::DirectGpuAckState* R13AckState = nullptr;
        bool R13DirectCopyPathRejected = false;
        HRESULT R13DirectCopyRejectHr = D3D_OK;

        void R13ReleaseAckState() noexcept
        {
            if (R13AckState)
            {
                UnmapViewOfFile(R13AckState);
                R13AckState = nullptr;
            }
            if (R13AckMapping)
            {
                CloseHandle(R13AckMapping);
                R13AckMapping = nullptr;
            }
        }

        bool R13EnsureAckState() noexcept
        {
            if (R13AckState &&
                R13AckState->magic == OutRunVR::R13::DirectGpuAckMagic &&
                R13AckState->version == OutRunVR::R13::DirectGpuAckVersion &&
                R13AckState->structSize == sizeof(OutRunVR::R13::DirectGpuAckState))
                return true;

            R13ReleaseAckState();

            R13AckMapping = OpenFileMappingW(
                FILE_MAP_READ, FALSE, OutRunVR::R13::DirectGpuAckName);
            if (!R13AckMapping)
                return false;

            R13AckState = static_cast<const OutRunVR::R13::DirectGpuAckState*>(MapViewOfFile(
                R13AckMapping, FILE_MAP_READ, 0, 0,
                sizeof(OutRunVR::R13::DirectGpuAckState)));
            if (!R13AckState)
            {
                R13ReleaseAckState();
                return false;
            }

            if (R13AckState->magic != OutRunVR::R13::DirectGpuAckMagic ||
                R13AckState->version != OutRunVR::R13::DirectGpuAckVersion ||
                R13AckState->structSize != sizeof(OutRunVR::R13::DirectGpuAckState))
            {
                R13ReleaseAckState();
                return false;
            }

            if (!R13FirstAckMappingLogged)
            {
                R13FirstAckMappingLogged = true;
                spdlog::info(
                    "VR D3D9Ex R13: dedicated per-slot GPU-consumer ACK mapping opened; legacy pose reserved fields remain untouched");
            }
            return true;
        }

        enum class R13GpuCompletionReadResult : std::uint8_t
        {
            Unavailable,
            Ready,
            RetryAfterRebind
        };

        R13GpuCompletionReadResult R13ReadGpuCompletionSnapshot(
            R13GpuCompletionSnapshot& completed) noexcept
        {
            completed = {};
            if (!R13EnsureAckState())
                return R13GpuCompletionReadResult::Unavailable;

            for (int attempt = 0; attempt < 4; ++attempt)
            {
                const std::uint32_t before = R13AckState->sequence;
                if (before & 1u)
                    continue;
                MemoryBarrier();

                OutRunVR::R13::DirectGpuAckState snapshot{};
                std::memcpy(&snapshot, R13AckState, sizeof(snapshot));

                MemoryBarrier();
                const std::uint32_t after = R13AckState->sequence;
                if (before != after || (after & 1u))
                    continue;

                if (snapshot.magic != OutRunVR::R13::DirectGpuAckMagic ||
                    snapshot.version != OutRunVR::R13::DirectGpuAckVersion ||
                    snapshot.structSize != sizeof(snapshot))
                    return R13GpuCompletionReadResult::Unavailable;

                const std::uint32_t expectedHostPid =
                    SharedState ? SharedState->hostPid : 0;
                if (!snapshot.hostPid || !expectedHostPid)
                    return R13GpuCompletionReadResult::Unavailable;
                if (snapshot.hostPid != expectedHostPid)
                {
                    // The snapshot is stable but belongs to a different host
                    // process. Retire our read-only mapping so the bounded ACK
                    // owner can reopen exactly once against the current host.
                    R13ReleaseAckState();
                    return R13GpuCompletionReadResult::RetryAfterRebind;
                }

                if (snapshot.transportGeneration != DirectTransportGeneration ||
                    !RenderFrameRunGeneration ||
                    snapshot.reserved[
                        OutRunVR::R13::DirectGpuAckRunGenerationIndex] !=
                        RenderFrameRunGeneration ||
                    snapshot.reserved[
                        OutRunVR::R13::DirectGpuAckGamePidIndex] !=
                        GetCurrentProcessId())
                    return R13GpuCompletionReadResult::Unavailable;

                std::memcpy(
                    completed.completedFrameId,
                    snapshot.completedFrameId,
                    sizeof(completed.completedFrameId));
                return R13GpuCompletionReadResult::Ready;
            }
            return R13GpuCompletionReadResult::Unavailable;
        }

        bool R13ReadGpuCompletionSnapshotWithRebind(
            R13GpuCompletionSnapshot& completed) noexcept
        {
            const auto first = R13ReadGpuCompletionSnapshot(completed);
            if (first == R13GpuCompletionReadResult::Ready)
                return true;
            if (first != R13GpuCompletionReadResult::RetryAfterRebind)
                return false;

            // Only a stable snapshot from the wrong host retires the mapping.
            // Retry exactly that case once; generic seqlock/identity failures
            // stay fail-closed without repeating the whole-ring snapshot work.
            return R13ReadGpuCompletionSnapshot(completed) ==
                R13GpuCompletionReadResult::Ready;
        }

        bool R13SlotCompletionMatches(std::uint32_t completed, std::uint32_t frameId) noexcept
        {
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
            // This is a per-slot receipt, not a stream watermark. In particular,
            // an empty receipt (zero) is not "after" an ID near UINT32_MAX.
            return frameId != 0 && completed == frameId;
#else
            return FrameIdAtOrAfter(completed, frameId);
#endif
        }

#if defined(OUTRUN_VR_R26_HUD_COMPARE)
        bool R26SelectFrameDescriptor(std::uint32_t frameId, bool direct, bool inFlight,
            std::uint32_t& index) noexcept
        {
            if (direct)
            {
                // Keep one discoverable descriptor per physical slot. If the
                // preferred slot was busy, frameId modulo four names somebody
                // else's outstanding receipt, not this copy's destination.
                if (inFlight || !frameId || !DirectTransportResourcesReady ||
                    ActiveDirectTransportSlot >= DirectTransportSlots.size())
                    return false;
                const auto& slot = DirectTransportSlots[ActiveDirectTransportSlot];
                if (!slot.published || slot.producerPending || slot.frameId != frameId ||
                    !slot.leftHandle || !slot.rightHandle)
                    return false;
                index = ActiveDirectTransportSlot;
                return true;
            }
            if (!DirectTransportResourcesReady)
                return true;

            // A menu/mono or classic-capture marker must not evict the only
            // descriptor the host could use to stage or skip-ACK an image.
            const auto count = OutRunVR::RenderFrameRingSize;
            for (std::uint32_t n = 0; n < count; ++n)
            {
                const auto i = (index + n) % count;
                if (!DirectTransportSlots[i].published ||
                    !(RenderFrameRing->slots[i].flags & OutRunVR::RenderFrameDirectGpuTransport))
                {
                    index = i;
                    return true;
                }
            }

            // Only a saturated direct-to-classic transition reaches this
            // snapshot. Do not change texture ownership here: the R13 resolve
            // path remains solely responsible for releasing/reusing textures.
            R13GpuCompletionSnapshot ack{};
            if (!R13ReadGpuCompletionSnapshotWithRebind(ack))
                return false;
            for (std::uint32_t n = 0; n < count; ++n)
            {
                const auto i = (index + n) % count;
                const auto& slot = DirectTransportSlots[i];
                if (!slot.producerPending && R13SlotCompletionMatches(ack.completedFrameId[i], slot.frameId))
                {
                    index = i;
                    return true;
                }
            }
            return false;
        }
#endif

        bool ResolveDirectTransportR13(IDirect3DDevice9* device, std::uint32_t frameId)
        {
            if (!R13OverlayReady.load(std::memory_order_acquire))
            {
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
                return false;
#else
                return R13ResolveDirectHook.call<bool>(device, frameId);
#endif
            }

            if (!frameId)
                return false;
            if (R13DirectCopyPathRejected)
                return false;
            if (!EnsureDirectTransportResources(device) ||
                !BackBuffer || !RightEyeSurface)
                return false;

            const std::uint32_t preferred =
                (frameId - 1u) % OutRunVR::RenderFrameRingSize;
            std::uint32_t selected = OutRunVR::RenderFrameRingSize;
            bool ackBlocked = false;
            R13GpuCompletionSnapshot ackSnapshot{};
            bool ackSnapshotRead = false;
            bool ackSnapshotValid = false;

            // R38: the base producer can choose any free slot, so the safety
            // gate must validate the actual candidate slot rather than the old
            // frameId%ring slot. Only the dedicated host GPU-completion ACK can
            // release a published shared texture; the legacy global consumed
            // frame id is deliberately ignored here.
            for (std::uint32_t offset = 0;
                 offset < OutRunVR::RenderFrameRingSize; ++offset)
            {
                const std::uint32_t index =
                    (preferred + offset) % OutRunVR::RenderFrameRingSize;
                auto& slot = DirectTransportSlots[index];

                // A published slot still belongs to the consumer until its
                // exact per-slot GPU-completion ACK. Test that ownership first:
                // polling the producer EVENT while the host is behind causes
                // needless D3D9 GetData calls on each Present ring scan.
                const bool publicationNeedsAck =
                    slot.published && slot.frameId != 0;
                if (publicationNeedsAck)
                {
                    if (!ackSnapshotRead)
                    {
                        ackSnapshotValid =
                            R13ReadGpuCompletionSnapshotWithRebind(ackSnapshot);
                        ackSnapshotRead = true;
                    }

                    const std::uint32_t gpuCompleted = ackSnapshotValid
                        ? ackSnapshot.completedFrameId[index] : 0;
                    if (!ackSnapshotValid ||
                        !R13SlotCompletionMatches(gpuCompleted, slot.frameId))
                    {
                        ackBlocked = true;
                        continue;
                    }
                }

                // ACK alone never frees a published slot. A producer EVENT
                // left pending after Present must also report S_OK; S_FALSE
                // and hard errors preserve quarantine even with a valid ACK.
                if (slot.producerPending)
                {
                    const HRESULT ready =
                        slot.fence ? slot.fence->GetData(nullptr, 0, 0) : E_FAIL;
                    if (ready == S_OK)
                    {
                        slot.producerPending = false;
                        slot.pendingFrameId = 0;
                        // An unpublished timed-out frame was never visible to
                        // the host and therefore needs no consumer ACK.
                        if (!slot.published)
                            slot.frameId = 0;
                    }
                    else if (ready == S_FALSE)
                    {
                        continue;
                    }
                    else
                    {
                        R13DirectCopyPathRejected = true;
                        R13DirectCopyRejectHr = ready;
                        spdlog::warn(
                            "VR R13 D3D9Ex: producer EVENT query failed hr=0x{:08X}; DirectGPU fallback copy path quarantined until ResetEx",
                            static_cast<unsigned>(R13DirectCopyRejectHr));
                        return false;
                    }
                }

                // Retire the old publication only after both proofs. The
                // selected shared surface cannot be overwritten otherwise.
                if (publicationNeedsAck)
                {
                    slot.frameId = 0;
                    slot.published = false;
                }

                selected = index;
                break;
            }

            if (selected >= OutRunVR::RenderFrameRingSize)
            {
                ++R13SafeAckBackpressure;
                ++DirectTransportRingBackpressure;
                if (ackBlocked && !R13FirstSafeAckBlockLogged)
                {
                    R13FirstSafeAckBlockLogged = true;
                    spdlog::info(
                        "VR D3D9Ex R38: per-slot GPU-completion ACK aware free-slot scan ACTIVE; published shared eyes remain immutable until the exact host EVENT fence completes");
                }
                return false;
            }

            auto& slot = DirectTransportSlots[selected];
            {
                InternalPassScope guard;
                const HRESULT leftCopy = StretchDirectEye(
                    device, BackBuffer, slot.leftSurface);
                const HRESULT rightCopy = SUCCEEDED(leftCopy)
                    ? StretchDirectEye(device, RightEyeSurface, slot.rightSurface)
                    : leftCopy;
                if (FAILED(leftCopy) || FAILED(rightCopy))
                {
                    // A partial shared-eye copy can already be queued without
                    // an EVENT proving completion. Do not recycle this ring
                    // until ResetEx tears down the fallback transport resources.
                    R13DirectCopyPathRejected = true;
                    R13DirectCopyRejectHr = FAILED(leftCopy)
                        ? leftCopy : rightCopy;
                    spdlog::warn(
                        "VR R13 D3D9Ex: shared-eye copy failed hr=0x{:08X}; DirectGPU fallback copy path quarantined until ResetEx",
                        static_cast<unsigned>(R13DirectCopyRejectHr));
                    return false;
                }

                const HRESULT issueHr = slot.fence->Issue(D3DISSUE_END);
                if (FAILED(issueHr))
                {
                    // Copies are already queued, so failure to arm the EVENT
                    // removes the only proof that the slot can be overwritten.
                    R13DirectCopyPathRejected = true;
                    R13DirectCopyRejectHr = issueHr;
                    spdlog::warn(
                        "VR R13 D3D9Ex: producer EVENT Issue failed hr=0x{:08X}; DirectGPU fallback copy path quarantined until ResetEx",
                        static_cast<unsigned>(R13DirectCopyRejectHr));
                    return false;
                }
            }

            slot.producerPending = true;
            slot.pendingFrameId = frameId;
            slot.frameId = frameId;
            slot.published = false;
            ActiveDirectTransportSlot = selected;
            return true;
        }

        void R13ResetCommonPre(IDirect3DDevice9*)
        {
            R13ForceMonoShadow = false;
            R13DirectCopyPathRejected = false;
            R13DirectCopyRejectHr = D3D_OK;
            R9ReleaseMonoResources();
            R9ReleaseDepthIdentity();
            R9StereoSeeded = false;
            R9MonoSeeded = false;
            R9MonoBackupGap = false;
            R9ExpectMainDepthAfterReset = true;
            R9FirstFailureEpoch = 0;

            OutRunVRRenderer::NotifyGameReset();
            // The dedicated host ACK mapping is transport-run state, not a
            // process-lifetime cache. Drop our view/handle at ResetEx so a
            // recreated host/generation is observed through a fresh named
            // mapping instead of keeping the previous mapping object alive.
            R13ReleaseAckState();
            ReleaseStereoResources();
            AuxRenderTargetActive = {};
            ActiveOcclusionQueries.store(0, std::memory_order_release);
            CurrentVertexShaderIdentity.store(0, std::memory_order_release);
            VertexShaderSerial.store(0, std::memory_order_release);
            LastStereoWanted = false;
            RightStencilSynchronized = true;
            FramePoseMismatchLogged = false;
            FirstMainDepthReuseLogged = false;
            FirstMainClearLogged = false;
            FirstDepthBootstrapLogged = false;
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
            // The compat ResetEx owner bypasses both R9 and R7 Reset.
            // Restarting epochs at 1 can otherwise reuse a previous device's
            // eye/head decision after even one or more passive Presents.
            QuestNativePairLatch = {};
            FrameHadDuplicatedDraw = false;
            FrameHadWorldStereo = false;
            FrameRightDrawFailed = false;
            FrameStereoPoseSequence = 0;
            // Require a verified direct submission before dropping mono again.
            R9MonoElisionArmed = false;
            R9MonoElisionFailureStreak = 0;
#endif
            PresentEpoch = 1;
            LastMainDepthClearEpoch = 0;
            LastMainDepthClearFlags = 0;
            LastMainDepthClearZ = 1.0f;
            LastMainDepthClearStencil = 0;
            LastMainDepthClearDesc = {};
            LastBeginSceneCountAtPresent = OutRunVRRenderer::GetBeginSceneCallCount();
            FrameStereoIncomplete = false;
            FrameFailureReason = OutRunVR::StereoFailureNone;
            FrameStereoMetadata = {};
            PublishStereoState(OutRunVR::StereoDisabled, false, 0, 0);
            PublishRenderFrame(OutRunVR::StereoDisabled, 0, 0, 0,
                OutRunVR::StereoFailureNone, nullptr);
        }

        HRESULT __stdcall ResetDestR13(IDirect3DDevice9* device,
            D3DPRESENT_PARAMETERS* params)
        {
            if (!R13OverlayReady.load(std::memory_order_acquire))
                return R13ResetR9Hook.stdcall<HRESULT>(device, params);

#if defined(OUTRUN_VR_SAFE_DRAW_COMPARE) || \
    defined(OUTRUN_VR_R26_HUD_COMPARE) || \
    defined(OUTRUN_VR_R29_R28_CLASSIFICATION_COMPARE)
            // R33 is absent in comparison builds. Reset invalidates the
            // original SpriteNode ring even if no normal Present ran.
            if (IsGameDevice(device))
                OutRunVR::GameSemantic::EndSpriteQueueFrame(true);
#endif

            if (!IsGameDevice(device) ||
                !OutRunVRD3D9ExUpgradeR13::IsCompatDevice(device))
                return R13ResetR9Hook.stdcall<HRESULT>(device, params);

            OutRunVRD3D9ExUpgradeR13::DisarmLegacyResetHook();
            R13ResetCommonPre(device);

            HRESULT hr = D3DERR_INVALIDCALL;
            if (!OutRunVRD3D9ExUpgradeR13::ResetCompatDevice(device, params, hr))
            {
                spdlog::error(
                    "VR D3D9Ex R13: compat device lost ResetEx ownership unexpectedly; refusing competing Reset chain");
                return D3DERR_INVALIDCALL;
            }

            if (SUCCEEDED(hr))
            {
                EnsureStereoResources(device);
                if (TrackedDepthStencil)
                {
                    R9CaptureMainDepth(TrackedDepthStencil, "r13-resetex-complete");
                    R9ExpectMainDepthAfterReset = false;
                }
            }
            return hr;
        }

        template <typename DrawCall>
        HRESULT R13DrawMonoShadowOnce(IDirect3DDevice9* device,
            DrawCall&& actualDraw, const char* site)
        {
            IDirect3DSurface9* savedRt = nullptr;
            IDirect3DSurface9* savedDepth = nullptr;
            D3DVIEWPORT9 savedViewport{};
            if (!R9BindMonoTarget(device, savedRt, savedDepth, savedViewport))
            {
                R9MonoBackupGap = true;
                R9Poison(OutRunVR::StereoFailureResourceUnavailable, site);
                return actualDraw();
            }

            const bool mayWriteDepth = LeftDrawMayWriteDepth(device);
            const bool mayWriteStencil = LeftDrawMayWriteStencil(device);
            const HRESULT drawHr = actualDraw();
            const bool restoreOk =
                R9RestoreGameTarget(device, savedRt, savedDepth, savedViewport);

            if (FAILED(drawHr))
            {
                ++R9MonoBackupDrawFailures;
                R9MonoBackupGap = true;
                R9Poison(OutRunVR::StereoFailureLeftDrawFailed, site, drawHr);
                return drawHr;
            }
            if (!restoreOk)
            {
                ++R9MonoBackupDrawFailures;
                R9MonoBackupGap = true;
                R9Poison(OutRunVR::StereoFailureRestoreFailed, site, E_FAIL);
                return E_FAIL;
            }

            ++R9MonoBackupDraws;
            if (mayWriteDepth || mayWriteStencil)
                ++R9MonoDepthContentSerial;
            return drawHr;
        }

        R13EffectSnapshot R13CaptureDrawTimeEffect(
            IDirect3DDevice9* device) noexcept
        {
            if (R13EffectOverrideActive)
                return R13EffectOverride;
            R13EffectSnapshot snapshot{};
            if (!device)
                return snapshot;

            DWORD alphaBlend = FALSE;
            DWORD alphaTest = FALSE;
            DWORD zWrite = TRUE;
            DWORD zEnable = D3DZB_TRUE;
            DWORD cullMode = D3DCULL_CCW;
            if (!ReadTrackedRenderState(device, D3DRS_ALPHABLENDENABLE, alphaBlend) ||
                !ReadTrackedRenderState(device, D3DRS_ALPHATESTENABLE, alphaTest) ||
                !ReadTrackedRenderState(device, D3DRS_ZWRITEENABLE, zWrite) ||
                !ReadTrackedRenderState(device, D3DRS_ZENABLE, zEnable) ||
                !ReadTrackedRenderState(device, D3DRS_CULLMODE, cullMode))
            {
                if (!R13FirstDrawTimeStateReadFailureLogged)
                {
                    R13FirstDrawTimeStateReadFailureLogged = true;
                    spdlog::warn(
                        "VR R13 effect policy: draw-time render-state snapshot unavailable; failing closed to zero-disparity");
                }
                return snapshot;
            }

            snapshot.zKnown = true;
            snapshot.zEnabled = zEnable != D3DZB_FALSE;
            const auto policy = OutRunVR::PassPolicy::ClassifyEffectStereo(
                alphaBlend != FALSE,
                alphaTest != FALSE,
                zWrite != FALSE,
                snapshot.zEnabled,
                cullMode == D3DCULL_NONE);
            snapshot.classification =
                OutRunVR::PassPolicy::AllowsEffectWorldStereo(policy)
                ? R13EffectClass::World : R13EffectClass::Flat;
            return snapshot;
        }

        bool R13DrawTimeFragileEffectNeedsZeroDisparity(
            IDirect3DDevice9* device) noexcept
        {
            return R13CaptureDrawTimeEffect(device).classification !=
                R13EffectClass::World;
        }

        template <typename LegacyDraw>
        HRESULT R13RunLegacyDrawWithDrawTimeEffectPolicy(
            IDirect3DDevice9* device, bool stereoActive,
            LegacyDraw&& legacyDraw) noexcept
        {
            if (!stereoActive ||
                !R13DrawTimeFragileEffectNeedsZeroDisparity(device))
                return legacyDraw();

            // BuildEyeConstants treats a zero shader identity as NonWorld and
            // therefore replays the draw to both eyes with the untouched stock
            // WVP. Temporarily mask only this draw. Restore the identity only if
            // no nested SetVertexShader changed it while the draw was executing.
            const std::uintptr_t savedIdentity =
                CurrentVertexShaderIdentity.exchange(0, std::memory_order_acq_rel);
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
            const OutRunVR::FieldSky::FlatProbe::MaskScope observeMask(
                OutRunVR::FieldSky::StartTrace.Active(), savedIdentity != 0);
#endif
            const HRESULT hr = legacyDraw();
            if (savedIdentity != 0)
            {
                std::uintptr_t expected = 0;
                CurrentVertexShaderIdentity.compare_exchange_strong(
                    expected, savedIdentity,
                    std::memory_order_acq_rel, std::memory_order_acquire);
            }

            ++R13DrawTimeZeroDisparityDraws;
            if (!R13FirstDrawTimeZeroDisparityLogged)
            {
                R13FirstDrawTimeZeroDisparityLogged = true;
                spdlog::info(
                    "VR R13 effect policy: draw-time alpha/billboard/shadow state confirmed; current draw duplicated zero-disparity with stock WVP");
            }
            return hr;
        }

        template <typename ActualDraw, typename LegacyDraw>
        HRESULT R13GuardedDraw(IDirect3DDevice9* device,
            ActualDraw&& actualDraw, LegacyDraw&& legacyDraw, const char* site)
        {
            if (!R13OverlayReady.load(std::memory_order_acquire))
                return legacyDraw();

            const bool gameDevice = IsGameDevice(device);
            const bool internalStereo = InternalStereoPass;
            if (!gameDevice || internalStereo)
                return legacyDraw();

            const bool mainTarget = TargetIsBackBuffer();
            if (!mainTarget)
                return legacyDraw();

            const bool unsafeMrt = AnyAuxRenderTargetActive();
            const bool unsafeOcclusion =
                ActiveOcclusionQueries.load(std::memory_order_acquire) > 0 ||
                OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire);
            const bool stereoWanted = StereoWanted();
            const auto replayPolicy = OutRunVR::PassPolicy::ClassifyDrawReplay(
                gameDevice, internalStereo, mainTarget, R13ForceMonoShadow,
                stereoWanted, R9StereoSeeded, unsafeMrt, unsafeOcclusion);

            if (replayPolicy == OutRunVR::PassPolicy::DrawReplayPolicy::Legacy)
            {
                return R13RunLegacyDrawWithDrawTimeEffectPolicy(
                    device, stereoWanted && R9StereoSeeded,
                    std::forward<LegacyDraw>(legacyDraw));
            }
            if (replayPolicy == OutRunVR::PassPolicy::DrawReplayPolicy::ForcedMonoShadow)
                return R13DrawMonoShadowOnce(device, actualDraw, site);

            // UnsafeSingleExecution is the fail-closed class: MRT/query side
            // effects must execute only once even if stereo had already begun.
            const auto reason = unsafeMrt
                ? OutRunVR::StereoFailureMrtActive
                : OutRunVR::StereoFailureOcclusionQueryActive;
            R9Poison(reason, site);
            ++R13UnsafeTransitionFrames;

            if (R9MonoSeeded && !R9MonoBackupGap &&
                R9CurrentDepthCanMirror())
            {
                R13ForceMonoShadow = true;
                if (!R13FirstUnsafeTransitionLogged)
                {
                    R13FirstUnsafeTransitionLogged = true;
                    spdlog::info(
                        "VR R13 pass policy: unsafe MRT/occlusion classified single-execution; remainder of Present uses mono shadow without duplicated side effects");
                }
                return R13DrawMonoShadowOnce(device, actualDraw, site);
            }

            // If the independent mono history is unavailable, do not replay a
            // side-effecting draw. Continue the real target once and mark the
            // shadow unusable for Present restoration.
            R9MonoBackupGap = true;
            return actualDraw();
        }

        HRESULT __stdcall DrawPrimitiveDestR13(IDirect3DDevice9* device,
            D3DPRIMITIVETYPE type, UINT startVertex, UINT primitiveCount)
        {
            auto actual = [&]() {
                return DrawPrimitiveHook.stdcall<HRESULT>(
                    device, type, startVertex, primitiveCount);
            };
            auto legacy = [&]() {
                return R13DrawPrimitiveR9Hook.stdcall<HRESULT>(
                    device, type, startVertex, primitiveCount);
            };
            return R13GuardedDraw(device, actual, legacy, "R13/DrawPrimitive");
        }

        HRESULT __stdcall DrawIndexedPrimitiveDestR13(IDirect3DDevice9* device,
            D3DPRIMITIVETYPE type, INT baseVertexIndex, UINT minVertexIndex,
            UINT numVertices, UINT startIndex, UINT primitiveCount)
        {
            auto actual = [&]() {
                return DrawIndexedPrimitiveHook.stdcall<HRESULT>(device, type,
                    baseVertexIndex, minVertexIndex, numVertices, startIndex,
                    primitiveCount);
            };
            auto legacy = [&]() {
                return R13DrawIndexedPrimitiveR9Hook.stdcall<HRESULT>(device, type,
                    baseVertexIndex, minVertexIndex, numVertices, startIndex,
                    primitiveCount);
            };
            return R13GuardedDraw(
                device, actual, legacy, "R13/DrawIndexedPrimitive");
        }

        HRESULT __stdcall DrawPrimitiveUPDestR13(IDirect3DDevice9* device,
            D3DPRIMITIVETYPE type, UINT primitiveCount, const void* data, UINT stride)
        {
            auto actual = [&]() {
                return DrawPrimitiveUPHook.stdcall<HRESULT>(
                    device, type, primitiveCount, data, stride);
            };
            auto legacy = [&]() {
                return R13DrawPrimitiveUPR9Hook.stdcall<HRESULT>(
                    device, type, primitiveCount, data, stride);
            };
            return R13GuardedDraw(device, actual, legacy, "R13/DrawPrimitiveUP");
        }

        HRESULT __stdcall DrawIndexedPrimitiveUPDestR13(IDirect3DDevice9* device,
            D3DPRIMITIVETYPE type, UINT minVertexIndex, UINT numVertices,
            UINT primitiveCount, const void* indexData, D3DFORMAT indexFormat,
            const void* vertexData, UINT stride)
        {
            auto actual = [&]() {
                return DrawIndexedPrimitiveUPHook.stdcall<HRESULT>(device, type,
                    minVertexIndex, numVertices, primitiveCount, indexData,
                    indexFormat, vertexData, stride);
            };
            auto legacy = [&]() {
                return R13DrawIndexedPrimitiveUPR9Hook.stdcall<HRESULT>(device, type,
                    minVertexIndex, numVertices, primitiveCount, indexData,
                    indexFormat, vertexData, stride);
            };
            return R13GuardedDraw(
                device, actual, legacy, "R13/DrawIndexedPrimitiveUP");
        }

        HRESULT __stdcall PresentDestR13(IDirect3DDevice9* device,
            const RECT* sourceRect, const RECT* destRect,
            HWND destWindowOverride, const RGNDATA* dirtyRegion)
        {
            if (!R13OverlayReady.load(std::memory_order_acquire))
                return R13PresentR9Hook.stdcall<HRESULT>(device,
                    sourceRect, destRect, destWindowOverride, dirtyRegion);

            const HRESULT hr = R13PresentR9Hook.stdcall<HRESULT>(device,
                sourceRect, destRect, destWindowOverride, dirtyRegion);
            if (IsGameDevice(device))
            {
                R13ForceMonoShadow = false;
#if defined(OUTRUN_VR_SAFE_DRAW_COMPARE) || \
    defined(OUTRUN_VR_R26_HUD_COMPARE) || \
    defined(OUTRUN_VR_R29_R28_CLASSIFICATION_COMPARE)
                // No R33 in R26_SAFE/C1/C2: retire old tags only after
                // the lower original Present has completed.
                OutRunVR::GameSemantic::EndSpriteQueueFrame();
#endif
            }
            return hr;
        }

        void R13RollbackOverlayHooks() noexcept
        {
            R13OverlayReady.store(false, std::memory_order_release);
            OutRunVR::RetirePublishedHook(R13ResetR9Hook);
            OutRunVR::RetirePublishedHook(R13ResolveDirectHook);
            OutRunVR::RetirePublishedHook(R13PresentR9Hook);
            OutRunVR::RetirePublishedHook(R13DrawPrimitiveR9Hook);
            OutRunVR::RetirePublishedHook(R13DrawIndexedPrimitiveR9Hook);
            OutRunVR::RetirePublishedHook(R13DrawPrimitiveUPR9Hook);
            OutRunVR::RetirePublishedHook(R13DrawIndexedPrimitiveUPR9Hook);
            R13InstallState.store(R13InstallFailed, std::memory_order_release);
        }

        bool R13EnableOverlayHooks()
        {
            if (!R13ResetR9Hook.enable()) return false;
            if (!R13ResolveDirectHook.enable()) return false;
            if (!R13PresentR9Hook.enable()) return false;
            if (!R13DrawPrimitiveR9Hook.enable()) return false;
            if (!R13DrawIndexedPrimitiveR9Hook.enable()) return false;
            if (!R13DrawPrimitiveUPR9Hook.enable()) return false;
            if (!R13DrawIndexedPrimitiveUPR9Hook.enable()) return false;
            return true;
        }

        DWORD WINAPI R13StereoInstallThread(void*) noexcept try
        {
            R13OverlayReady.store(false, std::memory_order_release);
            R13InstallState.store(R13InstallPending, std::memory_order_release);
            for (int attempt = 0; attempt < 4800; ++attempt)
            {
                const std::uint32_t r9State = R9InstallState.load(std::memory_order_acquire);
                if (r9State == R9InstallFailed)
                {
                    R13OverlayReady.store(false, std::memory_order_release);
                    R13InstallState.store(R13InstallFailed, std::memory_order_release);
                    spdlog::error(
                        "VR R13: R9 callback transaction failed; hardening overlay not installed");
                    return 0;
                }
                if (r9State == R9InstallReady)
                {
                    constexpr auto disabled = safetyhook::InlineHook::StartDisabled;
                    R13ResetR9Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&ResetDestR9), ResetDestR13, disabled);
                    R13ResolveDirectHook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&ResolveDirectTransport),
                        ResolveDirectTransportR13, disabled);
                    R13PresentR9Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&PresentDestR9), PresentDestR13, disabled);
                    R13DrawPrimitiveR9Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawPrimitiveDestR9),
                        DrawPrimitiveDestR13, disabled);
                    R13DrawIndexedPrimitiveR9Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawIndexedPrimitiveDestR9),
                        DrawIndexedPrimitiveDestR13, disabled);
                    R13DrawPrimitiveUPR9Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawPrimitiveUPDestR9),
                        DrawPrimitiveUPDestR13, disabled);
                    R13DrawIndexedPrimitiveUPR9Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawIndexedPrimitiveUPDestR9),
                        DrawIndexedPrimitiveUPDestR13, disabled);

                    const bool created =
                        R13ResetR9Hook && R13ResolveDirectHook &&
                        R13PresentR9Hook && R13DrawPrimitiveR9Hook &&
                        R13DrawIndexedPrimitiveR9Hook && R13DrawPrimitiveUPR9Hook &&
                        R13DrawIndexedPrimitiveUPR9Hook;
                    const bool enabled = created && R13EnableOverlayHooks();

                    if (enabled)
                    {
                        R13OverlayReady.store(true, std::memory_order_release);
                        R13InstallState.store(R13InstallReady, std::memory_order_release);
                        spdlog::info(
                            "VR R13: stereo hardening ACTIVE; disabled-first transactional hooks=READY + atomic R7/R9 install handoff + draw-time fragile-effect validation + single ResetEx owner + GPU-completion direct-ring backpressure + single-execution MRT/occlusion fallback");
                    }
                    else
                    {
                        R13RollbackOverlayHooks();
                        spdlog::error(
                            "VR R13: overlay hook create/enable transaction was partial; all R13 overlay hooks rolled back immediately");
                    }
                    return 0;
                }
                Sleep(25);
            }

            R13OverlayReady.store(false, std::memory_order_release);
            R13InstallState.store(R13InstallFailed, std::memory_order_release);
            spdlog::warn(
                "VR R13: R9 transactional install did not become ready; hardening overlay not installed");
            return 0;
        }
        catch (...)
        {
            if (!R13OverlayReady.load(std::memory_order_acquire))
            {
                R13RollbackOverlayHooks();
            }
            return 0;
        }

        class VRStereoR13HardeningHook final : public Hook
        {
        public:
            std::string_view description() override
            {
                return "OpenXRVRStereoR13Hardening";
            }
            bool validate() override { return true; }
            bool apply() override
            {
                R13OverlayReady.store(false, std::memory_order_release);
                HANDLE thread = CreateThread(
                    nullptr, 0, R13StereoInstallThread, nullptr, 0, nullptr);
                if (!thread)
                {
                    R13InstallState.store(R13InstallFailed, std::memory_order_release);
                    return false;
                }
                CloseHandle(thread);
                return true;
            }
            static VRStereoR13HardeningHook instance;
        };

        VRStereoR13HardeningHook VRStereoR13HardeningHook::instance;
    }

    enum class R13InstallStatusValue : std::uint8_t
    {
        Pending,
        Ready,
        Failed
    };

    inline R13InstallStatusValue R13InstallStatus() noexcept
    {
        switch (R13InstallState.load(std::memory_order_acquire))
        {
        case R13InstallPending: return R13InstallStatusValue::Pending;
        case R13InstallReady: return R13InstallStatusValue::Ready;
        case R13InstallFailed: return R13InstallStatusValue::Failed;
        default: return R13InstallStatusValue::Failed;
        }
    }

    inline bool R13OverlayReadyForTransport() noexcept
    {
        return R13OverlayReady.load(std::memory_order_acquire);
    }

    inline bool R13TryGetGpuCompletionSnapshot(
        R13GpuCompletionSnapshot& completed) noexcept
    {
        return R13ReadGpuCompletionSnapshotWithRebind(completed);
    }

    inline void R13NoteSafeAckBackpressure() noexcept
    {
        ++R13SafeAckBackpressure;
    }

    PoseInjectionSnapshot CurrentPoseInjectionSnapshot() noexcept
    {
        // Sample all mutable D3D9 pass signals exactly once. The legacy invariant is
        // intentionally calculated from the raw signals rather than from the
        // enum result, so the checked classifier can catch future policy drift
        // without observing two different moments of D3D9 state.
        const bool internalStereo = InternalStereoPass;
        const bool mainBackbuffer = TargetIsBackBuffer();
        const bool auxiliaryRenderTargetActive = AnyAuxRenderTargetActive();

        PoseInjectionSnapshot snapshot{};
        snapshot.policy = OutRunVR::PassPolicy::ClassifyPoseInjection(
            internalStereo, mainBackbuffer, auxiliaryRenderTargetActive);
        snapshot.legacyMainBackbufferInvariant =
            !internalStereo && mainBackbuffer && !auxiliaryRenderTargetActive;
        return snapshot;
    }

    OutRunVR::PassPolicy::PoseInjectionPolicy CurrentPoseInjectionPolicy() noexcept
    {
        return CurrentPoseInjectionSnapshot().policy;
    }

    bool IsMainBackbufferPoseInjectionPass() noexcept
    {
        return CurrentPoseInjectionSnapshot().legacyMainBackbufferInvariant;
    }
}
