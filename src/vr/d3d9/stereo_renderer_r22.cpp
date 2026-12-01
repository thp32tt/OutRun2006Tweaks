// R22 pre-hardware-test hardening overlay.
//
// Keeps the R21/R20/R13/R9 implementation intact while closing review gaps
// that are easiest to enforce at the final game-side callback boundary:
//   * preserve the game's viewport/scissor state across internal replay;
//   * shadow viewport/scissor state instead of querying D3D9 on every draw;
//   * validate every first stereo seed against one depth/stencil baseline;
//   * make the R21 game-local host-liveness gate authoritative;
//   * after D3D9 Reset, require a new host-fresh verified baseline;
//   * install every overlay hook disabled-first and publish READY only after the
//     complete callback transaction is enabled.

#include "stereo_renderer_r21.cpp"
#include "../state/d3d9_raster_state.hpp"
#include "../state/state_block_tracker.hpp"
#include "../state/state_block_events.hpp"

namespace OutRunVRStereo
{
    namespace
    {
        constexpr std::size_t R22SetViewportVtableIndex = 47;
        constexpr std::size_t R22SetRenderStateVtableIndex = 57;
        constexpr std::size_t R22CreateStateBlockVtableIndex = 59;
        constexpr std::size_t R22BeginStateBlockVtableIndex = 60;
        constexpr std::size_t R22EndStateBlockVtableIndex = 61;
        constexpr std::size_t R22SetScissorRectVtableIndex = 75;
        constexpr std::size_t R22StateBlockApplyVtableIndex = 5;

        SafetyHookInline R22SetViewportHook{};
        SafetyHookInline R22SetRenderStateHook{};
        SafetyHookInline R22SetScissorRectHook{};
        SafetyHookInline R22CreateStateBlockHook{};
        SafetyHookInline R22BeginStateBlockHook{};
        SafetyHookInline R22EndStateBlockHook{};
        SafetyHookInline R22StateBlockApplyHook{};
        void* R22StateBlockApplyTarget = nullptr;
        SafetyHookInline R22ResetR13Hook{};
        SafetyHookInline R22ClearR20Hook{};
        SafetyHookInline R22DrawPrimitiveR9Hook{};
        SafetyHookInline R22DrawIndexedPrimitiveR9Hook{};
        SafetyHookInline R22DrawPrimitiveUPR9Hook{};
        SafetyHookInline R22DrawIndexedPrimitiveUPR9Hook{};
        std::atomic<OutRunVR::RuntimeEligibility::InstallState> R22InstallState{
            OutRunVR::RuntimeEligibility::InstallState::Pending };

        using R22ScissorSnapshot = OutRunVR::State::D3D9RasterSnapshot;

        thread_local R22ScissorSnapshot R22GameScissor{};
        thread_local R22ScissorSnapshot R22ShadowState{};
        thread_local std::uint32_t R22InternalReplayDepth = 0;
        thread_local std::uint64_t R22ReplayGeneration = 0;
        thread_local std::pair<std::uint64_t,std::uint64_t> R22ReplayFrame{};
        thread_local bool R22InternalViewportTouched = false;
        // Tracks mutations inside a draw replay that actually require the final
        // scissor restore; untouched mono/fallback draws can avoid two D3D9
        // render-state submissions without weakening the right-eye path.
        thread_local bool R22InternalRasterTouched = false;

        std::uint64_t R22DepthClearEpoch = 0;
        std::uint64_t R22DepthClearDrawSerial = 0;
        std::uint64_t R22DepthClearGeneration = 0;
        std::uint64_t R22StencilClearEpoch = 0;
        std::uint64_t R22StencilClearDrawSerial = 0;
        std::uint64_t R22StencilClearGeneration = 0;
        std::uint64_t R22RejectedInitialSeeds = 0;
        std::uint64_t R22ReplayStateCaptureFailures = 0;
        std::uint64_t R22ReplayStateGetterFallbacks = 0;
#if defined(OUTRUN_VR_FORCE_LIVE_RASTER_COMPARE)
        std::uint64_t R22ForcedLiveRasterSamples = 0;
        bool R22FirstForcedLiveRasterLogged = false;
#endif
        bool R22FirstSeedRejectLogged = false;
        bool R22FirstReplayStateCaptureFailureLogged = false;
        bool R22FirstAlternateStateBlockLogged = false;

        void R22FailClosedEligibility() noexcept
        {
            OutRunVR::RuntimeEligibility::FailClosed();
            R20StereoEligibilityGate.store(false, std::memory_order_release);
            R9StereoSeeded = false;
            R9MonoSeeded = false;
        }

        void R22ResetBaselineTracking() noexcept
        {
            R20DepthClearEpoch = 0;
            R20DepthClearDrawSerial = 0;
            R20DepthClearGeneration = 0;
            R20StencilClearEpoch = 0;
            R20StencilClearDrawSerial = 0;
            R20StencilClearGeneration = 0;
            R22DepthClearEpoch = 0;
            R22DepthClearDrawSerial = 0;
            R22DepthClearGeneration = 0;
            R22StencilClearEpoch = 0;
            R22StencilClearDrawSerial = 0;
            R22StencilClearGeneration = 0;
        }

        bool R22CaptureGameScissor(IDirect3DDevice9* device,
            R22ScissorSnapshot& out) noexcept
        {
            const auto generation=R7EyeStateGeneration();
            const auto frame=R7EyeStateFrame();
            auto current=[&](){return generation==R7EyeStateGeneration()&&frame==R7EyeStateFrame();};
            R22ScissorSnapshot captured{};
            out = {};
            if (!device || FAILED(device->GetViewport(&captured.viewport)) || !current() ||
                FAILED(device->GetScissorRect(&captured.rect)) || !current() ||
                FAILED(device->GetRenderState(D3DRS_SCISSORTESTENABLE, &captured.enabled)) || !current())
                return false;
            captured.viewportValid = captured.rectValid = captured.enableValid = true;
            out=captured;
            return true;
        }

        bool R22PrimeShadowState(IDirect3DDevice9* device) noexcept
        {
            const auto generation=R7EyeStateGeneration();
            const auto frame=R7EyeStateFrame();
            R22ScissorSnapshot captured{};
            if (!R22CaptureGameScissor(device, captured))
            {
                if(generation==R7EyeStateGeneration()&&frame==R7EyeStateFrame())R22ShadowState = {};
                return false;
            }
            R22ShadowState = captured;
            return true;
        }

        void R22ResynchronizeShaderEpoch(IDirect3DDevice9* device) noexcept
        {
            IDirect3DVertexShader9* shader = nullptr;
            const HRESULT hr = device
                ? device->GetVertexShader(&shader) : D3DERR_INVALIDCALL;
            const std::uintptr_t identity = SUCCEEDED(hr)
                ? reinterpret_cast<std::uintptr_t>(shader) : 0;
            if (shader) shader->Release();
            const std::uintptr_t previous =
                CurrentVertexShaderIdentity.exchange(
                    identity, std::memory_order_acq_rel);
            if (previous != identity)
            {
                std::uint64_t serial =
                    VertexShaderSerial.fetch_add(1, std::memory_order_acq_rel) + 1;
                if (serial == 0)
                    VertexShaderSerial.fetch_add(1, std::memory_order_acq_rel);
            }
        }

        void R22InvalidateAfterStateBlockApply(
            IDirect3DDevice9* device) noexcept
        {
            R22ShadowState = {};
            InvalidateTrackedRenderStates();
            R22ResynchronizeShaderEpoch(device);
            // Re-prime once at the Apply boundary instead of paying
            // GetViewport/GetScissorRect/GetRenderState on subsequent draws.
            if (!R22PrimeShadowState(device))
                OutRunVR::State::StateBlockTracker::SetR22Reliable(false);
        }

        HRESULT __stdcall R22StateBlockApplyDest(IDirect3DStateBlock9* block)
        {
            const HRESULT hr =
                R22StateBlockApplyHook.stdcall<HRESULT>(block);
            IDirect3DDevice9* device = nullptr;
            if (block && SUCCEEDED(block->GetDevice(&device)) && device)
            {
                if (IsGameDevice(device))
                {
                    // StateBlock::Apply bypasses tracked render-state setters.
                    // Preserve the outer replay's original scissor restore.
                    if (SUCCEEDED(hr) && R22InternalReplayDepth)
                        R22InternalRasterTouched = true;
                    if (SUCCEEDED(hr))
                        R22InvalidateAfterStateBlockApply(device);
                    OutRunVR::State::StateBlockEvents::NotifyApply(device, hr);
                }
                device->Release();
            }
            else
            {
                OutRunVR::State::StateBlockTracker::SetR22Reliable(false);
                OutRunVR::State::StateBlockTracker::MarkCoverageLost();
            }
            return hr;
        }

        bool R22EnsureStateBlockApplyHook(
            IDirect3DStateBlock9* block) noexcept
        {
            if (!block)
            {
                OutRunVR::State::StateBlockTracker::SetR22Reliable(false);
                OutRunVR::State::StateBlockTracker::MarkCoverageLost();
                return false;
            }
            void** vtable = *reinterpret_cast<void***>(block);
            if (!vtable)
            {
                OutRunVR::State::StateBlockTracker::SetR22Reliable(false);
                OutRunVR::State::StateBlockTracker::MarkCoverageLost();
                return false;
            }
            void* target = vtable[R22StateBlockApplyVtableIndex];
            if (R22StateBlockApplyHook)
            {
                const bool same = R22StateBlockApplyTarget == target;
                if (!same)
                {
                    OutRunVR::State::StateBlockTracker::SetR22Reliable(false);
                    OutRunVR::State::StateBlockTracker::MarkCoverageLost();
                    if (!R22FirstAlternateStateBlockLogged)
                    {
                        R22FirstAlternateStateBlockLogged = true;
                        spdlog::warn(
                            "VR STATE: alternate StateBlock::Apply implementation observed; shared fast-path trust is disabled for the process");
                    }
                }
                return same;
            }
            R22StateBlockApplyHook = safetyhook::create_inline(
                target, R22StateBlockApplyDest,
                safetyhook::InlineHook::StartDisabled);
            if (!R22StateBlockApplyHook ||
                !R22StateBlockApplyHook.enable().has_value())
            {
                R22StateBlockApplyHook = {};
                R22StateBlockApplyTarget = nullptr;
                OutRunVR::State::StateBlockTracker::SetR22Reliable(false);
                OutRunVR::State::StateBlockTracker::MarkCoverageLost();
                return false;
            }
            R22StateBlockApplyTarget = target;
            OutRunVR::State::StateBlockTracker::SetR22Reliable(true);
            spdlog::info(
                "VR R46 STATE: StateBlock::Apply interception proven; viewport/scissor/render-state caches invalidate at Apply boundary");
            return true;
        }

        HRESULT __stdcall CreateStateBlockDestR22(IDirect3DDevice9* device,
            D3DSTATEBLOCKTYPE type, IDirect3DStateBlock9** block)
        {
            const HRESULT hr = R22CreateStateBlockHook.stdcall<HRESULT>(
                device, type, block);
            if (SUCCEEDED(hr) && IsGameDevice(device) && block && *block)
                R22EnsureStateBlockApplyHook(*block);
            return hr;
        }

        HRESULT __stdcall BeginStateBlockDestR22(IDirect3DDevice9* device)
        {
            const HRESULT hr =
                R22BeginStateBlockHook.stdcall<HRESULT>(device);
            if (SUCCEEDED(hr) && IsGameDevice(device) && !InternalStereoPass)
            {
                R22ShadowState = {};
                InvalidateTrackedRenderStates();
                OutRunVR::State::StateBlockEvents::NotifyBegin(device);
            }
            return hr;
        }

        HRESULT __stdcall EndStateBlockDestR22(IDirect3DDevice9* device,
            IDirect3DStateBlock9** block)
        {
            const HRESULT hr =
                R22EndStateBlockHook.stdcall<HRESULT>(device, block);
            const bool game = IsGameDevice(device);
            const bool recording =
                OutRunVR::State::StateBlockTracker::Recording();
            if (game && !InternalStereoPass)
            {
                R22ShadowState = {};
                InvalidateTrackedRenderStates();
            }
            if (game && (!InternalStereoPass || recording))
            {
                OutRunVR::State::StateBlockEvents::NotifyEnd(device, hr);
                if (SUCCEEDED(hr) && block && *block)
                    R22EnsureStateBlockApplyHook(*block);
            }
            return hr;
        }

        bool R22SnapshotShadowedGameState(IDirect3DDevice9* device,
            R22ScissorSnapshot& out) noexcept
        {
#if defined(OUTRUN_VR_FORCE_LIVE_RASTER_COMPARE)
            // C1/C2 raster-correctness comparison: these short chains exclude
            // R31's StateBlock::Apply interception. OutRun applies StateBlocks
            // without traversing SetViewport/SetScissorRect/SetRenderState, so
            // trusting R22ShadowState can replay an old enabled scissor into the
            // RIGHT eye. That leaves rectangular pieces of the baseline/previous
            // image untouched while the LEFT eye remains correct.
            //
            // Read the three raster values at the outer replay boundary instead.
            // This intentionally trades some CPU time for an authoritative A/B
            // result. Once confirmed on hardware we can replace the getters with
            // a small StateBlock generation tracker without re-enabling R31-R34.
            ++R22ReplayStateGetterFallbacks;
            ++R22ForcedLiveRasterSamples;
            const auto generation=R7EyeStateGeneration();
            const auto frame=R7EyeStateFrame();
            if (!R22CaptureGameScissor(device, out))
            {
                if(generation==R7EyeStateGeneration()&&frame==R7EyeStateFrame())R22ShadowState = {};
                return false;
            }
            R22ShadowState = out;
            if (!R22FirstForcedLiveRasterLogged)
            {
                R22FirstForcedLiveRasterLogged = true;
                spdlog::warn(
                    "VR C1/C2 RASTER FIX: live viewport/scissor/SCISSORTEST sampled at every stereo replay; stale StateBlock raster cache cannot clip the RIGHT eye");
            }
            return true;
#else
            if (R22ShadowState.Valid())
            {
                out = R22ShadowState;
                return true;
            }
            ++R22ReplayStateGetterFallbacks;
            if (!R22CaptureGameScissor(device, out))
                return false;
            R22ShadowState = out;
            return true;
#endif
        }

        bool R22ApplyGameScissor(IDirect3DDevice9* device,
            const R22ScissorSnapshot& state, std::uint64_t generation,
            std::pair<std::uint64_t,std::uint64_t> frame) noexcept
        {
            auto current=[&](){return R7EyeStateGeneration()==generation&&R7EyeStateFrame()==frame;};
            if (!device || !state.Valid() || !current())
                return false;
            bool ok = true;
            if (FAILED(device->SetScissorRect(&state.rect)))
                ok = false;
            if(!current())return false;
            if (FAILED(device->SetRenderState(
                    D3DRS_SCISSORTESTENABLE, state.enabled)))
                ok = false;
            return ok&&current();
        }

        struct R22ReplayScope
        {
            IDirect3DDevice9* device = nullptr;
            bool outer = false;
            bool stateValid = false;
            std::uint64_t generation=0;
            std::pair<std::uint64_t,std::uint64_t> frame{};
            bool Current() const noexcept {return generation==R7EyeStateGeneration()&&frame==R7EyeStateFrame();}

            explicit R22ReplayScope(IDirect3DDevice9* d) noexcept : device(d),generation(R7EyeStateGeneration()),frame(R7EyeStateFrame())
            {
                outer = R22InternalReplayDepth++ == 0;
                if (outer)
                {
                    R22ReplayGeneration=generation;R22ReplayFrame=frame;
                    R22InternalViewportTouched = false;
                    R22InternalRasterTouched = false;
                    R22ScissorSnapshot captured{};
                    stateValid = R22SnapshotShadowedGameState(device,captured)&&Current();
                    if(stateValid)R22GameScissor=captured;
                }
                else
                    stateValid = R22ReplayGeneration==generation&&R22ReplayFrame==frame&&R22GameScissor.Valid();
            }

            ~R22ReplayScope()
            {
                if (R22InternalReplayDepth)
                    --R22InternalReplayDepth;
                if (outer)
                {
                    bool restored = true;
                    if (stateValid&&Current()&&R22GameScissor.Valid())
                    {
                        // SetViewportDestR22 intentionally restores only scissor state
                        // while an internal eye pass is active. Restoring the viewport
                        // there would immediately undo the eye-specific viewport and can
                        // recurse through the detour. Once the complete outer replay has
                        // returned, use the SafetyHook trampoline to restore the game's
                        // original viewport without re-entering SetViewportDestR22.
                        if (R22InternalViewportTouched &&
                            (!R22SetViewportHook ||
                             FAILED(R22SetViewportHook.stdcall<HRESULT>(
                                 device, &R22GameScissor.viewport))))
                        {
                            restored = false;
                        }
                        // Every stereo viewport switch is still restored. Only a
                        // draw that neither switched viewport nor changed the
                        // scissor state can skip redundant state submissions.
                        if (Current()&&(R22InternalViewportTouched || R22InternalRasterTouched))
                        {
                            if (!R22ApplyGameScissor(device, R22GameScissor,generation,frame))
                                restored = false;
                        }
                    }
                    if (!restored&&Current())
                    {
                        R20CancelInitialSeed(device);
                        R9MonoBackupGap = true;
                        NoteRestoreFailure("R22 final viewport/scissor restore");
                    }
                    R22InternalViewportTouched = false;
                    R22InternalRasterTouched = false;
                    R22ReplayGeneration=0;R22ReplayFrame={};
                    R22GameScissor = {};
                }
            }
        };

        void R22FailClosedReplayState(IDirect3DDevice9* device,
            const char* site) noexcept
        {
            ++R22ReplayStateCaptureFailures;
            R20CancelInitialSeed(device);
            R9MonoBackupGap = true;
            R9Poison(OutRunVR::StereoFailureViewportUnavailable, site);
            if (!R22FirstReplayStateCaptureFailureLogged)
            {
                R22FirstReplayStateCaptureFailureLogged = true;
                spdlog::warn(
                    "VR R22 FAIL-CLOSED: unable to capture viewport/scissor state; stereo replay disabled until a new verified baseline");
            }
        }

        HRESULT __stdcall SetViewportDestR22(IDirect3DDevice9* device,
            const D3DVIEWPORT9* viewport)
        {
            const auto generation=R7EyeStateGeneration();
            const auto frame=R7EyeStateFrame();
            const HRESULT hr = R22SetViewportHook.stdcall<HRESULT>(device, viewport);
            if (generation==R7EyeStateGeneration()&&frame==R7EyeStateFrame()&&SUCCEEDED(hr) && IsGameDevice(device))
            {
                if (!InternalStereoPass && viewport)
                {
                    R22ShadowState.viewport = *viewport;
                    R22ShadowState.viewportValid = true;
                }
                else if (InternalStereoPass && R22InternalReplayDepth &&
                    R22ReplayGeneration==generation&&R22ReplayFrame==frame&&R22GameScissor.Valid())
                {
                    R22InternalViewportTouched = true;
                    if (!R22ApplyGameScissor(device, R22GameScissor,generation,frame)&&
                        generation==R7EyeStateGeneration()&&frame==R7EyeStateFrame())
                        NoteRestoreFailure("R22 scissor replay");
                }
            }
            return hr;
        }

        HRESULT __stdcall SetScissorRectDestR22(IDirect3DDevice9* device,
            const RECT* rect)
        {
            const auto generation=R7EyeStateGeneration();
            const auto frame=R7EyeStateFrame();
            const HRESULT hr = R22SetScissorRectHook.stdcall<HRESULT>(device, rect);
            if((generation!=R7EyeStateGeneration()||frame!=R7EyeStateFrame()))return hr;
            if (SUCCEEDED(hr) && R22InternalReplayDepth && R22ReplayGeneration==generation&&R22ReplayFrame==frame&& IsGameDevice(device))
                R22InternalRasterTouched = true;
            if (SUCCEEDED(hr) && IsGameDevice(device) && !InternalStereoPass && rect)
            {
                R22ShadowState.rect = *rect;
                R22ShadowState.rectValid = true;
            }
            return hr;
        }

        HRESULT __stdcall SetRenderStateDestR22(IDirect3DDevice9* device,
            D3DRENDERSTATETYPE state, DWORD value)
        {
            const auto generation=R7EyeStateGeneration();
            const auto frame=R7EyeStateFrame();
            const HRESULT hr = R22SetRenderStateHook.stdcall<HRESULT>(device, state, value);
            if((generation!=R7EyeStateGeneration()||frame!=R7EyeStateFrame()))return hr;
            if (SUCCEEDED(hr) && R22InternalReplayDepth && R22ReplayGeneration==generation&&R22ReplayFrame==frame&&
                state == D3DRS_SCISSORTESTENABLE && IsGameDevice(device))
                R22InternalRasterTouched = true;
            if (SUCCEEDED(hr) && IsGameDevice(device) && !InternalStereoPass &&
                state == D3DRS_SCISSORTESTENABLE)
            {
                R22ShadowState.enabled = value;
                R22ShadowState.enableValid = true;
            }
            return hr;
        }

        bool R22RectCoversBackbuffer(const RECT& r) noexcept
        {
            return r.left <= 0 && r.top <= 0 &&
                r.right >= static_cast<LONG>(BackBufferDesc.Width) &&
                r.bottom >= static_cast<LONG>(BackBufferDesc.Height);
        }

        bool R22GameClearCoversBackbuffer(DWORD count,
            const D3DRECT* rects, const R22ScissorSnapshot& state) noexcept
        {
            if (!state.Valid() || !BackBufferDesc.Width || !BackBufferDesc.Height)
                return false;
            if (state.viewport.X != 0 || state.viewport.Y != 0 ||
                state.viewport.Width != BackBufferDesc.Width ||
                state.viewport.Height != BackBufferDesc.Height)
                return false;
            if (state.enabled && !R22RectCoversBackbuffer(state.rect))
                return false;
            if (count == 0)
                return true;
            if (!rects)
                return false;
            for (DWORD i = 0; i < count; ++i)
            {
                const auto& r = rects[i];
                if (r.x1 <= 0 && r.y1 <= 0 &&
                    r.x2 >= static_cast<LONG>(BackBufferDesc.Width) &&
                    r.y2 >= static_cast<LONG>(BackBufferDesc.Height))
                    return true;
            }
            return false;
        }

        void R22ObserveDepthBaseline(bool gameMainTarget, bool fullGameClear,
            DWORD flags, HRESULT hr) noexcept
        {
            if (FAILED(hr) || !gameMainTarget || !fullGameClear ||
                R9DeferredDepth || !R9CurrentDepthCanMirror() ||
                !R9MonoDepth || R9MonoBackupGap)
                return;

            if ((flags & D3DCLEAR_ZBUFFER) != 0)
            {
                R22DepthClearEpoch = PresentEpoch;
                R22DepthClearDrawSerial = R9DrawCalls;
                R22DepthClearGeneration = R9MainDepthGeneration;
            }
            if ((flags & D3DCLEAR_STENCIL) != 0)
            {
                R22StencilClearEpoch = PresentEpoch;
                R22StencilClearDrawSerial = R9DrawCalls;
                R22StencilClearGeneration = R9MainDepthGeneration;
            }
        }

        bool R22InitialDepthBaselineSafe(IDirect3DDevice9* device) noexcept
        {
            if (!TrackedDepthStencil)
                return true;
            const bool depthSafe =
                R22DepthClearEpoch == PresentEpoch &&
                R22DepthClearDrawSerial == R9DrawCalls &&
                R22DepthClearGeneration == R9MainDepthGeneration &&
                R9MonoDepth != nullptr;
            if (!depthSafe)
                return false;
            if (!StencilTestActive(device))
                return true;
            return R22StencilClearEpoch == PresentEpoch &&
                R22StencilClearDrawSerial == R9DrawCalls &&
                R22StencilClearGeneration == R9MainDepthGeneration;
        }

        void R22CancelUnsafeFirstSeed(IDirect3DDevice9* device,
            bool seededBefore, bool fullGameClear) noexcept
        {
            if (seededBefore || !R9StereoSeeded)
                return;
            if (fullGameClear && R22InitialDepthBaselineSafe(device))
                return;

            R20CancelInitialSeed(device);
            ++R22RejectedInitialSeeds;
            if (!R22FirstSeedRejectLogged)
            {
                R22FirstSeedRejectLogged = true;
                spdlog::warn(
                    "VR R22: initial stereo seed rejected; common WVP/stereo eligibility rolled back because game-state full-clear/scissor or depth-stencil baseline was not synchronized");
            }
        }

        bool R22StereoCallbacksEligible() noexcept
        {
            return R20StereoEligibilityGate.load(std::memory_order_acquire);
        }

        HRESULT __stdcall ResetDestR22(IDirect3DDevice9* device,
            D3DPRESENT_PARAMETERS* params)
        {
            const bool gameDevice = IsGameDevice(device);
            if (gameDevice)
            {
                R22FailClosedEligibility();
                R22ResetBaselineTracking();
                R22ShadowState = {};
                spdlog::info(
                    "VR R22 RESET: common eligibility closed; waiting for a new host-fresh verified color/depth baseline");
            }
            const HRESULT hr = R22ResetR13Hook.stdcall<HRESULT>(device, params);
            if (gameDevice && SUCCEEDED(hr))
                R22PrimeShadowState(device);
            return hr;
        }

        HRESULT __stdcall ClearDestR22(IDirect3DDevice9* device, DWORD count,
            const D3DRECT* rects, DWORD flags, D3DCOLOR color, float z,
            DWORD stencil)
        {
            if (!IsGameDevice(device) || InternalStereoPass)
                return R22ClearR20Hook.stdcall<HRESULT>(
                    device, count, rects, flags, color, z, stencil);

            if (!R22StereoCallbacksEligible())
                return R7ExecuteUnmirroredGameRaster(device,[&](){
                    return ClearHook.stdcall<HRESULT>(
                    device, count, rects, flags, color, z, stencil);
                },true,flags);

            R22ReplayScope replay(device);
            if(!replay.Current())return E_FAIL;
            if (!replay.stateValid)
            {
                R22FailClosedReplayState(device, "R22/Clear/scissor-capture");
                return R7ExecuteUnmirroredGameRaster(device,[&](){
                    return ClearHook.stdcall<HRESULT>(
                    device, count, rects, flags, color, z, stencil);
                },true,flags);
            }

            const bool mainBefore = TargetIsBackBuffer();
            const bool seedBefore = R9StereoSeeded;
            const bool depthSyncBefore = RightDepthSynchronized;
            const bool stencilSyncBefore = RightStencilSynchronized;
            const bool fullGameClear = R22GameClearCoversBackbuffer(
                count, rects, R22GameScissor);

            const HRESULT hr = R22ClearR20Hook.stdcall<HRESULT>(
                device, count, rects, flags, color, z, stencil);

            if(!replay.Current())return hr;
            R22ObserveDepthBaseline(mainBefore, fullGameClear, flags, hr);

            if (SUCCEEDED(hr) && mainBefore && !fullGameClear)
            {
                if ((flags & D3DCLEAR_ZBUFFER) != 0)
                    RightDepthSynchronized = depthSyncBefore;
                if ((flags & D3DCLEAR_STENCIL) != 0)
                    RightStencilSynchronized = stencilSyncBefore;
            }

            R22CancelUnsafeFirstSeed(device, seedBefore, fullGameClear);
            return hr;
        }

        HRESULT __stdcall DrawPrimitiveDestR22(IDirect3DDevice9* device,
            D3DPRIMITIVETYPE type, UINT startVertex, UINT primitiveCount)
        {
            if (!IsGameDevice(device) || InternalStereoPass)
                return R22DrawPrimitiveR9Hook.stdcall<HRESULT>(
                    device, type, startVertex, primitiveCount);
            if (!R22StereoCallbacksEligible())
                return R7ExecuteUnmirroredGameRaster(device,[&](){
                    return DrawPrimitiveHook.stdcall<HRESULT>(
                    device, type, startVertex, primitiveCount);
                });
            R22ReplayScope replay(device);
            if(!replay.Current())return E_FAIL;
            if (!replay.stateValid)
            {
                R22FailClosedReplayState(device, "R22/DrawPrimitive/scissor-capture");
                return R7ExecuteUnmirroredGameRaster(device,[&](){
                    return DrawPrimitiveHook.stdcall<HRESULT>(
                    device, type, startVertex, primitiveCount);
                });
            }
            return R22DrawPrimitiveR9Hook.stdcall<HRESULT>(
                device, type, startVertex, primitiveCount);
        }

        HRESULT __stdcall DrawIndexedPrimitiveDestR22(IDirect3DDevice9* device,
            D3DPRIMITIVETYPE type, INT baseVertexIndex, UINT minVertexIndex,
            UINT numVertices, UINT startIndex, UINT primitiveCount)
        {
            if (!IsGameDevice(device) || InternalStereoPass)
                return R22DrawIndexedPrimitiveR9Hook.stdcall<HRESULT>(device, type,
                    baseVertexIndex, minVertexIndex, numVertices, startIndex,
                    primitiveCount);
            if (!R22StereoCallbacksEligible())
                return R7ExecuteUnmirroredGameRaster(device,[&](){
                    return DrawIndexedPrimitiveHook.stdcall<HRESULT>(device, type,
                    baseVertexIndex, minVertexIndex, numVertices, startIndex,
                    primitiveCount);
                });
            R22ReplayScope replay(device);
            if(!replay.Current())return E_FAIL;
            if (!replay.stateValid)
            {
                R22FailClosedReplayState(device,
                    "R22/DrawIndexedPrimitive/scissor-capture");
                return R7ExecuteUnmirroredGameRaster(device,[&](){
                    return DrawIndexedPrimitiveHook.stdcall<HRESULT>(device, type,
                    baseVertexIndex, minVertexIndex, numVertices, startIndex,
                    primitiveCount);
                });
            }
            return R22DrawIndexedPrimitiveR9Hook.stdcall<HRESULT>(device, type,
                baseVertexIndex, minVertexIndex, numVertices, startIndex,
                primitiveCount);
        }

        HRESULT __stdcall DrawPrimitiveUPDestR22(IDirect3DDevice9* device,
            D3DPRIMITIVETYPE type, UINT primitiveCount, const void* data,
            UINT stride)
        {
            if (!IsGameDevice(device) || InternalStereoPass)
                return R22DrawPrimitiveUPR9Hook.stdcall<HRESULT>(
                    device, type, primitiveCount, data, stride);
            if (!R22StereoCallbacksEligible())
                return R7ExecuteUnmirroredGameRaster(device,[&](){
                    return DrawPrimitiveUPHook.stdcall<HRESULT>(
                    device, type, primitiveCount, data, stride);
                });
            R22ReplayScope replay(device);
            if(!replay.Current())return E_FAIL;
            if (!replay.stateValid)
            {
                R22FailClosedReplayState(device,
                    "R22/DrawPrimitiveUP/scissor-capture");
                return R7ExecuteUnmirroredGameRaster(device,[&](){
                    return DrawPrimitiveUPHook.stdcall<HRESULT>(
                    device, type, primitiveCount, data, stride);
                });
            }
            return R22DrawPrimitiveUPR9Hook.stdcall<HRESULT>(
                device, type, primitiveCount, data, stride);
        }

        HRESULT __stdcall DrawIndexedPrimitiveUPDestR22(IDirect3DDevice9* device,
            D3DPRIMITIVETYPE type, UINT minVertexIndex, UINT numVertices,
            UINT primitiveCount, const void* indexData, D3DFORMAT indexFormat,
            const void* vertexData, UINT stride)
        {
            if (!IsGameDevice(device) || InternalStereoPass)
                return R22DrawIndexedPrimitiveUPR9Hook.stdcall<HRESULT>(device, type,
                    minVertexIndex, numVertices, primitiveCount, indexData,
                    indexFormat, vertexData, stride);
            if (!R22StereoCallbacksEligible())
                return R7ExecuteUnmirroredGameRaster(device,[&](){
                    return DrawIndexedPrimitiveUPHook.stdcall<HRESULT>(device, type,
                    minVertexIndex, numVertices, primitiveCount, indexData,
                    indexFormat, vertexData, stride);
                });
            R22ReplayScope replay(device);
            if(!replay.Current())return E_FAIL;
            if (!replay.stateValid)
            {
                R22FailClosedReplayState(device,
                    "R22/DrawIndexedPrimitiveUP/scissor-capture");
                return R7ExecuteUnmirroredGameRaster(device,[&](){
                    return DrawIndexedPrimitiveUPHook.stdcall<HRESULT>(device, type,
                    minVertexIndex, numVertices, primitiveCount, indexData,
                    indexFormat, vertexData, stride);
                });
            }
            return R22DrawIndexedPrimitiveUPR9Hook.stdcall<HRESULT>(device, type,
                minVertexIndex, numVertices, primitiveCount, indexData,
                indexFormat, vertexData, stride);
        }

        void R22RollbackHooks() noexcept
        {
            R7DirectResetBaselineOwner.store(nullptr, std::memory_order_release);
            R22SetViewportHook = {};
            R22SetRenderStateHook = {};
            R22SetScissorRectHook = {};
            R22CreateStateBlockHook = {};
            R22BeginStateBlockHook = {};
            R22EndStateBlockHook = {};
            R22StateBlockApplyHook = {};
            R22StateBlockApplyTarget = nullptr;
            OutRunVR::State::StateBlockTracker::SetLifecycleHooksReady(false);
            OutRunVR::State::StateBlockTracker::SetR22Reliable(false);
            R22ResetR13Hook = {};
            R22ClearR20Hook = {};
            R22DrawPrimitiveR9Hook = {};
            R22DrawIndexedPrimitiveR9Hook = {};
            R22DrawPrimitiveUPR9Hook = {};
            R22DrawIndexedPrimitiveUPR9Hook = {};
        }

        bool R22EnableHooks() noexcept
        {
            SafetyHookInline* hooks[]{
                &R22SetViewportHook, &R22SetRenderStateHook, &R22SetScissorRectHook,
                &R22ResetR13Hook, &R22ClearR20Hook, &R22DrawPrimitiveR9Hook,
                &R22DrawIndexedPrimitiveR9Hook, &R22DrawPrimitiveUPR9Hook,
                &R22DrawIndexedPrimitiveUPR9Hook
            };
            for (auto* hook : hooks)
            {
                if (!*hook || !hook->enable().has_value())
                    return false;
            }
            return true;
        }

        // Physical ResetEx need not traverse ResetDestR22. Retire the old
        // baseline even on failure; a fresh Clear and live raster capture
        // must establish eligibility again. No D3D calls at this boundary.
        void R22RetireDirectResetBaseline() noexcept
        {
            if (R22InstallState.load(std::memory_order_acquire) !=
                OutRunVR::RuntimeEligibility::InstallState::Ready)
                return;
            R22FailClosedEligibility();
            R22ResetBaselineTracking();
            R22ShadowState = {};
        }

        DWORD WINAPI R22InstallThread(void*)
        {
            using State = OutRunVR::RuntimeEligibility::InstallState;
            R22InstallState.store(State::Pending, std::memory_order_release);
            OutRunVR::State::StateBlockTracker::SetLifecycleHooksReady(false);
            R22FailClosedEligibility();

            for (int attempt = 0; attempt < 4800; ++attempt)
            {
                if (R9InstallState.load(std::memory_order_acquire) == R9InstallFailed ||
                    R13InstallState.load(std::memory_order_acquire) == R13InstallFailed ||
                    OutRunVR::RuntimeEligibility::IsFailed(R20InstallState) ||
                    OutRunVR::RuntimeEligibility::IsFailed(R21InstallState))
                {
                    R22InstallState.store(State::Failed, std::memory_order_release);
                    spdlog::error(
                        "VR R22: prerequisite hook transaction failed; safety overlay remains fail-closed");
                    return 0;
                }
                if (R9InstallState.load(std::memory_order_acquire) == R9InstallReady &&
                    R13InstallState.load(std::memory_order_acquire) == R13InstallReady &&
                    OutRunVR::RuntimeEligibility::IsReady(R20InstallState) &&
                    OutRunVR::RuntimeEligibility::IsReady(R21InstallState))
                {
                    IDirect3DDevice9* device =
                        StereoInstalledDevice.load(std::memory_order_acquire);
                    if (!device)
                    {
                        R22InstallState.store(State::Failed, std::memory_order_release);
                        spdlog::error(
                            "VR R22: installed game device unavailable; safety overlay remains fail-closed");
                        return 0;
                    }
                    void** vtable = *reinterpret_cast<void***>(device);
                    if (!vtable)
                    {
                        R22InstallState.store(State::Failed, std::memory_order_release);
                        spdlog::error(
                            "VR R22: game device vtable unavailable; safety overlay remains fail-closed");
                        return 0;
                    }

                    const auto disabled = safetyhook::InlineHook::StartDisabled;
                    R22SetViewportHook = safetyhook::create_inline(
                        vtable[R22SetViewportVtableIndex], SetViewportDestR22, disabled);
                    R22SetRenderStateHook = safetyhook::create_inline(
                        vtable[R22SetRenderStateVtableIndex], SetRenderStateDestR22, disabled);
                    R22SetScissorRectHook = safetyhook::create_inline(
                        vtable[R22SetScissorRectVtableIndex], SetScissorRectDestR22, disabled);
                    R22ResetR13Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&ResetDestR13), ResetDestR22, disabled);
                    R22ClearR20Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&ClearDestR20), ClearDestR22, disabled);
                    R22DrawPrimitiveR9Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawPrimitiveDestR9), DrawPrimitiveDestR22, disabled);
                    R22DrawIndexedPrimitiveR9Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawIndexedPrimitiveDestR9), DrawIndexedPrimitiveDestR22, disabled);
                    R22DrawPrimitiveUPR9Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawPrimitiveUPDestR9), DrawPrimitiveUPDestR22, disabled);
                    R22DrawIndexedPrimitiveUPR9Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawIndexedPrimitiveUPDestR9), DrawIndexedPrimitiveUPDestR22, disabled);

                    if (!R22SetViewportHook || !R22SetRenderStateHook ||
                        !R22SetScissorRectHook || !R22ResetR13Hook ||
                        !R22ClearR20Hook || !R22DrawPrimitiveR9Hook ||
                        !R22DrawIndexedPrimitiveR9Hook ||
                        !R22DrawPrimitiveUPR9Hook || !R22DrawIndexedPrimitiveUPR9Hook ||
                        !R22EnableHooks())
                    {
                        R22RollbackHooks();
                        R22FailClosedEligibility();
                        R22InstallState.store(State::Failed, std::memory_order_release);
                        spdlog::error(
                            "VR R22: disabled-first reset/state/bootstrap hook transaction failed closed");
                        return 0;
                    }

                    R22PrimeShadowState(device);

                    // StateBlock coverage is a performance/correctness
                    // optimization, not a prerequisite for stereo. If these
                    // optional hooks cannot be armed, R23 keeps its periodic
                    // live-state validation fallback.
                    R22CreateStateBlockHook = safetyhook::create_inline(
                        vtable[R22CreateStateBlockVtableIndex],
                        CreateStateBlockDestR22, disabled);
                    R22BeginStateBlockHook = safetyhook::create_inline(
                        vtable[R22BeginStateBlockVtableIndex],
                        BeginStateBlockDestR22, disabled);
                    R22EndStateBlockHook = safetyhook::create_inline(
                        vtable[R22EndStateBlockVtableIndex],
                        EndStateBlockDestR22, disabled);
                    const bool stateBlockHooks =
                        R22CreateStateBlockHook && R22BeginStateBlockHook &&
                        R22EndStateBlockHook &&
                        R22EndStateBlockHook.enable().has_value() &&
                        R22BeginStateBlockHook.enable().has_value() &&
                        R22CreateStateBlockHook.enable().has_value();
                    OutRunVR::State::StateBlockTracker::SetLifecycleHooksReady(
                        stateBlockHooks);
                    if (!stateBlockHooks)
                    {
                        R22CreateStateBlockHook = {};
                        R22BeginStateBlockHook = {};
                        R22EndStateBlockHook = {};
                        OutRunVR::State::StateBlockTracker::SetR22Reliable(false);
                        spdlog::warn(
                            "VR R46 STATE: StateBlock creation hooks unavailable; periodic live raster validation retained");
                    }

                    R7DirectResetBaselineOwner.store(
                        R22RetireDirectResetBaseline, std::memory_order_release);
                    R22InstallState.store(State::Ready, std::memory_order_release);
                    spdlog::info(
                        "VR R22 GAME: shadow-tracked viewport/scissor replay + common initial depth baseline + R21 eligibility gate ACTIVE");
                    spdlog::info(
                        "VR R22 REVIEW: disabled-first transaction READY; per-draw GetViewport/GetScissorRect/GetRenderState eliminated after initial state prime");
                    spdlog::info(
                        "VR R24 GAME FIX: internal stereo viewport touches restore the game viewport at outer replay exit");
                    return 0;
                }
                Sleep(25);
            }
            R22FailClosedEligibility();
            R22InstallState.store(State::Failed, std::memory_order_release);
            spdlog::error(
                "VR R22: timed out waiting for prerequisite hook transactions; safety overlay FAILED closed");
            return 0;
        }

        class VRR22SafetyOverlayHook : public Hook
        {
        public:
            std::string_view description() override
            {
                return "OpenXRVRSafetyOverlayR22";
            }
            bool validate() override { return true; }
            bool apply() override
            {
                using State = OutRunVR::RuntimeEligibility::InstallState;
                R22InstallState.store(State::Pending, std::memory_order_release);
                HANDLE thread = CreateThread(
                    nullptr, 0, R22InstallThread, nullptr, 0, nullptr);
                if (!thread)
                {
                    R22FailClosedEligibility();
                    R22InstallState.store(State::Failed, std::memory_order_release);
                    spdlog::error(
                        "VR R22: failed to create safety-overlay installer thread; eligibility remains fail-closed: {}",
                        GetLastError());
                    return false;
                }
                CloseHandle(thread);
                return true;
            }
            static VRR22SafetyOverlayHook instance;
        };

        VRR22SafetyOverlayHook VRR22SafetyOverlayHook::instance;
    }

    class R22RasterReplayGuard
    {
    public:
        R22RasterReplayGuard(IDirect3DDevice9* device,
            const char* site) noexcept
            : replay_(device)
        {
            if (replay_.Current()&&!replay_.stateValid)
                R22FailClosedReplayState(device, site);
        }

        bool StateValid() const noexcept
        {
            return replay_.stateValid&&replay_.Current();
        }

    private:
        R22ReplayScope replay_;
    };

    inline bool PrimeTrackedRasterShadow(IDirect3DDevice9* device) noexcept
    {
        return R22PrimeShadowState(device);
    }

    inline void FailClosedTrackedRasterReplay(IDirect3DDevice9* device,
        const char* site) noexcept
    {
        R22FailClosedReplayState(device, site);
    }

    inline bool CaptureTrackedRasterState(IDirect3DDevice9* device,
        OutRunVR::State::D3D9RasterSnapshot& out) noexcept
    {
        return R22CaptureGameScissor(device, out);
    }

    inline bool TrackedGameClearCoversBackbuffer(DWORD count,
        const D3DRECT* rects,
        const OutRunVR::State::D3D9RasterSnapshot& state) noexcept
    {
        return R22GameClearCoversBackbuffer(count, rects, state);
    }

    inline OutRunVR::RuntimeEligibility::InstallState
    R22InstallStatus() noexcept
    {
        return R22InstallState.load(std::memory_order_acquire);
    }

    OutRunVR::State::D3D9RasterSnapshot GetTrackedRasterShadow() noexcept
    {
        return R22ShadowState;
    }

    // R23's Draw/Clear guards only need the three validity flags, not
    // a by-value copy of the complete raster snapshot per primitive.
    inline bool TrackedRasterShadowValid() noexcept
    {
        return R22ShadowState.Valid();
    }

    inline bool TryGetTrackedViewport(D3DVIEWPORT9& viewport) noexcept
    {
        if (!R22ShadowState.Valid())
            return false;
        viewport = R22ShadowState.viewport;
        return true;
    }

    void SetTrackedRasterShadow(
        const OutRunVR::State::D3D9RasterSnapshot& snapshot) noexcept
    {
        R22ShadowState = snapshot;
    }

    void InvalidateTrackedRasterShadow() noexcept
    {
        R22ShadowState = {};
    }

    inline void FailClosedResetBaselineState() noexcept
    {
        R22FailClosedEligibility();
        R22ResetBaselineTracking();
        InvalidateTrackedRasterShadow();
    }

    bool IsTrackedStateBlockReliable() noexcept
    {
        return OutRunVR::State::StateBlockTracker::R22Reliable();
    }
}