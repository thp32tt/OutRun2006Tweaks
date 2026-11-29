// R23/R25 recovery + first-seed coordinator.
//
// This remains the final game-side TU layered over R22. Recovery is intentionally
// passive: while the common gate is closed, the game's Clear executes exactly
// once against the real game targets. No mono/right-eye clear replay and no
// viewport/scissor re-application is allowed during passive observation.
//
// First-seed authority also lives here. R20 and R22 are still retained for the
// already-seeded stereo frame, but they no longer independently approve/cancel
// the first seed of a Present. The coordinator snapshots LIVE game state before
// a candidate clear, counts every top-level game draw (including gate-closed
// draws), and initializes VR surfaces only after a next-frame pose warmup and a
// new current-frame full color/depth baseline are both proven.

#include "stereo_renderer_r22.cpp"
#include "../core/r23_eye_extent_api.hpp"
#include "../core/r23_target_owner_api.hpp"
#include "../ipc/qpc_freshness.hpp"
#include <cstddef>

namespace OutRunVRStereo
{
    namespace
    {
        SafetyHookInline R23ClearR22Hook{};
        SafetyHookInline R23DrawPrimitiveR22Hook{};
        SafetyHookInline R23DrawIndexedPrimitiveR22Hook{};
        SafetyHookInline R23DrawPrimitiveUPR22Hook{};
        SafetyHookInline R23DrawIndexedPrimitiveUPR22Hook{};
        SafetyHookInline R23SetRenderTargetR9Hook{};
        SafetyHookInline R23PresentR21Hook{};

        std::atomic<OutRunVR::RuntimeEligibility::InstallState> R23InstallState{
            OutRunVR::RuntimeEligibility::InstallState::Pending };

        std::uint64_t R23GameDrawSerial = 0;
        std::uint64_t R23LastStateSampleDrawSerial = 0;
        std::uint64_t R23LastStateSampleEpoch = 0;
        std::uint64_t R23LastPresentBeginScene = 0;

        std::uint64_t R23DepthClearEpoch = 0;
        std::uint64_t R23DepthClearGameDrawSerial = 0;
        std::uint64_t R23DepthClearGeneration = 0;
        float R23DepthClearZ = 1.0f;
        std::uint64_t R23StencilClearEpoch = 0;
        std::uint64_t R23StencilClearGameDrawSerial = 0;
        std::uint64_t R23StencilClearGeneration = 0;
        DWORD R23StencilClearValue = 0;

        bool R23ArmWarmupAtPresent = false;
        std::uint64_t R23PassiveClears = 0;
        std::uint64_t R23AuthoritativeSeeds = 0;
        std::uint64_t R23RecoveryVrSurfaceWrites = 0;
        std::uint64_t R23StateMismatches = 0;
        std::uint64_t R23StateCaptureFailures = 0;
        std::uint64_t R23BaselineRejects = 0;
        ULONGLONG R23LastSummaryMs = 0;
        ULONGLONG R23LastStateMismatchLogMs = 0;
        const char* R23LastRejectReason = "none";
        const char* R23LastHostReason = "unknown";
        bool R23FirstPassiveLogged = false;
        bool R23FirstWarmupArmedLogged = false;
        bool R23FirstSeedLogged = false;
        bool R23FirstColorBaselineLogged = false;
        bool R23FirstImplicitViewportResyncLogged = false;

        bool R23CaptureActualGameState(IDirect3DDevice9* device,
            OutRunVR::State::D3D9RasterSnapshot& out, const char* site, bool force) noexcept
        {
            // Once StateBlock::Apply interception is actually proven,
            // setter + Apply boundaries own the shadow and effect draws no
            // longer need periodic GetViewport/GetScissorRect queries. Keep
            // forced live reads for SetRenderTarget implicit viewport changes.
            const bool effectForce =
                force && site && std::strcmp(site, "R28EffectDraw") == 0;
            const auto shadow = GetTrackedRasterShadow();
            if (shadow.Valid() &&
                IsTrackedStateBlockReliable() &&
                (!force || effectForce))
            {
                out = shadow;
                return true;
            }

            // If Apply tracking is unavailable, retain the conservative
            // historical live-validation window.
            if (!force && R23LastStateSampleEpoch == PresentEpoch &&
                shadow.Valid() && !shadow.enabled &&
                R23GameDrawSerial - R23LastStateSampleDrawSerial < 16)
            {
                out = shadow;
                return true;
            }

            OutRunVR::State::D3D9RasterSnapshot actual{};
            // RT0 switches can implicitly reset viewport/scissor geometry,
            // but cannot modify D3DRS_SCISSORTESTENABLE. A reliable R22
            // StateBlock/setter shadow owns that single unchanged state bit.
            // Live-sample both coordinates; retain full live capture on any
            // invalid shadow, unreliable Apply, or Reset transition.
            const bool trustedRtScissorEnable =
                force && site && std::strcmp(site, "SetRenderTarget") == 0 &&
                shadow.Valid() && IsTrackedStateBlockReliable();
            bool captured = false;
            if (trustedRtScissorEnable)
            {
                actual = shadow;
                captured =
                    SUCCEEDED(device->GetViewport(&actual.viewport)) &&
                    SUCCEEDED(device->GetScissorRect(&actual.rect));
            }
            else
            {
                captured = CaptureTrackedRasterState(device, actual);
            }
            if (!captured)
            {
                ++R23StateCaptureFailures;
                return false;
            }

            if (shadow.Valid() && !OutRunVR::State::SameRasterSnapshot(actual, shadow))
            {
                const bool implicitRenderTargetViewport =
                    site && std::strcmp(site, "SetRenderTarget") == 0;
                if (implicitRenderTargetViewport)
                {
                    if (!R23FirstImplicitViewportResyncLogged)
                    {
                        R23FirstImplicitViewportResyncLogged = true;
                        spdlog::info(
                            "VR R23 STATE: SetRenderTarget implicit viewport/scissor transition observed and shadow state resynchronized immediately");
                    }
                }
                else
                {
                    ++R23StateMismatches;
                    const ULONGLONG now = GetTickCount64();
                    if (R23LastStateMismatchLogMs == 0 ||
                        now - R23LastStateMismatchLogMs >= 5000)
                    {
                        R23LastStateMismatchLogMs = now;
                        spdlog::warn(
                            "VR R23/R25 STATE: actual/cache viewport-scissor mismatch site={} actualVP={},{},{}x{} actualScissor={} [{},{},{},{}] cacheVP={},{},{}x{} cacheScissor={} [{},{},{},{}]",
                            site,
                            actual.viewport.X, actual.viewport.Y,
                            actual.viewport.Width, actual.viewport.Height,
                            actual.enabled ? 1 : 0,
                            actual.rect.left, actual.rect.top,
                            actual.rect.right, actual.rect.bottom,
                            shadow.viewport.X, shadow.viewport.Y,
                            shadow.viewport.Width,
                            shadow.viewport.Height,
                            shadow.enabled ? 1 : 0,
                            shadow.rect.left, shadow.rect.top,
                            shadow.rect.right, shadow.rect.bottom);
                    }
                }
            }

            // LIVE device state is authoritative. This also repairs changes made
            // by SetRenderTarget and StateBlock::Apply that bypass tracked setters.
            SetTrackedRasterShadow(actual);
            R23LastStateSampleDrawSerial = R23GameDrawSerial;
            R23LastStateSampleEpoch = PresentEpoch;
            out = actual;
            return true;
        }

        void R23Reject(const char* reason) noexcept
        {
            ++R23BaselineRejects;
            R23LastRejectReason = reason;
        }

        void R23ObservePassiveDepthClear(IDirect3DDevice9* device,
            const OutRunVR::State::D3D9RasterSnapshot& state, DWORD count, const D3DRECT* rects,
            DWORD flags, float z, DWORD stencil, HRESULT hr) noexcept
        {
            if (FAILED(hr) || !TargetIsBackBuffer() ||
                !TrackedGameClearCoversBackbuffer(count, rects, state) ||
                R9DeferredDepth || !R9CurrentDepthCanMirror())
                return;

            if ((flags & D3DCLEAR_ZBUFFER) != 0)
            {
                R23DepthClearEpoch = PresentEpoch;
                R23DepthClearGameDrawSerial = R23GameDrawSerial;
                R23DepthClearGeneration = R9MainDepthGenerationValue();
                R23DepthClearZ = z;
            }
            if ((flags & D3DCLEAR_STENCIL) != 0)
            {
                R23StencilClearEpoch = PresentEpoch;
                R23StencilClearGameDrawSerial = R23GameDrawSerial;
                R23StencilClearGeneration = R9MainDepthGenerationValue();
                R23StencilClearValue = stencil;
            }
        }

        bool R23DepthBaselineSafe(IDirect3DDevice9* device,
            bool& stencilSafe) noexcept
        {
            stencilSafe = true;
            if (!TrackedDepthStencil)
                return true;
            if (R9DeferredDepth || !R9CurrentDepthCanMirror())
                return false;

            const bool depthSafe =
                R23DepthClearEpoch == PresentEpoch &&
                R23DepthClearGameDrawSerial == R23GameDrawSerial &&
                R23DepthClearGeneration == R9MainDepthGenerationValue();
            if (!depthSafe)
                return false;

            if (SurfaceHasStencil(TrackedDepthStencil))
            {
                stencilSafe =
                    R23StencilClearEpoch == PresentEpoch &&
                    R23StencilClearGameDrawSerial == R23GameDrawSerial &&
                    R23StencilClearGeneration == R9MainDepthGenerationValue();
                if (StencilTestActive(device) && !stencilSafe)
                    return false;
            }
            return true;
        }

        bool R23HaveFreshCurrentFramePose() noexcept
        {
            if (OutRunVRRenderer::GetBeginSceneCallCount() <=
                R23LastPresentBeginScene)
                return false;
            OutRunVRRenderer::LatchedStereoFrame pose{};
            return OutRunVRRenderer::GetLatchedStereoFrame(pose) &&
                pose.valid && pose.poseSequence != 0;
        }

        bool R23RestoreActualGameState(IDirect3DDevice9* device,
            IDirect3DSurface9* savedRt, IDirect3DSurface9* savedDepth,
            const OutRunVR::State::D3D9RasterSnapshot& state) noexcept
        {
            bool ok = true;
            if (FAILED(SetRenderTargetHook.stdcall<HRESULT>(device, 0u, savedRt)))
                ok = false;
            if (FAILED(SetDepthStencilSurfaceHook.stdcall<HRESULT>(device, savedDepth)))
                ok = false;
            if (FAILED(device->SetViewport(&state.viewport)))
                ok = false;
            if (FAILED(device->SetScissorRect(&state.rect)))
                ok = false;
            if (FAILED(device->SetRenderState(D3DRS_SCISSORTESTENABLE,
                    state.enabled)))
                ok = false;
            return ok;
        }

        bool R23ClearPrivateDepth(IDirect3DDevice9* device,
            IDirect3DSurface9* rt, IDirect3DSurface9* depth,
            const OutRunVR::State::D3D9RasterSnapshot& state, bool stencilSafe) noexcept
        {
            if (!depth)
                return true;
            if (FAILED(SetRenderTargetHook.stdcall<HRESULT>(device, 0u, rt)) ||
                FAILED(SetDepthStencilSurfaceHook.stdcall<HRESULT>(device, depth)) ||
                FAILED(device->SetViewport(&state.viewport)) ||
                FAILED(device->SetScissorRect(&state.rect)) ||
                FAILED(device->SetRenderState(D3DRS_SCISSORTESTENABLE,
                    state.enabled)))
                return false;

            // D3D9 supports simultaneous depth/stencil clear on a D24S8
            // surface. A single Clear submits one GPU operation per private
            // eye instead of two when the verified stencil baseline is safe.
            // Keep depth-only behavior for non-stencil/unsafe baselines.
            const bool clearStencil = stencilSafe && SurfaceHasStencil(depth);
            const DWORD clearFlags = D3DCLEAR_ZBUFFER |
                (clearStencil ? D3DCLEAR_STENCIL : 0u);
            const HRESULT hr = ClearHook.stdcall<HRESULT>(device, 0u, nullptr,
                clearFlags, 0, R23DepthClearZ,
                clearStencil ? R23StencilClearValue : 0u);
            ++R23RecoveryVrSurfaceWrites;
            return SUCCEEDED(hr);
        }

        bool R23InitializeStereoFromAuthoritativeBaseline(
            IDirect3DDevice9* device, const OutRunVR::State::D3D9RasterSnapshot& state,
            bool stencilSafe, DWORD colorRectCount,
            const D3DRECT* colorRects, D3DCOLOR color) noexcept
        {
            if (!device || AnyAuxRenderTargetActive() ||
                !EnsureStereoResources(device) || !R9EnsureMonoResources(device) ||
                !BackBuffer || !RightEyeSurface || !R9MonoSurface)
                return false;

            IDirect3DSurface9* savedRt = nullptr;
            IDirect3DSurface9* savedDepth = nullptr;
            const HRESULT rtHr = device->GetRenderTarget(0, &savedRt);
            const HRESULT depthHr = device->GetDepthStencilSurface(&savedDepth);
            const bool depthStateOk = SUCCEEDED(depthHr) || depthHr == D3DERR_NOTFOUND;
            if (FAILED(rtHr) || !savedRt || !depthStateOk)
            {
                if (savedRt) savedRt->Release();
                if (savedDepth) savedDepth->Release();
                return false;
            }

            bool ok = true;
            {
                InternalPassScope guard;

                auto replayColorClear = [&](IDirect3DSurface9* target) noexcept {
                    if (!target ||
                        FAILED(SetRenderTargetHook.stdcall<HRESULT>(
                            device, 0u, target)) ||
                        FAILED(SetDepthStencilSurfaceHook.stdcall<HRESULT>(
                            device, static_cast<IDirect3DSurface9*>(nullptr))) ||
                        FAILED(device->SetViewport(&state.viewport)) ||
                        FAILED(device->SetScissorRect(&state.rect)) ||
                        FAILED(device->SetRenderState(D3DRS_SCISSORTESTENABLE,
                            state.enabled)))
                        return false;

                    const HRESULT colorHr = ClearHook.stdcall<HRESULT>(
                        device, colorRectCount, colorRects,
                        D3DCLEAR_TARGET, color, 1.0f, 0u);
                    ++R23RecoveryVrSurfaceWrites;
                    return SUCCEEDED(colorHr);
                };

                // The authoritative candidate is already proven to cover the
                // complete game backbuffer. Replaying that exact clear into
                // the private eye/mono targets is equivalent to copying the
                // just-cleared backbuffer, but avoids two 3440x1440 full-surface
                // StretchRect copies per Present and cannot carry stale eye
                // color history into translucent right-eye passes.
                if (!replayColorClear(RightEyeSurface))
                    ok = false;
                if (ok && !replayColorClear(R9MonoSurface))
                    ok = false;

                if (ok && !R23FirstColorBaselineLogged)
                {
                    R23FirstColorBaselineLogged = true;
                    spdlog::info(
                        "VR C1.1 BASELINE: authoritative color clear replay seeds right/mono surfaces; two full-surface StretchRect baseline copies removed");
                }

                if (ok && TrackedDepthStencil)
                {
                    ok = R23ClearPrivateDepth(device, RightEyeSurface,
                        RightEyeDepth, state, stencilSafe);
                    if (ok)
                        ok = R23ClearPrivateDepth(device, R9MonoSurface,
                            R9MonoDepth, state, stencilSafe);
                }

                if (!R23RestoreActualGameState(device, savedRt, savedDepth, state))
                    ok = false;
            }

            savedRt->Release();
            if (savedDepth) savedDepth->Release();
            if (!ok)
                return false;

            R9StereoSeeded = true;
            R9MonoSeeded = true;
            R9MonoBackupGap = false;

            if (TrackedDepthStencil)
            {
                R9SynchronizeDepthContentSerials();
                RightDepthSynchronized = true;
                RightStencilSynchronized =
                    !SurfaceHasStencil(TrackedDepthStencil) || stencilSafe;
            }
            else
            {
                RightDepthSynchronized = true;
                RightStencilSynchronized = true;
            }

            OutRunVR::RuntimeEligibility::BaselineVerified();
            const bool allowed = OutRunVR::RuntimeEligibility::MayInjectStereo();
            R20StereoEligibilityGate.store(allowed, std::memory_order_release);
            if (!allowed)
            {
                R9StereoSeeded = false;
                R9MonoSeeded = false;
                return false;
            }

            ++R23AuthoritativeSeeds;
            if (!R23FirstSeedLogged)
            {
                R23FirstSeedLogged = true;
                spdlog::info(
                    "VR R23/R25 BASELINE: authoritative first seed opened only after live viewport/scissor + full game draw serial + current-generation depth + fresh current-frame pose; R20/R22 double approval removed");
            }
            return true;
        }

        bool R23RecoveryNeedsBaseline() noexcept
        {
            return OutRunVR::RuntimeEligibility::SafetyOverlayReady.load(
                       std::memory_order_acquire) &&
                OutRunVR::RuntimeEligibility::HostFresh.load(
                       std::memory_order_acquire) &&
                OutRunVR::RuntimeEligibility::RecoveryPending.load(
                    std::memory_order_acquire) &&
                !OutRunVR::RuntimeEligibility::StereoAllowed.load(
                    std::memory_order_acquire);
        }

        HRESULT __stdcall ClearDestR23(IDirect3DDevice9* device, DWORD count,
            const D3DRECT* rects, DWORD flags, D3DCOLOR color, float z,
            DWORD stencil)
        {
            if (!IsGameDevice(device) || InternalStereoPass)
                return R23ClearR22Hook.stdcall<HRESULT>(
                    device, count, rects, flags, color, z, stencil);

            // R22 replay already validates the game raster for every seeded
            // eye clear. Once Apply/setter coverage and the tracked shadow are
            // reliable, an additional forced R23 D3D9 live raster capture
            // performs three redundant device queries per game clear.
            // Untrusted/invalid coverage and diagnostic live-compare retain
            // the original conservative sample for stereo safety.
            const bool seededStereo =
                R9StereoSeeded &&
                OutRunVR::RuntimeEligibility::MayInjectStereo();
#if !defined(OUTRUN_VR_FORCE_LIVE_RASTER_COMPARE)
            if (seededStereo &&
                IsTrackedStateBlockReliable() &&
                TrackedRasterShadowValid())
            {
                return R23ClearR22Hook.stdcall<HRESULT>(
                    device, count, rects, flags, color, z, stencil);
            }
#endif

            OutRunVR::State::D3D9RasterSnapshot actual{};
            const bool stateOk = R23CaptureActualGameState(
                device, actual, "Clear", true);

            // The authoritative first seed/recovery still requires the live
            // full-color/depth baseline. Seeded clears with untrusted state
            // keep their historical live capture before entering R22.
            if (seededStereo)
            {
                return R23ClearR22Hook.stdcall<HRESULT>(
                    device, count, rects, flags, color, z, stencil);
            }

            // Before first seed (including recovery), execute the GAME clear
            // exactly once. Do not enter R20/R9 mono/right replay here.
            const bool mainBefore = TargetIsBackBuffer();
            const bool mrtActive = AnyAuxRenderTargetActive();
            const bool wantsStereo = StereoWanted();
            const HRESULT hr = ClearHook.stdcall<HRESULT>(
                device, count, rects, flags, color, z, stencil);
            ++R23PassiveClears;

            if (!R23FirstPassiveLogged)
            {
                R23FirstPassiveLogged = true;
                spdlog::info(
                    "VR R23/R25 RECOVERY: passive original Clear only; VR surface writes=0 until next-frame authoritative initialization");
            }

            if (FAILED(hr) || !stateOk || !mainBefore || !wantsStereo)
                return hr;

            const bool fullGameClear = TrackedGameClearCoversBackbuffer(
                count, rects, actual);
            R23ObservePassiveDepthClear(device, actual, count, rects,
                flags, z, stencil, hr);

            if ((flags & D3DCLEAR_TARGET) == 0)
                return hr;
            if (mrtActive)
            {
                R23Reject("mrt-active");
                return hr;
            }
            if (!fullGameClear)
            {
                R23Reject("partial-viewport-scissor-or-rect");
                return hr;
            }

            bool stencilSafe = true;
            if (!R23DepthBaselineSafe(device, stencilSafe))
            {
                R23Reject("depth-stencil-or-game-draw-serial");
                return hr;
            }

            const bool recovering = R23RecoveryNeedsBaseline();
            if (recovering &&
                !OutRunVR::RuntimeEligibility::PoseWarmupAllowed())
            {
                // This frame stays completely monoscopic. Arm only the next
                // BeginScene so it can retain a fresh pose without injecting it.
                R23ArmWarmupAtPresent = true;
                if (!R23FirstWarmupArmedLogged)
                {
                    R23FirstWarmupArmedLogged = true;
                    spdlog::info(
                        "VR R23/R25 BASELINE: passive candidate recorded epoch={} gameDrawSerial={} depthGeneration={}; next Present will arm pose warmup, not stereo",
                        PresentEpoch, R23GameDrawSerial, R9MainDepthGenerationValue());
                }
                return hr;
            }

            const bool maySeedNow =
                (OutRunVR::RuntimeEligibility::PoseWarmupAllowed() ||
                 OutRunVR::RuntimeEligibility::StereoAllowed.load(
                    std::memory_order_acquire)) &&
                OutRunVR::RuntimeEligibility::HostFresh.load(
                    std::memory_order_acquire);
            if (!maySeedNow)
            {
                R23Reject("eligibility-not-ready");
                return hr;
            }
            if (!R23HaveFreshCurrentFramePose())
            {
                R23Reject("fresh-current-frame-pose-missing");
                return hr;
            }

            if (!R23InitializeStereoFromAuthoritativeBaseline(
                    device, actual, stencilSafe, count, rects, color))
                R23Reject("eye-mono-initialization-failed");
            return hr;
        }

        void R23BeforeTopLevelDraw(IDirect3DDevice9* device) noexcept
        {
            if (!IsGameDevice(device) || InternalStereoPass)
                return;
            ++R23GameDrawSerial;
#if !defined(OUTRUN_VR_FORCE_LIVE_RASTER_COMPARE)
            // R22/R31 setters and StateBlock::Apply already maintain this
            // authoritative raster shadow when the tracker is reliable.
            // R23 uses no draw-time snapshot result: skip a per-draw POD
            // construction/copy and redundant state-generation checks.
            // Lost Apply coverage or an invalid shadow still takes the
            // existing live/fail-closed sampling path below.
            if (IsTrackedStateBlockReliable() &&
                TrackedRasterShadowValid())
                return;
#endif
            OutRunVR::State::D3D9RasterSnapshot ignored{};
            R23CaptureActualGameState(device, ignored, "Draw", false);
        }

        HRESULT __stdcall DrawPrimitiveDestR23(IDirect3DDevice9* device,
            D3DPRIMITIVETYPE type, UINT startVertex, UINT primitiveCount)
        {
            R23BeforeTopLevelDraw(device);
            return R23DrawPrimitiveR22Hook.stdcall<HRESULT>(
                device, type, startVertex, primitiveCount);
        }

        HRESULT __stdcall DrawIndexedPrimitiveDestR23(IDirect3DDevice9* device,
            D3DPRIMITIVETYPE type, INT baseVertexIndex, UINT minVertexIndex,
            UINT numVertices, UINT startIndex, UINT primitiveCount)
        {
            R23BeforeTopLevelDraw(device);
            return R23DrawIndexedPrimitiveR22Hook.stdcall<HRESULT>(device, type,
                baseVertexIndex, minVertexIndex, numVertices, startIndex,
                primitiveCount);
        }

        HRESULT __stdcall DrawPrimitiveUPDestR23(IDirect3DDevice9* device,
            D3DPRIMITIVETYPE type, UINT primitiveCount, const void* data,
            UINT stride)
        {
            R23BeforeTopLevelDraw(device);
            return R23DrawPrimitiveUPR22Hook.stdcall<HRESULT>(
                device, type, primitiveCount, data, stride);
        }

        HRESULT __stdcall DrawIndexedPrimitiveUPDestR23(IDirect3DDevice9* device,
            D3DPRIMITIVETYPE type, UINT minVertexIndex, UINT numVertices,
            UINT primitiveCount, const void* indexData, D3DFORMAT indexFormat,
            const void* vertexData, UINT stride)
        {
            R23BeforeTopLevelDraw(device);
            return R23DrawIndexedPrimitiveUPR22Hook.stdcall<HRESULT>(device, type,
                minVertexIndex, numVertices, primitiveCount, indexData,
                indexFormat, vertexData, stride);
        }

        HRESULT __stdcall SetRenderTargetDestR23(IDirect3DDevice9* device,
            DWORD index, IDirect3DSurface9* surface)
        {
            const HRESULT hr = R23SetRenderTargetR9Hook.stdcall<HRESULT>(
                device, index, surface);
            if (SUCCEEDED(hr) && index == 0 && IsGameDevice(device) &&
                !InternalStereoPass)
            {
                OutRunVR::State::D3D9RasterSnapshot actual{};
                if (!R23CaptureActualGameState(device, actual,
                        "SetRenderTarget", true))
                {
                    InvalidateTrackedRasterShadow();
                    R23LastStateSampleDrawSerial = 0;
                    R23LastStateSampleEpoch = 0;
                    FailClosedTrackedRasterReplay(
                        device, "R23/SetRenderTarget/live-state-capture");
                }
            }
            return hr;
        }

        const char* R23DiagnoseHostFreshness(std::int64_t& ageMs) noexcept
        {
            ageMs = -1;
            if (Settings::VRHmdlessDebugMode != 0)
            {
                ageMs = 0;
                return "synthetic-local-debug";
            }
            if (!SharedState)
                return "mapping-or-header";

            // Present needs only the host identity, renderable flags and QPC
            // timestamp. All are in the fixed 40-byte prefix; copying the
            // full 280-byte pose (including FOV and unused runtime text)
            // every frame causes needless shared-cacheline traffic.
            constexpr std::size_t R23HostFreshSnapshotBytes =
                offsetof(OutRunVR::SharedPoseState, orientation);
            static_assert(R23HostFreshSnapshotBytes == 40u,
                "host freshness prefix layout changed");
            // Present reads only a coherent 40-byte host prefix. Avoid
            // zero-initializing the unused tail of the pose state each frame.
            struct R23HostFreshHeader
            {
                std::uint32_t magic;
                std::uint32_t protocolVersion;
                std::uint32_t structSize;
                std::uint32_t sequence;
                std::uint32_t hostPid;
                std::uint32_t clientPid;
                std::uint32_t flags;
                std::uint32_t heartbeat;
                std::int64_t sampleQpc;
            };
            static_assert(sizeof(R23HostFreshHeader) == R23HostFreshSnapshotBytes,
                "R23 host freshness prefix must remain exactly 40 bytes");
            static_assert(offsetof(R23HostFreshHeader, sampleQpc) ==
                offsetof(OutRunVR::SharedPoseState, sampleQpc),
                "R23 host freshness sampleQpc layout changed");
            R23HostFreshHeader snap{};
            bool stable = false;
            for (int attempt = 0; attempt < 4; ++attempt)
            {
                const std::uint32_t before = SharedState->sequence;
                if (before & 1u) continue;
                MemoryBarrier();
                std::memcpy(&snap, SharedState, R23HostFreshSnapshotBytes);
                MemoryBarrier();
                const std::uint32_t after = SharedState->sequence;
                if (before == after && !(after & 1u))
                {
                    stable = true;
                    break;
                }
            }
            if (!stable) return "seqlock-busy";
            // Validate the header from the same coherent seqlock snapshot,
            // not from unsequenced reads immediately before copying it.
            if (snap.magic != OutRunVR::SharedMagic ||
                snap.protocolVersion != OutRunVR::SharedProtocolVersion ||
                snap.structSize != sizeof(OutRunVR::SharedPoseState))
                return "mapping-or-header";
            if (!snap.hostPid) return "host-pid-missing";
            if ((snap.flags & OutRunVR::HostAlive) == 0) return "host-alive-off";
            if ((snap.flags & OutRunVR::SessionVisible) == 0) return "session-visible-off";
            if ((snap.flags & OutRunVR::HostShouldRender) == 0) return "should-render-off";
            if (snap.sampleQpc <= 0) return "qpc-invalid";

            // QPC frequency is invariant over a Windows boot. Cache this
            // kernel query rather than repeating it for every game Present.
            static const LONGLONG frequency = []() noexcept {
                LARGE_INTEGER value{};
                return QueryPerformanceFrequency(&value) != FALSE
                    ? value.QuadPart : 0;
            }();
            LARGE_INTEGER now{};
            if (!QueryPerformanceCounter(&now) ||
                frequency <= 0 || now.QuadPart < snap.sampleQpc)
                return "qpc-invalid";
            // Preserve the exact seqlock/QPC sample, but compute the age without
            // multiplying potentially multi-day QPC ticks by 1000 first.
            // Overflow would incorrectly treat a stale host as fresh.
            ageMs = OutRunVR::Ipc::ElapsedQpcMilliseconds(
                snap.sampleQpc, now.QuadPart, frequency);
            if (ageMs < 0)
                return "qpc-invalid";
            if (ageMs > OutRunVR::RuntimeEligibility::HostStaleMs)
                return "sample-stale";
            return "fresh";
        }

        void R23MaybeLogSummary() noexcept
        {
            if (!Settings::VRTelemetry)
                return;
            const ULONGLONG now = GetTickCount64();
            if (now - R23LastSummaryMs < 5000)
                return;
            R23LastSummaryMs = now;
            spdlog::info(
                "VR R23/R25 summary: epoch={} gameDrawSerial={} passiveClear={} authoritativeSeed={} recoveryVrWrites={} stateMismatch={} stateCaptureFail={} baselineReject={} lastReject={} warmup={} stereoAllowed={} recoveryPending={} hostReason={}",
                PresentEpoch, R23GameDrawSerial, R23PassiveClears,
                R23AuthoritativeSeeds, R23RecoveryVrSurfaceWrites,
                R23StateMismatches, R23StateCaptureFailures,
                R23BaselineRejects, R23LastRejectReason,
                OutRunVR::RuntimeEligibility::PoseWarmupAllowed() ? 1 : 0,
                OutRunVR::RuntimeEligibility::StereoAllowed.load(
                    std::memory_order_acquire) ? 1 : 0,
                OutRunVR::RuntimeEligibility::RecoveryPending.load(
                    std::memory_order_acquire) ? 1 : 0,
                R23LastHostReason);
        }

        // Only the native game owns Reset/ResetEx. On loss, retire private
        // resources once and wait for a successful native Present or Reset.
        bool R23NativeBackbufferRestored(IDirect3DDevice9* device) noexcept
        {
            IDirect3DSurface9* back = nullptr;
            IDirect3DSurface9* target = nullptr;
            D3DVIEWPORT9 viewport{};
            D3DSURFACE_DESC desc{};
            const bool valid = device &&
                SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) &&
                back && SUCCEEDED(device->GetRenderTarget(0, &target)) &&
                target == back && SUCCEEDED(back->GetDesc(&desc)) &&
                SUCCEEDED(device->GetViewport(&viewport)) &&
                viewport.Width && viewport.Height &&
                viewport.X <= desc.Width && viewport.Width <= desc.Width - viewport.X &&
                viewport.Y <= desc.Height && viewport.Height <= desc.Height - viewport.Y;
            if (target) target->Release();
            if (back) back->Release();
            return valid;
        }

        HRESULT __stdcall PresentDestR23(IDirect3DDevice9* device,
            const RECT* sourceRect, const RECT* destRect,
            HWND destWindowOverride, const RGNDATA* dirtyRegion)
        {
            const bool gameDevice = IsGameDevice(device) && !InternalStereoPass;
            const HRESULT hr = R23PresentR21Hook.stdcall<HRESULT>(device,
                sourceRect, destRect, destWindowOverride, dirtyRegion);
            if (!gameDevice)
                return hr;

            const bool lost = hr == D3DERR_DEVICELOST || hr == D3DERR_DEVICENOTRESET ||
                hr == D3DERR_DEVICEHUNG || hr == D3DERR_DEVICEREMOVED ||
                hr == D3DERR_DRIVERINTERNALERROR;
            if (lost)
            {
                if (!RendererDeviceLossPending)
                {
                    RendererDeviceLossPending = true;
                    OutRunVR::RuntimeEligibility::SetRendererSafetyBlock(true);
                    FailClosedResetBaselineState();
                    R23ArmWarmupAtPresent = false;
                    R9ReleaseMonoResources();
                    R9ReleaseDepthIdentity();
                    ReleaseStereoResources();
                    OutRunVRRenderer::NotifyGameReset();
                    spdlog::warn("VR R23: native device lost; private GPU resources retired hr=0x{:08X}",
                        static_cast<unsigned>(hr));
                }
                if (hr == D3DERR_DEVICEHUNG || hr == D3DERR_DEVICEREMOVED ||
                    hr == D3DERR_DRIVERINTERNALERROR)
                    RendererRequiresNativeReset = true;
                return hr;
            }

            if (RendererRestorePending || RendererDeviceLossPending)
            {
                FailClosedResetBaselineState();
                R23ArmWarmupAtPresent = false;
                if (FAILED(hr) || RendererRequiresNativeReset ||
                    !R23NativeBackbufferRestored(device) ||
                    OutRunVR::RuntimeEligibility::ExternalSafetyBlock.load(std::memory_order_acquire))
                    return hr;

                // No speculative game-state setters. Rebuild only when the
                // game has restored its own native target and viewport.
                R9ReleaseMonoResources();
                R9ReleaseDepthIdentity();
                ReleaseStereoResources();
                R23DepthClearEpoch = 0;
                R23StencilClearEpoch = 0;
                RendererRestorePending = false;
                RendererDeviceLossPending = false;
                OutRunVR::RuntimeEligibility::SetRendererSafetyBlock(false);
                // The existing two-stage passive baseline remains mandatory.
            }

            // R23 is the final effective Present owner in the layered hook chain.
            // Keep CreateDeviceEx pre-exposure state untouched: initialize private
            // stereo/backbuffer resources only after a real game Present succeeds.
            if (SUCCEEDED(hr) && !StereoResourcesReady &&
                !OutRunVR::RuntimeEligibility::ExternalSafetyBlock.load(std::memory_order_acquire) &&
                !OutRunVR::RuntimeEligibility::RendererSafetyBlock.load(std::memory_order_acquire))
            {
                if (EnsureStereoResources(device))
                {
                    if (!FirstDeferredResourceInitLogged)
                    {
                        FirstDeferredResourceInitLogged = true;
                        spdlog::info(
                            "VR R23 INIT: private eye/backbuffer resources initialized after final game Present; recovery baseline can now identify the main backbuffer");
                    }
                }
                else
                {
                    spdlog::warn(
                        "VR R23 INIT: deferred private eye/backbuffer initialization failed after successful Present; stereo remains theater/fail-closed");
                }
            }

            std::int64_t ageMs = -1;
            const char* reason = R23DiagnoseHostFreshness(ageMs);
            if (std::strcmp(reason, R23LastHostReason) != 0)
            {
                R23LastHostReason = reason;
                spdlog::info(
                    "VR R23/R25 HOST: freshnessReason={} ageMs={} runtimeHostFresh={} renderable={} (hard freshness and transient shouldRender are separate gates)",
                    reason, ageMs,
                    OutRunVR::RuntimeEligibility::HostFresh.load(
                        std::memory_order_acquire) ? 1 : 0,
                    OutRunVR::RuntimeEligibility::HostRenderable.load(
                        std::memory_order_acquire) ? 1 : 0);
            }

            if (R23ArmWarmupAtPresent)
            {
                if (SUCCEEDED(hr) &&
                    OutRunVR::RuntimeEligibility::HostFresh.load(
                        std::memory_order_acquire) &&
                    OutRunVR::RuntimeEligibility::RecoveryPending.load(
                        std::memory_order_acquire))
                {
                    OutRunVR::RuntimeEligibility::ArmRecoveryPoseWarmup();
                    spdlog::info(
                        "VR R23/R25 RESUME: verified passive baseline armed pose warmup after Present; stereo remains closed until a new next-frame authoritative clear");
                }
                R23ArmWarmupAtPresent = false;
            }

            R23LastPresentBeginScene = OutRunVRRenderer::GetBeginSceneCallCount();
            if (!OutRunVR::RuntimeEligibility::HostFresh.load(
                    std::memory_order_acquire))
                R20StereoEligibilityGate.store(false, std::memory_order_release);
            R23MaybeLogSummary();
            return hr;
        }

        void R23RollbackHooks() noexcept
        {
            R23PresentR21Hook = {};
            R23SetRenderTargetR9Hook = {};
            R23DrawIndexedPrimitiveUPR22Hook = {};
            R23DrawPrimitiveUPR22Hook = {};
            R23DrawIndexedPrimitiveR22Hook = {};
            R23DrawPrimitiveR22Hook = {};
            R23ClearR22Hook = {};
        }

        bool R23EnableHooks() noexcept
        {
            SafetyHookInline* hooks[]{
                &R23ClearR22Hook,
                &R23DrawPrimitiveR22Hook,
                &R23DrawIndexedPrimitiveR22Hook,
                &R23DrawPrimitiveUPR22Hook,
                &R23DrawIndexedPrimitiveUPR22Hook,
                &R23SetRenderTargetR9Hook,
                &R23PresentR21Hook
            };
            for (auto* hook : hooks)
            {
                if (!*hook || !hook->enable().has_value())
                    return false;
            }
            return true;
        }

        DWORD WINAPI R23RecoveryInstallThread(void*)
        {
            using State = OutRunVR::RuntimeEligibility::InstallState;
            R23InstallState.store(State::Pending, std::memory_order_release);
            for (int attempt = 0; attempt < 4800; ++attempt)
            {
                if (R9InstallStatus() == R9InstallStatusValue::Failed ||
                    R13InstallStatus() == R13InstallStatusValue::Failed ||
                    R20InstallStatus() == State::Failed ||
                    R21InstallStatus() == State::Failed ||
                    R22InstallStatus() == State::Failed)
                {
                    R23InstallState.store(State::Failed, std::memory_order_release);
                    OutRunVR::RuntimeEligibility::MarkSafetyOverlayUnavailable();
                    R20StereoEligibilityGate.store(false, std::memory_order_release);
                    HookManager::ReportAsyncResult(
                        "OpenXRVRRecoveryBaselineR23", false);
                    spdlog::error(
                        "VR R23/R25: prerequisite overlay FAILED; authoritative recovery remains fail-closed");
                    return 0;
                }

                if (R22InstallStatus() == State::Ready)
                {
                    const auto disabled = safetyhook::InlineHook::StartDisabled;
                    R23ClearR22Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&ClearDestR22), ClearDestR23,
                        disabled);
                    R23DrawPrimitiveR22Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawPrimitiveDestR22),
                        DrawPrimitiveDestR23, disabled);
                    R23DrawIndexedPrimitiveR22Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawIndexedPrimitiveDestR22),
                        DrawIndexedPrimitiveDestR23, disabled);
                    R23DrawPrimitiveUPR22Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawPrimitiveUPDestR22),
                        DrawPrimitiveUPDestR23, disabled);
                    R23DrawIndexedPrimitiveUPR22Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawIndexedPrimitiveUPDestR22),
                        DrawIndexedPrimitiveUPDestR23, disabled);
                    R23SetRenderTargetR9Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&SetRenderTargetDestR9),
                        SetRenderTargetDestR23, disabled);
                    R23PresentR21Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&PresentDestR21), PresentDestR23,
                        disabled);

                    if (!R23EnableHooks())
                    {
                        R23RollbackHooks();
                        R23InstallState.store(State::Failed, std::memory_order_release);
                        OutRunVR::RuntimeEligibility::MarkSafetyOverlayUnavailable();
                        R20StereoEligibilityGate.store(false, std::memory_order_release);
                        HookManager::ReportAsyncResult(
                            "OpenXRVRRecoveryBaselineR23", false);
                        spdlog::error(
                            "VR R23/R25: disabled-first recovery/state/draw/present transaction failed; stereo remains fail-closed");
                        return 0;
                    }

                    OutRunVR::State::D3D9RasterSnapshot initial{};
                    if (IDirect3DDevice9* device =
                            StereoInstalledDevice.load(std::memory_order_acquire))
                        R23CaptureActualGameState(device, initial, "install", true);

                    OutRunVR::RuntimeEligibility::MarkSafetyOverlayInstalled();
                    R20StereoEligibilityGate.store(false, std::memory_order_release);
                    R23LastPresentBeginScene =
                        OutRunVRRenderer::GetBeginSceneCallCount();
                    R23InstallState.store(State::Ready, std::memory_order_release);
                    HookManager::ReportAsyncResult(
                        "OpenXRVRRecoveryBaselineR23", true);
                    spdlog::info(
                        "VR R23 GAME: single-owner live-state recovery baseline ACTIVE; passive Clear=original-once, top-level gameDrawSerial includes gate-closed draws, first seed waits for next-frame fresh pose");
                    return 0;
                }
                Sleep(25);
            }

            R23InstallState.store(State::Failed, std::memory_order_release);
            OutRunVR::RuntimeEligibility::MarkSafetyOverlayUnavailable();
            R20StereoEligibilityGate.store(false, std::memory_order_release);
            HookManager::ReportAsyncResult(
                "OpenXRVRRecoveryBaselineR23", false);
            spdlog::error(
                "VR R23/R25: timed out waiting for R22 safety overlay; stereo kept fail-closed");
            return 0;
        }

        class VRRecoveryBaselineR23Hook final : public Hook
        {
        public:
            std::string_view description() override
            {
                return "OpenXRVRRecoveryBaselineR23";
            }
            bool validate() override { return true; }
            bool apply() override
            {
                using State = OutRunVR::RuntimeEligibility::InstallState;
                R23InstallState.store(State::Pending, std::memory_order_release);
                OutRunVR::RuntimeEligibility::MarkSafetyOverlayUnavailable();
                R20StereoEligibilityGate.store(false, std::memory_order_release);

                HANDLE thread = CreateThread(nullptr, 0,
                    R23RecoveryInstallThread, nullptr, 0, nullptr);
                if (!thread)
                {
                    R23InstallState.store(State::Failed, std::memory_order_release);
                    OutRunVR::RuntimeEligibility::MarkSafetyOverlayUnavailable();
                    R20StereoEligibilityGate.store(false, std::memory_order_release);
                    return false;
                }
                CloseHandle(thread);
                return true;
            }
            static VRRecoveryBaselineR23Hook instance;
        };

        VRRecoveryBaselineR23Hook VRRecoveryBaselineR23Hook::instance;
    }

    inline void InvalidateLiveStateSample() noexcept
    {
        R23LastStateSampleDrawSerial = 0;
        R23LastStateSampleEpoch = 0;
    }

    void NotifyTopLevelDraw(IDirect3DDevice9* device) noexcept
    {
        R23BeforeTopLevelDraw(device);
    }

    inline std::uint64_t TopLevelDrawSerial() noexcept
    {
        return R23GameDrawSerial;
    }

    std::uint64_t GetTopLevelDrawSerial() noexcept
    {
        return TopLevelDrawSerial();
    }
    // R23 is common to both R26+HUD safety and the native R29/R33 chain.
    // Keep COM surfaces private: the renderer receives a single fail-closed
    // ownership result, not a cached backbuffer pointer.
    bool R23GameWvpTargetEligible() noexcept
    {
        return TargetIsBackBuffer() && !AnyAuxRenderTargetActive();
    }

    // F11 is compiled even in the default R26 safe-draw comparison, where
    // the R29 owner translation unit does not exist. Both chains include R23.
    // Export only two published sizes, never a shared-memory pointer or owner.
    // Read one complete OpenXR host publication while source geometry changes.
    // Both R26 comparison and R29 full backend compile this common R23 owner.
    bool R23TryGetPublishedEyeExtentPair(std::uint32_t out[4]) noexcept
    {
        if (!out)
            return false;
        out[0] = out[1] = out[2] = out[3] = 0;
        const auto* shared = SharedState;
        if (!shared)
            return false;
        for (unsigned attempt = 0; attempt < 4u; ++attempt)
        {
            const std::uint32_t before = shared->sequence;
            if (before & 1u)
                continue;
            MemoryBarrier();
            const auto magic = shared->magic;
            const auto version = shared->protocolVersion;
            const auto size = shared->structSize;
            const auto lw = shared->recommendedWidth[0];
            const auto lh = shared->recommendedHeight[0];
            const auto rw = shared->recommendedWidth[1];
            const auto rh = shared->recommendedHeight[1];
            MemoryBarrier();
            const std::uint32_t after = shared->sequence;
            if (before != after || (after & 1u))
                continue;
            if (magic != OutRunVR::SharedMagic ||
                version != OutRunVR::SharedProtocolVersion ||
                size != sizeof(OutRunVR::SharedPoseState) ||
                lw < 640u || lh < 480u || rw < 640u || rh < 480u ||
                lw > 8192u || lh > 8192u || rw > 8192u || rh > 8192u)
                return false;
            out[0] = lw;
            out[1] = lh;
            out[2] = rw;
            out[3] = rh;
            return true;
        }
        return false;
    }

    bool R23TryGetPublishedEyeExtent(std::uint32_t eye,
        std::uint32_t& width, std::uint32_t& height) noexcept
    {
        width = 0;
        height = 0;
        if (eye >= 2u)
            return false;
        // The single-eye helper cannot read a producer-mutated SharedPoseState
        // directly: ResetEx/resize might join a width and height from different
        // publication epochs. Pair read validates protocol/bounds and one
        // complete even seqlock generation before exposing either eye.
        std::uint32_t pair[4]{};
        if (!R23TryGetPublishedEyeExtentPair(pair))
            return false;
        width = pair[eye * 2u];
        height = pair[eye * 2u + 1u];
        return true;
    }
}
