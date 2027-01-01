// R23 renderer eligibility overlay. The R13 semantic classifier remains the
// normal path; this wrapper prevents head-tracked WVP injection and render-time
// culling-camera override until the common game-side baseline gate is eligible.
//
// R27 narrows R13's old alpha-state heuristic: a c64 upload that is already
// proven to be the main-backbuffer perspective world path is allowed to reach
// the authoritative WVP verifier regardless of alpha/cull state. Confirmed
// orthographic UI and auxiliary passes still stay stock. R27 also publishes F10
// to the host from every game BeginScene, including menus/theater mode.
//
// R28 keeps a stock-game shadow of c64..c67 so partial constant uploads cannot
// strand the device with a mixture of old head-patched rows and new stock rows.
// Perspective-world partial writes are rebuilt as one verified full WVP upload;
// non-world partial writes restore one coherent stock c64..c67 block.
//
// Recovery uses a separate pose-warmup phase. During that phase BeginScene may
// latch a fresh host pose for the upcoming authoritative clear, but the stock
// camera and stock c64 values remain on screen. The x86 recovery coordinator can
// then open stereo at a safe full clear without reusing the previous frame pose.

#include "../runtime_eligibility.hpp"
#include "../ipc/recenter_request.hpp"
#include "outrun_renderer_r13.cpp"

namespace OutRunVRRenderer
{
    namespace
    {
        SafetyHookInline R23BeginSceneEligibilityHook{};
        SafetyHookInline R23WvpEligibilityHook{};
        std::atomic<bool> R23WvpEligibilityReady{ false };
        std::atomic<bool> R23RenderThreadCleanupRequested{ true };
        std::atomic<OutRunVR::RuntimeEligibility::InstallState> R23RendererInstallState{
            OutRunVR::RuntimeEligibility::InstallState::Pending };
        std::uint64_t R23EligibilityBypasses = 0;
        std::uint64_t R23CullingEligibilityBypasses = 0;
        std::uint64_t R23WarmupPosePreserves = 0;
        std::uint64_t R27PerspectiveEffectWorldUploads = 0;
        bool R23FirstEligibilityBypassLogged = false;
        bool R23FirstCullingEligibilityBypassLogged = false;
        bool R23FirstWarmupPoseLogged = false;
        bool R27FirstPerspectiveEffectWorldLogged = false;
        bool R27HostRecenterWasDown = false;

        float R28RawWvp[16]{};
        std::uint32_t R28RawWvpMask = 0;
        float R28VerifiedProjection[16]{};
        std::uint32_t R28VerifiedProjectionGeneration = 0;
        std::uint32_t R28VerifiedProjectionPoseSequence = 0;
        bool R28VerifiedProjectionValid = false;
        std::uint64_t R28PartialWorldRebuilds = 0;
        std::uint64_t R28PartialStockRestores = 0;
        std::uint64_t R28PartialShadowMisses = 0;
        bool R28FirstPartialWorldLogged = false;
        bool R28FirstPartialStockLogged = false;
        bool R28FirstPartialMissLogged = false;

        struct R23EarlyRendererFailClosed
        {
            R23EarlyRendererFailClosed() noexcept
            {
                RendererInjectionAllowed.store(false, std::memory_order_release);
                R23RenderThreadCleanupRequested.store(true, std::memory_order_release);
            }
        };
        R23EarlyRendererFailClosed R23EarlyRendererFailClosedState{};

        void R28InvalidateProjectionSnapshot() noexcept
        {
            R28VerifiedProjectionValid = false;
            R28VerifiedProjectionGeneration = 0;
            R28VerifiedProjectionPoseSequence = 0;
        }

        void R28TrackRawWvpWrite(UINT startRegister, const float* constantData,
            UINT vector4fCount) noexcept
        {
            if (!constantData || vector4fCount == 0 || vector4fCount > 256)
                return;
            const std::uint64_t first = startRegister;
            const std::uint64_t last = first + vector4fCount;
            // An overlapping contiguous float4 register upload can seed
            // the raw c64..c67 shadow with ONE memcpy. Shader-heavy world
            // draws commonly write all four registers together; avoid four
            // independent comparisons/copies while preserving partial rows.
            const std::uint64_t wvpFirst = OutRunWvpRegister;
            const std::uint64_t wvpLast =
                wvpFirst + OutRunWvpRegisterCount;
            const std::uint64_t overlapFirst =
                first > wvpFirst ? first : wvpFirst;
            const std::uint64_t overlapLast =
                last < wvpLast ? last : wvpLast;
            if (overlapFirst >= overlapLast)
                return;
            const UINT sourceOffset =
                static_cast<UINT>(overlapFirst - first);
            const UINT destOffset =
                static_cast<UINT>(overlapFirst - wvpFirst);
            const UINT rowCount =
                static_cast<UINT>(overlapLast - overlapFirst);
            std::memcpy(R28RawWvp + destOffset * 4,
                constantData + sourceOffset * 4,
                static_cast<std::size_t>(rowCount) * 4 * sizeof(float));
            R28RawWvpMask |= ((1u << rowCount) - 1u) << destOffset;
        }

        bool R28RawWvpComplete() noexcept
        {
            return (R28RawWvpMask & 0x0Fu) == 0x0Fu;
        }

#if defined(OUTRUN_VR_R26_HUD_COMPARE)
        // Render-thread only. The normal R26+HUD build uses R23 directly,
        // without R29's separate row generation/eligibility wrapper.
        IDirect3DDevice9* R28StockDevice = nullptr; // identity only
        std::uint64_t R28StockSerial = 0;
        unsigned R28StockDepth = 0;

        void R28RetireStockRows() noexcept
        {
            ++R28StockSerial;
            R28StockDevice = nullptr;
            R28RawWvpMask = 0;
            R28InvalidateProjectionSnapshot();
        }

        struct R28StockWrite
        {
            IDirect3DDevice9* device;
            std::uint64_t serial = 0;

            explicit R28StockWrite(IDirect3DDevice9* candidate) noexcept : device(candidate)
            {
                if (!device) return;
                // A nested hook cannot infer whether its caller's native
                // write has already taken effect. Require new proof of every
                // row and keep a stale outer return from issuing another call.
                ++R28StockDepth;
                if (R28StockDepth > 1 || device != R28StockDevice)
                    R28RetireStockRows();
                R28StockDevice = device;
                serial = ++R28StockSerial;
                R28InvalidateProjectionSnapshot();
            }
            ~R28StockWrite() noexcept
            {
                if (!device) return;
                --R28StockDepth;
                // Nested writes can occur before OR after the outer native
                // update. Neither snapshot then proves the final device rows.
                if (serial != R28StockSerial || device != R28StockDevice)
                    R28RetireStockRows();
            }
            R28StockWrite(const R28StockWrite&) = delete;
            R28StockWrite& operator=(const R28StockWrite&) = delete;

            bool Current() const noexcept
            {
                return device && serial == R28StockSerial &&
                    device == R28StockDevice && IsGameDevice(device);
            }
        };
#endif

        void R28CaptureVerifiedProjection() noexcept
        {
            float verified[16]{};
            std::uint32_t generation = 0;
            std::uint32_t poseSequence = 0;
            std::uintptr_t shaderIdentity = 0;
            std::uint64_t shaderSerial = 0;
            float projection[16]{};
            if (!GetLastVerifiedWvp(verified, generation, poseSequence,
                    shaderIdentity, shaderSerial) ||
                !GetRendererBaseProjection(projection))
            {
                R28InvalidateProjectionSnapshot();
                return;
            }
            std::memcpy(R28VerifiedProjection, projection,
                sizeof(R28VerifiedProjection));
            R28VerifiedProjectionGeneration = generation;
            R28VerifiedProjectionPoseSequence = poseSequence;
            R28VerifiedProjectionValid = true;
        }

        HRESULT R28RestoreStockWvp(IDirect3DDevice9* device) noexcept
        {
            InvalidateVerifiedWvp();
            R28InvalidateProjectionSnapshot();
            // A reentrant game write must not mutate a live native argument.
            float rows[16];
            std::memcpy(rows, R28RawWvp, sizeof(rows));
            return SetVertexShaderConstantFHook.stdcall<HRESULT>(
                device, OutRunWvpRegister, rows, OutRunWvpRegisterCount);
        }

        void R23DropIneligibleLatchedPoseOnRenderThread() noexcept
        {
            RestoreCullingCamera();
            LatchedHeadInverseValid = false;
            LatchedStereo = {};
            LatchedPoseSequence = 0;
            FrameTelemetryFlags &= ~OutRunVR::ClientCullingCameraSynced;
            InvalidateVerifiedWvp();
            R28InvalidateProjectionSnapshot();
        }

        void R23KeepWarmupPoseStockOnRenderThread() noexcept
        {
            // LatchFramePose may have temporarily applied the culling camera.
            // Recovery warmup keeps the immutable pose packet but never exposes
            // its camera/WVP transform to the monoscopic game frame.
            RestoreCullingCamera();
            FrameTelemetryFlags &= ~OutRunVR::ClientCullingCameraSynced;
            FrameTelemetryFlags &= ~OutRunVR::ClientRendererPoseInjected;
            FrameTelemetryFlags &= ~OutRunVR::ClientPoseApplied;
            InvalidateVerifiedWvp();
            R28InvalidateProjectionSnapshot();
            ++R23WarmupPosePreserves;
            if (!R23FirstWarmupPoseLogged)
            {
                R23FirstWarmupPoseLogged = true;
                spdlog::info(
                    "VR R23/R25 RENDERER: recovery pose warmup latched a fresh pose while stock camera/WVP remain authoritative");
            }
        }

        void R23RequestFailClosedCleanup() noexcept
        {
            RendererInjectionAllowed.store(false, std::memory_order_release);
            R23WvpEligibilityReady.store(false, std::memory_order_release);
            R23RenderThreadCleanupRequested.store(true, std::memory_order_release);
            R28InvalidateProjectionSnapshot();
        }

        void R23ServiceRenderThreadCleanup() noexcept
        {
            if (R23RenderThreadCleanupRequested.exchange(false,
                    std::memory_order_acq_rel))
            {
                R23DropIneligibleLatchedPoseOnRenderThread();
            }
        }

        void R27PublishHostRecenterIfPressed() noexcept
        {
            const bool down = RendererRecenterActionDown();
            const bool pressed = down && !R27HostRecenterWasDown;
            R27HostRecenterWasDown = down;
            if (!pressed)
                return;

            const LONG requestId = OutRunVR::RecenterIpc::SharedChannel().Publish();
            if (requestId != 0)
            {
                spdlog::info(
                    "VR R27 recenter: {} game->host request published requestId={} pid={} presentation={}",
                    InputManager_ModActionDisplayName(ModAction::VRRecenter),
                    requestId, GetCurrentProcessId(),
                    static_cast<unsigned>(CurrentPresentationMode()));
            }
            else
            {
                spdlog::warn(
                    "VR R27 recenter: {} pressed but game->host request mapping is unavailable",
                    InputManager_ModActionDisplayName(ModAction::VRRecenter));
            }
        }

        HRESULT __stdcall BeginSceneDestR23(IDirect3DDevice9* device)
        {
            // Do this before the gameplay eligibility branch. Menus render
            // BeginScene too, so the configured VR Recenter action can re-anchor the host menu even though
            // LatchFramePose intentionally skips gameplay tracking there.
            if (IsGameDevice(device) && !OutRunVRStereo::IsInternalStereoPassActive())
                R27PublishHostRecenterIfPressed();

            R23ServiceRenderThreadCleanup();
            const HRESULT result = R23BeginSceneEligibilityHook.stdcall<HRESULT>(device);
            if (SUCCEEDED(result) && IsGameDevice(device) &&
                !OutRunVRStereo::IsInternalStereoPassActive() &&
                !OutRunVR::RuntimeEligibility::MayInjectStereo())
            {
                if (OutRunVR::RuntimeEligibility::PoseWarmupAllowed())
                    R23KeepWarmupPoseStockOnRenderThread();
                else
                    R23DropIneligibleLatchedPoseOnRenderThread();

                ++R23CullingEligibilityBypasses;
                if (!R23FirstCullingEligibilityBypassLogged)
                {
                    R23FirstCullingEligibilityBypassLogged = true;
                    spdlog::info(
                        "VR R23: BeginScene culling-camera/head transform held stock until common host-fresh + verified-baseline eligibility is true");
                }
            }
            return result;
        }

        HRESULT __stdcall SetVertexShaderConstantFDestR23(
            IDirect3DDevice9* device, UINT startRegister,
            const float* constantData, UINT vector4fCount)
        {
            R23ServiceRenderThreadCleanup();
            if (!R23WvpEligibilityReady.load(std::memory_order_acquire))
            {
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
                // A passthrough upload cannot certify the current shadow.
                if (R28StockDevice && IsGameDevice(device) && constantData &&
                    !OutRunVRStereo::IsInternalStereoPassActive() &&
                    UploadTouchesOutRunWvp(startRegister, vector4fCount))
                    R28RetireStockRows();
#endif
                if (R23WvpEligibilityHook)
                    return R23WvpEligibilityHook.stdcall<HRESULT>(
                        device, startRegister, constantData, vector4fCount);
                return SetVertexShaderConstantFHook.stdcall<HRESULT>(
                    device, startRegister, constantData, vector4fCount);
            }

            const bool candidateWvp = IsGameDevice(device) && constantData &&
                !OutRunVRStereo::IsInternalStereoPassActive() &&
                UploadTouchesOutRunWvp(startRegister, vector4fCount);
            const bool partialWvp = candidateWvp &&
                !UploadContainsOutRunWvp(startRegister, vector4fCount);
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
            const R28StockWrite write(candidateWvp ? device : nullptr);
            const auto current = [&]() noexcept { return write.Current(); };
            const auto accept = [&](HRESULT hr) noexcept {
                // Only native success commits the caller's original rows.
                // A failed synthetic replay later cannot undo a native write.
                if (FAILED(hr) || !current()) return false;
                R28TrackRawWvpWrite(startRegister, constantData, vector4fCount);
                return true;
            };
#else
            // Comparison renderers keep their own shadow ownership contract.
            if (candidateWvp)
                R28TrackRawWvpWrite(startRegister, constantData, vector4fCount);
            const auto current = []() noexcept { return true; };
            const auto accept = [](HRESULT hr) noexcept { return SUCCEEDED(hr); };
#endif

            if (candidateWvp && !OutRunVR::RuntimeEligibility::MayInjectStereo())
            {
                if (OutRunVR::RuntimeEligibility::PoseWarmupAllowed())
                    R23KeepWarmupPoseStockOnRenderThread();
                else
                    R23DropIneligibleLatchedPoseOnRenderThread();

                ++R23EligibilityBypasses;
                if (!R23FirstEligibilityBypassLogged)
                {
                    R23FirstEligibilityBypassLogged = true;
                    spdlog::info(
                        "VR R23: c64 WVP head injection held stock until common host-fresh + verified-baseline eligibility is true");
                }
                HRESULT hr = SetVertexShaderConstantFHook.stdcall<HRESULT>(
                    device, startRegister, constantData, vector4fCount);
                if (accept(hr) && partialWvp && R28RawWvpComplete())
                {
                    hr = R28RestoreStockWvp(device);
                    ++R28PartialStockRestores;
                }
                return hr;
            }

            if (candidateWvp && OutRunVR::RuntimeEligibility::MayInjectStereo())
            {
                float projectionM34 = 0.0f;
                float projectionM44 = 0.0f;
                const auto semantic = R13CurrentRenderSemantic(
                    projectionM34, projectionM44);
                if (OutRunVR::PassPolicy::AllowsWorldStereo(semantic))
                {
                    // R13's alpha/cull-only ZeroDisparity heuristic mixed two
                    // camera spaces: opaque world geometry used the HMD eye WVP
                    // while projected shadows/billboards retained the stock WVP.
                    // Once the target+projection classifier proves this is the
                    // perspective world pass, let the authoritative base c64
                    // verifier decide. Orthographic HUD and auxiliary passes
                    // still flow through R13 and remain stock.
                    ++R27PerspectiveEffectWorldUploads;
                    if (!R27FirstPerspectiveEffectWorldLogged)
                    {
                        R27FirstPerspectiveEffectWorldLogged = true;
                        spdlog::info(
                            "VR R27 EFFECT: main-backbuffer perspective c64 now follows the verified per-eye world WVP regardless of alpha/cull state; orthographic HUD and auxiliary passes remain stock");
                    }

                    if (partialWvp)
                    {
                        const HRESULT partialHr = R13WvpCallbackHook.stdcall<HRESULT>(
                            device, startRegister, constantData, vector4fCount);
                        if (!accept(partialHr))
                            return partialHr;
                        if (!R28RawWvpComplete())
                        {
                            ++R28PartialShadowMisses;
                            if (!R28FirstPartialMissLogged)
                            {
                                R28FirstPartialMissLogged = true;
                                spdlog::warn(
                                    "VR R28 WVP: partial c64..c67 write arrived before all stock rows were observed; keeping fail-closed classification until the shadow is complete");
                            }
                            return partialHr;
                        }

                        float rows[16];
                        std::memcpy(rows, R28RawWvp, sizeof(rows));
                        const HRESULT rebuildHr = R13WvpCallbackHook.stdcall<HRESULT>(
                            device, OutRunWvpRegister, rows, OutRunWvpRegisterCount);
                        if (SUCCEEDED(rebuildHr) && current())
                        {
                            R28CaptureVerifiedProjection();
                            ++R28PartialWorldRebuilds;
                            if (!R28FirstPartialWorldLogged)
                            {
                                R28FirstPartialWorldLogged = true;
                                spdlog::info(
                                    "VR R28 WVP: partial world c64..c67 writes now rebuild one coherent verified full WVP before stereo draw classification");
                            }
                        }
                        return rebuildHr;
                    }

                    const HRESULT hr = R13WvpCallbackHook.stdcall<HRESULT>(
                        device, startRegister, constantData, vector4fCount);
                    if (accept(hr))
                        R28CaptureVerifiedProjection();
                    return hr;
                }
            }

            HRESULT hr = R23WvpEligibilityHook.stdcall<HRESULT>(
                device, startRegister, constantData, vector4fCount);
            if (accept(hr) && partialWvp && R28RawWvpComplete())
            {
                hr = R28RestoreStockWvp(device);
                ++R28PartialStockRestores;
                if (!R28FirstPartialStockLogged)
                {
                    R28FirstPartialStockLogged = true;
                    spdlog::info(
                        "VR R28 WVP: non-world partial c64..c67 writes restore a coherent stock WVP instead of retaining head-patched rows");
                }
            }
            return hr;
        }

        DWORD WINAPI R23RendererInstallThread(void*)
        {
            using State = OutRunVR::RuntimeEligibility::InstallState;
            R23RendererInstallState.store(State::Pending, std::memory_order_release);
            R23RequestFailClosedCleanup();

            R23BeginSceneEligibilityHook = safetyhook::create_inline(
                reinterpret_cast<void*>(&BeginSceneDest), BeginSceneDestR23,
                safetyhook::InlineHook::StartDisabled);
            const bool beginEnabled = R23BeginSceneEligibilityHook &&
                R23BeginSceneEligibilityHook.enable().has_value();
            if (!beginEnabled)
            {
                R23BeginSceneEligibilityHook = {};
                R23RendererInstallState.store(State::Failed, std::memory_order_release);
                R23RequestFailClosedCleanup();
                HookManager::ReportAsyncResult(
                    "OpenXRVRRendererR23Eligibility", false);
                spdlog::error(
                    "VR R23: failed to install early BeginScene culling eligibility hook; renderer injection disabled fail-closed");
                return 0;
            }

            R23WvpEligibilityHook = safetyhook::create_inline(
                reinterpret_cast<void*>(&SetVertexShaderConstantFDestR13),
                SetVertexShaderConstantFDestR23,
                safetyhook::InlineHook::StartDisabled);
            const bool wvpEnabled = R23WvpEligibilityHook &&
                R23WvpEligibilityHook.enable().has_value();
            if (!wvpEnabled)
            {
                R23WvpEligibilityHook = {};
                R23RendererInstallState.store(State::Failed, std::memory_order_release);
                R23RequestFailClosedCleanup();
                HookManager::ReportAsyncResult(
                    "OpenXRVRRendererR23Eligibility", false);
                spdlog::error(
                    "VR R23: failed to install early WVP eligibility hook; injection disabled while BeginScene culling guard remains active");
                return 0;
            }

            for (int attempt = 0; attempt < 4800; ++attempt)
            {
                if (RendererInstallState.load(std::memory_order_acquire) == RendererInstallFailed)
                {
                    R23RendererInstallState.store(State::Failed, std::memory_order_release);
                    R23RequestFailClosedCleanup();
                    HookManager::ReportAsyncResult(
                        "OpenXRVRRendererR23Eligibility", false);
                    return 0;
                }

                if (RendererInstallState.load(std::memory_order_acquire) == RendererInstallReady &&
                    R13WvpHookReady.load(std::memory_order_acquire))
                {
                    R23WvpEligibilityReady.store(true, std::memory_order_release);
                    RendererInjectionAllowed.store(true, std::memory_order_release);
                    R23RendererInstallState.store(State::Ready, std::memory_order_release);
                    HookManager::ReportAsyncResult(
                        "OpenXRVRRendererR23Eligibility", true);
                    spdlog::info(
                        "VR R23 RENDERER: BeginScene/WVP guards READY; recovery pose warmup is stock-visible and stereo injection still requires the authoritative baseline gate; R28 partial-WVP reconstruction active"
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
                        "; R26+HUD accepted-row reset guard"
#endif
                    );
                    return 0;
                }
                Sleep(25);
            }
            R23RendererInstallState.store(State::Failed, std::memory_order_release);
            R23RequestFailClosedCleanup();
            HookManager::ReportAsyncResult(
                "OpenXRVRRendererR23Eligibility", false);
            spdlog::error(
                "VR R23 RENDERER: timed out waiting for base/R13 renderer transaction; injection remains fail-closed");
            return 0;
        }

        class VRRendererR23EligibilityHook final : public Hook
        {
        public:
            std::string_view description() override
            {
                return "OpenXRVRRendererR23Eligibility";
            }
            bool validate() override { return true; }
            bool apply() override
            {
                using State = OutRunVR::RuntimeEligibility::InstallState;
                R23RendererInstallState.store(State::Pending, std::memory_order_release);
                R23RequestFailClosedCleanup();

                HANDLE thread = CreateThread(nullptr, 0, R23RendererInstallThread,
                    nullptr, 0, nullptr);
                if (!thread)
                {
                    R23RendererInstallState.store(State::Failed, std::memory_order_release);
                    R23RequestFailClosedCleanup();
                    return false;
                }
                CloseHandle(thread);
                return true;
            }
            static VRRendererR23EligibilityHook instance;
        };

        VRRendererR23EligibilityHook VRRendererR23EligibilityHook::instance;
    }

    bool GetR28VerifiedProjection(float outProjection[16],
        std::uint32_t& generation, std::uint32_t& poseSequence) noexcept
    {
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
        if (!R28StockDevice || !IsGameDevice(R28StockDevice))
            return false;
#endif
        if (!outProjection || !R28VerifiedProjectionValid ||
            R28VerifiedProjectionGeneration == 0 ||
            R28VerifiedProjectionPoseSequence == 0)
            return false;
        std::memcpy(outProjection, R28VerifiedProjection,
            sizeof(R28VerifiedProjection));
        generation = R28VerifiedProjectionGeneration;
        poseSequence = R28VerifiedProjectionPoseSequence;
        return true;
    }

#if defined(OUTRUN_VR_R26_HUD_COMPARE)
    namespace
    {
        // Called ONLY after TryPrepareOutRunWvp and the native write both
        // succeeded, still in the exact non-queued 4521C0 producer. A null
        // tracked shader (but a stable epoch) before AND after is required.
        void R26RememberLateSky(IDirect3DDevice9* device, const float* patched,
            const float* raw, const OutRunVR::HudNativeSource::SourceStamp& before) noexcept
        {
            using namespace OutRunVR::GameSemantic;
            const auto source = CapturePhysicalDrawCommand();
            std::uintptr_t shader = 0;
            std::uint64_t epoch = 0;
            auto& receipt = R26UnboundSky;
            receipt.device = nullptr;
            if (!device || device != R28StockDevice || R28StockDepth != 1 ||
                !R28StockSerial || !LensCentreUploadGeneration || !PresentPoseLocked ||
                !LatchedPoseSequence || !LatchedPoseEpoch || !before.shaderEpoch ||
                before.poseEpoch != LatchedPoseEpoch || before.queueActive ||
                before.producer != ProducerToken::None || source.queued ||
                source.producer != ProducerToken::None || source.scope != RenderScope::WorldSky ||
                before.drawSerial != OutRunVRStereo::GetTopLevelDrawSerial() ||
                OutRunVRStereo::GetCurrentShaderEpoch(shader, epoch) || shader ||
                epoch != before.shaderEpoch || !GetRendererBaseProjection(receipt.projection))
                return;
            std::memcpy(receipt.patched, patched, sizeof(receipt.patched));
            std::memcpy(receipt.raw, raw, sizeof(receipt.raw));
            receipt.shaderEpoch = epoch;
            receipt.draw = before.drawSerial;
            receipt.epoch = LatchedPoseEpoch;
            receipt.pose = LatchedPoseSequence;
            receipt.upload = LensCentreUploadGeneration;
            receipt.stock = R28StockSerial;
            if (++receipt.generation == 0) ++receipt.generation;
            receipt.device = device;
            OutRunVR::SkySibling::Scope::Uploaded(receipt.generation,receipt.draw);
            OutRunVR::FieldSky::StartTrace.LateSky(false);
        }
    }

    // First shader bind and immediately following draw as in RC3. A sibling
    // requires the same exact producer, uninterrupted successful restored pairs,
    // and all original row, shader, pose and matrix checks. Reject new writes,
    // even when the stock shadow or the pose number happens to match again.
    bool GetR26LateSky(IDirect3DDevice9* device, std::uint64_t serial,
        float* patched, float* projection, std::uint32_t& generation, std::uint32_t& pose) noexcept
    {
        using namespace OutRunVR::GameSemantic;
        const auto& receipt = R26UnboundSky;
        const auto physicalDraw = OutRunVRStereo::GetTopLevelDrawSerial();
        // Preserve the RC4 guard order and short-circuit semantics exactly.
        // Capture only the first failing predicate and bounded deltas. No GPU
        // reads, writes or new authority. R26 requests projection, R7 consumes.
        const auto finish = [&](unsigned reason) noexcept {
            if (OutRunVR::FieldSky::Enabled() && OutRunVR::FieldSky::StartTrace.Active())
            {
                const auto delta=[](std::uint64_t value,std::uint64_t start) noexcept {
                    return value<start || value-start>=255u ? 255u : static_cast<unsigned>(value-start);
                };
                OutRunVR::FieldSky::StartTrace.LateGate(
                    receipt.draw,physicalDraw,(projection?0u:128u)|reason,
                    delta(serial,receipt.shaderEpoch),
                    delta(physicalDraw,receipt.draw),
                    OutRunVR::SkySibling::Scope::Inspect(receipt.generation,receipt.draw,physicalDraw));
            }
            return reason==0u;
        };
        if (!device || device != receipt.device) return finish(1u);
        if (!serial || serial != receipt.shaderEpoch + 1) return finish(2u);
        if (R28StockDepth || R28StockDevice != device || R28StockSerial != receipt.stock)
            return finish(3u);
        if (!R28RawWvpComplete()) return finish(4u);
        if (LensCentreUploadGeneration != receipt.upload) return finish(5u);
        if (LastVerifiedWvpValid || LastGameWvpWriteValid) return finish(6u);
        if (!LatchedHeadInverseValid || !RendererInjectionAllowed.load(std::memory_order_acquire) ||
            !PresentPoseLocked || LatchedPoseEpoch != receipt.epoch || LatchedPoseSequence != receipt.pose)
            return finish(7u);
        if (!physicalDraw || (receipt.draw + 1 != physicalDraw &&
             !OutRunVR::SkySibling::Scope::Next(receipt.generation,receipt.draw,physicalDraw)))
            return finish(8u);
        if (std::memcmp(receipt.raw, R28RawWvp, sizeof(receipt.raw))) return finish(9u);
        const auto command = CapturePhysicalDrawCommand();
        D3DMATRIX view{}, proj{}, worldView{};
        if (command.scope != RenderScope::WorldSky || command.queued || command.producer != ProducerToken::None)
            return finish(10u);
        if (!RendererGlobalsChecked || !RendererGlobalsValid ||
            !ReadRendererMatrices(view, proj, worldView, false) ||
            !MatrixNear(receipt.raw, MultiplyMatrix(worldView, proj), true, WvpVerifyAbsoluteEpsilon))
            return finish(11u);
        std::memcpy(patched, receipt.patched, sizeof(receipt.patched));
        if (projection) std::memcpy(projection, receipt.projection, sizeof(receipt.projection));
        generation = receipt.generation;
        pose = receipt.pose;
        return finish(0u);
    }

    // First 0x10 veto of a sampled frame only. These independent facts are
    // observations, not authority to bind a VS or substitute a matrix. No
    // device queries, setters, pointer values or matrix data in the log.
    unsigned InspectR26SkySource(IDirect3DDevice9* device,
        std::uintptr_t shader, std::uint64_t serial) noexcept
    {
        using namespace OutRunVR::GameSemantic;
        unsigned facts = 0;
        const auto command = CapturePhysicalDrawCommand();
        if (LastGameWvpWriteValid && LastGameWvpWriteSerial)
        {
            facts |= 0x10u;
            if (LatchedPoseEpoch && LastGameWvpPoseEpoch == LatchedPoseEpoch)
                facts |= 0x20u;
            if (LastGameWvpSemanticScope == RenderScope::WorldSky &&
                LastGameWvpProducerToken == command.producer &&
                LastGameWvpQueueNode == command.queueNode &&
                LastGameWvpQueueNodeEpoch == command.queueEpoch)
                facts |= 0x40u;
            if (LastGameWvpShaderIdentity == shader) facts |= 0x80u;
            if (LastGameWvpShaderSerial == serial) facts |= 0x100u;
            if (!std::memcmp(LastGameWvpWrite, LastRawGameWvpWrite, sizeof(LastGameWvpWrite)))
                facts |= 0x200u;
        }
        const bool stock = R28StockDevice == device && !R28StockDepth &&
            R28RawWvpComplete();
        if (stock) facts |= 0x400u;
        if (LatchedHeadInverseValid && LatchedPoseSequence &&
            RendererInjectionAllowed.load(std::memory_order_acquire))
            facts |= 0x800u;
        D3DMATRIX view{}, projection{}, worldView{};
        if (RendererGlobalsChecked && RendererGlobalsValid &&
            ReadRendererMatrices(view, projection, worldView, false))
        {
            const auto expected = MultiplyMatrix(worldView, projection);
            if (stock && MatrixNear(R28RawWvp, expected, true, WvpVerifyAbsoluteEpsilon))
                facts |= 0x1000u;
            if ((facts & 0x10u) && MatrixNear(LastRawGameWvpWrite, expected,
                    true, WvpVerifyAbsoluteEpsilon))
                facts |= 0x2000u;
            facts |= 0x4000u;
        }
        return facts;
    }
#endif

    bool R28PerspectiveWorldSemantic() noexcept
    {
        float projectionM34 = 0.0f;
        float projectionM44 = 0.0f;
        return OutRunVR::PassPolicy::AllowsWorldStereo(
            R13CurrentRenderSemantic(projectionM34, projectionM44));
    }
}
