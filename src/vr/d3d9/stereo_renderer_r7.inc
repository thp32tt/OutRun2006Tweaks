#include "../game/external_car_stereo_receipt.hpp"
#include "../game/external_car_atomic_precommit.hpp"
#include "../game/external_car_pbr_stereo_scope.hpp"
#include "../game/external_car_pbr_eye_math.hpp"
#include "../game/external_car_eye_transform_proof.hpp"
#include "depth_clear_replay_stamp.hpp"
#include "internal_wvp_write.hpp"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <d3d9.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <utility>

#include <spdlog/spdlog.h>

#include "hook_mgr.hpp"
#include "plugin.hpp"
#include "game_addrs.hpp"
#include "vr_shared.hpp"
#include "vr/game/render_semantics.hpp"
#include "vr/game/quest_cockpit_v2_passenger_event.hpp"
#include "vr/ipc/frame_pacing_diagnostics.hpp"
#include "vr/ipc/xr_eye_extent.hpp"
#include "vr/ipc/coherent_host_identity.hpp"
#include "vr/ui/vr_mirror_aspect_fit.hpp"
#include "vr/state/state_block_tracker.hpp"
#include "vr/d3d9/direct_gpu_hold_policy.hpp"
#include "../game/dino_external_d3d9.hpp"

// True-stereo D3D9 renderer.
//
// Simulation, input, timers, native FFB and OutRun's render queue are never
// replayed. For draws targeting the real game backbuffer, the normal draw is
// turned into the LEFT eye and the same D3D draw is repeated once into a
// matching full-size RIGHT-eye render target while all renderer state is alive.
//
// vr_renderer_probe.cpp remains the single head-tracking/recenter authority and
// latches one immutable head/FOV/IPD packet per successful game BeginScene. This
// file consumes that packet for every draw in the scene; it never re-samples the
// x64 host on a per-draw basis.
//
// World geometry is promoted to per-eye projection only when its live c64..c67
// values exactly correspond to a renderer-probe-verified OutRun WVP upload AND
// the current vertex-shader epoch is the same epoch that performed that upload.
// HUD/effect draws therefore fall back to identical zero-disparity duplication.
//
// At Present both full-size eye surfaces are resolved and drawn side-by-side to
// the real backbuffer. The x64 host crops that SBS transport and submits it as
// XrCompositionLayerProjection using the exact host pose sequence published by
// this renderer. Stereo metadata is published only after the real D3D9 Present
// succeeds, so Desktop Duplication can never pair a new pose with an older frame.

namespace Settings
{
	extern Setting<bool> VREnabled;
	extern Setting<bool> VRAutoEnableWhenHostPresent;
	extern Setting<bool> VRStereo;
	extern Setting<bool> VRDirectGpuOnly;
    extern Setting<int> VRHmdlessDebugMode;
	extern Setting<float> VRWorldScale;
	extern Setting<float> VRStereoDepth;
	extern Setting<bool> VRTelemetry;
    extern Setting<bool> VRQuestCockpitV2Enabled;
    extern Setting<bool> VRQuestCockpitV2SkyProbe;
    extern Setting<bool> VRExternalFerrariTest;
    extern Setting<int> VRExternalFerrariTestCarId;
    extern Setting<bool> VRF50ExternalModel;
    extern Setting<bool> VRExternalFerrariDiag;
    extern Setting<bool> VRExternalFerrariNativeCallbackReplacement;
}

#ifndef OUTRUN_VR_BUILD_SHA
#define OUTRUN_VR_BUILD_SHA "unknown"
#endif

namespace OutRunVRRenderer
{
    bool GetQuestNativeEyeInverse(float outMatrix[16],
        int eye,std::uint32_t& poseSequence) noexcept;
    bool GetQuestNativeEyeInversePair(float outMatrices[2][16],
        std::uint32_t& poseSequence) noexcept;
}

namespace OutRunVRStereo
{
	namespace
	{
		constexpr std::size_t ResetVtableIndex = 16;
        constexpr std::size_t CreateAdditionalSwapChainVtableIndex = 13;
        constexpr std::size_t SwapChainPresentVtableIndex = 3;
		constexpr std::size_t PresentVtableIndex = 17;
		constexpr std::size_t PresentExVtableIndex = 121;
        constexpr std::size_t ResetExVtableIndex = 132;
		constexpr std::size_t CreateDepthStencilSurfaceVtableIndex = 29;
		constexpr std::size_t CreateDepthStencilSurfaceExVtableIndex = 131;
		constexpr std::size_t UpdateSurfaceVtableIndex = 30;
        constexpr std::size_t GetRenderTargetDataVtableIndex = 32;
		constexpr std::size_t StretchRectVtableIndex = 34;
		constexpr std::size_t ColorFillVtableIndex = 35;
		constexpr std::size_t SetRenderTargetVtableIndex = 37;
		constexpr std::size_t SetDepthStencilSurfaceVtableIndex = 39;
		constexpr std::size_t ClearVtableIndex = 43;
		constexpr std::size_t DrawPrimitiveVtableIndex = 81;
		constexpr std::size_t DrawIndexedPrimitiveVtableIndex = 82;
		constexpr std::size_t DrawPrimitiveUPVtableIndex = 83;
		constexpr std::size_t DrawIndexedPrimitiveUPVtableIndex = 84;
		constexpr std::size_t SetRenderStateVtableIndex = 57;
		constexpr std::size_t SetVertexShaderVtableIndex = 92;
		constexpr std::size_t CreateQueryVtableIndex = 118;
		constexpr std::size_t QueryIssueVtableIndex = 6;
		constexpr UINT OutRunWvpRegister = 64;
		constexpr UINT OutRunWvpRegisterCount = 4;
		constexpr std::uintptr_t OutRunProjectionRva = 0x0095D8A0u - 0x00400000u;
		constexpr float VerifiedWvpEpsilon = 1.0e-4f;

		SafetyHookInline ResetHook{};
		SafetyHookInline PresentHook{};
		SafetyHookInline CandidatePresentExHook{};
        bool R7CandidatePresentBoundaryCovered=false;
        SafetyHookInline CandidateResetExHook{};
        bool R7CandidateResetBoundaryCovered=false;
        thread_local unsigned R7CandidateResetInFlight=0;
        using R7DirectResetTransportOwnerFn=void(*)() noexcept;
        std::atomic<R7DirectResetTransportOwnerFn> R7DirectResetTransportOwner{nullptr};
        std::atomic<R7DirectResetTransportOwnerFn> R7DirectResetBaselineOwner{nullptr};
        std::atomic<R7DirectResetTransportOwnerFn> R7DirectResetRasterOwner{nullptr};
        using R7DirectResetLifecycleOwnerFn=void(*)(bool,HRESULT) noexcept;
        std::atomic<R7DirectResetLifecycleOwnerFn> R7DirectResetLifecycleOwner{nullptr};
        SafetyHookInline CandidateSwapChainPresentHook{},CandidateAdditionalSwapChainHook{};
        void* R7CandidateSwapChainPresentTarget=nullptr;
        bool R7CandidateAdditionalChainSeen=false;
		SafetyHookInline CreateDepthRetentionHook{};
		SafetyHookInline CreateDepthRetentionExHook{};
		SafetyHookInline UpdateSurfaceHook{};
        SafetyHookInline CandidateReadbackHook{};
        bool R7CandidateReadbackCovered=false;
        SafetyHookInline CandidateAuxCreateHook{},CandidateAuxCreateExHook{},CandidateAuxComposeHook{};
        SafetyHookInline CandidateAuxRectPatchHook{},CandidateAuxTriPatchHook{};
        SafetyHookInline CandidateAuxTextureCreateHook{},CandidateAuxTextureUpdateHook{};
        bool R7AuxiliaryTextureCovered=false;
        bool R7AuxiliaryCreationCovered=false;
        std::uint64_t R7AuxiliaryContentSerial=0;
		SafetyHookInline StretchRectHook{};
		SafetyHookInline ColorFillHook{};
		SafetyHookInline SetRenderTargetHook{};
		SafetyHookInline SetDepthStencilSurfaceHook{};
		SafetyHookInline ClearHook{};
		SafetyHookInline DrawPrimitiveHook{};
		SafetyHookInline DrawIndexedPrimitiveHook{};
		SafetyHookInline DrawPrimitiveUPHook{};
		SafetyHookInline DrawIndexedPrimitiveUPHook{};
		SafetyHookInline SetRenderStateHook{};
		SafetyHookInline SetVertexShaderHook{};
		SafetyHookInline CreateQueryHook{};
		SafetyHookInline QueryIssueHook{};
		std::atomic<std::uint64_t> R7VisualReceiptSerial{0};

		HANDLE SharedMapping = nullptr;
		OutRunVR::SharedPoseState* SharedState = nullptr;
		HANDLE RenderFrameMapping = nullptr;
		OutRunVR::SharedRenderFrameRing* RenderFrameRing = nullptr;
		std::uint32_t RenderFrameRunGeneration = 0;
		bool RenderFrameRingClaimed = false;

		IDirect3DSurface9* BackBuffer = nullptr;
		IDirect3DSurface9* TrackedRenderTarget = nullptr;
		IDirect3DSurface9* TrackedDepthStencil = nullptr;
		// Immutable for the lifetime of this retained D3D9 surface.
		bool TrackedStencilFormatKnown = false;
		bool TrackedStencilFormatHasStencil = false;
		IDirect3DSurface9* RightEyeSurface = nullptr;
		IDirect3DSurface9* RightEyeDepth = nullptr;
		IDirect3DTexture9* LeftResolveTexture = nullptr;
		IDirect3DSurface9* LeftResolveSurface = nullptr;
		IDirect3DTexture9* RightResolveTexture = nullptr;
		IDirect3DSurface9* RightResolveSurface = nullptr;

		struct DirectTransportSlot
		{
			IDirect3DTexture9* leftTexture = nullptr;
			IDirect3DSurface9* leftSurface = nullptr;
			IDirect3DTexture9* rightTexture = nullptr;
			IDirect3DSurface9* rightSurface = nullptr;
			IDirect3DQuery9* fence = nullptr;
			HANDLE leftHandle = nullptr;
			HANDLE rightHandle = nullptr;
			std::uint32_t frameId = 0;
			bool producerPending = false;
			std::uint32_t pendingFrameId = 0;
			// True only after the producer fence completed and this slot was
			// advertised to the host. Unpublished timed-out slots need no ACK.
			bool published = false;
            // Diagnostic correlation only: assigned after both candidate
            // copies and EVENT Issue; never authorizes presentation.
            OutRunVR::DinoSidecar::IsolatedVehicleKey nativeVehicle{};
            // Both candidate and stock transactional copies need a producer fence.
            std::uint64_t atomicPresentEpoch=0;
            std::uint32_t atomicTransportGeneration=0;
            bool atomicFenceComplete=false;
            bool atomicCopyQuarantined=false;
            std::uint64_t atomicBoundary=0,atomicRasterSerial=0;
            // Local candidate writer receipt, never shared with the XR host.
            std::uint64_t atomicNativeWriter=0;
            // Exact eye metadata for these copied pixels; local only.
            OutRunVRRenderer::LatchedStereoFrame atomicStereo{};
		};

		std::array<DirectTransportSlot, OutRunVR::RenderFrameRingSize> DirectTransportSlots{};
		IDirect3DTexture9* DirectInteropProbeTexture = nullptr;
		IDirect3DSurface9* DirectInteropProbeSurface = nullptr;
		IDirect3DQuery9* DirectInteropProbeFence = nullptr;
		HANDLE DirectInteropProbeHandle = nullptr;
		std::uint32_t DirectInteropProbeToken = 0;
		std::uint32_t ActiveDirectTransportSlot = 0;
		D3DFORMAT DirectTransportFormat = D3DFMT_UNKNOWN;
		std::uint32_t DirectTransportGeneration = 0;
		std::uint32_t DirectTransportWidth = 0;
		std::uint32_t DirectTransportHeight = 0;
		bool DirectTransportResourcesReady = false;
        OutRunVR::EyeExtent::Generation DirectEyeExtentGeneration{};
		bool DirectInteropVerified = false;
        // D3D9Ex device adapter identity and caps are immutable until device
        // replacement. Do not re-query COM for each DirectGPU Present.
        struct DirectTransportDeviceFacts
        {
            IDirect3DDevice9* device = nullptr; // non-owning; reset clears it
            LUID gameAdapterLuid{};
            UINT maxTextureWidth = 0;
            UINT maxTextureHeight = 0;
            bool adapterLuidKnown = false;
            bool textureLimitsKnown = false;
        };
        DirectTransportDeviceFacts DirectTransportFacts{};

        void BindDirectTransportFacts(IDirect3DDevice9* device) noexcept
        {
            if (DirectTransportFacts.device != device)
            {
                DirectTransportFacts = {};
                DirectTransportFacts.device = device;
            }
        }

		D3DSURFACE_DESC BackBufferDesc{};
		bool StereoResourcesReady = false;
        // Core retirement and initialization are synchronous render-thread
        // transactions. Driver callbacks may reenter either owner.
        thread_local unsigned R7CoreReleaseDepth=0;
        thread_local bool R7CoreInitInFlight=false;
        std::uint64_t R7CoreRetirementSerial=0;
        std::uint64_t R7TransportRetirementSerial=0;
        thread_local bool R7DirectAllocationInFlight=false;
        thread_local unsigned R7DirectRetirementDepth=0;
        thread_local bool R7ProbeInFlight=false;
        std::uint64_t R7ProbeRetirementSerial=0;
        OutRunVR::HostIdentity::Snapshot R7ProbeHost{};
        OutRunVR::SharedPoseState* R7ProbeShared=nullptr;
        IDirect3DDevice9* R7CoreDevice=nullptr,*R7ProbeDevice=nullptr; // non-owning, retired before COM releases
        std::uint64_t R7TrackedRtBindSerial=0,R7TrackedDepthBindSerial=0;
		thread_local bool InternalStereoPass = false;
		std::array<bool, 3> AuxRenderTargetActive{};

		std::atomic<std::uintptr_t> CurrentVertexShaderIdentity{ 0 };
		std::atomic<std::uint64_t> VertexShaderSerial{ 0 };
		std::array<DWORD, 256> TrackedRenderStateValue{};
		std::array<bool, 256> TrackedRenderStateValid{};
		std::array<std::uint8_t, 256> TrackedRenderStateReads{};
		std::uint64_t TrackedRenderStateCacheHits = 0;
		std::uint64_t TrackedRenderStateLiveValidations = 0;
		std::uint64_t TrackedRenderStateMismatches = 0;
		std::atomic<int> ActiveOcclusionQueries{ 0 };
		std::atomic<bool> OcclusionQueryTrackingUnavailable{ false };
		std::atomic<bool> StereoBaseCallbacksArmed{ false };

		D3DMATRIX CachedProjection{};
		D3DMATRIX CachedInverseProjection{};
		bool ProjectionInverseValid = false;

		bool FrameHadDuplicatedDraw = false;
		bool FrameHadWorldStereo = false;
		bool FrameRightDrawFailed = false;
		bool FrameStereoIncomplete = false;
		OutRunVR::StereoFailureReason FrameFailureReason = OutRunVR::StereoFailureNone;
		std::uint32_t FrameStereoPoseSequence = 0;
		OutRunVRRenderer::LatchedStereoFrame FrameStereoMetadata{};
		std::uint32_t StereoFrameCounter = 0;
		bool RightDepthSynchronized = true;
		bool RightStencilSynchronized = true;
		bool LastStereoWanted = false;
		bool FramePoseMismatchLogged = false;
		std::uint64_t PresentEpoch = 1;
        std::uint64_t ExternalAtomicReplayEpoch=0;
        // A submitted frame is immutable even if driver callbacks reenter raster.
        std::uint64_t R7SubmittedRasterEpoch=0,R7SubmittedRasterSerial=0;
		OutRunVR::DepthClearReplayStamp LastMainDepthClearStamp{};
		float LastMainDepthClearZ = 1.0f;
		DWORD LastMainDepthClearStencil = 0;
		D3DSURFACE_DESC LastMainDepthClearDesc{};

		ULONGLONG LastSummaryMs = 0;
		std::uint64_t DuplicatedDraws = 0;
		std::uint64_t WorldStereoDraws = 0;
		std::uint64_t NonWorldDuplicatedDraws = 0;
		std::uint64_t StereoComposeSuccess = 0;
		std::uint64_t StereoComposeFailure = 0;
		std::uint64_t MrtRejectedDraws = 0;
		std::uint64_t RestoreFailures = 0;
		std::uint64_t WorldClassificationFailures = 0;
		std::uint64_t OffscreenVerifiedWorldDraws = 0;
		std::uint64_t PoseSequenceMismatchFrames = 0;
		std::uint64_t MultiBeginScenePresents = 0;
		std::uint64_t MaxBeginScenesPerPresent = 0;
		std::uint64_t LastBeginSceneCountAtPresent = 0;
		std::uint64_t FixedFunctionNonWorldDraws = 0;
		std::uint64_t FixedFunctionWorldStereoDraws = 0;
		std::uint64_t FixedFunctionSkyRotationOnlyDraws = 0;
        // Diagnostic only: the original 4521C0 sky may use a
        // programmable c64 WVP rather than fixed-function XYZ.
        // This is NOT exact sky source ownership.
        std::uint64_t ProgrammableDepthOffWorldDraws = 0;
        std::uint64_t ProgrammableNonSkyDepthOffWorldDraws = 0;
        std::uint64_t ProgrammableExactWorldSkyDraws = 0;
        // Per-sky-draw mode coherence, not a generic depth-off heuristic.
        std::uint64_t ProgrammableSkyNativeViewDraws = 0;
        std::uint64_t ProgrammableSkyFallbackViewDraws = 0;
        std::uint64_t ProgrammableSkyMixedEyeDraws = 0;
        std::uint64_t ProgrammableSkyViewModeSwitches = 0;
        bool ProgrammableSkyLastModeKnown = false;
        bool ProgrammableSkyLastNative = false;
        // Quest XrRig::locate accepts the two eyes as one frame. Keep the
        // Windows native-vs-fallback decision equally frame-atomic: fixed and
        // programmable world draws in one Present reuse the first resolution.
        using QuestNativeEyePairMatrices = float[2][16];
        struct QuestNativePairPresentLatch {
            std::uint64_t presentEpoch = 0;
            std::uint32_t poseSequence = 0;
            bool resolved = false;
            bool available = false;
            QuestNativeEyePairMatrices matrices{};
            std::uint32_t headPoseSequence = 0;
            bool headResolved = false;
            bool headAvailable = false;
            D3DMATRIX headInverse{};
        };
        QuestNativePairPresentLatch QuestNativePairLatch{};
		bool FirstFixedFunctionWorldLogged = false;
		bool FirstFixedFunctionSkyRotationLogged = false;
		std::uint64_t OcclusionQueriesCreated = 0;
		std::uint64_t OcclusionQueryBegins = 0;
		std::uint64_t OcclusionQueryEnds = 0;
		std::uint64_t OcclusionStereoRejects = 0;
		std::uint64_t DirectTransportFrames = 0;
		std::uint64_t DirectTransportFallbacks = 0;
		std::uint64_t DirectTransportFenceTimeouts = 0;
		std::uint64_t DirectTransportRingBackpressure = 0;
		std::uint64_t DirectInteropProbeFailures = 0;
		std::uint64_t FullMainDepthClears = 0;
		std::uint64_t DepthBootstrapAttempts = 0;
		std::uint64_t DepthBootstrapSuccesses = 0;
		std::array<std::uint64_t, 32> FailureCounts{};
		bool FirstStereoActiveLogged = false;
		bool FirstWorldStereoLogged = false;
		bool FirstRestoreFailureLogged = false;
		bool FirstMrtRejectLogged = false;
		bool FirstOffscreenWorldLogged = false;
		bool FirstClassificationFailureLogged = false;
		bool FirstOcclusionRejectLogged = false;
		bool FirstOcclusionTrackingUnavailableLogged = false;
		bool FirstDirectTransportLogged = false;
		bool FirstDirectFallbackLogged = false;
		bool FirstDirectOnlyNoFrameLogged = false;
		bool FirstDirectDeferredLogged = false;
		bool FirstD3D9ExUnavailableLogged = false;
		bool FirstAdapterMismatchLogged = false;
		bool FirstInteropVerifiedLogged = false;
		bool FirstMainDepthReuseLogged = false;
		bool FirstMainClearLogged = false;
		bool FirstDepthBootstrapLogged = false;
		bool FirstDeferredResourceInitLogged = false;

		template <typename T>
		void ReleaseCom(T*& value)
		{
			if (value)
			{
                auto* retired=value;
                value=nullptr;
                retired->Release();
			}
		}

        // Transfer the incoming ref before releasing the previous one.
        // A reentrant bind/reset must own its successor, never be overwritten
        // by the outer call after AddRef or Release returns.
        template<class Current>
        bool ReplaceSurfaceRef(IDirect3DSurface9*& slot,IDirect3DSurface9* value,Current&& current)
        {
            auto* const old=slot;
            if(!current())return false;
            if(old==value)return true;
            if(value)value->AddRef();
            if(!current()||slot!=old){ReleaseCom(value);return false;}
            slot=value;
            if(old)old->Release();
            return current()&&slot==value;
        }

		struct InternalPassScope
		{
			bool previous = false;
			InternalPassScope() : previous(InternalStereoPass) { InternalStereoPass = true; }
			~InternalPassScope() { InternalStereoPass = previous; }
		};

		bool IsGameDevice(IDirect3DDevice9* device)
		{
			return device && Game::D3DDevice_ptr && *Game::D3DDevice_ptr == device;
		}

		bool FormatHasStencil(D3DFORMAT format);

		bool GameplayActive()
		{
			if (!Game::current_mode)
				return false;

			// Keep the original GAME/GOAL/TIMEUP/pause and WARP/RESTART
			// allowances, but never produce stereo for host mono Theater.
			// R45 host/game presentation parity: is_in_game() includes
			// TRYAGAIN and OUTRUNMILES, but both are mono Theater frames in
			// CurrentPresentationMode() and the OpenXR host. A stereo SBS
			// result buffer displayed inside one Theater quad makes the entire
			// screen binocularly doubled. Reject those exact Theater states
			// before the old gameplay/stage transition allowlist.
			// GOAL/TIMEUP and the established START/WARP/RESTART policies
			// remain unchanged.
			if (!Game::is_vr_gameplay_presentation())
				return false;
			if (Game::is_in_game())
				return true;

			// C2 finish-transition parity: is_in_game() excludes GIVEUP
			// and LINK_TIMEUP even though the shared host presentation owner
			// treats both as true-stereo Gameplay. Before this repair the host
			// waited for a stereo packet that the game's R7 StereoWanted()
			// refused to produce. That can expose mono/head-locked fallback
			// during the time/result transition immediately BEFORE TRYAGAIN.
			// Only restore exact host-allowed transition states; START remains
			// gated by the original game_start_progress_code == 65 rule.
			// The already-correct TRYAGAIN/OUTRUNMILES Theater remains excluded
			// by is_vr_gameplay_presentation() above.
			switch (*Game::current_mode)
			{
			case GameState::STATE_WARP:
			case GameState::STATE_RESTART:
			case GameState::STATE_GIVEUP:
			case GameState::STATE_LINK_TIMEUP:
				return true;
			default:
				return false;
			}
		}

		bool HostRenderEligible()
		{
            // Synthetic pose is latched inside the game renderer. Do not
            // impersonate the x64 OpenXR host or alter the shared-memory ABI.
            if (Settings::VRHmdlessDebugMode != 0)
                return true;
			if (!SharedState || SharedState->magic != OutRunVR::SharedMagic ||
				SharedState->protocolVersion != OutRunVR::SharedProtocolVersion ||
				SharedState->structSize != sizeof(OutRunVR::SharedPoseState))
				return false;
			const std::uint32_t flags = SharedState->flags;

			// Game-side stereo source generation is gated only by hard host
			// liveness/visibility. XrFrameState::shouldRender is transient compositor
			// advice to the x64 host; using it here used to zero the SBS frame metadata
			// and tear down the eye source for several Presents even though the host
			// heartbeat/session remained healthy. The host still decides independently
			// whether a given OpenXR frame submits a layer.
			return (flags & OutRunVR::HostAlive) != 0 &&
				(flags & OutRunVR::SessionVisible) != 0;
		}

		bool HostDirectTransportSupported()
		{
            if (Settings::VRHmdlessDebugMode != 0)
                return false;
			return SharedState && (SharedState->flags & OutRunVR::HostDirectGpuTransport) != 0;
		}

		bool HostDirectTransportReady()
		{
            if (Settings::VRHmdlessDebugMode != 0)
                return false;
			return SharedState && (SharedState->flags & OutRunVR::HostDirectGpuReady) != 0;
		}

		bool StereoWanted()
		{
			const bool hostEligible = HostRenderEligible();
			const bool wanted = Settings::VRStereo && GameplayActive() && hostEligible &&
				(Settings::VREnabled || Settings::VRAutoEnableWhenHostPresent);
			if (wanted && !LastStereoWanted && TrackedDepthStencil)
			{
				RightDepthSynchronized = false;
				D3DSURFACE_DESC d{};
				if (SUCCEEDED(TrackedDepthStencil->GetDesc(&d)) && FormatHasStencil(d.Format))
					RightStencilSynchronized = false;
			}
			LastStereoWanted = wanted;
			return wanted;
		}

		bool AnyAuxRenderTargetActive()
		{
			return AuxRenderTargetActive[0] || AuxRenderTargetActive[1] || AuxRenderTargetActive[2];
		}

		bool TargetIsBackBuffer()
		{
			return BackBuffer && TrackedRenderTarget && TrackedRenderTarget == BackBuffer;
		}

		bool IsReadableRange(const void* address, std::size_t size)
		{
			if (!address || !size)
				return false;
			MEMORY_BASIC_INFORMATION info{};
			if (VirtualQuery(address, &info, sizeof(info)) != sizeof(info))
				return false;
			if (info.State != MEM_COMMIT || (info.Protect & PAGE_GUARD) || (info.Protect & PAGE_NOACCESS))
				return false;
			const auto begin = reinterpret_cast<std::uintptr_t>(address);
			const auto regionBegin = reinterpret_cast<std::uintptr_t>(info.BaseAddress);
			const auto regionEnd = regionBegin + info.RegionSize;
			return begin >= regionBegin && begin + size >= begin && begin + size <= regionEnd;
		}

		bool ImageContainsRange(std::uintptr_t rva, std::size_t size)
		{
			const auto base = reinterpret_cast<std::uintptr_t>(Module::ExeHandle);
			if (!base || !IsReadableRange(reinterpret_cast<const void*>(base), sizeof(IMAGE_DOS_HEADER)))
				return false;
			const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
			if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 0x100000)
				return false;
			const auto ntAddress = base + static_cast<std::uintptr_t>(dos->e_lfanew);
			if (!IsReadableRange(reinterpret_cast<const void*>(ntAddress), sizeof(IMAGE_NT_HEADERS)))
				return false;
			const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(ntAddress);
			if (nt->Signature != IMAGE_NT_SIGNATURE)
				return false;
			const std::size_t imageSize = nt->OptionalHeader.SizeOfImage;
			return rva <= imageSize && size <= imageSize - rva;
		}

		bool MatrixFinite(const D3DMATRIX& matrix)
		{
			for (int r = 0; r < 4; ++r)
				for (int c = 0; c < 4; ++c)
					if (!std::isfinite(matrix.m[r][c]))
						return false;
			return true;
		}

		D3DMATRIX IdentityMatrix()
		{
			D3DMATRIX out{};
			out._11 = out._22 = out._33 = out._44 = 1.0f;
			return out;
		}

		D3DMATRIX MatrixFromQuaternionTranslation(const float qIn[4], const float position[3], float positionScale)
		{
			float x=qIn[0],y=qIn[1],z=qIn[2],w=qIn[3]; const float lenSq=x*x+y*y+z*z+w*w;
			if (!std::isfinite(lenSq)||lenSq<=1.0e-12f) return IdentityMatrix(); const float inv=1.0f/std::sqrt(lenSq); x*=inv;y*=inv;z*=inv;w*=inv;
			D3DMATRIX out=IdentityMatrix(); const float xx=x*x,yy=y*y,zz=z*z,xy=x*y,xz=x*z,yz=y*z,xw=x*w,yw=y*w,zw=z*w;
			out._11=1-2*(yy+zz);out._12=2*(xy+zw);out._13=2*(xz-yw);out._21=2*(xy-zw);out._22=1-2*(xx+zz);out._23=2*(yz+xw);
			out._31=2*(xz+yw);out._32=2*(yz-xw);out._33=1-2*(xx+yy);out._41=position[0]*positionScale;out._42=position[1]*positionScale;out._43=position[2]*positionScale; return out;
		}
		D3DMATRIX InverseRigid(const D3DMATRIX& m)
		{
			D3DMATRIX out=IdentityMatrix(); out._11=m._11;out._12=m._21;out._13=m._31;out._21=m._12;out._22=m._22;out._23=m._32;out._31=m._13;out._32=m._23;out._33=m._33;
			out._41=-(m._41*out._11+m._42*out._21+m._43*out._31);out._42=-(m._41*out._12+m._42*out._22+m._43*out._32);out._43=-(m._41*out._13+m._42*out._23+m._43*out._33); return out;
		}

		D3DMATRIX MultiplyMatrix(const D3DMATRIX& a, const D3DMATRIX& b)
		{
			D3DMATRIX out{};
			for (int r = 0; r < 4; ++r)
				for (int c = 0; c < 4; ++c)
					for (int k = 0; k < 4; ++k)
						out.m[r][c] += a.m[r][k] * b.m[k][c];
			return out;
		}

		D3DMATRIX TransposeMatrix(const D3DMATRIX& in)
		{
			D3DMATRIX out{};
			for (int r = 0; r < 4; ++r)
				for (int c = 0; c < 4; ++c)
					out.m[r][c] = in.m[c][r];
			return out;
		}

		bool InvertMatrix(const D3DMATRIX& in, D3DMATRIX& out)
		{
			float a[4][8]{};
			for (int r = 0; r < 4; ++r)
			{
				for (int c = 0; c < 4; ++c)
					a[r][c] = in.m[r][c];
				a[r][4 + r] = 1.0f;
			}
			for (int col = 0; col < 4; ++col)
			{
				int pivot = col;
				float pivotAbs = std::fabs(a[pivot][col]);
				for (int r = col + 1; r < 4; ++r)
				{
					const float candidate = std::fabs(a[r][col]);
					if (candidate > pivotAbs)
					{
						pivot = r;
						pivotAbs = candidate;
					}
				}
				if (!std::isfinite(pivotAbs) || pivotAbs < 1.0e-8f)
					return false;
				if (pivot != col)
					for (int c = 0; c < 8; ++c)
						std::swap(a[pivot][c], a[col][c]);
				const float divisor = a[col][col];
				for (int c = 0; c < 8; ++c)
					a[col][c] /= divisor;
				for (int r = 0; r < 4; ++r)
				{
					if (r == col)
						continue;
					const float factor = a[r][col];
					for (int c = 0; c < 8; ++c)
						a[r][c] -= factor * a[col][c];
				}
			}
			for (int r = 0; r < 4; ++r)
				for (int c = 0; c < 4; ++c)
					out.m[r][c] = a[r][c + 4];
			return MatrixFinite(out);
		}

		bool FloatArrayNear(const float* a, const float* b, std::size_t count, float epsilon)
		{
			if (!a || !b)
				return false;
			for (std::size_t i = 0; i < count; ++i)
				if (!std::isfinite(a[i]) || !std::isfinite(b[i]) || std::fabs(a[i] - b[i]) > epsilon)
					return false;
			return true;
		}

		D3DMATRIX ProjectionFromFov(const D3DMATRIX& base, const OutRunVR::SharedFov& fov)
		{
			const float tanLeft = std::tan(fov.angleLeft);
			const float tanRight = std::tan(fov.angleRight);
			const float tanUp = std::tan(fov.angleUp);
			const float tanDown = std::tan(fov.angleDown);
			const float width = tanRight - tanLeft;
			const float height = tanUp - tanDown;
			D3DMATRIX out{};
			out._11 = 2.0f / width;
			out._22 = 2.0f / height;
			out._31 = (tanRight + tanLeft) / width;
			out._32 = (tanUp + tanDown) / height;
			out._33 = base._33;
			out._34 = base._34;
			out._43 = base._43;
			out._44 = base._44;
			return out;
		}

		bool ReadProjection(D3DMATRIX& projection)
		{
			float rendererProjection[16]{};
			if (OutRunVRRenderer::GetRendererBaseProjection(rendererProjection))
				std::memcpy(&projection, rendererProjection, sizeof(projection));
			else
			{
				if (!ImageContainsRange(OutRunProjectionRva, sizeof(D3DMATRIX))) return false;
				const auto* projectionPtr = Module::exe_ptr<D3DMATRIX>(OutRunProjectionRva);
				if (!IsReadableRange(projectionPtr, sizeof(D3DMATRIX))) return false;
				std::memcpy(&projection, projectionPtr, sizeof(projection));
			}
			return MatrixFinite(projection) && std::fabs(projection._34 + 1.0f) < 0.25f && std::fabs(projection._44) < 0.25f;
		}

		bool GetInverseProjection(const D3DMATRIX& projection, D3DMATRIX& inverse)
		{
			if (!ProjectionInverseValid || std::memcmp(&projection, &CachedProjection, sizeof(projection)) != 0)
			{
				D3DMATRIX candidate{};
				if (!InvertMatrix(projection, candidate)) return false;
				CachedProjection = projection;
				CachedInverseProjection = candidate;
				ProjectionInverseValid = true;
			}
			inverse = CachedInverseProjection;
			return true;
		}

		bool EnsureSharedState()
		{
			if (SharedState)
				return SharedState->magic == OutRunVR::SharedMagic && SharedState->protocolVersion == OutRunVR::SharedProtocolVersion && SharedState->structSize == sizeof(OutRunVR::SharedPoseState);
			SharedMapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(sizeof(OutRunVR::SharedPoseState)), OutRunVR::SharedMemoryName);
			if (!SharedMapping) return false;
			const bool existed = GetLastError() == ERROR_ALREADY_EXISTS;
			SharedState = static_cast<OutRunVR::SharedPoseState*>(MapViewOfFile(SharedMapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(OutRunVR::SharedPoseState)));
			if (!SharedState) { CloseHandle(SharedMapping); SharedMapping = nullptr; return false; }
			if (!existed)
			{
				std::memset(SharedState, 0, sizeof(*SharedState));
				SharedState->protocolVersion = OutRunVR::SharedProtocolVersion;
				SharedState->structSize = sizeof(*SharedState);
				MemoryBarrier();
				SharedState->magic = OutRunVR::SharedMagic;
			}
			return true;
		}

		std::uint32_t MakeRenderFrameRunGeneration() noexcept
		{
			LARGE_INTEGER qpc{};
			QueryPerformanceCounter(&qpc);
			std::uint32_t generation =
				static_cast<std::uint32_t>(qpc.LowPart) ^
				static_cast<std::uint32_t>(qpc.HighPart) ^
				GetCurrentProcessId() ^
				GetTickCount() ^
				0x52554E47u; // 'RUNG'
			if (!generation)
				generation = 1;
			return generation;
		}

		bool ClaimRenderFrameRingForCurrentRun() noexcept
		{
			if (!RenderFrameRing)
				return false;
			const bool headerValid =
				RenderFrameRing->magic == OutRunVR::RenderFrameMagic &&
				RenderFrameRing->protocolVersion == OutRunVR::RenderFrameProtocolVersion &&
				RenderFrameRing->structSize == sizeof(OutRunVR::SharedRenderFrameRing) &&
				RenderFrameRing->slotCount == OutRunVR::RenderFrameRingSize;
			if (!headerValid)
				return false;

			const std::uint32_t self = GetCurrentProcessId();
			if (!RenderFrameRunGeneration)
				RenderFrameRunGeneration = MakeRenderFrameRunGeneration();

			if (RenderFrameRingClaimed)
				return RenderFrameRing->clientPid == self &&
					RenderFrameRing->reserved0 == RenderFrameRunGeneration;

			// The host may keep Frame.v2 mapped across a fast game restart.
			// Claim a new run generation under the ring seqlock and invalidate
			// every old slot before publishing any frame from this process.
			LONG ringSeq = InterlockedIncrement(
				reinterpret_cast<volatile LONG*>(&RenderFrameRing->publishSequence));
			if ((ringSeq & 1) == 0)
				ringSeq = InterlockedIncrement(
					reinterpret_cast<volatile LONG*>(&RenderFrameRing->publishSequence));
			MemoryBarrier();

			RenderFrameRing->clientPid = self;
			RenderFrameRing->reserved0 = RenderFrameRunGeneration;
			RenderFrameRing->latestSlot = 0;
			for (auto& slot : RenderFrameRing->slots)
			{
				std::memset(&slot, 0, sizeof(slot));
				slot.protocolVersion = OutRunVR::RenderFrameProtocolVersion;
				slot.structSize = sizeof(slot);
				slot.clientPid = self;
				slot.reserved[OutRunVR::RenderFrameRunGenerationIndex] =
					RenderFrameRunGeneration;
				MemoryBarrier();
				slot.magic = OutRunVR::RenderFrameMagic;
			}

			MemoryBarrier();
			ringSeq = InterlockedIncrement(
				reinterpret_cast<volatile LONG*>(&RenderFrameRing->publishSequence));
			if (ringSeq & 1)
				InterlockedIncrement(
					reinterpret_cast<volatile LONG*>(&RenderFrameRing->publishSequence));

			// The legacy R7 DirectGPU fallback has only a global frame ACK and no
			// transport generation. If the host keeps SharedPose mapped across a fast
			// game restart, an old high ACK could otherwise make the new run's frame
			// IDs (which restart at 1) look consumed before the host ever samples them.
			if (EnsureSharedState())
				InterlockedExchange(
					reinterpret_cast<volatile LONG*>(&SharedState->hostDirectConsumedFrameId),
					0);

			RenderFrameRingClaimed = true;
			spdlog::info(
				"VR Frame.v2: claimed run identity pid={} generation=0x{:08x}; stale slots and legacy DirectGPU ACK from previous game runs invalidated",
				self, RenderFrameRunGeneration);
			return true;
		}

		bool EnsureRenderFrameState()
		{
			if (RenderFrameRing)
				return ClaimRenderFrameRingForCurrentRun();

			RenderFrameMapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(sizeof(OutRunVR::SharedRenderFrameRing)), OutRunVR::RenderFrameMemoryName);
			if (!RenderFrameMapping) return false;
			const bool existed = GetLastError() == ERROR_ALREADY_EXISTS;
			RenderFrameRing = static_cast<OutRunVR::SharedRenderFrameRing*>(MapViewOfFile(RenderFrameMapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(OutRunVR::SharedRenderFrameRing)));
			if (!RenderFrameRing) return false;
			if (!existed)
			{
				std::memset(RenderFrameRing, 0, sizeof(*RenderFrameRing));
				RenderFrameRing->protocolVersion = OutRunVR::RenderFrameProtocolVersion;
				RenderFrameRing->structSize = sizeof(*RenderFrameRing);
				RenderFrameRing->slotCount = OutRunVR::RenderFrameRingSize;
				for (auto& slot : RenderFrameRing->slots)
				{
					slot.protocolVersion = OutRunVR::RenderFrameProtocolVersion;
					slot.structSize = sizeof(slot);
					slot.magic = OutRunVR::RenderFrameMagic;
				}
				MemoryBarrier();
				RenderFrameRing->magic = OutRunVR::RenderFrameMagic;
			}
			return ClaimRenderFrameRingForCurrentRun();
		}

		void PoisonFrame(OutRunVR::StereoFailureReason reason)
		{
			FrameStereoIncomplete = true;
			if (FrameFailureReason == OutRunVR::StereoFailureNone)
			{
				FrameFailureReason = reason;
				const auto index = static_cast<std::size_t>(reason);
				if (index < FailureCounts.size()) ++FailureCounts[index];
			}
		}

		bool ReadTrackedRenderState(IDirect3DDevice9* device,
			D3DRENDERSTATETYPE state, DWORD& out) noexcept;

        const QuestNativeEyePairMatrices* GetQuestNativeEyePairForPresent(
            std::uint32_t poseSequence) noexcept
        {
            if(poseSequence==0)return nullptr;
            if(QuestNativePairLatch.presentEpoch!=PresentEpoch) {
                QuestNativePairLatch={};
                QuestNativePairLatch.presentEpoch=PresentEpoch;
            }
            if(QuestNativePairLatch.resolved) {
                if(QuestNativePairLatch.poseSequence!=poseSequence ||
                   !QuestNativePairLatch.available)
                    return nullptr;
                return &QuestNativePairLatch.matrices;
            }

            QuestNativePairLatch.resolved=true;
            QuestNativePairLatch.poseSequence=poseSequence;
            QuestNativeEyePairMatrices pair{};
            std::uint32_t nativePoseSequence=0;
            QuestNativePairLatch.available=
                OutRunVRRenderer::GetQuestNativeEyeInversePair(
                    pair,nativePoseSequence) &&
                nativePoseSequence==poseSequence;
            if(!QuestNativePairLatch.available)
                return nullptr;
            std::memcpy(QuestNativePairLatch.matrices,pair,sizeof(pair));
            return &QuestNativePairLatch.matrices;
        }

        const D3DMATRIX* GetQuestHeadInverseForPresent(
            std::uint32_t poseSequence) noexcept
        {
            if(poseSequence==0)return nullptr;
            if(QuestNativePairLatch.presentEpoch!=PresentEpoch) {
                QuestNativePairLatch={};
                QuestNativePairLatch.presentEpoch=PresentEpoch;
            }
            if(QuestNativePairLatch.headResolved) {
                if(QuestNativePairLatch.headPoseSequence!=poseSequence ||
                   !QuestNativePairLatch.headAvailable)
                    return nullptr;
                return &QuestNativePairLatch.headInverse;
            }
            QuestNativePairLatch.headResolved=true;
            QuestNativePairLatch.headPoseSequence=poseSequence;
            float headBytes[16]{};
            std::uint32_t headPoseSequence=0;
            QuestNativePairLatch.headAvailable=
                OutRunVRRenderer::GetLatchedHeadInverse(
                    headBytes,headPoseSequence) &&
                headPoseSequence==poseSequence;
            if(!QuestNativePairLatch.headAvailable)
                return nullptr;
            std::memcpy(&QuestNativePairLatch.headInverse,headBytes,
                        sizeof(QuestNativePairLatch.headInverse));
            return MatrixFinite(QuestNativePairLatch.headInverse)
                ? &QuestNativePairLatch.headInverse : nullptr;
        }

		enum class EyeBuildResult { NonWorld, WorldStereo, FatalError };
		struct DrawStereoState
		{
			float originalConstants[16]{};
			float eyeConstants[2][16]{};
            float originalPbrView[16]{},originalPbrProjection[16]{};
            float originalPbrEye[4]{};
			D3DMATRIX fixedOriginalView{};
			D3DMATRIX fixedOriginalProjection{};
			D3DMATRIX fixedEyeView[2]{};
			D3DMATRIX fixedEyeProjection[2]{};
			bool worldStereo = false;
			bool fixedFunctionWorld = false;
            bool externalPbrWorld = false;
			bool fixedFunctionRotationOnly = false;
			std::uint32_t poseSequence = 0;
			OutRunVRRenderer::LatchedStereoFrame stereoFrame{};
		};

		EyeBuildResult BuildEyeConstants(IDirect3DDevice9* device, const OutRunVRRenderer::LatchedStereoFrame& stereo, DrawStereoState& state)
		{
			const std::uintptr_t trackedShader =
				CurrentVertexShaderIdentity.load(std::memory_order_acquire);
			const auto* externalPbr =
                OutRunVR::DinoSidecar::ActiveExternalStereoMesh ?
                OutRunVR::DinoSidecar::ActiveExternalPbrStereo : nullptr;
			if (trackedShader == 0 || externalPbr)
			{
				// R13/R29 intentionally masks the tracked identity to zero for
				// shader-based zero-disparity effects. Confirm the real D3D9
				// binding before treating this as a genuine fixed-function draw.
				IDirect3DVertexShader9* boundShader = nullptr;
				const HRESULT boundHr = device->GetVertexShader(&boundShader);
				if (FAILED(boundHr))
				{
					++FixedFunctionNonWorldDraws;
					return EyeBuildResult::NonWorld;
				}
				const bool shaderIdentityOk=externalPbr ?
                    boundShader==externalPbr->vertex : boundShader==nullptr;
                if(boundShader)boundShader->Release();
                if(!shaderIdentityOk)
                    return externalPbr ? EyeBuildResult::FatalError :
                        EyeBuildResult::NonWorld;
                if(externalPbr) {
                    IDirect3DPixelShader9* boundPixel=nullptr;
                    const HRESULT pixelHr=device->GetPixelShader(&boundPixel);
                    const bool pixelOk=SUCCEEDED(pixelHr) &&
                        boundPixel==externalPbr->pixel;
                    if(boundPixel)boundPixel->Release();
                    if(!pixelOk)return EyeBuildResult::FatalError;
                }

				DWORD fvf = 0;
				if (FAILED(device->GetFVF(&fvf)) || fvf == 0)
				{
					++FixedFunctionNonWorldDraws;
					return EyeBuildResult::NonWorld;
				}

				const DWORD positionType = fvf & D3DFVF_POSITION_MASK;
				switch (positionType)
				{
				case D3DFVF_XYZ:
				case D3DFVF_XYZB1:
				case D3DFVF_XYZB2:
				case D3DFVF_XYZB3:
				case D3DFVF_XYZB4:
				case D3DFVF_XYZB5:
					break;
				default:
					// XYZRHW and unknown/clip-space formats are screen-space
					// or otherwise already transformed; keep zero disparity.
					++FixedFunctionNonWorldDraws;
					return EyeBuildResult::NonWorld;
				}

				if (FAILED(device->GetTransform(
						D3DTS_VIEW, &state.fixedOriginalView)) ||
					FAILED(device->GetTransform(
						D3DTS_PROJECTION, &state.fixedOriginalProjection)))
				{
					++FixedFunctionNonWorldDraws;
					return EyeBuildResult::NonWorld;
				}

				const auto projectionClass =
					OutRunVR::PassPolicy::ClassifyProjectionSignature(
						state.fixedOriginalProjection._34,
						state.fixedOriginalProjection._44);
				if (projectionClass !=
					OutRunVR::PassPolicy::ProjectionClass::Perspective3D)
				{
					++FixedFunctionNonWorldDraws;
					return EyeBuildResult::NonWorld;
				}

				// R84 regression: a paused ESC/option/menu D3DXSprite can
				// bind fixed-function XYZ, perspective projection and disable
				// depth, exactly like the heuristic SkyRotationOnly signature.
				// R26's dedicated source-owned 2D path must win first; when
				// its original-c64/eye proof is missing, preserve a single
				// original UI draw rather than misroute the fallback as 3D sky.
				// SkyGlow here means the *post-process* blur, not the original
				// world sky sphere. Untagged genuine sky keeps the original
				// rotation-only path; F11/rank/world shadow stay separate.
				if (OutRunVR::GameSemantic::CapturePhysicalDrawCommand()
				        .DeniesGenericWorldFallback())
				{
					++FixedFunctionNonWorldDraws;
					return EyeBuildResult::NonWorld;
				}
				// Car-select and other theater/menu previews also use
				// fixed-function perspective XYZ. They are not VR world geometry
				// and must not receive the headset inverse/eye transforms.
				DWORD zEnable = D3DZB_TRUE;
				if (!ReadTrackedRenderState(device, D3DRS_ZENABLE, zEnable))
				{
					++FixedFunctionNonWorldDraws;
					return EyeBuildResult::NonWorld;
				}
				const auto physicalDraw =
					OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
				const bool exactWorldSky =
					physicalDraw.scope ==
					OutRunVR::GameSemantic::RenderScope::WorldSky;
				const auto fixedPolicy =
					OutRunVR::PassPolicy::ClassifyFixedFunctionStereo(
						projectionClass, GameplayActive(),
						zEnable != D3DZB_FALSE);
				if (fixedPolicy ==
					OutRunVR::PassPolicy::FixedFunctionStereoPolicy::NonWorld)
				{
					++FixedFunctionNonWorldDraws;
					return EyeBuildResult::NonWorld;
				}
				const bool rotationOnly =
					exactWorldSky ||
					fixedPolicy ==
					OutRunVR::PassPolicy::FixedFunctionStereoPolicy::SkyRotationOnly;

				if (stereo.poseSequence == 0 ||
					!MatrixFinite(state.fixedOriginalView) ||
					!MatrixFinite(state.fixedOriginalProjection))
					return EyeBuildResult::FatalError;

				// Original 4521C0 shader sky already uses a fixed head/eye
                // fallback; fixed-function rotation-only sky must use the
                // SAME basis for both original layers. Previously this
                // branch switched to Quest native eye pairs at race start,
                // making sky layers appear doubled/counter-rotated.
                // Non-sky world still uses native Quest eye pairs.
                const auto* fixedNativeEyePair=rotationOnly ? nullptr :
                    GetQuestNativeEyePairForPresent(stereo.poseSequence);
                D3DMATRIX fallbackHeadRotation{};
                const D3DMATRIX* appliedHeadInverse=nullptr;
                if(!fixedNativeEyePair) {
                    const auto* headInverse=
                        GetQuestHeadInverseForPresent(stereo.poseSequence);
                    if(!headInverse)return EyeBuildResult::FatalError;
                    appliedHeadInverse=headInverse;
                    if(rotationOnly) {
                        fallbackHeadRotation=*headInverse;
                        fallbackHeadRotation._41=0.f;
                        fallbackHeadRotation._42=0.f;
                        fallbackHeadRotation._43=0.f;
                        appliedHeadInverse=&fallbackHeadRotation;
                    }
                }

				for (int eye = 0; eye < 2; ++eye)
				{
					float eyeOffset[3]{
						stereo.eyeOffset[eye][0],
						stereo.eyeOffset[eye][1],
						stereo.eyeOffset[eye][2]
					};
					if (rotationOnly)
						eyeOffset[0] = eyeOffset[1] = eyeOffset[2] = 0.0f;
					const D3DMATRIX eyePose =
						MatrixFromQuaternionTranslation(
							stereo.eyeOrientation[eye], eyeOffset,
							Settings::VRWorldScale * Settings::VRStereoDepth);
					const D3DMATRIX eyeInverse = InverseRigid(eyePose);
					// Native Quest 2D6B98..2D6BFC directly computes:
                    // view_matrix(compose(inverse(yawOrigin),XrEyePose)).
                    // Mode1 only; menus and all other renderer owners retain
                    // the preexisting headInverse * localEyeInverse route.
                    if(fixedNativeEyePair) {
                        D3DMATRIX nativeView{};
                        std::memcpy(&nativeView,(*fixedNativeEyePair)[eye],
                                    sizeof(nativeView));
                        if(!MatrixFinite(nativeView))
                            return EyeBuildResult::FatalError;
                        // Original sky rotation-only contract: never move the
                        // sky sphere with headset translation or virtual IPD.
                        // Before this correction Quest mode1 bypassed the
                        // rotationOnly translation masking above, making the
                        // sky layer move as the headset position changed.
                        if(rotationOnly) {
                            nativeView._41=0.f;
                            nativeView._42=0.f;
                            nativeView._43=0.f;
                        }
                        state.fixedEyeView[eye]=MultiplyMatrix(
                            state.fixedOriginalView,nativeView);
                    } else {
                        state.fixedEyeView[eye] =
                            MultiplyMatrix(
                                MultiplyMatrix(
                                    state.fixedOriginalView,
                                    *appliedHeadInverse),
                                eyeInverse);
                    }
					state.fixedEyeProjection[eye] =
						ProjectionFromFov(
							state.fixedOriginalProjection,
							stereo.eyeFov[eye]);
					if (!MatrixFinite(state.fixedEyeView[eye]) ||
						!MatrixFinite(state.fixedEyeProjection[eye]))
						return EyeBuildResult::FatalError;
				}

				state.fixedFunctionWorld = true;
                if(externalPbr) {
                    // Save the original c4/c8 and pixel c1 before issuing
                    // either eye: D3D9's SetTransform never updates custom VS.
                    if(FAILED(device->GetVertexShaderConstantF(
                           4,state.originalPbrView,4)) ||
                       FAILED(device->GetVertexShaderConstantF(
                           8,state.originalPbrProjection,4)) ||
                       FAILED(device->GetPixelShaderConstantF(
                           1,state.originalPbrEye,1)))
                        return EyeBuildResult::FatalError;
                    state.externalPbrWorld=true;
                }
				state.fixedFunctionRotationOnly = rotationOnly;
				state.worldStereo = true;
				state.poseSequence = stereo.poseSequence;
				if (rotationOnly)
				{
					++FixedFunctionSkyRotationOnlyDraws;
                    if(Settings::VRQuestCockpitV2SkyProbe &&
                       (FixedFunctionSkyRotationOnlyDraws<=12u ||
                        FixedFunctionSkyRotationOnlyDraws%180u==0u))
                        spdlog::info(
                            "VR SKY COHERENT BASIS: fixedSkyCount={} "
                            "exactWorldSky={} nativePairUsed={} "
                            "poseSequence={} rotationOnly=1",
                            FixedFunctionSkyRotationOnlyDraws,exactWorldSky,
                            fixedNativeEyePair!=nullptr,stereo.poseSequence);
					if (!FirstFixedFunctionSkyRotationLogged)
					{
						FirstFixedFunctionSkyRotationLogged = true;
						spdlog::info(
							"VR SKY ROTATION: exact 4521C0 or depth-off fixed-function sky keeps headset rotation/FOV but removes head/IPD translation");
					}
				}
				else
				{
					++FixedFunctionWorldStereoDraws;
					if (!FirstFixedFunctionWorldLogged)
					{
						FirstFixedFunctionWorldLogged = true;
						spdlog::info(
							"VR FIXEDFN WORLD: depth-tested perspective XYZ receives latched head inverse + eye-local IPD/FOV");
					}
				}
				return EyeBuildResult::WorldStereo;
			}

			float verifiedConstants[16]{};
			std::uint32_t verifiedGeneration = 0, verifiedPoseSequence = 0;
			std::uintptr_t verifiedShaderIdentity = 0;
			std::uint64_t verifiedShaderSerial = 0;
			if (!OutRunVRRenderer::GetLastVerifiedWvp(verifiedConstants, verifiedGeneration, verifiedPoseSequence, verifiedShaderIdentity, verifiedShaderSerial)) return EyeBuildResult::NonWorld;
			std::uintptr_t shaderIdentity = 0; std::uint64_t shaderSerial = 0;
			if (!GetCurrentShaderEpoch(shaderIdentity, shaderSerial)) return EyeBuildResult::FatalError;
			if (verifiedShaderIdentity != shaderIdentity || verifiedShaderSerial != shaderSerial) return EyeBuildResult::NonWorld;
			if (verifiedGeneration == 0 || verifiedPoseSequence != stereo.poseSequence) return EyeBuildResult::FatalError;
			if (FAILED(device->GetVertexShaderConstantF(OutRunWvpRegister, state.originalConstants, OutRunWvpRegisterCount))) return EyeBuildResult::FatalError;
			if (!FloatArrayNear(state.originalConstants, verifiedConstants, 16, VerifiedWvpEpsilon)) return EyeBuildResult::FatalError;
			D3DMATRIX projection{}, invProjection{};
			if (!ReadProjection(projection) || !GetInverseProjection(projection, invProjection)) return EyeBuildResult::FatalError;
			D3DMATRIX uploadedT{}; std::memcpy(&uploadedT, state.originalConstants, sizeof(uploadedT));
			const D3DMATRIX currentWvp = TransposeMatrix(uploadedT);
			const D3DMATRIX correctedWorldView = MultiplyMatrix(currentWvp, invProjection);
			if (!MatrixFinite(correctedWorldView)) return EyeBuildResult::FatalError;
            const auto physicalDraw =
                OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
			const bool exactWorldSky =
                physicalDraw.scope ==
				OutRunVR::GameSemantic::RenderScope::WorldSky;
            bool exactSkyNativeEye[2]{false,false};
            // Exact original 0x4521C0 sky must use one deterministic
            // rotation-only basis for the whole race. Hardware logs showed
            // native-eye availability changing across Presents at race start
            // (and occasionally later), causing the two original sky layers
            // to alternate between native and fallback transforms. The
            // fallback already carries the latched head rotation plus each
            // OpenXR eye orientation with all translation removed, so keep it
            // as the sole exact-sky path. Non-sky programmable world draws
            // still use the Quest native eye pair when available.
            const auto* programmableNativeEyePair=
                exactWorldSky ? nullptr :
                GetQuestNativeEyePairForPresent(stereo.poseSequence);
            const D3DMATRIX* programmableHeadInverse=nullptr;
            if(programmableNativeEyePair || exactWorldSky) {
                programmableHeadInverse=
                    GetQuestHeadInverseForPresent(stereo.poseSequence);
                if(!programmableHeadInverse)
                    return EyeBuildResult::FatalError;
            }
			for (int eye = 0; eye < 2; ++eye)
			{
				const D3DMATRIX eyePose = MatrixFromQuaternionTranslation(stereo.eyeOrientation[eye], stereo.eyeOffset[eye], Settings::VRWorldScale * Settings::VRStereoDepth);
				D3DMATRIX eyeInverse = InverseRigid(eyePose);
                if(programmableNativeEyePair) {
                    if(exactWorldSky)exactSkyNativeEye[eye]=true;
                    D3DMATRIX nativeFullView{};
                    std::memcpy(&nativeFullView,
                                (*programmableNativeEyePair)[eye],
                                sizeof(nativeFullView));
                    if(!MatrixFinite(nativeFullView))
                        return EyeBuildResult::FatalError;
                    // This shader c64 source ALREADY contains the head
                    // inverse. Compensate its head transform before applying
                    // the exact Quest full-eye view, or headset motion would
                    // be applied twice to programmable world passes.
                    // For exact original 4521C0 sky, the replacement target
                    // keeps orientation only: no headset-position parallax
                    // and no per-eye IPD translation. Inverse(headInverse)
                    // still cancels the full transform already baked into c64.
                    if(exactWorldSky) {
                        nativeFullView._41=0.f;
                        nativeFullView._42=0.f;
                        nativeFullView._43=0.f;
                    }
                    eyeInverse=MultiplyMatrix(
                        InverseRigid(*programmableHeadInverse),nativeFullView);
                    if(!MatrixFinite(eyeInverse))
                        return EyeBuildResult::FatalError;
                } else if(exactWorldSky) {
                    D3DMATRIX rotationOnly=*programmableHeadInverse;
                    rotationOnly._41=0.f;
                    rotationOnly._42=0.f;
                    rotationOnly._43=0.f;
                    // Match the fixed-function 4521C0 fallback exactly:
                    // keep each OpenXR eye's orientation/cant, but remove
                    // positional IPD and headset translation. The old shader
                    // fallback omitted local eye orientation entirely, so the
                    // two original sky layers could disagree until the native
                    // Quest eye pair became available.
                    const float skyEyeOffset[3]{0.f,0.f,0.f};
                    const D3DMATRIX skyEyePose=
                        MatrixFromQuaternionTranslation(
                            stereo.eyeOrientation[eye],skyEyeOffset,
                            Settings::VRWorldScale *
                                Settings::VRStereoDepth);
                    const D3DMATRIX skyEyeInverse=InverseRigid(skyEyePose);
                    eyeInverse=MultiplyMatrix(
                        MultiplyMatrix(
                            InverseRigid(*programmableHeadInverse),rotationOnly),
                        skyEyeInverse);
                    if(!MatrixFinite(eyeInverse))
                        return EyeBuildResult::FatalError;
                }
				const D3DMATRIX eyeProjection = ProjectionFromFov(projection, stereo.eyeFov[eye]);
				const D3DMATRIX eyeWvp = MultiplyMatrix(MultiplyMatrix(correctedWorldView, eyeInverse), eyeProjection);
				if (!MatrixFinite(eyeWvp)) return EyeBuildResult::FatalError;
				const D3DMATRIX eyeWvpT = TransposeMatrix(eyeWvp); std::memcpy(state.eyeConstants[eye], &eyeWvpT, sizeof(eyeWvpT));
			}

            if (Settings::VRQuestCockpitV2SkyProbe) {
                if(exactWorldSky) {
                    ++ProgrammableExactWorldSkyDraws;
                    if(exactSkyNativeEye[0]!=exactSkyNativeEye[1]) {
                        ++ProgrammableSkyMixedEyeDraws;
                    } else {
                        const bool native=exactSkyNativeEye[0];
                        if(native)++ProgrammableSkyNativeViewDraws;
                        else ++ProgrammableSkyFallbackViewDraws;
                        if(ProgrammableSkyLastModeKnown &&
                           ProgrammableSkyLastNative!=native)
                            ++ProgrammableSkyViewModeSwitches;
                        ProgrammableSkyLastModeKnown=true;
                        ProgrammableSkyLastNative=native;
                    }
                }
                DWORD depth=D3DZB_TRUE;
                if(ReadTrackedRenderState(device,D3DRS_ZENABLE,depth) &&
                   depth==D3DZB_FALSE) {
                    ++ProgrammableDepthOffWorldDraws;
                    if(!exactWorldSky) {
                        const auto count=++ProgrammableNonSkyDepthOffWorldDraws;
                        if(count<=24u || count%180u==0u)
                            spdlog::info(
                                "VR SKY NONEXACT DEPTH-OFF: count={} "
                                "scope={} producer={} queued={} "
                                "shader=0x{:X} shaderSerial={} "
                                "worldViewT={:.4f},{:.4f},{:.4f} "
                                "projection34={:.4f} projection44={:.4f}",
                                count,
                                static_cast<unsigned>(physicalDraw.scope),
                                static_cast<unsigned>(physicalDraw.producer),
                                physicalDraw.queued,
                                shaderIdentity,shaderSerial,
                                correctedWorldView._41,
                                correctedWorldView._42,
                                correctedWorldView._43,
                                projection._34,projection._44);
                    }
                }
            }
            state.worldStereo = true; state.poseSequence = stereo.poseSequence; return EyeBuildResult::WorldStereo;
		}

		void InvalidateTrackedRenderStates() noexcept
		{
			TrackedRenderStateValid.fill(false);
			TrackedRenderStateReads.fill(0);
		}

		bool ReadTrackedRenderState(IDirect3DDevice9* device,
			D3DRENDERSTATETYPE state, DWORD& out) noexcept
		{
			const auto index = static_cast<std::size_t>(state);
			if (!device || index >= TrackedRenderStateValue.size())
				return false;
			if (TrackedRenderStateValid[index])
			{
				auto& reads = TrackedRenderStateReads[index];
				// R13's effect draw guard reads five tracked states per draw.
				// A proven R22/R31 setter + StateBlock Apply/recording chain
				// invalidates these values at every mutating boundary: repeated
				// 16-draw D3D9 GetRenderState probes are then pure driver churn.
				// Preserve periodic live sampling whenever coverage is lost,
				// recording is underway or an internal eye pass is active.
				const bool trusted = OutRunVR::State::StateBlockTracker::Reliable() &&
					!OutRunVR::State::StateBlockTracker::Recording() &&
					!InternalStereoPass;
				if (trusted || ++reads < 16)
				{
					++TrackedRenderStateCacheHits;
					out = TrackedRenderStateValue[index];
					return true;
				}
				reads = 0;
			}
			DWORD live = 0;
			if (FAILED(device->GetRenderState(state, &live)))
			{
				if (!TrackedRenderStateValid[index])
					return false;
				out = TrackedRenderStateValue[index];
				return true;
			}
			++TrackedRenderStateLiveValidations;
			if (TrackedRenderStateValid[index] &&
				TrackedRenderStateValue[index] != live)
				++TrackedRenderStateMismatches;
			TrackedRenderStateValue[index] = live;
			TrackedRenderStateValid[index] = true;
			out = live;
			return true;
		}

		void PrimeTrackedRenderStates(IDirect3DDevice9* device) noexcept
		{
			InvalidateTrackedRenderStates();
			if (!device) return;
			constexpr D3DRENDERSTATETYPE states[] = {
				D3DRS_ZENABLE, D3DRS_ZWRITEENABLE,
				D3DRS_ALPHABLENDENABLE, D3DRS_ALPHATESTENABLE,
				D3DRS_CULLMODE, D3DRS_COLORWRITEENABLE,
				D3DRS_STENCILENABLE, D3DRS_STENCILWRITEMASK,
				D3DRS_STENCILFAIL, D3DRS_STENCILZFAIL,
				D3DRS_STENCILPASS, D3DRS_TWOSIDEDSTENCILMODE,
				D3DRS_CCW_STENCILFAIL, D3DRS_CCW_STENCILZFAIL,
				D3DRS_CCW_STENCILPASS
			};
			for (const auto state : states)
			{
				const auto index = static_cast<std::size_t>(state);
				DWORD value = 0;
				if (index < TrackedRenderStateValue.size() &&
					SUCCEEDED(device->GetRenderState(state, &value)))
				{
					TrackedRenderStateValue[index] = value;
					TrackedRenderStateValid[index] = true;
				}
			}
		}

		HRESULT __stdcall SetRenderStateDest(IDirect3DDevice9* device,
			D3DRENDERSTATETYPE state, DWORD value)
		{
			const HRESULT hr = SetRenderStateHook.stdcall<HRESULT>(
				device, state, value);
			const auto index = static_cast<std::size_t>(state);
			if (SUCCEEDED(hr) && !InternalStereoPass && IsGameDevice(device) &&
				index < TrackedRenderStateValue.size())
			{
				TrackedRenderStateValue[index] = value;
				TrackedRenderStateValid[index] = true;
				TrackedRenderStateReads[index] = 0;
			}
			return hr;
		}

		bool CurrentDrawMatchesVerifiedWorld(IDirect3DDevice9* device)
		{
			(void)device;
			float verified[16]{}, current[16]{};
			std::uint32_t generation = 0, poseSequence = 0;
			std::uintptr_t verifiedShader = 0, currentShader = 0, writeShader = 0;
			std::uint64_t verifiedSerial = 0, currentSerial = 0;
			std::uint64_t writeSerial = 0, writeDrawSerial = 0, writeShaderSerial = 0;
			if (!OutRunVRRenderer::GetLastVerifiedWvp(
					verified, generation, poseSequence,
					verifiedShader, verifiedSerial) ||
				generation == 0 || poseSequence == 0)
				return false;
			if (!GetCurrentShaderEpoch(currentShader, currentSerial) ||
				currentShader != verifiedShader || currentSerial != verifiedSerial)
				return false;
			if (!OutRunVRRenderer::GetLastGameWvpWrite(
					current, writeSerial, writeDrawSerial,
					writeShader, writeShaderSerial) ||
				writeShader != currentShader || writeShaderSerial != currentSerial)
				return false;
			return FloatArrayNear(current, verified, 16, VerifiedWvpEpsilon);
		}

        // Defined after the resource owner; eye-state helpers also serve R30.
        std::uint64_t R7EyeStateGeneration() noexcept;
        std::pair<std::uint64_t,std::uint64_t> R7EyeStateFrame() noexcept;

        bool SetWvpOneRegisterAtATime(IDirect3DDevice9* device, const float* constants)
        {
            const auto generation=R7EyeStateGeneration();
            const auto frame=R7EyeStateFrame();
            const auto writer=OutRunVR::InternalWvp::Serial();
            for(UINT reg=0;reg<OutRunWvpRegisterCount;++reg){
                if((R7EyeStateGeneration()!=generation||R7EyeStateFrame()!=frame||
                    OutRunVR::InternalWvp::Serial()!=writer) ||
                    FAILED(OutRunVR::InternalWvp::Write(device,
                        OutRunWvpRegister+reg,constants+reg*4,1)))return false;
            }
            return (R7EyeStateGeneration()==generation&&R7EyeStateFrame()==frame&&
                OutRunVR::InternalWvp::Serial()==writer);
        }

        // Ordinary HRESULT failures require independent recovery. A reset
        // retires the entire saved state: do not write it into the new owner.
        bool RestoreWvpOneRegisterAtATime(IDirect3DDevice9* device, const float* constants)
        {
            const auto generation=R7EyeStateGeneration();
            const auto frame=R7EyeStateFrame();
            const auto writer=OutRunVR::InternalWvp::Serial();
            bool ok=true;
            for(UINT reg=0;reg<OutRunWvpRegisterCount;++reg){
                if((R7EyeStateGeneration()!=generation||R7EyeStateFrame()!=frame||
                    OutRunVR::InternalWvp::Serial()!=writer))return false;
                if(FAILED(OutRunVR::InternalWvp::Write(device,
                    OutRunWvpRegister+reg,constants+reg*4,1)))ok=false;
            }
            return ok&&(R7EyeStateGeneration()==generation&&R7EyeStateFrame()==frame&&
                OutRunVR::InternalWvp::Serial()==writer);
        }

        // The PBR VS consumes c4/c8 directly (not D3DTS_VIEW/PROJECTION).
        // Its pixel shader also requires the matching per-eye camera position.
        bool SetExternalPbrEyeConstants(IDirect3DDevice9* device,
            const DrawStereoState& draw,int eye)
        {
            if(!device || !draw.externalPbrWorld || eye<0 || eye>1)
                return false;
            const auto generation=R7EyeStateGeneration();
            const auto frame=R7EyeStateFrame();
            auto current=[&](){return (R7EyeStateGeneration()==generation&&R7EyeStateFrame()==frame);};
            const auto& view=draw.fixedEyeView[eye];
            const auto& projection=draw.fixedEyeProjection[eye];
            float camera[4]{};
            if(!OutRunVR::DinoSidecar::ExternalPbrEyeConstants(
                    &view.m[0][0],draw.originalPbrEye[3],camera))
                return false;
            return current()&&SUCCEEDED(device->SetVertexShaderConstantF(
                    4,&view.m[0][0],4)) && current() &&
                SUCCEEDED(device->SetVertexShaderConstantF(
                    8,&projection.m[0][0],4)) && current() &&
                SUCCEEDED(device->SetPixelShaderConstantF(1,camera,1))&&current();
        }

        bool RestoreExternalPbrConstants(IDirect3DDevice9* device,
            const DrawStereoState& draw)
        {
            if(!device || !draw.externalPbrWorld)return false;
            const auto generation=R7EyeStateGeneration();
            const auto frame=R7EyeStateFrame();
            auto current=[&](){return (R7EyeStateGeneration()==generation&&R7EyeStateFrame()==frame);};
            const bool viewOk=SUCCEEDED(device->SetVertexShaderConstantF(
                4,draw.originalPbrView,4));
            if(!current())return false;
            const bool projOk=SUCCEEDED(device->SetVertexShaderConstantF(
                8,draw.originalPbrProjection,4));
            if(!current())return false;
            const bool eyeOk=SUCCEEDED(device->SetPixelShaderConstantF(
                1,draw.originalPbrEye,1));
            return viewOk&&projOk&&eyeOk&&current();
        }

        bool SetFixedFunctionEyeTransforms(IDirect3DDevice9* device,
            const DrawStereoState& draw,int eye)
        {
            const auto generation=R7EyeStateGeneration();
            const auto frame=R7EyeStateFrame();
            auto current=[&](){return (R7EyeStateGeneration()==generation&&R7EyeStateFrame()==frame);};
            return device&&eye>=0&&eye<2&&
                SUCCEEDED(device->SetTransform(
                    D3DTS_VIEW,&draw.fixedEyeView[eye]))&&current()&&
                SUCCEEDED(device->SetTransform(
                    D3DTS_PROJECTION,&draw.fixedEyeProjection[eye]))&&current();
        }

        bool RestoreFixedFunctionTransforms(IDirect3DDevice9* device,
            const DrawStereoState& draw)
        {
            if(!device)return false;
            const auto generation=R7EyeStateGeneration();
            const auto frame=R7EyeStateFrame();
            const bool viewOk=SUCCEEDED(device->SetTransform(
                D3DTS_VIEW,&draw.fixedOriginalView));
            if((R7EyeStateGeneration()!=generation||R7EyeStateFrame()!=frame))return false;
            const bool projectionOk=SUCCEEDED(device->SetTransform(
                D3DTS_PROJECTION,&draw.fixedOriginalProjection));
            return viewOk&&projectionOk&&(R7EyeStateGeneration()==generation&&R7EyeStateFrame()==frame);
        }

		bool FormatHasStencil(D3DFORMAT format)
		{
			switch (format) { case D3DFMT_D15S1: case D3DFMT_D24S8: case D3DFMT_D24X4S4: case D3DFMT_D24FS8: return true; default: return false; }
		}
		bool SurfaceHasStencil(IDirect3DSurface9* surface)
		{
			if (!surface) return false;
			// Every repeated stereo draw shares the tracked depth surface. Skip
			// its COM GetDesc after the first successful format probe only.
			if (surface == TrackedDepthStencil && TrackedStencilFormatKnown)
				return TrackedStencilFormatHasStencil;
			D3DSURFACE_DESC desc{};
			if (FAILED(surface->GetDesc(&desc))) return false;
			const bool hasStencil = FormatHasStencil(desc.Format);
			if (surface == TrackedDepthStencil)
			{
				TrackedStencilFormatHasStencil = hasStencil;
				TrackedStencilFormatKnown = true;
			}
			return hasStencil;
		}
		bool DepthTestActive(IDirect3DDevice9* device) { if (!device || !TrackedDepthStencil) return false; DWORD enabled=D3DZB_TRUE; if (!ReadTrackedRenderState(device,D3DRS_ZENABLE,enabled)) return true; return enabled!=D3DZB_FALSE; }
		bool StencilTestActive(IDirect3DDevice9* device) { if (!device || !SurfaceHasStencil(TrackedDepthStencil)) return false; DWORD enabled=FALSE; if (!ReadTrackedRenderState(device,D3DRS_STENCILENABLE,enabled)) return true; return enabled!=FALSE; }
		bool LeftDrawMayWriteDepth(IDirect3DDevice9* device) { if(!device||!TrackedDepthStencil)return false;DWORD zEnable=D3DZB_TRUE,zWrite=TRUE;if(!ReadTrackedRenderState(device,D3DRS_ZENABLE,zEnable)||!ReadTrackedRenderState(device,D3DRS_ZWRITEENABLE,zWrite))return true;return zEnable!=D3DZB_FALSE&&zWrite!=FALSE; }
		bool LeftDrawMayWriteStencil(IDirect3DDevice9* device)
		{
			if(!device||!SurfaceHasStencil(TrackedDepthStencil))return false;DWORD enabled=FALSE,writeMask=0;if(!ReadTrackedRenderState(device,D3DRS_STENCILENABLE,enabled)||!ReadTrackedRenderState(device,D3DRS_STENCILWRITEMASK,writeMask))return true;if(!enabled||writeMask==0)return false;DWORD fail=D3DSTENCILOP_KEEP,zfail=D3DSTENCILOP_KEEP,pass=D3DSTENCILOP_KEEP;if(!ReadTrackedRenderState(device,D3DRS_STENCILFAIL,fail)||!ReadTrackedRenderState(device,D3DRS_STENCILZFAIL,zfail)||!ReadTrackedRenderState(device,D3DRS_STENCILPASS,pass))return true;if(fail!=D3DSTENCILOP_KEEP||zfail!=D3DSTENCILOP_KEEP||pass!=D3DSTENCILOP_KEEP)return true;DWORD twoSided=FALSE;if(!ReadTrackedRenderState(device,D3DRS_TWOSIDEDSTENCILMODE,twoSided))return true;if(!twoSided)return false;DWORD cFail=D3DSTENCILOP_KEEP,cZFail=D3DSTENCILOP_KEEP,cPass=D3DSTENCILOP_KEEP;if(!ReadTrackedRenderState(device,D3DRS_CCW_STENCILFAIL,cFail)||!ReadTrackedRenderState(device,D3DRS_CCW_STENCILZFAIL,cZFail)||!ReadTrackedRenderState(device,D3DRS_CCW_STENCILPASS,cPass))return true;return cFail!=D3DSTENCILOP_KEEP||cZFail!=D3DSTENCILOP_KEEP||cPass!=D3DSTENCILOP_KEEP;
		}
		void InvalidateRightDepthStencilIfLeftMayWrite(IDirect3DDevice9* device) { if(RightDepthSynchronized&&LeftDrawMayWriteDepth(device))RightDepthSynchronized=false;if(RightStencilSynchronized&&LeftDrawMayWriteStencil(device))RightStencilSynchronized=false; }
        // A recent full clear can be replayed only until the next potential
        // LEFT depth/stencil write. Keep the no-receipt hot path free of
        // render-state probes. Internal RIGHT replay must not revoke LEFT.
        bool R7CandidateDisjointOffscreenRaster(IDirect3DDevice9* device,bool ownedTransfer=false) noexcept;
        bool R7RetirePendingRawSceneDepth(IDirect3DDevice9* device) noexcept;
        void R7InvalidateSealedContent() noexcept
        {
            ++R7AuxiliaryContentSerial;
            if(R7SubmittedRasterEpoch!=PresentEpoch||!R7SubmittedRasterEpoch)return;
            ++R7SubmittedRasterSerial;
            ExternalAtomicReplayEpoch=0;
        }
        void RevokeDepthClearReplayBeforeLeftDraw(IDirect3DDevice9* device,
            bool mirrorCandidate=false)
        {
            if(IsGameDevice(device))R7InvalidateSealedContent();
            // R29 raw wrappers also enter here, including internal routes.
            // Any unmirrored physical draw may change color or depth.
            if(ExternalAtomicReplayEpoch && !mirrorCandidate && IsGameDevice(device) &&
                !R7CandidateDisjointOffscreenRaster(device))
                ExternalAtomicReplayEpoch=0;
            if(InternalStereoPass || !LastMainDepthClearStamp.Current(PresentEpoch) ||
                !IsGameDevice(device))return;
            DWORD writes=0;
            if((LastMainDepthClearStamp.flags&D3DCLEAR_ZBUFFER) &&
                LeftDrawMayWriteDepth(device))writes|=D3DCLEAR_ZBUFFER;
            if((LastMainDepthClearStamp.flags&D3DCLEAR_STENCIL) &&
                LeftDrawMayWriteStencil(device))writes|=D3DCLEAR_STENCIL;
            LastMainDepthClearStamp.OnPotentialWrite(writes);
        }
        // Direct stock fallbacks bypass the R7 detour. Retire the inactive
        // pair before the physical write, even on a failed driver call.
        template<class Call>
        HRESULT R7ExecuteUnmirroredGameRaster(IDirect3DDevice9* device,
            Call&& call,bool clear=false,DWORD flags=0) noexcept
        {
            if(IsGameDevice(device)){
                if(R7RetirePendingRawSceneDepth(device))return call();
                if(clear){
                    R7InvalidateSealedContent();
                    if(!R7CandidateDisjointOffscreenRaster(device))ExternalAtomicReplayEpoch=0;
                    LastMainDepthClearStamp.OnPotentialWrite(flags&(D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL));
                }else{
                    RevokeDepthClearReplayBeforeLeftDraw(device);
                }
            }
            return call();
        }
		bool ViewportCoversStereoBackbuffer(IDirect3DDevice9* device) { if(!device||!BackBufferDesc.Width||!BackBufferDesc.Height)return false;D3DVIEWPORT9 viewport{};if(FAILED(device->GetViewport(&viewport)))return false;return viewport.X==0&&viewport.Y==0&&viewport.Width==BackBufferDesc.Width&&viewport.Height==BackBufferDesc.Height; }
		bool ClearCoversStereoBackbuffer(IDirect3DDevice9* device,DWORD count,const D3DRECT* rects)
		{
			if(!ViewportCoversStereoBackbuffer(device))return false;
			if(count==0)return true;
			if(!rects)return false;
			for(DWORD i=0;i<count;++i)
			{
				const auto&r=rects[i];
				if(r.x1<=0&&r.y1<=0&&r.x2>=static_cast<LONG>(BackBufferDesc.Width)&&r.y2>=static_cast<LONG>(BackBufferDesc.Height))return true;
			}
			// Review 01514: a full depth/stencil clear split into exactly
			// two contiguous full-height or full-width bands is still
			// whole-surface. Avoid an unbounded/general rectangle-union
			// algorithm on the 120-Hz Draw/Clear path; reject other tilings.
			if(count==2)
			{
				const auto&a=rects[0],&c=rects[1];
				const LONG width=static_cast<LONG>(BackBufferDesc.Width);
				const LONG height=static_cast<LONG>(BackBufferDesc.Height);
				const bool validA=a.x2>a.x1&&a.y2>a.y1;
				const bool validC=c.x2>c.x1&&c.y2>c.y1;
				if(validA&&validC)
				{
					const bool fullHeight=a.y1<=0&&c.y1<=0&&
						a.y2>=height&&c.y2>=height;
					const bool fullWidth=a.x1<=0&&c.x1<=0&&
						a.x2>=width&&c.x2>=width;
					if(fullHeight&&
						((a.x1<=0&&c.x2>=width&&a.x2>=c.x1)||
						 (c.x1<=0&&a.x2>=width&&c.x2>=a.x1)))return true;
					if(fullWidth&&
						((a.y1<=0&&c.y2>=height&&a.y2>=c.y1)||
						 (c.y1<=0&&a.y2>=height&&c.y2>=a.y1)))return true;
				}
			}
			return false;
		}
		bool DepthDescMatches(const D3DSURFACE_DESC&a,const D3DSURFACE_DESC&b)
		{
			return a.Width==b.Width&&a.Height==b.Height&&a.Format==b.Format&&a.MultiSampleType==b.MultiSampleType&&a.MultiSampleQuality==b.MultiSampleQuality;
		}
		void RecordFullMainDepthClear(IDirect3DDevice9*device,DWORD count,const D3DRECT*rects,DWORD flags,float z,DWORD stencil)
		{
			const DWORD depthFlags=flags&(D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL);
			if(!depthFlags||!TargetIsBackBuffer()||!TrackedDepthStencil||!ClearCoversStereoBackbuffer(device,count,rects))return;
			D3DSURFACE_DESC desc{};if(FAILED(TrackedDepthStencil->GetDesc(&desc)))return;
			LastMainDepthClearStamp.Record(PresentEpoch,depthFlags);LastMainDepthClearZ=z;LastMainDepthClearStencil=stencil;LastMainDepthClearDesc=desc;++FullMainDepthClears;
			if(!FirstMainClearLogged){FirstMainClearLogged=true;spdlog::info("VR stereo: full main depth clear observed count={} flags=0x{:x} z={} stencil={} epoch={}",count,static_cast<unsigned>(depthFlags),z,stencil,PresentEpoch);}
		}

		void RetireDirectInteropProbePublication() noexcept
		{
			if(SharedState&&SharedState->magic==OutRunVR::SharedMagic){InterlockedExchange(reinterpret_cast<volatile LONG*>(&SharedState->clientInteropProbeToken),0);InterlockedExchange(reinterpret_cast<volatile LONG*>(&SharedState->clientInteropProbeHandle),0);}
		}

		void ReleaseDirectInteropProbe() noexcept
		{
            ++R7ProbeRetirementSerial;
            RetireDirectInteropProbePublication();
            R7ProbeHost={};R7ProbeShared=nullptr;R7ProbeDevice=nullptr;
            auto* fence=DirectInteropProbeFence;auto* surface=DirectInteropProbeSurface;
            auto* texture=DirectInteropProbeTexture;
            DirectInteropProbeFence=nullptr;DirectInteropProbeSurface=nullptr;DirectInteropProbeTexture=nullptr;
            DirectInteropProbeHandle=nullptr;DirectInteropProbeToken=0;DirectInteropVerified=false;
            ReleaseCom(fence);ReleaseCom(surface);ReleaseCom(texture);
		}

		void ReleaseDirectTransportSlotObjects() noexcept
		{
            // Retire the entire visible ring before the first driver Release.
            // A nested reset/reallocation must not be erased by the old loop.
            auto retired=DirectTransportSlots;
            DirectTransportSlots={};
            for(auto& slot:retired){
                ReleaseCom(slot.fence);ReleaseCom(slot.leftSurface);ReleaseCom(slot.leftTexture);
                ReleaseCom(slot.rightSurface);ReleaseCom(slot.rightTexture);
            }
		}

		void RetireDirectTransportFramePublications() noexcept
		{
			if(!RenderFrameRing||!RenderFrameRingClaimed||
				RenderFrameRing->clientPid!=GetCurrentProcessId()||
				RenderFrameRing->reserved0!=RenderFrameRunGeneration)return;

			LONG ringSeq=InterlockedIncrement(reinterpret_cast<volatile LONG*>(&RenderFrameRing->publishSequence));
			if((ringSeq&1)==0)ringSeq=InterlockedIncrement(reinterpret_cast<volatile LONG*>(&RenderFrameRing->publishSequence));
			MemoryBarrier();
			for(auto&frame:RenderFrameRing->slots)
			{
				LONG seq=InterlockedIncrement(reinterpret_cast<volatile LONG*>(&frame.sequence));
				if((seq&1)==0)seq=InterlockedIncrement(reinterpret_cast<volatile LONG*>(&frame.sequence));
				MemoryBarrier();
				if(frame.reserved[OutRunVR::RenderFrameRunGenerationIndex]==RenderFrameRunGeneration&&
					(frame.flags&OutRunVR::RenderFrameDirectGpuTransport)!=0)
				{
					frame.frameId=0;
					frame.flags&=~OutRunVR::RenderFrameDirectGpuTransport;
					frame.reserved[OutRunVR::RenderFrameDirectLeftHandleIndex]=0;
					frame.reserved[OutRunVR::RenderFrameDirectRightHandleIndex]=0;
					frame.reserved[OutRunVR::RenderFrameDirectWidthIndex]=0;
					frame.reserved[OutRunVR::RenderFrameDirectHeightIndex]=0;
					frame.reserved[OutRunVR::RenderFrameDirectFormatIndex]=0;
					frame.reserved[OutRunVR::RenderFrameDirectGenerationIndex]=0;
					frame.reserved[OutRunVR::RenderFrameDirectSlotIndex]=0;
				}
				MemoryBarrier();
				seq=InterlockedIncrement(reinterpret_cast<volatile LONG*>(&frame.sequence));
				if(seq&1)InterlockedIncrement(reinterpret_cast<volatile LONG*>(&frame.sequence));
			}
			MemoryBarrier();
			ringSeq=InterlockedIncrement(reinterpret_cast<volatile LONG*>(&RenderFrameRing->publishSequence));
			if(ringSeq&1)InterlockedIncrement(reinterpret_cast<volatile LONG*>(&RenderFrameRing->publishSequence));
		}


        // D3D9 Discard surfaces lose contents when unbound, even if the
        // exact pointer is restored. Descriptors do not expose Discard.
        // Record provenance on the COM resource itself, not a recyclable
        // pointer in a process-lifetime map. Zero is explicit non-discard;
        // automatic depth proof is scoped to the Create/Reset generation.
        constexpr GUID R7DepthRetentionGuid{0x04e376c5,0x69df,0x43ad,{0xa0,0xd2,0x73,0x18,0x7e,0x11,0x75,0x9b}};
        constexpr std::uint64_t R7DiscardDepthTag=~std::uint64_t{0};
        std::uint64_t R7AutomaticDepthGeneration=1;
        void R7ForgetAutomaticDepthProof() noexcept
        {
            if(++R7AutomaticDepthGeneration==R7DiscardDepthTag||!R7AutomaticDepthGeneration)R7AutomaticDepthGeneration=1;
        }
        void R7MarkDepthRetention(IDirect3DSurface9* surface,std::uint64_t proof) noexcept
        {
            if(surface)surface->SetPrivateData(R7DepthRetentionGuid,&proof,
                static_cast<DWORD>(sizeof(proof)),0);
        }
        bool R7ReadDepthRetention(IDirect3DSurface9* surface,std::uint64_t& proof) noexcept
        {
            DWORD size=static_cast<DWORD>(sizeof(proof));
            return surface&&SUCCEEDED(surface->GetPrivateData(R7DepthRetentionGuid,&proof,&size))&&
                size==sizeof(proof);
        }
        bool R7DepthRetentionProven(IDirect3DSurface9* surface) noexcept
        {
            std::uint64_t proof=0;
            return R7ReadDepthRetention(surface,proof)&&
                (proof==0||proof==R7AutomaticDepthGeneration);
        }
        bool R7DepthDiscardProven(IDirect3DSurface9* surface) noexcept {
            std::uint64_t proof=0;
            return R7ReadDepthRetention(surface,proof)&&proof==R7DiscardDepthTag;
        }
        // A fresh classic Create/Reset can establish automatic identity.
        // ResetEx preserves state/resources, so only an existing resource tag
        // from the preceding generation can prove retained automatic depth.
        // Never certify an arbitrary post-ResetEx binding from PP alone.
        void R7CaptureAutomaticDepth(IDirect3DDevice9* device,std::uint64_t previous) noexcept
        {
            const auto generation=R7AutomaticDepthGeneration;
            if(!device||device->GetNumberOfSwapChains()!=1||previous==generation)return;
            IDirect3DSwapChain9* chain=nullptr;
            D3DPRESENT_PARAMETERS pp{};
            const bool safe=SUCCEEDED(device->GetSwapChain(0,&chain))&&chain&&
                SUCCEEDED(chain->GetPresentParameters(&pp))&&pp.EnableAutoDepthStencil;
            ReleaseCom(chain);
            if(!safe||R7AutomaticDepthGeneration!=generation)return;
            IDirect3DSurface9* depth=nullptr;
            if(SUCCEEDED(device->GetDepthStencilSurface(&depth))&&depth){
                std::uint64_t tag=0;
                const bool discard=(pp.Flags&D3DPRESENTFLAG_DISCARD_DEPTHSTENCIL)!=0;
                const bool retained=!previous||(R7ReadDepthRetention(depth,tag)&&
                    (tag==previous||(discard&&tag==R7DiscardDepthTag)));
                if(retained&&R7AutomaticDepthGeneration==generation)
                    R7MarkDepthRetention(depth,discard?R7DiscardDepthTag:generation);
            }
            ReleaseCom(depth);
        }
        void R7CaptureFreshAutomaticDepth(IDirect3DDevice9* device) noexcept
        {
            R7CaptureAutomaticDepth(device,0);
        }
        void R7RevalidateRetainedAutomaticDepth(IDirect3DDevice9* device,std::uint64_t previous) noexcept
        {
            if(previous)R7CaptureAutomaticDepth(device,previous);
        }
        // Base and Ex creation can delegate to each other inside the driver.
        // Only the outer API contract may prove retention; never let a nested
        // FALSE call mark a surface returned by an outer discard/failure call.
        thread_local unsigned R7DepthCreationNesting=0;
        struct R7DepthCreationScope {
            bool outer;
            R7DepthCreationScope() noexcept:outer(R7DepthCreationNesting++==0){}
            ~R7DepthCreationScope(){--R7DepthCreationNesting;}
        };
        HRESULT __stdcall CreateDepthRetentionDest(IDirect3DDevice9* device,
            UINT width,UINT height,D3DFORMAT format,D3DMULTISAMPLE_TYPE samples,
            DWORD quality,BOOL discard,IDirect3DSurface9** out,HANDLE* shared)
        {
            R7DepthCreationScope scope;
            const HRESULT hr=CreateDepthRetentionHook.stdcall<HRESULT>(device,
                width,height,format,samples,quality,discard,out,shared);
            if(scope.outer&&SUCCEEDED(hr)&&!shared&&out&&*out&&
                StereoBaseCallbacksArmed.load(std::memory_order_acquire)&&IsGameDevice(device))
                R7MarkDepthRetention(*out,discard?R7DiscardDepthTag:0);
            return hr;
        }
        HRESULT __stdcall CreateDepthRetentionExDest(IDirect3DDevice9Ex* device,
            UINT width,UINT height,D3DFORMAT format,D3DMULTISAMPLE_TYPE samples,
            DWORD quality,BOOL discard,IDirect3DSurface9** out,HANDLE* shared,DWORD usage)
        {
            R7DepthCreationScope scope;
            const HRESULT hr=CreateDepthRetentionExHook.stdcall<HRESULT>(device,
                width,height,format,samples,quality,discard,out,shared,usage);
            if(scope.outer&&SUCCEEDED(hr)&&!shared&&out&&*out&&
                StereoBaseCallbacksArmed.load(std::memory_order_acquire)&&IsGameDevice(device))
                R7MarkDepthRetention(*out,discard?R7DiscardDepthTag:0);
            return hr;
        }

        // EXT16-011 A1: an inactive, renderer-owned pair. Allocation never
        // binds, clears, copies or publishes a live eye. Depth contents are
        // deliberately undefined until a future scene replay seeds them.
        struct R7AtomicCandidatePair
        {
            struct Eye {
                IDirect3DSurface9* color=nullptr;
                IDirect3DSurface9* depth=nullptr;
            };
            Eye eyes[2]{};
            // Both attachments belong to the same eye/epoch. A matching depth
            // alone cannot identify a color target with equivalent scene pixels.
            IDirect3DSurface9* provenLiveColor[2]{};
            IDirect3DSurface9* provenLiveDepth[2]{};
            // Keep the exact seed attachments alive across auxiliary target
            // switches. Pointer equality is otherwise vulnerable to COM reuse.
            Eye provenLiveLeases[2]{};
            // Four scene-derived RT snapshots per eye (even/odd slots). Keep the
            // stock identity alive even after proof expiry: a later escaping
            // read of its stock pixels must not become an independent source.
            struct SceneCopy {
                IDirect3DSurface9* stock=nullptr;
                IDirect3DSurface9* mirror=nullptr;
                std::uint64_t id=0,epoch=0,boundary=0,serial=0;
                IDirect3DTexture9* stockTexture=nullptr;
                IDirect3DTexture9* mirrorTexture=nullptr;
                IDirect3DSurface9* stockDepth=nullptr;
                IDirect3DSurface9* mirrorDepth=nullptr;
                std::uint64_t depthSerial=0;
                // Sampleable depth is an independently owned texture pair.
                // depthSerial identifies its last verified Z transaction;
                // only an exact CURRENT serial authorizes bound-Z reuse.
                // A detached depth texture keeps its historical serial and
                // independent epoch when its color receipt is overwritten.
                IDirect3DTexture9* stockDepthTexture=nullptr;
                IDirect3DTexture9* mirrorDepthTexture=nullptr;
                std::uint64_t depthTextureId=0,depthTextureEpoch=0;
                // A legal RT0 may exist solely to support a Z-only pass.
                // Its uninitialized private color is never a scene input.
                bool colorValid=true;
            } sceneCopies[8]{};
            // Bounded per-resource mono receipts. Identity is never dereferenced
            // without a fresh physical surface lease and creation-tag check.
            struct SharedSample {std::uint64_t id=0,epoch=0,boundary=0;
                IDirect3DSurface9* surface=nullptr;std::uint64_t generation=0,revision=0;} sharedSamples[8]{};
            void ClearSharedSamples() noexcept {for(auto& e:sharedSamples)e={};}
            bool sceneTransferInFlight=false,liveProofInFlight=false;
            IDirect3DDevice9* device=nullptr; // non-owning; Reset retires pair
            D3DSURFACE_DESC colorDesc{},depthDesc{};
            UINT simultaneousTargets=0;
            DWORD sceneSamplerMask=0;
            std::uint64_t generation=1;
            R7AtomicCandidatePair()=default;
            R7AtomicCandidatePair(const R7AtomicCandidatePair&)=delete;
            R7AtomicCandidatePair& operator=(const R7AtomicCandidatePair&)=delete;
            ~R7AtomicCandidatePair(){ Reset(); }
            std::uint64_t Reset() noexcept {
                // Detach ownership and invalidate receipts before entering
                // the driver: Release may synchronously reenter retirement.
                Eye retired[2]{eyes[0],eyes[1]};
                Eye retiredProof[2]{provenLiveLeases[0],provenLiveLeases[1]};
                SceneCopy retiredCopies[8]{};
                for(unsigned i=0;i<8;++i){retiredCopies[i]=sceneCopies[i];sceneCopies[i]={};}
                ClearSharedSamples();sceneTransferInFlight=false;liveProofInFlight=false;
                eyes[0]=eyes[1]={};
                provenLiveLeases[0]=provenLiveLeases[1]={};
                device=nullptr;colorDesc={};depthDesc={};simultaneousTargets=0;sceneSamplerMask=0;
                provenLiveColor[0]=provenLiveColor[1]=nullptr;
                provenLiveDepth[0]=provenLiveDepth[1]=nullptr;
                if(++generation==0)++generation;
                const auto retiredGeneration=generation;
                for(auto& eye:retired){ReleaseCom(eye.depth);ReleaseCom(eye.color);}
                for(auto& eye:retiredProof){ReleaseCom(eye.depth);ReleaseCom(eye.color);}
                for(auto& copy:retiredCopies){
                    ReleaseCom(copy.mirror);ReleaseCom(copy.stock);
                    ReleaseCom(copy.mirrorTexture);ReleaseCom(copy.stockTexture);
                    ReleaseCom(copy.mirrorDepth);ReleaseCom(copy.stockDepth);
                    ReleaseCom(copy.mirrorDepthTexture);ReleaseCom(copy.stockDepthTexture);
                }
                return retiredGeneration;
            }
            template<class Current>
            bool CaptureLiveProof(IDirect3DSurface9* lc,IDirect3DSurface9* ld,
                IDirect3DSurface9* rc,IDirect3DSurface9* rd,Current current) noexcept {
                if(liveProofInFlight)return false;
                const auto owner=generation;
                struct Scope{R7AtomicCandidatePair& pair;std::uint64_t owner;
                    ~Scope(){if(pair.generation==owner)pair.liveProofInFlight=false;}} scope{*this,owner};
                liveProofInFlight=true;
                auto valid=[&](){return generation==owner&&liveProofInFlight&&current()&&generation==owner&&liveProofInFlight;};
                Eye acquired[2]{};
                auto acquire=[&](IDirect3DSurface9*& out,IDirect3DSurface9* source){
                    if(!source||!valid())return false;
                    source->AddRef();out=source;return valid();
                };
                auto release=[](Eye (&items)[2]){
                    for(auto& e:items){ReleaseCom(e.depth);ReleaseCom(e.color);}
                };
                if(!acquire(acquired[0].color,lc)||!acquire(acquired[0].depth,ld)||
                    !acquire(acquired[1].color,rc)||!acquire(acquired[1].depth,rd)){
                    release(acquired);return false;
                }
                Eye old[2]{provenLiveLeases[0],provenLiveLeases[1]};
                provenLiveLeases[0]=provenLiveLeases[1]={};
                provenLiveColor[0]=provenLiveColor[1]=nullptr;
                provenLiveDepth[0]=provenLiveDepth[1]=nullptr;
                release(old);
                if(!valid()){release(acquired);return false;}
                for(unsigned n=0;n<2;++n){
                    provenLiveLeases[n]=acquired[n];
                    provenLiveColor[n]=acquired[n].color;
                    provenLiveDepth[n]=acquired[n].depth;
                }
                return true;
            }
            static bool Same(const D3DSURFACE_DESC& a,const D3DSURFACE_DESC& b) noexcept {
                return a.Width==b.Width && a.Height==b.Height && a.Format==b.Format &&
                    a.MultiSampleType==b.MultiSampleType &&
                    a.MultiSampleQuality==b.MultiSampleQuality;
            }
            template<class LiveCurrent>
            bool Ensure(IDirect3DDevice9* d,IDirect3DSurface9* lc,IDirect3DSurface9* ld,
                IDirect3DSurface9* rc,IDirect3DSurface9* rd,const D3DVIEWPORT9& vp,
                LiveCurrent liveCurrent) noexcept {
                if(!liveCurrent())return false;
                if(device && device!=d){
                    const auto retiredGeneration=Reset();
                    if(generation!=retiredGeneration||!liveCurrent())return false;
                }
                // A driver call can synchronously retire this pair (ResetEx).
                // Stop before dereferencing the next borrowed live attachment.
                const auto descriptorGeneration=generation;
                D3DSURFACE_DESC c{},z{},otherC{},otherZ{};
                if(!d||!lc||!ld||!rc||!rd||lc==rc||ld==rd||
                    FAILED(lc->GetDesc(&c))||(generation!=descriptorGeneration||!liveCurrent())||
                    FAILED(ld->GetDesc(&z))||(generation!=descriptorGeneration||!liveCurrent())||
                    FAILED(rc->GetDesc(&otherC))||(generation!=descriptorGeneration||!liveCurrent())||
                    FAILED(rd->GetDesc(&otherZ))||(generation!=descriptorGeneration||!liveCurrent())||
                    !Same(c,otherC)||!Same(z,otherZ)||!c.Width||!c.Height||
                    z.Width<c.Width||z.Height<c.Height||
                    c.MultiSampleType!=z.MultiSampleType||
                    c.MultiSampleQuality!=z.MultiSampleQuality||
                    !vp.Width||!vp.Height||vp.X>=c.Width||vp.Y>=c.Height||
                    vp.Width>c.Width-vp.X||vp.Height>c.Height-vp.Y) {
                    // Do not retire resources owned by a newer transaction.
                    if(generation==descriptorGeneration&&liveCurrent())Reset();
                    return false;
                }
                if(device==d && Same(colorDesc,c)&&Same(depthDesc,z)&&
                    eyes[0].color&&eyes[0].depth&&eyes[1].color&&eyes[1].depth)return true;
                const auto allocationGeneration=Reset();
                if((generation!=allocationGeneration||!liveCurrent()))return false;
                // Cache the immutable device limit with the allocation.
                // Unknown/unsupported caps cannot establish RT isolation.
                D3DCAPS9 caps{};
                if(FAILED(d->GetDeviceCaps(&caps))||(generation!=allocationGeneration||!liveCurrent())||
                    !caps.NumSimultaneousRTs||caps.NumSimultaneousRTs>4)return false;
                R7AtomicCandidatePair pending;
                for(auto& eye:pending.eyes){
                    if(FAILED(d->CreateRenderTarget(c.Width,c.Height,c.Format,
                        c.MultiSampleType,c.MultiSampleQuality,FALSE,&eye.color,nullptr))||
                        !eye.color||(generation!=allocationGeneration||!liveCurrent())||
                        FAILED(d->CreateDepthStencilSurface(z.Width,z.Height,z.Format,
                        z.MultiSampleType,z.MultiSampleQuality,FALSE,&eye.depth,nullptr))||
                        !eye.depth||(generation!=allocationGeneration||!liveCurrent()))return false;
                    D3DSURFACE_DESC actualC{},actualZ{};
                    if(FAILED(eye.color->GetDesc(&actualC))||(generation!=allocationGeneration||!liveCurrent())||
                        FAILED(eye.depth->GetDesc(&actualZ))||(generation!=allocationGeneration||!liveCurrent())||
                        !Same(c,actualC)||!Same(z,actualZ))return false;
                }
                // A reset during a successful allocation must not repopulate
                // the retired cache with pre-reset resources. Pending owns all
                // partial allocations and releases them on every failure.
                if((generation!=allocationGeneration||!liveCurrent()))return false;
                for(unsigned i=0;i<2;++i){
                    eyes[i]=pending.eyes[i];pending.eyes[i]={};
                }
                device=d;colorDesc=c;depthDesc=z;simultaneousTargets=caps.NumSimultaneousRTs;
                // Pixel samplers plus only the hardware-supported special
                // sampler classes. An unsupported DMAP getter is not proof
                // of a missing input on a device that cannot sample DMAP.
                sceneSamplerMask=0xffffu;
                if(caps.DevCaps2&(D3DDEVCAPS2_DMAPNPATCH|D3DDEVCAPS2_PRESAMPLEDDMAPNPATCH))
                    sceneSamplerMask|=1u<<16;
                if(caps.VertexShaderVersion>=D3DVS_VERSION(3,0))sceneSamplerMask|=0x1e0000u;
                return true; // allocated only; never a raster/publication proof
            }
        };
        R7AtomicCandidatePair ExternalAtomicCandidates{};
        IDirect3DSurface9* R7EffectiveRightEyeDepth() noexcept
        {
            return TrackedDepthStencil?RightEyeDepth:nullptr;
        }
        std::uint64_t R7EyeStateGeneration() noexcept {return ExternalAtomicCandidates.generation;}
        std::uint64_t ExternalAtomicAllocationAttemptEpoch=0;
        // Physical presentation may not advance the stock PresentEpoch.
        std::uint64_t R7CandidateBoundarySerial=0;
        std::pair<std::uint64_t,std::uint64_t> R7EyeStateFrame() noexcept
        {return {PresentEpoch,R7CandidateBoundarySerial};}
        thread_local IDirect3DDevice9* R7ExpectedPhysicalPresentDevice=nullptr;
        thread_local IDirect3DSwapChain9* R7ExpectedPhysicalPresentChain=nullptr;
        thread_local bool R7ExpectedPresentExSeen=false,R7ExpectedChainPresentSeen=false;
        OutRunVR::DinoSidecar::IsolatedVehicleKey R7StagedVehicle{};
        // Projection/layout evidence belongs to the staged key, not to the
        // metadata most recently observed by a transport validator.
        OutRunVRRenderer::LatchedStereoFrame R7StagedVehicleStereo{};
        UINT R7StagedVehicleTargets=0;
        OutRunVR::DinoSidecar::IsolatedVehicleKey R7NativeCompletedVehicle{};
        OutRunVR::DinoSidecar::ExternalVehicleStageInput R7NativePublicationInput{};
        OutRunVR::DinoSidecar::NativeVehicleStageRaster R7NativePublicationRaster{};
        bool R7VehicleStageInFlight=false;
        bool R7NativeFinishInFlight=false;
        std::uint64_t R7StagedTransportFaultGeneration=0;

        // Resolve the implicit chain's actual Present entrypoint each seed.
        // Reset can replace the chain. Never assume a cached COM pointer or
        // a different implementation is covered by an existing inline hook.
        void* R7GetImplicitChainPresentTarget(IDirect3DDevice9* device) noexcept
        {
            if(!device||device->GetNumberOfSwapChains()!=1)return nullptr;
            IDirect3DSwapChain9* chain=nullptr;
            void* target=nullptr;
            if(SUCCEEDED(device->GetSwapChain(0,&chain))&&chain){
                void** table=*reinterpret_cast<void***>(chain);
                target=table?table[SwapChainPresentVtableIndex]:nullptr;
                for(unsigned slot=0;target&&slot<10;++slot)
                    if(slot!=SwapChainPresentVtableIndex&&target==table[slot])target=nullptr;
                // Ex exposes the inherited Present on its own interface.
                // A distinct target or ambiguous QI must not escape coverage.
                IDirect3DSwapChain9Ex* ex=nullptr;
                const HRESULT qi=chain->QueryInterface(__uuidof(IDirect3DSwapChain9Ex),
                    reinterpret_cast<void**>(&ex));
                if(SUCCEEDED(qi)&&ex){
                    void** exTable=*reinterpret_cast<void***>(ex);
                    if(!exTable||exTable[SwapChainPresentVtableIndex]!=target)target=nullptr;
                    for(unsigned slot=0;target&&slot<13;++slot)
                        if(slot!=SwapChainPresentVtableIndex&&target==exTable[slot])target=nullptr;
                }else if(qi!=E_NOINTERFACE||ex)target=nullptr;
                ReleaseCom(ex);
            }
            ReleaseCom(chain);
            return target;
        }

        bool R7CandidateSwapChainCovered(IDirect3DDevice9* device) noexcept
        {
            return !R7CandidateAdditionalChainSeen&&R7CandidateSwapChainPresentTarget&&
                R7GetImplicitChainPresentTarget(device)==R7CandidateSwapChainPresentTarget;
        }

        // An additional chain may have an entirely different vtable.
        // Retire the current receipt before the driver can create it; once
        // one has been exposed, keep candidate staging disabled for this
        // device lifetime until a multi-chain owner is implemented.
        HRESULT __stdcall R7CandidateAdditionalSwapChainDest(IDirect3DDevice9* device,
            D3DPRESENT_PARAMETERS* params,IDirect3DSwapChain9** out)
        {
            if(StereoBaseCallbacksArmed.load(std::memory_order_acquire)&&IsGameDevice(device)){
                ++R7CandidateBoundarySerial;
                ExternalAtomicReplayEpoch=0;
                ExternalAtomicAllocationAttemptEpoch=PresentEpoch;
                R7CandidateAdditionalChainSeen=true;
            }
            return CandidateAdditionalSwapChainHook.stdcall<HRESULT>(device,params,out);
        }

        // Device Present may delegate here, or the game may call the chain
        // directly. Do not notify the host or advance the stock epoch twice.
        HRESULT __stdcall R7CandidateSwapChainPresentDest(IDirect3DSwapChain9* chain,
            const RECT* sourceRect,const RECT* destRect,HWND window,
            const RGNDATA* dirty,DWORD flags)
        {
            if(StereoBaseCallbacksArmed.load(std::memory_order_acquire)){
                IDirect3DDevice9* owner=nullptr;
                const bool known=chain&&SUCCEEDED(chain->GetDevice(&owner))&&owner;
                const bool expected=known&&owner==R7ExpectedPhysicalPresentDevice&&
                    chain==R7ExpectedPhysicalPresentChain&&!R7CandidateAdditionalChainSeen&&
                    !R7ExpectedChainPresentSeen;
                if(expected)R7ExpectedChainPresentSeen=true;
                if(!known||(IsGameDevice(owner)&&!expected)){
                    ++R7CandidateBoundarySerial;
                    ExternalAtomicReplayEpoch=0;
                    ExternalAtomicAllocationAttemptEpoch=PresentEpoch;
                }
                ReleaseCom(owner);
            }
            return CandidateSwapChainPresentHook.stdcall<HRESULT>(chain,sourceRect,destRect,
                window,dirty,flags);
        }

        void ReleaseStereoResources();
        void R9RetireDirectResetResources() noexcept;

        // Both classic Reset owners may physically enter ResetEx. Keep the
        // host's reset event single-owner for the entire synchronous call.
        thread_local unsigned R7ResetNotificationDepth=0;
        struct R7ResetNotificationScope
        {
            const bool outermost;
            bool notified=false;
            R7ResetNotificationScope() noexcept
                : outermost(R7ResetNotificationDepth++==0) {}
            ~R7ResetNotificationScope(){--R7ResetNotificationDepth;}
            R7ResetNotificationScope(const R7ResetNotificationScope&)=delete;
            R7ResetNotificationScope& operator=(const R7ResetNotificationScope&)=delete;
            void Notify()
            {
                if(outermost&&!notified){
                    notified=true;
                    OutRunVRRenderer::NotifyGameReset();
                }
            }
        };
        void R7RetireDirectResetFrameIdentity();

        // R13's normal reset path retires core attachments before calling
        // ResetEx. A direct call can still reach the driver with the old
        // backbuffer, right eye and shared transport generation retained.
        // Release these before the physical reset; next verified frame must
        // initialize against the actual post-reset attachments, not the cache.
        bool R7RetireDirectResetCore() noexcept
        {
            const bool hasCore=StereoResourcesReady||BackBuffer||TrackedRenderTarget||
                TrackedDepthStencil||RightEyeSurface||RightEyeDepth||
                LeftResolveSurface||RightResolveSurface||DirectTransportResourcesReady;
            if(!hasCore)return false;
            ReleaseStereoResources();
            InvalidateTrackedRenderStates();
            FrameHadDuplicatedDraw=false;
            FrameHadWorldStereo=false;
            FrameStereoPoseSequence=0;
            FrameStereoMetadata={};
            PoisonFrame(OutRunVR::StereoFailureResourceUnavailable);
            return true;
        }

        // Direct ResetEx bypasses the classic Reset/R13 resource retirement.
        // Retire any still-owned R7 core attachments as well as inactive
        // candidates. The layered classic owners keep their own lifecycle.
        HRESULT __stdcall R7CandidateResetExDest(IDirect3DDevice9Ex* device,
            D3DPRESENT_PARAMETERS* params,D3DDISPLAYMODEEX* fullscreen)
        {
            if(!StereoBaseCallbacksArmed.load(std::memory_order_acquire)||!IsGameDevice(device))
                return CandidateResetExHook.stdcall<HRESULT>(device,params,fullscreen);
            ++R7CandidateResetInFlight;
            R7ResetNotificationScope notification;
            const auto previousDepthGeneration=R7AutomaticDepthGeneration;
            // R33 is a separate translation unit in the normal R84 build.
            // Invalidate its borrowed raster/depth caches on both sides of
            // the physical call; callbacks during ResetEx may refill them.
            const auto retireRaster=R7DirectResetRasterOwner.load(std::memory_order_acquire);
            if(retireRaster)retireRaster();
            const auto lifecycle=R7DirectResetLifecycleOwner.load(std::memory_order_acquire);
            if(lifecycle)lifecycle(true,D3D_OK);
            ExternalAtomicReplayEpoch=0;
            ExternalAtomicAllocationAttemptEpoch=PresentEpoch;
            R7ForgetAutomaticDepthProof();
            // R9 holds independent COM references even if R7 has no core.
            R9RetireDirectResetResources();
            // Close the upper baseline before the driver can replace attachments.
            if(const auto retire=R7DirectResetBaselineOwner.load(std::memory_order_acquire))
                retire();
            // The installed R13 overlay owns its ACK mapping independently.
            if(const auto retire=R7DirectResetTransportOwner.load(std::memory_order_acquire))
                retire();
            if(!R7RetireDirectResetCore())ExternalAtomicCandidates.Reset();
            // The classic owners already retired the host/frame identity.
            // Direct ResetEx must do the same even with no core resources.
            if(notification.outermost){
                notification.Notify();
                R7RetireDirectResetFrameIdentity();
            }
            // ReleaseStereoResources also clears the allocation attempt epoch.
            ExternalAtomicAllocationAttemptEpoch=PresentEpoch;
            const HRESULT hr=CandidateResetExHook.stdcall<HRESULT>(device,params,fullscreen);
            // A nested classic owner can reset the epoch and re-capture an
            // automatic surface. ResetEx does not prove fresh depth identity.
            ExternalAtomicReplayEpoch=0;
            ExternalAtomicAllocationAttemptEpoch=PresentEpoch;
            R7ForgetAutomaticDepthProof();
            if(retireRaster)retireRaster();
            if(lifecycle)lifecycle(false,hr);
            if(notification.outermost&&SUCCEEDED(hr))
                R7RevalidateRetainedAutomaticDepth(device,previousDepthGeneration);
            --R7CandidateResetInFlight;
            return hr;
        }

        // Direct PresentEx can bypass the R7/R9 Present epoch owner.
        // Retire the candidate BEFORE the driver sees the present, even on
        // failure, and do not create another candidate in that same epoch.
        // Do not advance the stock epoch or notify the host a second time:
        // base Present may itself call PresentEx.
        HRESULT __stdcall R7CandidatePresentExDest(IDirect3DDevice9Ex* device,
            const RECT* sourceRect,const RECT* destRect,HWND window,
            const RGNDATA* dirty,DWORD flags)
        {
            if(StereoBaseCallbacksArmed.load(std::memory_order_acquire)&&IsGameDevice(device)){
                if(device==R7ExpectedPhysicalPresentDevice&&!R7ExpectedPresentExSeen)
                    R7ExpectedPresentExSeen=true;
                else{
                    ++R7CandidateBoundarySerial;
                    ExternalAtomicReplayEpoch=0;
                    ExternalAtomicAllocationAttemptEpoch=PresentEpoch;
                }
            }
            return CandidatePresentExHook.stdcall<HRESULT>(device,sourceRect,destRect,
                window,dirty,flags);
        }


        enum class R7CandidateSeedResult { Unavailable, Seeded, DirtyRestore };

        // Capture actual attachments, not just the hook's shadow. No clear
        // until all candidate attachment setters succeed.
        template<class BindColor,class BindDepth,class ClearEye>
        R7CandidateSeedResult R7SeedInactivePair(R7AtomicCandidatePair& pair,
            IDirect3DDevice9* d,IDirect3DSurface9* expectedRt,
            IDirect3DSurface9* expectedDepth,BindColor bindColor,
            BindDepth bindDepth,ClearEye clearEye,unsigned firstEye=0,unsigned eyeCount=2,
            bool requireFullViewport=true,bool omitRaster=false,bool verifyPhysical=false,
            HRESULT(*clearAux)(IDirect3DDevice9*,UINT) noexcept=nullptr,
            const D3DVIEWPORT9* privateViewport=nullptr,const RECT* privateScissor=nullptr,
            bool depthlessColorOnly=false) noexcept
        {
            if(firstEye>=2||!eyeCount||eyeCount>2-firstEye||
                !d||pair.device!=d||!expectedRt||
                (!expectedDepth&&(!depthlessColorOnly||!verifyPhysical||requireFullViewport||omitRaster||eyeCount!=1))||
                (expectedDepth&&depthlessColorOnly)||
                !pair.eyes[0].color||!pair.eyes[0].depth||
                !pair.eyes[1].color||!pair.eyes[1].depth)
                return R7CandidateSeedResult::Unavailable;
            // The physical MRT capacity is part of the captured graph, not
            // a fresh capability snapshot after a reentrant driver getter.
            const UINT slots=pair.simultaneousTargets;
            if(!slots||slots>4)return R7CandidateSeedResult::Unavailable;
            // Once a conflicting layout has been observed, a cleanup
            // callback restoring the old count cannot re-certify this graph.
            bool layoutIntact=true;
            auto layoutCurrent=[&](){return layoutIntact=layoutIntact&&slots==pair.simultaneousTargets;};
            const auto generation=pair.generation;
            const auto boundary=R7CandidateBoundarySerial,epoch=PresentEpoch;
            const auto serial=R7AuxiliaryContentSerial;
            auto current=[&](){return pair.generation==generation&&pair.device==d;};
            auto frameCurrent=[&](){return current()&&R7CandidateBoundarySerial==boundary&&PresentEpoch==epoch;};
            // A depthless color-only receipt has no Z attachment to identify
            // a reentrant scene transition. Keep its content boundary exact
            // through capture, private raster and final restore.
            auto rasterCurrent=[&](){return frameCurrent()&&layoutCurrent()&&
                (!depthlessColorOnly||R7AuxiliaryContentSerial==serial);};
            IDirect3DSurface9* rt=nullptr;
            IDirect3DSurface9* depth=nullptr;
            D3DVIEWPORT9 viewport{};
            RECT scissor{};
            auto readDepth=[&](IDirect3DSurface9** out,IDirect3DSurface9* expected){
                const auto hr=d->GetDepthStencilSurface(out);
                return *out==expected&&(expected?SUCCEEDED(hr):hr==D3DERR_NOTFOUND);
            };
            const bool captured=SUCCEEDED(d->GetRenderTarget(0,&rt))&&rasterCurrent()&&rt==expectedRt&&
                readDepth(&depth,expectedDepth)&&rasterCurrent()&&
                SUCCEEDED(d->GetViewport(&viewport))&&rasterCurrent()&&
                SUCCEEDED(d->GetScissorRect(&scissor))&&rasterCurrent()&&
                viewport.Width&&viewport.Height&&viewport.X<pair.colorDesc.Width&&
                viewport.Y<pair.colorDesc.Height&&
                viewport.Width<=pair.colorDesc.Width-viewport.X&&
                viewport.Height<=pair.colorDesc.Height-viewport.Y&&
                (!requireFullViewport||(viewport.X==0&&viewport.Y==0&&
                 viewport.Width==pair.colorDesc.Width&&viewport.Height==pair.colorDesc.Height));
            // A failed read is a clean decline only while the saved live
            // generation survives, including COM cleanup. A synchronous
            // reset must veto the caller's subsequent physical draw.
            auto declineCapture=[&](){
                ReleaseCom(depth);ReleaseCom(rt);
                return current()&&(!frameCurrent()||layoutCurrent())?
                    R7CandidateSeedResult::Unavailable:R7CandidateSeedResult::DirtyRestore;
            };
            if(!captured)return declineCapture();
            // A split vehicle pass may rasterize with its earlier geometry,
            // but must restore the actual live geometry captured NOW.
            if(bool(privateViewport)!=bool(privateScissor))return declineCapture();
            const D3DVIEWPORT9 rasterViewport=privateViewport?*privateViewport:viewport;
            const RECT rasterScissor=privateScissor?*privateScissor:scissor;
            if(!rasterViewport.Width||!rasterViewport.Height||
                rasterViewport.X>=pair.colorDesc.Width||rasterViewport.Y>=pair.colorDesc.Height||
                rasterViewport.Width>pair.colorDesc.Width-rasterViewport.X||
                rasterViewport.Height>pair.colorDesc.Height-rasterViewport.Y||
                (privateViewport&&(omitRaster||requireFullViewport)))return declineCapture();
            // The shadow MRT flags are not a physical binding proof. Leaving
            // any auxiliary target attached would let the replay write into
            // the live scene, even though RT0 and depth are private.
            bool isolated=layoutCurrent();
            for(UINT slot=1;isolated&&slot<slots;++slot){
                IDirect3DSurface9* aux=nullptr;
                const HRESULT hr=d->GetRenderTarget(slot,&aux);
                isolated=!aux&&(SUCCEEDED(hr)||hr==D3DERR_NOTFOUND);
                ReleaseCom(aux);
                isolated=isolated&&rasterCurrent();
            }
            if(!isolated||!rasterCurrent())return declineCapture();
            // The initial geometry/MRT getters may have changed the
            // captured live RT/Z. Verify geometry first and the complete
            // attachment graph last, so no geometry getter follows the
            // final physical destination proof.
            const D3DVIEWPORT9 fullViewport{0,0,pair.colorDesc.Width,pair.colorDesc.Height,0.0f,1.0f};
            const RECT fullScissor{0,0,static_cast<decltype(scissor.right)>(pair.colorDesc.Width),
                static_cast<decltype(scissor.bottom)>(pair.colorDesc.Height)};
            auto verify=[&](IDirect3DSurface9* expectedColor,IDirect3DSurface9* expectedZ,auto check,
                bool live=false,bool resetViewport=false,bool resetScissor=false){
                auto graphCurrent=[&](){return check()&&layoutCurrent();};
                if(!verifyPhysical)return graphCurrent();
                D3DVIEWPORT9 vp{};RECT clip{};
                if(!graphCurrent()||!slots||slots>4||slots!=pair.simultaneousTargets||
                    FAILED(d->GetViewport(&vp))||!graphCurrent()||
                    FAILED(d->GetScissorRect(&clip))||!graphCurrent()||
                    (std::memcmp(&vp,live?&viewport:&rasterViewport,sizeof(vp))&&
                        (!resetViewport||(std::memcmp(&vp,&fullViewport,sizeof(vp))&&
                            std::memcmp(&vp,&viewport,sizeof(vp)))))||
                    (std::memcmp(&clip,live?&scissor:&rasterScissor,sizeof(clip))&&
                        (!resetScissor||(std::memcmp(&clip,&fullScissor,sizeof(clip))&&
                            std::memcmp(&clip,&scissor,sizeof(clip))))))return false;
                IDirect3DSurface9* color=nullptr;IDirect3DSurface9* z=nullptr;
                bool ok=SUCCEEDED(d->GetRenderTarget(0,&color))&&graphCurrent()&&color==expectedColor;
                ReleaseCom(color);
                if(!ok||!graphCurrent())return false;
                for(UINT slot=1;slot<slots;++slot){
                    const HRESULT hr=d->GetRenderTarget(slot,&color);
                    ok=!color&&(SUCCEEDED(hr)||hr==D3DERR_NOTFOUND);
                    ReleaseCom(color);
                    if(!ok||!graphCurrent())return false;
                }
                // A secondary RT getter/Release can alter Z. Finish the
                // physical proof with the expected depth, including null Z.
                ok=readDepth(&z,expectedZ)&&graphCurrent();
                ReleaseCom(z);
                return ok&&slots==pair.simultaneousTargets&&graphCurrent();
            };
            // Stock-only PMT omission is read-only. Release the capture
            // references before the final live verification; their Release
            // callbacks can also change bindings.
            if(omitRaster){
                if(requireFullViewport||eyeCount!=1)return declineCapture();
                ReleaseCom(depth);ReleaseCom(rt);
                if(!current())return R7CandidateSeedResult::DirtyRestore;
                if(frameCurrent()&&!layoutCurrent())return R7CandidateSeedResult::DirtyRestore;
                if(!rasterCurrent())return R7CandidateSeedResult::Unavailable;
                if(!verify(expectedRt,expectedDepth,frameCurrent,true))
                    return current()&&!frameCurrent()?R7CandidateSeedResult::Unavailable:
                        R7CandidateSeedResult::DirtyRestore;
                return rasterCurrent()?R7CandidateSeedResult::Seeded:R7CandidateSeedResult::Unavailable;
            }
            // No private write has happened yet. An originally valid live
            // capture that changed during subsequent readback is not a clean
            // fallback: the caller must not issue its stock draw blindly.
            if(!verify(rt,depth,frameCurrent,true)){
                ReleaseCom(depth);ReleaseCom(rt);
                return current()&&!frameCurrent()?R7CandidateSeedResult::Unavailable:
                    R7CandidateSeedResult::DirtyRestore;
            }
            if(!rasterCurrent())return declineCapture();
            bool seeded=true;
            IDirect3DSurface9* completedPrivateColor=nullptr,*completedPrivateDepth=nullptr;
            IDirect3DSurface9* attemptedPrivateColor=nullptr,*attemptedPrivateDepth=nullptr;
            bool privateDepthAttempted=false,viewportInstalled=false,scissorInstalled=false;
            for(unsigned i=firstEye;i<firstEye+eyeCount;++i){
                // The first private eye is still physically bound while
                // detaching Z for the second eye. Preserve that RT0 witness
                // until the next RT0 setter actually begins.
                attemptedPrivateColor=completedPrivateColor;
                attemptedPrivateDepth=nullptr;privateDepthAttempted=false;
                completedPrivateColor=nullptr;completedPrivateDepth=nullptr;
                viewportInstalled=scissorInstalled=attemptedPrivateColor!=nullptr;
                const auto& eye=pair.eyes[i];
                // Snapshot identities before the driver can retire the frame.
                auto* const privateColor=eye.color;
                // A physically depthless stock pass must never attach or
                // write the retained private scene Z/stencil.
                auto* const privateDepth=depthlessColorOnly?nullptr:eye.depth;
                if(!rasterCurrent()||FAILED(bindDepth(nullptr))||!rasterCurrent()){
                    seeded=false;break;
                }
                // A setter may install the private RT and retire the frame
                // before its HRESULT returns. Remember the attempted graph
                // even though no depth/geometry/raster has completed yet.
                attemptedPrivateColor=privateColor;
                viewportInstalled=scissorInstalled=false;
                if(FAILED(bindColor(privateColor))||!rasterCurrent()){
                    seeded=false;break;
                }
                attemptedPrivateDepth=privateDepth;privateDepthAttempted=true;
                if(FAILED(bindDepth(privateDepth))||!rasterCurrent()){
                    seeded=false;break;
                }
                viewportInstalled=SUCCEEDED(d->SetViewport(&rasterViewport));
                if(!viewportInstalled||!rasterCurrent()){
                    seeded=false;break;
                }
                scissorInstalled=SUCCEEDED(d->SetScissorRect(&rasterScissor));
                if(!scissorInstalled||!rasterCurrent()||
                    !verify(privateColor,privateDepth,rasterCurrent)){
                    seeded=false;break;
                }
                completedPrivateColor=privateColor;completedPrivateDepth=privateDepth;
                if(FAILED(clearEye())||!rasterCurrent()||!verify(privateColor,privateDepth,rasterCurrent)){
                    seeded=false;break;
                }
            }
            // A physical Present can retire the raster while the generation
            // stays alive. Recover a fully proved old private graph only if
            // it is STILL the actual graph. Replacement RT/Z/MRT or geometry
            // belongs to the successor, not to this saved state.
            const auto recoveryEpoch=PresentEpoch,recoveryBoundary=R7CandidateBoundarySerial;
            const bool retired=verifyPhysical&&!frameCurrent();
            auto recoveryCurrent=[&](){return current()&&layoutCurrent()&&(!verifyPhysical||
                (PresentEpoch==recoveryEpoch&&R7CandidateBoundarySerial==recoveryBoundary))&&
                (!retired||ExternalAtomicReplayEpoch!=PresentEpoch);};
            if(retired&&current()){
                bool ownsOldGraph=completedPrivateColor&&
                    verify(completedPrivateColor,completedPrivateDepth,recoveryCurrent);
                if(!completedPrivateColor&&attemptedPrivateColor){
                    // Partial install: a private RT0 is the ownership
                    // witness, not a null Z on an otherwise live graph.
                    // Never touch a successor's admitted replay, unknown
                    // MRTs, or independently changed geometry. Only accept
                    // the captured live or requested private rectangle,
                    // or exact driver-reset full geometry before its setter.
                    auto partialMatches=[&](IDirect3DSurface9* z){
                        return verify(attemptedPrivateColor,z,recoveryCurrent,false,
                            !viewportInstalled,!scissorInstalled);
                    };
                    ownsOldGraph=recoveryCurrent()&&
                        (partialMatches(nullptr)||(privateDepthAttempted&&attemptedPrivateDepth&&
                            partialMatches(attemptedPrivateDepth)))&&recoveryCurrent();
                }
                if(!ownsOldGraph){
                    ReleaseCom(depth);ReleaseCom(rt);
                    return current()?R7CandidateSeedResult::Unavailable:R7CandidateSeedResult::DirtyRestore;
                }
            }
            // The captured live MRT graph contained only RT0. A failed
            // private raster may have installed an unexpected auxiliary slot.
            // Detach it before restoring the stock RT0/depth, not after a
            // stock draw has already escaped to that surface.
            auto restore=[&](bool recoverAux){
                bool ok=true;
                if(!recoveryCurrent()||FAILED(bindDepth(nullptr)))ok=false;
                if(recoverAux&&clearAux&&verifyPhysical&&frameCurrent()){
                    for(UINT slot=1;slot<slots;++slot){
                        if(!recoveryCurrent()||slots!=pair.simultaneousTargets){ok=false;break;}
                        IDirect3DSurface9* bound=nullptr;
                        const HRESULT hr=d->GetRenderTarget(slot,&bound);
                        const bool needsDetach=bound||!(SUCCEEDED(hr)||hr==D3DERR_NOTFOUND);
                        ReleaseCom(bound);
                        if(!recoveryCurrent()||slots!=pair.simultaneousTargets){ok=false;break;}
                        if(needsDetach&&FAILED(clearAux(d,slot)))ok=false;
                    }
                }
                // Never short-circuit recovery, but never install saved
                // attachments into a replacement device generation.
                if(!recoveryCurrent()||FAILED(bindColor(rt)))ok=false;
                if(!recoveryCurrent()||FAILED(bindDepth(depth)))ok=false;
                if(!recoveryCurrent()||FAILED(d->SetViewport(&viewport)))ok=false;
                if(!recoveryCurrent()||FAILED(d->SetScissorRect(&scissor)))ok=false;
                return ok&&recoveryCurrent();
            };
            bool restored=restore(!seeded);
            if(restored&&!verify(rt,depth,recoveryCurrent,true)){
                // A driver callback during the first restore may attach an
                // MRT after the failed-raster cleanup. Retry once, only
                // within the same raster boundary. A recovered candidate
                // is still unavailable; never publish its partial pixels.
                seeded=false;
                restored=clearAux&&frameCurrent()&&restore(true)&&verify(rt,depth,recoveryCurrent,true);
            }
            ReleaseCom(depth);ReleaseCom(rt);
            // Even the final restore setter or Release can retire ownership.
            // Present alone keeps saved attachments valid but ends the raster
            // receipt; a generation change cannot prove a usable live target.
            if(!current())return R7CandidateSeedResult::DirtyRestore;
            if(verifyPhysical&&!frameCurrent())return R7CandidateSeedResult::Unavailable;
            if(!layoutCurrent())return R7CandidateSeedResult::DirtyRestore;
            if(!restored)return R7CandidateSeedResult::DirtyRestore;
            // Releasing the saved live references occurs AFTER restoration.
            // Re-prove the same live graph before allowing the caller's
            // physical stock draw, even when the private raster failed.
            if(frameCurrent()&&!verify(expectedRt,expectedDepth,frameCurrent,true))
                return frameCurrent()?R7CandidateSeedResult::DirtyRestore:
                    (current()?R7CandidateSeedResult::Unavailable:R7CandidateSeedResult::DirtyRestore);
            return seeded&&rasterCurrent()?R7CandidateSeedResult::Seeded:R7CandidateSeedResult::Unavailable;
        }

        // A successful seed is ONLY the initial clear, not the current scene
        // depth or a publication receipt. Later world draws must be replayed.
        bool R7NativeAssetsSeedReady(IDirect3DDevice9* device) noexcept
        {
            using namespace OutRunVR::DinoSidecar;
            if(!IsGameDevice(device)||!Game::current_mode||
                *Game::current_mode!=GameState::STATE_GAME||
                !Settings::VREnabled||!Settings::VRStereo||!Settings::VRQuestCockpitV2Enabled||
                !HostDirectTransportReady()||
                !NativeVehicleModelEdgesReady.load(std::memory_order_acquire)||
                !NativeVehiclePmtConsumerReady.load(std::memory_order_acquire))return false;
            const auto* player=Game::pl_car();
            const auto* camera=Game::camera();
            if(!player||!camera||camera->cam_mode_34A!=1||player->car_id_10>=30u)return false;
            const auto id=player->car_id_10;
            const bool legacy=Settings::VRF50ExternalModel&&IsF50RetailCarId(id);
            if(!legacy&&(!Settings::VRExternalFerrariTest||
                !MatchesFerrariSelection(id,Settings::VRExternalFerrariTestCarId.get())))return false;
            const auto slot=legacy?FerrariModelSlot::F50:FerrariModelSlot::GenericId;
            auto& body=GlobalGpu();auto& dash=GlobalDashboardGpu();
            if(!body.ReadyForCandidateSeed(device,slot,id)||!body.HasGlassMeshes())return false;
            const bool dashboardReady=dash.ReadyForCandidateSeed(device,FerrariModelSlot::GenericId,id);
            const unsigned needles=body.DashboardNeedleCoverage()|
                (dashboardReady?dash.DashboardNeedleCoverage():0u);
            const unsigned gears=body.DashboardGearCoverage()|
                (dashboardReady?dash.DashboardGearCoverage():0u);
            // Avoid duplicating an entire scene for a known missing gear.
            // Native callback rechecks its independently latched sample.
            const auto telemetry=SanitizeDashboardTelemetry(player->field_1F8,player->dword20C,player->cur_gear_208);
            if(!DashboardCoverageComplete(needles,gears,telemetry))return false;
            // No private replay allocation during a clean stage cooldown.
            // Advance both ready owners once per Present, even when one
            // blocks the pair, so their cooldowns do not add sequentially.
            const bool bodyAllowed=body.AllowIsolatedCandidateSeed(PresentEpoch);
            const bool dashAllowed=!dashboardReady||dash.AllowIsolatedCandidateSeed(PresentEpoch);
            const bool bodyComplete=DashboardCoverageComplete(body.DashboardNeedleCoverage(),
                body.DashboardGearCoverage(),telemetry);
            return bodyAllowed&&(bodyComplete||dashAllowed);
        }
        R7CandidateSeedResult R7BeginExternalAtomicResourceTransaction(IDirect3DDevice9* device,
            const D3DVIEWPORT9& viewport,DWORD flags,D3DCOLOR color,float z,DWORD stencil) noexcept
        {
            if(!R7CandidatePresentBoundaryCovered||!R7CandidateResetBoundaryCovered||
                R7CandidateResetInFlight||ExternalAtomicCandidates.sceneTransferInFlight||ExternalAtomicAllocationAttemptEpoch==PresentEpoch)return R7CandidateSeedResult::Unavailable;
            const auto epoch=PresentEpoch;
            const auto boundary=R7CandidateBoundarySerial;
            auto sameFrame=[&](){return PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary;};
            // Native readiness can query GPU resources. A callback may
            // already have seeded a successor before this attempt starts.
            if(!Settings::VRExternalFerrariNativeCallbackReplacement||
                !Settings::VRDirectGpuOnly||!GameplayActive()||!R7NativeAssetsSeedReady(device)||
                !sameFrame()||R7CandidateResetInFlight||ExternalAtomicCandidates.sceneTransferInFlight||
                ExternalAtomicAllocationAttemptEpoch==epoch)
                return R7CandidateSeedResult::Unavailable;
            ExternalAtomicAllocationAttemptEpoch=epoch;
            const auto depthGeneration=R7AutomaticDepthGeneration;
            // Clean failures may retry on a later full Clear. A physical
            // Present/Reset seal and dirty restore must never be reopened.
            auto cleanDecline=[&](){
                // Reset may finish synchronously inside a descriptor/proof
                // getter. Its automatic-depth generation is independent of
                // intentional candidate-pair reallocation.
                if(R7CandidateResetInFlight||R7AutomaticDepthGeneration!=depthGeneration){
                    if(sameFrame())ExternalAtomicReplayEpoch=0;
                    return R7CandidateSeedResult::DirtyRestore;
                }
                if(PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary&&
                    !R7CandidateResetInFlight&&ExternalAtomicAllocationAttemptEpoch==epoch)
                    ExternalAtomicAllocationAttemptEpoch=0;
                return R7CandidateSeedResult::Unavailable;
            };
            // RightEyeDepth is exclusively created by R7 with Discard=FALSE.
            // For game-owned LEFT depth, no unbind without creation proof.
            auto* const lc=TrackedRenderTarget;
            auto* const ld=TrackedDepthStencil;
            auto* const rc=RightEyeSurface;
            auto* const rd=RightEyeDepth;
            // GetPrivateData is a driver call too. Never use the borrowed
            // attachments or certify a receipt after it changes ownership.
            auto ownershipCurrent=[&](){return PresentEpoch==epoch&&
                R7CandidateBoundarySerial==boundary&&!R7CandidateResetInFlight&&
                R7AutomaticDepthGeneration==depthGeneration&&TrackedRenderTarget==lc&&TrackedDepthStencil==ld&&
                RightEyeSurface==rc&&RightEyeDepth==rd;};
            const auto chainGeneration=ExternalAtomicCandidates.generation;
            if(!ownershipCurrent()||!R7CandidateSwapChainCovered(device)||
                !ownershipCurrent()||ExternalAtomicCandidates.generation!=chainGeneration)
                return cleanDecline();
            auto current=[&](){
                const auto proofGeneration=ExternalAtomicCandidates.generation;
                return ownershipCurrent()&&R7DepthRetentionProven(ld)&&
                    ownershipCurrent()&&ExternalAtomicCandidates.generation==proofGeneration;
            };
            if(!current())return cleanDecline();
            if(!ExternalAtomicCandidates.Ensure(device,lc,ld,rc,rd,viewport,ownershipCurrent))
                return cleanDecline();
            if(FormatHasStencil(ExternalAtomicCandidates.depthDesc.Format)&&
                !(flags&D3DCLEAR_STENCIL))return cleanDecline();
            // Recheck ownership after allocation: it can call into the driver.
            const auto generation=ExternalAtomicCandidates.generation;
            if(!current()||ExternalAtomicCandidates.generation!=generation)
                return cleanDecline();
            InternalPassScope guard;
            const auto result=R7SeedInactivePair(ExternalAtomicCandidates,device,
                lc,ld,
                [&](IDirect3DSurface9* s){return SetRenderTargetHook.stdcall<HRESULT>(device,0u,s);},
                [&](IDirect3DSurface9* s){return SetDepthStencilSurfaceHook.stdcall<HRESULT>(device,s);},
                [&](){return ClearHook.stdcall<HRESULT>(device,0u,static_cast<const D3DRECT*>(nullptr),flags,color,z,stencil);},
                0,2,true,false,true,[](IDirect3DDevice9* d,UINT slot) noexcept {
                    return SetRenderTargetHook.stdcall<HRESULT>(d,slot,static_cast<IDirect3DSurface9*>(nullptr));
                });
            // Cleanup and CaptureLiveProof may dispatch a replacement
            // boundary. The retired allocation attempt may not publish or
            // reset that newer pair.
            if(!sameFrame())return result==R7CandidateSeedResult::DirtyRestore&&
                ExternalAtomicCandidates.generation!=generation?result:R7CandidateSeedResult::Unavailable;
            if(result==R7CandidateSeedResult::Seeded){
                if(ExternalAtomicCandidates.generation!=generation||!current()||
                    ExternalAtomicCandidates.generation!=generation){
                    if(sameFrame())ExternalAtomicReplayEpoch=0;
                    return cleanDecline();
                }
                if(!ExternalAtomicCandidates.CaptureLiveProof(lc,ld,rc,rd,ownershipCurrent)||
                    ExternalAtomicCandidates.generation!=generation)
                    return cleanDecline();
                ExternalAtomicCandidates.ClearSharedSamples();
                if(!sameFrame()||ExternalAtomicCandidates.generation!=generation||
                    !ownershipCurrent())return cleanDecline();
                ++R7AuxiliaryContentSerial;
                ExternalAtomicReplayEpoch=epoch;
            }
            if(result==R7CandidateSeedResult::DirtyRestore){
                ExternalAtomicReplayEpoch=0;
                // ResetEx may already have retired the old owner. Do not
                // destroy a newer pair from an unwinding old transaction.
                if(ExternalAtomicCandidates.generation==generation)
                    ExternalAtomicCandidates.Reset();
            }
            return result==R7CandidateSeedResult::Unavailable?cleanDecline():result;
        }

        // A verified auxiliary pass may preserve a still-identical scene pair.
        // Live color targets are standalone render targets/backbuffer; the seed
        // requires creation-proven standalone depth. After vehicle omission,
        // retain only if explicit stock-surface copy/readback owners are armed.
        void R7ForgetSharedSurface(IDirect3DDevice9* device,IDirect3DSurface9* surface) noexcept;
        // These are existing exact native producer contracts, not a
        // heuristic based on texture/alpha/depth or an arbitrary scope.
        bool R7NativeNonBodyCommand(const OutRunVR::GameSemantic::PhysicalDrawCommand& command,
            bool passenger) noexcept
        {
            return passenger||command.IsDirectCarBaseShadow()||command.NeedsScreenStereoOrOriginal();
        }
        bool R7NativeFrameMatches(const OutRunVR::DinoSidecar::IsolatedVehicleKey& key) noexcept {
            return key.resource==ExternalAtomicCandidates.generation&&
                key.boundary==R7CandidateBoundarySerial&&key.present==PresentEpoch;
        }
        bool R7NativeReceiptCurrent(const OutRunVR::DinoSidecar::NativeVehicleStockReplay* owner,
            const OutRunVR::DinoSidecar::IsolatedVehicleKey& key) noexcept {
            return owner&&owner==OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay&&
                !owner->failed&&owner->key.Same(key)&&R7NativeFrameMatches(key)&&
                PresentEpoch&&ExternalAtomicReplayEpoch==PresentEpoch&&key.pose==FrameStereoPoseSequence;
        }
        // While the replacement has opaque depth but not its glass, a
        // screen composite cannot be reordered behind the pending glass.
        // Native 3D passenger/shadow and independent offscreen producers
        // retain their physical order. Unproven main screen ordering retires
        // only the optional private pair, never the original submission.
        bool R7NativeOrderedMainScreenAllowed(bool clearing=false,bool explicitWrite=false) noexcept
        {
            const auto* replay=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
            if(!replay)return true;
            const auto key=replay->key;
            if(!R7NativeReceiptCurrent(replay,key)||!replay->StereoCurrent()||
                !R7NativeReceiptCurrent(replay,key))return false;
            if(!replay->orderedStage||replay->glassStaged)return true;
            // A main color/depth Clear between phases would remove the
            // opaque body before the glass pass. Offscreen Clear is handled
            // by its existing separate physical owner.
            // StretchRect/ColorFill/explicit writes may lack a native draw
            // semantic entirely. A write into a live eye between the two
            // stages can overwrite opaque pixels; it is not a verified 3D
            // passenger/shadow raster. Before opaque or after glass the
            // existing physical copy owners may prove the operation normally.
            if(clearing||explicitWrite)return !replay->opaqueStaged;
            const auto command=OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
            return !command.DeniesGenericWorldFallback()&&!command.IsDirectWorldLensCentre();
        }
        bool R7SameNativeAuxCommand(const OutRunVR::GameSemantic::PhysicalDrawCommand& a,
            const OutRunVR::GameSemantic::PhysicalDrawCommand& b) noexcept
        {
            return a.scope==b.scope&&a.producer==b.producer&&a.queued==b.queued&&
                a.queueNode==b.queueNode&&a.queueEpoch==b.queueEpoch&&
                a.lensCentreCallEpoch==b.lensCentreCallEpoch;
        }
        // Hold one native owner through the entire producer/consumer
        // transaction, not merely through each individual COM check.
        struct R7NativeAuxiliaryStamp {
            const OutRunVR::DinoSidecar::NativeVehicleStockReplay* replay=
                OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
            bool nested=replay&&replay->group;
            bool gap=replay&&replay->AuxiliaryGap();
            bool tail=replay&&replay->AuxiliaryTail();
            OutRunVR::GameSemantic::PhysicalDrawCommand command=(nested||gap||tail)?
                OutRunVR::GameSemantic::CapturePhysicalDrawCommand():OutRunVR::GameSemantic::PhysicalDrawCommand{};
            bool passenger=(nested||gap||tail)&&OutRunVR::QuestCockpitV2::ExactPassengerRenderActive();
            OutRunVR::DinoSidecar::NativeAuxiliaryRasterShape shape=OutRunVR::DinoSidecar::ActiveNativeAuxiliaryRasterShape;
            OutRunVR::DinoSidecar::IsolatedVehicleKey key=replay?replay->key:OutRunVR::DinoSidecar::IsolatedVehicleKey{};
            unsigned group=replay?replay->opened:0,entry=replay?replay->physicalEntries:0,
                depth=replay?replay->physicalDepth:0;
            bool Current() const noexcept {
                if(replay!=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay)return false;
                if(!replay)return true;
                if(!R7NativeReceiptCurrent(replay,key)||!replay->StereoCurrent()||
                    !R7NativeReceiptCurrent(replay,key)||replay->group!=nested||replay->AuxiliaryGap()!=gap||
                    replay->AuxiliaryTail()!=tail||replay->opened!=group||
                    replay->physicalEntries!=entry||replay->physicalDepth!=depth)return false;
                if(!nested&&!gap&&!tail)return !depth;
                return passenger==OutRunVR::QuestCockpitV2::ExactPassengerRenderActive()&&
                    shape.Same(OutRunVR::DinoSidecar::ActiveNativeAuxiliaryRasterShape)&&
                    R7SameNativeAuxCommand(command,OutRunVR::GameSemantic::CapturePhysicalDrawCommand())&&
                    R7NativeReceiptCurrent(replay,key);
            }
            // Commit only after the physical AND isolated raster succeeded
            // and the original attachments/input state were restored.
            bool RecordEye(unsigned eye,OutRunVR::DinoSidecar::NativeAuxiliaryRasterDomain domain=
                OutRunVR::DinoSidecar::NativeAuxiliaryRasterDomain::Main,unsigned attachmentRole=0,
                const OutRunVR::DinoSidecar::NativeAuxiliaryInputGraph& inputs={}) const noexcept {
                if(!Current())return false;
                if(!gap&&!tail&&(!nested||!depth))return true;
                auto* active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
                if(active!=replay||!active||!active->AuxiliaryOwner()||!Current())return false;
                // A gap is not a PMT body owner. Real offscreen/copy
                // transactions already prove the actual attachment graph;
                // require their physical API shape, even without a HUD token.
                // Main draws must still have an exact native non-body owner.
                if(gap||tail){
                    // An exact post-glass full-viewport Clear is explicit raster.
                    // Depth/stencil writes require retained eye Z. The FIFO
                    // compares participating values, depth presence and geometry.
                    const bool explicitTailClear=tail&&shape.kind==
                        OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::Clear&&
                        shape.args[0]&&!(shape.args[0]&~(D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL))&&
                        inputs.captured&&inputs.rasterCaptured&&
                        (!inputs.mainDepthAbsent||shape.args[0]==D3DCLEAR_TARGET);
                    if(!shape.Known()||(domain==OutRunVR::DinoSidecar::NativeAuxiliaryRasterDomain::Main&&
                        !explicitTailClear&&!R7NativeNonBodyCommand(command,passenger)))return false;
                }else if(depth!=1||!R7NativeNonBodyCommand(command,passenger))return false;
                active->RecordAuxiliary(eye,{static_cast<unsigned>(command.scope),
                    static_cast<unsigned>(command.producer),command.queueNode,command.queueEpoch,
                    command.lensCentreCallEpoch,command.queued,passenger,shape,domain,attachmentRole,inputs});
                return Current()&&!active->failed;
            }
            // Offscreen operations do not use the main-eye omission ticket.
            // Reserve the same single-use physical owner before either draw.
            bool NeedsPhysicalTicket() const noexcept {return gap||tail||(nested&&depth!=0);}
            std::uint64_t ReservePhysical() const noexcept {
                if(!NeedsPhysicalTicket()||!Allowed())return 0;
                auto* const active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
                if(active!=replay||!active)return 0;
                const auto token=active->ReserveRasterTicket();
                if(token&&Current())return token;
                // A driver-backed Current check can invalidate the owner
                // after the reservation. Never leave our own token open.
                if(token&&OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay==active&&
                    active->key.Same(key)&&active->opened==group&&active->physicalEntries==entry&&
                    active->physicalDepth==depth&&active->openRasterTicket==token){
                    active->openRasterTicket=0;active->failed=true;
                }
                return 0;
            }
            bool CompletePhysical(std::uint64_t token) const noexcept {
                if(!Current())return false;
                if(!NeedsPhysicalTicket())return token==0;
                auto* const active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
                return active&&active==replay&&active->ConsumeRasterTicket(token)&&Current();
            }
            bool RecordShared(std::uint64_t token) const noexcept {
                if(!NeedsPhysicalTicket()||!shape.Known()||!Allowed()||!CompletePhysical(token))return false;
                auto* active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
                if(!active||active!=replay)return false;
                active->RecordSharedAuxiliary();
                return Current()&&!active->failed;
            }
            bool Allowed() const noexcept {
                return Current()&&(!replay||
                    (((!replay->omitted[0]&&!replay->omitted[1])||R7CandidateReadbackCovered)&&
                    ((!gap&&!tail)||R7CandidateReadbackCovered)&&
                    (!nested||(depth<=1&&group>=1&&group<=3&&R7CandidateReadbackCovered&&
                    R7NativeNonBodyCommand(command,passenger)))));
            }
        };
        template<class Current>
        bool R7VerifyAuxiliaryOutputGraph(IDirect3DDevice9* device,UINT slots,
            IDirect3DSurface9* const* colors,IDirect3DSurface9* depth,Current&& current) noexcept;
        bool R7CandidateOffscreenRasterAdmission(IDirect3DDevice9* device,IDirect3DSurface9* allowedSceneTarget,
            bool sceneMrt=false,bool ownedTransfer=false,bool rawStock=false) noexcept
        {
            auto& pair=ExternalAtomicCandidates;
            const R7NativeAuxiliaryStamp nativeStamp{};
            auto nativeAuxAllowed=[&](){return nativeStamp.Allowed();};
            if(!device||InternalStereoPass!=rawStock||TargetIsBackBuffer()||
                (rawStock&&(!ownedTransfer||!nativeStamp.NeedsPhysicalTicket()||
                    OutRunVR::DinoSidecar::ActiveExternalStereoMesh))||
                ExternalAtomicReplayEpoch!=PresentEpoch||pair.device!=device||
                R7CandidateResetInFlight||pair.sceneTransferInFlight!=ownedTransfer||
                R7VehicleStageInFlight||
                (R7StagedVehicle.present==PresentEpoch&&!R7CandidateReadbackCovered)||
                !nativeAuxAllowed()||
                !pair.provenLiveColor[0]||!pair.provenLiveDepth[0]||
                !pair.simultaneousTargets||pair.simultaneousTargets>4)
                return false;
            const auto epoch=PresentEpoch,generation=pair.generation,boundary=R7CandidateBoundarySerial;
            const auto serial=R7AuxiliaryContentSerial;
            const UINT slots=pair.simultaneousTargets;
            auto* const trackedColor=TrackedRenderTarget;
            auto* const trackedDepth=TrackedDepthStencil;
            IDirect3DSurface9* colors[4]{};
            auto current=[&](){return PresentEpoch==epoch&&ExternalAtomicReplayEpoch==epoch&&
                pair.generation==generation&&R7CandidateBoundarySerial==boundary&&
                pair.device==device&&R7AuxiliaryContentSerial==serial&&pair.simultaneousTargets==slots&&
                TrackedRenderTarget==trackedColor&&TrackedDepthStencil==trackedDepth&&InternalStereoPass==rawStock&&!TargetIsBackBuffer()&&
                !R7CandidateResetInFlight&&pair.sceneTransferInFlight==ownedTransfer&&!R7VehicleStageInFlight&&
                (R7StagedVehicle.present!=epoch||R7CandidateReadbackCovered)&&nativeAuxAllowed();};
            auto distinct=[&](IDirect3DSurface9* surface,bool primary=false,bool depthSlot=false){
                if(!surface)return true;
                for(unsigned eye=0;eye<2;++eye)
                    if(surface==pair.provenLiveColor[eye]||surface==pair.provenLiveDepth[eye]||
                        surface==pair.eyes[eye].color||surface==pair.eyes[eye].depth)return false;
                for(const auto& copy:pair.sceneCopies)
                    if(surface==copy.mirror||surface==copy.mirrorDepth||
                        (surface==copy.stock&&!(primary&&surface==allowedSceneTarget)&&
                            !(!primary&&!depthSlot&&sceneMrt&&allowedSceneTarget))||
                        (surface==copy.stockDepth&&!(depthSlot&&allowedSceneTarget)))return false;
                return true;
            };
            IDirect3DSurface9* rt=nullptr;
            auto hr=device->GetRenderTarget(0,&rt);
            bool ok=SUCCEEDED(hr)&&rt&&current()&&rt==TrackedRenderTarget&&distinct(rt,true)&&(!allowedSceneTarget||rt==allowedSceneTarget);
            if(ok){colors[0]=rt;R7ForgetSharedSurface(device,rt);}
            ReleaseCom(rt);if(!ok||!current())return false;
            for(UINT i=1;i<slots;++i){
                hr=device->GetRenderTarget(i,&rt);
                // An offscreen MRT is independent only if EVERY actually
                // bound color attachment is disjoint from both stock and
                // private eye pairs. Do not trust the MRT shadow flags.
                ok=current()&&((SUCCEEDED(hr)&&rt&&distinct(rt))||
                    (hr==D3DERR_NOTFOUND&&!rt));
                if(ok){colors[i]=rt;if(rt)R7ForgetSharedSurface(device,rt);}
                ReleaseCom(rt);if(!ok||!current())return false;
            }
            IDirect3DSurface9* depth=nullptr;
            hr=device->GetDepthStencilSurface(&depth);
            ok=current()&&((SUCCEEDED(hr)&&depth&&depth==TrackedDepthStencil&&distinct(depth,false,true))||
                (hr==D3DERR_NOTFOUND&&!depth&&!TrackedDepthStencil));
            ReleaseCom(depth);
            if(!ok||!current())return false;
            // Disjoint attachments alone do not prove independent pixels:
            // a stock offscreen pass could sample a scene-derived RTT and
            // subsequently hide that dependency in another target/readback.
            bool hasSceneTexture=false;
            for(const auto& copy:pair.sceneCopies)if(copy.stockTexture||copy.stockDepthTexture)hasSceneTexture=true;
            if(hasSceneTexture&&!allowedSceneTarget){
                const DWORD mask=pair.sceneSamplerMask;
                if((mask&0xffffu)!=0xffffu||(mask&~0x1fffffu))return false;
                for(DWORD i=0;i<21;++i){
                    if(!(mask&(1u<<i)))continue;
                    if(!current()||serial!=R7AuxiliaryContentSerial)return false;
                    IDirect3DBaseTexture9* texture=nullptr;
                    const HRESULT sampleHr=device->GetTexture(i<16?i:D3DDMAPSAMPLER+(i-16),&texture);
                    bool independent=SUCCEEDED(sampleHr)&&current();
                    if(independent&&texture)for(const auto& copy:pair.sceneCopies)
                        if(texture==copy.stockTexture||texture==copy.mirrorTexture||
                            texture==copy.stockDepthTexture||texture==copy.mirrorDepthTexture)independent=false;
                    ReleaseCom(texture);
                    if(!independent||!current()||serial!=R7AuxiliaryContentSerial)return false;
                }
            }
            // Sampler queries, resource provenance and temporary Releases
            // are driver boundaries too. Never authorize a producer using
            // an output graph captured before those calls.
            return R7VerifyAuxiliaryOutputGraph(device,slots,colors,trackedDepth,current);
        }
        bool R7CandidateDisjointOffscreenRaster(IDirect3DDevice9* device,bool ownedTransfer) noexcept
        {
            return R7CandidateOffscreenRasterAdmission(device,nullptr,false,ownedTransfer);
        }

        // Returning from an independent shadow/auxiliary pass is not a
        // new scene depth allocation. Resume only the exact retained seed
        // attachments, never just an equal descriptor or recycled pointer.
        bool R7RetainedMainDepthPair() noexcept
        {
            const auto& p=ExternalAtomicCandidates;
            return p.provenLiveDepth[0]&&p.provenLiveDepth[1]&&
                p.provenLiveDepth[0]!=p.provenLiveDepth[1]&&
                p.provenLiveDepth[1]==RightEyeDepth&&
                p.provenLiveLeases[0].depth==p.provenLiveDepth[0]&&
                p.provenLiveLeases[1].depth==p.provenLiveDepth[1];
        }
        bool R7ResumeProvenMainDepth(IDirect3DDevice9* device,IDirect3DSurface9* surface,
            std::uint64_t generation,std::uint64_t epoch,std::uint64_t boundary) noexcept
        {
            auto& p=ExternalAtomicCandidates;
            const auto serial=R7AuxiliaryContentSerial;
            const UINT slots=p.simultaneousTargets;
            auto* const color=TrackedRenderTarget;
            auto* const trackedDepth=TrackedDepthStencil;
            auto current=[&](){return device&&epoch&&PresentEpoch==epoch&&ExternalAtomicReplayEpoch==epoch&&
                R7AuxiliaryContentSerial==serial&&p.simultaneousTargets==slots&&
                p.generation==generation&&R7CandidateBoundarySerial==boundary&&p.device==device&&
                !InternalStereoPass&&!R7CandidateResetInFlight&&!R7VehicleStageInFlight&&
                !p.sceneTransferInFlight&&TargetIsBackBuffer()&&
                TrackedRenderTarget==color&&TrackedDepthStencil==trackedDepth&&
                p.provenLiveColor[0]==color&&p.provenLiveColor[1]==RightEyeSurface&&
                R7RetainedMainDepthPair()&&(!surface||p.provenLiveDepth[0]==surface);};
            if(!current()||!slots||slots>4||!color)return false;
            IDirect3DSurface9* rt=nullptr;IDirect3DSurface9* ds=nullptr;
            bool ok=SUCCEEDED(device->GetRenderTarget(0,&rt))&&current()&&rt==color;
            if(ok){
                const auto hr=device->GetDepthStencilSurface(&ds);
                ok=current()&&ds==surface&&(surface?SUCCEEDED(hr):hr==D3DERR_NOTFOUND);
            }
            ReleaseCom(ds);ReleaseCom(rt);
            for(UINT n=1;ok&&current()&&n<slots;++n){
                const HRESULT hr=device->GetRenderTarget(n,&rt);
                ok=!rt&&(SUCCEEDED(hr)||hr==D3DERR_NOTFOUND);
                ReleaseCom(rt);
            }
            // A late MRT getter or final temporary Release may have changed
            // the earlier RT/Z. Recheck the complete original physical graph
            // with depth last; never carry a stale retained-depth receipt.
            IDirect3DSurface9* colors[4]{color,nullptr,nullptr,nullptr};
            return ok&&R7VerifyAuxiliaryOutputGraph(device,slots,colors,surface,current);
        }

        // Replay one physical draw while its exact eye transforms and shaders are bound.
        // UP callers must isolate input state via R7ReplayInactiveDraw.
        // A missing route invalidates the seed; this is NOT a complete scene
        // receipt until every physical owner is covered.
        template<class DrawCall>
        R7CandidateSeedResult R7ReplayInactiveEye(IDirect3DDevice9* device,
            unsigned eye,IDirect3DSurface9* liveColor,IDirect3DSurface9* liveDepth,
            DrawCall& drawCall,bool omitRaster=false,bool depthlessColorOnly=false) noexcept
        {
            const auto writer=OutRunVR::InternalWvp::Serial();
            auto writerCurrent=[&](){return writer==OutRunVR::InternalWvp::Serial();};
            R7InvalidateSealedContent();
            if(!writerCurrent()){ExternalAtomicReplayEpoch=0;return R7CandidateSeedResult::Unavailable;}
            if(ExternalAtomicReplayEpoch!=PresentEpoch)
                return R7CandidateSeedResult::Unavailable;
            const bool depthless=depthlessColorOnly&&!liveDepth&&!TrackedDepthStencil&&!omitRaster&&
                R7RetainedMainDepthPair()&&R7NativeOrderedMainScreenAllowed(false,true);
            if(eye>=2||!liveColor||
                liveColor!=ExternalAtomicCandidates.provenLiveColor[eye]||
                (!depthless&&(!liveDepth||liveDepth!=ExternalAtomicCandidates.provenLiveDepth[eye]))){
                ExternalAtomicReplayEpoch=0;
                return R7CandidateSeedResult::Unavailable;
            }
            const auto epoch=PresentEpoch;
            const auto boundary=R7CandidateBoundarySerial;
            const auto generation=ExternalAtomicCandidates.generation;
            InternalPassScope guard;
            const auto result=R7SeedInactivePair(ExternalAtomicCandidates,device,
                liveColor,liveDepth,
                [&](IDirect3DSurface9* s){return SetRenderTargetHook.stdcall<HRESULT>(device,0u,s);},
                [&](IDirect3DSurface9* s){return SetDepthStencilSurfaceHook.stdcall<HRESULT>(device,s);},
                [&](){return writerCurrent()?drawCall():E_FAIL;},eye,1,false,omitRaster,true,[](IDirect3DDevice9* d,UINT slot) noexcept {
                    return SetRenderTargetHook.stdcall<HRESULT>(d,slot,static_cast<IDirect3DSurface9*>(nullptr));
                },nullptr,nullptr,depthless);
            const auto sameFrame=[&](){return PresentEpoch==epoch&&
                R7CandidateBoundarySerial==boundary&&ExternalAtomicCandidates.generation==generation;};
            if(result!=R7CandidateSeedResult::Seeded){
                if(sameFrame())ExternalAtomicReplayEpoch=0;
                return result;
            }
            if(!writerCurrent()||PresentEpoch!=epoch||ExternalAtomicReplayEpoch!=epoch||R7CandidateBoundarySerial!=boundary||
                ExternalAtomicCandidates.generation!=generation||
                liveColor!=(eye==0?TrackedRenderTarget:RightEyeSurface)||
                liveDepth!=(eye==0?TrackedDepthStencil:R7EffectiveRightEyeDepth())||
                (depthless&&!R7RetainedMainDepthPair())){
                if(sameFrame())ExternalAtomicReplayEpoch=0;
                return ExternalAtomicCandidates.generation!=generation?
                    R7CandidateSeedResult::DirtyRestore:R7CandidateSeedResult::Unavailable;
            }
            return result;
        }

        // Narrow shared-source owner: only an explicitly created, nonshared,
        // nonlockable standalone RT or strictly single-level nonshared RT
        // texture with a proven full write is admitted. No arbitrary raster,
        // mip/cube subresource, shared texture or depth copy.
        constexpr GUID R7AuxiliaryCreationGuid{0x63bb17e9,0x3f91,0x42f8,{0x9d,0x12,0x26,0x8a,0xfe,0x05,0x41,0xc7}};
        constexpr GUID R7AuxiliaryTextureGuid{0xb7e28f62,0x49da,0x4123,{0x9a,0xf1,0x18,0x7b,0x33,0x6d,0x80,0x25}};
        constexpr GUID R7AuxiliaryDepthTextureGuid{0x8f26c185,0x5c70,0x4d7e,{0x91,0x34,0x57,0xb6,0xe8,0x43,0x12,0x09}};
        // INTZ is a sampleable 24-bit depth / 8-bit stencil texture.
        // No inference from arbitrary FOURCC, RESZ or standalone Z formats.
        constexpr D3DFORMAT R7SampleableDepthFormat=static_cast<D3DFORMAT>(0x5a544e49u);
        bool R7IsSampleableDepthFormat(D3DFORMAT format) noexcept {return format==R7SampleableDepthFormat;}
        bool R7SampleableDepthCapability(IDirect3DDevice9* device,D3DFORMAT format) noexcept
        {
            if(!device||!R7IsSampleableDepthFormat(format))return false;
            D3DDEVICE_CREATION_PARAMETERS cp{};D3DDISPLAYMODE mode{};
            IDirect3D9* api=nullptr;
            const bool supported=SUCCEEDED(device->GetCreationParameters(&cp))&&
                SUCCEEDED(device->GetDirect3D(&api))&&api&&
                SUCCEEDED(api->GetAdapterDisplayMode(cp.AdapterOrdinal,&mode))&&
                SUCCEEDED(api->CheckDeviceFormat(cp.AdapterOrdinal,cp.DeviceType,mode.Format,
                    D3DUSAGE_DEPTHSTENCIL,D3DRTYPE_TEXTURE,format));
            ReleaseCom(api);return supported;
        }
        std::uint64_t R7AuxiliaryCreationId=0;
        struct R7AuxiliaryFillProof {
            std::uint64_t id=0,epoch=0,generation=0,boundary=0,serial=0;
            bool awaitingUnbind=false;
            bool samplerIndependent=false;
            IDirect3DSurface9* surface=nullptr; // identity only, never dereference
            IDirect3DSurface9* depth=nullptr; // same bound retained depth, never dereference
            DWORD depthFlags=0;
            // Replayable only while the exact full Clear is the last write.
            HRESULT (*deferredClear)(IDirect3DDevice9*,DWORD,D3DCOLOR,float,DWORD)=nullptr;
            DWORD deferredFlags=0;
            D3DCOLOR deferredColor=0;
            float deferredZ=1.0f;
            DWORD deferredStencil=0;
            // Non-owning identities only: every use re-queries the device,
            // checks creation tags and requires the original content serial.
            UINT deferredGraphSlots=0;
            IDirect3DSurface9* deferredColors[4]{};
            std::uint64_t deferredIds[4]{};
            IDirect3DSurface9* deferredGraphDepth=nullptr;
            D3DFORMAT deferredDepthFormat{};
            std::uint64_t deferredDepthTextureId=0; // tagged INTZ level-zero identity
            unsigned deferredDepthOwner=0; // one-based retained lease index, zero for fresh depth
            // Independently initialized MRT outputs. Non-owning identities:
            // only physical slot/tag checks can carry or publish them.
            UINT independentSlots=0;
            IDirect3DSurface9* independentColors[4]{};
            std::uint64_t independentIds[4]{};
            IDirect3DSurface9* independentDepth=nullptr;
            std::uint64_t independentDepthTextureId=0; // exact tagged INTZ owner, if present
            // After an early RT0 switch, only the remaining outputs can
            // detach. No raster can extend this partially retired graph.
            IDirect3DSurface9* independentReplacement=nullptr;
            bool deferredStandalonePrimary=false; // tagged RT0, no color credit
            // Exact raw producer identity, never dereferenced unless the
            // active native owner and key still match. Normal binds do not
            // manufacture this permission from InternalStereoPass alone.
            const OutRunVR::DinoSidecar::NativeVehicleStockReplay* rawIndependentOwner=nullptr;
            OutRunVR::DinoSidecar::IsolatedVehicleKey rawIndependentKey{};
            // Raw RT0 can change before the normal owner updates its shadow.
            // This is a comparison-only identity; never dereference it.
            IDirect3DSurface9* rawIndependentRtShadow=nullptr;
            bool rawIndependentPrimaryReplaced=false;
            bool rawIndependentDepthAdopted=false;
            bool rawIndependentDepthShadowPending=false;
            D3DFORMAT rawIndependentDepthFormat{};
            IDirect3DSurface9* rawIndependentDepthShadow=nullptr; // comparison only, previous tracked Z
            // First independent graph, not a pixel receipt. Its full Clear
            // must be performed by the exact native entry that adopted it.
            bool rawFirstIndependent=false;
            bool firstIndependentOrigin=false; // exact first graph or a proven same-entry Z-only replacement
            bool firstIndependentColorRetained=false; // initialized colors, new Z not yet seeded
            IDirect3DTexture9* firstIndependentDepthParent=nullptr; // comparison-only tagged parent witness
            unsigned firstIndependentGroup=0,firstIndependentEntry=0,firstIndependentDepth=0;
            bool Current() const noexcept {
                return id&&epoch&&epoch==PresentEpoch&&ExternalAtomicReplayEpoch==epoch&&
                    generation==ExternalAtomicCandidates.generation&&boundary==R7CandidateBoundarySerial&&
                    serial==R7AuxiliaryContentSerial&&R7AuxiliaryCreationCovered&&R7CandidateReadbackCovered;
            }
        } R7AuxiliaryFill{};
        bool R7RetirePendingRawIndependentGraph(IDirect3DDevice9* device,bool nativeDepthClear=false) noexcept
        {
            auto& pair=ExternalAtomicCandidates;const auto& proof=R7AuxiliaryFill;
            if(!IsGameDevice(device)||pair.device!=device||pair.sceneTransferInFlight||
                R7CandidateResetInFlight||R7VehicleStageInFlight||OutRunVR::DinoSidecar::ActiveExternalStereoMesh||
                !proof.Current()||!proof.rawIndependentOwner||
                (proof.samplerIndependent&&!proof.rawIndependentRtShadow&&!proof.rawIndependentDepthShadowPending&&
                 !(nativeDepthClear&&proof.rawIndependentDepthAdopted&&proof.independentDepth&&
                   !proof.independentReplacement)))return false;
            auto* active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
            if(active&&active==proof.rawIndependentOwner&&active->key.Same(proof.rawIndependentKey))active->failed=true;
            pair.ClearSharedSamples();R7InvalidateSealedContent();ExternalAtomicReplayEpoch=0;
            return true;
        }
        // A deferred depth-only or multi-output graph is never a legacy
        // single-color receipt, even after a bind or independent raster.
        bool R7DeferredGraphHasMonoColor(const R7AuxiliaryFillProof& proof) noexcept
        {
            if(proof.independentSlots)return false;
            if(!proof.deferredGraphSlots)return true;
            if(proof.deferredDepthOwner||!(proof.deferredFlags&D3DCLEAR_TARGET)||proof.deferredGraphSlots>4)return false;
            for(UINT slot=1;slot<proof.deferredGraphSlots;++slot)
                if(proof.deferredColors[slot])return false;
            return true;
        }
        void R7PublishSharedSamplerProof(const R7AuxiliaryFillProof& proof) noexcept
        {
            if(!proof.Current()||proof.awaitingUnbind||!proof.samplerIndependent||!proof.surface||
                !R7DeferredGraphHasMonoColor(proof))return;
            auto& pair=ExternalAtomicCandidates;
            auto* empty=&pair.sharedSamples[0];
            empty=nullptr;
            for(auto& entry:pair.sharedSamples){
                if(entry.id==proof.id||entry.surface==proof.surface){
                    // A read-only copy may carry the receipt to a new
                    // global serial. Writers forget the old entry before
                    // mutation, so preserve only the same published content.
                    if(entry.id==proof.id&&entry.surface==proof.surface&&
                        entry.epoch==proof.epoch&&entry.boundary==proof.boundary&&
                        entry.generation==proof.generation&&entry.revision)return;
                    entry={proof.id,proof.epoch,proof.boundary,proof.surface,proof.generation,proof.serial};return;
                }
                if(!empty&&(!entry.id||entry.epoch!=proof.epoch||entry.boundary!=proof.boundary||entry.generation!=proof.generation))empty=&entry;
            }
            // Capacity exhaustion is a conservative decline, not eviction
            // of another producer that may still be sampled this frame.
            if(empty)*empty={proof.id,proof.epoch,proof.boundary,proof.surface,proof.generation,proof.serial};
        }
        OutRunVR::DinoSidecar::NativeSharedAuxiliaryInput R7SharedInputIdentity(
            IDirect3DSurface9* surface,std::uint64_t id=0) noexcept
        {
            const auto& pair=ExternalAtomicCandidates;
            if(!surface||ExternalAtomicReplayEpoch!=PresentEpoch)return {};
            for(const auto& entry:pair.sharedSamples)
                if(entry.surface==surface&&entry.id&&(!id||entry.id==id)&&
                    entry.epoch==PresentEpoch&&entry.boundary==R7CandidateBoundarySerial&&
                    entry.generation==pair.generation&&entry.revision)
                    return {entry.id,entry.revision};
            return {};
        }
        thread_local unsigned R7AuxiliaryCreationNesting=0;
        struct R7AuxiliaryCreationScope {
            bool outer;
            R7AuxiliaryCreationScope() noexcept:outer(R7AuxiliaryCreationNesting++==0){}
            ~R7AuxiliaryCreationScope(){--R7AuxiliaryCreationNesting;}
        };
        void R7TagAuxiliaryCreation(IDirect3DDevice9* device,IDirect3DSurface9** out,
            bool eligible,HRESULT hr) noexcept
        {
            if(!eligible||FAILED(hr)||!out||!*out||!R7AuxiliaryCreationCovered||
                !StereoBaseCallbacksArmed.load(std::memory_order_acquire)||!IsGameDevice(device))return;
            if(++R7AuxiliaryCreationId==0)++R7AuxiliaryCreationId;
            const auto id=R7AuxiliaryCreationId;
            (*out)->SetPrivateData(R7AuxiliaryCreationGuid,&id,static_cast<DWORD>(sizeof(id)),0);
        }
        HRESULT __stdcall R7AuxiliaryCreateDest(IDirect3DDevice9* device,UINT w,UINT h,
            D3DFORMAT format,D3DMULTISAMPLE_TYPE samples,DWORD quality,BOOL lockable,
            IDirect3DSurface9** out,HANDLE* shared)
        {
            R7AuxiliaryCreationScope scope;
            const HRESULT hr=CandidateAuxCreateHook.stdcall<HRESULT>(device,w,h,format,samples,quality,lockable,out,shared);
            R7TagAuxiliaryCreation(device,out,scope.outer&&!lockable&&!shared,hr);
            return hr;
        }
        HRESULT __stdcall R7AuxiliaryCreateExDest(IDirect3DDevice9Ex* device,UINT w,UINT h,
            D3DFORMAT format,D3DMULTISAMPLE_TYPE samples,DWORD quality,BOOL lockable,
            IDirect3DSurface9** out,HANDLE* shared,DWORD usage)
        {
            R7AuxiliaryCreationScope scope;
            const HRESULT hr=CandidateAuxCreateExHook.stdcall<HRESULT>(device,w,h,format,samples,quality,lockable,out,shared,usage);
            R7TagAuxiliaryCreation(device,out,scope.outer&&!lockable&&!shared&&!usage,hr);
            return hr;
        }
        // The texture owner is independently optional. The outer scope also
        // prevents a runtime's nested standalone CreateRenderTarget call
        // from tagging a shared/mipped/dynamic texture as standalone.
        // Exact same-device level-zero depth parent; successful creation
        // and later attachment binding are the physical capability gates.
        // The parent is returned with a COM reference only on success.
        bool R7DepthTextureParent(IDirect3DDevice9* device,IDirect3DSurface9* surface,
            IDirect3DTexture9** out,D3DSURFACE_DESC& desc) noexcept
        {
            if(!out)return false;
            *out=nullptr;
            if(!device||!surface||FAILED(surface->GetDesc(&desc))||
                desc.Usage!=D3DUSAGE_DEPTHSTENCIL||desc.Pool!=D3DPOOL_DEFAULT||
                !R7IsSampleableDepthFormat(desc.Format)||!desc.Width||!desc.Height||
                desc.MultiSampleType!=D3DMULTISAMPLE_NONE||desc.MultiSampleQuality)return false;
            IDirect3DTexture9* parent=nullptr;IDirect3DSurface9* level=nullptr;
            IDirect3DDevice9* actualDevice=nullptr;
            const bool ok=SUCCEEDED(surface->GetContainer(IID_IDirect3DTexture9,reinterpret_cast<void**>(&parent)))&&
                parent&&parent->GetLevelCount()==1&&SUCCEEDED(parent->GetDevice(&actualDevice))&&
                actualDevice==device&&SUCCEEDED(parent->GetSurfaceLevel(0,&level))&&level==surface;
            ReleaseCom(level);ReleaseCom(actualDevice);
            if(ok){*out=parent;parent=nullptr;}
            ReleaseCom(parent);return ok;
        }
        bool R7DepthTextureStockProof(IDirect3DDevice9* device,IDirect3DSurface9* surface,
            std::uint64_t& id,IDirect3DTexture9** out,D3DSURFACE_DESC& desc) noexcept
        {
            if(!out)return false;
            *out=nullptr;
            std::uint64_t tag=0;DWORD bytes=static_cast<DWORD>(sizeof(tag));
            if(!surface||!R7AuxiliaryTextureCovered||!R7AuxiliaryCreationCovered||
                FAILED(surface->GetPrivateData(R7AuxiliaryDepthTextureGuid,&tag,&bytes))||
                bytes!=sizeof(tag)||!tag||(id&&id!=tag))return false;
            if(!R7DepthTextureParent(device,surface,out,desc))return false;
            id=tag;return true;
        }
        HRESULT __stdcall R7AuxiliaryTextureCreateDest(IDirect3DDevice9* device,UINT w,UINT h,
            UINT levels,DWORD usage,D3DFORMAT format,D3DPOOL pool,IDirect3DTexture9** out,HANDLE* shared)
        {
            R7AuxiliaryCreationScope scope;
            const HRESULT hr=CandidateAuxTextureCreateHook.stdcall<HRESULT>(device,w,h,levels,usage,format,pool,out,shared);
            const bool depthTexture=usage==D3DUSAGE_DEPTHSTENCIL&&R7IsSampleableDepthFormat(format);
            if(!scope.outer||FAILED(hr)||!out||!*out||shared||levels!=1||
                (usage!=D3DUSAGE_RENDERTARGET&&!depthTexture)||pool!=D3DPOOL_DEFAULT||!w||!h||
                InternalStereoPass||!R7AuxiliaryTextureCovered||!R7AuxiliaryCreationCovered||
                !StereoBaseCallbacksArmed.load(std::memory_order_acquire)||!IsGameDevice(device))return hr;
            const auto generation=ExternalAtomicCandidates.generation;
            IDirect3DSurface9* level=nullptr;
            IDirect3DTexture9* parent=nullptr;
            D3DSURFACE_DESC desc{};
            if((*out)->GetLevelCount()==1&&SUCCEEDED((*out)->GetSurfaceLevel(0,&level))&&level&&
                SUCCEEDED(level->GetContainer(IID_IDirect3DTexture9,reinterpret_cast<void**>(&parent)))&&parent==*out&&
                SUCCEEDED(level->GetDesc(&desc))&&desc.Width==w&&desc.Height==h&&
                desc.Usage==usage&&desc.Pool==D3DPOOL_DEFAULT&&
                desc.MultiSampleType==D3DMULTISAMPLE_NONE&&generation==ExternalAtomicCandidates.generation&&
                R7AuxiliaryTextureCovered&&R7AuxiliaryCreationCovered&&IsGameDevice(device)){
                IDirect3DDevice9* owner=nullptr;
                const bool exact=!depthTexture||(desc.Format==format&&!desc.MultiSampleQuality&&
                    SUCCEEDED(parent->GetDevice(&owner))&&owner==device&&
                    R7SampleableDepthCapability(device,format));
                ReleaseCom(owner);
                if(exact&&generation==ExternalAtomicCandidates.generation&&IsGameDevice(device)){
                    if(++R7AuxiliaryCreationId==0)++R7AuxiliaryCreationId;
                    const auto id=R7AuxiliaryCreationId;
                    level->SetPrivateData(depthTexture?R7AuxiliaryDepthTextureGuid:R7AuxiliaryTextureGuid,
                        &id,static_cast<DWORD>(sizeof(id)),0);
                }
            }
            ReleaseCom(parent);ReleaseCom(level);
            return hr;
        }
        void R7ForgetSharedTexture(IDirect3DDevice9* device,IDirect3DBaseTexture9* texture) noexcept;
        bool R7RetirePendingRawSceneDepth(IDirect3DDevice9* device) noexcept;
        // UpdateTexture can write the level without visiting UpdateSurface.
        // Never preserve a full-write receipt across such a physical call,
        // including a failed upload or a receipt minted by nested callbacks.
        HRESULT __stdcall R7AuxiliaryTextureUpdateDest(IDirect3DDevice9* device,
            IDirect3DBaseTexture9* source,IDirect3DBaseTexture9* destination)
        {
            const bool owned=StereoBaseCallbacksArmed.load(std::memory_order_acquire)&&IsGameDevice(device);
            const auto generation=ExternalAtomicCandidates.generation;
            const auto epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            auto retireSceneTexture=[&](){
                for(const auto& copy:ExternalAtomicCandidates.sceneCopies)
                    if((copy.stockTexture&&(source==copy.stockTexture||destination==copy.stockTexture||
                        source==copy.mirrorTexture||destination==copy.mirrorTexture))||
                        (copy.stockDepthTexture&&(source==copy.stockDepthTexture||destination==copy.stockDepthTexture||
                        source==copy.mirrorDepthTexture||destination==copy.mirrorDepthTexture)))ExternalAtomicReplayEpoch=0;
            };
            if(owned){
                R7RetirePendingRawSceneDepth(device);
                R7ForgetSharedTexture(device,destination);R7InvalidateSealedContent();retireSceneTexture();
            }
            const auto serial=R7AuxiliaryContentSerial;
            const HRESULT hr=CandidateAuxTextureUpdateHook.stdcall<HRESULT>(device,source,destination);
            if(owned&&generation==ExternalAtomicCandidates.generation&&epoch==PresentEpoch&&
                boundary==R7CandidateBoundarySerial){
                // The outer upload can overwrite a snapshot minted by a
                // nested callback after the entry-time check.
                if(serial!=R7AuxiliaryContentSerial){
                    ExternalAtomicCandidates.ClearSharedSamples();R7InvalidateSealedContent();
                }
                R7ForgetSharedTexture(device,destination);retireSceneTexture();
            }
            return hr;
        }
        // ComposeRects is an independent Ex writer and reader. It is not
        // mirrored; retire before even a failed/ambiguous physical operation.
        HRESULT __stdcall R7AuxiliaryComposeDest(IDirect3DDevice9Ex* device,
            IDirect3DSurface9* source,IDirect3DSurface9* dest,IDirect3DVertexBuffer9* sourceRects,
            UINT count,IDirect3DVertexBuffer9* destRects,D3DCOMPOSERECTSOP op,INT x,INT y)
        {
            R7RetirePendingRawSceneDepth(device);
            if(StereoBaseCallbacksArmed.load(std::memory_order_acquire)&&IsGameDevice(device)){
                R7InvalidateSealedContent();
                ExternalAtomicReplayEpoch=0;
            }
            return CandidateAuxComposeHook.stdcall<HRESULT>(device,source,dest,sourceRects,count,destRects,op,x,y);
        }
        // Patch draws bypass the normal DrawPrimitive/DIP owners.
        // Optional admission requires their physical writer coverage too.
        HRESULT __stdcall R7AuxiliaryRectPatchDest(IDirect3DDevice9* device,UINT handle,
            const float* segments,const D3DRECTPATCH_INFO* info)
        {
            R7RetirePendingRawSceneDepth(device);
            if(StereoBaseCallbacksArmed.load(std::memory_order_acquire)&&IsGameDevice(device)){
                R7InvalidateSealedContent();ExternalAtomicReplayEpoch=0;
            }
            return CandidateAuxRectPatchHook.stdcall<HRESULT>(device,handle,segments,info);
        }
        HRESULT __stdcall R7AuxiliaryTriPatchDest(IDirect3DDevice9* device,UINT handle,
            const float* segments,const D3DTRIPATCH_INFO* info)
        {
            R7RetirePendingRawSceneDepth(device);
            if(StereoBaseCallbacksArmed.load(std::memory_order_acquire)&&IsGameDevice(device)){
                R7InvalidateSealedContent();ExternalAtomicReplayEpoch=0;
            }
            return CandidateAuxTriPatchHook.stdcall<HRESULT>(device,handle,segments,info);
        }
        bool R7ReadAuxiliaryCreation(IDirect3DSurface9* surface,std::uint64_t& id) noexcept
        {
            DWORD bytes=static_cast<DWORD>(sizeof(id));id=0;
            if(!surface)return false;
            if(SUCCEEDED(surface->GetPrivateData(R7AuxiliaryCreationGuid,&id,&bytes))&&
                bytes==sizeof(id)&&id){
                IDirect3DDevice9* owner=nullptr;
                const HRESULT hr=surface->GetContainer(IID_IDirect3DDevice9,reinterpret_cast<void**>(&owner));
                const bool standalone=SUCCEEDED(hr)&&owner&&owner==ExternalAtomicCandidates.device;
                ReleaseCom(owner);
                if(standalone)return true;
            }
            bytes=static_cast<DWORD>(sizeof(id));id=0;
            if(!R7AuxiliaryTextureCovered||
                FAILED(surface->GetPrivateData(R7AuxiliaryTextureGuid,&id,&bytes))||bytes!=sizeof(id)||!id)return false;
            IDirect3DTexture9* parent=nullptr;
            const HRESULT hr=surface->GetContainer(IID_IDirect3DTexture9,reinterpret_cast<void**>(&parent));
            const bool texture=SUCCEEDED(hr)&&parent&&parent->GetLevelCount()==1;
            ReleaseCom(parent);
            return texture;
        }
        void R7ForgetSharedSurface(IDirect3DDevice9* device,IDirect3DSurface9* surface) noexcept
        {
            auto& pair=ExternalAtomicCandidates;
            if(!surface||pair.device!=device)return;
            for(unsigned eye=0;eye<2;++eye)
                if(surface==pair.provenLiveColor[eye]||surface==pair.provenLiveDepth[eye]||
                    surface==pair.eyes[eye].color||surface==pair.eyes[eye].depth)return;
            bool any=false;for(const auto& e:pair.sharedSamples)any|=e.id!=0;
            if(!any)return;
            const auto generation=pair.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            const auto serial=R7AuxiliaryContentSerial;
            std::uint64_t id=0;
            const bool known=R7ReadAuxiliaryCreation(surface,id);
            if(pair.generation!=generation||pair.device!=device)return;
            if(!known||epoch!=PresentEpoch||boundary!=R7CandidateBoundarySerial||serial!=R7AuxiliaryContentSerial){
                pair.ClearSharedSamples();return;
            }
            for(auto& e:pair.sharedSamples)if(e.id==id||e.surface==surface)e={};
        }
        // A known destination can retire one dependency rather than all
        // eight. Unknown resource types or interrupted ownership still
        // conservatively clear the entire registry.
        void R7ForgetSharedTexture(IDirect3DDevice9* device,IDirect3DBaseTexture9* texture) noexcept
        {
            auto& pair=ExternalAtomicCandidates;
            bool any=false;for(const auto& e:pair.sharedSamples)any|=e.id!=0;
            if(!any||pair.device!=device)return;
            const auto generation=pair.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            const auto serial=R7AuxiliaryContentSerial;
            auto current=[&](){return pair.generation==generation&&pair.device==device&&
                PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary&&R7AuxiliaryContentSerial==serial;};
            IDirect3DSurface9* level=nullptr;
            bool known=false;
            if(texture&&texture->GetType()==D3DRTYPE_TEXTURE&&current()){
                auto* t=static_cast<IDirect3DTexture9*>(texture);
                D3DSURFACE_DESC desc{};
                if(SUCCEEDED(t->GetLevelDesc(0,&desc))&&current()){
                    if(!(desc.Usage&(D3DUSAGE_RENDERTARGET|D3DUSAGE_DEPTHSTENCIL)))known=true;
                    else if(t->GetLevelCount()==1&&current()&&
                        SUCCEEDED(t->GetSurfaceLevel(0,&level))&&level&&current()){
                        R7ForgetSharedSurface(device,level);
                        known=current();
                    }
                }
            }
            ReleaseCom(level);
            if(pair.generation==generation&&pair.device==device&&(!known||!current()))
                pair.ClearSharedSamples();
        }
        bool R7AuxiliarySurfaceEligible(IDirect3DSurface9* surface) noexcept
        {
            const auto& pair=ExternalAtomicCandidates;
            if(!surface||surface==BackBuffer||surface==RightEyeSurface||
                surface==TrackedDepthStencil||surface==RightEyeDepth)return false;
            for(unsigned eye=0;eye<2;++eye)
                if(surface==pair.provenLiveColor[eye]||surface==pair.provenLiveDepth[eye]||
                    surface==pair.eyes[eye].color||surface==pair.eyes[eye].depth)return false;
            return true;
        }
        bool R7AuxiliarySurfacesUnbound(IDirect3DDevice9* device,
            IDirect3DSurface9* const* surfaces,unsigned surfaceCount) noexcept
        {
            const auto& pair=ExternalAtomicCandidates;
            if(!surfaces||!surfaceCount||surfaceCount>21||!pair.simultaneousTargets||
                pair.simultaneousTargets>4)return false;
            for(unsigned i=0;i<surfaceCount;++i)
                if(!R7AuxiliarySurfaceEligible(surfaces[i]))return false;
            const UINT count=pair.simultaneousTargets;
            const auto epoch=PresentEpoch,generation=pair.generation,boundary=R7CandidateBoundarySerial,serial=R7AuxiliaryContentSerial;
            auto current=[&](){return epoch==PresentEpoch&&ExternalAtomicReplayEpoch==epoch&&
                generation==pair.generation&&boundary==R7CandidateBoundarySerial&&
                serial==R7AuxiliaryContentSerial&&pair.device==device&&
                count==pair.simultaneousTargets;};
            for(UINT slot=0;slot<count;++slot){
                if(!current())return false;
                IDirect3DSurface9* bound=nullptr;
                const HRESULT hr=device->GetRenderTarget(slot,&bound);
                bool aliases=false;
                for(unsigned i=0;i<surfaceCount;++i)aliases|=bound==surfaces[i];
                const bool ok=(SUCCEEDED(hr)&&bound&&!aliases)||
                    (slot!=0&&hr==D3DERR_NOTFOUND&&!bound);
                ReleaseCom(bound);if(!ok||!current())return false;
            }
            return current();
        }
        bool R7AuxiliaryUnbound(IDirect3DDevice9* device,IDirect3DSurface9* surface,
            IDirect3DSurface9* other=nullptr) noexcept
        {
            if(!surface||surface==other)return false;
            IDirect3DSurface9* surfaces[]{surface,other};
            return R7AuxiliarySurfacesUnbound(device,surfaces,other?2u:1u);
        }
        R7AuxiliaryFillProof R7CaptureAuxiliaryFill(IDirect3DDevice9* device,
            IDirect3DSurface9* surface,bool rawStock=false) noexcept
        {
            if(!R7AuxiliaryCreationCovered||!R7CandidateReadbackCovered||InternalStereoPass!=rawStock||
                !StereoBaseCallbacksArmed.load(std::memory_order_acquire)||!IsGameDevice(device)||
                ExternalAtomicCandidates.device!=device||!ExternalAtomicReplayEpoch||
                ExternalAtomicReplayEpoch!=PresentEpoch)return {};
            R7AuxiliaryFillProof proof{0,PresentEpoch,ExternalAtomicCandidates.generation,
                R7CandidateBoundarySerial,R7AuxiliaryContentSerial};
            if(!R7ReadAuxiliaryCreation(surface,proof.id)||!proof.Current()||
                !R7AuxiliaryUnbound(device,surface)||!proof.Current())return {};
            proof.surface=surface;return proof;
        }
        bool R7SharedAuxiliarySource(IDirect3DDevice9* device,IDirect3DSurface9* surface,bool deferAttachments=false) noexcept
        {
            const auto proof=R7AuxiliaryFill;
            if(!proof.Current()||proof.awaitingUnbind||proof.deferredGraphSlots||InternalStereoPass||!IsGameDevice(device)||
                ExternalAtomicCandidates.device!=device)return false;
            std::uint64_t id=0;
            return proof.surface==surface&&R7ReadAuxiliaryCreation(surface,id)&&id==proof.id&&proof.Current()&&
                R7AuxiliarySurfaceEligible(surface)&&(deferAttachments||R7AuxiliaryUnbound(device,surface))&&proof.Current();
        }

        bool R7RevalidateAuxiliaryWrite(IDirect3DDevice9* device,IDirect3DSurface9* surface,
            const R7AuxiliaryFillProof& proof,bool deferAttachments=false) noexcept
        {
            std::uint64_t id=0;
            return proof.Current()&&proof.surface==surface&&R7ReadAuxiliaryCreation(surface,id)&&id==proof.id&&
                proof.Current()&&R7AuxiliarySurfaceEligible(surface)&&
                (deferAttachments||R7AuxiliaryUnbound(device,surface))&&proof.Current();
        }

        // Verify every slot against the initialized graph. A transition
        // may remove one secondary output or switch RT0 before the remaining detach.
        // The caller holds the exact content serial through the driver bind.
        template<class Current>
        bool R7VerifyAuxiliaryOutputGraph(IDirect3DDevice9* device,UINT slots,
            IDirect3DSurface9* const* colors,IDirect3DSurface9* depth,Current&& current) noexcept;
        bool R7IndependentMrtMatches(IDirect3DDevice9* device,const R7AuxiliaryFillProof& proof,
            IDirect3DSurface9* expectedDepth,UINT change=4,IDirect3DSurface9* requested=nullptr,bool ownedTransfer=false,bool rawStock=false) noexcept
        {
            const auto& pair=ExternalAtomicCandidates;
            const UINT slots=proof.independentSlots;
            auto current=[&](){return proof.Current()&&proof.awaitingUnbind&&pair.device==device&&
                InternalStereoPass==rawStock&&pair.sceneTransferInFlight==ownedTransfer&&slots==pair.simultaneousTargets;};
            if(!slots||slots>4||(!proof.independentColors[0]&&!proof.independentReplacement)||!current())return false;
            auto* primary=proof.independentColors[0]?proof.independentColors[0]:proof.independentReplacement;
            if(change<slots&&requested!=(change?proof.independentColors[change]:primary)){
                if(change&&requested)return false;
                if(!change){
                    if(!requested||proof.independentReplacement)return false;
                    for(UINT n=1;n<slots;++n)if(requested==proof.independentColors[n])return false;
                    for(unsigned eye=0;eye<2;++eye)
                        if(requested==pair.eyes[eye].color||requested==pair.eyes[eye].depth||
                            requested==pair.provenLiveDepth[eye])return false;
                    for(const auto& c:pair.sceneCopies)
                        if(requested==c.mirror||requested==c.mirrorDepth||requested==c.stockDepth)return false;
                }
            }
            IDirect3DSurface9* colors[4]{};
            for(UINT n=0;n<slots;++n){
                IDirect3DSurface9* actual=nullptr;
                const auto hr=device->GetRenderTarget(n,&actual);
                auto* wanted=n==change?requested:(n?proof.independentColors[n]:primary);
                colors[n]=wanted;
                bool ok=current()&&actual==wanted&&(wanted?SUCCEEDED(hr):
                    (n&&(SUCCEEDED(hr)||hr==D3DERR_NOTFOUND)));
                if(ok&&actual&&actual==proof.independentColors[n]){
                    std::uint64_t id=0;
                    ok=R7ReadAuxiliaryCreation(actual,id)&&id==proof.independentIds[n]&&current();
                }
                ReleaseCom(actual);
                if(!ok||!current())return false;
            }
            // A later MRT tag getter/Release can redirect an earlier slot.
            // Verify the complete physical output graph before carrying or
            // publishing any independent color receipt.
            return R7VerifyAuxiliaryOutputGraph(device,slots,colors,expectedDepth,current);
        }

        // A fully initialized auxiliary color may be extended by a single
        // physical stock raster, but only on the same disjoint bound graph.
        // This is a shared independent producer, NOT a scene-derived per-eye replay.
        bool R7AuxiliaryBoundCurrent(IDirect3DDevice9* device,
            const R7AuxiliaryFillProof& proof,bool ownedTransfer=false) noexcept
        {
            if(!proof.Current()||!proof.awaitingUnbind||InternalStereoPass||
                ExternalAtomicCandidates.device!=device||!R7CandidateDisjointOffscreenRaster(device,ownedTransfer)||
                !proof.Current())return false;
            auto* const expectedDepth=TrackedDepthStencil;
            const UINT slots=ExternalAtomicCandidates.simultaneousTargets;
            auto current=[&](){return proof.Current()&&proof.awaitingUnbind&&
                ExternalAtomicCandidates.device==device&&!InternalStereoPass&&
                ExternalAtomicCandidates.sceneTransferInFlight==ownedTransfer&&
                ExternalAtomicCandidates.simultaneousTargets==slots&&
                TrackedDepthStencil==expectedDepth&&TrackedRenderTarget==proof.surface;};
            if(!current()||!slots||slots>4)return false;
            if(proof.independentSlots)return !proof.independentReplacement&&
                proof.independentDepth==TrackedDepthStencil&&proof.surface==TrackedRenderTarget&&
                R7IndependentMrtMatches(device,proof,expectedDepth,4,nullptr,ownedTransfer)&&current();
            if(!R7DeferredGraphHasMonoColor(proof))return false;
            IDirect3DSurface9* rt=nullptr;
            std::uint64_t id=0;
            bool ok=SUCCEEDED(device->GetRenderTarget(0,&rt))&&rt&&proof.Current()&&
                rt==proof.surface&&rt==TrackedRenderTarget&&R7ReadAuxiliaryCreation(rt,id)&&id==proof.id&&proof.Current();
            ReleaseCom(rt);
            if(!ok||!current())return false;
            IDirect3DSurface9* colors[4]{proof.surface};
            return R7VerifyAuxiliaryOutputGraph(device,slots,colors,expectedDepth,current);
        }
        bool R7SharedSamplerTextureCurrent(IDirect3DDevice9* device,IDirect3DTexture9* texture,
            IDirect3DSurface9** retained=nullptr,
            OutRunVR::DinoSidecar::NativeSharedAuxiliaryInput* identity=nullptr) noexcept;
        // Read back saved pointer identities after releasing temporary COM
        // references. The pointers are comparison-only, never dereferenced.
        template<class Current>
        bool R7StockSamplerBindingsMatch(IDirect3DDevice9* device,DWORD mask,
            IDirect3DBaseTexture9* const* expected,Current current) noexcept
        {
            auto layoutCurrent=[&](){return current()&&
                mask==ExternalAtomicCandidates.sceneSamplerMask;};
            if(!layoutCurrent())return false;
            for(DWORD i=0;i<21;++i){
                if(!(mask&(1u<<i)))continue;
                if(!layoutCurrent())return false;
                IDirect3DBaseTexture9* actual=nullptr;
                const DWORD slot=i<16?i:D3DDMAPSAMPLER+(i-16);
                const HRESULT hr=device->GetTexture(slot,&actual);
                const bool match=SUCCEEDED(hr)&&actual==expected[i];
                ReleaseCom(actual);
                if(!match||!layoutCurrent())return false;
            }
            return layoutCurrent();
        }
        // Keep original GetTexture references until the physical stock draw.
        // No second acquisition pass or allocation is needed.
        struct R7NativeStockSamplerIdentity {
            IDirect3DBaseTexture9* textures[21]{};
            IDirect3DDevice9* device=nullptr;
            std::uint64_t generation=0,epoch=0,boundary=0,serial=0;
            DWORD mask=0;
            R7NativeStockSamplerIdentity()=default;
            R7NativeStockSamplerIdentity(const R7NativeStockSamplerIdentity&)=delete;
            R7NativeStockSamplerIdentity& operator=(const R7NativeStockSamplerIdentity&)=delete;
            ~R7NativeStockSamplerIdentity(){Release();}
            bool Captured() const noexcept {return mask!=0;}
            bool SameFrame() const noexcept {
                return device&&ExternalAtomicCandidates.device==device&&
                    ExternalAtomicCandidates.generation==generation&&PresentEpoch==epoch&&
                    R7CandidateBoundarySerial==boundary;
            }
            bool Current() const noexcept {
                return SameFrame()&&ExternalAtomicReplayEpoch==epoch&&
                    R7AuxiliaryContentSerial==serial&&
                    (!mask||mask==ExternalAtomicCandidates.sceneSamplerMask);
            }
            void Release() noexcept {
                for(auto& texture:textures)ReleaseCom(texture);
                mask=0;
            }
            // A changed stock binding rejects the candidate; never rewrite
            // the game's stock bindings at the physical call boundary.
            bool Verify() noexcept {
                if(!mask)return true;
                bool ok=Current();
                for(DWORD i=0;i<21&&ok;++i){
                    if(!(mask&(1u<<i)))continue;
                    IDirect3DBaseTexture9* actual=nullptr;
                    const DWORD slot=i<16?i:D3DDMAPSAMPLER+(i-16);
                    const HRESULT hr=device->GetTexture(slot,&actual);
                    ok=SUCCEEDED(hr)&&actual==textures[i];
                    ReleaseCom(actual);
                    ok=ok&&Current();
                }
                if(!ok&&SameFrame())ExternalAtomicReplayEpoch=0;
                return ok;
            }
            template<class Current>
            bool ReleaseAndMatch(Current current) noexcept {
                const DWORD savedMask=mask;
                IDirect3DBaseTexture9* expected[21]{};
                bool released=false;
                for(unsigned i=0;i<21;++i){
                    expected[i]=textures[i];released|=textures[i]!=nullptr;
                }
                Release();
                return current()&&savedMask==ExternalAtomicCandidates.sceneSamplerMask&&
                    (!released||R7StockSamplerBindingsMatch(device,savedMask,expected,current));
            }
            void Finish() noexcept {
                if(!mask)return;
                const bool verified=Verify();
                const bool finalMatch=ReleaseAndMatch([&](){return Current();});
                // A release callback can change a stock sampler without
                // publishing a new raster serial. Retire only our own frame.
                if(SameFrame()&&(!verified||!finalMatch))ExternalAtomicReplayEpoch=0;
            }
        };
        bool R7AuxiliaryRasterInputsIndependent(IDirect3DDevice9* device,
            const R7AuxiliaryFillProof& proof,R7NativeStockSamplerIdentity* identity=nullptr,
            bool compare=false) noexcept
        {
            // Query every actual binding (state blocks can bypass hooks).
            // Hold each getter reference across the scan, so pointer reuse
            // cannot turn a different resource into a duplicate. Prove each
            // unique resource once and check all detached RTTs in one MRT walk.
            const auto& pair=ExternalAtomicCandidates;
            const DWORD mask=pair.sceneSamplerMask;
            if((mask&0xffffu)!=0xffffu||(mask&~0x1fffffu)||
                (compare&&(!identity||identity->mask!=mask||!identity->Current()))||
                (!compare&&identity&&identity->mask))return false;
            IDirect3DBaseTexture9* captured[21]{};
            IDirect3DSurface9* surfaces[21]{};
            unsigned surfaceCount=0;
            const UINT slots=pair.simultaneousTargets;
            auto current=[&](){return proof.Current()&&pair.device==device&&
                mask==pair.sceneSamplerMask&&slots==pair.simultaneousTargets;};
            bool ok=slots&&slots<=4&&current();
            for(DWORD i=0;i<21&&ok;++i){
                if(!(mask&(1u<<i)))continue;
                if(!current()){ok=false;break;}
                const DWORD slot=i<16?i:D3DDMAPSAMPLER+(i-16);
                auto*& texture=captured[i];
                const HRESULT hr=device->GetTexture(slot,&texture);
                ok=SUCCEEDED(hr)&&current()&&
                    (!compare||texture==identity->textures[i]);
                if(!ok||!texture)continue;
                bool duplicate=false;
                for(DWORD j=0;j<i;++j)if(captured[j]==texture){duplicate=true;break;}
                if(duplicate)continue;
                // Renderable cube/volume and depth subresources cannot be
                // inferred from ordinary asset or shared mono receipts.
                const auto type=texture->GetType();
                DWORD usage=0;ok=current();
                if(ok&&type==D3DRTYPE_TEXTURE){
                    D3DSURFACE_DESC desc{};
                    ok=SUCCEEDED(static_cast<IDirect3DTexture9*>(texture)->GetLevelDesc(0,&desc));
                    usage=desc.Usage;
                }else if(ok&&type==D3DRTYPE_CUBETEXTURE){
                    D3DSURFACE_DESC desc{};
                    ok=SUCCEEDED(static_cast<IDirect3DCubeTexture9*>(texture)->GetLevelDesc(0,&desc));
                    usage=desc.Usage;
                }else if(ok&&type==D3DRTYPE_VOLUMETEXTURE){
                    D3DVOLUME_DESC desc{};
                    ok=SUCCEEDED(static_cast<IDirect3DVolumeTexture9*>(texture)->GetLevelDesc(0,&desc));
                    usage=desc.Usage;
                }else ok=false;
                ok=ok&&current()&&!(usage&D3DUSAGE_DEPTHSTENCIL);
                if(ok&&(usage&D3DUSAGE_RENDERTARGET)){
                    auto*& surface=surfaces[surfaceCount++];
                    ok=type==D3DRTYPE_TEXTURE&&R7SharedSamplerTextureCurrent(device,
                        static_cast<IDirect3DTexture9*>(texture),&surface)&&current();
                }
            }
            if(ok&&surfaceCount)ok=R7AuxiliarySurfacesUnbound(device,surfaces,surfaceCount)&&current();
            if(ok&&identity&&!compare&&current()){
                identity->device=device;identity->generation=proof.generation;
                identity->epoch=proof.epoch;identity->boundary=proof.boundary;
                identity->serial=proof.serial;identity->mask=mask;
                for(unsigned i=0;i<21;++i){identity->textures[i]=captured[i];captured[i]=nullptr;}
            }
            for(auto& surface:surfaces)ReleaseCom(surface);
            for(auto& texture:captured)ReleaseCom(texture);
            return ok&&current()&&(!compare||identity->Current());
        }
        // Only the real, creation-proven non-discard depth attachment may
        // enter an independent producer. Lockable/unknown formats are excluded.
        bool R7AuxiliaryDepthIdentity(IDirect3DDevice9* device,const R7AuxiliaryFillProof& proof,
            IDirect3DSurface9* depth,D3DSURFACE_DESC& desc,bool allowTexture=false,std::uint64_t* textureId=nullptr) noexcept
        {
            if(textureId)*textureId=0;
            if(!depth||!proof.Current()||!proof.surface||depth==proof.surface)return false;
            const auto& pair=ExternalAtomicCandidates;
            for(unsigned eye=0;eye<2;++eye)
                if(depth==pair.provenLiveDepth[eye]||depth==pair.provenLiveColor[eye]||
                    depth==pair.eyes[eye].depth||depth==pair.eyes[eye].color)return false;
            if(allowTexture){
                IDirect3DTexture9* parent=nullptr;std::uint64_t id=0;
                const bool ok=R7DepthTextureStockProof(device,depth,id,&parent,desc)&&proof.Current();
                ReleaseCom(parent);
                if(ok&&proof.Current()){if(textureId)*textureId=id;return true;}
            }
            std::uint64_t tag=1;IDirect3DDevice9* owner=nullptr;
            const bool retained=R7ReadDepthRetention(depth,tag)&&tag==0&&proof.Current()&&
                SUCCEEDED(depth->GetContainer(IID_IDirect3DDevice9,reinterpret_cast<void**>(&owner)))&&
                owner==device&&proof.Current()&&SUCCEEDED(depth->GetDesc(&desc))&&proof.Current()&&
                desc.Usage==D3DUSAGE_DEPTHSTENCIL&&desc.Pool==D3DPOOL_DEFAULT;
            ReleaseCom(owner);
            if(!retained||!proof.Current())return false;
            switch(desc.Format){
                case D3DFMT_D16:case D3DFMT_D32:case D3DFMT_D24X8:case D3DFMT_D24S8:
                case D3DFMT_D24X4S4:case D3DFMT_D15S1:case D3DFMT_D24FS8:return true;
                default:return false;
            }
        }
        // Capture identity only across a full physically covered depth clear
        // on the same single color attachment. No copy/reconstructed depth.
        template<class Current>
        bool R7VerifyAuxiliaryOutputGraph(IDirect3DDevice9* device,UINT slots,
            IDirect3DSurface9* const* colors,IDirect3DSurface9* depth,Current&& current) noexcept;
        bool R7CaptureAuxiliaryDepthClear(IDirect3DDevice9* device,const R7AuxiliaryFillProof& proof,
            DWORD flags,IDirect3DSurface9*& identity,bool allowTexture=false,std::uint64_t* textureId=nullptr,
            bool fullCoverage=true) noexcept
        {
            identity=nullptr;if(textureId)*textureId=0;
            std::uint64_t tag=0;
            if(!(flags&D3DCLEAR_ZBUFFER)||!proof.Current()||!proof.awaitingUnbind)return false;
            IDirect3DSurface9* rt=nullptr,*depth=nullptr;
            D3DSURFACE_DESC color{},desc{};D3DVIEWPORT9 vp{};RECT clip{};
            bool ok=SUCCEEDED(device->GetRenderTarget(0,&rt))&&rt&&rt==proof.surface&&proof.Current()&&
                SUCCEEDED(rt->GetDesc(&color))&&proof.Current()&&
                SUCCEEDED(device->GetDepthStencilSurface(&depth))&&depth&&proof.Current()&&
                R7AuxiliaryDepthIdentity(device,proof,depth,desc,allowTexture,&tag)&&
                desc.Width==color.Width&&desc.Height==color.Height&&desc.Width&&desc.Height&&
                desc.MultiSampleType==color.MultiSampleType&&desc.MultiSampleQuality==color.MultiSampleQuality&&
                (!(FormatHasStencil(desc.Format)||R7IsSampleableDepthFormat(desc.Format))||(flags&D3DCLEAR_STENCIL))&&
                SUCCEEDED(device->GetViewport(&vp))&&proof.Current()&&
                vp.Width&&vp.Height&&vp.X<desc.Width&&vp.Y<desc.Height&&
                vp.Width<=desc.Width-vp.X&&vp.Height<=desc.Height-vp.Y&&
                SUCCEEDED(device->GetScissorRect(&clip))&&proof.Current()&&
                clip.left>=0&&clip.top>=0&&clip.right>clip.left&&clip.bottom>clip.top&&
                static_cast<UINT>(clip.right)<=desc.Width&&static_cast<UINT>(clip.bottom)<=desc.Height&&
                (!fullCoverage||(!vp.X&&!vp.Y&&vp.Width==desc.Width&&vp.Height==desc.Height&&
                    !clip.left&&!clip.top&&static_cast<UINT>(clip.right)==desc.Width&&
                    static_cast<UINT>(clip.bottom)==desc.Height));
            auto* exact=depth;ReleaseCom(depth);ReleaseCom(rt);
            if(!ok||!proof.Current())return false;
            const UINT slots=ExternalAtomicCandidates.simultaneousTargets;
            IDirect3DSurface9* colors[4]{proof.surface,nullptr,nullptr,nullptr};
            if(proof.independentSlots){
                if(proof.independentSlots!=slots||slots>4)return false;
                for(UINT i=0;i<slots;++i)colors[i]=proof.independentColors[i];
            }
            auto current=[&](){return proof.Current();};
            if(!R7VerifyAuxiliaryOutputGraph(device,slots,colors,exact,current))return false;
            identity=exact;if(textureId)*textureId=tag;return true;
        }

        // Full color alone is insufficient for a sampled raster result if
        // depth/stencil can influence the output. Admit no-depth or explicitly
        // disabled depth+stencil on the actual device, not a state shadow.
        bool R7AuxiliarySamplerRasterIndependent(IDirect3DDevice9* device,
            const R7AuxiliaryFillProof& proof) noexcept
        {
            if(!proof.samplerIndependent||!proof.Current())return false;
            IDirect3DSurface9* depth=nullptr;
            const HRESULT hr=device->GetDepthStencilSurface(&depth);
            const bool absent=hr==D3DERR_NOTFOUND&&!depth;
            const bool bound=SUCCEEDED(hr)&&depth;
            DWORD z=0,stencil=0;
            bool ok=absent&&proof.Current();
            if(bound&&proof.Current()&&SUCCEEDED(device->GetRenderState(D3DRS_ZENABLE,&z))&&proof.Current()&&
                SUCCEEDED(device->GetRenderState(D3DRS_STENCILENABLE,&stencil))&&proof.Current()){
                ok=z==D3DZB_FALSE&&!stencil;
                if(!ok&&depth==proof.depth&&(proof.depthFlags&D3DCLEAR_ZBUFFER)){
                    D3DSURFACE_DESC desc{};
                    std::uint64_t depthId=0;
                    ok=R7AuxiliaryDepthIdentity(device,proof,depth,desc,proof.independentDepthTextureId!=0,&depthId)&&
                        depthId==proof.independentDepthTextureId&&
                        (!stencil||((FormatHasStencil(desc.Format)||R7IsSampleableDepthFormat(desc.Format))&&
                            (proof.depthFlags&D3DCLEAR_STENCIL)));
                }
            }
            ReleaseCom(depth);return ok&&proof.Current();
        }
        // Optional candidate proof must not redirect the independent stock
        // raster. Anchor the actual sparse output graph before probing
        // auxiliary receipts or samplers, including untracked stock depth.
        // Ordinary RT hooks still have to adopt the game-tracked COM
        // reference. Retain a detached color until that adoption and all
        // final physical/native checks complete; never expose a receipt
        // from inside the driver's SetRT or shadow Release callback.
        struct R7NormalNativeColorPublication {
            IDirect3DDevice9* device=nullptr;
            R7AuxiliaryFillProof receipt{},graph{};
            R7NativeAuxiliaryStamp native{nullptr};
            IDirect3DSurface9* held=nullptr;
            IDirect3DTexture9* parent=nullptr; // comparison-only exact parent
            IDirect3DSurface9* shadowRt=nullptr,*shadowZ=nullptr;
            UINT slot=0;
            bool shadowMrt=false;
            R7NormalNativeColorPublication()=default;
            R7NormalNativeColorPublication(const R7NormalNativeColorPublication&)=delete;
            R7NormalNativeColorPublication& operator=(const R7NormalNativeColorPublication&)=delete;
            void Retire() noexcept {
                auto& pair=ExternalAtomicCandidates;
                if(!receipt.id||pair.device!=device||pair.generation!=receipt.generation||
                    PresentEpoch!=receipt.epoch||R7CandidateBoundarySerial!=receipt.boundary)return;
                pair.ClearSharedSamples();R7InvalidateSealedContent();ExternalAtomicReplayEpoch=0;
                auto* active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
                if(active&&active==native.replay&&active->key.Same(native.key))active->failed=true;
            }
            ~R7NormalNativeColorPublication(){ReleaseCom(held);Retire();}
        };
        struct R7IndependentStockRaster {
            R7NormalNativeColorPublication* normalPublication=nullptr;
            UINT slots=0;
            IDirect3DSurface9* colors[4]{};
            IDirect3DSurface9* depth=nullptr;
            D3DVIEWPORT9 viewport{};RECT scissor{};
            std::uint64_t writer=0;
            std::array<float,16> wvp{};
            bool attempted=false,captured=false;
            template<class Current>
            void Capture(IDirect3DDevice9* device,Current&& current,bool ownedTransfer=false,
                bool physicalOwner=false,IDirect3DSurface9* physicalRt=nullptr,IDirect3DSurface9* physicalZ=nullptr) noexcept {
                if(!current()||!ExternalAtomicReplayEpoch||ExternalAtomicReplayEpoch!=PresentEpoch)return;
                attempted=true;
                auto& pair=ExternalAtomicCandidates;
                if(pair.sceneTransferInFlight!=ownedTransfer){
                    ExternalAtomicReplayEpoch=0;
                    return;
                }
                // The outer R7/R9 bind witnesses run before the actual
                // auxiliary bind helper. Guard these driver reads too.
                struct CaptureReservation {
                    decltype(ExternalAtomicCandidates)& pair;
                    std::uint64_t generation;
                    bool owned;
                    ~CaptureReservation(){if(owned&&pair.generation==generation)pair.sceneTransferInFlight=false;}
                } reservation{pair,pair.generation,!ownedTransfer};
                if(reservation.owned)pair.sceneTransferInFlight=true;
                writer=OutRunVR::InternalWvp::Serial();
                const auto serial=R7AuxiliaryContentSerial;
                auto* const shadowRt=TrackedRenderTarget;
                auto* const shadowDepth=TrackedDepthStencil;
                auto* const expectedRt=physicalOwner?physicalRt:shadowRt;
                auto* const expectedDepth=physicalOwner?physicalZ:shadowDepth;
                auto stable=[&](){return current()&&pair.generation==reservation.generation&&pair.sceneTransferInFlight&&
                    TrackedRenderTarget==shadowRt&&TrackedDepthStencil==shadowDepth&&
                    serial==R7AuxiliaryContentSerial&&ExternalAtomicReplayEpoch==PresentEpoch&&writer==OutRunVR::InternalWvp::Serial();};
                slots=ExternalAtomicCandidates.simultaneousTargets;
                if(!slots||slots>4||FAILED(device->GetVertexShaderConstantF(64,wvp.data(),4))||!stable())return;
                for(UINT i=0;i<slots;++i){
                    IDirect3DSurface9* actual=nullptr;
                    const auto hr=device->GetRenderTarget(i,&actual);
                    colors[i]=actual;
                    const bool ok=actual?SUCCEEDED(hr):(i&&(SUCCEEDED(hr)||hr==D3DERR_NOTFOUND));
                    ReleaseCom(actual);
                    if(!ok||!stable()||(!i&&colors[0]!=expectedRt))return;
                }
                IDirect3DSurface9* actual=nullptr;
                const auto hr=device->GetDepthStencilSurface(&actual);
                depth=actual;
                const bool ok=actual?SUCCEEDED(hr):hr==D3DERR_NOTFOUND;
                ReleaseCom(actual);
                captured=ok&&depth==expectedDepth&&stable()&&SUCCEEDED(device->GetViewport(&viewport))&&stable()&&
                    SUCCEEDED(device->GetScissorRect(&scissor))&&stable()&&
                    slots==ExternalAtomicCandidates.simultaneousTargets;
            }
            bool SameGeometry(const D3DVIEWPORT9& vp,const RECT& clip) const noexcept {
                return vp.X==viewport.X&&vp.Y==viewport.Y&&vp.Width==viewport.Width&&
                    vp.Height==viewport.Height&&vp.MinZ==viewport.MinZ&&vp.MaxZ==viewport.MaxZ&&
                    clip.left==scissor.left&&clip.top==scissor.top&&clip.right==scissor.right&&clip.bottom==scissor.bottom;
            }
            template<class Current>
            bool VerifyGeometryAfterCom(IDirect3DDevice9* device,Current current) const noexcept {
                if(!captured||!current()||writer!=OutRunVR::InternalWvp::Serial())return false;
                D3DVIEWPORT9 vp{};RECT clip{};std::array<float,16> actual{};
                return SUCCEEDED(device->GetViewport(&vp))&&current()&&
                    SUCCEEDED(device->GetScissorRect(&clip))&&current()&&SameGeometry(vp,clip)&&
                    SUCCEEDED(device->GetVertexShaderConstantF(64,actual.data(),4))&&current()&&
                    writer==OutRunVR::InternalWvp::Serial()&&std::memcmp(actual.data(),wvp.data(),sizeof(wvp))==0;
            }
            // Unknown initial stock state permits legacy mono, not a candidate receipt.
            bool CandidateEvidenceMissing() const noexcept {return attempted&&!captured;}
            template<class Current>
            bool Verify(IDirect3DDevice9* device,Current&& current,bool after=false,bool rt0Changed=false) const noexcept {
                if(!current())return false;
                // Inactive or initially unavailable evidence is not a new
                // restriction on ordinary stock/mono rendering.
                if(!captured)return true;
                const auto serial=R7AuxiliaryContentSerial;
                const auto observedWriter=OutRunVR::InternalWvp::Serial();
                auto stable=[&](){return current()&&serial==R7AuxiliaryContentSerial&&observedWriter==OutRunVR::InternalWvp::Serial();};
                D3DVIEWPORT9 vp{};RECT clip{};std::array<float,16> actual{};
                const bool graph=stable()&&(rt0Changed||(SUCCEEDED(device->GetViewport(&vp))&&stable()&&
                    SUCCEEDED(device->GetScissorRect(&clip))&&stable()&&
                    vp.X==viewport.X&&vp.Y==viewport.Y&&vp.Width==viewport.Width&&
                    vp.Height==viewport.Height&&vp.MinZ==viewport.MinZ&&vp.MaxZ==viewport.MaxZ&&
                    clip.left==scissor.left&&clip.top==scissor.top&&
                    clip.right==scissor.right&&clip.bottom==scissor.bottom))&&
                    R7VerifyAuxiliaryOutputGraph(device,slots,colors,depth,stable)&&
                    SUCCEEDED(device->GetVertexShaderConstantF(64,actual.data(),4))&&stable();
                const bool newWriter=writer!=OutRunVR::InternalWvp::Serial();
                const bool silent=graph&&!newWriter&&std::memcmp(actual.data(),wvp.data(),sizeof(wvp))!=0;
                if(!graph||silent||newWriter){
                    if(current()){
                        ExternalAtomicReplayEpoch=0;
                        if(after&&((!graph&&stable())||silent)){
                            R7InvalidateSealedContent();LastMainDepthClearStamp.Invalidate();
                            RightDepthSynchronized=RightStencilSynchronized=false;
                            FrameStereoIncomplete=FrameRightDrawFailed=true;
                        }
                    }
                    return after&&graph&&newWriter;
                }
                return true;
            }
        };
        template<class Draw>
        HRESULT R7ExecuteAuxiliaryRaster(IDirect3DDevice9* device,Draw&& draw,
            bool raw,bool allowProof=true) noexcept
        {
            const auto generation=ExternalAtomicCandidates.generation;
            const auto epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            const auto writer=OutRunVR::InternalWvp::Serial();
            auto writerCurrent=[&](){return OutRunVR::InternalWvp::Serial()==writer;};
            auto sameOwner=[&](){return generation==ExternalAtomicCandidates.generation&&
                epoch==PresentEpoch&&boundary==R7CandidateBoundarySerial;};
            const R7NativeAuxiliaryStamp nativeStamp{};
            R7IndependentStockRaster stockRaster;
            stockRaster.Capture(device,sameOwner);
            if(!sameOwner())return E_FAIL;
            if(stockRaster.CandidateEvidenceMissing()||!nativeStamp.Allowed()){
                ExternalAtomicReplayEpoch=0;
                auto* active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
                if(nativeStamp.NeedsPhysicalTicket()&&active&&active==nativeStamp.replay&&
                    active->key.Same(nativeStamp.key))active->failed=true;
            }
            auto checkDisjoint=[&](){
                if(!sameOwner()||ExternalAtomicReplayEpoch!=epoch)return;
                const bool disjoint=R7CandidateDisjointOffscreenRaster(device);
                if(sameOwner()&&!disjoint)ExternalAtomicReplayEpoch=0;
            };
            auto proof=R7AuxiliaryFill;
            const bool pending=proof.Current()&&proof.rawIndependentOwner&&!proof.samplerIndependent;
            if(pending)R7RetirePendingRawIndependentGraph(device);
            const bool admitted=!pending&&allowProof&&nativeStamp.Allowed()&&R7AuxiliaryBoundCurrent(device,proof);
            if(!sameOwner())return E_FAIL;
            if(raw)R7InvalidateSealedContent();
            else RevokeDepthClearReplayBeforeLeftDraw(device);
            if(!sameOwner())return E_FAIL;
            const auto serial=R7AuxiliaryContentSerial;
            checkDisjoint();
            if(!sameOwner())return E_FAIL;
            bool retain=admitted&&sameOwner()&&serial==proof.serial+1&&serial==R7AuxiliaryContentSerial;
            R7NativeStockSamplerIdentity sharedInputIdentity;
            const bool sampled=retain;
            // Even a proven mono raster changes the exact clear-only seed.
            proof.deferredClear=nullptr;proof.deferredGraphSlots=0;
            if(retain){
                proof.serial=serial;
                retain=R7AuxiliaryBoundCurrent(device,proof)&&
                    R7AuxiliaryRasterInputsIndependent(device,proof,&sharedInputIdentity)&&
                    R7AuxiliaryBoundCurrent(device,proof);
            }
            if(!sameOwner())return E_FAIL;
            if(sampled)checkDisjoint();
            if(!sameOwner())return E_FAIL;
            if(retain){
                proof.samplerIndependent=R7AuxiliarySamplerRasterIndependent(device,proof);
                checkDisjoint();
            }
            if(!sameOwner())return E_FAIL;
            if(sameOwner()&&serial!=R7AuxiliaryContentSerial){
                ExternalAtomicCandidates.ClearSharedSamples();R7InvalidateSealedContent();
            }
            if(sameOwner()&&!nativeStamp.Allowed())ExternalAtomicReplayEpoch=0;
            retain=retain&&proof.Current()&&R7StockSamplerBindingsMatch(device,
                sharedInputIdentity.mask,sharedInputIdentity.textures,[&](){
                    return sameOwner()&&proof.Current();
                });
            // The draw still executes once on the stock target when the
            // optional proof is unavailable. Never duplicate an auxiliary pass.
            if(!retain&&sameOwner()&&R7AuxiliaryFill.Current())R7InvalidateSealedContent();
            const auto callSerial=R7AuxiliaryContentSerial;
            // A fully initialized disjoint MRT graph uses the same single
            // physical shared receipt as a mono producer. Every active output
            // was captured and verified by R7IndependentMrtMatches; consumers
            // still receive individual receipts only after physical detach.
            // A partially replaced RT0, deferred-only graph, or unproven
            // input never receives native credit.
            const bool sharedMrt=proof.independentSlots>=1&&proof.independentSlots<=4&&
                !proof.independentReplacement&&proof.independentColors[0]==proof.surface;
            const bool sharedNative=retain&&proof.samplerIndependent&&
                (R7DeferredGraphHasMonoColor(proof)||sharedMrt)&&nativeStamp.NeedsPhysicalTicket()&&
                nativeStamp.shape.Known();
            if(!sameOwner())return E_FAIL;
            std::uint64_t nativeTicket=0;
            auto retireNative=[&](){
                if(!sameOwner())return;
                ExternalAtomicReplayEpoch=0;
                auto* active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
                if(nativeStamp.NeedsPhysicalTicket()&&active&&active==nativeStamp.replay&&
                    active->key.Same(nativeStamp.key)&&active->opened==nativeStamp.group&&
                    active->physicalEntries==nativeStamp.entry&&active->physicalDepth==nativeStamp.depth){
                    if(nativeTicket&&active->openRasterTicket==nativeTicket)active->openRasterTicket=0;
                    active->failed=true;
                }
            };
            if(!sameOwner())return E_FAIL;
            if(!stockRaster.Verify(device,sameOwner)){
                if(sameOwner()){
                    retireNative();
                    R7InvalidateSealedContent();
                }
                return E_FAIL;
            }
            nativeTicket=sharedNative?nativeStamp.ReservePhysical():0;
            if(sharedNative&&!nativeTicket)retireNative();
            if(!sameOwner())return E_FAIL;
            if(!writerCurrent()){
                retireNative();R7InvalidateSealedContent();return E_FAIL;
            }
            const HRESULT hr=draw();
            if(!sameOwner())return hr;
            if(!stockRaster.Verify(device,sameOwner,true)){
                sharedInputIdentity.Release();retireNative();return hr;
            }
            const bool postDisjoint=nativeStamp.Allowed()&&R7CandidateDisjointOffscreenRaster(device)&&
                nativeStamp.Allowed();
            if(!sameOwner())return hr;
            if(!writerCurrent()){
                sharedInputIdentity.Release();stockRaster.Verify(device,sameOwner,true);
                retireNative();R7InvalidateSealedContent();return hr;
            }
            if(!postDisjoint)ExternalAtomicReplayEpoch=0;
            if(FAILED(hr))retireNative();
            if(callSerial!=R7AuxiliaryContentSerial){
                // A nested callback can create a receipt subsequently
                // overwritten by the outer physical draw.
                ExternalAtomicCandidates.ClearSharedSamples();R7InvalidateSealedContent();
                if(nativeTicket)retireNative();
                sharedInputIdentity.Release();stockRaster.Verify(device,sameOwner,true);
                return hr;
            }
            bool verified=retain&&callSerial==proof.serial&&SUCCEEDED(hr)&&
                R7AuxiliaryBoundCurrent(device,proof)&&
                R7AuxiliaryRasterInputsIndependent(device,proof,&sharedInputIdentity,true)&&
                R7AuxiliaryBoundCurrent(device,proof);
            const bool finalInputs=sharedInputIdentity.ReleaseAndMatch([&](){
                return sameOwner()&&proof.Current();
            });
            verified=verified&&finalInputs;
            if(!sameOwner())return hr;
            bool nativeRecorded=false;
            if(sameOwner()&&callSerial!=R7AuxiliaryContentSerial){
                ExternalAtomicCandidates.ClearSharedSamples();R7InvalidateSealedContent();
            }
            else if(verified&&writerCurrent()&&proof.Current()){
                proof.samplerIndependent=R7AuxiliarySamplerRasterIndependent(device,proof);
                if(proof.Current()&&R7AuxiliaryBoundCurrent(device,proof)&&nativeStamp.Allowed()&&writerCurrent()&&
                    stockRaster.Verify(device,sameOwner,true)&&proof.Current()){
                    R7AuxiliaryFill=proof;
                    if(sharedNative)
                        nativeRecorded=proof.samplerIndependent&&nativeStamp.RecordShared(nativeTicket);
                }
                if(sameOwner()&&!nativeStamp.Allowed())ExternalAtomicReplayEpoch=0;
                if(sameOwner()&&callSerial!=R7AuxiliaryContentSerial){
                    ExternalAtomicCandidates.ClearSharedSamples();R7InvalidateSealedContent();
                }
            }
            // A reserved FIFO entry is single use. A failed post-draw
            // sampler/output proof must reject the native candidate now,
            // rather than leave an open ticket until the next body queue.
            if(sameOwner()&&!writerCurrent()){
                retireNative();R7InvalidateSealedContent();
            }
            if(nativeTicket&&!nativeRecorded)retireNative();
            stockRaster.Verify(device,sameOwner,true);
            return hr;
        }

        // Physical output identity is independent of the COM references
        // used to acquire or publish a producer lease. Check the whole
        // graph after geometry/provenance getters and temporary Releases.
        template<class Current>
        bool R7VerifyAuxiliaryOutputGraph(IDirect3DDevice9* device,UINT slots,
            IDirect3DSurface9* const* colors,IDirect3DSurface9* depth,Current&& current) noexcept
        {
            if(!device||!colors||!colors[0]||!slots||slots>4||!current()||
                slots!=ExternalAtomicCandidates.simultaneousTargets)return false;
            for(UINT i=0;i<slots;++i){
                IDirect3DSurface9* actual=nullptr;
                const auto hr=device->GetRenderTarget(i,&actual);
                const bool ok=actual==colors[i]&&(actual?SUCCEEDED(hr):
                    (i&&(SUCCEEDED(hr)||hr==D3DERR_NOTFOUND)));
                ReleaseCom(actual);
                if(!ok||!current())return false;
            }
            IDirect3DSurface9* actual=nullptr;
            const auto hr=device->GetDepthStencilSurface(&actual);
            const bool ok=actual==depth&&(depth?SUCCEEDED(hr):hr==D3DERR_NOTFOUND);
            ReleaseCom(actual);
            return ok&&current()&&slots==ExternalAtomicCandidates.simultaneousTargets;
        }

        // Clear is clipped by BOTH viewport and scissor. Require full actual
        // bounds and a single creation-tagged RT, not just Clear's HRESULT.
        R7AuxiliaryFillProof R7CaptureAuxiliaryClear(IDirect3DDevice9* device,
            DWORD count,const D3DRECT* rects,DWORD flags,bool ownedTransfer=false) noexcept
        {
            if(count||rects||!(flags&D3DCLEAR_TARGET)||InternalStereoPass||
                !R7AuxiliaryCreationCovered||!R7CandidateReadbackCovered||
                !StereoBaseCallbacksArmed.load(std::memory_order_acquire)||!IsGameDevice(device)||
                ExternalAtomicCandidates.device!=device||!ExternalAtomicReplayEpoch||
                ExternalAtomicReplayEpoch!=PresentEpoch)return {};
            const auto epoch=PresentEpoch,generation=ExternalAtomicCandidates.generation;
            const auto boundary=R7CandidateBoundarySerial,serial=R7AuxiliaryContentSerial;
            auto current=[&](){return epoch==PresentEpoch&&ExternalAtomicReplayEpoch==epoch&&
                generation==ExternalAtomicCandidates.generation&&boundary==R7CandidateBoundarySerial&&
                serial==R7AuxiliaryContentSerial&&ExternalAtomicCandidates.device==device;};
            if(!R7CandidateDisjointOffscreenRaster(device,ownedTransfer)||!current())return {};
            auto* const expectedDepth=TrackedDepthStencil;
            IDirect3DSurface9* rt=nullptr;
            R7AuxiliaryFillProof proof{0,epoch,generation,boundary,serial,true};
            D3DSURFACE_DESC desc{};D3DVIEWPORT9 viewport{};RECT scissor{};
            bool ok=SUCCEEDED(device->GetRenderTarget(0,&rt))&&rt&&current()&&
                rt==TrackedRenderTarget&&R7ReadAuxiliaryCreation(rt,proof.id)&&current()&&
                SUCCEEDED(rt->GetDesc(&desc))&&current()&&desc.Width&&desc.Height&&
                SUCCEEDED(device->GetViewport(&viewport))&&current()&&
                viewport.X==0&&viewport.Y==0&&viewport.Width==desc.Width&&viewport.Height==desc.Height&&
                SUCCEEDED(device->GetScissorRect(&scissor))&&current()&&
                scissor.left==0&&scissor.top==0&&scissor.right>0&&scissor.bottom>0&&
                static_cast<UINT>(scissor.right)==desc.Width&&static_cast<UINT>(scissor.bottom)==desc.Height;
            if(ok)proof.surface=rt;
            ReleaseCom(rt);
            const UINT slots=ExternalAtomicCandidates.simultaneousTargets;
            IDirect3DSurface9* colors[4]{proof.surface};
            if(!ok||!R7VerifyAuxiliaryOutputGraph(device,slots,colors,expectedDepth,current))return {};
            return proof.Current()?proof:R7AuxiliaryFillProof{};
        }
        bool R7SceneTextureProof(IDirect3DSurface9*,std::uint64_t&,IDirect3DTexture9**) noexcept;
        bool R7SceneStandaloneProof(IDirect3DDevice9*,IDirect3DSurface9*,std::uint64_t) noexcept;
        // Full color Clear establishes independent MRT pixels even before
        // any scene-derived producer exists. Require nonaliased single-level
        // tagged RTTs, matching dimensions, and full physical clear coverage.
        R7AuxiliaryFillProof R7CaptureIndependentMrt(IDirect3DDevice9* device,bool ownedTransfer=false,bool rawStock=false) noexcept
        {
            const auto& pair=ExternalAtomicCandidates;
            const UINT slots=pair.simultaneousTargets;
            const auto epoch=PresentEpoch,generation=pair.generation,boundary=R7CandidateBoundarySerial;
            const auto serial=R7AuxiliaryContentSerial;
            auto current=[&](){return epoch&&epoch==PresentEpoch&&epoch==ExternalAtomicReplayEpoch&&
                generation==pair.generation&&boundary==R7CandidateBoundarySerial&&
                serial==R7AuxiliaryContentSerial&&pair.device==device&&R7AuxiliaryCreationCovered&&
                R7CandidateReadbackCovered&&StereoBaseCallbacksArmed.load(std::memory_order_acquire)&&
                IsGameDevice(device)&&InternalStereoPass==rawStock&&pair.sceneTransferInFlight==ownedTransfer;};
            if(slots<(rawStock?1u:2u)||slots>4||!current()||
                !(rawStock?R7CandidateOffscreenRasterAdmission(device,nullptr,false,ownedTransfer,true):
                    R7CandidateDisjointOffscreenRaster(device,ownedTransfer))||!current())return {};
            R7AuxiliaryFillProof proof{0,epoch,generation,boundary,serial,true};
            D3DSURFACE_DESC primary{};
            unsigned bound=0;
            for(UINT n=0;n<slots;++n){
                IDirect3DSurface9* rt=nullptr;
                const auto hr=device->GetRenderTarget(n,&rt);
                bool ok=current()&&(rt?SUCCEEDED(hr):(n&&(SUCCEEDED(hr)||hr==D3DERR_NOTFOUND)));
                if(ok&&rt){
                    if(!n&&rt!=TrackedRenderTarget)ok=false;
                    for(UINT k=0;k<n;++k)if(rt==proof.independentColors[k])ok=false;
                    IDirect3DTexture9* parent=nullptr;D3DSURFACE_DESC desc{};std::uint64_t id=0;
                    ok=ok&&current()&&R7SceneTextureProof(rt,id,&parent)&&parent&&current()&&
                        SUCCEEDED(rt->GetDesc(&desc))&&current()&&desc.Width&&desc.Height&&
                        desc.Usage==D3DUSAGE_RENDERTARGET&&desc.Pool==D3DPOOL_DEFAULT&&
                        desc.MultiSampleType==D3DMULTISAMPLE_NONE&&!desc.MultiSampleQuality;
                    ReleaseCom(parent);
                    for(UINT k=0;k<n;++k)if(id&&id==proof.independentIds[k])ok=false;
                    if(!n){primary=desc;proof.id=id;proof.surface=rt;}
                    else if(desc.Width!=primary.Width||desc.Height!=primary.Height)ok=false;
                    proof.independentColors[n]=rt;proof.independentIds[n]=id;++bound;
                }
                ReleaseCom(rt);if(!ok||!current())return {};
            }
            if(bound<(rawStock?1u:2u)||!proof.Current())return {};
            proof.independentSlots=slots;proof.independentDepth=TrackedDepthStencil;
            D3DVIEWPORT9 vp{};RECT clip{};
            if(!R7IndependentMrtMatches(device,proof,proof.independentDepth,4,nullptr,ownedTransfer,rawStock)||
                FAILED(device->GetViewport(&vp))||!current()||FAILED(device->GetScissorRect(&clip))||
                !current()||vp.X||vp.Y||vp.Width!=primary.Width||vp.Height!=primary.Height||
                clip.left||clip.top||clip.right<=0||clip.bottom<=0||
                static_cast<UINT>(clip.right)!=primary.Width||static_cast<UINT>(clip.bottom)!=primary.Height||
                !R7VerifyAuxiliaryOutputGraph(device,slots,proof.independentColors,proof.independentDepth,current))return {};
            return proof;
        }
        bool R7SameIndependentMrt(const R7AuxiliaryFillProof& a,const R7AuxiliaryFillProof& b) noexcept
        {
            if(!a.independentSlots||a.independentSlots!=b.independentSlots||
                a.independentDepth!=b.independentDepth||a.id!=b.id||a.surface!=b.surface||
                a.epoch!=b.epoch||a.generation!=b.generation||a.boundary!=b.boundary)return false;
            for(UINT n=0;n<a.independentSlots;++n)
                if(a.independentColors[n]!=b.independentColors[n]||a.independentIds[n]!=b.independentIds[n])return false;
            return true;
        }
        // Reserve before the first driver read, not merely before allocation.
        // A retired scope must not clear a successor generation's reservation.
        struct R7SceneTransferScope {
            decltype(ExternalAtomicCandidates)& pair;
            const std::uint64_t generation;
            const bool acquired;
            explicit R7SceneTransferScope(decltype(ExternalAtomicCandidates)& p,bool enabled=true) noexcept
                :pair(p),generation(p.generation),acquired(enabled&&!p.sceneTransferInFlight){
                if(acquired)pair.sceneTransferInFlight=true;
            }
            R7SceneTransferScope(const R7SceneTransferScope&)=delete;
            R7SceneTransferScope& operator=(const R7SceneTransferScope&)=delete;
            bool Current() const noexcept {
                return acquired&&pair.generation==generation&&pair.sceneTransferInFlight;
            }
            ~R7SceneTransferScope(){if(Current())pair.sceneTransferInFlight=false;}
        };
        // The deferred graph is independent of the shared mono receipt.
        // Capture all actual slots, including holes. Only creation-proven
        // single-level RTTs and retained, non-discard depth are replayable.
        R7AuxiliaryFillProof R7CaptureDeferredClearGraph(IDirect3DDevice9* device,
            std::uint64_t retainedSerial=0,bool explicitBinding=false,
            IDirect3DSurface9* expectedRT=nullptr,IDirect3DSurface9* expectedZ=nullptr,
            bool allowStandaloneDepth=false,bool ownedTransfer=false,bool rawStock=false) noexcept
        {
            auto& pair=ExternalAtomicCandidates;
            const R7NativeAuxiliaryStamp nativeStamp{};
            if(rawStock&&(!ownedTransfer||explicitBinding||!nativeStamp.NeedsPhysicalTicket()||
                R7CandidateResetInFlight||R7VehicleStageInFlight||
                OutRunVR::DinoSidecar::ActiveExternalStereoMesh))return {};
            const auto generation=pair.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            const auto serial=R7AuxiliaryContentSerial;
            const UINT slots=pair.simultaneousTargets;
            auto current=[&](){return epoch&&epoch==PresentEpoch&&epoch==ExternalAtomicReplayEpoch&&
                pair.device==device&&pair.generation==generation&&boundary==R7CandidateBoundarySerial&&
                serial==R7AuxiliaryContentSerial&&R7AuxiliaryCreationCovered&&R7CandidateReadbackCovered&&
                InternalStereoPass==rawStock&&pair.sceneTransferInFlight==ownedTransfer&&
                StereoBaseCallbacksArmed.load(std::memory_order_acquire)&&IsGameDevice(device)&&
                (!rawStock||(nativeStamp.Allowed()&&nativeStamp.NeedsPhysicalTicket()&&
                    !R7CandidateResetInFlight&&!R7VehicleStageInFlight&&
                    !OutRunVR::DinoSidecar::ActiveExternalStereoMesh))&&
                generation==pair.generation&&epoch==PresentEpoch&&epoch==ExternalAtomicReplayEpoch&&
                boundary==R7CandidateBoundarySerial&&serial==R7AuxiliaryContentSerial&&
                slots==pair.simultaneousTargets&&InternalStereoPass==rawStock&&
                pair.sceneTransferInFlight==ownedTransfer;};
            if(!slots||slots>4||!current())return {};
            bool hasScene=false;
            for(const auto& c:pair.sceneCopies)
                hasScene|=c.boundary==boundary&&
                    ((c.epoch==epoch&&c.stockTexture&&c.colorValid)||
                     (c.stockDepthTexture&&c.depthSerial&&c.depthTextureEpoch==epoch));
            if(!hasScene)return {};
            R7AuxiliaryFillProof proof{0,epoch,generation,boundary,serial,true};
            D3DSURFACE_DESC primary{};
            IDirect3DSurface9* rt=nullptr;
            for(UINT slot=0;slot<slots;++slot){
                const auto hr=device->GetRenderTarget(slot,&rt);
                bool ok=current()&&(rt?SUCCEEDED(hr):(slot&&(SUCCEEDED(hr)||hr==D3DERR_NOTFOUND)));
                if(ok&&rt){
                    if(!slot&&rt!=(explicitBinding?expectedRT:TrackedRenderTarget))ok=false;
                    for(unsigned eye=0;eye<2;++eye)
                        if(rt==pair.eyes[eye].color||rt==pair.eyes[eye].depth||
                            rt==pair.provenLiveColor[eye]||rt==pair.provenLiveDepth[eye])ok=false;
                    for(const auto& c:pair.sceneCopies)
                        if(rt==c.stock||rt==c.mirror||rt==c.stockDepth||rt==c.mirrorDepth)ok=false;
                    for(UINT n=0;n<slot;++n)if(rt==proof.deferredColors[n])ok=false;
                    IDirect3DTexture9* parent=nullptr;D3DSURFACE_DESC desc{};
                    std::uint64_t id=0;
                    bool texture=ok&&current()&&R7SceneTextureProof(rt,id,&parent)&&parent&&current();
                    if(!texture&&ok&&!slot&&allowStandaloneDepth&&current()){
                        id=0;
                        proof.deferredStandalonePrimary=R7ReadAuxiliaryCreation(rt,id)&&current()&&
                            R7SceneStandaloneProof(device,rt,id)&&current();
                    }
                    ok=ok&&(texture||(proof.deferredStandalonePrimary&&!slot))&&
                        !(slot&&proof.deferredStandalonePrimary)&&current()&&SUCCEEDED(rt->GetDesc(&desc))&&current()&&desc.Width&&desc.Height&&
                        desc.Usage==D3DUSAGE_RENDERTARGET&&desc.Pool==D3DPOOL_DEFAULT&&
                        desc.MultiSampleType==D3DMULTISAMPLE_NONE&&!desc.MultiSampleQuality;
                    ReleaseCom(parent);
                    if(!slot){
                        primary=desc;proof.id=id;proof.surface=rt;
                    }else if(desc.Width!=primary.Width||desc.Height!=primary.Height)ok=false;
                    proof.deferredIds[slot]=id;proof.deferredColors[slot]=rt;
                }
                ReleaseCom(rt);
                if(!ok||!current())return {};
            }
            D3DVIEWPORT9 vp{};RECT clip{};
            if(!proof.Current()||!current()||FAILED(device->GetViewport(&vp))||!current()||
                FAILED(device->GetScissorRect(&clip))||!current()||vp.X||vp.Y||
                vp.Width!=primary.Width||vp.Height!=primary.Height||clip.left||clip.top||
                clip.right<=0||clip.bottom<=0||static_cast<UINT>(clip.right)!=primary.Width||
                static_cast<UINT>(clip.bottom)!=primary.Height)return {};
            IDirect3DSurface9* depth=nullptr;
            const auto hr=device->GetDepthStencilSurface(&depth);
            bool ok=current()&&depth==(explicitBinding?expectedZ:TrackedDepthStencil)&&
                (depth?SUCCEEDED(hr):hr==D3DERR_NOTFOUND);
            if(ok&&depth){
                D3DSURFACE_DESC z{};
                constexpr unsigned count=sizeof(pair.sceneCopies)/sizeof(pair.sceneCopies[0]);
                bool knownDepth=false;
                for(unsigned j=0;j<count;++j){
                    const auto& c=pair.sceneCopies[j];
                    if(depth==c.stock||depth==c.mirror||depth==c.mirrorDepth)ok=false;
                    if(depth!=c.stockDepth)continue;
                    knownDepth=true;
                    // An opposite-eye allocation may retain the same stock
                    // Z pointer after a full reset. Only the current depth
                    // serial can own pixels; stale allocations still must
                    // not alias a color/private surface.
                    if(c.depthSerial!=(retainedSerial?retainedSerial:serial)||
                        c.epoch!=epoch||c.boundary!=boundary)continue;
                    if(proof.deferredDepthOwner||!c.stock||!c.mirror||
                        (c.stockTexture?!c.mirrorTexture:(c.mirrorTexture||c.colorValid))||!c.mirrorDepth||!c.depthSerial)
                        ok=false;
                    else proof.deferredDepthOwner=j+1;
                }
                for(UINT n=0;n<slots;++n)if(depth==proof.deferredColors[n])ok=false;
                ok=ok&&(!knownDepth||proof.deferredDepthOwner)&&R7AuxiliaryDepthIdentity(device,proof,depth,z,true)&&current()&&
                    z.Width==primary.Width&&z.Height==primary.Height&&
                    z.MultiSampleType==primary.MultiSampleType&&z.MultiSampleQuality==primary.MultiSampleQuality;
                if(ok&&R7IsSampleableDepthFormat(z.Format)){
                    IDirect3DTexture9* parent=nullptr;
                    ok=R7DepthTextureStockProof(device,depth,proof.deferredDepthTextureId,&parent,z)&&current()&&
                        z.Width==primary.Width&&z.Height==primary.Height&&
                        z.MultiSampleType==primary.MultiSampleType&&z.MultiSampleQuality==primary.MultiSampleQuality;
                    if(ok&&proof.deferredDepthOwner){
                        const auto& lease=pair.sceneCopies[proof.deferredDepthOwner-1];
                        ok=lease.stockDepthTexture==parent&&lease.mirrorDepthTexture&&
                            lease.depthTextureId==proof.deferredDepthTextureId&&lease.depthTextureEpoch==epoch;
                    }
                    ReleaseCom(parent);
                    ok=ok&&current();
                }
                proof.deferredDepthFormat=z.Format;
            }
            proof.deferredGraphDepth=depth;
            ReleaseCom(depth);
            if(!ok||(proof.deferredStandalonePrimary&&!proof.deferredGraphDepth)||!current()||!proof.Current())return {};
            if(!R7VerifyAuxiliaryOutputGraph(device,slots,proof.deferredColors,proof.deferredGraphDepth,current))
                return {};
            proof.deferredGraphSlots=slots;
            return proof;
        }
        bool R7SameDeferredGraph(const R7AuxiliaryFillProof& a,const R7AuxiliaryFillProof& b) noexcept
        {
            if(!a.deferredGraphSlots||a.deferredGraphSlots>4||a.deferredGraphSlots!=b.deferredGraphSlots||
                a.id!=b.id||a.surface!=b.surface||a.epoch!=b.epoch||a.generation!=b.generation||
                a.boundary!=b.boundary||a.deferredGraphDepth!=b.deferredGraphDepth||
                a.deferredDepthFormat!=b.deferredDepthFormat||a.deferredDepthOwner!=b.deferredDepthOwner||
                a.deferredDepthTextureId!=b.deferredDepthTextureId||
                a.deferredStandalonePrimary!=b.deferredStandalonePrimary)return false;
            for(UINT n=0;n<a.deferredGraphSlots;++n)
                if(a.deferredColors[n]!=b.deferredColors[n]||a.deferredIds[n]!=b.deferredIds[n])return false;
            return true;
        }
        bool R7DeferredGraphMatches(IDirect3DDevice9* device,const R7AuxiliaryFillProof& proof,
            bool ownedTransfer=false,bool rawStock=false) noexcept
        {
            return proof.Current()&&proof.awaitingUnbind&&proof.deferredClear&&
                R7SameDeferredGraph(proof,R7CaptureDeferredClearGraph(device,0,false,nullptr,nullptr,
                    proof.deferredStandalonePrimary,ownedTransfer,rawStock))&&proof.Current();
        }
        // A verified binding changes no pixels. Carry only the clear
        // components whose complete physical coverage remains proven.
        // No history of detached targets, no inferred new color/depth.
        bool R7CarryDeferredGraphBinding(IDirect3DDevice9* device,const R7AuxiliaryFillProof& previous,
            UINT changedSlot,IDirect3DSurface9* requested,std::uint64_t serial,
            const R7NativeAuxiliaryStamp& nativeStamp,bool ownedTransfer=false) noexcept
        {
            if(!previous.deferredGraphSlots||previous.deferredGraphSlots>4||
                !previous.deferredClear||!previous.awaitingUnbind)return false;
            const bool depthBind=changedSlot==4;
            if(!depthBind&&changedSlot>=previous.deferredGraphSlots)return false;
            auto* rt=!depthBind&&!changedSlot?requested:previous.surface;
            auto* depth=depthBind?requested:previous.deferredGraphDepth;
            auto graph=R7CaptureDeferredClearGraph(device,0,true,rt,depth,previous.deferredStandalonePrimary,ownedTransfer);
            if(!graph.Current()||graph.serial!=serial||graph.generation!=previous.generation||
                graph.epoch!=previous.epoch||graph.boundary!=previous.boundary||
                graph.deferredGraphSlots!=previous.deferredGraphSlots)return false;
            // The binding owner must already have carried the exact current
            // retained lease. A new retained owner is not inferred from a
            // detached surface; a fresh/nonexistent Z may retain color only.
            if(graph.deferredDepthOwner&&graph.deferredDepthOwner!=previous.deferredDepthOwner)return false;
            bool colorIntact=true;
            for(UINT n=0;n<graph.deferredGraphSlots;++n){
                auto* wanted=!depthBind&&n==changedSlot?requested:previous.deferredColors[n];
                if(graph.deferredColors[n]!=wanted)return false;
                if(graph.deferredColors[n]&&
                    (graph.deferredColors[n]!=previous.deferredColors[n]||
                     graph.deferredIds[n]!=previous.deferredIds[n])){
                    if(depthBind||n!=changedSlot||graph.deferredColors[n]==previous.deferredColors[n])return false;
                    colorIntact=false;
                }
            }
            const bool sameDepth=graph.deferredGraphDepth==previous.deferredGraphDepth&&
                graph.deferredDepthFormat==previous.deferredDepthFormat&&
                graph.deferredDepthTextureId==previous.deferredDepthTextureId;
            if(!sameDepth&&(!depthBind||requested==previous.deferredGraphDepth))return false;
            if(sameDepth&&graph.deferredDepthOwner!=previous.deferredDepthOwner)return false;
            if(!sameDepth&&graph.deferredDepthOwner)return false;
            graph.deferredFlags=previous.deferredFlags&
                ((colorIntact?D3DCLEAR_TARGET:0u)|
                 (sameDepth&&depth?(D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL):0u));
            if(!graph.deferredFlags)return false;
            graph.deferredClear=previous.deferredClear;
            graph.deferredColor=previous.deferredColor;
            graph.deferredZ=previous.deferredZ;
            graph.deferredStencil=previous.deferredStencil;
            // Preserve a separately proved independent MRT detach receipt;
            // never turn this deferred graph itself into a shared producer.
            const auto mono=R7AuxiliaryFill;
            if(mono.Current()&&mono.independentSlots&&mono.samplerIndependent&&
                R7IndependentMrtMatches(device,mono,depth,4,nullptr,ownedTransfer)&&graph.Current()){
                graph.samplerIndependent=true;
                graph.independentSlots=mono.independentSlots;
                graph.independentDepth=mono.independentDepth;
                graph.independentReplacement=mono.independentReplacement;
                for(UINT n=0;n<mono.independentSlots;++n){
                    graph.independentColors[n]=mono.independentColors[n];
                    graph.independentIds[n]=mono.independentIds[n];
                }
            }
            if(!graph.Current()||!nativeStamp.Allowed())return false;
            R7AuxiliaryFill=graph;
            return true;
        }
        // Merge only full clears of the exact same untouched graph. Each
        // component retains its latest value; no inferred depth/stencil.
        void R7PublishDeferredClearGraph(R7AuxiliaryFillProof graph,const R7AuxiliaryFillProof& previous,
            HRESULT (*callback)(IDirect3DDevice9*,DWORD,D3DCOLOR,float,DWORD),
            DWORD flags,D3DCOLOR color,float z,DWORD stencil) noexcept
        {
            if(!graph.Current()||!callback||!graph.deferredGraphSlots)return;
            graph.deferredColor=color;graph.deferredZ=z;graph.deferredStencil=stencil;
            if(previous.deferredClear==callback&&previous.awaitingUnbind&&previous.serial+1==graph.serial&&
                R7SameDeferredGraph(previous,graph)){
                graph.deferredFlags=previous.deferredFlags;
                graph.deferredColor=previous.deferredColor;
                graph.deferredZ=previous.deferredZ;
                graph.deferredStencil=previous.deferredStencil;
            }
            graph.deferredClear=callback;
            graph.deferredFlags|=flags;
            if(flags&D3DCLEAR_TARGET)graph.deferredColor=color;
            if(flags&D3DCLEAR_ZBUFFER)graph.deferredZ=z;
            if(flags&D3DCLEAR_STENCIL)graph.deferredStencil=stencil;
            // Preserve the independent mono receipt only if the old owner
            // has actually proved it. A multi-output receipt is not shared.
            const auto mono=R7AuxiliaryFill;
            if(mono.Current()&&mono.surface==graph.surface&&mono.awaitingUnbind){
                graph.samplerIndependent=mono.samplerIndependent;
                graph.depth=mono.depth;graph.depthFlags=mono.depthFlags;
                // The same full independent Clear can also seed a later
                // eye-specific replay. Keep the two claims distinct.
                if(mono.independentSlots==graph.deferredGraphSlots&&
                    mono.independentDepth==graph.deferredGraphDepth){
                    bool same=true;
                    for(UINT n=0;n<mono.independentSlots;++n)
                        same&=mono.independentColors[n]==graph.deferredColors[n]&&
                            mono.independentIds[n]==graph.deferredIds[n];
                    if(same){
                        graph.independentSlots=mono.independentSlots;
                        graph.independentDepth=mono.independentDepth;
                        for(UINT n=0;n<mono.independentSlots;++n){
                            graph.independentColors[n]=mono.independentColors[n];
                            graph.independentIds[n]=mono.independentIds[n];
                        }
                    }
                }
            }
            R7AuxiliaryFill=graph;
        }
        // If immediate private RTT allocation was unavailable, a full
        // color-only stock Clear may leave an exact deferred initialization
        // alongside the unchanged retained depth. No depth/stencil write,
        // sampling, or untracked attachment is allowed in this owner.
        template<class Clear>
        bool R7TryDeferredRetainedColorClear(IDirect3DDevice9* device,DWORD count,
            const D3DRECT* rects,DWORD flags,Clear& clear,HRESULT& result,bool& dirty,
            HRESULT (*deferred)(IDirect3DDevice9*,DWORD,D3DCOLOR,float,DWORD),
            D3DCOLOR color,float z,DWORD stencil) noexcept
        {
            if(count||rects||flags!=D3DCLEAR_TARGET||!deferred||FrameStereoIncomplete||FrameRightDrawFailed||
                OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire)||
                ActiveOcclusionQueries.load(std::memory_order_acquire)!=0)return false;
            auto& pair=ExternalAtomicCandidates;
            const auto generation=pair.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            const auto before=R7AuxiliaryContentSerial;
            const R7NativeAuxiliaryStamp nativeStamp{};
            auto owner=[&](){return pair.generation==generation&&pair.device==device;};
            auto current=[&](std::uint64_t serial){return owner()&&nativeStamp.Allowed()&&epoch&&PresentEpoch==epoch&&
                ExternalAtomicReplayEpoch==epoch&&R7CandidateBoundarySerial==boundary&&
                R7AuxiliaryContentSerial==serial&&!FrameStereoIncomplete&&!FrameRightDrawFailed&&
                !OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire)&&
                ActiveOcclusionQueries.load(std::memory_order_acquire)==0;};
            auto sameOwner=[&](){return owner()&&PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary;};
            if(!current(before))return false;
            // A retained-Z color clear is a narrow producer route. Avoid
            // a second physical graph scan on ordinary main/mono clears.
            bool retained=false;
            if(TrackedDepthStencil)for(const auto& c:pair.sceneCopies)
                retained|=c.stockDepth==TrackedDepthStencil&&c.depthSerial&&
                    c.depthSerial==before&&c.epoch==epoch&&c.boundary==boundary;
            if(!retained||InternalStereoPass)return false;
            R7SceneTransferScope transfer(pair);
            if(!transfer.Current()){
                if(sameOwner())ExternalAtomicReplayEpoch=0;
                return false;
            }
            auto producing=[&](std::uint64_t serial){return transfer.Current()&&current(serial);};
            R7IndependentStockRaster stockRaster;
            auto retire=[&](){
                if(!sameOwner())return;
                ExternalAtomicReplayEpoch=0;
                auto* active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
                if(nativeStamp.NeedsPhysicalTicket()&&active&&active==nativeStamp.replay&&
                    active->key.Same(nativeStamp.key))active->failed=true;
            };
            auto decline=[&](){
                if(!sameOwner()){dirty=!owner();result=E_FAIL;return true;}
                if(!stockRaster.Verify(device,sameOwner)){
                    dirty=!owner()||sameOwner();
                    retire();result=E_FAIL;return true;
                }
                if(stockRaster.CandidateEvidenceMissing())retire();
                return false;
            };
            stockRaster.Capture(device,sameOwner,transfer.Current());
            if(!producing(before)||stockRaster.CandidateEvidenceMissing())return decline();
            auto graph=R7CaptureDeferredClearGraph(device,0,false,nullptr,nullptr,false,true);
            if(!graph.deferredDepthOwner||!graph.Current()||!producing(before)||
                !R7CandidateOffscreenRasterAdmission(device,graph.surface,true,true)||!producing(before)||
                !R7SameDeferredGraph(graph,R7CaptureDeferredClearGraph(device,0,false,nullptr,nullptr,false,true))||!producing(before))
                return decline();
            R7InvalidateSealedContent();
            const auto serial=before+1;
            if(!producing(serial))return decline();
            if(!stockRaster.Verify(device,sameOwner)){
                dirty=!owner()||sameOwner();
                retire();result=E_FAIL;return true;
            }
            if(!producing(serial))return decline();
            result=clear();
            if(!owner()){dirty=true;return true;}
            if(!sameOwner())return true;
            if(!stockRaster.Verify(device,sameOwner,true)){dirty=FrameStereoIncomplete&&sameOwner();retire();return true;}
            if(SUCCEEDED(result)&&producing(serial)&&
                R7CandidateOffscreenRasterAdmission(device,graph.surface,true,true)&&producing(serial)&&
                R7SameDeferredGraph(graph,R7CaptureDeferredClearGraph(device,before,false,nullptr,nullptr,false,true))&&producing(serial)&&
                stockRaster.Verify(device,sameOwner,true)&&producing(serial)){
                auto& lease=pair.sceneCopies[graph.deferredDepthOwner-1];
                lease.depthSerial=serial;
                graph.serial=serial;
                // This is a private deferred producer, never a shared
                // mono sampler receipt, even when only RT0 is bound.
                graph.deferredClear=deferred;graph.deferredFlags=flags;
                graph.deferredColor=color;graph.deferredZ=z;graph.deferredStencil=stencil;
                R7AuxiliaryFill=graph;
            }else retire();
            if(!stockRaster.Verify(device,sameOwner,true)&&sameOwner())dirty=FrameStereoIncomplete;
            return true;
        }
        template<class Clear>
        HRESULT R7ExecuteAuxiliaryClear(IDirect3DDevice9* device,DWORD count,
            const D3DRECT* rects,DWORD flags,Clear&& clear,
            HRESULT (*deferred)(IDirect3DDevice9*,DWORD,D3DCOLOR,float,DWORD)=nullptr,
            D3DCOLOR colorValue=0,float zValue=1.0f,DWORD stencilValue=0) noexcept
        {
            const auto generation=ExternalAtomicCandidates.generation;
            const auto epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            auto sameOwner=[&](){return generation==ExternalAtomicCandidates.generation&&
                epoch==PresentEpoch&&boundary==R7CandidateBoundarySerial;};
            const R7NativeAuxiliaryStamp nativeStamp{};
            auto& pair=ExternalAtomicCandidates;
            const bool wantsOwner=pair.device==device&&!InternalStereoPass&&epoch&&ExternalAtomicReplayEpoch==epoch;
            R7SceneTransferScope transfer(pair,wantsOwner);
            const bool ownedTransfer=transfer.Current();
            // A nested physical stock write must not publish an independent
            // receipt while another producer owns the same generation.
            if(wantsOwner&&!ownedTransfer)ExternalAtomicReplayEpoch=0;
            R7IndependentStockRaster stockRaster;
            stockRaster.Capture(device,sameOwner,transfer.Current());
            if(!sameOwner())return E_FAIL;
            if(stockRaster.CandidateEvidenceMissing()||!nativeStamp.Allowed()){
                ExternalAtomicReplayEpoch=0;
                auto* active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
                if(nativeStamp.NeedsPhysicalTicket()&&active&&active==nativeStamp.replay&&
                    active->key.Same(nativeStamp.key))active->failed=true;
            }
            auto checkDisjoint=[&](){
                if(!sameOwner()||ExternalAtomicReplayEpoch!=epoch)return;
                const bool disjoint=R7CandidateDisjointOffscreenRaster(device,ownedTransfer);
                if(sameOwner()&&!disjoint)ExternalAtomicReplayEpoch=0;
            };
            const bool color=(flags&D3DCLEAR_TARGET)!=0;
            const auto previousGraph=R7AuxiliaryFill.Current()?R7AuxiliaryFill:R7AuxiliaryFillProof{};
            const bool graphEligible=deferred&&!count&&!rects&&flags&&
                !(flags&~(D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL));
            const bool standaloneDepth=!color&&(flags&D3DCLEAR_ZBUFFER);
            auto graph=graphEligible?R7CaptureDeferredClearGraph(device,0,false,nullptr,nullptr,standaloneDepth,ownedTransfer):R7AuxiliaryFillProof{};
            if(graph.deferredDepthOwner||
                (graph.Current()&&!graph.deferredGraphDepth&&(flags&(D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL))))graph={};
            auto proof=color?R7CaptureAuxiliaryClear(device,count,rects,flags,ownedTransfer):R7AuxiliaryFill;
            if(color&&!proof.Current()&&!count&&!rects&&
                !(flags&~(D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL)))
                proof=R7CaptureIndependentMrt(device,ownedTransfer);
            if(!color&&!R7AuxiliaryBoundCurrent(device,proof,ownedTransfer))proof={};
            proof.deferredClear=nullptr;
            // Getters can reenter the renderer. Recheck physical isolation
            // before the stock write, even if full coverage was declined.
            if(!sameOwner())return E_FAIL;
            checkDisjoint();
            if(!sameOwner())return E_FAIL;
            IDirect3DSurface9* clearedDepth=nullptr;
            const bool depthWrite=(flags&(D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL))!=0;
            if(depthWrite){
                proof.depth=nullptr;proof.depthFlags=0;
                if(!count&&!rects&&proof.Current()){
                    R7CaptureAuxiliaryDepthClear(device,proof,flags,clearedDepth);
                    // Depth provenance queries follow the earlier disjoint
                    // admission. If they reenter a main/private output, revoke
                    // the candidate BEFORE the original physical Clear, even
                    // if the driver restores the offscreen graph on return.
                    checkDisjoint();
                }
            }
            if(!sameOwner())return E_FAIL;
            const bool admitted=proof.Current()&&nativeStamp.Allowed();
            if(!nativeStamp.Allowed())ExternalAtomicReplayEpoch=0;
            R7InvalidateSealedContent();
            const auto serial=R7AuxiliaryContentSerial;
            if(admitted)proof.serial=serial;
            if(!stockRaster.Verify(device,sameOwner)){
                if(sameOwner()){
                    ExternalAtomicReplayEpoch=0;
                    auto* active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
                    if(nativeStamp.NeedsPhysicalTicket()&&active&&active==nativeStamp.replay&&
                        active->key.Same(nativeStamp.key))active->failed=true;
                    R7InvalidateSealedContent();
                }
                return E_FAIL;
            }
            const HRESULT hr=clear();
            if(!sameOwner())return hr;
            if(!stockRaster.Verify(device,sameOwner,true))return hr;
            const bool postDisjoint=nativeStamp.Allowed()&&R7CandidateDisjointOffscreenRaster(device,ownedTransfer)&&
                nativeStamp.Allowed();
            if(!sameOwner())return hr;
            if(!postDisjoint)ExternalAtomicReplayEpoch=0;
            if(R7AuxiliaryContentSerial!=serial){
                ExternalAtomicCandidates.ClearSharedSamples();
                // The outer physical write may follow a nested receipt.
                ++R7AuxiliaryContentSerial;
                return hr;
            }
            if(admitted&&SUCCEEDED(hr)&&proof.Current()){
                if(clearedDepth){
                    IDirect3DSurface9* afterDepth=nullptr;
                    if(R7CaptureAuxiliaryDepthClear(device,proof,flags,afterDepth)&&afterDepth==clearedDepth){
                        proof.depth=afterDepth;proof.depthFlags=flags&(D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL);
                    }
                }
                if(color){
                    const auto after=proof.independentSlots?R7CaptureIndependentMrt(device,ownedTransfer):
                        R7CaptureAuxiliaryClear(device,count,rects,flags,ownedTransfer);
                    if(after.id==proof.id&&proof.Current()&&after.Current()&&
                        (!proof.independentSlots||R7SameIndependentMrt(proof,after))&&
                        stockRaster.Verify(device,sameOwner,true)&&proof.Current()){
                        proof.samplerIndependent=true;
                        // No inferred depth: record only the same full physical
                        // Clear with a matching retained depth (or no depth).
                        if(!proof.independentSlots&&deferred&&!(flags&~(D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL))&&
                            ((!TrackedDepthStencil&&!depthWrite)||
                             (proof.depth&&proof.depth==TrackedDepthStencil&&
                              (proof.depthFlags&D3DCLEAR_ZBUFFER)))){
                            proof.deferredClear=deferred;proof.deferredFlags=flags;
                            proof.deferredColor=colorValue;proof.deferredZ=zValue;
                            proof.deferredStencil=stencilValue;
                        }
                        R7AuxiliaryFill=proof;
                    }
                }else if(R7AuxiliaryBoundCurrent(device,proof,ownedTransfer)&&stockRaster.Verify(device,sameOwner,true)&&proof.Current())R7AuxiliaryFill=proof;
            }
            if(graph.deferredGraphSlots&&SUCCEEDED(hr)&&graph.serial+1==serial&&
                generation==ExternalAtomicCandidates.generation&&epoch==PresentEpoch&&
                boundary==R7CandidateBoundarySerial&&serial==R7AuxiliaryContentSerial){
                graph.serial=serial;
                if(graph.Current()&&R7SameDeferredGraph(graph,R7CaptureDeferredClearGraph(device,0,false,nullptr,nullptr,
                    graph.deferredStandalonePrimary,ownedTransfer))&&graph.Current()&&
                    stockRaster.Verify(device,sameOwner,true)&&graph.Current())
                    R7PublishDeferredClearGraph(graph,previousGraph,deferred,flags,colorValue,zValue,stencilValue);
            }
            if(generation==ExternalAtomicCandidates.generation&&epoch==PresentEpoch&&
                boundary==R7CandidateBoundarySerial){
                if(!nativeStamp.Allowed())ExternalAtomicReplayEpoch=0;
                if(serial!=R7AuxiliaryContentSerial)R7InvalidateSealedContent();
            }
            stockRaster.Verify(device,sameOwner,true);
            return hr;
        }
        // Carry only receipts that were current before a physically verified
        // bind. Non-discard private/stock depth is re-proved on raster use.
        // No raster/copy/clear is admitted between the two serial checks.
        struct R7SceneBindingProof {
            IDirect3DDevice9* device;
            std::uint64_t generation,epoch,boundary,serial;
            bool ownedTransfer=false;
            bool Current(std::uint64_t expected) const noexcept {
                const auto& pair=ExternalAtomicCandidates;
                return device==pair.device&&generation==pair.generation&&epoch&&
                    epoch==PresentEpoch&&epoch==ExternalAtomicReplayEpoch&&
                    boundary==R7CandidateBoundarySerial&&expected==R7AuxiliaryContentSerial&&
                    !InternalStereoPass&&pair.sceneTransferInFlight==ownedTransfer;
            }
            bool HasDepth() const noexcept {
                if(!Current(serial))return false;
                for(const auto& c:ExternalAtomicCandidates.sceneCopies)
                    if(c.depthSerial&&c.depthSerial==serial&&c.epoch==epoch&&c.boundary==boundary&&
                        c.stock&&c.mirror&&c.stockDepth&&c.mirrorDepth)return true;
                return false;
            }
            bool Matches(IDirect3DSurface9* rt,IDirect3DSurface9* depth,std::uint64_t expected) const noexcept {
                const auto& pair=ExternalAtomicCandidates;
                const UINT slots=pair.simultaneousTargets;
                if(!rt||!slots||slots>4||!Current(expected))return false;
                for(const auto& c:pair.sceneCopies)
                    if(rt==c.mirror||rt==c.mirrorDepth||(depth&&(depth==c.mirror||depth==c.mirrorDepth)))return false;
                for(unsigned eye=0;eye<2;++eye)
                    if(rt==pair.eyes[eye].color||rt==pair.eyes[eye].depth||
                        (depth&&(depth==pair.eyes[eye].color||depth==pair.eyes[eye].depth)))return false;
                IDirect3DSurface9* actual=nullptr;
                bool ok=SUCCEEDED(device->GetRenderTarget(0,&actual))&&actual==rt&&Current(expected);
                ReleaseCom(actual);
                for(UINT slot=1;ok&&Current(expected)&&slot<slots;++slot){
                    const auto hr=device->GetRenderTarget(slot,&actual);
                    ok=!actual&&(SUCCEEDED(hr)||hr==D3DERR_NOTFOUND);
                    ReleaseCom(actual);
                }
                if(!ok||!Current(expected))return false;
                const auto hr=device->GetDepthStencilSurface(&actual);
                ok=depth?(SUCCEEDED(hr)&&actual==depth):(!actual&&hr==D3DERR_NOTFOUND);
                ReleaseCom(actual);
                return ok&&Current(expected);
            }
            // A bind in a retained pass must prove the whole physical
            // graph, including empty slots. All attached colors must be
            // already-owned by the same eye as the single depth lease,
            // or fresh tagged color targets that have not yet been drawn.
            // This carries DEPTH only, never certifies fresh color pixels.
            // The next raster must still seed each fresh target by Clear.
            bool CaptureMrt(IDirect3DSurface9* rt,IDirect3DSurface9* depth,
                std::uint64_t expected,IDirect3DSurface9* (&colors)[4]) const noexcept {
                const auto& pair=ExternalAtomicCandidates;
                const UINT slots=pair.simultaneousTargets;
                if(!rt||!depth||slots<2||slots>4||!Current(expected))return false;
                constexpr unsigned count=sizeof(pair.sceneCopies)/sizeof(pair.sceneCopies[0]);
                unsigned primary=count;
                for(unsigned j=0;j<count;++j){
                    const auto& c=pair.sceneCopies[j];
                    if(c.stock&&c.mirror&&c.stockDepth==depth&&c.mirrorDepth&&c.depthSerial==serial&&
                        c.epoch==epoch&&c.boundary==boundary){
                        // A standalone color placeholder is a legal retained
                        // Z owner, never an initialized MRT color source.
                        if(primary!=count||bool(c.stockTexture)!=bool(c.mirrorTexture)||
                            (c.colorValid&&!c.stockTexture))return false;
                        primary=j;
                    }
                }
                if(primary==count)return false;
                for(UINT slot=0;slot<slots;++slot){
                    if(!Current(expected))return false;
                    IDirect3DSurface9* actual=nullptr;
                    const auto hr=device->GetRenderTarget(slot,&actual);
                    bool ok=Current(expected)&&(slot?(SUCCEEDED(hr)||(hr==D3DERR_NOTFOUND&&!actual)):
                        (SUCCEEDED(hr)&&actual==rt));
                    if(ok&&actual){
                        unsigned found=count;
                        for(unsigned j=0;j<count;++j){
                            const auto& c=pair.sceneCopies[j];
                            if(actual==c.mirror||actual==c.stockDepth||actual==c.mirrorDepth)ok=false;
                            if(actual!=c.stock)continue;
                            if(!c.mirror||bool(c.stockTexture)!=bool(c.mirrorTexture)||
                                (c.colorValid&&!c.stockTexture)||c.boundary!=boundary){ok=false;continue;}
                            if(c.epoch!=epoch)continue;
                            if(j%2!=primary%2&&slot&&!pair.sceneCopies[primary].colorValid&&
                                c.colorValid&&c.stockTexture&&c.mirrorTexture){
                                // Binding a previous eye's physical color
                                // changes no pixels. It is pending overwrite,
                                // not a same-eye color receipt. The raster
                                // owner admits it only with full color Clear.
                                auto id=c.id;IDirect3DTexture9* parent=nullptr;
                                const auto expectedParent=c.stockTexture;
                                ok=ok&&Current(expected)&&R7SceneTextureProof(actual,id,&parent)&&
                                    parent==expectedParent&&Current(expected);
                                ReleaseCom(parent);ok=ok&&Current(expected);
                                continue;
                            }
                            if(found!=count||j%2!=primary%2)ok=false;
                            // The original depth-only placeholder may be
                            // observed before an RT0 transition, never as a
                            // secondary output or unrelated uninitialized RT.
                            if(!c.colorValid&&(slot||j!=primary))ok=false;
                            found=j;
                        }
                        if(found<count&&ok&&!pair.sceneCopies[found].colorValid){
                            // Depth-only owner cannot be mixed with MRT.
                            // Observe its physical zero-write state even if
                            // a normal bind will replace the primary next.
                            DWORD mask=~0u;
                            const auto& c=pair.sceneCopies[found];
                            ok=Current(expected)&&SUCCEEDED(device->GetRenderState(D3DRS_COLORWRITEENABLE,&mask))&&
                                !mask&&Current(expected);
                            IDirect3DTexture9* parent=nullptr;auto id=c.id;
                            ok=ok&&(c.stockTexture?R7SceneTextureProof(actual,id,&parent):
                                R7SceneStandaloneProof(device,actual,c.id))&&Current(expected)&&parent==c.stockTexture;
                            ReleaseCom(parent);ok=ok&&Current(expected);
                        }
                        if(slot&&actual&&colors[0]==pair.sceneCopies[primary].stock&&
                            !pair.sceneCopies[primary].colorValid)ok=false;
                        if(found==count&&ok){
                            std::uint64_t id=0;
                            IDirect3DTexture9* parent=nullptr;
                            D3DSURFACE_DESC desc{};
                            ok=Current(expected)&&R7SceneTextureProof(actual,id,&parent)&&parent&&
                                Current(expected)&&SUCCEEDED(actual->GetDesc(&desc))&&Current(expected)&&
                                desc.Width&&desc.Height&&desc.Usage==D3DUSAGE_RENDERTARGET&&
                                desc.Pool==D3DPOOL_DEFAULT&&desc.MultiSampleType==D3DMULTISAMPLE_NONE&&
                                !desc.MultiSampleQuality;
                            ReleaseCom(parent);
                            ok=ok&&Current(expected);
                        }
                        for(UINT n=0;n<slot;++n)if(actual==colors[n])ok=false;
                        for(unsigned eye=0;eye<2;++eye)
                            if(actual==pair.eyes[eye].color||actual==pair.eyes[eye].depth||
                                actual==pair.provenLiveColor[eye]||actual==pair.provenLiveDepth[eye])ok=false;
                    }
                    colors[slot]=actual;
                    ReleaseCom(actual);
                    if(!ok||!Current(expected))return false;
                }
                if(!Current(expected))return false;
                IDirect3DSurface9* actual=nullptr;
                const auto hr=device->GetDepthStencilSurface(&actual);
                const bool ok=SUCCEEDED(hr)&&actual==depth&&Current(expected);
                ReleaseCom(actual);
                return ok&&Current(expected);
            }
            bool MatchesMrt(IDirect3DSurface9* rt,IDirect3DSurface9* depth,
                std::uint64_t expected,IDirect3DSurface9* const (&colors)[4]) const noexcept {
                IDirect3DSurface9* actual[4]{};
                if(!CaptureMrt(rt,depth,expected,actual))return false;
                for(unsigned slot=0;slot<4;++slot)if(actual[slot]!=colors[slot])return false;
                return Current(expected);
            }
            void Carry(std::uint64_t after) const noexcept {
                if(!Current(after))return;
                for(auto& c:ExternalAtomicCandidates.sceneCopies)
                    if(c.depthSerial&&c.depthSerial==serial&&c.epoch==epoch&&c.boundary==boundary&&
                        c.stock&&c.mirror&&c.stockDepth&&c.mirrorDepth)c.depthSerial=after;
            }
        };
        // A normal stock bind may rejoin a raw detachment only by naming
        // the exact physically established attachment. The normal hook
        // alone updates tracked references after its real bind succeeds.
        bool R7RawIndependentHandoffEligible(IDirect3DDevice9* device,UINT slot,
            IDirect3DSurface9* requested) noexcept
        {
            using namespace OutRunVR::DinoSidecar;
            const auto& proof=R7AuxiliaryFill;
            const auto& pair=ExternalAtomicCandidates;
            const auto* active=ActiveNativeVehicleStockReplay;
            if(InternalStereoPass||!IsGameDevice(device)||pair.device!=device||
                !proof.Current()||!proof.awaitingUnbind||proof.rawFirstIndependent||
                !proof.independentSlots||proof.independentSlots>4||!active||
                active!=proof.rawIndependentOwner||!active->key.Same(proof.rawIndependentKey)||
                pair.sceneTransferInFlight||R7CandidateResetInFlight||R7VehicleStageInFlight||
                ActiveExternalStereoMesh||FrameStereoIncomplete||FrameRightDrawFailed||
                active->openRasterTicket||!active->AuxiliaryOwner()||
                OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire)||
                ActiveOcclusionQueries.load(std::memory_order_acquire))return false;
            const R7NativeAuxiliaryStamp native{};
            if(!native.NeedsPhysicalTicket()||!native.Allowed()||native.replay!=active||
                !native.key.Same(proof.rawIndependentKey))return false;
            bool secondaryBound=false;
            for(UINT n=1;n<proof.independentSlots;++n)secondaryBound|=proof.independentColors[n]!=nullptr;
            // Both raw shadows may be outstanding on the same exact native
            // graph. Normal owners may reconcile either in either order,
            // never introduce a different attachment while either is pending.
            const bool rtShadowExact=TrackedRenderTarget==(proof.rawIndependentRtShadow?
                proof.rawIndependentRtShadow:proof.independentColors[0]);
            const bool zShadowExact=(!proof.rawIndependentDepthShadowPending&&!proof.independentDepth)||
                TrackedDepthStencil==(proof.rawIndependentDepthShadowPending?
                    proof.rawIndependentDepthShadow:proof.independentDepth);
            if(proof.rawIndependentRtShadow||proof.rawIndependentDepthShadowPending){
                if(proof.independentReplacement||!rtShadowExact||!zShadowExact||
                    (proof.independentDepth&&!proof.rawIndependentDepthAdopted))return false;
                return (proof.rawIndependentRtShadow&&slot==0&&requested==proof.independentColors[0])||
                    (proof.rawIndependentDepthShadowPending&&slot==4&&requested==proof.independentDepth);
            }
            const bool freshDepth=slot==4&&requested&&requested!=proof.independentDepth&&
                ((!proof.independentDepth&&!TrackedDepthStencil)||
                 (proof.rawIndependentDepthAdopted&&proof.independentDepth==TrackedDepthStencil))&&
                !proof.independentReplacement&&TrackedRenderTarget==proof.independentColors[0];
            const bool detachAdoptedDepth=slot==4&&!requested&&proof.rawIndependentDepthAdopted&&
                proof.independentDepth&&proof.independentDepth==TrackedDepthStencil;
            if(freshDepth||detachAdoptedDepth)return true;
            // Normal secondary binds may add, replace, remove or reconcile
            // the exact physical slot while the adopted Z is retained.
            if(slot>0&&slot<proof.independentSlots&&!proof.independentReplacement&&
                proof.rawIndependentDepthAdopted&&proof.independentDepth&&rtShadowExact&&zShadowExact)
                return true;
            const bool freshPrimary=slot==0&&requested&&requested!=TrackedRenderTarget&&
                requested!=pair.provenLiveColor[0]&&requested!=pair.provenLiveColor[1]&&
                requested!=BackBuffer&&requested!=RightEyeSurface&&
                !proof.independentReplacement&&
                ((!proof.independentDepth&&!TrackedDepthStencil)||
                 (proof.rawIndependentDepthAdopted&&proof.independentDepth==TrackedDepthStencil))&&
                TrackedRenderTarget==proof.independentColors[0];
            // Pending outputs have no pixel receipt. Only edit the depthless
            // auxiliary graph or reconcile its physically detached Z; never
            // switch to main or restore main Z until a full Clear succeeds.
            if(!proof.samplerIndependent){
                if(freshPrimary)return true;
                if(proof.independentReplacement||proof.independentDepth||
                    TrackedRenderTarget!=proof.independentColors[0])return false;
                if(slot>0&&slot<proof.independentSlots)
                    return requested!=proof.independentColors[slot];
                return freshPrimary||(slot==4&&!requested&&TrackedDepthStencil);
            }
            // A reconciled depthless native graph has the same exact
            // owner for normal and raw detaches. Use the retained physical
            // transaction, not generic offscreen admission, for both.
            const bool reconciledDepthless=!proof.independentDepth&&!TrackedDepthStencil&&
                rtShadowExact&&zShadowExact;
            if(slot>0&&slot<proof.independentSlots)
                return (!requested&&((reconciledDepthless&&proof.independentColors[slot])||proof.independentReplacement||
                    (!proof.independentDepth&&TrackedDepthStencil&&proof.independentColors[slot])))||
                    (requested&&requested!=proof.independentColors[slot]&&!proof.independentReplacement&&
                     !proof.independentDepth&&TrackedRenderTarget==proof.independentColors[0]);
            if(slot==0){
                if(freshPrimary)return true;
                if(requested!=pair.provenLiveColor[0]||requested!=BackBuffer||requested==TrackedRenderTarget)
                    return false;
                if(proof.independentReplacement)
                    // With live secondary outputs, reconcile Z before
                    // adopting the main RT shadow. No main raster yet.
                    return requested==proof.independentReplacement&&
                        (!secondaryBound||(!proof.independentDepth&&!TrackedDepthStencil));
                // Normal SetRT0 can be the actual early physical switch,
                // not merely a no-op following a raw SetRT0. Keep the
                // mixed graph until every secondary output has detached.
                return reconciledDepthless&&TrackedRenderTarget==proof.independentColors[0];
            }
            if(slot!=4)return false;
            // Normal Z can reconcile a raw detached null Z, or restore the
            // exact retained LEFT scene Z after the terminal RT0 switch.
            return (requested==proof.independentDepth&&requested!=TrackedDepthStencil&&
                    (!requested||requested==pair.provenLiveDepth[0]))||
                (!secondaryBound&&!proof.independentDepth&&proof.independentReplacement==pair.provenLiveColor[0]&&
                    requested&&requested==pair.provenLiveDepth[0]&&R7RetainedMainDepthPair());
        }
        // The raw producer owns an exact physical graph, not the game's
        // tracked RT/Z references. Only its still-current native owner can
        // carry a non-writing detach. Upper/private eye binds never acquire
        // this permission merely by setting InternalStereoPass.
        template<class Bind>
        bool R7TryRawIndependentDetach(IDirect3DDevice9* device,UINT slot,
            IDirect3DSurface9* requested,Bind& bind,HRESULT& hr,
            R7IndependentStockRaster* externalWitness=nullptr) noexcept
        {
            using namespace OutRunVR::DinoSidecar;
            auto& pair=ExternalAtomicCandidates;
            auto proof=R7AuxiliaryFill;
            const auto* active=ActiveNativeVehicleStockReplay;
            const bool rawStock=InternalStereoPass;
            const bool handoff=!rawStock&&R7RawIndependentHandoffEligible(device,slot,requested);
            if((!rawStock&&!handoff)||!IsGameDevice(device)||pair.device!=device||
                R7CandidateResetInFlight||R7VehicleStageInFlight||pair.sceneTransferInFlight||
                ActiveExternalStereoMesh||FrameStereoIncomplete||FrameRightDrawFailed||
                !proof.Current()||!proof.awaitingUnbind||proof.rawFirstIndependent||
                !proof.independentSlots||proof.independentSlots>4||
                !active||active!=proof.rawIndependentOwner||!active->key.Same(proof.rawIndependentKey)||
                active->openRasterTicket||OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire)||
                ActiveOcclusionQueries.load(std::memory_order_acquire))return false;
            const R7NativeAuxiliaryStamp native{};
            if(!native.NeedsPhysicalTicket()||!native.Allowed()||
                native.replay!=active||!native.key.Same(proof.rawIndependentKey))return false;
            const bool depthBind=slot==4;
            if(!depthBind&&slot>=proof.independentSlots)return false;
            auto* const primary=proof.independentColors[0]?proof.independentColors[0]:proof.independentReplacement;
            if(!primary)return false;
            auto* old=depthBind?proof.independentDepth:(slot?proof.independentColors[slot]:primary);
            const bool terminal=proof.independentReplacement!=nullptr;
            const bool pending=!proof.samplerIndependent;
            const bool rtPending=proof.rawIndependentRtShadow!=nullptr;
            const bool zPending=proof.rawIndependentDepthShadowPending;
            const bool rtShadowExact=TrackedRenderTarget==(rtPending?proof.rawIndependentRtShadow:primary);
            const bool zShadowExact=(!zPending&&!proof.independentDepth)||
                TrackedDepthStencil==(zPending?proof.rawIndependentDepthShadow:proof.independentDepth);
            const bool reconcileRt=rtPending&&handoff&&!depthBind&&!slot&&
                requested==primary&&rtShadowExact&&zShadowExact;
            const bool reconcileZ=zPending&&handoff&&depthBind&&requested==old&&
                rtShadowExact&&zShadowExact;
            const bool replaceDepth=depthBind&&requested&&old&&requested!=old&&
                proof.rawIndependentDepthAdopted&&old==TrackedDepthStencil;
            const bool freshDepth=depthBind&&requested&&!terminal&&!zPending&&rtShadowExact&&
                ((!old&&!TrackedDepthStencil)||replaceDepth);
            const bool cancelDepth=depthBind&&!requested&&old&&proof.rawIndependentDepthAdopted&&
                !terminal&&rtShadowExact&&zShadowExact;
            // A null physical Z can still have a non-null normal shadow.
            // It is comparison-only until the outer owner reconciles it.
            const bool detachedZShadow=zPending&&!proof.independentDepth&&zShadowExact;
            const bool freshPrimary=!depthBind&&!slot&&requested&&requested!=old&&!terminal&&!rtPending&&
                rtShadowExact&&((!proof.independentDepth&&(!zPending||detachedZShadow))||
                 (proof.rawIndependentDepthAdopted&&proof.independentDepth&&zShadowExact))&&
                requested!=pair.provenLiveColor[0]&&requested!=pair.provenLiveColor[1]&&
                requested!=BackBuffer&&requested!=RightEyeSurface;
            // A complementary raw attachment may extend the exact pending
            // graph. Any other raw/normal transition must retire it.
            if((rtPending||zPending)&&!reconcileRt&&!reconcileZ&&
                !(rawStock&&rtShadowExact&&zShadowExact&&
                  ((rtPending&&!zPending&&freshDepth)||(zPending&&!rtPending&&freshPrimary)||cancelDepth)))return false;
            const bool retainedSecondary=!depthBind&&slot&&!terminal&&!rtPending&&!zPending&&
                rtShadowExact&&zShadowExact&&proof.rawIndependentDepthAdopted&&proof.independentDepth;
            // Pending is a physical graph, not a pixel receipt. Secondary
            // replacement and fresh RT0 need a full Clear; no main handoff.
            if(pending&&!reconcileRt&&!reconcileZ&&!freshDepth&&!cancelDepth&&!freshPrimary&&!retainedSecondary&&
                (terminal||proof.independentDepth||primary!=TrackedRenderTarget||
                (depthBind?requested!=nullptr:(!slot?!freshPrimary:requested==old))))return false;
            if(terminal&&!depthBind&&!slot&&!handoff)return false;
            bool secondaryBound=false;
            for(UINT n=1;n<proof.independentSlots;++n)secondaryBound|=proof.independentColors[n]!=nullptr;
            // A depth transition may remove Z, keep the same attachment, or
            // adopt a newly proven retained Z on the same native graph. In particular, a live/private Z never inherits
            // the old initialized INTZ/stencil receipt.
            const bool restoreMainZ=depthBind&&terminal&&!secondaryBound&&!old&&requested&&
                ((primary==pair.provenLiveColor[0]&&requested==pair.provenLiveDepth[0])||
                 (rawStock&&primary==pair.provenLiveColor[1]&&requested==pair.provenLiveDepth[1]))&&
                R7RetainedMainDepthPair();
            if(depthBind&&requested&&requested!=old&&!restoreMainZ&&!freshDepth)return false;
            // Any newly attached color (including replacement) is only a
            // binding witness. The detached old color is not credited by
            // this replacement transaction, even if it was initialized.
            const bool addColor=freshPrimary||(!depthBind&&slot&&requested&&requested!=old&&
                ((!terminal&&!proof.independentDepth&&primary==TrackedRenderTarget)||retainedSecondary));
            if(!depthBind&&slot&&requested&&requested!=old&&!addColor)return false;
            if(!depthBind&&!slot&&requested!=old&&!freshPrimary){
                // A raw stock owner may switch RT0 before detaching the
                // remaining MRTs, but only after Z is gone. This mixed graph
                // is detach-only: it cannot earn another raster receipt.
                if(!requested||proof.independentDepth||
                    (requested!=pair.provenLiveColor[0]&&requested!=pair.provenLiveColor[1])||
                    (secondaryBound&&!rawStock&&TrackedDepthStencil))return false;
            }
            if(!depthBind&&requested==proof.independentDepth&&requested)return false;
            const auto generation=pair.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            const auto writer=OutRunVR::InternalWvp::Serial();
            auto* const shadowRt=TrackedRenderTarget;
            auto* const shadowZ=TrackedDepthStencil;
            R7SceneTransferScope reservation(pair);
            auto sameOwner=[&](){return pair.device==device&&pair.generation==generation&&
                PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary;};
            auto current=[&](std::uint64_t serial){return sameOwner()&&reservation.Current()&&
                InternalStereoPass==rawStock&&!ActiveExternalStereoMesh&&!R7CandidateResetInFlight&&!R7VehicleStageInFlight&&
                TrackedRenderTarget==shadowRt&&TrackedDepthStencil==shadowZ&&
                ExternalAtomicReplayEpoch==epoch&&R7AuxiliaryContentSerial==serial&&
                OutRunVR::InternalWvp::Serial()==writer&&native.Allowed()&&sameOwner()&&
                reservation.Current()&&ExternalAtomicReplayEpoch==epoch&&R7AuxiliaryContentSerial==serial;};
            auto retire=[&](){
                if(!sameOwner())return;
                pair.ClearSharedSamples();R7InvalidateSealedContent();ExternalAtomicReplayEpoch=0;
                auto* r=ActiveNativeVehicleStockReplay;
                if(r&&r==native.replay&&r->key.Same(native.key))r->failed=true;
            };
            const auto before=R7AuxiliaryContentSerial;
            R7IndependentStockRaster localWitness;
            auto& witness=handoff&&externalWitness?*externalWitness:localWitness;
            witness.Capture(device,sameOwner,true,true,primary,proof.independentDepth);
            if(!sameOwner()){hr=E_FAIL;return true;}
            if(witness.CandidateEvidenceMissing()||!current(before)){
                if(handoff)retire();
                return false;
            }
            auto decline=[&](){
                if(!sameOwner()||!witness.Verify(device,sameOwner)){
                    retire();hr=E_FAIL;return true;
                }
                if(handoff)retire();
                return false;
            };
            if(!R7IndependentMrtMatches(device,proof,proof.independentDepth,4,nullptr,true,rawStock)||
                !current(before))return decline();
            std::uint64_t addedId=0,depthId=0;
            D3DFORMAT adoptedFormat{};
            bool depthCaptured=false;
            // A retained adopted Z is still part of the graph across color
            // replacement/reconciliation, including pending initialization.
            const bool carryDepth=!depthBind&&proof.independentDepth&&proof.rawIndependentDepthAdopted&&
                (freshPrimary||reconcileRt||retainedSecondary);
            auto depthExact=[&](std::uint64_t serial){
                if(!freshDepth&&!(reconcileZ&&old)&&!cancelDepth&&!carryDepth)return true;
                auto* z=carryDepth?proof.independentDepth:freshDepth?requested:old;
                if(!current(serial)||!z)return false;
                for(const auto& c:pair.sceneCopies)
                    if(z==c.stock||z==c.mirror||z==c.stockDepth||z==c.mirrorDepth)return false;
                for(UINT n=0;n<proof.independentSlots;++n)if(z==proof.independentColors[n])return false;
                D3DSURFACE_DESC desc{},color{};std::uint64_t id=0;
                const bool exact=R7AuxiliaryDepthIdentity(device,proof,z,desc,true,&id)&&current(serial)&&
                    SUCCEEDED(proof.surface->GetDesc(&color))&&current(serial)&&desc.Width&&desc.Height&&
                    desc.Width==color.Width&&desc.Height==color.Height&&
                    desc.MultiSampleType==color.MultiSampleType&&desc.MultiSampleQuality==color.MultiSampleQuality&&
                    (freshDepth?((!replaceDepth||!id||id!=proof.independentDepthTextureId)&&
                        (!depthCaptured||(id==depthId&&desc.Format==adoptedFormat))):
                        (id==proof.independentDepthTextureId&&desc.Format==proof.rawIndependentDepthFormat));
                if(id)for(UINT n=0;n<proof.independentSlots;++n)
                    if(id==proof.independentIds[n])return false;
                if(exact&&freshDepth){depthCaptured=true;depthId=id;adoptedFormat=desc.Format;}
                return exact&&current(serial);
            };
            auto replacedDepthExact=[&](std::uint64_t serial){
                if(!replaceDepth)return true;
                D3DSURFACE_DESC desc{};std::uint64_t id=0;
                return current(serial)&&R7AuxiliaryDepthIdentity(device,proof,old,desc,true,&id)&&
                    id==proof.independentDepthTextureId&&desc.Format==proof.rawIndependentDepthFormat&&current(serial);
            };
            const auto replacedId=addColor?proof.independentIds[slot]:0;
            D3DSURFACE_DESC baseDesc{};
            if(addColor&&(!current(before)||FAILED(primary->GetDesc(&baseDesc))||
                !current(before)||!baseDesc.Width||!baseDesc.Height))return decline();
            auto addedExact=[&](std::uint64_t serial){
                if(!addColor)return true;
                if(!current(serial))return false;
                for(unsigned eye=0;eye<2;++eye)
                    if(requested==pair.provenLiveColor[eye]||requested==pair.provenLiveDepth[eye]||
                        requested==pair.eyes[eye].color||requested==pair.eyes[eye].depth)return false;
                for(const auto& c:pair.sceneCopies)
                    if(requested==c.stock||requested==c.mirror||requested==c.stockDepth||requested==c.mirrorDepth)return false;
                for(UINT n=0;n<proof.independentSlots;++n)
                    if(n!=slot&&(requested==proof.independentColors[n]||
                        (addedId&&addedId==proof.independentIds[n])))return false;
                IDirect3DTexture9* parent=nullptr;IDirect3DDevice9* owner=nullptr;
                D3DSURFACE_DESC desc{};
                bool exact=R7SceneTextureProof(requested,addedId,&parent)&&parent&&addedId&&addedId!=replacedId&&current(serial)&&
                    SUCCEEDED(parent->GetDevice(&owner))&&owner==device&&current(serial)&&
                    SUCCEEDED(requested->GetDesc(&desc))&&current(serial)&&
                    desc.Width&&desc.Height&&desc.Width==baseDesc.Width&&desc.Height==baseDesc.Height&&
                    desc.Usage==D3DUSAGE_RENDERTARGET&&
                    desc.Pool==D3DPOOL_DEFAULT&&desc.MultiSampleType==D3DMULTISAMPLE_NONE&&!desc.MultiSampleQuality;
                if(proof.independentDepthTextureId&&addedId==proof.independentDepthTextureId)exact=false;
                for(UINT n=0;n<proof.independentSlots;++n)
                    if(n!=slot&&addedId==proof.independentIds[n])exact=false;
                ReleaseCom(owner);ReleaseCom(parent);
                return exact&&current(serial);
            };
            if(!addedExact(before)||!depthExact(before)||!replacedDepthExact(before)){
                // Provenance getters can reenter and change stock RT/Z.
                // Do not fall through to another physical bind on a dirty
                // or successor graph, even when the new texture is invalid.
                if(!sameOwner()||!witness.Verify(device,sameOwner)){
                    retire();hr=E_FAIL;return true;
                }
                retire();return false;
            }
            // Keep the exact detached color alive across SetRT and every
            // subsequent getter. No stale pointer dereference after Release.
            IDirect3DSurface9* retained=nullptr;
            IDirect3DTexture9* detachedParent=nullptr; // exact identity, no dereference
            const bool detachColor=!depthBind&&(!terminal||slot)&&old&&old!=requested;
            const auto detachedId=detachColor?proof.independentIds[slot]:0;
            if(detachColor){
                retained=old;retained->AddRef();
                std::uint64_t actualId=detachedId;
                IDirect3DTexture9* parent=nullptr;
                const bool exact=current(before)&&R7SceneTextureProof(retained,actualId,&parent)&&
                    parent&&actualId==detachedId&&current(before);
                detachedParent=parent;
                ReleaseCom(parent);
                if(!exact||!current(before)){ReleaseCom(retained);return decline();}
            }
            if(cancelDepth||replaceDepth){retained=old;retained->AddRef();}
            if(proof.independentDepth&&proof.depthFlags){
                IDirect3DSurface9* depth=nullptr;std::uint64_t id=0;
                if(!R7CaptureAuxiliaryDepthClear(device,proof,proof.depthFlags,depth,true,&id,false)||
                    depth!=proof.independentDepth||id!=proof.independentDepthTextureId||!current(before)){
                    ReleaseCom(retained);return decline();
                }
            }
            if(!witness.Verify(device,sameOwner)||!current(before)||!replacedDepthExact(before)||
                !depthExact(before)||!witness.Verify(device,sameOwner)||!current(before)){
                ReleaseCom(retained);return decline();
            }
            if(addColor){
                R7ForgetSharedSurface(device,requested);
                if(old)R7ForgetSharedSurface(device,old);
            }
            R7InvalidateSealedContent();
            const auto serial=R7AuxiliaryContentSerial;
            proof.serial=serial;
            if(!current(serial)){ReleaseCom(retained);retire();hr=E_FAIL;return true;}
            hr=bind(); // The real stock binding executes exactly once.
            if(!sameOwner()){ReleaseCom(retained);return true;}
            // Even a same-pointer SetRT0 may reset viewport/scissor.
            const bool rt0Changed=SUCCEEDED(hr)&&!depthBind&&!slot;
            if(SUCCEEDED(hr)){
                if(depthBind)witness.depth=requested;
                else witness.colors[slot]=requested;
            }
            // A failed SetRT/SetZ may still mutate the physical device.
            // Verify the original graph on HRESULT failure and the requested
            // graph on success, even if optional candidate ownership expired.
            const bool stockOk=witness.Verify(device,sameOwner,true,rt0Changed);
            bool ok=SUCCEEDED(hr)&&stockOk&&current(serial);
            bool geometryKnown=!rt0Changed;
            // SetRT0 may reset viewport/scissor. Anchor their NEW physical
            // values before any further COM provenance or detach publication.
            if(rt0Changed&&stockOk&&sameOwner()){
                const auto readSerial=R7AuxiliaryContentSerial;
                const auto readWriter=OutRunVR::InternalWvp::Serial();
                auto stable=[&](){return sameOwner()&&R7AuxiliaryContentSerial==readSerial&&
                    OutRunVR::InternalWvp::Serial()==readWriter;};
                geometryKnown=SUCCEEDED(device->GetViewport(&witness.viewport))&&stable()&&
                    SUCCEEDED(device->GetScissorRect(&witness.scissor))&&stable();
                ok=ok&&geometryKnown&&current(serial);
            }
            auto* expectedDepth=depthBind?requested:proof.independentDepth;
            if(addColor&&ok){
                proof.independentColors[slot]=requested;proof.independentIds[slot]=addedId;
                if(!slot){
                    proof.surface=requested;proof.id=addedId;
                    proof.rawIndependentRtShadow=rawStock?shadowRt:nullptr;
                    proof.rawIndependentPrimaryReplaced=true;
                }
                proof.samplerIndependent=false; // full graph Clear required before any raster or detach credit
                proof.depth=nullptr;proof.depthFlags=0; // binding identity remains; old pixel credit does not
                proof.deferredClear=nullptr;proof.deferredGraphSlots=0;
            }
            if(ok)ok=addedExact(serial)&&depthExact(serial)&&R7IndependentMrtMatches(device,proof,expectedDepth,depthBind?4:slot,
                depthBind?nullptr:requested,true,rawStock)&&current(serial);
            if(ok&&retained&&!cancelDepth&&!replaceDepth){
                std::uint64_t id=detachedId;
                IDirect3DTexture9* parent=nullptr;
                ok=R7SceneTextureProof(retained,id,&parent)&&parent&&parent==detachedParent&&id==detachedId&&
                    current(serial)&&R7AuxiliaryUnbound(device,retained)&&current(serial);
                ReleaseCom(parent);
            }
            // The full MRT/Z graph above already proves detachment; the
            // color-only auxiliary eligibility test cannot validate Z.
            if(ok&&cancelDepth)ok=current(serial)&&depthExact(serial);
            if(ok&&replaceDepth)ok=replacedDepthExact(serial);
            auto* publication=handoff&&externalWitness?externalWitness->normalPublication:nullptr;
            if(ok&&publication&&detachColor&&!addColor&&!pending){
                publication->held=retained;retained=nullptr;
                publication->parent=detachedParent;
            }
            ReleaseCom(retained);
            // A final COM release can reenter even after a failed bind.
            // Never certify dirty stock state; a successor frame is not ours.
            const bool releasedStock=sameOwner()&&witness.Verify(device,sameOwner,true,!geometryKnown);
            if(ok)ok=releasedStock&&current(serial)&&addedExact(serial)&&
                (cancelDepth||depthExact(serial))&&
                R7IndependentMrtMatches(device,proof,expectedDepth,depthBind?4:slot,
                    depthBind?nullptr:requested,true,rawStock)&&current(serial)&&
                witness.Verify(device,sameOwner,true)&&current(serial)&&
                witness.VerifyGeometryAfterCom(device,[&](){return current(serial);});
            if(!ok){retire();return true;}
            if(depthBind){
                proof.independentDepth=requested;
                if(old!=requested){
                    proof.depth=nullptr;proof.depthFlags=0;proof.independentDepthTextureId=0;
                    proof.rawIndependentDepthAdopted=false;proof.rawIndependentDepthShadowPending=false;
                    proof.rawIndependentDepthFormat={};proof.rawIndependentDepthShadow=nullptr;
                }
                if(freshDepth){
                    proof.rawIndependentDepthAdopted=true;
                    proof.rawIndependentDepthShadowPending=rawStock;
                    proof.rawIndependentDepthShadow=rawStock?shadowZ:nullptr;
                    proof.rawIndependentDepthFormat=adoptedFormat;proof.independentDepthTextureId=depthId;
                    proof.samplerIndependent=false;proof.deferredClear=nullptr;proof.deferredGraphSlots=0;
                }else if(cancelDepth&&rawStock){
                    // The raw owner removed the retained Z, but cannot update
                    // the normal tracked reference. Never dereference the
                    // old shadow or carry its depth/stencil pixel receipt.
                    // An untracked raw adoption cancelled back to null needs
                    // no redundant reconciliation.
                    proof.rawIndependentDepthShadowPending=shadowZ!=nullptr;
                    proof.rawIndependentDepthShadow=shadowZ;
                }else if(reconcileZ){proof.rawIndependentDepthShadowPending=false;proof.rawIndependentDepthShadow=nullptr;}
            }else if(reconcileRt){
                proof.rawIndependentRtShadow=nullptr;
            }else if(detachColor&&!addColor){
                // No raw depth texture is ever published as a shared color.
                if(!pending){
                    R7AuxiliaryFillProof published{detachedId,epoch,generation,boundary,serial,false,true};
                    published.surface=old;
                    if(publication){
                        publication->device=device;publication->receipt=published;publication->native=native;
                        publication->shadowRt=slot?shadowRt:requested;publication->shadowZ=shadowZ;
                        publication->slot=slot;publication->shadowMrt=requested!=nullptr;
                    }else R7PublishSharedSamplerProof(published);
                }
                proof.independentColors[slot]=nullptr;proof.independentIds[slot]=0;
                if(!slot)proof.independentReplacement=requested;
            }
            // Keep the remaining bound graph for the next raw detach.
            // The raw helper does not update game-tracked references; the
            // normal hook owns that handoff. No additional native raster
            // receipt and no replayed SetRT/SetZ.
            bool remaining=false;
            for(UINT n=0;n<proof.independentSlots;++n)remaining|=proof.independentColors[n]!=nullptr;
            // A terminal graph is a handoff witness only, not a bound
            // color producer. Keep it until the next verified normal bind
            // or raster invalidates the content serial.
            // Post-seed attachment transitions have their own provenance.
            // Never extend the first-graph normal raster permission to a new graph.
            proof.firstIndependentOrigin=false;proof.firstIndependentColorRetained=false;proof.firstIndependentDepthParent=nullptr;
            R7AuxiliaryFill=(remaining||proof.independentReplacement)?proof:R7AuxiliaryFillProof{};
            if(publication&&publication->receipt.id)publication->graph=R7AuxiliaryFill;
            return true;
        }
        template<class Current>
        bool R7FinishNormalNativeColorPublication(IDirect3DDevice9* device,
            R7NormalNativeColorPublication& publication,const R7IndependentStockRaster& witness,Current owner) noexcept
        {
            if(!publication.receipt.id)return true;
            auto& pair=ExternalAtomicCandidates;
            R7SceneTransferScope reservation(pair);
            auto current=[&](){
                const auto* active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
                return owner()&&publication.device==device&&pair.device==device&&reservation.Current()&&
                    publication.receipt.Current()&&publication.graph.Current()&&!InternalStereoPass&&
                    !R7CandidateResetInFlight&&!R7VehicleStageInFlight&&!OutRunVR::DinoSidecar::ActiveExternalStereoMesh&&
                    !FrameStereoIncomplete&&!FrameRightDrawFailed&&active&&active==publication.native.replay&&
                    !active->openRasterTicket&&active->AuxiliaryOwner()&&
                    TrackedRenderTarget==publication.shadowRt&&TrackedDepthStencil==publication.shadowZ&&
                    (!publication.slot||AuxRenderTargetActive[publication.slot-1]==publication.shadowMrt)&&
                    publication.native.Allowed()&&owner()&&reservation.Current()&&publication.receipt.Current();
            };
            auto graphExact=[&](){
                return current()&&R7IndependentMrtMatches(device,publication.graph,publication.graph.independentDepth,
                    4,nullptr,true)&&current()&&witness.Verify(device,current,true)&&
                    witness.VerifyGeometryAfterCom(device,current);
            };
            if(!publication.held||publication.held!=publication.receipt.surface||!graphExact())return false;
            auto id=publication.receipt.id;
            IDirect3DTexture9* parent=nullptr;IDirect3DDevice9* parentDevice=nullptr;
            const bool exact=R7SceneTextureProof(publication.held,id,&parent)&&parent&&parent==publication.parent&&
                id==publication.receipt.id&&current()&&SUCCEEDED(parent->GetDevice(&parentDevice))&&
                parentDevice==device&&current()&&R7AuxiliaryUnbound(device,publication.held)&&current();
            ReleaseCom(parentDevice);ReleaseCom(parent);
            std::uint64_t afterId=0;
            const bool tag=exact&&current()&&R7ReadAuxiliaryCreation(publication.held,afterId)&&afterId==id&&current();
            ReleaseCom(publication.held);
            if(!tag||!graphExact())return false;
            R7PublishSharedSamplerProof(publication.receipt);
            publication.receipt={}; // ownership transferred, destructor must not retire it
            return true;
        }
        // Exact raw native Z detach and subsequent normal shadow handoff.
        // This is not a raster receipt: only the existing INTZ owner may
        // survive, and no other raw attachment transition is admitted.
        // The first raw graph carries only a color-domain binding witness.
        // Define the selector after the complete scene sampler proof.
        template<class Current>
        unsigned R7FirstRawSceneColorDomain(IDirect3DDevice9*,UINT,
            IDirect3DSurface9* const*,IDirect3DSurface9* const*,unsigned,Current) noexcept;
        struct R7RawSceneDepthHandoff {
            IDirect3DDevice9* device=nullptr;
            IDirect3DSurface9* rt=nullptr,*stockDepth=nullptr; // comparison only
            std::uint64_t generation=0,epoch=0,boundary=0,serial=0;
            unsigned sceneIndex=~0u;
            const OutRunVR::DinoSidecar::NativeVehicleStockReplay* replay=nullptr;
            OutRunVR::DinoSidecar::IsolatedVehicleKey key{};
            unsigned group=0,entry=0,depth=0;
            IDirect3DSurface9* physicalColors[4]{},*shadowColors[4]{};
            std::uint64_t physicalIds[4]{};
            IDirect3DSurface9* shadowDepth=nullptr,*physicalDepth=nullptr;
            UINT slots=0;
            bool extended=false;
            // A newly attached physical INTZ is not a depth receipt. Freeze
            // the old detached lease serial until the new graph is seeded.
            std::uint64_t historicalSerial=0,freshDepthId=0;
            IDirect3DTexture9* freshDepthParent=nullptr; // comparison only
            D3DFORMAT freshDepthFormat{};
            // Binding-only first depth graph; the anchor is a color receipt, never a Z seed.
            bool firstFresh=false,firstIndependent=false,firstIndependentPrimaryChanged=false;
            bool firstIndependentColorRetained=false;
            bool firstIndependentInitialized=false; // exact non-writing bind, never a new pixel seed
            DWORD firstIndependentDepthFlags=0;
            bool firstIndependentExactNoop=false,firstIndependentGeometryCaptured=false;
            D3DVIEWPORT9 firstIndependentViewport{};RECT firstIndependentScissor{};
            std::uint64_t firstIndependentWriter=0;
            std::array<float,16> firstIndependentWvp{};
            bool freshStandaloneDepth=false; // creation-proven, never a sampler receipt
            bool FreshDepth() const noexcept {return freshDepthId||freshStandaloneDepth;}
            std::uint64_t firstColorId=0,firstColorSerial=0;
            bool SameFrame(IDirect3DDevice9* d) const noexcept {
                return device==d&&ExternalAtomicCandidates.device==d&&
                    generation==ExternalAtomicCandidates.generation&&epoch==PresentEpoch&&
                    boundary==R7CandidateBoundarySerial;
            }
            bool Current(IDirect3DDevice9* d) const noexcept {
                const auto* active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
                return SameFrame(d)&&epoch&&ExternalAtomicReplayEpoch==epoch&&
                    serial==R7AuxiliaryContentSerial&&active&&active==replay&&active->key.Same(key)&&
                    active->opened==group&&active->physicalEntries==entry&&active->physicalDepth==depth&&
                    !active->openRasterTicket&&active->AuxiliaryOwner()&&
                    TrackedRenderTarget==rt&&TrackedDepthStencil==shadowDepth;
            }
        } R7RawSceneDepthPending{};
        bool R7RawSceneDepthHandoffEligible(IDirect3DDevice9* device,IDirect3DSurface9* requested) noexcept {
            const auto& pending=R7RawSceneDepthPending;
            return !InternalStereoPass&&requested==pending.physicalDepth&&
                (requested!=pending.shadowDepth||pending.firstIndependent||(pending.firstFresh&&pending.FreshDepth()&&requested))&&pending.Current(device)&&
                !ExternalAtomicCandidates.sceneTransferInFlight&&!R7CandidateResetInFlight&&!R7VehicleStageInFlight&&
                !OutRunVR::DinoSidecar::ActiveExternalStereoMesh;
        }
        bool R7RetireRawSceneDepthLease(IDirect3DDevice9* device,const R7RawSceneDepthHandoff& pending) noexcept {
            auto& pair=ExternalAtomicCandidates;
            if(!pending.device||!pending.SameFrame(device)||(ExternalAtomicReplayEpoch&&ExternalAtomicReplayEpoch!=pending.epoch))return false;
            if(R7RawSceneDepthPending.SameFrame(device))R7RawSceneDepthPending={};
            // A prior failed witness can already have revoked the candidate
            // epoch. The unresolved native owner still must be failed and
            // no stale shared proof or main-depth stamp may survive.
            ExternalAtomicReplayEpoch=0;pair.ClearSharedSamples();R7InvalidateSealedContent();
            LastMainDepthClearStamp.Invalidate();
            RightDepthSynchronized=RightStencilSynchronized=false;
            auto* active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
            if(active&&active==pending.replay&&active->key.Same(pending.key))active->failed=true;
            return true;
        }
        bool R7RetirePendingRawSceneDepth(IDirect3DDevice9* device) noexcept {
            auto& pair=ExternalAtomicCandidates;
            if(!R7RawSceneDepthPending.device||!IsGameDevice(device)||pair.sceneTransferInFlight||
                R7CandidateResetInFlight||R7VehicleStageInFlight||OutRunVR::DinoSidecar::ActiveExternalStereoMesh)return false;
            const auto pending=R7RawSceneDepthPending;
            R7RawSceneDepthPending={};
            return R7RetireRawSceneDepthLease(device,pending);
        }
        // A tagged INTZ identity must survive its temporary parent lease.
        // Parent/level releases can reenter without advancing the content
        // serial. Keep the expected tag/parent immutable and reread the tag
        // after releasing all queried references.
        template<class Current>
        bool R7FirstTaggedDepthExact(IDirect3DDevice9* device,IDirect3DSurface9* depth,
            std::uint64_t id,IDirect3DTexture9* expected,Current current) noexcept
        {
            if(!depth||!id||!expected||!current())return false;
            // Hold the actual surface across the temporary parent releases,
            // including a raw attachment with no tracked shadow reference.
            depth->AddRef();
            auto* held=depth;
            bool ok=current();
            for(unsigned pass=0;pass<2&&ok;++pass){
                IDirect3DTexture9* parent=nullptr;D3DSURFACE_DESC desc{};
                auto actual=id;
                ok=current()&&R7DepthTextureStockProof(device,held,actual,&parent,desc)&&
                    actual==id&&parent==expected&&current();
                ReleaseCom(parent);
                DWORD bytes=static_cast<DWORD>(sizeof(actual));actual=0;
                ok=ok&&current()&&SUCCEEDED(held->GetPrivateData(R7AuxiliaryDepthTextureGuid,&actual,&bytes))&&
                    bytes==sizeof(actual)&&actual==id&&current();
            }
            ReleaseCom(held);
            return ok&&current();
        }
        // No eye can be inferred for a first independent graph. Require
        // empty scene registry and exact texture-backed outputs, with no
        // sampler feedback. The later independent raster still proves all
        // inputs and full Clear; these checks confer no pixel ownership.
        template<class Current>
        bool R7FirstIndependentBindingExact(IDirect3DDevice9* device,UINT slots,
            IDirect3DSurface9* const* colors,const std::uint64_t* ids,
            IDirect3DSurface9* depth,std::uint64_t depthId,IDirect3DTexture9* depthParent,Current current) noexcept
        {
            auto& pair=ExternalAtomicCandidates;
            if(!current()||!slots||slots>4||slots!=pair.simultaneousTargets||!colors[0])return false;
            auto noScene=[&](){
                for(const auto& c:pair.sceneCopies)
                    if(c.stock||c.mirror||c.stockDepth||c.mirrorDepth||c.stockTexture||c.mirrorTexture||
                        c.stockDepthTexture||c.mirrorDepthTexture)return false;
                return current();
            };
            if(!noScene())return false;
            IDirect3DTexture9* parents[4]{};
            IDirect3DSurface9* held[4]{};
            D3DSURFACE_DESC primary{};
            bool ok=true;
            for(UINT n=0;n<slots&&ok;++n){
                auto* rt=colors[n];
                if(!rt){ok=!ids[n];continue;}
                rt->AddRef();held[n]=rt;
                if(!noScene()){ok=false;break;}
                auto id=ids[n];IDirect3DDevice9* owner=nullptr;D3DSURFACE_DESC desc{};
                for(unsigned eye=0;eye<2;++eye)
                    if(rt==pair.provenLiveColor[eye]||rt==pair.provenLiveDepth[eye]||
                        rt==pair.eyes[eye].color||rt==pair.eyes[eye].depth)ok=false;
                for(UINT k=0;k<n;++k)if(rt==colors[k]||id==ids[k])ok=false;
                ok=ok&&id&&rt!=depth&&(!depthId||id!=depthId)&&noScene()&&
                    R7SceneTextureProof(rt,id,&parents[n])&&parents[n]&&parents[n]!=depthParent&&id==ids[n]&&current()&&
                    SUCCEEDED(parents[n]->GetDevice(&owner))&&owner==device&&current()&&
                    SUCCEEDED(rt->GetDesc(&desc))&&current()&&desc.Width&&desc.Height&&
                    desc.Usage==D3DUSAGE_RENDERTARGET&&desc.Pool==D3DPOOL_DEFAULT&&
                    desc.MultiSampleType==D3DMULTISAMPLE_NONE&&!desc.MultiSampleQuality;
                ReleaseCom(owner);
                if(!n)primary=desc;
                else ok=ok&&desc.Width==primary.Width&&desc.Height==primary.Height;
                for(UINT k=0;k<n;++k)if(parents[n]&&parents[n]==parents[k])ok=false;
                ok=ok&&noScene();
            }
            for(DWORD k=0;k<21&&ok;++k){
                IDirect3DBaseTexture9* texture=nullptr;
                ok=noScene()&&SUCCEEDED(device->GetTexture(k<16?k:D3DDMAPSAMPLER+k-16,&texture))&&current();
                if(texture){
                    if(texture==depthParent)ok=false;
                    for(UINT n=0;n<slots;++n)if(texture==parents[n])ok=false;
                }
                ReleaseCom(texture);ok=ok&&noScene();
            }
            for(auto& parent:parents)ReleaseCom(parent);
            // Tag reads and COM releases can synchronously mutate an earlier
            // binding. Recheck the exact creation identities before handoff.
            for(UINT n=0;n<slots&&ok;++n)if(colors[n]){
                std::uint64_t id=0;
                ok=noScene()&&R7ReadAuxiliaryCreation(held[n],id)&&id==ids[n]&&noScene();
            }
            for(auto& rt:held)ReleaseCom(rt);
            return ok&&noScene()&&(!depthId||
                R7FirstTaggedDepthExact(device,depth,depthId,depthParent,noScene))&&noScene();
        }
        // The real normal hook still has to adopt its COM shadow after the
        // physical bind helper returns. Keep the original native lease
        // until that final reference handoff and physical witness finish.
        // No late callback may leave a half-adopted graph publishable.
        struct R7RawSceneShadowCompletion {
            IDirect3DDevice9* device;
            R7RawSceneDepthHandoff initial{};
            bool adopted=false;
            R7AuxiliaryFillProof firstIndependentProof{};
            template<class Current>
            bool VerifyFreshDepth(Current owner) noexcept {
                if(!initial.FreshDepth()&&!initial.firstFresh)return true;
                auto& pair=ExternalAtomicCandidates;
                R7SceneTransferScope reservation(pair);
                const auto writer=OutRunVR::InternalWvp::Serial();
                auto current=[&](){
                    const auto* active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
                    return owner()&&initial.SameFrame(device)&&reservation.Current()&&
                        ExternalAtomicReplayEpoch==initial.epoch&&R7AuxiliaryContentSerial==initial.serial+1&&
                        OutRunVR::InternalWvp::Serial()==writer&&active&&active==initial.replay&&active->key.Same(initial.key)&&
                        active->opened==initial.group&&active->physicalEntries==initial.entry&&active->physicalDepth==initial.depth&&
                        !active->openRasterTicket&&active->AuxiliaryOwner();
                };
                if(!current())return false;
                auto id=initial.freshDepthId;
                IDirect3DTexture9* parent=nullptr;D3DSURFACE_DESC desc{};
                bool ok=!initial.FreshDepth()||(initial.freshDepthId&&R7DepthTextureStockProof(device,initial.physicalDepth,id,&parent,desc)&&
                    id==initial.freshDepthId&&parent==initial.freshDepthParent&&desc.Format==initial.freshDepthFormat&&current());
                if(initial.freshStandaloneDepth){
                    R7AuxiliaryFillProof binding{initial.physicalIds[0],initial.epoch,initial.generation,
                        initial.boundary,initial.serial+1,true,false};
                    binding.surface=initial.physicalColors[0];
                    D3DSURFACE_DESC color{};
                    ok=initial.firstIndependent&&!id&&!initial.freshDepthParent&&current()&&
                        R7AuxiliaryDepthIdentity(device,binding,initial.physicalDepth,desc)&&current()&&
                        desc.Format==initial.freshDepthFormat&&SUCCEEDED(binding.surface->GetDesc(&color))&&current()&&
                        desc.Width==color.Width&&desc.Height==color.Height&&
                        desc.MultiSampleType==color.MultiSampleType&&desc.MultiSampleQuality==color.MultiSampleQuality;
                }
                // Reentrant shadow COM handoff may alter an old opposite
                // eye allocation without touching the fresh tag itself.
                // Recheck the alias contract before acknowledging the bind.
                constexpr unsigned count=sizeof(pair.sceneCopies)/sizeof(pair.sceneCopies[0]);
                for(unsigned j=0;initial.freshDepthId&&j<count&&ok;++j){
                    const auto& c=pair.sceneCopies[j];
                    ok=initial.physicalDepth!=c.stock&&initial.physicalDepth!=c.mirror&&
                        initial.physicalDepth!=c.mirrorDepth&&parent!=c.stockTexture&&parent!=c.mirrorTexture&&
                        parent!=c.mirrorDepthTexture&&
                        (initial.physicalDepth==c.stockDepth?
                            !initial.firstFresh&&j%2!=initial.sceneIndex%2&&c.boundary==initial.boundary&&
                            c.depthSerial!=R7AuxiliaryContentSerial&&c.stockDepthTexture==parent&&
                            c.mirrorDepthTexture&&c.depthTextureId==id:
                            parent!=c.stockDepthTexture);
                }
                for(DWORD k=0;initial.freshDepthId&&k<21&&ok;++k){
                    IDirect3DBaseTexture9* texture=nullptr;
                    ok=current()&&SUCCEEDED(device->GetTexture(k<16?k:D3DDMAPSAMPLER+k-16,&texture))&&texture!=parent;
                    ReleaseCom(texture);ok=ok&&current();
                }
                ReleaseCom(parent);
                // COM shadow replacement can mutate a creation tag without
                // changing the pointer. Revalidate all first-graph color tags.
                for(UINT n=0;initial.firstFresh&&n<initial.slots&&ok;++n){
                    auto* color=initial.physicalColors[n];
                    if(!color)continue;
                    auto colorId=initial.physicalIds[n];IDirect3DTexture9* texture=nullptr;
                    IDirect3DDevice9* owner=nullptr;
                    const bool textured=current()&&R7SceneTextureProof(color,colorId,&texture)&&texture;
                    ok=textured?(colorId==initial.physicalIds[n]&&current()&&SUCCEEDED(texture->GetDevice(&owner))&&owner==device):
                        (!n&&current()&&R7SceneStandaloneProof(device,color,initial.physicalIds[n]));
                    ReleaseCom(owner);ReleaseCom(texture);ok=ok&&current();
                }
                if(initial.firstIndependent&&ok){
                    ok=R7FirstIndependentBindingExact(device,initial.slots,initial.physicalColors,initial.physicalIds,
                        initial.physicalDepth,initial.freshDepthId,initial.freshDepthParent,current)&&
                        R7VerifyAuxiliaryOutputGraph(device,initial.slots,initial.physicalColors,initial.physicalDepth,current);
                    if(ok&&!R7RawSceneDepthPending.device){
                        // The normal hook now owns the actual RT/Z shadows.
                        // Only the destructor may publish the binding witness,
                        // after the outer physical witness also succeeded.
                        ok=TrackedRenderTarget==initial.physicalColors[0]&&TrackedDepthStencil==initial.physicalDepth;
                        for(UINT n=1;n<initial.slots;++n)
                            ok=ok&&(AuxRenderTargetActive[n-1]==(initial.physicalColors[n]!=nullptr));
                        if(ok){
                            auto& p=firstIndependentProof;
                            p={initial.physicalIds[0],initial.epoch,initial.generation,initial.boundary,
                                initial.serial+1,true,false};
                            p.surface=initial.physicalColors[0];p.independentSlots=initial.slots;
                            for(UINT n=0;n<initial.slots;++n){
                                p.independentColors[n]=initial.physicalColors[n];p.independentIds[n]=initial.physicalIds[n];
                            }
                            p.independentDepth=initial.physicalDepth;p.independentDepthTextureId=initial.freshDepthId;
                            p.rawIndependentDepthAdopted=initial.physicalDepth!=nullptr;
                            p.rawIndependentDepthFormat=initial.freshDepthFormat;
                            p.rawIndependentOwner=initial.replay;p.rawIndependentKey=initial.key;
                            p.rawIndependentPrimaryReplaced=initial.firstIndependentPrimaryChanged;
                            p.rawFirstIndependent=true;p.firstIndependentOrigin=true;p.firstIndependentDepthParent=initial.freshDepthParent;
                            p.firstIndependentColorRetained=initial.firstIndependentColorRetained;
                            if(initial.firstIndependentInitialized){
                                p.rawFirstIndependent=false;p.samplerIndependent=true;
                            }
                            if(initial.firstIndependentInitialized||initial.firstIndependentDepthFlags){
                                p.depth=initial.physicalDepth;p.depthFlags=initial.firstIndependentDepthFlags;
                            }
                            p.firstIndependentGroup=initial.group;
                            p.firstIndependentEntry=initial.entry;p.firstIndependentDepth=initial.depth;
                        }
                    }
                }else if(initial.firstFresh&&ok){
                    if(initial.sceneIndex>=count)return false;
                    const auto& c=pair.sceneCopies[initial.sceneIndex];
                    ok=c.id==initial.firstColorId&&c.serial==initial.firstColorSerial&&
                        R7FirstRawSceneColorDomain(device,initial.slots,initial.physicalColors,
                            initial.physicalColors,initial.sceneIndex,current)==initial.sceneIndex;
                }
                return ok&&current();
            }
            // Final outer witness reads can themselves release the bound
            // depth surface. Do not publish a tagged first graph until its
            // exact creation/parent still survives that last stock read.
            template<class Current>
            bool VerifyFirstTaggedAfterWitness(Current owner,const R7IndependentStockRaster& witness) noexcept {
                if(!initial.firstIndependent||(!initial.freshDepthId&&!initial.firstIndependentInitialized&&
                    !initial.firstIndependentColorRetained&&!initial.firstIndependentDepthFlags))return true;
                const auto writer=witness.writer;
                auto& pair=ExternalAtomicCandidates;
                R7SceneTransferScope reservation(pair);
                auto current=[&](){
                    const auto* active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
                    return owner()&&initial.SameFrame(device)&&reservation.Current()&&
                        ExternalAtomicReplayEpoch==initial.epoch&&R7AuxiliaryContentSerial==initial.serial+1&&
                        OutRunVR::InternalWvp::Serial()==writer&&active&&active==initial.replay&&
                        active->key.Same(initial.key)&&active->opened==initial.group&&
                        active->physicalEntries==initial.entry&&active->physicalDepth==initial.depth&&
                        !active->openRasterTicket&&active->AuxiliaryOwner();
                };
                if(!current()||!R7VerifyAuxiliaryOutputGraph(device,initial.slots,initial.physicalColors,
                    initial.physicalDepth,current)||
                    ((initial.firstIndependentInitialized||initial.firstIndependentColorRetained||
                      initial.firstIndependentDepthFlags)&&!R7FirstIndependentBindingExact(device,initial.slots,
                        initial.physicalColors,initial.physicalIds,initial.physicalDepth,initial.freshDepthId,
                        initial.freshDepthParent,current))||
                    (initial.freshDepthId&&!R7FirstTaggedDepthExact(device,initial.physicalDepth,
                        initial.freshDepthId,initial.freshDepthParent,current)))return false;
                if(!initial.freshDepthId){
                    if(initial.physicalDepth){
                        R7AuxiliaryFillProof binding{initial.physicalIds[0],initial.epoch,initial.generation,
                            initial.boundary,initial.serial+1,true,false};
                        binding.surface=initial.physicalColors[0];
                        D3DSURFACE_DESC depth{},color{};
                        if(!initial.freshStandaloneDepth||!current()||
                            !R7AuxiliaryDepthIdentity(device,binding,initial.physicalDepth,depth)||!current()||
                            depth.Format!=initial.freshDepthFormat||
                            FAILED(binding.surface->GetDesc(&color))||!current()||
                            depth.Width!=color.Width||depth.Height!=color.Height||
                            depth.MultiSampleType!=color.MultiSampleType||depth.MultiSampleQuality!=color.MultiSampleQuality)return false;
                        std::uint64_t retained=1;
                        if(!R7ReadDepthRetention(initial.physicalDepth,retained)||retained||!current())return false;
                    }
                    return R7VerifyAuxiliaryOutputGraph(device,initial.slots,initial.physicalColors,
                        initial.physicalDepth,current)&&witness.VerifyGeometryAfterCom(device,current);
                }
                // Late parent release may introduce sampler feedback.
                for(DWORD k=0;k<21;++k){
                    IDirect3DBaseTexture9* sampled=nullptr;
                    const bool ok=current()&&SUCCEEDED(device->GetTexture(k<16?k:D3DDMAPSAMPLER+k-16,&sampled))&&
                        sampled!=initial.freshDepthParent;
                    ReleaseCom(sampled);
                    if(!ok||!current())return false;
                }
                return R7VerifyAuxiliaryOutputGraph(device,initial.slots,initial.physicalColors,
                    initial.physicalDepth,current)&&witness.VerifyGeometryAfterCom(device,current);
            }
            ~R7RawSceneShadowCompletion(){
                if(!initial.device||!initial.SameFrame(device))return;
                const auto* active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
                if(adopted&&ExternalAtomicReplayEpoch==initial.epoch&&R7AuxiliaryContentSerial==initial.serial+1&&
                    active&&active==initial.replay&&active->key.Same(initial.key)&&
                    active->opened==initial.group&&active->physicalEntries==initial.entry&&active->physicalDepth==initial.depth&&
                    !active->openRasterTicket&&active->AuxiliaryOwner()&&
                    (!R7RawSceneDepthPending.device||R7RawSceneDepthPending.Current(device))){
                    if(initial.firstIndependent&&!R7RawSceneDepthPending.device){
                        if(firstIndependentProof.Current()&&(firstIndependentProof.rawFirstIndependent||
                            (initial.firstIndependentInitialized&&firstIndependentProof.samplerIndependent)))
                            R7AuxiliaryFill=firstIndependentProof;
                        else R7RetireRawSceneDepthLease(device,initial);
                    }
                    return;
                }
                R7RetireRawSceneDepthLease(device,initial);
            }
        };
        template<class Copy,class Current>
        bool R7SceneRetainedDepthProof(IDirect3DDevice9*,const Copy&,Current,
            OutRunVR::DinoSidecar::NativeAuxiliaryAttachmentLayout&) noexcept;
        template<class Bind>
        bool R7TryRawSceneDepthDetach(IDirect3DDevice9* device,IDirect3DSurface9* requested,Bind& bind,
            HRESULT& hr,R7IndependentStockRaster* externalWitness=nullptr) noexcept
        {
            using namespace OutRunVR::DinoSidecar;
            auto& pair=ExternalAtomicCandidates;
            const bool raw=InternalStereoPass;
            const bool handoff=R7RawSceneDepthHandoffEligible(device,requested);
            if((!raw&&!handoff)||!IsGameDevice(device)||pair.device!=device||
                !ExternalAtomicReplayEpoch||ExternalAtomicReplayEpoch!=PresentEpoch||
                pair.sceneTransferInFlight||R7CandidateResetInFlight||R7VehicleStageInFlight||
                ActiveExternalStereoMesh||FrameStereoIncomplete||FrameRightDrawFailed||
                OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire)||
                ActiveOcclusionQueries.load(std::memory_order_acquire))return false;
            const R7NativeAuxiliaryStamp native{};
            if(!native.NeedsPhysicalTicket()||!native.Allowed()||!native.replay||native.replay->openRasterTicket||
                !native.replay->AuxiliaryOwner())return false;
            if(raw&&R7RawSceneDepthPending.device&&R7RawSceneDepthPending.SameFrame(device))return false;
            auto* const rt=TrackedRenderTarget;
            auto* const stockDepth=TrackedDepthStencil;
            constexpr unsigned count=sizeof(pair.sceneCopies)/sizeof(pair.sceneCopies[0]);
            const auto generation=pair.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            const auto before=R7AuxiliaryContentSerial,writer=OutRunVR::InternalWvp::Serial();
            unsigned ownerIndex=count,rtIndex=count;
            bool ambiguous=false,knownDepth=false;
            for(unsigned j=0;j<count;++j){
                const auto& c=pair.sceneCopies[j];
                knownDepth|=stockDepth&&(c.stockDepth==stockDepth);
                if(c.stockDepth==stockDepth&&stockDepth&&c.depthSerial==before&&c.epoch==epoch&&c.boundary==boundary){
                    if(ownerIndex!=count)ambiguous=true;
                    ownerIndex=j;
                }
                if(c.stock==rt&&rt&&c.mirror&&c.epoch==epoch&&c.boundary==boundary){
                    if(rtIndex!=count)ambiguous=true;
                    rtIndex=j;
                }
            }
            if(!knownDepth&&!handoff)return false;
            R7SceneTransferScope transfer(pair);
            auto sameOwner=[&](){return pair.device==device&&pair.generation==generation&&
                PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary;};
            auto current=[&](std::uint64_t serial){return sameOwner()&&transfer.Current()&&
                TrackedRenderTarget==rt&&TrackedDepthStencil==stockDepth&&InternalStereoPass==raw&&
                ExternalAtomicReplayEpoch==epoch&&R7AuxiliaryContentSerial==serial&&
                OutRunVR::InternalWvp::Serial()==writer&&native.Allowed()&&sameOwner()&&
                transfer.Current()&&ExternalAtomicReplayEpoch==epoch&&R7AuxiliaryContentSerial==serial;};
            auto retire=[&](){
                if(!sameOwner())return;
                R7RawSceneDepthPending={};pair.ClearSharedSamples();
                ExternalAtomicReplayEpoch=0;R7InvalidateSealedContent();
                auto* active=ActiveNativeVehicleStockReplay;
                if(active&&active==native.replay&&active->key.Same(native.key))active->failed=true;
            };
            auto decline=[&](){
                if(!sameOwner()){hr=E_FAIL;return true;}
                retire();return false; // ordinary physical bind still executes once
            };
            const bool rawNoop=raw&&requested&&requested==stockDepth;
            if((requested&&!rawNoop)||ambiguous||ownerIndex==count||rtIndex==count||ownerIndex%2!=rtIndex%2||
                (handoff&&R7RawSceneDepthPending.sceneIndex!=ownerIndex)||
                !current(before)||!pair.sceneCopies[ownerIndex].stockDepthTexture)return decline();
            const auto lease=pair.sceneCopies[ownerIndex];
            auto exact=[&](std::uint64_t serial){const auto& c=pair.sceneCopies[ownerIndex];
                return current(serial)&&c.stock==lease.stock&&c.mirror==lease.mirror&&c.id==lease.id&&
                    c.epoch==epoch&&c.boundary==boundary&&c.depthSerial==before&&
                    c.stockDepth==stockDepth&&c.mirrorDepth==lease.mirrorDepth&&
                    c.stockDepthTexture==lease.stockDepthTexture&&c.mirrorDepthTexture==lease.mirrorDepthTexture&&
                    c.depthTextureId==lease.depthTextureId&&c.depthTextureEpoch==epoch;};
            R7IndependentStockRaster localWitness;
            auto& witness=externalWitness?*externalWitness:localWitness;
            witness.Capture(device,sameOwner,true,true,rt,raw?stockDepth:nullptr);
            if(!sameOwner()){hr=E_FAIL;return true;}
            bool graph=witness.captured&&exact(before)&&witness.slots==pair.simultaneousTargets;
            std::uint64_t ids[4]{pair.sceneCopies[rtIndex].id};
            // A sparse secondary may survive a depth detach only if it is
            // an initialized, exact same-eye color owner. A fresh binding
            // alone never grants a secondary pixel receipt.
            auto secondaryExact=[&](std::uint64_t serial,bool compare){
                for(UINT n=1;n<witness.slots;++n){
                    auto* rt=witness.colors[n];
                    if(!rt){if(compare&&ids[n])return false;continue;}
                    for(UINT k=0;k<n;++k)if(rt==witness.colors[k])return false;
                    unsigned index=count;
                    for(unsigned j=0;j<count;++j){
                        const auto& c=pair.sceneCopies[j];
                        if(rt==c.mirror||rt==c.stockDepth||rt==c.mirrorDepth)return false;
                        if(rt!=c.stock||c.epoch!=epoch||c.boundary!=boundary)continue;
                        if(index!=count||j%2!=ownerIndex%2||!c.colorValid||!c.stockTexture||!c.mirrorTexture)return false;
                        index=j;
                    }
                    if(index==count||!exact(serial))return false;
                    const auto c=pair.sceneCopies[index];
                    std::uint64_t id=c.id;
                    IDirect3DTexture9* parent=nullptr;IDirect3DDevice9* owner=nullptr;
                    D3DSURFACE_DESC desc{},primary{};
                    bool ok=R7SceneTextureProof(rt,id,&parent)&&parent==c.stockTexture&&parent&&exact(serial)&&
                        SUCCEEDED(parent->GetDevice(&owner))&&owner==device&&exact(serial)&&
                        SUCCEEDED(rt->GetDesc(&desc))&&exact(serial)&&SUCCEEDED(witness.colors[0]->GetDesc(&primary))&&
                        desc.Width==primary.Width&&desc.Height==primary.Height&&desc.MultiSampleType==primary.MultiSampleType&&
                        desc.MultiSampleQuality==primary.MultiSampleQuality&&desc.Usage==D3DUSAGE_RENDERTARGET&&
                        desc.Pool==D3DPOOL_DEFAULT&&desc.MultiSampleType==D3DMULTISAMPLE_NONE&&!desc.MultiSampleQuality;
                    ReleaseCom(owner);ReleaseCom(parent);
                    const auto& live=pair.sceneCopies[index];
                    if(!ok||!exact(serial)||live.stock!=c.stock||live.mirror!=c.mirror||live.id!=c.id||
                        live.stockTexture!=c.stockTexture||live.mirrorTexture!=c.mirrorTexture||
                        live.serial!=c.serial||live.epoch!=epoch||live.boundary!=boundary||!live.colorValid||
                        (compare&&ids[n]!=id))return false;
                    for(UINT k=0;k<n;++k)if(ids[k]==id)return false;
                    if(!compare)ids[n]=id;
                }
                return exact(serial);
            };
            graph=graph&&secondaryExact(before,false);
            NativeAuxiliaryAttachmentLayout layout{};
            auto initial=[&](){return exact(before);};
            graph=graph&&R7SceneRetainedDepthProof(device,pair.sceneCopies[ownerIndex],initial,layout)&&initial()&&
                witness.Verify(device,sameOwner)&&initial();
            if(!graph)return decline();
            const auto serial=++R7AuxiliaryContentSerial;
            if(!exact(serial)){retire();if(!sameOwner()){hr=E_FAIL;return true;}return false;}
            hr=bind();
            if(!sameOwner())return true;
            if(SUCCEEDED(hr))witness.depth=requested;
            const bool physical=witness.Verify(device,sameOwner,true);
            NativeAuxiliaryAttachmentLayout after{};
            auto final=[&](){return exact(serial);};
            if(!physical||FAILED(hr)||!final()||
                !R7SceneRetainedDepthProof(device,pair.sceneCopies[ownerIndex],final,after)||
                !layout.Same(after)||!secondaryExact(serial,true)||!final()||!witness.Verify(device,sameOwner,true)||!final()){
                retire();return true;
            }
            pair.sceneCopies[ownerIndex].depthSerial=serial;
            if(raw&&!rawNoop){
                R7RawSceneDepthPending={device,rt,stockDepth,generation,epoch,boundary,serial,ownerIndex,
                    native.replay,native.key,native.group,native.entry,native.depth};
                auto& pending=R7RawSceneDepthPending;
                pending.slots=witness.slots;pending.shadowDepth=stockDepth;
                for(UINT n=0;n<witness.slots;++n){
                    pending.physicalColors[n]=pending.shadowColors[n]=witness.colors[n];
                    pending.physicalIds[n]=ids[n];
                    if(n&&witness.colors[n])pending.extended=true;
                }
            }else R7RawSceneDepthPending={};
            return true;
        }
        bool R7RawSceneTargetHandoffEligible(IDirect3DDevice9* device,UINT slot,
            IDirect3DSurface9* requested) noexcept
        {
            const auto& p=R7RawSceneDepthPending;
            return !InternalStereoPass&&(!p.physicalDepth||p.FreshDepth())&&slot<p.slots&&slot<4&&p.Current(device)&&p.extended&&
                p.physicalColors[slot]==requested&&(p.shadowColors[slot]!=requested||p.firstFresh)&&
                !ExternalAtomicCandidates.sceneTransferInFlight&&!R7CandidateResetInFlight&&!R7VehicleStageInFlight&&
                !OutRunVR::DinoSidecar::ActiveExternalStereoMesh;
        }
        bool R7FirstIndependentTaggedReplacement(UINT slot,IDirect3DSurface9* requested) noexcept
        {
            const auto& p=R7AuxiliaryFill;
            return slot==4&&requested&&requested!=p.independentDepth&&p.Current()&&
                p.firstIndependentOrigin&&p.samplerIndependent&&p.independentDepth&&
                p.independentDepthTextureId&&p.firstIndependentDepthParent&&p.depth==p.independentDepth&&
                (p.depthFlags&D3DCLEAR_ZBUFFER)&&!p.independentReplacement&&
                !p.rawIndependentRtShadow&&!p.rawIndependentDepthShadowPending;
        }
        // Only an initialized, reconciled first graph may retain its color
        // and depth seed across a verified non-writing attachment bind.
        bool R7FirstIndependentSeededNoop(UINT slot,IDirect3DSurface9* requested) noexcept
        {
            const auto& p=R7AuxiliaryFill;
            return p.Current()&&p.firstIndependentOrigin&&p.samplerIndependent&&p.awaitingUnbind&&
                p.independentSlots&&p.independentSlots<=4&&!p.independentReplacement&&
                !p.rawIndependentRtShadow&&!p.rawIndependentDepthShadowPending&&
                (!p.independentDepth?(p.depth==nullptr&&!p.depthFlags):
                    (p.depth==p.independentDepth&&(p.depthFlags&D3DCLEAR_ZBUFFER)))&&
                (slot==4?requested==p.independentDepth:slot<p.independentSlots&&requested==p.independentColors[slot]);
        }
        // Partial initialization is not a full color/depth receipt. Carry
        // either retained color awaiting a new Z seed or initialized Z with
        // no color credit, but only across an exact same-output no-op.
        bool R7FirstIndependentPartialNoop(UINT slot,IDirect3DSurface9* requested) noexcept
        {
            const auto& p=R7AuxiliaryFill;
            return p.Current()&&p.firstIndependentOrigin&&p.rawFirstIndependent&&!p.samplerIndependent&&
                p.awaitingUnbind&&p.independentDepth&&p.independentSlots&&p.independentSlots<=4&&
                !p.independentReplacement&&!p.rawIndependentRtShadow&&!p.rawIndependentDepthShadowPending&&
                (p.firstIndependentColorRetained?(!p.depth&&!p.depthFlags):
                    (p.depth==p.independentDepth&&(p.depthFlags&D3DCLEAR_ZBUFFER)))&&
                (slot==4?requested==p.independentDepth:slot<p.independentSlots&&requested==p.independentColors[slot]);
        }
        // A depth-only seed can outlive a non-writing color replacement:
        // neither the old nor the new color has a pixel receipt. The
        // exact tagged Z or still-bound, non-discard standalone depth
        // must survive the physical bind and normal shadow reconciliation.
        bool R7FirstIndependentDepthOnlyColorChange(UINT slot,IDirect3DSurface9* requested) noexcept
        {
            const auto& p=R7AuxiliaryFill;
            return slot<4&&slot<p.independentSlots&&requested!=p.independentColors[slot]&&
                (slot||requested)&&!p.firstIndependentColorRetained&&p.rawIndependentDepthAdopted&&
                p.independentDepth==TrackedDepthStencil&&
                (p.independentDepthTextureId? p.firstIndependentDepthParent!=nullptr:
                    p.firstIndependentDepthParent==nullptr)&&R7FirstIndependentPartialNoop(4,p.independentDepth);
        }
        // A depthless initialized first graph retains only its color.
        // Detach an exact tagged or non-discard standalone Z; no depth
        // content follows. A new bound Z requires a full depth seed even
        // if it is the same physical allocation. No detached sampler credit.
        bool R7FirstIndependentSeededDepthTransition(UINT slot,IDirect3DSurface9* requested) noexcept
        {
            const auto& p=R7AuxiliaryFill;
            return slot==4&&requested!=p.independentDepth&&
                R7FirstIndependentSeededNoop(4,p.independentDepth)&&
                (p.independentDepth?(!requested&&p.rawIndependentDepthAdopted&&
                    p.independentDepth==TrackedDepthStencil&&
                    (p.independentDepthTextureId? p.firstIndependentDepthParent!=nullptr:
                        p.firstIndependentDepthParent==nullptr)):requested!=nullptr);
        }
        // A first graph can originate entirely through ordinary D3D9 binds.
        // This preflight has no driver reads and cannot mint pixel ownership.
        bool R7FirstNormalIndependentBindCandidate(IDirect3DDevice9* device,UINT slot,
            IDirect3DSurface9* requested) noexcept
        {
            using namespace OutRunVR::DinoSidecar;
            const auto& pair=ExternalAtomicCandidates;
            if(InternalStereoPass||!IsGameDevice(device)||pair.device!=device||
                !PresentEpoch||ExternalAtomicReplayEpoch!=PresentEpoch||R7RawSceneDepthPending.device||
                pair.sceneTransferInFlight||R7CandidateResetInFlight||R7VehicleStageInFlight||
                ActiveExternalStereoMesh||FrameStereoIncomplete||FrameRightDrawFailed||
                !ActiveNativeVehicleStockReplay||!ActiveNativeVehicleStockReplay->AuxiliaryOwner())return false;
            if(R7AuxiliaryFill.Current())return R7AuxiliaryFill.rawFirstIndependent||R7FirstIndependentTaggedReplacement(slot,requested)||
                R7FirstIndependentSeededNoop(slot,requested)||R7FirstIndependentSeededDepthTransition(slot,requested);
            if(!requested||TrackedDepthStencil||!TrackedRenderTarget||TargetIsBackBuffer()||
                (slot!=4&&slot>=pair.simultaneousTargets))return false;
            for(const auto& c:pair.sceneCopies)
                if(c.stock||c.mirror||c.stockDepth||c.mirrorDepth||c.stockTexture||c.mirrorTexture||
                    c.stockDepthTexture||c.mirrorDepthTexture)return false;
            return true;
        }
        // The detached INTZ lease is independent of the physical color graph.
        // A raw owner may change exact RT slots, but may not raster until its
        // normal shadow has rejoined. No binding publishes color pixels.
        template<class Bind>
        bool R7TryRawSceneDetachedGraphBind(IDirect3DDevice9* device,UINT slot,
            IDirect3DSurface9* requested,Bind& bind,HRESULT& hr,
            R7IndependentStockRaster* externalWitness=nullptr,R7RawSceneDepthHandoff* directCompletion=nullptr) noexcept
        {
            using namespace OutRunVR::DinoSidecar;
            auto& pair=ExternalAtomicCandidates;
            auto pending=R7RawSceneDepthPending;
            const bool raw=InternalStereoPass,zBind=slot==4;
            const auto native=R7NativeAuxiliaryStamp{};
            constexpr unsigned count=sizeof(pair.sceneCopies)/sizeof(pair.sceneCopies[0]);
            // After both shadows reconcile, either caller may resume only
            // the exact still-current depth lease on its original RT0. A raw
            // resume leaves a physical-Z witness until the normal hook
            // adopts it. Historical sampler receipts are never bound seeds.
            bool resume=false,freshAfterReconcile=false,reopened=false;
            // A fully reconciled first binding still owns no pixels. Reopen
            // only the exact entry's standalone, tagged INTZ or depthless graph for a raw
            // change; the next normal hook must adopt it again.
            const auto firstProof=R7AuxiliaryFill;
            const bool replaceSeeded=R7FirstIndependentTaggedReplacement(slot,requested);
            const bool seededNoop=R7FirstIndependentSeededNoop(slot,requested);
            const bool partialNoop=R7FirstIndependentPartialNoop(slot,requested);
            const bool depthOnlyColorChange=R7FirstIndependentDepthOnlyColorChange(slot,requested);
            const bool seededDepthTransition=R7FirstIndependentSeededDepthTransition(slot,requested);
            const bool detachSeeded=seededDepthTransition&&!requested;
            const bool attachSeeded=seededDepthTransition&&requested;
            if((raw||directCompletion)&&!pending.device&&firstProof.Current()&&
                ((firstProof.rawFirstIndependent&&!firstProof.samplerIndependent)||replaceSeeded||seededNoop||seededDepthTransition)&&
                !firstProof.independentReplacement&&
                firstProof.independentSlots&&firstProof.independentSlots<=4&&
                firstProof.independentSlots==pair.simultaneousTargets&&
                firstProof.surface==TrackedRenderTarget&&
                firstProof.independentDepth==TrackedDepthStencil&&native.replay&&
                native.replay==firstProof.rawIndependentOwner&&native.key.Same(firstProof.rawIndependentKey)&&
                native.group==firstProof.firstIndependentGroup&&native.entry==firstProof.firstIndependentEntry&&
                native.depth==firstProof.firstIndependentDepth&&native.NeedsPhysicalTicket()&&native.Allowed()&&
                (seededNoop||partialNoop||(zBind?(!raw||requested!=firstProof.independentDepth):
                    slot<firstProof.independentSlots&&(!raw||requested!=firstProof.independentColors[slot])))){
                reopened=true;
                pending={device,TrackedRenderTarget,nullptr,pair.generation,PresentEpoch,R7CandidateBoundarySerial,
                    R7AuxiliaryContentSerial,count,native.replay,native.key,native.group,native.entry,native.depth};
                pending.extended=pending.firstFresh=pending.firstIndependent=true;
                pending.firstIndependentPrimaryChanged=firstProof.rawIndependentPrimaryReplaced;
                pending.firstIndependentColorRetained=replaceSeeded||attachSeeded||firstProof.firstIndependentColorRetained;
                pending.firstIndependentInitialized=seededNoop;
                pending.firstIndependentDepthFlags=(seededNoop||partialNoop||depthOnlyColorChange)?firstProof.depthFlags:0;
                pending.firstIndependentExactNoop=seededNoop||partialNoop;
                pending.slots=firstProof.independentSlots;
                pending.shadowDepth=pending.physicalDepth=firstProof.independentDepth;
                pending.freshDepthId=firstProof.independentDepthTextureId;
                pending.freshDepthParent=firstProof.firstIndependentDepthParent;
                pending.freshStandaloneDepth=pending.physicalDepth&&!pending.freshDepthId;
                pending.freshDepthFormat=firstProof.rawIndependentDepthFormat;
                for(UINT n=0;n<pending.slots;++n){
                    pending.physicalColors[n]=pending.shadowColors[n]=firstProof.independentColors[n];
                    pending.physicalIds[n]=firstProof.independentIds[n];
                }
            }
            if(!pending.device&&(zBind||raw||directCompletion)&&requested&&!TrackedDepthStencil&&IsGameDevice(device)&&
                pair.device==device&&PresentEpoch&&ExternalAtomicReplayEpoch==PresentEpoch&&
                !pair.sceneTransferInFlight&&!R7CandidateResetInFlight&&!R7VehicleStageInFlight&&
                !ActiveExternalStereoMesh&&!FrameStereoIncomplete&&!FrameRightDrawFailed&&
                native.NeedsPhysicalTicket()&&native.Allowed()&&native.replay&&!native.replay->openRasterTicket&&
                native.replay->AuxiliaryOwner()&&!(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.rawIndependentOwner)){
                unsigned found=count,anchor=count,colorAnchor=count;
                bool ambiguous=false,ambiguousAnchor=false,knownDetached=false,anyScene=false;
                for(unsigned j=0;j<count;++j){
                    const auto& c=pair.sceneCopies[j];
                    anyScene|=c.stock||c.mirror||c.stockDepth||c.mirrorDepth||c.stockTexture||c.mirrorTexture||
                        c.stockDepthTexture||c.mirrorDepthTexture;
                    if(c.stock&&c.mirror&&c.stockTexture&&c.mirrorTexture&&c.colorValid&&c.id&&
                        c.epoch==PresentEpoch&&c.boundary==R7CandidateBoundarySerial){
                        colorAnchor=j;
                    }
                    knownDetached|=c.stockDepth==requested&&c.stockDepthTexture&&c.depthSerial&&
                        c.depthTextureEpoch==PresentEpoch&&c.boundary==R7CandidateBoundarySerial;
                    if(c.stockDepth&&c.stockDepthTexture&&c.depthSerial&&
                        c.depthSerial==R7AuxiliaryContentSerial&&c.epoch==PresentEpoch&&
                        c.depthTextureEpoch==PresentEpoch&&c.boundary==R7CandidateBoundarySerial){
                        if(anchor!=count)ambiguousAnchor=true;
                        anchor=j;
                    }
                    if(c.stockDepth==requested&&c.stockDepthTexture&&c.depthSerial&&
                        c.depthSerial==R7AuxiliaryContentSerial&&c.epoch==PresentEpoch&&
                        c.depthTextureEpoch==PresentEpoch&&c.boundary==R7CandidateBoundarySerial){
                        if(found!=count)ambiguous=true;
                        found=j;
                    }
                }
                // The next eye may reinitialize the same physical INTZ
                // after the prior eye consumed it. A different, current
                // detached anchor is required; an old same-eye receipt
                // still cannot be resumed or promoted to a bound seed.
                bool oppositeReset=knownDetached&&anchor!=count&&!ambiguousAnchor;
                for(unsigned j=0;j<count&&oppositeReset;++j){
                    const auto& c=pair.sceneCopies[j];
                    if(c.stockDepth==requested&&(j%2==anchor%2||c.depthSerial==R7AuxiliaryContentSerial||
                        c.boundary!=R7CandidateBoundarySerial))oppositeReset=false;
                }
                if(raw&&knownDetached&&found==count&&!oppositeReset){
                    ExternalAtomicReplayEpoch=0;pair.ClearSharedSamples();R7InvalidateSealedContent();
                    auto* active=ActiveNativeVehicleStockReplay;
                    if(active&&active==native.replay&&active->key.Same(native.key))active->failed=true;
                    return false;
                }
                if(zBind&&found!=count){
                    const auto& c=pair.sceneCopies[found];
                    if(ambiguous||c.stock!=TrackedRenderTarget||!c.stock){
                        ExternalAtomicReplayEpoch=0;pair.ClearSharedSamples();R7InvalidateSealedContent();
                        auto* active=ActiveNativeVehicleStockReplay;
                        if(active&&active==native.replay&&active->key.Same(native.key))active->failed=true;
                        return false;
                    }
                    pending={device,c.stock,requested,pair.generation,PresentEpoch,R7CandidateBoundarySerial,
                        R7AuxiliaryContentSerial,found,native.replay,native.key,native.group,native.entry,native.depth};
                    pending.slots=pair.simultaneousTargets;pending.extended=true;
                    pending.physicalColors[0]=pending.shadowColors[0]=c.stock;
                    pending.physicalIds[0]=c.id;
                    resume=true;
                }else if(raw&&zBind&&(!knownDetached||oppositeReset)&&anchor!=count&&!ambiguousAnchor&&TrackedRenderTarget&&!TargetIsBackBuffer()){
                    // The normal shadow may have adopted the detached RT/Z
                    // before the next raw bind. Reconstruct only a unique
                    // still-current detached lease; the actual sparse graph
                    // is captured below under the same transfer reservation.
                    const auto& c=pair.sceneCopies[anchor];
                    pending={device,TrackedRenderTarget,c.stockDepth,pair.generation,PresentEpoch,R7CandidateBoundarySerial,
                        R7AuxiliaryContentSerial,anchor,native.replay,native.key,native.group,native.entry,native.depth};
                    pending.slots=pair.simultaneousTargets;pending.extended=true;
                    pending.physicalColors[0]=pending.shadowColors[0]=TrackedRenderTarget;
                    freshAfterReconcile=true;
                }else if(raw&&!knownDetached&&anchor==count&&!ambiguousAnchor&&colorAnchor!=count&&
                    TrackedRenderTarget&&!TargetIsBackBuffer()&&(zBind||slot<pair.simultaneousTargets)){
                    // Both eyes can already own color. Select a domain only
                    // from actual sampled or bound same-eye color receipts;
                    // capture the stock graph under the native reservation.
                    const auto generation=pair.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial,
                        serial=R7AuxiliaryContentSerial,writer=OutRunVR::InternalWvp::Serial();
                    auto* const rt=TrackedRenderTarget;
                    R7SceneTransferScope selecting(pair);
                    auto owner=[&](){return pair.device==device&&pair.generation==generation&&
                        PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary;};
                    auto valid=[&](){return owner()&&selecting.Current()&&InternalStereoPass&&
                        TrackedRenderTarget==rt&&!TrackedDepthStencil&&ExternalAtomicReplayEpoch==epoch&&
                        R7AuxiliaryContentSerial==serial&&OutRunVR::InternalWvp::Serial()==writer&&
                        native.Allowed()&&owner()&&selecting.Current()&&ExternalAtomicReplayEpoch==epoch&&
                        R7AuxiliaryContentSerial==serial;};
                    R7IndependentStockRaster capture;
                    capture.Capture(device,owner,true,true,rt,nullptr);
                    IDirect3DSurface9* prospective[4]{};
                    bool exact=valid()&&capture.captured&&capture.slots==pair.simultaneousTargets;
                    for(UINT n=0;n<capture.slots&&exact;++n){
                        if(n&&bool(capture.colors[n])!=AuxRenderTargetActive[n-1])exact=false;
                        prospective[n]=capture.colors[n];
                    }
                    if(exact&&!zBind)prospective[slot]=requested;
                    const unsigned selected=exact?R7FirstRawSceneColorDomain(device,capture.slots,
                        capture.colors,prospective,count,valid):count;
                    if(!owner()){hr=E_FAIL;return true;}
                    const bool safe=capture.Verify(device,owner);
                    if(!safe||!owner()){hr=E_FAIL;return true;}
                    if(selected==count||!valid()){
                        if(owner()){
                            ExternalAtomicReplayEpoch=0;pair.ClearSharedSamples();R7InvalidateSealedContent();
                            auto* active=ActiveNativeVehicleStockReplay;
                            if(active&&active==native.replay&&active->key.Same(native.key))active->failed=true;
                        }
                        return false;
                    }
                    const auto& c=pair.sceneCopies[selected];
                    pending={device,rt,nullptr,generation,epoch,boundary,serial,
                        selected,native.replay,native.key,native.group,native.entry,native.depth};
                    pending.slots=pair.simultaneousTargets;pending.extended=true;pending.firstFresh=true;
                    pending.firstColorId=c.id;pending.firstColorSerial=c.serial;
                    pending.physicalColors[0]=pending.shadowColors[0]=rt;
                    freshAfterReconcile=true;
                }else if((raw||directCompletion)&&!anyScene&&!R7AuxiliaryFill.Current()&&TrackedRenderTarget&&!TargetIsBackBuffer()&&
                    (zBind||slot<pair.simultaneousTargets)){
                    // No scene-derived color evidence exists. Admit only an
                    // eye-independent, binding-only graph; no parity guessed.
                    pending={device,TrackedRenderTarget,nullptr,pair.generation,PresentEpoch,R7CandidateBoundarySerial,
                        R7AuxiliaryContentSerial,count,native.replay,native.key,native.group,native.entry,native.depth};
                    pending.slots=pair.simultaneousTargets;pending.extended=true;pending.firstFresh=true;
                    pending.firstIndependent=true;
                    pending.physicalColors[0]=pending.shadowColors[0]=TrackedRenderTarget;
                    freshAfterReconcile=true;
                }
            }
            const bool depthReconcile=zBind&&R7RawSceneDepthHandoffEligible(device,requested);
            const bool direct=!raw&&directCompletion&&(reopened||(freshAfterReconcile&&pending.firstIndependent));
            const bool reconcile=direct||resume||(zBind?depthReconcile:R7RawSceneTargetHandoffEligible(device,slot,requested));
            // Keep the original mono normal-null path. The extended graph
            // handles independently ordered RT/MRT and Z reconciliation.
            if((!raw&&!reconcile)||(zBind&&!raw&&!pending.extended)||
                !pending.Current(device)||!IsGameDevice(device)||!pending.slots||pending.slots>4||
                pending.slots!=pair.simultaneousTargets||(!zBind&&slot>=pending.slots)||
                pair.sceneTransferInFlight||R7CandidateResetInFlight||R7VehicleStageInFlight||
                ActiveExternalStereoMesh||FrameStereoIncomplete||FrameRightDrawFailed||
                OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire)||
                ActiveOcclusionQueries.load(std::memory_order_acquire))return false;
            if(pending.sceneIndex>=count&&!pending.firstIndependent)return false;
            const auto lease=pair.sceneCopies[pending.firstIndependent?0:pending.sceneIndex];
            if(!native.NeedsPhysicalTicket()||!native.Allowed()||native.replay!=pending.replay||
                native.replay->openRasterTicket||!native.replay->AuxiliaryOwner())return false;
            // Reattaching before the normal Z handoff is a cancellation of
            // the exact detach, not a new seed. Restrict it to the original
            // primary and no MRT or unreconciled color shadow.
            const bool adoptAttached=depthReconcile&&requested&&requested==pending.stockDepth;
            const bool reattach=!pending.firstFresh&&(resume||adoptAttached||(raw&&zBind&&!pending.physicalDepth&&requested&&requested==pending.stockDepth&&
                pending.shadowDepth==requested&&pending.physicalColors[0]==lease.stock&&
                pending.shadowColors[0]==lease.stock));
            // While a raw seeded no-op awaits the normal shadow, only the
            // same exact attachment graph can be reconciled. Never carry
            // initialized content through a different physical output.
            const bool initializedNoop=(pending.firstIndependentInitialized||pending.firstIndependentExactNoop)&&
                (zBind?requested==pending.physicalDepth:requested==pending.physicalColors[slot]);
            if((pending.firstIndependentInitialized||pending.firstIndependentExactNoop)&&!initializedNoop)return false;
            const bool firstDepthChange=(raw||direct)&&zBind&&pending.firstIndependent&&pending.FreshDepth()&&
                pending.physicalDepth&&requested!=pending.physicalDepth;
            const bool freshAttach=(raw||direct)&&zBind&&(!pending.physicalDepth||firstDepthChange)&&requested&&requested!=pending.stockDepth;
            const bool continuingDepthOnly=pending.firstIndependent&&!pending.firstIndependentInitialized&&
                pending.firstIndependentDepthFlags&&pending.physicalDepth&&
                ((pending.freshDepthId&&pending.freshDepthParent)||
                 (pending.freshStandaloneDepth&&!pending.freshDepthId&&!pending.freshDepthParent&&
                    pending.physicalDepth==pending.shadowDepth))&&
                !pending.firstIndependentColorRetained;
            const bool freshAdopt=(depthReconcile||direct||initializedNoop||continuingDepthOnly)&&
                (pending.FreshDepth()||pending.firstIndependent)&&requested==pending.physicalDepth;
            if(zBind&&requested&&!reattach&&!freshAttach&&!freshAdopt)return false;
            if(raw&&zBind&&!requested&&!firstDepthChange&&!initializedNoop)return false;
            // A first graph still owns no pixels after its Z is attached.
            // Permit raw RT/MRT changes only inside that exact pending
            // binding transaction. Retained depth leases keep the old rule.
            const bool firstRawColor=(raw||direct)&&!zBind&&pending.firstFresh&&pending.FreshDepth();
            if(pending.physicalDepth&&!adoptAttached&&!freshAdopt&&!firstDepthChange&&
                !(pending.FreshDepth()&&!raw&&!zBind&&reconcile)&&!firstRawColor)return false;
            if(!zBind&&!slot&&!requested)return false;
            if(reattach)for(UINT n=1;n<pending.slots;++n)
                if(pending.physicalColors[n]||pending.shadowColors[n])return false;
            const auto before=pending.serial,writer=OutRunVR::InternalWvp::Serial();
            R7SceneTransferScope reservation(pair);
            auto sameOwner=[&](){return pending.SameFrame(device);};
            auto current=[&](std::uint64_t serial){
                const auto& c=pair.sceneCopies[pending.firstIndependent?0:pending.sceneIndex];
                return sameOwner()&&reservation.Current()&&InternalStereoPass==raw&&
                    TrackedRenderTarget==pending.rt&&TrackedDepthStencil==pending.shadowDepth&&
                    ExternalAtomicReplayEpoch==pending.epoch&&R7AuxiliaryContentSerial==serial&&
                    OutRunVR::InternalWvp::Serial()==writer&&native.Allowed()&&sameOwner()&&
                    reservation.Current()&&ExternalAtomicReplayEpoch==pending.epoch&&R7AuxiliaryContentSerial==serial&&
                    (pending.firstIndependent||(c.stock==lease.stock&&c.mirror==lease.mirror&&c.id==lease.id&&
                    c.epoch==pending.epoch&&c.boundary==pending.boundary&&
                    (pending.firstFresh?(c.colorValid&&c.stockTexture==lease.stockTexture&&c.mirrorTexture==lease.mirrorTexture&&
                        c.serial==lease.serial&&c.id==pending.firstColorId&&c.serial==pending.firstColorSerial&&
                        c.stockTexture&&c.mirrorTexture):
                        (c.depthSerial==(pending.historicalSerial?pending.historicalSerial:before)&&
                        c.stockDepth==pending.stockDepth&&c.mirrorDepth==lease.mirrorDepth&&
                        c.stockDepthTexture==lease.stockDepthTexture&&c.mirrorDepthTexture==lease.mirrorDepthTexture&&
                        c.depthTextureId==lease.depthTextureId&&c.depthTextureEpoch==pending.epoch))));
            };
            auto retire=[&](){
                if(!sameOwner())return;
                R7RawSceneDepthPending={};pair.ClearSharedSamples();ExternalAtomicReplayEpoch=0;R7InvalidateSealedContent();
                auto* active=ActiveNativeVehicleStockReplay;
                if(active&&active==native.replay&&active->key.Same(native.key))active->failed=true;
            };
            auto decline=[&](){if(!sameOwner()){hr=E_FAIL;return true;}retire();return false;};
            auto& old=pending.physicalColors;
            IDirect3DSurface9* next[4]{old[0],old[1],old[2],old[3]};
            if(!zBind)next[slot]=requested;
            // Prove the exact color parent, device and identity for each
            // occupied slot. Fresh tagged RTTs are only binding witnesses;
            // opposite-eye live/scene owners and private outputs are denied.
            auto graph=[&](IDirect3DSurface9* const* colors,std::uint64_t serial,
                std::uint64_t (&ids)[4],bool compare){
                D3DSURFACE_DESC primary{};
                for(UINT n=0;n<pending.slots;++n){
                    auto* rt=colors[n];std::uint64_t id=0;
                    if(!current(serial)||(!n&&!rt))return false;
                    if(!rt){if(compare&&ids[n])return false;continue;}
                    for(UINT k=0;k<n;++k)if(rt==colors[k])return false;
                    for(unsigned eye=0;eye<2;++eye)
                        if(rt==pair.eyes[eye].color||rt==pair.eyes[eye].depth||rt==pair.provenLiveDepth[eye]||
                            (rt==pair.provenLiveColor[eye]&&(n||eye!=pending.sceneIndex%2)))return false;
                    IDirect3DTexture9* expected=nullptr;
                    bool known=false,oppositePlaceholder=false;
                    for(unsigned j=0;j<count;++j){
                        const auto& c=pair.sceneCopies[j];
                        if(rt==c.mirror||rt==c.stockDepth||rt==c.mirrorDepth)return false;
                        if(rt==c.stock&&c.epoch==pending.epoch&&c.boundary==pending.boundary){
                            if(pending.firstFresh&&(!n||!c.colorValid))return false;
                            // A standalone depth-only RT0 has no color
                            // receipt to cross eyes. The next eye can bind
                            // its exact creation identity before a full Z
                            // seed, never an opposite-eye color producer.
                            if(j%2!=pending.sceneIndex%2){
                                if(n||oppositePlaceholder||!c.id||c.stockTexture||c.mirrorTexture||c.colorValid||!c.mirror)return false;
                                if(id&&id!=c.id)return false;
                                id=c.id;oppositePlaceholder=true;continue;
                            }
                            if(known||!c.mirror||(!c.stockTexture&&c.colorValid)||(id&&id!=c.id))return false;
                            known=true;id=c.id;expected=c.stockTexture;
                        }
                    }
                    if(oppositePlaceholder&&expected)return false;
                    if(pending.firstFresh&&(rt==pair.provenLiveColor[0]||rt==pair.provenLiveColor[1]))return false;
                    D3DSURFACE_DESC desc{};
                    bool ok=SUCCEEDED(rt->GetDesc(&desc))&&current(serial)&&desc.Width&&desc.Height;
                    const bool main=rt==pair.provenLiveColor[pending.sceneIndex%2];
                    if(main){ // main color may not be mixed with offscreen MRTs
                        for(UINT k=1;k<pending.slots;++k)if(colors[k])return false;
                    }else if(!pending.firstIndependent&&!n&&!expected&&(id||R7ReadAuxiliaryCreation(rt,id))&&
                        R7SceneStandaloneProof(device,rt,id)){
                        // Tagged standalone RT0 is a binding-only placeholder.
                        // No color credit: the later seed/draw must prove its
                        // depth-only usage and each occupied MRT write mask.
                        ok=ok&&current(serial)&&desc.Usage==D3DUSAGE_RENDERTARGET&&
                            desc.Pool==D3DPOOL_DEFAULT&&desc.MultiSampleType==D3DMULTISAMPLE_NONE&&!desc.MultiSampleQuality;
                    }else{
                        // An opposite-eye standalone identity may not
                        // silently turn into a texture-backed color owner.
                        if(oppositePlaceholder)return false;
                        IDirect3DTexture9* parent=nullptr;IDirect3DDevice9* owner=nullptr;
                        ok=ok&&R7SceneTextureProof(rt,id,&parent)&&parent&&current(serial)&&
                            (!known||parent==expected)&&SUCCEEDED(parent->GetDevice(&owner))&&owner==device&&current(serial)&&
                            desc.Usage==D3DUSAGE_RENDERTARGET&&desc.Pool==D3DPOOL_DEFAULT&&
                            desc.MultiSampleType==D3DMULTISAMPLE_NONE&&!desc.MultiSampleQuality;
                        ReleaseCom(owner);ReleaseCom(parent);
                    }
                    if(!ok||!current(serial)||(compare&&id!=ids[n]))return false;
                    if(!n)primary=desc;
                    else if(desc.Width!=primary.Width||desc.Height!=primary.Height||
                        desc.MultiSampleType!=primary.MultiSampleType||desc.MultiSampleQuality!=primary.MultiSampleQuality)return false;
                    for(UINT k=0;k<n;++k)if(id&&id==ids[k])return false;
                    if(!compare)ids[n]=id;
                }
                return current(serial);
            };
            // Validate fresh attachment identity and exact RT layout both
            // before and after each driver bind/reconciliation. No scene or
            // private alias, no sampler feedback, no retained-depth credit.
            auto* freshZ=(freshAttach||firstDepthChange)?requested:(pending.FreshDepth()?pending.physicalDepth:nullptr);
            std::uint64_t freshId=firstDepthChange?0:pending.freshDepthId;
            auto* freshParent=firstDepthChange?nullptr:pending.freshDepthParent;
            auto freshFormat=firstDepthChange?D3DFORMAT{}:pending.freshDepthFormat;
            bool freshStandalone=!firstDepthChange&&pending.freshStandaloneDepth;
            bool freshCaptured=!firstDepthChange&&pending.FreshDepth();
            auto oldDepthExact=[&](std::uint64_t serial){
                if(!firstDepthChange)return true;
                R7AuxiliaryFillProof binding{pending.physicalIds[0],pending.epoch,pending.generation,
                    pending.boundary,serial,true,false};
                binding.surface=old[0];D3DSURFACE_DESC z{},rt{};
                auto id=pending.freshDepthId;IDirect3DTexture9* parent=nullptr;
                const bool exact=current(serial)&&(id?
                    (R7DepthTextureStockProof(device,pending.physicalDepth,id,&parent,z)&&
                        id==pending.freshDepthId&&parent&&parent==pending.freshDepthParent):
                    R7AuxiliaryDepthIdentity(device,binding,pending.physicalDepth,z));
                ReleaseCom(parent);
                return exact&&current(serial)&&(!id||R7FirstTaggedDepthExact(device,pending.physicalDepth,
                    pending.freshDepthId,pending.freshDepthParent,[&](){return current(serial);}))&&
                    z.Format==pending.freshDepthFormat&&SUCCEEDED(old[0]->GetDesc(&rt))&&
                    current(serial)&&z.Width==rt.Width&&z.Height==rt.Height&&
                    z.MultiSampleType==rt.MultiSampleType&&z.MultiSampleQuality==rt.MultiSampleQuality;
            };
            auto freshExact=[&](std::uint64_t serial){
                if(!freshZ)return true;
                if(!current(serial)||!next[0])return false;
                for(unsigned eye=0;eye<2;++eye)
                    if(freshZ==pair.eyes[eye].depth||freshZ==pair.eyes[eye].color||
                        freshZ==pair.provenLiveDepth[eye]||freshZ==pair.provenLiveColor[eye]||
                        next[0]==pair.provenLiveColor[eye])return false;
                for(unsigned j=0;j<count;++j){
                    const auto& c=pair.sceneCopies[j];
                    if(freshZ==c.mirrorDepth||freshZ==c.stock||freshZ==c.mirror)return false;
                    // Only the opposite eye's exact old physical stock Z
                    // may be reused here. This is still a binding witness:
                    // its content serial cannot follow the new graph.
                    if(freshZ==c.stockDepth&&(pending.firstFresh||j%2==pending.sceneIndex%2||
                        c.depthSerial==serial||c.boundary!=pending.boundary||
                        !c.stockDepthTexture||!c.mirrorDepthTexture||!c.depthTextureId))return false;
                }
                for(UINT n=0;n<pending.slots;++n)if(freshZ==next[n])return false;
                IDirect3DTexture9* parent=nullptr;D3DSURFACE_DESC z{},rt{};
                auto matchesDepth=[&](IDirect3DSurface9* color){
                    return color&&current(serial)&&SUCCEEDED(color->GetDesc(&rt))&&current(serial)&&
                        z.Width==rt.Width&&z.Height==rt.Height&&z.MultiSampleType==rt.MultiSampleType&&
                        z.MultiSampleQuality==rt.MultiSampleQuality;
                };
                std::uint64_t actualId=freshId;
                bool standalone=false;
                bool identity=!freshStandalone&&R7DepthTextureStockProof(device,freshZ,actualId,&parent,z)&&parent&&current(serial);
                if(!identity&&pending.firstIndependent&&(!freshCaptured||freshStandalone)){
                    ReleaseCom(parent);actualId=0;
                    R7AuxiliaryFillProof binding{1,pending.epoch,pending.generation,pending.boundary,serial,true,false};
                    binding.surface=next[0];
                    standalone=R7AuxiliaryDepthIdentity(device,binding,freshZ,z)&&current(serial);
                    identity=standalone;
                }
                // Only first-origin attachment transactions may preserve
                // initialized color with a proven standalone Z. The new
                // Z is binding-only; it must never inherit depth flags.
                bool ok=identity&&(!(firstDepthChange||freshAttach)||!requested||
                    (!pending.firstIndependentColorRetained||(!standalone&&actualId&&parent)||
                     (pending.firstIndependent&&standalone&&!actualId&&!parent)))&&
                    (!firstDepthChange||!actualId||actualId!=pending.freshDepthId)&&
                    (!firstDepthChange||!parent||parent!=pending.freshDepthParent)&&
                    (!freshCaptured||(standalone==freshStandalone&&actualId==freshId&&
                    parent==freshParent&&z.Format==freshFormat))&&matchesDepth(next[0])&&
                    (!firstRawColor||matchesDepth(old[0]));
                for(unsigned j=0;j<count&&ok;++j){
                    const auto& c=pair.sceneCopies[j];
                    ok=standalone?pending.firstIndependent&&freshZ!=c.stockDepth:
                        (parent!=c.stockTexture&&parent!=c.mirrorTexture&&parent!=c.mirrorDepthTexture&&
                        (freshZ==c.stockDepth?(parent==c.stockDepthTexture&&actualId==c.depthTextureId):
                            parent!=c.stockDepthTexture));
                }
                for(DWORD k=0;k<21&&ok;++k){
                    IDirect3DBaseTexture9* texture=nullptr;
                    ok=current(serial)&&SUCCEEDED(device->GetTexture(k<16?k:D3DDMAPSAMPLER+k-16,&texture))&&(!parent||texture!=parent);
                    ReleaseCom(texture);ok=ok&&current(serial);
                }
                if(ok&&freshParent&&(freshParent!=parent||freshFormat!=z.Format))ok=false;
                if(ok){freshParent=parent;freshFormat=z.Format;freshId=actualId;
                    freshStandalone=standalone;freshCaptured=true;}
                ReleaseCom(parent);
                return ok&&current(serial)&&(!freshId||R7FirstTaggedDepthExact(device,freshZ,freshId,freshParent,
                    [&](){return current(serial);}));
            };
            auto noDepthFeedback=[&](std::uint64_t serial){
                if(!reattach)return true;
                for(DWORD k=0;k<21;++k){
                    IDirect3DBaseTexture9* texture=nullptr;
                    const bool ok=current(serial)&&SUCCEEDED(device->GetTexture(k<16?k:D3DDMAPSAMPLER+k-16,&texture))&&
                        texture!=lease.stockDepthTexture&&texture!=lease.mirrorDepthTexture;
                    ReleaseCom(texture);if(!ok||!current(serial))return false;
                }
                return true;
            };
            R7IndependentStockRaster localWitness;
            auto& witness=externalWitness?*externalWitness:localWitness;
            witness.Capture(device,sameOwner,true,true,old[0],pending.physicalDepth);
            if(freshAfterReconcile){
                if(!witness.captured||witness.slots!=pending.slots||!current(before))return decline();
                for(UINT n=0;n<pending.slots;++n){
                    if(n&&bool(witness.colors[n])!=AuxRenderTargetActive[n-1])return decline();
                    old[n]=pending.shadowColors[n]=next[n]=witness.colors[n];
                }
                if(!zBind)next[slot]=requested;
                if(pending.firstIndependent&&!zBind&&next[slot]==old[slot])return false;
            }
            if(pending.firstIndependentGeometryCaptured&&(!witness.captured||
                !witness.SameGeometry(pending.firstIndependentViewport,pending.firstIndependentScissor)||
                witness.writer!=pending.firstIndependentWriter||
                std::memcmp(witness.wvp.data(),pending.firstIndependentWvp.data(),sizeof(witness.wvp))!=0))return decline();
            std::uint64_t oldIds[4]{pending.physicalIds[0],pending.physicalIds[1],pending.physicalIds[2],pending.physicalIds[3]},nextIds[4]{};
            NativeAuxiliaryAttachmentLayout layout{};
            auto anchorExact=[&](auto valid,NativeAuxiliaryAttachmentLayout& out){
                if(!pending.firstFresh)return R7SceneRetainedDepthProof(device,pair.sceneCopies[pending.sceneIndex],valid,out);
                if(pending.firstIndependent)return valid()&&
                    (R7AuxiliaryContentSerial!=before||R7FirstIndependentBindingExact(device,pending.slots,old,oldIds,
                        pending.physicalDepth,pending.freshDepthId,pending.freshDepthParent,valid))&&
                    R7FirstIndependentBindingExact(device,pending.slots,next,nextIds,
                        freshZ,freshId,freshParent,valid);
                return valid()&&R7FirstRawSceneColorDomain(device,pending.slots,old,next,
                    pending.sceneIndex,valid)==pending.sceneIndex&&valid();
            };
            auto initial=[&](){return current(before);};
            if(!witness.captured||witness.slots!=pending.slots||
                !R7VerifyAuxiliaryOutputGraph(device,pending.slots,old,pending.physicalDepth,initial)||
                !graph(old,before,oldIds,!freshAfterReconcile)||!graph(next,before,nextIds,false)||
                !oldDepthExact(before)||!freshExact(before)||!anchorExact(initial,layout)||
                !noDepthFeedback(before)||!witness.Verify(device,sameOwner)||!initial())return decline();
            struct RetainedAttachment {
                IDirect3DSurface9* surface=nullptr;
                ~RetainedAttachment(){ReleaseCom(surface);}
            } retained;
            // The raw shadow may no longer own a previously replaced RT0,
            // sparse MRT or Z. Hold its physical reference until all
            // pre/post bind checks finish; release before final certification.
            if(pending.firstIndependent){
                auto* displaced=zBind?pending.physicalDepth:old[slot];
                if(displaced&&displaced!=requested)retained.surface=displaced;
            }else if(firstRawColor&&!slot&&old[0]!=next[0])retained.surface=old[0];
            if(retained.surface){
                retained.surface->AddRef();
                if(!initial()||!witness.Verify(device,sameOwner)||!initial()){
                    ReleaseCom(retained.surface);
                    if(!sameOwner()||!witness.Verify(device,sameOwner)){retire();hr=E_FAIL;return true;}
                    return decline();
                }
            }
            const auto serial=++R7AuxiliaryContentSerial;
            if(!current(serial))return decline();
            hr=bind();
            if(!sameOwner())return true;
            const bool rt0=!zBind&&!slot&&SUCCEEDED(hr);
            if(SUCCEEDED(hr)){if(zBind)witness.depth=requested;else witness.colors[slot]=requested;}
            if(!witness.Verify(device,sameOwner,true,rt0)||FAILED(hr)||!current(serial)){
                retire();return true;
            }
            if(rt0){
                D3DVIEWPORT9 vp{};RECT clip{};
                if(FAILED(device->GetViewport(&vp))||!current(serial)||
                    FAILED(device->GetScissorRect(&clip))||!current(serial)){retire();return true;}
                // D3D9 resets viewport on RT0 bind even for the same
                // pointer. Do not carry an initialized graph if that
                // changes captured geometry; stock succeeded normally.
                if((initializedNoop||continuingDepthOnly)&&!witness.SameGeometry(vp,clip)){retire();return true;}
                witness.viewport=vp;witness.scissor=clip;
            }
            NativeAuxiliaryAttachmentLayout after{};
            auto final=[&](){return current(serial);};
            if(!graph(next,serial,nextIds,true)||!freshExact(serial)||
                (detachSeeded&&!oldDepthExact(serial))||!anchorExact(final,after)||
                (!pending.firstFresh&&!layout.Same(after))||!noDepthFeedback(serial)||!witness.Verify(device,sameOwner,true)||!final()){
                retire();return true;
            }
            if(!zBind&&requested&&requested!=old[slot])R7ForgetSharedSurface(device,requested);
            ReleaseCom(retained.surface);
            // Release can invoke native code. Revalidate the surviving
            // creation identities and physical graph, not the dead output.
            if(!final()||(pending.firstIndependent&&
                (!graph(next,serial,nextIds,true)||!freshExact(serial)||!anchorExact(final,after)))||
                !witness.Verify(device,sameOwner,true)||!final()){retire();return true;}
            // Last COM reads can reenter after the witness sampled geometry.
            // Only the same captured geometry and writer can carry content.
            if((pending.firstIndependentExactNoop||pending.firstIndependentInitialized||
                pending.firstIndependentColorRetained||pending.firstIndependentDepthFlags||detachSeeded)&&
                !witness.VerifyGeometryAfterCom(device,final)){retire();return true;}
            auto updated=pending;updated.serial=serial;updated.extended=true;
            if(reopened&&detachSeeded){
                updated.firstIndependentInitialized=true;
                updated.firstIndependentDepthFlags=0;
            }
            if((!zBind&&requested!=old[slot])||(zBind&&requested!=pending.physicalDepth)){
                if(zBind||!continuingDepthOnly){
                    updated.firstIndependentDepthFlags=0;
                    updated.firstIndependentGeometryCaptured=false;
                }
                if(!zBind||!requested)updated.firstIndependentColorRetained=false;
            }
            // The raw-to-normal handoff must also preserve the geometry
            // and writer for a retained-color or detached-depth transition,
            // not just a same-pointer bind. A binding-only graph carries none.
            if((updated.firstIndependentExactNoop||updated.firstIndependentInitialized||
                updated.firstIndependentColorRetained||updated.firstIndependentDepthFlags)&&
                !updated.firstIndependentGeometryCaptured){
                updated.firstIndependentGeometryCaptured=true;
                updated.firstIndependentViewport=witness.viewport;updated.firstIndependentScissor=witness.scissor;
                updated.firstIndependentWriter=witness.writer;updated.firstIndependentWvp=witness.wvp;
            }
            if(!updated.firstIndependentExactNoop&&!updated.firstIndependentInitialized&&
                !updated.firstIndependentColorRetained&&!updated.firstIndependentDepthFlags)
                updated.firstIndependentGeometryCaptured=false;
            if(freshAfterReconcile)
                for(UINT n=0;n<updated.slots;++n)updated.physicalIds[n]=oldIds[n];
            if(freshAttach||firstDepthChange){
                updated.historicalSerial=before;updated.freshDepthId=freshId;
                updated.freshDepthParent=freshParent;updated.freshDepthFormat=freshFormat;
                updated.freshStandaloneDepth=freshStandalone;
            }
            if(!updated.firstFresh&&!updated.historicalSerial)pair.sceneCopies[pending.sceneIndex].depthSerial=serial;
            if(!zBind){
                if(updated.firstIndependent&&!slot&&requested!=old[slot])updated.firstIndependentPrimaryChanged=true;
                updated.physicalColors[slot]=requested;updated.physicalIds[slot]=nextIds[slot];
                if(!raw){updated.shadowColors[slot]=requested;if(!slot)updated.rt=requested;}
            }else{
                updated.physicalDepth=requested;
                if(!raw)updated.shadowDepth=requested;
            }
            bool unresolved=updated.shadowDepth!=updated.physicalDepth;
            for(UINT n=0;n<updated.slots;++n)unresolved|=updated.physicalColors[n]!=updated.shadowColors[n];
            // Raw cancellation can make all pointers equal again, but only
            // the normal owner may issue the entry-scoped binding witness.
            R7RawSceneDepthPending=(unresolved||(raw&&updated.firstIndependent))?updated:R7RawSceneDepthHandoff{};
            if(direct){
                // The physical result is prospective until the ordinary
                // hook's COM shadow handoff and final witness succeed.
                updated.serial=before;*directCompletion=updated;
            }
            return true;
        }
        template<class Bind>
        HRESULT R7ExecuteAuxiliaryDepthBind(IDirect3DDevice9* device,IDirect3DSurface9* requested,
            bool auxiliary,Bind&& bind,R7IndependentStockRaster* externalWitness=nullptr) noexcept
        {
            HRESULT raw=E_FAIL;
            if(R7RawSceneDepthPending.device){
                if(R7TryRawSceneDetachedGraphBind(device,4,requested,bind,raw,externalWitness))return raw;
                if(!R7RawSceneDepthPending.extended&&R7TryRawSceneDepthDetach(device,requested,bind,raw,externalWitness))return raw;
                R7RetirePendingRawSceneDepth(device);
            }
            if(InternalStereoPass&&R7AuxiliaryFill.Current()&&
                (R7AuxiliaryFill.rawFirstIndependent||R7FirstIndependentTaggedReplacement(4,requested)||
                 R7FirstIndependentSeededNoop(4,requested)||R7FirstIndependentSeededDepthTransition(4,requested))&&
                R7TryRawSceneDetachedGraphBind(device,4,requested,bind,raw,externalWitness))return raw;
            if(R7TryRawIndependentDetach(device,4,requested,bind,raw,externalWitness))return raw;
            if(!R7RawSceneDepthPending.device&&requested&&!TrackedDepthStencil&&
                R7TryRawSceneDetachedGraphBind(device,4,requested,bind,raw,externalWitness))return raw;
            if(R7TryRawSceneDepthDetach(device,requested,bind,raw,externalWitness))return raw;
            R7RetirePendingRawIndependentGraph(device);
            if(!auxiliary){
                // An unproved raw Z bind must not leave a previous depth
                // seed current, even if the same physical pointer returns.
                // Do not interfere with isolated/private transfer owners.
                if(InternalStereoPass&&IsGameDevice(device)&&R7AuxiliaryFill.Current()&&
                    R7AuxiliaryFill.rawIndependentOwner&&!ExternalAtomicCandidates.sceneTransferInFlight&&
                    !R7CandidateResetInFlight&&!R7VehicleStageInFlight&&
                    !OutRunVR::DinoSidecar::ActiveExternalStereoMesh)R7InvalidateSealedContent();
                // A normal non-auxiliary hook may have deferred capture
                // for an eligible handoff which was revoked before entry.
                if(externalWitness&&!InternalStereoPass&&!externalWitness->attempted&&
                    ExternalAtomicReplayEpoch==PresentEpoch&&IsGameDevice(device)){
                    const auto generation=ExternalAtomicCandidates.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
                    auto owner=[&](){return ExternalAtomicCandidates.generation==generation&&
                        PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary;};
                    externalWitness->Capture(device,owner);
                    if(!owner()||!externalWitness->Verify(device,owner))return E_FAIL;
                    if(externalWitness->CandidateEvidenceMissing())ExternalAtomicReplayEpoch=0;
                }
                return bind();
            }
            const R7NativeAuxiliaryStamp nativeStamp{};
            auto& pair=ExternalAtomicCandidates;
            const bool wantsOwner=pair.device==device&&!InternalStereoPass&&PresentEpoch&&ExternalAtomicReplayEpoch==PresentEpoch;
            R7SceneTransferScope transfer(pair,wantsOwner);
            const bool ownedTransfer=transfer.Current();
            if(wantsOwner&&!ownedTransfer)ExternalAtomicReplayEpoch=0;
            const R7SceneBindingProof proof{device,pair.generation,PresentEpoch,
                R7CandidateBoundarySerial,R7AuxiliaryContentSerial,ownedTransfer};
            auto* rt=TrackedRenderTarget;auto* previous=TrackedDepthStencil;
            auto sameOwner=[&](){return ExternalAtomicCandidates.generation==proof.generation&&
                PresentEpoch==proof.epoch&&R7CandidateBoundarySerial==proof.boundary;};
            R7IndependentStockRaster localWitness;
            auto& witness=externalWitness?*externalWitness:localWitness;
            if(!externalWitness||!witness.attempted)witness.Capture(device,sameOwner,ownedTransfer);
            if(!sameOwner())return E_FAIL;
            if(witness.CandidateEvidenceMissing())ExternalAtomicReplayEpoch=0;
            auto clear=R7AuxiliaryFill;
            const bool graphCurrent=clear.deferredGraphSlots&&clear.deferredGraphDepth==previous&&
                R7DeferredGraphMatches(device,clear,ownedTransfer);
            const bool preserveGraph=graphCurrent&&requested==previous;
            const bool changeGraph=graphCurrent&&requested!=previous;
            const bool preserveClear=clear.Current()&&clear.awaitingUnbind&&clear.deferredClear&&
                !clear.deferredGraphSlots&&clear.surface==rt&&clear.depth==previous&&requested==previous;
            // A depth-only bind cannot change the already rendered color.
            // Keep its mono receipt across verified attachment transitions,
            // but never carry depth content or a deferred Clear to a new Z.
            const bool preserveMono=!clear.deferredGraphSlots&&clear.samplerIndependent&&
                R7AuxiliaryBoundCurrent(device,clear,ownedTransfer)&&proof.Matches(rt,previous,proof.serial);
            const bool preserveIndependent=clear.independentSlots&&clear.samplerIndependent&&
                clear.independentDepth==previous&&R7AuxiliaryBoundCurrent(device,clear,ownedTransfer);
            const bool hasDepth=proof.HasDepth();
            const bool carry=(hasDepth||preserveClear)&&proof.Matches(rt,previous,proof.serial);
            IDirect3DSurface9* colors[4]{};
            const bool carryMrt=!carry&&hasDepth&&requested==previous&&
                proof.CaptureMrt(rt,previous,proof.serial,colors);
            if(!sameOwner())return E_FAIL;
            if(!witness.Verify(device,sameOwner))return E_FAIL;
            const auto serial=++R7AuxiliaryContentSerial;
            const HRESULT hr=bind();
            if(!sameOwner())return hr;
            if(SUCCEEDED(hr))witness.depth=requested;
            if(!witness.Verify(device,sameOwner,true))return hr;
            if(ExternalAtomicCandidates.generation==proof.generation&&PresentEpoch==proof.epoch&&
                R7CandidateBoundarySerial==proof.boundary){
                const bool unchanged=R7AuxiliaryContentSerial==serial&&nativeStamp.Allowed();
                const auto after=++R7AuxiliaryContentSerial;
                if((carry||carryMrt)&&unchanged&&serial==proof.serial+1&&SUCCEEDED(hr)&&
                    (carry?proof.Matches(rt,requested,after):proof.MatchesMrt(rt,requested,after,colors))&&nativeStamp.Allowed()){
                    proof.Carry(after);
                    if(preserveClear){
                        clear.serial=after;
                        if(clear.Current())R7AuxiliaryFill=clear;
                    }
                }
                if(preserveMono&&unchanged&&serial==proof.serial+1&&SUCCEEDED(hr)&&
                    proof.Matches(rt,requested,after)&&nativeStamp.Allowed()){
                    clear.serial=after;
                    if(requested!=previous){
                        clear.depth=nullptr;clear.depthFlags=0;
                        clear.deferredClear=nullptr;clear.deferredFlags=0;
                    }
                    if(clear.Current())R7AuxiliaryFill=clear;
                }
                if(preserveIndependent&&unchanged&&serial==proof.serial+1&&SUCCEEDED(hr)){
                    clear.serial=after;
                    if(R7IndependentMrtMatches(device,clear,requested,4,nullptr,ownedTransfer)&&nativeStamp.Allowed()){
                        clear.independentDepth=requested;
                        if(requested!=previous){
                            clear.independentDepthTextureId=0;
                            clear.depth=nullptr;clear.depthFlags=0;
                            clear.deferredClear=nullptr;clear.deferredFlags=0;clear.deferredGraphSlots=0;
                        }
                        if(clear.Current())R7AuxiliaryFill=clear;
                    }
                }
                if(preserveGraph&&unchanged&&serial==proof.serial+1&&SUCCEEDED(hr)){
                    clear.serial=after;
                    if(R7DeferredGraphMatches(device,clear,ownedTransfer)&&nativeStamp.Allowed())R7AuxiliaryFill=clear;
                }
                if(changeGraph&&unchanged&&serial==proof.serial+1&&SUCCEEDED(hr)&&nativeStamp.Allowed())
                    R7CarryDeferredGraphBinding(device,clear,4,requested,after,nativeStamp,ownedTransfer);
                if(!nativeStamp.Current()&&ExternalAtomicCandidates.generation==proof.generation&&
                    PresentEpoch==proof.epoch&&R7CandidateBoundarySerial==proof.boundary)ExternalAtomicReplayEpoch=0;
            }
            witness.Verify(device,sameOwner,true);
            return hr;
        }
        // A full bound Clear may survive exactly one successful RT0 bind.
        // A second bind or any intervening raster/copy/upload retires proof.
        // The shared-source owner independently proves physical unbinding.
        template<class Bind>
        HRESULT R7ExecuteAuxiliaryTargetBind(IDirect3DDevice9* device,DWORD index,Bind&& bind,
            IDirect3DSurface9* requested=nullptr,bool verifyRequest=false,R7IndependentStockRaster* externalWitness=nullptr) noexcept
        {
            if(!IsGameDevice(device))return bind();
            HRESULT raw=E_FAIL;
            if(verifyRequest&&index<4&&R7RawSceneDepthPending.device&&
                R7TryRawSceneDetachedGraphBind(device,index,requested,bind,raw,externalWitness))return raw;
            R7RetirePendingRawSceneDepth(device);
            if(verifyRequest&&index<4&&InternalStereoPass&&R7AuxiliaryFill.Current()&&
                (R7AuxiliaryFill.rawFirstIndependent||R7FirstIndependentSeededNoop(index,requested))&&
                R7TryRawSceneDetachedGraphBind(device,index,requested,bind,raw,externalWitness))return raw;
            if(verifyRequest&&index<4&&R7TryRawIndependentDetach(device,index,requested,bind,raw,externalWitness))return raw;
            if(verifyRequest&&index<4&&requested&&InternalStereoPass&&!TrackedDepthStencil&&
                R7TryRawSceneDetachedGraphBind(device,index,requested,bind,raw,externalWitness))return raw;
            R7RetirePendingRawIndependentGraph(device);
            auto& pair=ExternalAtomicCandidates;
            const auto generation=pair.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            auto sameOwner=[&](){return pair.generation==generation&&PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary;};
            const bool wantsOwner=pair.device==device&&!InternalStereoPass&&epoch&&ExternalAtomicReplayEpoch==epoch;
            R7SceneTransferScope reservation(pair,wantsOwner);
            const bool ownedTransfer=reservation.Current();
            if(wantsOwner&&!ownedTransfer)ExternalAtomicReplayEpoch=0;
            R7IndependentStockRaster localWitness;
            auto& witness=externalWitness?*externalWitness:localWitness;
            if(verifyRequest&&!InternalStereoPass&&(!externalWitness||!witness.attempted))witness.Capture(device,sameOwner,ownedTransfer);
            if(!sameOwner())return E_FAIL;
            if(witness.CandidateEvidenceMissing())ExternalAtomicReplayEpoch=0;
            const R7NativeAuxiliaryStamp nativeStamp{};
            auto proof=R7AuxiliaryFill;
            const bool transfer=proof.Current()&&proof.awaitingUnbind&&!index&&!InternalStereoPass;
            const R7SceneBindingProof binding{device,generation,epoch,boundary,R7AuxiliaryContentSerial,ownedTransfer};
            auto* previous=TrackedRenderTarget;auto* depth=TrackedDepthStencil;
            const bool graphCurrent=verifyRequest&&proof.deferredGraphSlots&&index<proof.deferredGraphSlots&&
                R7DeferredGraphMatches(device,proof,ownedTransfer);
            const bool preserveGraph=graphCurrent&&proof.deferredColors[index]==requested;
            const bool changeGraph=graphCurrent&&!preserveGraph;
            const auto previousGraph=proof;
            const bool preserveClear=transfer&&verifyRequest&&proof.deferredClear&&!proof.deferredGraphSlots&&
                requested==previous&&proof.surface==previous&&proof.depth==depth;
            const bool monoBound=transfer&&verifyRequest&&R7DeferredGraphHasMonoColor(proof)&&
                proof.samplerIndependent&&R7AuxiliaryBoundCurrent(device,proof,ownedTransfer)&&
                binding.Matches(previous,depth,binding.serial);
            const bool preserveMono=monoBound&&!proof.deferredGraphSlots&&requested==previous;
            const bool independent=verifyRequest&&proof.independentSlots&&index<proof.independentSlots&&
                proof.samplerIndependent&&proof.independentDepth==depth&&
                (proof.independentReplacement?
                    (previous==proof.independentReplacement&&
                     R7IndependentMrtMatches(device,proof,depth,4,nullptr,ownedTransfer)):
                    R7AuxiliaryBoundCurrent(device,proof,ownedTransfer));
            // Capture the exact detached identity before the physical bind.
            // No dereference of the old pointer after it may have been released.
            auto* detached=independent?proof.independentColors[index]:nullptr;
            const auto detachedId=independent?proof.independentIds[index]:0;
            const bool hasDepth=verifyRequest&&binding.HasDepth();
            const bool carry=verifyRequest&&!index&&requested&&(hasDepth||preserveClear)&&
                binding.Matches(previous,depth,binding.serial);
            IDirect3DSurface9* colors[4]{};
            const bool carryMrt=!carry&&hasDepth&&index<pair.simultaneousTargets&&index<4&&
                (index||requested)&&binding.CaptureMrt(previous,depth,binding.serial,colors);
            // Admit exactly the requested slot change; every other physical
            // slot must still match and the new graph must be same-eye.
            if(carryMrt)colors[index]=requested;
            if(!sameOwner())return E_FAIL;
            if(!witness.Verify(device,sameOwner))return E_FAIL;
            const auto serial=++R7AuxiliaryContentSerial;
            const HRESULT hr=bind();
            if(!sameOwner())return hr;
            const bool rt0Changed=verifyRequest&&!index&&SUCCEEDED(hr);
            if(verifyRequest&&index<4&&SUCCEEDED(hr))witness.colors[index]=requested;
            if(!witness.Verify(device,sameOwner,true,rt0Changed))return hr;
            // RT0 is allowed to reset viewport/scissor. Capture the new
            // physical bounds before the provenance callbacks, then prove
            // they survive publication and the tracked-reference handoff.
            if(rt0Changed&&witness.captured){
                const auto serial=R7AuxiliaryContentSerial;
                if(!sameOwner()||FAILED(device->GetViewport(&witness.viewport))||!sameOwner()||
                    FAILED(device->GetScissorRect(&witness.scissor))||!sameOwner()||
                    serial!=R7AuxiliaryContentSerial){
                    if(sameOwner())ExternalAtomicReplayEpoch=0;
                    return hr;
                }
            }
            if(pair.generation==generation&&PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary){
                // A bind can succeed or fail after changing the physical slot.
                // Invalidate only that resource; unknown/reentrant state clears all.
                bool any=false;for(const auto& e:pair.sharedSamples)any|=e.id!=0;
                if(any){
                    IDirect3DSurface9* actual=nullptr;
                    const HRESULT got=device->GetRenderTarget(index,&actual);
                    if(pair.generation==generation&&PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary){
                        if(SUCCEEDED(got)&&actual)R7ForgetSharedSurface(device,actual);
                        else if(got!=D3DERR_NOTFOUND||actual||!index)pair.ClearSharedSamples();
                    }
                    ReleaseCom(actual);
                }
                if(pair.generation!=generation||PresentEpoch!=epoch||R7CandidateBoundarySerial!=boundary)return hr;
                if(R7AuxiliaryContentSerial!=serial)pair.ClearSharedSamples();
                // The production RT0 hook supplies the requested surface.
                // Do not publish on a false-success no-op or an unverified
                // attachment transition; no-op binds retain bound color.
                const bool verifiedTransfer=!verifyRequest||
                    (monoBound&&requested!=previous&&binding.Matches(requested,depth,serial));
                if(nativeStamp.Allowed()&&transfer&&!preserveClear&&!preserveGraph&&!preserveMono&&
                    verifiedTransfer&&R7DeferredGraphHasMonoColor(proof)&&
                    SUCCEEDED(hr)&&R7AuxiliaryContentSerial==proof.serial+1){
                    ++proof.serial;proof.awaitingUnbind=false;proof.deferredClear=nullptr;proof.deferredGraphSlots=0;
                    if(proof.Current()){R7AuxiliaryFill=proof;R7PublishSharedSamplerProof(proof);}
                }
                if((carry||carryMrt)&&serial==binding.serial+1&&SUCCEEDED(hr)&&
                    (carry?binding.Matches(requested,depth,serial):binding.MatchesMrt(index?previous:requested,depth,serial,colors))&&nativeStamp.Allowed()){
                    binding.Carry(serial);
                    if(preserveClear){
                        proof.serial=serial;
                        if(proof.Current())R7AuxiliaryFill=proof;
                    }
                }
                if(preserveMono&&serial==binding.serial+1&&SUCCEEDED(hr)&&
                    binding.Matches(previous,depth,serial)&&nativeStamp.Allowed()){
                    proof.serial=serial;
                    if(proof.Current())R7AuxiliaryFill=proof;
                }
                if(independent&&serial==binding.serial+1&&R7AuxiliaryContentSerial==serial&&SUCCEEDED(hr)){
                    proof.serial=serial;
                    if(R7IndependentMrtMatches(device,proof,depth,index,requested,ownedTransfer)&&nativeStamp.Allowed()){
                        auto* previousSlot=index?detached:(detached?detached:proof.independentReplacement);
                        if(previousSlot!=requested){
                            if(detached&&detachedId){
                                R7AuxiliaryFillProof published{detachedId,epoch,generation,boundary,serial,false,true};
                                published.surface=detached;
                                // Consumer re-proves creation tag, exact parent
                                // and physical unbinding before sampling/copy.
                                R7PublishSharedSamplerProof(published);
                            }
                            proof.independentColors[index]=nullptr;proof.independentIds[index]=0;
                            if(!index)proof.independentReplacement=requested;
                            proof.deferredClear=nullptr;proof.deferredFlags=0;proof.deferredGraphSlots=0;
                        }
                        bool remaining=false;
                        for(UINT n=0;n<proof.independentSlots;++n)remaining|=proof.independentColors[n]!=nullptr;
                        if(remaining&&proof.Current())R7AuxiliaryFill=proof;
                    }
                }
                if(preserveGraph&&serial==binding.serial+1&&R7AuxiliaryContentSerial==serial&&SUCCEEDED(hr)){
                    proof.serial=serial;
                    if(R7DeferredGraphMatches(device,proof,ownedTransfer)&&nativeStamp.Allowed())R7AuxiliaryFill=proof;
                }
                if(changeGraph&&serial==binding.serial+1&&R7AuxiliaryContentSerial==serial&&SUCCEEDED(hr)&&nativeStamp.Allowed())
                    R7CarryDeferredGraphBinding(device,previousGraph,index,requested,serial,nativeStamp,ownedTransfer);
                if(!nativeStamp.Current()&&pair.generation==generation&&PresentEpoch==epoch&&
                    R7CandidateBoundarySerial==boundary)ExternalAtomicReplayEpoch=0;
            }
            witness.Verify(device,sameOwner,true);
            return hr;
        }

        // Scene-derived snapshots own exact stock and private level-zero
        // identities. A tagged one-level RTT also owns both parent textures.
        int R7SceneAuxiliarySource(IDirect3DSurface9* surface) noexcept
        {
            if(surface)for(unsigned i=0;i<sizeof(ExternalAtomicCandidates.sceneCopies)/sizeof(ExternalAtomicCandidates.sceneCopies[0]);++i)
                if(ExternalAtomicCandidates.sceneCopies[i].stock==surface)return static_cast<int>(i);
            return -1;
        }
        bool R7SceneAuxiliaryPrivateSurface(IDirect3DSurface9* surface) noexcept
        {
            if(surface)for(const auto& copy:ExternalAtomicCandidates.sceneCopies)
                if(copy.mirror==surface||copy.stockDepth==surface||copy.mirrorDepth==surface)return true;
            return false;
        }
        bool R7SceneStandaloneProof(IDirect3DDevice9* device,IDirect3DSurface9* surface,
            std::uint64_t id) noexcept
        {
            if(!surface||!id)return false;
            std::uint64_t tag=0;DWORD bytes=static_cast<DWORD>(sizeof(tag));
            if(FAILED(surface->GetPrivateData(R7AuxiliaryCreationGuid,&tag,&bytes))||
                bytes!=sizeof(tag)||tag!=id)return false;
            IDirect3DDevice9* owner=nullptr;
            const bool ok=SUCCEEDED(surface->GetContainer(IID_IDirect3DDevice9,
                reinterpret_cast<void**>(&owner)))&&owner==device;
            ReleaseCom(owner);
            return ok;
        }
        // A fresh texture owner can obtain the creation ID and exact
        // level-zero parent in one COM walk; retained owners supply the ID.
        bool R7SceneTextureProof(IDirect3DSurface9* surface,std::uint64_t& id,
            IDirect3DTexture9** texture) noexcept
        {
            if(texture)*texture=nullptr;
            if(!surface||!R7AuxiliaryTextureCovered)return false;
            std::uint64_t tag=0;DWORD bytes=static_cast<DWORD>(sizeof(tag));
            if(FAILED(surface->GetPrivateData(R7AuxiliaryTextureGuid,&tag,&bytes))||
                bytes!=sizeof(tag)||!tag||(id&&tag!=id))return false;
            IDirect3DTexture9* parent=nullptr;IDirect3DSurface9* level=nullptr;
            const bool ok=SUCCEEDED(surface->GetContainer(IID_IDirect3DTexture9,
                reinterpret_cast<void**>(&parent)))&&parent&&parent->GetLevelCount()==1&&
                SUCCEEDED(parent->GetSurfaceLevel(0,&level))&&level==surface;
            ReleaseCom(level);
            if(ok){id=tag;if(texture){*texture=parent;parent=nullptr;}}
            ReleaseCom(parent);
            return ok;
        }
        bool R7SceneSurfaceProof(IDirect3DDevice9* device,IDirect3DSurface9* surface,
            std::uint64_t id,IDirect3DTexture9** texture=nullptr) noexcept
        {
            if(texture)*texture=nullptr;
            if(R7SceneStandaloneProof(device,surface,id))return true;
            return id&&R7SceneTextureProof(surface,id,texture);
        }
        bool R7SceneCopyProof(IDirect3DDevice9* device,IDirect3DSurface9* surface,
            std::uint64_t id,IDirect3DTexture9* expected) noexcept
        {
            IDirect3DTexture9* parent=nullptr;
            const bool ok=R7SceneSurfaceProof(device,surface,id,&parent)&&parent==expected;
            ReleaseCom(parent);return ok;
        }

        bool R7SharedSurfaceCurrent(IDirect3DDevice9* device,IDirect3DSurface9* surface,
            IDirect3DTexture9* texture=nullptr,R7AuxiliaryFillProof* selected=nullptr,
            bool deferAttachments=false) noexcept
        {
            if(selected){
                *selected={};
                if(InternalStereoPass||!StereoBaseCallbacksArmed.load(std::memory_order_acquire)||
                    !IsGameDevice(device))return false;
            }
            auto& pair=ExternalAtomicCandidates;
            const auto generation=pair.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            const auto serial=R7AuxiliaryContentSerial;
            auto current=[&](){return epoch&&ExternalAtomicReplayEpoch==epoch&&PresentEpoch==epoch&&
                R7CandidateBoundarySerial==boundary&&pair.generation==generation&&pair.device==device&&
                R7AuxiliaryContentSerial==serial&&R7AuxiliaryCreationCovered&&R7CandidateReadbackCovered;};
            if(!surface||!current()||R7SceneAuxiliarySource(surface)>=0||R7SceneAuxiliaryPrivateSurface(surface))return false;
            std::uint64_t id=0;
            if(!R7ReadAuxiliaryCreation(surface,id)||!current())return false;
            auto registered=[&](){
                for(const auto& entry:pair.sharedSamples)
                    if(entry.id==id&&entry.surface==surface&&entry.epoch==epoch&&entry.boundary==boundary&&entry.generation==generation)return true;
                return false;
            };
            if(!registered()||!current())return false;
            // Persistent receipts extend only nonshared single-level RTTs;
            // standalone surfaces retain the original immediate-copy contract.
            IDirect3DTexture9* parent=nullptr;
            const bool textureOk=R7SceneSurfaceProof(device,surface,id,&parent)&&parent&&
                (!texture||parent==texture)&&current();
            ReleaseCom(parent);
            if(!textureOk||!current())return false;
            if(!R7AuxiliarySurfaceEligible(surface)||(!deferAttachments&&!R7AuxiliaryUnbound(device,surface))||!current()||!registered())return false;
            // One physical proof is enough for the explicit copy owner.
            // Return the exact stamp while still inside the validated
            // driver-call boundary; no second full MRT/parent walk.
            if(selected){
                R7AuxiliaryFillProof proof{id,epoch,generation,boundary,serial,false,true};
                proof.surface=surface;
                if(!proof.Current())return false;
                *selected=proof;
            }
            return true;
        }
        bool R7SharedSamplerTextureCurrent(IDirect3DDevice9* device,IDirect3DTexture9* texture,
            IDirect3DSurface9** retained,
            OutRunVR::DinoSidecar::NativeSharedAuxiliaryInput* identity) noexcept
        {
            if(retained)*retained=nullptr;
            if(identity)*identity={};
            auto& pair=ExternalAtomicCandidates;
            const auto generation=pair.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            const auto serial=R7AuxiliaryContentSerial;
            auto current=[&](){return epoch&&ExternalAtomicReplayEpoch==epoch&&PresentEpoch==epoch&&
                R7CandidateBoundarySerial==boundary&&pair.generation==generation&&pair.device==device&&
                R7AuxiliaryContentSerial==serial&&R7AuxiliaryTextureCovered;};
            if(!texture||!current())return false;
            IDirect3DSurface9* surface=nullptr;
            bool ok=texture->GetLevelCount()==1&&current()&&
                SUCCEEDED(texture->GetSurfaceLevel(0,&surface))&&surface&&current()&&
                R7SharedSurfaceCurrent(device,surface,texture,nullptr,retained!=nullptr)&&current();
            if(ok&&identity){*identity=R7SharedInputIdentity(surface);ok=identity->Valid();}
            if(ok&&retained){*retained=surface;surface=nullptr;}
            ReleaseCom(surface);return ok&&current();
        }

        // D3D9 forbids sampling an attached depth texture. Check the
        // physical Z slot as well as the color slots, not just tracked state.
        template<class Current>
        bool R7DepthTextureUnbound(IDirect3DDevice9* device,IDirect3DSurface9* surface,Current current,
            IDirect3DSurface9* other=nullptr) noexcept
        {
            const UINT slots=ExternalAtomicCandidates.simultaneousTargets;
            if(!current()||!R7AuxiliaryUnbound(device,surface,other)||!current()||
                slots!=ExternalAtomicCandidates.simultaneousTargets)return false;
            IDirect3DSurface9* depth=nullptr;
            const auto hr=device->GetDepthStencilSurface(&depth);
            const bool ok=depth?(SUCCEEDED(hr)&&depth!=surface&&depth!=other):hr==D3DERR_NOTFOUND;
            ReleaseCom(depth);return ok&&current()&&slots==ExternalAtomicCandidates.simultaneousTargets;
        }
        // The color epoch can expire independently of the physical Z
        // texture. Never turn a stale or duplicate depth lease into a
        // same-eye input just because the requested texture pointer matches.
        template<class Copy>
        bool R7SceneDepthReceiptAliasesExact(const Copy& entry) noexcept
        {
            if(!entry.depthSerial||!entry.depthTextureId||
                entry.depthTextureEpoch!=PresentEpoch||entry.boundary!=R7CandidateBoundarySerial||
                !entry.stockDepth||!entry.mirrorDepth||!entry.stockDepthTexture||!entry.mirrorDepthTexture||
                entry.stockDepth==entry.mirrorDepth||entry.stockDepthTexture==entry.mirrorDepthTexture)return false;
            bool found=false;
            for(const auto& c:ExternalAtomicCandidates.sceneCopies){
                if(entry.stockDepth==c.stock||entry.stockDepth==c.mirror||
                    entry.mirrorDepth==c.stock||entry.mirrorDepth==c.mirror||
                    entry.stockDepthTexture==c.stockTexture||entry.stockDepthTexture==c.mirrorTexture||
                    entry.mirrorDepthTexture==c.stockTexture||entry.mirrorDepthTexture==c.mirrorTexture)return false;
                if(&c==&entry){found=true;continue;}
                if(entry.stockDepth==c.mirrorDepth||entry.mirrorDepth==c.stockDepth||
                    entry.mirrorDepth==c.mirrorDepth||entry.stockDepthTexture==c.mirrorDepthTexture||
                    entry.mirrorDepthTexture==c.stockDepthTexture||entry.mirrorDepthTexture==c.mirrorDepthTexture)return false;
                if(entry.stockDepth==c.stockDepth||entry.stockDepthTexture==c.stockDepthTexture){
                    if(entry.stockDepth!=c.stockDepth||entry.stockDepthTexture!=c.stockDepthTexture||
                        entry.depthTextureId!=c.depthTextureId||
                        (c.depthTextureEpoch==PresentEpoch&&c.boundary==R7CandidateBoundarySerial))return false;
                }
            }
            return found;
        }
        // Only use after a proved color-only write. The caller independently
        // retires every alias of the physically written Z before publication.
        // Keep a valid detached INTZ receipt, not the old color receipt.
        template<class Copy>
        void R7RetireSceneColorReceipt(Copy& entry,bool retireColor=true) noexcept
        {
            if(retireColor)entry.epoch=0;
            if(!entry.depthSerial||entry.depthTextureEpoch!=PresentEpoch||
                entry.boundary!=R7CandidateBoundarySerial||!entry.stockDepthTexture||
                !entry.mirrorDepthTexture||!entry.depthTextureId||!entry.stockDepth||!entry.mirrorDepth){
                entry.depthSerial=0;entry.depthTextureEpoch=0;
            }
        }
        template<class Copy,class Current>
        bool R7SceneDepthSamplerProof(IDirect3DDevice9* device,const Copy& entry,
            IDirect3DBaseTexture9* input,IDirect3DBaseTexture9** replacement,Current current,
            bool deferAttachments=false,
            OutRunVR::DinoSidecar::NativeAuxiliaryAttachmentLayout* layout=nullptr) noexcept
        {
            if(!replacement)return false;
            *replacement=nullptr;
            if(layout)*layout={};
            const auto c=entry;
            auto same=[&](){return current()&&entry.stockDepth==c.stockDepth&&entry.mirrorDepth==c.mirrorDepth&&
                entry.stockDepthTexture==c.stockDepthTexture&&entry.mirrorDepthTexture==c.mirrorDepthTexture&&
                entry.depthTextureId==c.depthTextureId&&entry.depthTextureEpoch==c.depthTextureEpoch&&
                entry.depthSerial==c.depthSerial&&entry.epoch==c.epoch&&entry.boundary==c.boundary;};
            if(!same()||!R7SceneDepthReceiptAliasesExact(entry)||!c.depthSerial||!c.depthTextureId||c.depthTextureEpoch!=PresentEpoch||
                c.boundary!=R7CandidateBoundarySerial||
                !c.stockDepth||!c.mirrorDepth||!c.stockDepthTexture||!c.mirrorDepthTexture||
                input!=c.stockDepthTexture||c.stockDepthTexture==c.mirrorDepthTexture||
                c.stockDepth==c.mirrorDepth)return false;
            IDirect3DSurface9* stock=c.stockDepth;stock->AddRef();
            IDirect3DSurface9* mirror=nullptr;
            if(same()){mirror=c.mirrorDepth;mirror->AddRef();}
            IDirect3DTexture9* stockParent=nullptr,*mirrorParent=nullptr;
            D3DSURFACE_DESC sd{},md{};auto id=c.depthTextureId;
            const bool ok=mirror&&same()&&R7DepthTextureStockProof(device,stock,id,&stockParent,sd)&&
                stockParent==input&&same()&&R7DepthTextureParent(device,mirror,&mirrorParent,md)&&
                mirrorParent==c.mirrorDepthTexture&&same()&&sd.Width==md.Width&&sd.Height==md.Height&&
                sd.Format==md.Format&&(deferAttachments||R7DepthTextureUnbound(device,stock,same,mirror))&&same();
            ReleaseCom(stockParent);ReleaseCom(mirror);ReleaseCom(stock);
            if(ok&&same()){
                if(layout)*layout=OutRunVR::DinoSidecar::NativeAuxiliaryAttachmentLayout::From(sd);
                *replacement=mirrorParent;mirrorParent=nullptr;
            }
            ReleaseCom(mirrorParent);
            if(!*replacement||!same()||!R7SceneDepthReceiptAliasesExact(entry)){
                ReleaseCom(*replacement);if(layout)*layout={};return false;
            }
            return true;
        }
        // Common physical depth endpoint proof for bound retained Z and
        // the final raster publication. The owner may be a depth-only RT0;
        // its color validity is deliberately irrelevant to the depth lease.
        template<class Copy,class Current>
        bool R7SceneRetainedDepthProof(IDirect3DDevice9* device,const Copy& entry,Current current,
            OutRunVR::DinoSidecar::NativeAuxiliaryAttachmentLayout& layout) noexcept
        {
            using Layout=OutRunVR::DinoSidecar::NativeAuxiliaryAttachmentLayout;
            layout={};
            const auto c=entry;
            auto same=[&](){return current()&&entry.stock==c.stock&&entry.mirror==c.mirror&&entry.id==c.id&&
                entry.epoch==c.epoch&&entry.boundary==c.boundary&&entry.depthSerial==c.depthSerial&&
                entry.stockDepth==c.stockDepth&&entry.mirrorDepth==c.mirrorDepth&&
                entry.stockDepthTexture==c.stockDepthTexture&&entry.mirrorDepthTexture==c.mirrorDepthTexture&&
                entry.depthTextureId==c.depthTextureId&&entry.depthTextureEpoch==c.depthTextureEpoch;};
            if(!same()||!c.stock||!c.mirror||!c.id||!c.depthSerial||c.epoch!=PresentEpoch||
                c.boundary!=R7CandidateBoundarySerial||!c.stockDepth||!c.mirrorDepth||
                c.stockDepth==c.mirrorDepth)return false;
            if(c.stockDepthTexture){
                IDirect3DBaseTexture9* replacement=nullptr;
                const bool ok=R7SceneDepthSamplerProof(device,entry,c.stockDepthTexture,&replacement,same,true,&layout)&&
                    replacement==c.mirrorDepthTexture;
                ReleaseCom(replacement);
                return ok&&same()&&R7SceneDepthReceiptAliasesExact(entry);
            }
            if(c.mirrorDepthTexture||c.depthTextureId||c.depthTextureEpoch)return false;
            R7AuxiliaryFillProof proof{c.id,c.epoch,ExternalAtomicCandidates.generation,c.boundary,R7AuxiliaryContentSerial};
            proof.surface=c.stock;
            D3DSURFACE_DESC a{},b{};IDirect3DDevice9* owner=nullptr;
            auto* stock=c.stockDepth;stock->AddRef();
            IDirect3DSurface9* mirror=nullptr;
            if(same()){mirror=c.mirrorDepth;mirror->AddRef();}
            const bool ok=mirror&&same()&&R7AuxiliaryDepthIdentity(device,proof,stock,a)&&same()&&
                SUCCEEDED(mirror->GetContainer(IID_IDirect3DDevice9,reinterpret_cast<void**>(&owner)))&&owner==device&&same()&&
                SUCCEEDED(mirror->GetDesc(&b))&&same()&&b.Usage==D3DUSAGE_DEPTHSTENCIL&&b.Pool==D3DPOOL_DEFAULT;
            ReleaseCom(owner);ReleaseCom(mirror);ReleaseCom(stock);
            layout=Layout::From(a);
            return ok&&same()&&layout.Same(Layout::From(b));
        }
        // Color RTTs obey the same detached-input rule as depth. A cached
        // receipt alone cannot authorize feedback through a physically bound
        // MRT or a private texture whose actual parent/device has changed.
        template<class Copy,class Current>
        bool R7SceneColorSamplerProof(IDirect3DDevice9* device,const Copy& entry,
            IDirect3DBaseTexture9* input,IDirect3DBaseTexture9** replacement,Current current,
            bool deferAttachments=false,
            OutRunVR::DinoSidecar::NativeAuxiliaryAttachmentLayout* layout=nullptr) noexcept
        {
            if(!replacement)return false;
            *replacement=nullptr;
            if(layout)*layout={};
            const auto c=entry;
            auto same=[&](){return current()&&entry.stock==c.stock&&entry.mirror==c.mirror&&
                entry.stockTexture==c.stockTexture&&entry.mirrorTexture==c.mirrorTexture&&
                entry.id==c.id&&entry.epoch==c.epoch&&entry.boundary==c.boundary&&entry.colorValid==c.colorValid;};
            if(!same()||!c.colorValid||!c.id||c.epoch!=PresentEpoch||
                c.boundary!=R7CandidateBoundarySerial||!c.stock||!c.mirror||
                !c.stockTexture||!c.mirrorTexture||input!=c.stockTexture||
                c.stock==c.mirror||c.stockTexture==c.mirrorTexture)return false;
            auto* stock=c.stock;stock->AddRef();
            IDirect3DSurface9* mirror=nullptr,*level=nullptr;
            if(same()){mirror=c.mirror;mirror->AddRef();}
            IDirect3DTexture9* parent=nullptr,*stockParent=nullptr;
            IDirect3DDevice9* stockDevice=nullptr,*mirrorDevice=nullptr;
            D3DSURFACE_DESC sd{},md{};
            const bool ok=mirror&&same()&&R7SceneSurfaceProof(device,stock,c.id,&stockParent)&&
                stockParent==c.stockTexture&&same()&&SUCCEEDED(stockParent->GetDevice(&stockDevice))&&stockDevice==device&&
                same()&&SUCCEEDED(mirror->GetContainer(IID_IDirect3DTexture9,
                    reinterpret_cast<void**>(&parent)))&&parent==c.mirrorTexture&&same()&&
                parent->GetLevelCount()==1&&same()&&SUCCEEDED(parent->GetDevice(&mirrorDevice))&&
                mirrorDevice==device&&same()&&SUCCEEDED(parent->GetSurfaceLevel(0,&level))&&
                level==mirror&&same()&&SUCCEEDED(stock->GetDesc(&sd))&&same()&&
                SUCCEEDED(mirror->GetDesc(&md))&&same()&&sd.Width&&sd.Height&&
                sd.Width==md.Width&&sd.Height==md.Height&&sd.Format==md.Format&&
                sd.Usage==D3DUSAGE_RENDERTARGET&&md.Usage==D3DUSAGE_RENDERTARGET&&
                sd.Pool==D3DPOOL_DEFAULT&&md.Pool==D3DPOOL_DEFAULT&&
                sd.MultiSampleType==D3DMULTISAMPLE_NONE&&md.MultiSampleType==D3DMULTISAMPLE_NONE&&
                !sd.MultiSampleQuality&&!md.MultiSampleQuality&&
                (deferAttachments||R7AuxiliaryUnbound(device,stock,mirror))&&same();
            ReleaseCom(level);ReleaseCom(stockDevice);ReleaseCom(mirrorDevice);ReleaseCom(stockParent);
            ReleaseCom(mirror);ReleaseCom(stock);
            if(ok&&same()){
                if(layout)*layout=OutRunVR::DinoSidecar::NativeAuxiliaryAttachmentLayout::From(sd);
                *replacement=parent;parent=nullptr;
            }
            ReleaseCom(parent);return *replacement&&same();
        }
        // Binding-only eye selection for the first raw graph. A mixed
        // registry needs real current evidence; a single-eye registry is
        // sufficient only for attachment admission, never for a pixel seed.
        template<class Current>
        unsigned R7FirstRawSceneColorDomain(IDirect3DDevice9* device,UINT slots,
            IDirect3DSurface9* const* before,IDirect3DSurface9* const* after,
            unsigned preferred,Current current) noexcept
        {
            auto& pair=ExternalAtomicCandidates;
            constexpr unsigned count=sizeof(pair.sceneCopies)/sizeof(pair.sceneCopies[0]);
            if(!slots||slots>4||!current()||slots!=pair.simultaneousTargets)return count;
            auto live=[&](unsigned j){
                const auto& c=pair.sceneCopies[j];
                return c.stock&&c.mirror&&c.stockTexture&&c.mirrorTexture&&c.colorValid&&c.id&&
                    c.epoch==PresentEpoch&&c.boundary==R7CandidateBoundarySerial;
            };
            unsigned available[2]{count,count},eye=2,selected=count,verified=0;
            for(unsigned j=0;j<count;++j)if(live(j))available[j%2]=j;
            auto inGraph=[&](IDirect3DSurface9* surface){
                for(UINT n=0;n<slots;++n)if(surface&&(before[n]==surface||after[n]==surface))return true;
                return false;
            };
            auto prove=[&](unsigned j,bool sampled){
                if(j>=count||!current()||!live(j)||(eye<2&&eye!=j%2))return false;
                const auto& c=pair.sceneCopies[j];
                if(inGraph(c.mirror)||(sampled&&inGraph(c.stock)))return false;
                if(!(verified&(1u<<j))){
                    IDirect3DBaseTexture9* replacement=nullptr;
                    const auto serial=c.serial,id=c.id;
                    const bool ok=R7SceneColorSamplerProof(device,c,c.stockTexture,&replacement,current,true)&&
                        replacement==c.mirrorTexture&&current()&&R7AuxiliaryUnbound(device,c.mirror);
                    ReleaseCom(replacement);
                    if(!ok||!current()||!live(j)||c.id!=id||c.serial!=serial)return false;
                    verified|=1u<<j;
                }
                eye=j%2;selected=j;return current();
            };
            // A bound current MRT is ownership evidence, but no texture may
            // simultaneously feed either the old or prospective output graph.
            for(UINT n=0;n<slots;++n)for(auto* rt:{before[n],after[n]}){
                if(!rt)continue;
                unsigned match=count;
                for(unsigned j=0;j<count;++j){
                    const auto& c=pair.sceneCopies[j];
                    if(rt==c.mirror||rt==c.stockDepth||rt==c.mirrorDepth)return count;
                    if(rt!=c.stock||!live(j))continue;
                    if(match!=count)return count;
                    match=j;
                }
                if(match!=count&&!prove(match,false))return count;
            }
            for(DWORD k=0;k<21;++k){
                IDirect3DBaseTexture9* texture=nullptr;
                bool ok=current()&&SUCCEEDED(device->GetTexture(k<16?k:D3DDMAPSAMPLER+k-16,&texture))&&current();
                unsigned match=count;
                if(ok&&texture)for(unsigned j=0;j<count;++j){
                    const auto& c=pair.sceneCopies[j];
                    if(texture==c.mirrorTexture||texture==c.mirrorDepthTexture||texture==c.stockDepthTexture){ok=false;break;}
                    if(texture!=c.stockTexture)continue;
                    if(match!=count||!live(j)){ok=false;break;}
                    match=j;
                }
                if(ok&&match!=count)ok=prove(match,true);
                ReleaseCom(texture);
                if(!ok||!current())return count;
            }
            if(eye==2){
                if((available[0]==count)==(available[1]==count))return count;
                selected=available[0]!=count?available[0]:available[1];
            }
            if(preferred<count){
                if(!live(preferred)||(eye<2&&preferred%2!=eye)||preferred%2!=selected%2)return count;
                selected=preferred;
            }
            return prove(selected,false)&&current()?selected:count;
        }
        // Run only within the private eye attachment transaction. Capture
        // actual samplers (including vertex/displacement slots), not shadows
        // that state blocks can bypass. Unknown RTTs cannot prove scene pixels.
        template<class Draw>
        HRESULT R7ExecuteSceneSamplerDraw(IDirect3DDevice9* device,unsigned eye,
            Draw& draw,bool& dirty,bool auxiliary=false,IDirect3DBaseTexture9* forbidden=nullptr,
            IDirect3DBaseTexture9* const* otherOutputs=nullptr,unsigned outputCount=0,
            OutRunVR::DinoSidecar::NativeAuxiliaryInputGraph* nativeInputs=nullptr,
            R7NativeStockSamplerIdentity* stockIdentity=nullptr,
            bool (*validateOutputs)(void*)=nullptr,void* outputContext=nullptr) noexcept
        {
            if(nativeInputs)*nativeInputs={};
            if(stockIdentity&&stockIdentity->mask)return E_FAIL;
            auto& pair=ExternalAtomicCandidates;
            const auto generation=pair.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            const auto serial=R7AuxiliaryContentSerial;
            const auto writer=OutRunVR::InternalWvp::Serial();
            const R7NativeAuxiliaryStamp nativeStamp{};
            const DWORD mask=pair.sceneSamplerMask;
            const UINT count=pair.simultaneousTargets;
            auto owner=[&](){return pair.device==device&&pair.generation==generation;};
            auto sameFrame=[&](){return owner()&&PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary;};
            auto current=[&](){return sameFrame()&&OutRunVR::InternalWvp::Serial()==writer&&
                nativeStamp.Allowed()&&eye<2&&ExternalAtomicReplayEpoch==epoch&&
                R7AuxiliaryContentSerial==serial&&mask==pair.sceneSamplerMask&&
                count==pair.simultaneousTargets&&
                !FrameStereoIncomplete&&!FrameRightDrawFailed&&pair.sceneTransferInFlight==auxiliary&&
                !OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire)&&
                ActiveOcclusionQueries.load(std::memory_order_acquire)==0;};
            struct Binding {DWORD slot=0;IDirect3DBaseTexture9* stock=nullptr;
                IDirect3DBaseTexture9* replacement=nullptr;
                IDirect3DSurface9* source=nullptr,*mirror=nullptr;
                unsigned first=0,sceneIndex=~0u;
                std::uint64_t sceneId=0,sceneDepthSerial=0;
                IDirect3DBaseTexture9* sceneStock=nullptr,*sceneMirror=nullptr; // identities only
                std::uint8_t sceneRole=0;
                OutRunVR::DinoSidecar::NativeSharedAuxiliaryInput sharedIdentity{};
                OutRunVR::DinoSidecar::NativeAuxiliaryAttachmentLayout layout{};
                bool depth=false,shared=false,touched=false,captured=false;} bindings[21]{};
            bool ok=count&&count<=4&&current()&&(mask&0xffffu)==0xffffu&&!(mask&~0x1fffffu),changed=false;
            for(DWORD i=0;i<21&&ok;++i){
                if(!(mask&(1u<<i)))continue;
                auto& b=bindings[i];b.slot=i<16?i:D3DDMAPSAMPLER+(i-16);b.captured=true;b.first=i;
                ok=SUCCEEDED(device->GetTexture(b.slot,&b.stock))&&current();
                if(!ok||!b.stock)continue;
                if(b.stock==forbidden){ok=false;continue;}
                for(unsigned n=0;n<outputCount;++n)if(b.stock==otherOutputs[n])ok=false;
                if(!ok)continue;
                bool alreadyProven=false;
                for(DWORD prev=0;prev<i;++prev)if(bindings[prev].captured&&bindings[prev].stock==b.stock){
                    b.first=bindings[prev].first;
                    // One canonical proof owns the replacement COM ref
                    // across ALL aliased slots. Keep every actual stock
                    // GetTexture ref and every slot setter/readback intact.
                    b.replacement=bindings[b.first].replacement;
                    alreadyProven=true;break;
                }
                if(alreadyProven){ok=current();continue;}
                const auto* selected=&pair.sceneCopies[0];
                bool matched=false,tainted=false,privateInput=false,ambiguous=false,depthMatch=false;
                for(unsigned j=0;j<sizeof(pair.sceneCopies)/sizeof(pair.sceneCopies[0]);++j){
                    const auto& entry=pair.sceneCopies[j];
                    if(b.stock==entry.stockTexture||b.stock==entry.stockDepthTexture){
                        if(b.stock==entry.stockTexture&&b.stock==entry.stockDepthTexture)ambiguous=true;
                        tainted=true;
                        // Multiple stale same-eye depth leases may remain
                        // allocated; only a published depth receipt can win.
                        const bool depth=b.stock==entry.stockDepthTexture;
                        if(j%2==eye&&(!depth||entry.depthTextureEpoch==epoch)){
                            if(matched)ambiguous=true;
                            selected=&entry;matched=true;depthMatch=depth;
                        }
                    }
                    if(b.stock==entry.mirrorTexture||b.stock==entry.mirrorDepthTexture)privateInput=true;
                }
                const auto& c=*selected;
                if(matched&&!privateInput&&!ambiguous)
                    b.sceneRole=OutRunVR::DinoSidecar::NativeSceneCopyRole(
                        static_cast<unsigned>(selected-&pair.sceneCopies[0]));
                if(matched&&!privateInput&&!ambiguous&&depthMatch){
                    ok=R7SceneDepthSamplerProof(device,c,b.stock,&b.replacement,current,true,nativeInputs?&b.layout:nullptr)&&current();
                    if(ok){b.source=c.stockDepth;b.mirror=c.mirrorDepth;b.depth=true;}
                }else if(matched&&!privateInput&&!ambiguous){
                    // Unlike the standalone immediate-copy serial, this
                    // immutable snapshot survives ordinary main-eye rasters.
                    // Every explicit writer and offscreen attachment owner
                    // retires the epoch before it can mutate this texture.
                    ok=R7SceneColorSamplerProof(device,c,b.stock,&b.replacement,current,true,nativeInputs?&b.layout:nullptr)&&current();
                    if(ok){b.source=c.stock;b.mirror=c.mirror;}
                }else if(tainted||privateInput)ok=false;
                if(ok&&matched&&!privateInput&&!ambiguous){
                    b.sceneIndex=static_cast<unsigned>(selected-&pair.sceneCopies[0]);
                    b.sceneId=b.depth?c.depthTextureId:c.id;b.sceneDepthSerial=c.depthSerial;
                    b.sceneStock=b.stock;b.sceneMirror=b.replacement;
                }
                if(!matched&&!tainted&&!privateInput){
                    // Ordinary sampled cube/volume assets need no eye
                    // substitution. Reject renderable/depth and unknown types.
                    const auto type=b.stock->GetType();
                    DWORD usage=0;ok=current();
                    if(ok&&type==D3DRTYPE_TEXTURE){
                        D3DSURFACE_DESC desc{};
                        ok=SUCCEEDED(static_cast<IDirect3DTexture9*>(b.stock)->GetLevelDesc(0,&desc));
                        usage=desc.Usage;
                    }else if(ok&&type==D3DRTYPE_CUBETEXTURE){
                        D3DSURFACE_DESC desc{};
                        ok=SUCCEEDED(static_cast<IDirect3DCubeTexture9*>(b.stock)->GetLevelDesc(0,&desc));
                        usage=desc.Usage;
                    }else if(ok&&type==D3DRTYPE_VOLUMETEXTURE){
                        D3DVOLUME_DESC desc{};
                        ok=SUCCEEDED(static_cast<IDirect3DVolumeTexture9*>(b.stock)->GetLevelDesc(0,&desc));
                        usage=desc.Usage;
                    }else ok=false;
                    ok=ok&&current()&&!(usage&D3DUSAGE_DEPTHSTENCIL);
                    if(ok&&(usage&D3DUSAGE_RENDERTARGET)){
                        b.shared=true;
                        ok=type==D3DRTYPE_TEXTURE&&R7SharedSamplerTextureCurrent(device,
                            static_cast<IDirect3DTexture9*>(b.stock),&b.source,nativeInputs?&b.sharedIdentity:nullptr)&&current();
                    }
                }
            }
            // A later getter/Release may replace a receipt without changing
            // the outer frame serial. Compare canonical identities in memory;
            // aliases still share one proof and no extra COM getter is needed.
            auto sceneInputsCurrent=[&](){
                if(!current())return false;
                for(const auto& b:bindings)if(b.sceneIndex!=~0u){
                    const auto& c=pair.sceneCopies[b.sceneIndex];
                    if(c.boundary!=boundary)return false;
                    if(b.depth){
                        if(!R7SceneDepthReceiptAliasesExact(c)||c.depthTextureEpoch!=epoch||
                            c.depthTextureId!=b.sceneId||c.depthSerial!=b.sceneDepthSerial||
                            c.stockDepth!=b.source||c.mirrorDepth!=b.mirror||c.stockDepthTexture!=b.sceneStock||
                            c.mirrorDepthTexture!=b.sceneMirror)return false;
                    }else if(c.epoch!=epoch||!c.colorValid||c.id!=b.sceneId||c.stock!=b.source||c.mirror!=b.mirror||
                        c.stockTexture!=b.sceneStock||c.mirrorTexture!=b.sceneMirror)return false;
                }
                return current();
            };
            // Verify the entire mixed scene input graph in one physical
            // attachment walk, before any sampler mutation and again at the
            // raster boundary. Duplicate slots share the first proof.
            // The pair owns these surfaces while current() holds; no retired
            // surface is dereferenced by this pointer-identity scan.
            auto detached=[&](){
                if(!sceneInputsCurrent())return false;
                bool any=false,depth=false;
                auto eligible=[&](IDirect3DSurface9* surface){
                    if(!surface||surface==BackBuffer||surface==RightEyeSurface||
                        surface==TrackedDepthStencil||surface==RightEyeDepth)return false;
                    for(unsigned e=0;e<2;++e)
                        if(surface==pair.provenLiveColor[e]||surface==pair.provenLiveDepth[e]||
                            surface==pair.eyes[e].color||surface==pair.eyes[e].depth)return false;
                    return true;
                };
                for(const auto& b:bindings)if(b.source){
                    if(!eligible(b.source)||(!b.shared&&(!eligible(b.mirror)||b.source==b.mirror)))return false;
                    any=true;depth|=b.depth;
                }
                if(!any)return sceneInputsCurrent();
                auto aliases=[&](IDirect3DSurface9* bound){
                    if(!bound)return false;
                    for(const auto& b:bindings)if(bound==b.source||bound==b.mirror)return true;
                    return false;
                };
                if(!count||count>4||!current())return false;
                for(UINT slot=0;slot<count;++slot){
                    if(!current())return false;
                    IDirect3DSurface9* bound=nullptr;
                    const HRESULT hr=device->GetRenderTarget(slot,&bound);
                    const bool valid=(SUCCEEDED(hr)&&bound&&!aliases(bound))||
                        (slot&&hr==D3DERR_NOTFOUND&&!bound);
                    ReleaseCom(bound);
                    if(!valid||!current())return false;
                }
                if(depth){
                    IDirect3DSurface9* bound=nullptr;
                    const HRESULT hr=device->GetDepthStencilSurface(&bound);
                    const bool valid=bound?(SUCCEEDED(hr)&&!aliases(bound)):hr==D3DERR_NOTFOUND;
                    ReleaseCom(bound);
                    if(!valid||!current())return false;
                }
                return sceneInputsCurrent();
            };
            const bool completeCapture=ok&&sceneInputsCurrent();
            OutRunVR::DinoSidecar::NativeAuxiliaryInputGraph inputs{};
            if(nativeInputs&&completeCapture){
                inputs.captured=true;
                for(unsigned i=0;i<21;++i){
                    const auto& b=bindings[i];
                    if(!b.captured||!b.stock)continue;
                    const unsigned first=b.first;
                    const auto& source=bindings[first];
                    if(!source.source)continue;
                    const auto bit=std::uint32_t{1}<<i;
                    if(source.shared){
                        inputs.shared|=bit;inputs.sharedInputs[i]=source.sharedIdentity;
                    }
                    else{
                        if(!source.sceneRole||source.sceneRole>4){ok=false;break;}
                        if(source.depth){
                            inputs.depth|=bit;inputs.sampledDepth[source.sceneRole-1]=source.layout;
                        }else{
                            inputs.color|=bit;inputs.sampledColor[source.sceneRole-1]=source.layout;
                        }
                    }
                    inputs.aliases[i]=static_cast<std::uint8_t>(first+1);
                    inputs.sceneRoles[i]=source.sceneRole;
                }
            }
            bool substitutes=false;
            for(const auto& b:bindings)substitutes|=b.replacement!=nullptr;
            ok=ok&&completeCapture&&(!substitutes||detached());
            for(auto& b:bindings)if(ok&&b.replacement){
                b.touched=true;changed=true;
                ok=sceneInputsCurrent()&&SUCCEEDED(device->SetTexture(b.slot,b.replacement))&&sceneInputsCurrent();
            }
            auto verify=[&](bool privateBindings,bool recover){
                bool all=true;
                for(auto& b:bindings){
                    if(!b.captured)continue;
                    if(!sameFrame())return false;
                    IDirect3DBaseTexture9* actual=nullptr;
                    const HRESULT hr=device->GetTexture(b.slot,&actual);
                    const bool match=SUCCEEDED(hr)&&actual==(privateBindings&&b.touched&&b.replacement?b.replacement:b.stock);
                    ReleaseCom(actual);
                    if(!sameFrame())return false;
                    if(!match){
                        all=false;
                        // A callback may mutate a slot that this transaction
                        // did not substitute. Recover that exact saved stock
                        // binding too, including failed physical getters.
                        if(recover){b.touched=true;changed=true;}
                    }
                }
                return all&&sameFrame();
            };
            HRESULT hr=E_FAIL;
            // Output proof itself calls driver getters and releases refs.
            // Run it before the final input readback. The physical caller
            // still guards its destination immediately at the draw edge.
            const bool graphReady=ok&&current()&&detached();
            const bool outputsReady=graphReady&&current()&&
                (!validateOutputs||validateOutputs(outputContext));
            // A failed output proof or setter can mutate an unrelated
            // sampler even when no substitution was attempted. Recover all
            // captured stock slots; an uninstalled replacement is not an
            // expected binding on the rejected path.
            const bool bindingsReady=completeCapture&&sameFrame()&&verify(true,true);
            const bool attempted=outputsReady&&bindingsReady&&sceneInputsCurrent();
            if(attempted)hr=draw();
            bool rasterOk=SUCCEEDED(hr)&&current();
            // Attachment inspection after the raster may itself change a
            // sampler. Check it before the final input scan, including when
            // that inspection failed. No successful receipt escapes a
            // mismatch observed at either boundary.
            if(attempted&&rasterOk&&!detached())rasterOk=false;
            if(attempted&&sameFrame()&&!verify(true,true))rasterOk=false;
            if(changed){
                // A failed setter may still have changed a binding. Restore
                // every attempted slot, even if an earlier restore fails.
                const auto recoveryEpoch=PresentEpoch,recoveryBoundary=R7CandidateBoundarySerial;
                auto recovery=[&](){return owner()&&PresentEpoch==recoveryEpoch&&
                    R7CandidateBoundarySerial==recoveryBoundary&&
                    (sameFrame()||ExternalAtomicReplayEpoch!=PresentEpoch);};
                for(auto& b:bindings)if(b.touched){
                    if(!recovery())break;
                    if(!sameFrame()){
                        // Only undo our exact, still-installed private
                        // substitution, and only while the new frame is
                        // unclaimed. Identical pointers alone cannot prove
                        // ownership after a successor has been admitted.
                        if(!b.replacement)continue;
                        IDirect3DBaseTexture9* actual=nullptr;
                        const bool ours=SUCCEEDED(device->GetTexture(b.slot,&actual))&&actual==b.replacement;
                        ReleaseCom(actual);
                        if(!recovery())break;
                        if(!ours)continue;
                    }
                    if(FAILED(device->SetTexture(b.slot,b.stock))&&sameFrame())dirty=true;
                }
                if(sameFrame()){
                    const bool restored=verify(false,false);
                    if(!restored&&sameFrame())dirty=true;
                }
                if(!owner())dirty=true;
            }
            IDirect3DBaseTexture9* expectedStock[21]{};
            for(unsigned i=0;i<21;++i)expectedStock[i]=bindings[i].stock;
            if(stockIdentity&&!dirty&&rasterOk&&current()){
                stockIdentity->device=device;stockIdentity->generation=generation;
                stockIdentity->epoch=epoch;stockIdentity->boundary=boundary;
                stockIdentity->serial=serial;stockIdentity->mask=mask;
                for(unsigned i=0;i<21;++i){
                    stockIdentity->textures[i]=bindings[i].stock;
                    bindings[i].stock=nullptr;
                }
            }
            bool released=false;
            // All slot restoration and verification is finished. Drop
            // borrowed aliases before releasing their canonical lease.
            for(unsigned i=0;i<21;++i)
                if(bindings[i].first!=i)bindings[i].replacement=nullptr;
            for(auto& b:bindings){
                released|=(b.shared&&b.source)||b.replacement||b.stock;
                if(b.shared)ReleaseCom(b.source);
                ReleaseCom(b.replacement);ReleaseCom(b.stock);
            }
            // A late Release can escape the exact sampler restore even
            // with no new raster serial. Never run stock with that dirty
            // input. A null-only cleanup needs no extra physical reads.
            if(sameFrame()&&completeCapture&&released&&!dirty){
                const bool restored=R7StockSamplerBindingsMatch(device,mask,expectedStock,sameFrame);
                if(!restored&&sameFrame())dirty=true;
            }
            if(!owner())dirty=true;
            if(dirty||!rasterOk||!sceneInputsCurrent())return E_FAIL;
            if(nativeInputs)*nativeInputs=inputs;
            return hr;
        }
        // UP raster changes stream zero (and indexed UP changes indices).
        // Restore and physically verify those inputs before the stock call.
        template<class Draw,class Current>
        HRESULT R7SceneAuxiliaryInputDraw(IDirect3DDevice9* device,Draw& draw,bool up,bool indexed,
            bool& dirty,Current current) noexcept
        {
            if(!up)return draw();
            auto& pair=ExternalAtomicCandidates;const auto generation=pair.generation;
            const auto epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            auto owner=[&](){return pair.device==device&&pair.generation==generation;};
            auto sameFrame=[&](){return owner()&&PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary;};
            IDirect3DVertexBuffer9* vb=nullptr;IDirect3DIndexBuffer9* ib=nullptr;
            UINT offset=0,stride=0;
            const bool captured=current()&&SUCCEEDED(device->GetStreamSource(0,&vb,&offset,&stride))&&
                current()&&(!indexed||SUCCEEDED(device->GetIndices(&ib)))&&current();
            if(!captured){ReleaseCom(ib);ReleaseCom(vb);return E_FAIL;}
            const HRESULT hr=draw();
            // DrawPrimitiveUP clears stream zero; indexed UP also clears
            // indices. A newer owner can install new input state while the
            // old call is in flight. Never overwrite an explicitly reseeded
            // frame, even if its new input happens to be null. If only the
            // optional candidate was revoked, recover the old UP-cleared
            // slots, but not a different non-null input installed meanwhile.
            const auto recoveryEpoch=PresentEpoch,recoveryBoundary=R7CandidateBoundarySerial;
            const bool retired=!sameFrame();
            auto recovery=[&](){return owner()&&PresentEpoch==recoveryEpoch&&
                R7CandidateBoundarySerial==recoveryBoundary&&
                (!retired||ExternalAtomicReplayEpoch!=PresentEpoch);};
            const bool restoreStream=!retired||vb;
            const bool restoreIndex=indexed&&(!retired||ib);
            // Prove an unclaimed retired input immediately before its
            // own restore: the other input getter/setter can install a new
            // binding without advancing the frame or replay epoch.
            auto stillClearedStream=[&](){
                if(!retired)return true;
                IDirect3DVertexBuffer9* actual=nullptr;UINT o=0,s=0;
                const bool cleared=SUCCEEDED(device->GetStreamSource(0,&actual,&o,&s))&&!actual;
                ReleaseCom(actual);
                return cleared&&recovery();
            };
            auto stillClearedIndex=[&](){
                if(!retired)return true;
                IDirect3DIndexBuffer9* actual=nullptr;
                const bool cleared=SUCCEEDED(device->GetIndices(&actual))&&!actual;
                ReleaseCom(actual);
                return cleared&&recovery();
            };
            if(restoreStream&&recovery()&&stillClearedStream()&&FAILED(device->SetStreamSource(0,vb,vb?offset:0u,vb?stride:0u))&&sameFrame())dirty=true;
            if(restoreIndex&&recovery()&&stillClearedIndex()&&FAILED(device->SetIndices(ib))&&sameFrame())dirty=true;
            auto verify=[&](IDirect3DVertexBuffer9* expectedVb,IDirect3DIndexBuffer9* expectedIb){
                if(!sameFrame())return;
                IDirect3DVertexBuffer9* actual=nullptr;UINT actualOffset=0,actualStride=0;
                const bool streamOk=SUCCEEDED(device->GetStreamSource(0,&actual,&actualOffset,&actualStride))&&
                    actual==expectedVb&&(!expectedVb||(offset==actualOffset&&stride==actualStride));
                ReleaseCom(actual);
                if(sameFrame()&&!streamOk)dirty=true;
                if(indexed&&sameFrame()){
                    IDirect3DIndexBuffer9* actualIb=nullptr;
                    const bool indexOk=SUCCEEDED(device->GetIndices(&actualIb))&&actualIb==expectedIb;
                    ReleaseCom(actualIb);
                    if(sameFrame()&&!indexOk)dirty=true;
                }
            };
            verify(vb,ib);
            auto* const expectedVb=vb;auto* const expectedIb=ib;
            ReleaseCom(ib);ReleaseCom(vb);
            // Final Release may synchronously mutate a physical binding.
            // Verify only while the captured frame still owns the device.
            if(!dirty)verify(expectedVb,expectedIb);
            if(!owner())dirty=true;
            return dirty||!current()?E_FAIL:hr;
        }
        // Compare only Clear components that actually participate. Preserve
        // the exact depth bit pattern, including signed zero, without aliasing.
        OutRunVR::DinoSidecar::NativeAuxiliaryRasterShape R7SceneClearShape(
            DWORD flags,D3DCOLOR color,float z,DWORD stencil) noexcept
        {
            using namespace OutRunVR::DinoSidecar;
            std::uint32_t bits=0;
            static_assert(sizeof(bits)==sizeof(z));
            if(flags&D3DCLEAR_ZBUFFER)std::memcpy(&bits,&z,sizeof(bits));
            return {NativeAuxiliaryRasterKind::Clear,{static_cast<std::uint32_t>(flags),
                static_cast<std::uint32_t>((flags&D3DCLEAR_TARGET)?color:0u),bits,
                static_cast<std::uint32_t>((flags&D3DCLEAR_STENCIL)?stencil:0u)}};
        }
        // An early RT0 switch with secondary outputs still attached is
        // strictly a non-writing transition. Do not let a raw main draw
        // invalidate the receipt first and then infer a normal main eye.
        bool R7RetireMixedRawMainRaster(IDirect3DDevice9* device) noexcept
        {
            auto& pair=ExternalAtomicCandidates;
            const auto& proof=R7AuxiliaryFill;
            if(!InternalStereoPass||!IsGameDevice(device)||pair.device!=device||
                pair.sceneTransferInFlight||R7CandidateResetInFlight||R7VehicleStageInFlight||
                OutRunVR::DinoSidecar::ActiveExternalStereoMesh||!proof.Current()||
                !proof.rawIndependentOwner||!proof.independentReplacement||
                !proof.independentSlots||proof.independentSlots>4)return false;
            bool secondary=false;
            for(UINT n=1;n<proof.independentSlots;++n)secondary|=proof.independentColors[n]!=nullptr;
            if(!secondary)return false;
            auto* active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
            if(active&&active==proof.rawIndependentOwner&&active->key.Same(proof.rawIndependentKey))
                active->failed=true;
            pair.ClearSharedSamples();R7InvalidateSealedContent();ExternalAtomicReplayEpoch=0;
            return true;
        }
        // A raw native full Clear can initialize independent shared RTTs
        // without a pre-existing scene eye. Hold the physical owner and
        // reserve one native ticket; never infer an eye or duplicate Clear.
        template<class Clear>
        bool R7TryRawIndependentRaster(IDirect3DDevice9* device,Clear& clear,
            DWORD flags,bool full,D3DCOLOR color,float z,DWORD stencil,HRESULT& hr,bool rawStock=true) noexcept
        {
            using namespace OutRunVR::DinoSidecar;
            const bool isClear=flags!=0;
            const auto prior=R7AuxiliaryFill;
            const bool firstDepthOnly=prior.Current()&&prior.rawFirstIndependent&&prior.independentDepth&&
                (!isClear||(flags&D3DCLEAR_TARGET)==0);
            // A fully seeded first graph may continue through normal draws
            // and non-overlapping full clears while the original graph and
            // exact native owner survive. No ordinary mono acquisition.
            const bool normalSeededFirst=!rawStock&&prior.Current()&&prior.firstIndependentOrigin&&prior.samplerIndependent&&
                !prior.rawIndependentRtShadow&&!prior.rawIndependentDepthShadowPending&&!prior.independentReplacement;
            const bool retainFirstDepth=isClear&&(flags==D3DCLEAR_TARGET)&&prior.Current()&&
                (prior.rawFirstIndependent||normalSeededFirst)&&prior.independentDepth&&prior.depth==prior.independentDepth&&
                (prior.depthFlags&D3DCLEAR_ZBUFFER);
            const bool normalDepthReclear=normalSeededFirst&&isClear&&prior.independentDepth&&!(flags&D3DCLEAR_TARGET);
            if(InternalStereoPass!=rawStock||(!rawStock&&((!isClear&&!firstDepthOnly&&!normalSeededFirst)||!prior.Current()||
                !prior.rawIndependentOwner||(prior.samplerIndependent&&!normalSeededFirst&&
                    !(prior.rawIndependentDepthAdopted&&prior.independentDepth))))||(isClear&&(!full||(!(flags&D3DCLEAR_TARGET)&&!firstDepthOnly&&!normalDepthReclear)||
                (flags&~(D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL))))||
                !IsGameDevice(device)||TargetIsBackBuffer()||ActiveExternalStereoMesh||
                R7CandidateResetInFlight||R7VehicleStageInFlight||
                FrameStereoIncomplete||FrameRightDrawFailed||
                OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire)||
                ActiveOcclusionQueries.load(std::memory_order_acquire))return false;
            auto* const shadowRt=TrackedRenderTarget;
            auto* const shadowZ=TrackedDepthStencil;
            const bool rawRtTransition=rawStock&&prior.Current()&&prior.rawIndependentRtShadow&&
                prior.rawIndependentRtShadow==shadowRt&&!prior.independentReplacement&&
                (!prior.independentDepth||prior.rawIndependentDepthAdopted)&&prior.independentColors[0]==prior.surface;
            // Unknown raw draws must not incur an additional driver scan.
            // Only an already initialized, uninterrupted shared graph can
            // extend; a full Clear can establish the first receipt.
            if(!isClear&&(!R7AuxiliaryFill.Current()||!R7AuxiliaryFill.awaitingUnbind||
                (!R7AuxiliaryFill.samplerIndependent&&!(firstDepthOnly&&prior.depth==prior.independentDepth&&
                    (prior.depthFlags&D3DCLEAR_ZBUFFER)))||!R7AuxiliaryFill.independentSlots||
                R7AuxiliaryFill.independentReplacement||(!rawRtTransition&&R7AuxiliaryFill.surface!=shadowRt)))return false;
            const ScopedNativeAuxiliaryRasterShape shape(isClear?R7SceneClearShape(flags,color,z,stencil):
                ActiveNativeAuxiliaryRasterShape);
            const R7NativeAuxiliaryStamp native{};
            auto& pair=ExternalAtomicCandidates;
            if(!native.NeedsPhysicalTicket()||!native.shape.Known()||!native.Allowed()||pair.device!=device||
                pair.sceneTransferInFlight||!PresentEpoch||ExternalAtomicReplayEpoch!=PresentEpoch)return false;
            R7SceneTransferScope transfer(pair);
            const auto generation=pair.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            const auto writer=OutRunVR::InternalWvp::Serial();
            auto sameOwner=[&](){return pair.device==device&&pair.generation==generation&&
                PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary;};
            auto current=[&](std::uint64_t serial){return sameOwner()&&transfer.Current()&&
                InternalStereoPass==rawStock&&!ActiveExternalStereoMesh&&!R7CandidateResetInFlight&&!R7VehicleStageInFlight&&
                ExternalAtomicReplayEpoch==epoch&&R7AuxiliaryContentSerial==serial&&
                TrackedRenderTarget==shadowRt&&TrackedDepthStencil==shadowZ&&
                OutRunVR::InternalWvp::Serial()==writer&&native.Allowed()&&sameOwner()&&
                transfer.Current()&&ExternalAtomicReplayEpoch==epoch&&R7AuxiliaryContentSerial==serial;};
            std::uint64_t ticket=0;
            auto retire=[&](){
                if(!sameOwner())return;
                ExternalAtomicReplayEpoch=0;
                auto* active=ActiveNativeVehicleStockReplay;
                if(active&&active==native.replay&&active->key.Same(native.key)){
                    // Abandon only our own failed physical reservation.
                    // A successor ticket/queue must never be cleared.
                    if(ticket&&active->openRasterTicket==ticket)active->openRasterTicket=0;
                    active->failed=true;
                }
            };
            // After a verified raw Z detach, the outer owner's tracked Z
            // may still name the old INTZ. Only the same native receipt can
            // extend or re-clear that exact physically depthless graph.
            const bool adoptedDepthOwner=prior.rawIndependentDepthAdopted&&prior.independentDepth&&
                (prior.rawIndependentDepthShadowPending?(rawStock&&shadowZ==prior.rawIndependentDepthShadow):
                    prior.independentDepth==shadowZ);
            const bool detachedZOwner=rawStock&&prior.rawIndependentDepthShadowPending&&
                !prior.independentDepth&&!prior.rawIndependentDepthAdopted&&prior.rawIndependentDepthShadow&&
                shadowZ==prior.rawIndependentDepthShadow;
            const bool detachedGraphOwner=prior.Current()&&prior.awaitingUnbind&&(prior.samplerIndependent||isClear||firstDepthOnly)&&
                prior.independentSlots&&prior.rawIndependentOwner==native.replay&&
                native.key.Same(prior.rawIndependentKey)&&(!prior.independentDepth||adoptedDepthOwner)&&
                !prior.independentReplacement&&(prior.independentColors[0]==shadowRt||rawRtTransition)&&
                (!prior.rawIndependentRtShadow||rawRtTransition)&&
                (!prior.rawIndependentDepthShadowPending||adoptedDepthOwner||detachedZOwner);
            R7IndependentStockRaster stock;
            stock.Capture(device,sameOwner,true,detachedGraphOwner,prior.independentColors[0],prior.independentDepth);
            if(!sameOwner()){hr=E_FAIL;return true;}
            if(stock.CandidateEvidenceMissing())return false;
            auto decline=[&](){
                if(!sameOwner()||!stock.Verify(device,sameOwner)){
                    retire();hr=E_FAIL;return true;
                }
                if(prior.Current()&&prior.rawIndependentOwner&&(!prior.samplerIndependent||normalSeededFirst))retire();
                return false;
            };
            const auto before=R7AuxiliaryContentSerial;
            if(!current(before))return decline();
            if((prior.rawFirstIndependent||normalSeededFirst)&&((!isClear&&!firstDepthOnly&&!normalSeededFirst)||!detachedGraphOwner||
                prior.firstIndependentGroup!=native.group||prior.firstIndependentEntry!=native.entry||
                prior.firstIndependentDepth!=native.depth))return decline();
            auto detachedGraph=[&](const R7AuxiliaryFillProof& p,std::uint64_t serial){
                if(!detachedGraphOwner||!current(serial)||!R7AuxiliaryCreationCovered||
                    !R7CandidateReadbackCovered||!StereoBaseCallbacksArmed.load(std::memory_order_acquire)||
                    !p.Current()||p.independentReplacement||(p.independentDepth&&!adoptedDepthOwner)||
                    p.rawIndependentOwner!=native.replay||!native.key.Same(p.rawIndependentKey))return false;
                D3DSURFACE_DESC desc{};
                auto* rt=p.independentColors[0];
                return rt&&(rt==shadowRt||(rawRtTransition&&rt==prior.independentColors[0]))&&
                    R7IndependentMrtMatches(device,p,p.independentDepth,4,nullptr,true,rawStock)&&current(serial)&&
                    SUCCEEDED(rt->GetDesc(&desc))&&current(serial)&&desc.Width&&desc.Height&&
                    // A full Clear already initialized the entire color.
                    // Subsequent Draw may use bounded partial coverage;
                    // compare exact captured geometry before/after raster.
                    stock.viewport.Width&&stock.viewport.Height&&stock.viewport.X<desc.Width&&
                    stock.viewport.Y<desc.Height&&stock.viewport.Width<=desc.Width-stock.viewport.X&&
                    stock.viewport.Height<=desc.Height-stock.viewport.Y&&
                    (!isClear||(!stock.viewport.X&&!stock.viewport.Y&&stock.viewport.Width==desc.Width&&
                        stock.viewport.Height==desc.Height&&!stock.scissor.left&&!stock.scissor.top&&
                        static_cast<UINT>(stock.scissor.right)==desc.Width&&
                        static_cast<UINT>(stock.scissor.bottom)==desc.Height))&&
                    stock.scissor.left>=0&&stock.scissor.top>=0&&
                    stock.scissor.right>stock.scissor.left&&stock.scissor.bottom>stock.scissor.top&&
                    static_cast<UINT>(stock.scissor.right)<=desc.Width&&
                    static_cast<UINT>(stock.scissor.bottom)<=desc.Height&&stock.Verify(device,sameOwner)&&current(serial);
            };
            auto graphMatches=[&](const R7AuxiliaryFillProof& p){
                if(p.rawFirstIndependent||p.firstIndependentOrigin){
                    auto valid=[&](){return current(p.serial);};
                    IDirect3DTexture9* parent=nullptr;D3DSURFACE_DESC desc{};
                    auto id=p.independentDepthTextureId;
                    bool exact=!p.independentDepth||((id?
                        (R7DepthTextureStockProof(device,p.independentDepth,id,&parent,desc)&&parent&&
                            parent==p.firstIndependentDepthParent&&id==p.independentDepthTextureId):
                        R7AuxiliaryDepthIdentity(device,p,p.independentDepth,desc))&&
                        desc.Format==p.rawIndependentDepthFormat&&valid());
                    exact=exact&&R7FirstIndependentBindingExact(device,p.independentSlots,p.independentColors,
                        p.independentIds,p.independentDepth,id,parent,valid);
                    ReleaseCom(parent);
                    if(!exact||!valid()||(id&&!R7FirstTaggedDepthExact(device,p.independentDepth,id,
                        p.firstIndependentDepthParent,valid)))return false;
                }
                return detachedGraphOwner?detachedGraph(p,p.serial):
                    R7SameIndependentMrt(p,R7CaptureIndependentMrt(device,true,rawStock));
            };
            auto proof=detachedGraphOwner?prior:R7CaptureIndependentMrt(device,true,rawStock);
            if(!proof.Current()||!current(before)||(!rawStock&&!detachedGraphOwner)||(detachedGraphOwner&&!graphMatches(proof)))return decline();
            if(!isClear){
                const auto previous=R7AuxiliaryFill;
                if(!previous.Current()||!previous.awaitingUnbind||(!previous.samplerIndependent&&!firstDepthOnly)||
                    previous.independentReplacement||!R7SameIndependentMrt(previous,proof)||
                    (previous.rawIndependentOwner&&(previous.rawIndependentOwner!=native.replay||
                        !native.key.Same(previous.rawIndependentKey))))return decline();
                proof=previous;
            }
            // This known depthless graph bypassed the fresh admission scan.
            // Forget any detached sampler credit for its actual output slots.
            if(detachedGraphOwner)for(UINT n=0;n<proof.independentSlots;++n)
                if(proof.independentColors[n])R7ForgetSharedSurface(device,proof.independentColors[n]);
            // A bound Z attachment must be fully initialized and retained.
            // INTZ is accepted only by its tagged level-zero owner proof.
            IDirect3DSurface9* depth=nullptr;
            const DWORD depthFlags=isClear&&!retainFirstDepth?flags&(D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL):proof.depthFlags;
            std::uint64_t depthTextureId=0;
            auto adoptedDepthExact=[&](std::uint64_t serial){
                if(!adoptedDepthOwner)return true;
                D3DSURFACE_DESC desc{};std::uint64_t id=0;
                return current(serial)&&R7AuxiliaryDepthIdentity(device,proof,proof.independentDepth,desc,true,&id)&&
                    id==prior.independentDepthTextureId&&desc.Format==prior.rawIndependentDepthFormat&&current(serial);
            };
            if(proof.independentDepth){
                if(!adoptedDepthExact(before)||!R7CaptureAuxiliaryDepthClear(device,proof,depthFlags,depth,true,&depthTextureId,isClear)||
                    depth!=proof.independentDepth||!current(before)||
                    (!isClear&&(depth!=proof.depth||depthTextureId!=proof.independentDepthTextureId)))return decline();
            }else if(depthFlags)return decline();
            constexpr D3DRENDERSTATETYPE masks[4]{D3DRS_COLORWRITEENABLE,D3DRS_COLORWRITEENABLE1,
                D3DRS_COLORWRITEENABLE2,D3DRS_COLORWRITEENABLE3};
            auto colorDisabled=[&](std::uint64_t serial){
                if(!firstDepthOnly||isClear)return true;
                for(UINT n=0;n<proof.independentSlots;++n)if(proof.independentColors[n]){
                    DWORD mask=~0u;
                    if(!current(serial)||FAILED(device->GetRenderState(masks[n],&mask))||mask||!current(serial))return false;
                }
                return current(serial);
            };
            R7NativeStockSamplerIdentity inputs;
            if(!colorDisabled(before)||!R7AuxiliaryRasterInputsIndependent(device,proof,&inputs)||!current(before)||
                !graphMatches(proof)||
                !current(before)||!stock.Verify(device,sameOwner)){
                inputs.Release();return decline();
            }
            R7InvalidateSealedContent();
            const auto serial=R7AuxiliaryContentSerial;
            proof.serial=serial;inputs.serial=serial;
            if(!current(serial)||!inputs.Verify()||!stock.Verify(device,sameOwner)||
                !colorDisabled(serial)||!current(serial)||
                (proof.firstIndependentOrigin&&proof.independentDepthTextureId&&
                 !R7FirstTaggedDepthExact(device,proof.independentDepth,proof.independentDepthTextureId,
                    proof.firstIndependentDepthParent,[&](){return current(serial);}))){
                inputs.Release();retire();hr=E_FAIL;return true;
            }
            ticket=native.ReservePhysical();
            if(!ticket||!current(serial)){inputs.Release();retire();hr=E_FAIL;return true;}
            hr=clear(); // Exactly one physical stock Clear or Draw.
            if(!sameOwner())return true;
            bool valid=SUCCEEDED(hr)&&current(serial)&&stock.Verify(device,sameOwner,true)&&
                graphMatches(proof)&&current(serial);
            if(valid&&depth){
                IDirect3DSurface9* after=nullptr;std::uint64_t afterId=0;
                valid=R7CaptureAuxiliaryDepthClear(device,proof,depthFlags,after,true,&afterId,isClear)&&
                    after==depth&&afterId==depthTextureId&&current(serial);
            }
            valid=valid&&R7AuxiliaryRasterInputsIndependent(device,proof,&inputs,true);
            const bool released=inputs.ReleaseAndMatch([&](){return current(serial);});
            valid=valid&&released&&graphMatches(proof)&&colorDisabled(serial)&&
                stock.Verify(device,sameOwner,true)&&current(serial);
            if(valid&&depth){
                IDirect3DSurface9* finalDepth=nullptr;std::uint64_t finalId=0;
                valid=R7CaptureAuxiliaryDepthClear(device,proof,depthFlags,finalDepth,true,&finalId,isClear)&&
                    finalDepth==depth&&finalId==depthTextureId&&adoptedDepthExact(serial)&&colorDisabled(serial)&&stock.Verify(device,sameOwner,true)&&current(serial);
            }
            if(valid&&proof.firstIndependentOrigin&&depthTextureId)
                valid=R7FirstTaggedDepthExact(device,depth,depthTextureId,proof.firstIndependentDepthParent,
                    [&](){return current(serial);})&&stock.Verify(device,sameOwner,true)&&current(serial);
            if(valid&&native.RecordShared(ticket)&&current(serial)){
                proof.depth=depth;proof.depthFlags=depthFlags;proof.independentDepthTextureId=depthTextureId;
                proof.rawIndependentOwner=native.replay;proof.rawIndependentKey=native.key;
                // A new full Clear replaces any prior deferred clear-only seed.
                proof.deferredClear=nullptr;proof.deferredGraphSlots=0;
                const bool seededRetainedColor=firstDepthOnly&&isClear&&proof.firstIndependentColorRetained&&
                    depth&&(depthFlags&D3DCLEAR_ZBUFFER);
                proof.samplerIndependent=!firstDepthOnly||seededRetainedColor;
                proof.rawFirstIndependent=firstDepthOnly&&!seededRetainedColor;
                if(proof.samplerIndependent)proof.firstIndependentColorRetained=false;
                // A depth-only seed/draw never publishes color. A later
                // full color Clear can preserve the exact initialized Z.
                // Bound receipt only. Existing verified normal RT/Z bind
                // owners publish individual resources after physical detach.
                R7AuxiliaryFill=proof;
            }else if(sameOwner()){
                pair.ClearSharedSamples();R7InvalidateSealedContent();retire();
            }
            return true;
        }
        // Normal Draw/Clear share the first graph's exact native owner.
        // A declined transaction retires the candidate before its one
        // stock call; unsupported Clear flags must never masquerade as Draw.
        template<class Raster>
        bool R7TryNormalFirstIndependentRaster(IDirect3DDevice9* device,Raster& raster,HRESULT& hr,
            bool draw,DWORD flags,bool full,D3DCOLOR color,float z,DWORD stencil) noexcept
        {
            const auto prior=R7AuxiliaryFill;
            if(InternalStereoPass||!prior.Current()||(!prior.rawFirstIndependent&&
                !(prior.firstIndependentOrigin&&prior.samplerIndependent&&!prior.rawIndependentRtShadow&&
                  !prior.rawIndependentDepthShadowPending&&!prior.independentReplacement))||
                !prior.rawIndependentOwner||!IsGameDevice(device)||TargetIsBackBuffer()||
                R7CandidateResetInFlight||R7VehicleStageInFlight||ExternalAtomicCandidates.sceneTransferInFlight||
                OutRunVR::DinoSidecar::ActiveExternalStereoMesh)return false;
            const auto generation=ExternalAtomicCandidates.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            if((draw||flags)&&R7TryRawIndependentRaster(device,raster,draw?0:flags,full,color,z,stencil,hr,false))return true;
            if(ExternalAtomicCandidates.generation!=generation||PresentEpoch!=epoch||R7CandidateBoundarySerial!=boundary){
                hr=E_FAIL;return true;
            }
            if(ExternalAtomicReplayEpoch==epoch){
                // Do not fall through into an unrelated producer or certify
                // a successor's graph after a reentrant provenance read.
                if(R7AuxiliaryContentSerial!=prior.serial){hr=E_FAIL;return true;}
                auto* active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
                if(active&&active==prior.rawIndependentOwner&&active->key.Same(prior.rawIndependentKey))active->failed=true;
                ExternalAtomicCandidates.ClearSharedSamples();R7InvalidateSealedContent();ExternalAtomicReplayEpoch=0;
            }
            if(!ExternalAtomicReplayEpoch){
                if(draw)RevokeDepthClearReplayBeforeLeftDraw(device);
                hr=raster();return true;
            }
            return false;
        }
        template<class Draw>
        bool R7TryNormalIndependentDepthDraw(IDirect3DDevice9* device,Draw& draw,HRESULT& hr) noexcept
        {
            return R7TryNormalFirstIndependentRaster(device,draw,hr,true,0,false,0,1.f,0);
        }
        // Extend an exact scene RTT with its matching physical private
        // color/depth pair. Depth is established ONLY by a full Clear on
        // both non-discard attachments. The content serial limits retention
        // to uninterrupted bound draws; no depth copy or inference.
        template<class Draw>
        bool R7TrySceneAuxiliaryRaster(IDirect3DDevice9* device,Draw& draw,
            bool clear,HRESULT& result,bool& dirty,DWORD clearFlags=0,bool fullClear=false,
            bool up=false,bool indexedUp=false,bool clearArgsKnown=false,
            D3DCOLOR clearColor=0,float clearZ=1.0f,DWORD clearStencil=0,
            bool rawStock=false) noexcept
        {
            using namespace OutRunVR::DinoSidecar;
            const ScopedNativeAuxiliaryRasterShape clearShape(clear?
                (fullClear&&clearArgsKnown?R7SceneClearShape(clearFlags,clearColor,clearZ,clearStencil):
                    NativeAuxiliaryRasterShape{}):ActiveNativeAuxiliaryRasterShape);
            auto& pair=ExternalAtomicCandidates;
            if(R7RetirePendingRawSceneDepth(device))return false;
            // A newly bound independent output has no initialized pixels.
            // Only the exact full shared Clear owner may certify this graph.
            if(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.rawIndependentOwner&&
                !R7AuxiliaryFill.samplerIndependent)return false;
            auto* target=TrackedRenderTarget;
            auto* expectedDepth=TrackedDepthStencil;
            if(!target||InternalStereoPass!=rawStock||!StereoBaseCallbacksArmed.load(std::memory_order_acquire)||
                !IsGameDevice(device)||!R7AuxiliaryCreationCovered||!R7CandidateReadbackCovered||
                OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire)||
                ActiveOcclusionQueries.load(std::memory_order_acquire)!=0)return false;
            if(clear&&(clearFlags&~(D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL)))return false;
            if(!expectedDepth&&clear&&(clearFlags&(D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL)))return false;
            // A raw upper owner may extend a proven offscreen producer or
            // initialize a fresh creation-tagged graph with exact full Clear
            // arguments or an uninterrupted deferred seed. The normal
            // same-eye source/retained-Z selection, actual attachments and
            // native ticket still have to agree; never admit an unknown draw.
            if(rawStock){
                if(TargetIsBackBuffer()||R7CandidateResetInFlight||R7VehicleStageInFlight||
                    pair.sceneTransferInFlight||ActiveExternalStereoMesh||!ActiveNativeVehicleStockReplay)return false;
                bool known=false;
                for(const auto& c:pair.sceneCopies)
                    known|=c.stock==target&&c.mirror&&c.epoch==PresentEpoch&&c.boundary==R7CandidateBoundarySerial;
                const bool exactSeed=clear&&fullClear&&clearArgsKnown&&
                    (clearFlags&(D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER));
                const auto& pending=R7AuxiliaryFill;
                const bool deferredSeed=!clear&&pending.Current()&&pending.awaitingUnbind&&
                    pending.deferredClear&&pending.surface==target&&pending.deferredGraphSlots&&
                    pending.deferredGraphDepth==expectedDepth;
                if(!known&&!exactSeed&&!deferredSeed)return false;
            }
            R7SceneTransferScope transfer(pair);
            if(!transfer.Current()){
                if(pair.device==device&&ExternalAtomicReplayEpoch==PresentEpoch)ExternalAtomicReplayEpoch=0;
                return false;
            }
            const auto generation=pair.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            const auto before=R7AuxiliaryContentSerial;
            const auto writer=OutRunVR::InternalWvp::Serial();
            auto writerCurrent=[&](){return OutRunVR::InternalWvp::Serial()==writer;};
            const R7NativeAuxiliaryStamp nativeStamp{};
            auto owner=[&](){return pair.generation==generation&&pair.device==device;};
            // Candidate admission can be revoked independently of the stock
            // attachment restore obligation. Never inspect a newer Present.
            auto stockFrame=[&](){return owner()&&PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary;};
            std::uint64_t nativeTicket=0;
            auto retire=[&](){
                if(!stockFrame())return;
                ExternalAtomicReplayEpoch=0;
                auto* active=ActiveNativeVehicleStockReplay;
                if(nativeStamp.NeedsPhysicalTicket()&&active&&active==nativeStamp.replay&&
                    active->key.Same(nativeStamp.key)&&active->opened==nativeStamp.group&&
                    active->physicalEntries==nativeStamp.entry&&active->physicalDepth==nativeStamp.depth){
                    if(nativeTicket&&active->openRasterTicket==nativeTicket)active->openRasterTicket=0;
                    active->failed=true;
                }
            };
            auto frameCurrent=[&](std::uint64_t serial){return transfer.Current()&&owner()&&writerCurrent()&&
                nativeStamp.Allowed()&&transfer.Current()&&owner()&&writerCurrent()&&
                TrackedRenderTarget==target&&TrackedDepthStencil==expectedDepth&&
                (!rawStock||(InternalStereoPass&&nativeStamp.NeedsPhysicalTicket()&&
                    !R7CandidateResetInFlight&&!R7VehicleStageInFlight&&!ActiveExternalStereoMesh))&&
                epoch&&PresentEpoch==epoch&&
                ExternalAtomicReplayEpoch==epoch&&R7CandidateBoundarySerial==boundary&&
                R7AuxiliaryContentSerial==serial&&!FrameStereoIncomplete&&!FrameRightDrawFailed&&
                !OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire)&&
                ActiveOcclusionQueries.load(std::memory_order_acquire)==0;};
            if(!frameCurrent(before))return false;
            constexpr unsigned count=sizeof(pair.sceneCopies)/sizeof(pair.sceneCopies[0]);
            unsigned selected=count,retainedDepth=count;
            const bool fullColor=clear&&fullClear&&(clearFlags&D3DCLEAR_TARGET);
            const bool fullDepthOnly=clear&&fullClear&&!(clearFlags&D3DCLEAR_TARGET)&&
                (clearFlags&D3DCLEAR_ZBUFFER)&&expectedDepth;
            bool knownTarget=false,privateAlias=false,hasScene=false,ambiguousDepth=false;
            for(unsigned i=0;i<count;++i){
                const auto& c=pair.sceneCopies[i];
                knownTarget|=c.stock==target;
                privateAlias|=c.mirror==target||c.stockDepth==target||c.mirrorDepth==target;
                hasScene|=c.boundary==boundary&&
                    ((c.epoch==epoch&&c.stockTexture&&c.colorValid)||
                     (c.stockDepthTexture&&c.depthSerial&&c.depthTextureEpoch==epoch));
                if(expectedDepth&&c.stockDepth==expectedDepth&&c.depthSerial&&c.depthSerial==before&&
                    c.epoch==epoch&&c.boundary==boundary){
                    if(retainedDepth!=count||!c.stock||!c.mirror||!c.mirrorDepth||
                        (c.stockTexture?!c.mirrorTexture:(c.mirrorTexture||c.colorValid)))ambiguousDepth=true;
                    else retainedDepth=i;
                }
                if(c.stock==target&&c.mirror&&
                    (c.stockTexture?c.mirrorTexture!=nullptr:(!c.mirrorTexture&&!c.colorValid))&&
                    c.epoch==epoch&&c.boundary==boundary){
                    if(selected!=count)return false;
                    selected=i;
                }
            }
            const unsigned previousSelected=selected;
            // Once the stock raster graph is captured, even a failed
            // private allocation has crossed driver/COM callback boundaries.
            // A false return delegates the physical draw to the caller.
            D3DVIEWPORT9 fallbackViewport{};RECT fallbackClip{};
            IDirect3DSurface9* fallbackGraph[4]{};
            UINT fallbackSlots=0;
            // Anchor c64 before the first graph or sampler driver callback.
            // The later private allocation must not adopt a silent writer.
            std::array<float,16> stockWvp{};
            bool fallbackWvpValid=false;
            auto decline=[&](){
                if(!owner()){
                    dirty=true;result=E_FAIL;return true;
                }
                if(!stockFrame()){
                    result=E_FAIL;return true;
                }
                if(!writerCurrent()){
                    retire();dirty=true;result=E_FAIL;return true;
                }
                if(fallbackSlots){
                    D3DVIEWPORT9 v{};RECT c{};
                    const bool safe=stockFrame()&&pair.simultaneousTargets==fallbackSlots&&
                        SUCCEEDED(device->GetViewport(&v))&&stockFrame()&&
                        SUCCEEDED(device->GetScissorRect(&c))&&stockFrame()&&
                        std::memcmp(&v,&fallbackViewport,sizeof(v))==0&&
                        std::memcmp(&c,&fallbackClip,sizeof(c))==0&&
                        R7VerifyAuxiliaryOutputGraph(device,fallbackSlots,fallbackGraph,expectedDepth,stockFrame)&&
                        pair.simultaneousTargets==fallbackSlots;
                    if(!safe||!stockFrame()){
                        // A newer Present is not our restore obligation.
                        // Do not hand its graph to the old stock draw.
                        dirty=!owner()||stockFrame();
                        retire();result=E_FAIL;return true;
                    }
                }
                std::array<float,16> actualWvp{};
                if(!writerCurrent()||(fallbackWvpValid&&
                    (!stockFrame()||FAILED(device->GetVertexShaderConstantF(64,actualWvp.data(),4))||
                    !stockFrame()||!writerCurrent()||
                    std::memcmp(actualWvp.data(),stockWvp.data(),sizeof(stockWvp))!=0))){
                    dirty=!owner()||stockFrame();retire();result=E_FAIL;return true;
                }
                return false;
            };
            if(!frameCurrent(before))return decline();
            if(privateAlias||(!hasScene&&selected==count))return false;
            // Fresh producers and full reseeds query scene samplers before
            // allocating the output graph. Anchor the original physical
            // graph BEFORE that scan, not to whichever graph survives it.
            if(selected!=count||fullColor||fullDepthOnly||(!knownTarget&&hasScene&&!clear)){
                const UINT slots=pair.simultaneousTargets;
                fallbackWvpValid=stockFrame()&&writerCurrent()&&
                    SUCCEEDED(device->GetVertexShaderConstantF(64,stockWvp.data(),4))&&
                    stockFrame()&&writerCurrent();
                if(!fallbackWvpValid){retire();return decline();}
                bool captured=slots&&slots<=4&&stockFrame();
                // A pre-existing untracked Z binding is an unsupported
                // producer, not evidence that our inspection dirtied it.
                IDirect3DSurface9* initialDepth=nullptr;
                if(captured){
                    const auto hr=device->GetDepthStencilSurface(&initialDepth);
                    captured=stockFrame()&&initialDepth==expectedDepth&&
                        (initialDepth?SUCCEEDED(hr):hr==D3DERR_NOTFOUND);
                    ReleaseCom(initialDepth);
                    captured=captured&&stockFrame();
                }
                for(UINT slot=0;captured&&slot<slots;++slot){
                    IDirect3DSurface9* surface=nullptr;
                    const auto hr=device->GetRenderTarget(slot,&surface);
                    captured=stockFrame()&&(slot?(surface?SUCCEEDED(hr):
                        (hr==D3DERR_NOTFOUND||SUCCEEDED(hr))):
                        (SUCCEEDED(hr)&&surface==target));
                    fallbackGraph[slot]=surface;
                    ReleaseCom(surface);
                    captured=captured&&stockFrame();
                }
                if(!captured||!stockFrame()||
                    FAILED(device->GetViewport(&fallbackViewport))||!stockFrame()||
                    FAILED(device->GetScissorRect(&fallbackClip))||!stockFrame())return decline();
                fallbackSlots=slots;
                if(decline())return true;
            }
            // A fresh producer may be cleared before its scene sampler is
            // bound. Promote only an uninterrupted, exact clear-only receipt;
            // any intervening raster, bind, explicit write or Reset revokes it.
            const auto deferred=R7AuxiliaryFill;
            const bool deferredGraph=selected==count&&!knownTarget&&!clear&&deferred.Current()&&deferred.awaitingUnbind&&
                deferred.deferredClear&&deferred.surface==target&&
                (deferred.deferredGraphSlots?deferred.deferredGraphDepth:deferred.depth)==expectedDepth&&
                (!deferred.deferredGraphSlots||R7DeferredGraphMatches(device,deferred,true,rawStock));
            const bool delayedColor=deferredGraph&&(deferred.deferredFlags&D3DCLEAR_TARGET);
            const bool delayedDepth=deferredGraph&&!delayedColor&&expectedDepth&&
                deferred.deferredGraphSlots&&(deferred.deferredFlags&D3DCLEAR_ZBUFFER);
            const bool delayed=delayedColor||delayedDepth;
            // A prior depth-only clear can seed a fresh color producer
            // even when its scene sampler is already bound at this Clear.
            // Replay only missing Z/stencil bits before the current Clear.
            const DWORD missingDepth=(D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL)&~clearFlags;
            const DWORD deferredDepthFlags=fullColor&&selected==count&&!knownTarget&&expectedDepth&&
                deferred.Current()&&deferred.deferredGraphSlots&&!deferred.deferredDepthOwner&&
                deferred.deferredGraphDepth==expectedDepth&&R7DeferredGraphMatches(device,deferred,true,rawStock)?
                deferred.deferredFlags&missingDepth:0u;
            const bool deferredDepthSeed=deferredDepthFlags!=0;
            if(!frameCurrent(before))return decline();
            if(selected==count&&(!delayed&&!fullColor&&!fullDepthOnly))return decline();
            if(!R7CandidateOffscreenRasterAdmission(device,target,true,true,rawStock)||!frameCurrent(before))return decline();
            // A full Clear may change the physical producer's eye. The
            // current scene sampler/retained depth identifies the new eye;
            // without that evidence retain only the existing current eye.
            if(selected==count||fullColor||fullDepthOnly){
                // A full color Clear can seed a new RTT from the eye of
                // a current retained depth lease even before a scene
                // sampler is bound. Any sampled opposite eye vetoes it.
                // Do not infer the eye from a stale or ambiguous lease.
                if(ambiguousDepth)return decline();
                // A full Z reset may legally establish a different eye,
                // but only if every required depth/stencil bit is cleared.
                // Validate the actual depth format/full bounds below.
                const bool mayResetDepth=(fullColor||fullDepthOnly)&&(clearFlags&D3DCLEAR_ZBUFFER);
                int eye=retainedDepth!=count&&!mayResetDepth?static_cast<int>(retainedDepth%2):-1;
                // The pair owns each source texture until the generation
                // changes. Repeated slots still get physically queried, but
                // need only one parent/unbound proof per source in this scan.
                unsigned provenSources=0,provenDepthSources=0;
                // Each unique input still needs its physical parent/format
                // proof. Batch only the attachment exclusion walk: the
                // later raster owner independently rechecks actual bindings.
                IDirect3DSurface9* detachedSources[4*count]{};
                unsigned detachedCount=0;bool hasDepthInput=false;
                auto rememberDetached=[&](IDirect3DSurface9* stock,IDirect3DSurface9* mirror){
                    if(!stock||!mirror||stock==mirror||detachedCount+2>4*count)return false;
                    detachedSources[detachedCount++]=stock;detachedSources[detachedCount++]=mirror;
                    return true;
                };
                const DWORD mask=pair.sceneSamplerMask;
                if((mask&0xffffu)!=0xffffu||(mask&~0x1fffffu))return decline();
                for(DWORD k=0;k<21;++k){
                    if(!(mask&(1u<<k)))continue;
                    IDirect3DBaseTexture9* texture=nullptr;
                    bool ok=frameCurrent(before)&&SUCCEEDED(device->GetTexture(k<16?k:D3DDMAPSAMPLER+k-16,&texture))&&frameCurrent(before);
                    int match=-1;bool tainted=false,depthMatch=false;
                    if(ok&&texture)for(unsigned j=0;j<count;++j){
                        const auto& c=pair.sceneCopies[j];
                        if(texture==c.mirrorTexture||texture==c.mirrorDepthTexture){ok=false;break;}
                        const bool depth=texture==c.stockDepthTexture;
                        if(!depth&&texture!=c.stockTexture)continue;
                        // The clear does not sample its own bound outputs.
                        if((fullColor||fullDepthOnly)&&(depth?c.stockDepth==expectedDepth:c.stock==target))continue;
                        tainted=true;
                        if(c.stock&&c.mirror&&c.boundary==boundary&&
                            (depth?c.depthTextureEpoch==epoch:(c.epoch==epoch&&c.colorValid))){
                            if(match>=0){ok=false;break;}
                            match=static_cast<int>(j);depthMatch=depth;
                        }
                    }
                    if(ok&&tainted){
                        ok=match>=0&&(eye<0||eye==match%2);
                        if(ok&&frameCurrent(before)){
                            const auto& c=pair.sceneCopies[match];
                            const unsigned bit=1u<<static_cast<unsigned>(match);
                            if(depthMatch){
                                if(!(provenDepthSources&bit)){
                                    IDirect3DBaseTexture9* replacement=nullptr;
                                    auto valid=[&](){return frameCurrent(before);};
                                    ok=R7SceneDepthSamplerProof(device,c,texture,&replacement,valid,true);
                                    ReleaseCom(replacement);
                                    ok=ok&&valid()&&rememberDetached(c.stockDepth,c.mirrorDepth);
                                    if(ok){provenDepthSources|=bit;hasDepthInput=true;}
                                }
                            }else if(!(provenSources&bit)){
                                IDirect3DBaseTexture9* replacement=nullptr;
                                auto valid=[&](){return frameCurrent(before);};
                                ok=R7SceneColorSamplerProof(device,c,texture,&replacement,valid,true);
                                ReleaseCom(replacement);
                                ok=ok&&valid()&&rememberDetached(c.stock,c.mirror);
                                if(ok)provenSources|=bit;
                            }
                            if(ok&&frameCurrent(before))eye=match%2;
                        }
                    }
                    ReleaseCom(texture);
                    if(!ok||!frameCurrent(before))return decline();
                }
                // All sources are same-eye and generation-owned. No
                // sampler shadow replaces a driver query. Check the entire
                // graph once, including the physical Z slot for INTZ.
                if(detachedCount){
                    if(!frameCurrent(before)||!R7AuxiliarySurfacesUnbound(device,detachedSources,detachedCount)||
                        !frameCurrent(before))return decline();
                    if(hasDepthInput){
                        IDirect3DSurface9* bound=nullptr;
                        const auto hr=device->GetDepthStencilSurface(&bound);
                        bool alias=false;
                        for(unsigned n=0;n<detachedCount;++n)alias|=bound==detachedSources[n];
                        const bool detached=bound?(SUCCEEDED(hr)&&!alias):hr==D3DERR_NOTFOUND;
                        ReleaseCom(bound);
                        if(!detached||!frameCurrent(before))return decline();
                    }
                }
                if(eye<0&&retainedDepth!=count)eye=retainedDepth%2;
                if(eye<0&&previousSelected!=count)eye=previousSelected%2;
                if(eye<0)return decline();
                selected=count;
                unsigned empty=count;
                for(unsigned j=static_cast<unsigned>(eye);j<count;j+=2){
                    const auto& c=pair.sceneCopies[j];
                    if(c.stock==target){
                        if(selected!=count||!c.mirror||
                            (c.stockTexture?!c.mirrorTexture:(c.mirrorTexture||c.colorValid))||
                            c.boundary!=boundary)return decline();
                        selected=j;
                    }else if(!c.stock&&empty==count)empty=j;
                }
                if(selected==count)selected=empty;
                if(selected==count)return decline();
            }
            auto proof=pair.sceneCopies[selected];
            const bool fresh=!proof.stock;
            const bool reseed=!fresh&&(proof.epoch!=epoch||proof.boundary!=boundary);
            if(reseed&&!fullColor&&!fullDepthOnly)return decline();
            const bool initializedColor=fullColor||delayedColor||(!fresh&&!reseed&&proof.colorValid);
            // D3D9 requires RT0 even when only depth is written. Reuse the
            // existing physical/private RTT transaction, but prove zero
            // color writes around every draw until a full color seed exists.
            const bool depthOnly=!initializedColor;
            if(depthOnly&&(!expectedDepth||(clear&&(clearFlags&D3DCLEAR_TARGET))))return decline();
            // A standalone RT0 is a legal depth-only placeholder, never a
            // sampleable color owner. Full color writes use the stock path.
            const bool retainedStandalone=!fresh&&!proof.stockTexture;
            if(retainedStandalone&&(!depthOnly||proof.mirrorTexture))return decline();
            bool standalone=retainedStandalone;
            // A depth-only RT0 may coexist with already initialized sparse
            // MRTs. Prove every occupied color-write mask, not just slot zero.
            // Empty slots have no color ownership and require no state query.
            constexpr D3DRENDERSTATETYPE colorWriteStates[4]{D3DRS_COLORWRITEENABLE,
                D3DRS_COLORWRITEENABLE1,D3DRS_COLORWRITEENABLE2,D3DRS_COLORWRITEENABLE3};
            auto zeroColorWrites=[&](auto valid){
                for(UINT n=0;n<(fallbackSlots?fallbackSlots:1u);++n){
                    if(n&&!fallbackGraph[n])continue;
                    DWORD mask=~0u;
                    if(!valid()||FAILED(device->GetRenderState(colorWriteStates[n],&mask))||mask||!valid())
                        return false;
                }
                return valid();
            };
            auto beforeCurrent=[&](){return frameCurrent(before);};
            if(depthOnly&&!clear&&!zeroColorWrites(beforeCurrent))return decline();
            if(!fresh&&(!R7SceneCopyProof(device,target,proof.id,proof.stockTexture)||!frameCurrent(before)||
                !R7AuxiliaryUnbound(device,proof.mirror)||!frameCurrent(before)))return decline();
            IDirect3DSurface9* stock=target;stock->AddRef();
            IDirect3DSurface9* mirror=nullptr,*stockDepth=nullptr,*mirrorDepth=nullptr;
            IDirect3DTexture9* newStockTexture=nullptr,*newMirrorTexture=nullptr;
            IDirect3DTexture9* stockDepthTexture=nullptr,*mirrorDepthTexture=nullptr;
            std::uint64_t depthTextureId=0;
            // A complete same-eye MRT transaction owns every bound slot.
            // Existing outputs must have the same eye parity; new outputs
            // are admitted only by a simultaneous full color Clear.
            struct MrtOutput {
                unsigned selected=0;
                IDirect3DSurface9* stock=nullptr,*mirror=nullptr;
                IDirect3DTexture9* stockTexture=nullptr,*mirrorTexture=nullptr;
                std::uint64_t id=0;
                D3DSURFACE_DESC desc{};
                bool fresh=false,reseed=false;
            } outputs[4]{};
            // MSVC cannot synthesize this local template struct's default
            // constructor when its initializer refers to the enclosing count.
            for(auto& o:outputs)o.selected=count;
            bool multi=false;
            unsigned auxiliaryRole=1u|(expectedDepth?16u:0u)|(depthOnly?32u:0u);
            IDirect3DBaseTexture9* forbiddenOutputs[3]{};
            const auto primaryExact=[&](){const auto& live=pair.sceneCopies[selected];
                return frameCurrent(before)&&live.stock==proof.stock&&live.mirror==proof.mirror&&
                    live.stockTexture==proof.stockTexture&&live.mirrorTexture==proof.mirrorTexture&&
                    live.id==proof.id&&live.epoch==proof.epoch&&live.boundary==proof.boundary&&live.serial==proof.serial;};
            if(!fresh&&primaryExact()){mirror=proof.mirror;mirror->AddRef();}
            auto cleanup=[&](){
                ReleaseCom(mirrorDepth);ReleaseCom(stockDepth);ReleaseCom(mirror);ReleaseCom(stock);
                ReleaseCom(newMirrorTexture);ReleaseCom(newStockTexture);
                ReleaseCom(mirrorDepthTexture);ReleaseCom(stockDepthTexture);
                for(auto& o:outputs){
                    ReleaseCom(o.mirrorTexture);ReleaseCom(o.stockTexture);
                    ReleaseCom(o.mirror);ReleaseCom(o.stock);
                }
            };
            if(!primaryExact()){cleanup();return decline();}
            if(fresh){
                proof.id=0;
                if(!frameCurrent(before)){cleanup();return decline();}
                const bool texture=R7SceneTextureProof(stock,proof.id,&newStockTexture)&&newStockTexture;
                if(!texture){
                    ReleaseCom(newStockTexture);proof.id=0;
                    standalone=depthOnly&&frameCurrent(before)&&R7ReadAuxiliaryCreation(stock,proof.id)&&
                        frameCurrent(before)&&R7SceneStandaloneProof(device,stock,proof.id);
                }
                if((!texture&&!standalone)||!frameCurrent(before)){cleanup();return decline();}
                proof.stockTexture=newStockTexture;
                if((delayed||deferredDepthSeed)&&(proof.id!=deferred.id||!deferred.Current()||
                    (delayed&&deferred.deferredGraphSlots&&standalone!=deferred.deferredStandalonePrimary))){cleanup();return decline();}
            }
            D3DVIEWPORT9 viewport{};RECT clip{};D3DSURFACE_DESC desc{},depthDesc{};
            const UINT slots=pair.simultaneousTargets;
            auto pre=[&](){return frameCurrent(before);};
            bool mrtCaptured=slots&&slots<=4&&pre();
            unsigned reserved=1u<<selected;
            for(UINT slot=1;mrtCaptured&&slot<slots;++slot){
                auto& o=outputs[slot];
                const HRESULT hr=device->GetRenderTarget(slot,&o.stock);
                if(!pre()){mrtCaptured=false;break;}
                if((delayed||deferredDepthSeed)&&deferred.deferredGraphSlots&&o.stock!=deferred.deferredColors[slot]){
                    mrtCaptured=false;break;
                }
                if(!o.stock){mrtCaptured=hr==D3DERR_NOTFOUND||SUCCEEDED(hr);continue;}
                multi=true;auxiliaryRole|=1u<<slot;
                if(FAILED(hr)||(delayed&&!deferred.deferredGraphSlots)||o.stock==stock||o.stock==expectedDepth||
                    !pre()||FAILED(o.stock->GetDesc(&o.desc))||!pre()){
                    mrtCaptured=false;break;
                }
                for(UINT n=1;n<slot;++n)if(o.stock==outputs[n].stock)mrtCaptured=false;
                for(unsigned j=0;j<count;++j){
                    const auto& c=pair.sceneCopies[j];
                    if(o.stock==c.mirror||o.stock==c.stockDepth||o.stock==c.mirrorDepth)mrtCaptured=false;
                    if(o.stock!=c.stock)continue;
                    if(!c.mirror||!c.stockTexture||!c.mirrorTexture||c.boundary!=boundary){
                        mrtCaptured=false;break;
                    }
                    if(j%2!=selected%2){
                        // Opposite-eye allocations may coexist, but only a
                        // full color Clear can overwrite their physical stock.
                        if(!fullColor&&c.epoch==epoch){mrtCaptured=false;break;}
                        continue;
                    }
                    if(o.selected!=count||(reserved&(1u<<j))||
                        (c.epoch!=epoch&&!fullColor)){
                        mrtCaptured=false;break;
                    }
                    o.selected=j;
                    o.reseed=c.epoch!=epoch||!c.colorValid;
                    if(o.reseed&&!fullColor){mrtCaptured=false;break;}
                }
                if(!mrtCaptured||!pre())break;
                o.fresh=o.selected==count;
                if(o.fresh){
                    if(!delayedColor&&(!clear||!fullClear||!(clearFlags&D3DCLEAR_TARGET))){mrtCaptured=false;break;}
                    for(unsigned j=selected%2;j<count;j+=2)
                        if(!(reserved&(1u<<j))&&!pair.sceneCopies[j].stock){o.selected=j;break;}
                    if(o.selected==count||!R7SceneTextureProof(o.stock,o.id,&o.stockTexture)||
                        !o.stockTexture||!pre()||((delayed||deferredDepthSeed)&&o.id!=deferred.deferredIds[slot])){
                        mrtCaptured=false;break;
                    }
                }else{
                    // A deferred depth-only seed never initializes color;
                    // existing same-eye secondaries retain their own receipt.
                    // Deferred color initialization still needs a fresh graph.
                    if(delayedColor){mrtCaptured=false;break;}
                    const auto c=pair.sceneCopies[o.selected];
                    o.id=c.id;
                    auto exact=[&](){const auto& live=pair.sceneCopies[o.selected];
                        return pre()&&live.stock==c.stock&&live.mirror==c.mirror&&
                            live.stockTexture==c.stockTexture&&live.mirrorTexture==c.mirrorTexture&&
                            live.id==c.id&&live.epoch==c.epoch&&live.boundary==c.boundary&&live.serial==c.serial;};
                    auto acquire=[&](auto*& out,auto* source){
                        if(!source||!exact())return false;
                        source->AddRef();out=source;return exact();
                    };
                    if(!acquire(o.mirror,c.mirror)||!acquire(o.stockTexture,c.stockTexture)||
                        !acquire(o.mirrorTexture,c.mirrorTexture)){mrtCaptured=false;break;}
                    if(!pre()||!R7SceneCopyProof(device,o.stock,o.id,o.stockTexture)||!pre()||
                        !R7AuxiliaryUnbound(device,o.mirror)||!pre()){mrtCaptured=false;break;}
                }
                reserved|=1u<<o.selected;
                forbiddenOutputs[slot-1]=o.stockTexture;
                if(o.stockTexture==proof.stockTexture||o.stockTexture==proof.mirrorTexture)mrtCaptured=false;
                for(UINT n=1;n<slot;++n)if(o.stockTexture==outputs[n].stockTexture)mrtCaptured=false;
                if(o.desc.Usage!=D3DUSAGE_RENDERTARGET||o.desc.Pool!=D3DPOOL_DEFAULT||
                    o.desc.MultiSampleType!=D3DMULTISAMPLE_NONE||o.desc.MultiSampleQuality)mrtCaptured=false;
            }
            // Depth-only work may keep proven same-eye secondary colors.
            // The capture above rejects fresh/uninitialized secondary slots
            // unless a full color Clear initializes them.
            if(!mrtCaptured||!pre()||((delayed||deferredDepthSeed)&&deferred.deferredGraphSlots&&
                slots!=deferred.deferredGraphSlots)){cleanup();return decline();}
            // Stock identities survive moving acquired COM references into
            // the published sceneCopies entries. Never dereference them
            // after cleanup; only compare against the actual device graph.
            IDirect3DSurface9* stockGraph[4]{target};
            for(UINT i=1;i<slots;++i)stockGraph[i]=outputs[i].stock;
            auto verifyAttachments=[&](IDirect3DSurface9* expected,IDirect3DSurface9* expectedZ,auto current){
                if(expected==target)
                    return R7VerifyAuxiliaryOutputGraph(device,slots,stockGraph,expectedZ,current);
                IDirect3DSurface9* privateGraph[4]{expected};
                for(UINT i=1;i<slots;++i)privateGraph[i]=outputs[i].mirror;
                return R7VerifyAuxiliaryOutputGraph(device,slots,privateGraph,expectedZ,current);
            };
            auto verify=[&](IDirect3DSurface9* expected,IDirect3DSurface9* expectedZ,auto current){
                D3DVIEWPORT9 v{};RECT c{};
                return verifyAttachments(expected,expectedZ,current)&&
                    SUCCEEDED(device->GetViewport(&v))&&current()&&
                    SUCCEEDED(device->GetScissorRect(&c))&&current()&&
                    std::memcmp(&v,&viewport,sizeof(v))==0&&std::memcmp(&c,&clip,sizeof(c))==0&&
                    verifyAttachments(expected,expectedZ,current);
            };
            R7AuxiliaryFillProof depthProof{proof.id,epoch,generation,boundary,before,true};
            depthProof.surface=stock;
            auto depthIdentity=[&](){
                D3DSURFACE_DESC z{};
                bool exact=false;
                if(stockDepthTexture){
                    IDirect3DTexture9* parent=nullptr;auto id=depthTextureId;
                    exact=R7DepthTextureStockProof(device,stockDepth,id,&parent,z)&&
                        parent==stockDepthTexture;
                    ReleaseCom(parent);
                }else exact=R7AuxiliaryDepthIdentity(device,depthProof,stockDepth,z);
                return exact&&depthProof.Current()&&
                    z.Width==desc.Width&&z.Height==desc.Height&&
                    z.MultiSampleType==desc.MultiSampleType&&z.MultiSampleQuality==desc.MultiSampleQuality&&
                    z.Format==depthDesc.Format;
            };
            auto wvpMatches=[&](auto valid){
                std::array<float,16> actual{};
                return valid()&&writerCurrent()&&SUCCEEDED(device->GetVertexShaderConstantF(64,actual.data(),4))&&
                    valid()&&writerCurrent()&&std::memcmp(actual.data(),stockWvp.data(),sizeof(stockWvp))==0;
            };
            bool captured=(fresh||mirror)&&pre()&&(fallbackWvpValid||
                SUCCEEDED(device->GetVertexShaderConstantF(64,stockWvp.data(),4)))&&pre()&&
                SUCCEEDED(stock->GetDesc(&desc))&&pre()&&
                SUCCEEDED(device->GetViewport(&viewport))&&pre()&&
                SUCCEEDED(device->GetScissorRect(&clip))&&pre()&&viewport.Width&&viewport.Height&&
                viewport.X<desc.Width&&viewport.Y<desc.Height&&
                viewport.Width<=desc.Width-viewport.X&&viewport.Height<=desc.Height-viewport.Y&&
                verify(stock,expectedDepth,pre)&&wvpMatches(pre);
            if(captured&&fallbackSlots){
                captured=slots==fallbackSlots&&
                    std::memcmp(&viewport,&fallbackViewport,sizeof(viewport))==0&&
                    std::memcmp(&clip,&fallbackClip,sizeof(clip))==0;
                for(UINT slot=0;captured&&slot<slots;++slot)
                    captured=stockGraph[slot]==fallbackGraph[slot];
                if(!captured){cleanup();return decline();}
            }else if(captured){
                fallbackViewport=viewport;fallbackClip=clip;fallbackSlots=slots;
                for(UINT slot=0;slot<slots;++slot)fallbackGraph[slot]=stockGraph[slot];
            }
            if(captured&&expectedDepth){
                captured=SUCCEEDED(device->GetDepthStencilSurface(&stockDepth))&&stockDepth==expectedDepth&&pre()&&
                    R7AuxiliaryDepthIdentity(device,depthProof,stockDepth,depthDesc,true)&&pre();
                if(captured&&R7IsSampleableDepthFormat(depthDesc.Format)){
                    if(delayed||deferredDepthSeed)depthTextureId=deferred.deferredDepthTextureId;
                    captured=(!(delayed||deferredDepthSeed)||depthTextureId)&&
                        R7DepthTextureStockProof(device,stockDepth,depthTextureId,&stockDepthTexture,depthDesc)&&pre();
                    // The other eye may retain the same physical Z parent.
                    // Its creation ID must still agree before allocating a
                    // new eye, not merely when reusing a same-eye lease.
                    for(unsigned j=0;j<count&&captured;++j){
                        const auto& c=pair.sceneCopies[j];
                        if(c.stockDepth==stockDepth&&
                            (c.stockDepthTexture!=stockDepthTexture||c.depthTextureId!=depthTextureId))captured=false;
                    }
                }
                captured=captured&&(!(delayed||deferredDepthSeed)||!deferred.deferredGraphSlots||
                    (depthDesc.Format==deferred.deferredDepthFormat&&
                     depthTextureId==deferred.deferredDepthTextureId))&&depthIdentity()&&pre();
            }
            const bool fullBounds=!viewport.X&&!viewport.Y&&viewport.Width==desc.Width&&viewport.Height==desc.Height&&
                !clip.left&&!clip.top&&clip.right>0&&clip.bottom>0&&
                static_cast<UINT>(clip.right)==desc.Width&&static_cast<UINT>(clip.bottom)==desc.Height;
            for(UINT slot=1;captured&&slot<slots;++slot){
                const auto& o=outputs[slot];
                if(o.stock&&(o.desc.Width!=desc.Width||o.desc.Height!=desc.Height||
                    o.desc.MultiSampleType!=desc.MultiSampleType||o.desc.MultiSampleQuality!=desc.MultiSampleQuality||
                    ((o.fresh||o.reseed)&&!fullBounds)))captured=false;
            }
            const DWORD seedFlags=delayed?deferred.deferredFlags:(clearFlags|deferredDepthFlags);
            const bool seed=stockDepth&&(delayed||(clear&&fullClear))&&fullBounds&&(seedFlags&D3DCLEAR_ZBUFFER)&&
                (!(FormatHasStencil(depthDesc.Format)||R7IsSampleableDepthFormat(depthDesc.Format))||
                    (seedFlags&D3DCLEAR_STENCIL));
            // A verified RT bind may carry retained non-discard depth to
            // another already-proven color producer of the SAME eye. Never
            // clone depth pixels or use a stale/cross-eye/ambiguous lease.
            unsigned depthSource=selected;
            if(captured&&stockDepth){
                if(ambiguousDepth)captured=false;
                else if(retainedDepth!=count){
                    // Reuse live depth only within its eye. A proven full
                    // depth/stencil reset can switch eyes without copying
                    // old depth; allocate/reuse the selected eye's own Z.
                    if(retainedDepth%2!=selected%2){
                        if(!seed||(!fullColor&&!fullDepthOnly))captured=false;
                    }else depthSource=retainedDepth;
                }else if(!seed)captured=false;
            }
            if(!captured||(!proof.colorValid&&fullColor&&!fullBounds)||
                (depthOnly&&(fresh||reseed)&&!seed)||((fresh||reseed)&&(!fullBounds||desc.Usage!=D3DUSAGE_RENDERTARGET||
                desc.Pool!=D3DPOOL_DEFAULT||desc.MultiSampleType!=D3DMULTISAMPLE_NONE||desc.MultiSampleQuality))){
                cleanup();return decline();
            }
            auto allocating=[&](){return frameCurrent(before);};
            if(fresh){
                bool made=false;
                if(allocating()){
                    R7AuxiliaryCreationScope scope;
                    if(standalone)made=SUCCEEDED(CandidateAuxCreateHook.stdcall<HRESULT>(device,desc.Width,desc.Height,
                        desc.Format,desc.MultiSampleType,desc.MultiSampleQuality,FALSE,&mirror,nullptr))&&mirror&&allocating();
                    else made=SUCCEEDED(CandidateAuxTextureCreateHook.stdcall<HRESULT>(device,desc.Width,desc.Height,
                        1u,D3DUSAGE_RENDERTARGET,desc.Format,D3DPOOL_DEFAULT,&newMirrorTexture,nullptr))&&
                        newMirrorTexture&&newMirrorTexture!=newStockTexture&&allocating()&&
                        newMirrorTexture->GetLevelCount()==1&&allocating()&&
                        SUCCEEDED(newMirrorTexture->GetSurfaceLevel(0,&mirror))&&mirror&&allocating();
                }
                bool distinct=made&&mirror!=stock&&mirror!=stockDepth;
                for(unsigned eye=0;eye<2&&distinct;++eye)
                    distinct=mirror!=pair.eyes[eye].color&&mirror!=pair.eyes[eye].depth&&
                        mirror!=pair.provenLiveColor[eye]&&mirror!=pair.provenLiveDepth[eye];
                for(unsigned j=0;j<count&&distinct;++j){
                    const auto& c=pair.sceneCopies[j];
                    distinct=mirror!=c.stock&&mirror!=c.mirror&&mirror!=c.stockDepth&&mirror!=c.mirrorDepth&&
                        (!newMirrorTexture||(newMirrorTexture!=c.stockTexture&&newMirrorTexture!=c.mirrorTexture))&&
                        (!newStockTexture||(newStockTexture!=c.mirrorTexture&&
                        (newStockTexture!=c.stockTexture||((fullColor||fullDepthOnly)&&j%2!=selected%2&&
                            c.stock==stock&&c.id==proof.id&&c.boundary==boundary))));
                }
                IDirect3DTexture9* parent=nullptr;IDirect3DDevice9* deviceOwner=nullptr;D3DSURFACE_DESC actual{};
                const bool valid=distinct&&allocating()&&
                    (standalone?(SUCCEEDED(mirror->GetContainer(IID_IDirect3DDevice9,reinterpret_cast<void**>(&deviceOwner)))&&deviceOwner==device):
                    (SUCCEEDED(mirror->GetContainer(IID_IDirect3DTexture9,reinterpret_cast<void**>(&parent)))&&parent==newMirrorTexture))&&
                    allocating()&&SUCCEEDED(mirror->GetDesc(&actual))&&allocating()&&
                    actual.Width==desc.Width&&actual.Height==desc.Height&&actual.Format==desc.Format&&
                    actual.Usage==desc.Usage&&actual.Pool==desc.Pool&&
                    actual.MultiSampleType==desc.MultiSampleType&&actual.MultiSampleQuality==desc.MultiSampleQuality;
                ReleaseCom(parent);ReleaseCom(deviceOwner);
                if(!valid||!allocating()||!R7AuxiliaryUnbound(device,mirror)||!allocating()||
                    !verify(stock,stockDepth,allocating)||!allocating()){
                    cleanup();return decline();
                }
            }
            // A reused primary allocation is not a proof of its current
            // physical parent or format. Revalidate before any reseed.
            if(!fresh&&(standalone||fullColor||fullDepthOnly)){
                IDirect3DTexture9* parent=nullptr;IDirect3DDevice9* deviceOwner=nullptr;D3DSURFACE_DESC actual{};
                const bool valid=allocating()&&
                    (standalone?(SUCCEEDED(mirror->GetContainer(IID_IDirect3DDevice9,reinterpret_cast<void**>(&deviceOwner)))&&deviceOwner==device):
                    (SUCCEEDED(mirror->GetContainer(IID_IDirect3DTexture9,reinterpret_cast<void**>(&parent)))&&parent==proof.mirrorTexture))&&
                    allocating()&&SUCCEEDED(mirror->GetDesc(&actual))&&allocating()&&
                    actual.Width==desc.Width&&actual.Height==desc.Height&&actual.Format==desc.Format&&
                    actual.Usage==desc.Usage&&actual.Pool==desc.Pool&&
                    actual.MultiSampleType==desc.MultiSampleType&&actual.MultiSampleQuality==desc.MultiSampleQuality;
                ReleaseCom(parent);ReleaseCom(deviceOwner);
                if(!valid||!allocating()){cleanup();return decline();}
            }
            // Prove all retained same-stock aliases, even when stale: a
            // recycled texture ID cannot be admitted via another eye slot.
            for(unsigned j=0;j<count;++j){
                const auto& c=pair.sceneCopies[j];
                if(c.stock==stock&&j!=selected&&
                    (c.id!=proof.id||c.stockTexture!=proof.stockTexture||c.boundary!=boundary)){
                    cleanup();return decline();
                }
            }
            for(UINT slot=1;slot<slots;++slot){
                auto& o=outputs[slot];
                if(!o.stock)continue;
                bool made=allocating();
                if(o.fresh&&made){
                    R7AuxiliaryCreationScope scope;
                    made=SUCCEEDED(CandidateAuxTextureCreateHook.stdcall<HRESULT>(device,o.desc.Width,o.desc.Height,
                        1u,D3DUSAGE_RENDERTARGET,o.desc.Format,D3DPOOL_DEFAULT,&o.mirrorTexture,nullptr))&&
                        o.mirrorTexture&&allocating()&&o.mirrorTexture->GetLevelCount()==1&&allocating()&&
                        SUCCEEDED(o.mirrorTexture->GetSurfaceLevel(0,&o.mirror))&&o.mirror&&allocating();
                }
                bool distinct=made&&o.mirror&&o.mirrorTexture&&o.stock!=mirror&&
                    o.stockTexture!=(fresh?newMirrorTexture:proof.mirrorTexture)&&o.mirror!=stock&&o.mirror!=mirror&&
                    o.mirror!=stockDepth&&o.mirror!=o.stock&&o.mirrorTexture!=proof.stockTexture&&
                    o.mirrorTexture!=(fresh?newMirrorTexture:proof.mirrorTexture)&&o.mirrorTexture!=o.stockTexture;
                for(unsigned eye=0;eye<2&&distinct;++eye)
                    distinct=o.mirror!=pair.eyes[eye].color&&o.mirror!=pair.eyes[eye].depth&&
                        o.mirror!=pair.provenLiveColor[eye]&&o.mirror!=pair.provenLiveDepth[eye];
                for(unsigned j=0;j<count&&distinct;++j){
                    const auto& c=pair.sceneCopies[j];
                    if(j==o.selected&&!o.fresh)continue;
                    distinct=o.mirror!=c.stock&&o.mirror!=c.mirror&&o.mirror!=c.stockDepth&&o.mirror!=c.mirrorDepth&&
                        o.mirrorTexture!=c.stockTexture&&o.mirrorTexture!=c.mirrorTexture&&
                        o.stockTexture!=c.mirrorTexture&&
                        (o.stockTexture!=c.stockTexture||(j%2!=selected%2&&
                            c.stock==o.stock&&c.id==o.id&&c.boundary==boundary&&
                            (fullColor||c.epoch!=epoch)));
                }
                for(UINT n=1;n<slots&&distinct;++n)if(n!=slot&&outputs[n].stock)
                    distinct=o.mirror!=outputs[n].stock&&o.mirror!=outputs[n].mirror&&
                        o.mirrorTexture!=outputs[n].stockTexture&&o.mirrorTexture!=outputs[n].mirrorTexture&&
                        o.stockTexture!=outputs[n].mirrorTexture;
                IDirect3DTexture9* parent=nullptr;D3DSURFACE_DESC actual{};
                const bool valid=distinct&&allocating()&&
                    SUCCEEDED(o.mirror->GetContainer(IID_IDirect3DTexture9,reinterpret_cast<void**>(&parent)))&&
                    parent==o.mirrorTexture&&allocating()&&SUCCEEDED(o.mirror->GetDesc(&actual))&&allocating()&&
                    actual.Width==o.desc.Width&&actual.Height==o.desc.Height&&actual.Format==o.desc.Format&&
                    actual.Usage==o.desc.Usage&&actual.Pool==o.desc.Pool&&
                    actual.MultiSampleType==o.desc.MultiSampleType&&actual.MultiSampleQuality==o.desc.MultiSampleQuality;
                ReleaseCom(parent);
                if(!valid||!allocating()||!R7AuxiliaryUnbound(device,o.mirror)||!allocating()||
                    !verify(stock,stockDepth,allocating)){cleanup();return decline();}
            }
            if(stockDepth){
                bool allocated=false;
                const auto lease=pair.sceneCopies[depthSource];
                auto exactDepth=[&](){const auto& live=pair.sceneCopies[depthSource];
                    return allocating()&&live.stockDepth==lease.stockDepth&&live.mirrorDepth==lease.mirrorDepth&&
                        live.stockDepthTexture==lease.stockDepthTexture&&live.mirrorDepthTexture==lease.mirrorDepthTexture&&
                        live.depthTextureId==lease.depthTextureId&&live.depthSerial==lease.depthSerial&&
                        live.depthTextureEpoch==lease.depthTextureEpoch;};
                if(lease.stockDepth==stockDepth&&lease.mirrorDepth&&exactDepth()){
                    mirrorDepth=lease.mirrorDepth;mirrorDepth->AddRef();allocated=exactDepth();
                    if(stockDepthTexture&&allocated){
                        allocated=lease.stockDepthTexture==stockDepthTexture&&lease.depthTextureId==depthTextureId&&
                            lease.mirrorDepthTexture;
                        if(allocated){mirrorDepthTexture=lease.mirrorDepthTexture;mirrorDepthTexture->AddRef();}
                        allocated=allocated&&exactDepth();
                    }else if(lease.stockDepthTexture||lease.mirrorDepthTexture)allocated=false;
                }else if(seed&&allocating()){
                    if(stockDepthTexture){
                        R7AuxiliaryCreationScope scope;
                        allocated=SUCCEEDED(CandidateAuxTextureCreateHook.stdcall<HRESULT>(device,depthDesc.Width,
                            depthDesc.Height,1u,D3DUSAGE_DEPTHSTENCIL,depthDesc.Format,D3DPOOL_DEFAULT,
                            &mirrorDepthTexture,nullptr))&&mirrorDepthTexture&&mirrorDepthTexture!=stockDepthTexture&&
                            allocating()&&mirrorDepthTexture->GetLevelCount()==1&&allocating()&&
                            SUCCEEDED(mirrorDepthTexture->GetSurfaceLevel(0,&mirrorDepth))&&mirrorDepth&&allocating();
                    }else allocated=SUCCEEDED(device->CreateDepthStencilSurface(depthDesc.Width,depthDesc.Height,
                        depthDesc.Format,depthDesc.MultiSampleType,depthDesc.MultiSampleQuality,FALSE,&mirrorDepth,nullptr))&&
                        mirrorDepth&&allocating();
                }
                bool distinct=mirrorDepth&&mirrorDepth!=stockDepth&&mirrorDepth!=stock&&mirrorDepth!=mirror;
                for(unsigned eye=0;eye<2&&distinct;++eye)
                    distinct=mirrorDepth!=pair.eyes[eye].depth&&mirrorDepth!=pair.eyes[eye].color&&
                        mirrorDepth!=pair.provenLiveDepth[eye]&&mirrorDepth!=pair.provenLiveColor[eye];
                for(unsigned j=0;j<count&&distinct;++j){
                    const auto& c=pair.sceneCopies[j];
                    distinct=mirrorDepth!=c.stock&&mirrorDepth!=c.mirror&&mirrorDepth!=c.stockDepth&&
                        (j==depthSource||mirrorDepth!=c.mirrorDepth);
                }
                for(UINT slot=1;slot<slots&&distinct;++slot)
                    distinct=mirrorDepth!=outputs[slot].stock&&mirrorDepth!=outputs[slot].mirror;
                D3DSURFACE_DESC actual{};IDirect3DDevice9* depthOwner=nullptr;
                IDirect3DTexture9* depthParent=nullptr;
                bool parentOk=false;
                if(allocated&&distinct&&allocating()){
                    if(stockDepthTexture){
                        parentOk=mirrorDepthTexture&&mirrorDepthTexture!=stockDepthTexture&&
                            R7DepthTextureParent(device,mirrorDepth,&depthParent,actual)&&depthParent==mirrorDepthTexture;
                        for(unsigned j=0;j<count&&parentOk;++j){
                            const auto& c=pair.sceneCopies[j];
                            if(mirrorDepthTexture==c.stockTexture||mirrorDepthTexture==c.mirrorTexture||
                                mirrorDepthTexture==c.stockDepthTexture||
                                (j!=depthSource&&mirrorDepthTexture==c.mirrorDepthTexture))parentOk=false;
                        }
                    }else parentOk=SUCCEEDED(mirrorDepth->GetContainer(IID_IDirect3DDevice9,
                        reinterpret_cast<void**>(&depthOwner)))&&depthOwner==device&&allocating()&&
                        SUCCEEDED(mirrorDepth->GetDesc(&actual));
                }
                const bool valid=parentOk&&allocating()&&
                    actual.Width==depthDesc.Width&&actual.Height==depthDesc.Height&&actual.Format==depthDesc.Format&&
                    actual.Usage==D3DUSAGE_DEPTHSTENCIL&&actual.Pool==D3DPOOL_DEFAULT&&
                    actual.MultiSampleType==depthDesc.MultiSampleType&&actual.MultiSampleQuality==depthDesc.MultiSampleQuality;
                ReleaseCom(depthParent);ReleaseCom(depthOwner);
                if(!valid||!allocating()||
                    !(stockDepthTexture?R7DepthTextureUnbound(device,mirrorDepth,allocating):
                        R7AuxiliaryUnbound(device,mirrorDepth))||!allocating()||
                    !verify(stock,stockDepth,allocating)||!allocating()){
                    cleanup();return decline();
                }
            }
            // Hold one physical ticket across private raster, restoration,
            // stock raster and all lease publication/Release callbacks.
            const bool nativePhysical=nativeStamp.NeedsPhysicalTicket();
            nativeTicket=nativePhysical&&(!clear||nativeStamp.shape.Known())?
                nativeStamp.ReservePhysical():0;
            OutRunVR::DinoSidecar::NativeAuxiliaryInputGraph nativeInputs{};
            R7NativeStockSamplerIdentity stockIdentity;
            if(nativePhysical&&!nativeTicket){
                if(owner())ExternalAtomicReplayEpoch=0;
                cleanup();return decline();
            }
            // Before a physical overwrite retire every other eye receipt
            // for these exact stock colors. Keep the COM allocations for a
            // later full Clear; do not let an old snapshot become mono.
            if(allocating()){
                for(unsigned j=0;j<count;++j){
                    auto& c=pair.sceneCopies[j];
                    if(stockDepth&&c.stockDepth==stockDepth){
                        c.depthTextureEpoch=0;
                        if(seed&&j!=depthSource)c.depthSerial=0;
                    }
                    // Full Z-only reseeds may replace the physical placeholder
                    // of the opposite eye, but must never retire a valid color
                    // receipt solely because depth was cleared.
                    if((fullColor||(fullDepthOnly&&!c.colorValid))&&j!=selected&&c.stock==stock){
                        R7RetireSceneColorReceipt(c);
                    }
                    if(fullColor){
                        for(UINT slot=1;slot<slots;++slot)
                            if(outputs[slot].stock&&j!=outputs[slot].selected&&c.stock==outputs[slot].stock){
                                R7RetireSceneColorReceipt(c);
                            }
                    }
                }
            }
            R7InvalidateSealedContent();
            const auto serial=before+1;
            depthProof.serial=serial;
            auto current=[&](){return frameCurrent(serial);};
            IDirect3DSurface9* submittedDepth=nullptr;
            IDirect3DTexture9* submittedDepthTexture=nullptr;
            bool privateOk=false;
            if(current()&&wvpMatches(current)){
                InternalPassScope guard;
                auto bind=[&](IDirect3DSurface9* rt){return SetRenderTargetHook.stdcall<HRESULT>(device,0u,rt);};
                auto bindZ=[&](IDirect3DSurface9* z){return SetDepthStencilSurfaceHook.stdcall<HRESULT>(device,z);};
                auto bindExtra=[&](bool privateOutputs,bool detach,auto valid){
                    bool ok=true;
                    for(UINT slot=1;slot<slots;++slot){
                        auto* target=detach?nullptr:(privateOutputs?outputs[slot].mirror:outputs[slot].stock);
                        if(!detach&&!outputs[slot].stock)continue;
                        if(!valid()||FAILED(SetRenderTargetHook.stdcall<HRESULT>(device,slot,target)))ok=false;
                    }
                    return ok&&valid();
                };
                // Track the last successful installation of each physical
                // attachment. A Present may retire the frame between the
                // RT0, sparse MRT and INTZ setters, before privateGraphReady.
                // Do not infer ownership from the attempted draw or from
                // the tracked stock bindings.
                IDirect3DSurface9* installed[4]{};
                for(UINT slot=0;slot<slots;++slot)installed[slot]=stockGraph[slot];
                auto* installedDepth=stockDepth;
                bool installationReliable=true,viewportInstalled=false,scissorInstalled=false;
                auto installTarget=[&](UINT slot,IDirect3DSurface9* target){
                    if(!current())return false;
                    const auto hr=SetRenderTargetHook.stdcall<HRESULT>(device,slot,target);
                    if(SUCCEEDED(hr))installed[slot]=target;
                    else installationReliable=false;
                    return SUCCEEDED(hr)&&current();
                };
                auto installDepth=[&](IDirect3DSurface9* target){
                    if(!current())return false;
                    const auto hr=bindZ(target);
                    if(SUCCEEDED(hr))installedDepth=target;
                    else installationReliable=false;
                    return SUCCEEDED(hr)&&current();
                };
                auto installExtra=[&](bool detach){
                    for(UINT slot=1;slot<slots;++slot){
                        if(!detach&&!outputs[slot].stock)continue;
                        if(!installTarget(slot,detach?nullptr:outputs[slot].mirror))return false;
                    }
                    return current();
                };
                auto installViewport=[&](){
                    if(!current())return false;
                    const auto hr=device->SetViewport(&viewport);
                    viewportInstalled=SUCCEEDED(hr);
                    installationReliable&=viewportInstalled;
                    return viewportInstalled&&current();
                };
                auto installScissor=[&](){
                    if(!current())return false;
                    const auto hr=device->SetScissorRect(&clip);
                    scissorInstalled=SUCCEEDED(hr);
                    installationReliable&=scissorInstalled;
                    return scissorInstalled&&current();
                };
                bool inputDirty=false,privateGraphReady=false;
                if((!stockDepth||installDepth(nullptr))&&
                    (!multi||installExtra(true))&&installTarget(0,mirror)&&
                    (!multi||installExtra(false))&&
                    (!mirrorDepth||installDepth(mirrorDepth))&&
                    installViewport()&&installScissor()&&verify(mirror,mirrorDepth,current)){
                    privateGraphReady=true;
                    // Only the private attachments receive the deferred
                    // Clear. The original stock Clear already ran once.
                    const bool initialized=(!delayed&&!deferredDepthSeed)||
                        (SUCCEEDED(deferred.deferredClear(device,delayed?deferred.deferredFlags:deferredDepthFlags,
                            deferred.deferredColor,deferred.deferredZ,deferred.deferredStencil))&&
                         current()&&verify(mirror,mirrorDepth,current));
                    if(initialized&&(!depthOnly||clear||zeroColorWrites(current))){
                        // Sampler/UP getters and setters run AFTER initial RT/Z
                        // verification. A detached source proof does not prove
                        // the actual destination graph. Check every attachment
                        // immediately before the physical private raster.
                        auto verifyOutputs=[&](){
                            return (!depthOnly||clear||zeroColorWrites(current))&&
                                verify(mirror,mirrorDepth,current)&&wvpMatches(current);
                        };
                        auto guardedDraw=[&](){return verifyOutputs()?draw():E_FAIL;};
                        auto sampledDraw=[&](){
                            return R7ExecuteSceneSamplerDraw(device,selected%2,guardedDraw,
                                inputDirty,true,proof.stockTexture,forbiddenOutputs,slots-1,
                                nativePhysical?&nativeInputs:nullptr,&stockIdentity,
                                [](void* p){return (*static_cast<decltype(verifyOutputs)*>(p))();},
                                &verifyOutputs);};
                        const HRESULT hr=clear?guardedDraw():R7SceneAuxiliaryInputDraw(device,sampledDraw,
                            up,indexedUp,inputDirty,current);
                        privateOk=SUCCEEDED(hr)&&!inputDirty&&current()&&verify(mirror,mirrorDepth,current)&&wvpMatches(current)&&
                            (!depthOnly||clear||zeroColorWrites(current));
                    }
                }
                // A newer Present can install its own sparse MRT/Z graph
                // without replacing the device generation. In the incomplete
                // case a physically installed private RT0 is necessary:
                // merely detaching a live depth or MRT proves no ownership.
                const auto recoveryEpoch=PresentEpoch,recoveryBoundary=R7CandidateBoundarySerial;
                const bool retired=!stockFrame();
                bool partialRecovery=false;
                auto recovery=[&](){return owner()&&PresentEpoch==recoveryEpoch&&
                    R7CandidateBoundarySerial==recoveryBoundary&&
                    (!(retired||partialRecovery)||ExternalAtomicReplayEpoch!=PresentEpoch);};
                bool recoverable=stockFrame()||
                    (privateGraphReady&&recovery()&&verify(mirror,mirrorDepth,recovery));
                if(!recoverable&&!privateGraphReady&&installationReliable&&installed[0]==mirror){
                    partialRecovery=true;
                    // SetRenderTarget resets the viewport to the full target.
                    // Before the corresponding explicit setter, admit only
                    // the original or exact full-target raster rectangle.
                    // After the setter, require the requested value.
                    const D3DVIEWPORT9 full{0,0,desc.Width,desc.Height,0.0f,1.0f};
                    const RECT fullClip{0,0,static_cast<LONG>(desc.Width),static_cast<LONG>(desc.Height)};
                    D3DVIEWPORT9 actualVp{};RECT actualClip{};
                    auto graphCurrent=[&](){
                        return R7VerifyAuxiliaryOutputGraph(device,slots,installed,installedDepth,recovery);
                    };
                    recoverable=recovery()&&graphCurrent()&&
                        SUCCEEDED(device->GetViewport(&actualVp))&&recovery()&&
                        SUCCEEDED(device->GetScissorRect(&actualClip))&&recovery()&&
                        (std::memcmp(&actualVp,&viewport,sizeof(actualVp))==0||
                            (!viewportInstalled&&std::memcmp(&actualVp,&full,sizeof(actualVp))==0))&&
                        (std::memcmp(&actualClip,&clip,sizeof(actualClip))==0||
                            (!scissorInstalled&&std::memcmp(&actualClip,&fullClip,sizeof(actualClip))==0))&&
                        (!depthOnly||clear||zeroColorWrites(recovery))&&graphCurrent()&&recovery();
                }
                auto restore=[&](bool detachUnexpected){
                    bool restored=true;
                    if(stockDepth||detachUnexpected)
                        if(!recovery()||FAILED(bindZ(nullptr)))restored=false;
                    if((detachUnexpected||multi)&&!bindExtra(false,true,recovery))restored=false;
                    if(!recovery()||FAILED(bind(stock)))restored=false;
                    if(multi&&!bindExtra(false,false,recovery))restored=false;
                    if(stockDepth&&(!recovery()||FAILED(bindZ(stockDepth))))restored=false;
                    if(!recovery()||FAILED(device->SetViewport(&viewport)))restored=false;
                    if(!recovery()||FAILED(device->SetScissorRect(&clip)))restored=false;
                    if(depthOnly&&!clear&&!zeroColorWrites(recovery)){
                        // A retired partial graph conveys no authority to
                        // overwrite a successor's color-write mask.
                        if(retired||partialRecovery||!recovery())restored=false;
                        else{
                            for(UINT n=0;n<slots;++n){
                                if(n&&!stockGraph[n])continue;
                                if(!recovery()||FAILED(device->SetRenderState(colorWriteStates[n],0)))restored=false;
                            }
                            if(!zeroColorWrites(recovery))restored=false;
                        }
                    }
                    return recovery()&&verify(stock,stockDepth,recovery)&&restored&&
                        (!depthOnly||clear||zeroColorWrites(recovery));
                };
                const bool restored=recoverable&&recovery()&&restore(!privateOk);
                // After crossing a frame, a failed restore may have
                // relinquished the private RT0 witness. Never retry into
                // an unproved successor graph.
                if(!restored&&recoverable&&stockFrame()&&recovery())restore(true);
                dirty=inputDirty||!restored||!owner();
            }
            // A retired Present/boundary cannot authorize the old stock
            // raster or report its restore failure against a new frame.
            if(owner()&&!stockFrame()){
                stockIdentity.Release();cleanup();
                dirty=!owner();result=E_FAIL;return true;
            }
            if(dirty||!owner()){
                retire();
                result=E_FAIL;
            }else{
                if(!privateOk||!current())retire();
                if(!owner()||(depthOnly&&!clear&&!zeroColorWrites(owner))){
                    retire();
                    dirty=true;cleanup();result=E_FAIL;return true;
                }
                // Sampler parity is required even before a native leaf opens:
                // an offscreen producer may feed that leaf later this Present.
                // A restore callback can change the game's stock sampler after
                // the private draw restored its own bindings. Retire only the
                // candidate in that case; the original draw still runs once.
                stockIdentity.Verify();
                // A Present during private replay or sampler verification
                // terminates the original stock submission. Do not raster an
                // old producer in the newly seeded frame.
                if(owner()&&!stockFrame()){
                    stockIdentity.Release();cleanup();
                    dirty=!owner();result=E_FAIL;return true;
                }
                // The sampler readback itself can reenter attachment setters.
                // Never issue stock raster into an unrelated MRT/depth target.
                // A failed private producer has no sampler receipt, but it
                // still crossed the same physical restore boundary. Validate
                // the stock destination for BOTH success and fallback.
                if(!stockFrame()||!verify(stock,stockDepth,stockFrame)){
                    retire();cleanup();
                    dirty=!owner()||stockFrame();
                    result=E_FAIL;return true;
                }
                if(!stockFrame()||!wvpMatches(stockFrame)){
                    retire();stockIdentity.Release();cleanup();
                    dirty=!owner()||stockFrame();result=E_FAIL;return true;
                }
                result=draw();
                stockIdentity.Finish();
                bool extraProof=current()&&wvpMatches(current)&&(!depthOnly||clear||zeroColorWrites(current));
                for(UINT slot=1;extraProof&&slot<slots;++slot){
                    auto& o=outputs[slot];
                    if(o.stock)extraProof=R7SceneCopyProof(device,o.stock,o.id,o.stockTexture)&&current();
                }
                if(owner()&&SUCCEEDED(result)&&privateOk&&extraProof&&current()&&verify(stock,stockDepth,current)&&
                    R7SceneCopyProof(device,stock,proof.id,proof.stockTexture)&&current()&&
                    (!stockDepth||(depthIdentity()&&current()))&&
                    verify(stock,stockDepth,current)){
                    auto& entry=pair.sceneCopies[selected];
                    if(fresh){
                        entry={stock,mirror,proof.id,epoch,boundary,serial,newStockTexture,newMirrorTexture};
                        stock=mirror=nullptr;newStockTexture=newMirrorTexture=nullptr;
                    }
                    entry.epoch=epoch;entry.boundary=boundary;entry.serial=serial;
                    entry.colorValid=initializedColor;
                    if(stockDepth)entry.depthSerial=serial;
                    else R7RetireSceneColorReceipt(entry,false);
                    for(UINT slot=1;slot<slots;++slot){
                        auto& o=outputs[slot];
                        if(!o.stock)continue;
                        auto& e=pair.sceneCopies[o.selected];
                        if(o.fresh){
                            e={o.stock,o.mirror,o.id,epoch,boundary,serial,o.stockTexture,o.mirrorTexture};
                            o.stock=o.mirror=nullptr;o.stockTexture=o.mirrorTexture=nullptr;
                        }
                        e.epoch=epoch;e.boundary=boundary;e.serial=serial;e.colorValid=true;
                        // Only RT0 owns the common bound private depth lease.
                        // A secondary color can still own a detached INTZ.
                        R7RetireSceneColorReceipt(e,false);
                    }
                    if(stockDepth){
                        // Publish leases before Release can reenter Reset.
                        auto* retiredStock=entry.stockDepth;
                        auto* retiredMirror=entry.mirrorDepth;
                        auto* retiredStockTexture=entry.stockDepthTexture;
                        auto* retiredMirrorTexture=entry.mirrorDepthTexture;
                        IDirect3DSurface9* transferredStock=nullptr,*transferredMirror=nullptr;
                        IDirect3DTexture9* transferredStockTexture=nullptr,*transferredMirrorTexture=nullptr;
                        if(depthSource!=selected){
                            auto& previous=pair.sceneCopies[depthSource];
                            transferredStock=previous.stockDepth;transferredMirror=previous.mirrorDepth;
                            transferredStockTexture=previous.stockDepthTexture;
                            transferredMirrorTexture=previous.mirrorDepthTexture;
                            previous.stockDepth=previous.mirrorDepth=nullptr;previous.depthSerial=0;
                            previous.stockDepthTexture=previous.mirrorDepthTexture=nullptr;
                            previous.depthTextureId=previous.depthTextureEpoch=0;
                        }
                        entry.stockDepth=stockDepth;entry.mirrorDepth=mirrorDepth;
                        entry.stockDepthTexture=stockDepthTexture;entry.mirrorDepthTexture=mirrorDepthTexture;
                        entry.depthTextureId=depthTextureId;entry.depthTextureEpoch=stockDepthTexture?epoch:0;
                        submittedDepth=mirrorDepth;submittedDepthTexture=mirrorDepthTexture;
                        stockDepth=mirrorDepth=nullptr;stockDepthTexture=mirrorDepthTexture=nullptr;
                        ReleaseCom(retiredMirror);ReleaseCom(retiredStock);
                        ReleaseCom(transferredMirror);ReleaseCom(transferredStock);
                        ReleaseCom(retiredMirrorTexture);ReleaseCom(retiredStockTexture);
                        ReleaseCom(transferredMirrorTexture);ReleaseCom(transferredStockTexture);
                    }
                }else{
                    // A stock call may synchronously retire the frame. Its
                    // old candidate must not revoke a newly seeded Present.
                    retire();
                }
            }
            cleanup();
            if(!owner()){dirty=true;result=E_FAIL;return true;}
            // Re-prove the final retained depth endpoint after transferring
            // ownership and releasing the old owner's references. A
            // texture parent or DISCARD/format mutation cannot be credited
            // by a successful stock/private draw alone.
            if(expectedDepth&&current()){
                const auto& committed=pair.sceneCopies[selected];
                auto depthCurrent=[&](){return current()&&committed.stock==target&&
                    committed.id==proof.id&&committed.epoch==epoch&&committed.boundary==boundary&&
                    committed.depthSerial==serial&&committed.stockDepth==expectedDepth&&
                    committed.mirrorDepth==submittedDepth&&committed.mirrorDepthTexture==submittedDepthTexture&&
                    committed.depthTextureId==depthTextureId;};
                NativeAuxiliaryAttachmentLayout layout{};
                if(!submittedDepth||!depthCurrent()||
                    !R7SceneRetainedDepthProof(device,committed,depthCurrent,layout)||
                    !layout.Same(NativeAuxiliaryAttachmentLayout::From(depthDesc))||!depthCurrent())retire();
            }
            // Lease publication and the final temporary Release callbacks
            // can change stock attachments without advancing the content
            // serial. Prove the original graph before authorizing ANY
            // consumer or native FIFO receipt. Stock already ran once;
            // a dirty restoration must not trigger a second stock raster.
            if(stockFrame()){
                D3DVIEWPORT9 actualViewport{};RECT actualClip{};
                const bool restored=SUCCEEDED(device->GetViewport(&actualViewport))&&stockFrame()&&
                    SUCCEEDED(device->GetScissorRect(&actualClip))&&stockFrame()&&
                    std::memcmp(&actualViewport,&viewport,sizeof(viewport))==0&&
                    std::memcmp(&actualClip,&clip,sizeof(clip))==0&&
                    pair.simultaneousTargets==slots&&
                    R7VerifyAuxiliaryOutputGraph(device,slots,stockGraph,expectedDepth,stockFrame)&&
                    pair.simultaneousTargets==slots&&(wvpMatches(stockFrame)||!writerCurrent());
                if(!owner()){
                    dirty=true;result=E_FAIL;return true;
                }
                // Content or native FIFO retirement does not excuse an
                // escaped stock output. Only an actual frame boundary
                // cancels the old physical restore obligation.
                if(!restored&&stockFrame()){
                    retire();
                    dirty=true;result=E_FAIL;return true;
                }
            }
            // The exact offscreen color/depth lease identifies the eye.
            // A known eye's full Clear is a physical initialization receipt.
            // Deferred initialization belongs to the first actual producer;
            // do not silently match different deferred color/Z/stencil values.
            if(delayed||deferredDepthSeed)
                nativeInputs.initialization=R7SceneClearShape(delayed?deferred.deferredFlags:deferredDepthFlags,
                    deferred.deferredColor,deferred.deferredZ,deferred.deferredStencil);
            // Match the physically verified output graph, not just its
            // allocation roles. Identical MRT masks can hide format/size,
            // viewport/scissor and retained-Z lineage differences.
            if(nativePhysical){
                if(clear)nativeInputs.captured=true; // Clear samples no textures
                nativeInputs.CaptureRaster(viewport,clip);
                nativeInputs.outputRoles[0]=NativeSceneCopyRole(selected);
                nativeInputs.outputColor[0]=NativeAuxiliaryAttachmentLayout::From(desc);
                for(unsigned slot=1;slot<4;++slot)
                    if(outputs[slot].selected<count){
                        nativeInputs.outputRoles[slot]=NativeSceneCopyRole(outputs[slot].selected);
                        nativeInputs.outputColor[slot]=NativeAuxiliaryAttachmentLayout::From(outputs[slot].desc);
                    }
                if(expectedDepth){
                    nativeInputs.outputDepth=NativeAuxiliaryAttachmentLayout::From(depthDesc);
                    nativeInputs.retainedDepthRole=seed?0:NativeSceneCopyRole(depthSource);
                    nativeInputs.depthSeedFlags=seed?seedFlags&(D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL):0;
                }
            }
            // A write during the stock raster or final COM/graph readback
            // invalidates the producer receipt, not its physical HRESULT.
            if(stockFrame()&&!writerCurrent())dirty=true;
            if(!current()||!nativeStamp.CompletePhysical(nativeTicket)||
                !nativeStamp.RecordEye(selected%2,OutRunVR::DinoSidecar::NativeAuxiliaryRasterDomain::Offscreen,auxiliaryRole,nativeInputs)){
                retire();
            }
            return true;
        }

        // Exact color endpoint proof for explicit scene transfers. Unlike
        // creation tags alone, this proves both physical parents, level zero,
        // device and frozen layout. Hold local refs during every COM walk,
        // including the post-publication check after the caller's Release.
        struct R7SceneExplicitEndpoint {
            using Layout=OutRunVR::DinoSidecar::NativeAuxiliaryAttachmentLayout;
            Layout layout{};
            bool captured=false;
            template<class Current>
            bool Check(IDirect3DDevice9* device,IDirect3DSurface9* stock,IDirect3DSurface9* mirror,
                std::uint64_t id,IDirect3DTexture9* stockTexture,IDirect3DTexture9* mirrorTexture,
                Current current) noexcept {
                if(!current()||!stock||!mirror||stock==mirror||!id||
                    bool(stockTexture)!=bool(mirrorTexture)||(stockTexture&&stockTexture==mirrorTexture)||
                    !R7AuxiliarySurfaceEligible(stock)||!R7AuxiliarySurfaceEligible(mirror))return false;
                IDirect3DSurface9* a=nullptr,*b=nullptr;
                stock->AddRef();a=stock;
                if(current()){mirror->AddRef();b=mirror;}
                auto parentExact=[&](IDirect3DSurface9* surface,IDirect3DTexture9* expected){
                    if(!current())return false;
                    IDirect3DDevice9* ownerDevice=nullptr;
                    IDirect3DTexture9* parent=nullptr;IDirect3DSurface9* level=nullptr;
                    bool ok=false;
                    if(expected){
                        ok=SUCCEEDED(surface->GetContainer(IID_IDirect3DTexture9,
                            reinterpret_cast<void**>(&parent)))&&parent==expected&&current()&&
                            parent->GetLevelCount()==1&&current()&&SUCCEEDED(parent->GetDevice(&ownerDevice))&&
                            ownerDevice==device&&current()&&SUCCEEDED(parent->GetSurfaceLevel(0,&level))&&
                            level==surface&&current();
                    }else ok=SUCCEEDED(surface->GetContainer(IID_IDirect3DDevice9,
                        reinterpret_cast<void**>(&ownerDevice)))&&ownerDevice==device&&current();
                    ReleaseCom(level);ReleaseCom(parent);ReleaseCom(ownerDevice);
                    return ok&&current();
                };
                D3DSURFACE_DESC sd{},md{};
                // The exact parent walk below also proves the stock creation owner.
                // Read its type-specific tag once instead of repeating that COM walk.
                std::uint64_t tag=0;DWORD bytes=static_cast<DWORD>(sizeof(tag));
                bool ok=b&&current()&&(!stockTexture||R7AuxiliaryTextureCovered)&&
                    SUCCEEDED(a->GetPrivateData(stockTexture?R7AuxiliaryTextureGuid:R7AuxiliaryCreationGuid,&tag,&bytes))&&
                    bytes==sizeof(tag)&&tag==id&&current()&&
                    parentExact(a,stockTexture)&&parentExact(b,mirrorTexture)&&
                    SUCCEEDED(a->GetDesc(&sd))&&current()&&SUCCEEDED(b->GetDesc(&md))&&current()&&
                    sd.Width&&sd.Height&&sd.Usage==D3DUSAGE_RENDERTARGET&&md.Usage==sd.Usage&&
                    sd.Pool==D3DPOOL_DEFAULT&&md.Pool==sd.Pool&&
                    sd.MultiSampleType==D3DMULTISAMPLE_NONE&&md.MultiSampleType==sd.MultiSampleType&&
                    !sd.MultiSampleQuality&&!md.MultiSampleQuality;
                const auto observed=Layout::From(sd);
                ok=ok&&observed.Same(Layout::From(md))&&(!captured||layout.Same(observed));
                ReleaseCom(b);ReleaseCom(a);
                if(!ok||!current())return false;
                if(!captured){layout=observed;captured=true;}
                return true;
            }
            bool Contains(const RECT* rect) const noexcept {
                return captured&&(!rect||(rect->left>=0&&rect->top>=0&&
                    rect->right>rect->left&&rect->bottom>rect->top&&
                    static_cast<UINT>(rect->right)<=layout.width&&static_cast<UINT>(rect->bottom)<=layout.height));
            }
        };
        // Copy/resolve/fill never owns the device bindings or c64. Capture
        // the actual sparse graph once, then compare at physical boundaries.
        // An explicit new native writer retires the candidate without writing
        // stale constants. Silent shared-state mutation poisons the stock pair.
        struct R7ExplicitWriteWitness {
            IDirect3DDevice9* device;
            const std::uint64_t generation=ExternalAtomicCandidates.generation;
            const std::uint64_t epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            const std::uint64_t writer=OutRunVR::InternalWvp::Serial();
            const UINT slots=ExternalAtomicCandidates.simultaneousTargets;
            const bool raw=InternalStereoPass;
            const bool enabled=StereoBaseCallbacksArmed.load(std::memory_order_acquire)&&
                IsGameDevice(device)&&ExternalAtomicCandidates.device==device&&
                ExternalAtomicReplayEpoch&&ExternalAtomicReplayEpoch==epoch;
            IDirect3DSurface9* colors[4]{};
            IDirect3DSurface9* depth=nullptr;
            std::array<float,16> wvp{};
            D3DVIEWPORT9 viewport{};RECT clip{};
            bool captured=false,failed=false;
            // Non-owning copies of the actual bound scene leases. The pair
            // owns COM lifetime; every use requires the original generation.
            using Layout=OutRunVR::DinoSidecar::NativeAuxiliaryAttachmentLayout;
            static constexpr unsigned SceneCount=sizeof(ExternalAtomicCandidates.sceneCopies)/sizeof(ExternalAtomicCandidates.sceneCopies[0]);
            unsigned boundSlots[4]{SceneCount,SceneCount,SceneCount,SceneCount};
            R7AtomicCandidatePair::SceneCopy boundLeases[4]{};
            unsigned depthOwner=SceneCount;
            R7AtomicCandidatePair::SceneCopy depthLease{};
            Layout boundLayouts[4]{},boundZLayout{};
            std::uint64_t graphSerial=0;
            bool offscreen=false;
            bool Owned() const noexcept {
                return ExternalAtomicCandidates.device==device&&generation==ExternalAtomicCandidates.generation&&
                    epoch==PresentEpoch&&boundary==R7CandidateBoundarySerial;
            }
            bool Fail(bool dirty) noexcept {
                if(!failed&&Owned()){
                    ExternalAtomicReplayEpoch=0;
                    if(dirty){
                        R7InvalidateSealedContent();LastMainDepthClearStamp.Invalidate();
                        RightDepthSynchronized=RightStencilSynchronized=false;
                        FrameStereoIncomplete=FrameRightDrawFailed=true;
                    }
                }
                failed=true;return false;
            }
            bool Check(IDirect3DSurface9* excluded=nullptr) noexcept {
                if(!enabled)return !excluded;
                if(failed||!Owned())return false;
                if(writer!=OutRunVR::InternalWvp::Serial()||raw!=InternalStereoPass)return Fail(false);
                const auto serial=R7AuxiliaryContentSerial;
                auto stable=[&](){return Owned()&&writer==OutRunVR::InternalWvp::Serial()&&
                    serial==R7AuxiliaryContentSerial&&raw==InternalStereoPass&&slots==ExternalAtomicCandidates.simultaneousTargets;};
                auto bad=[&](){return Fail(captured&&stable());};
                if(!slots||slots>4||!stable())return bad();
                IDirect3DSurface9* observed[4]{};
                for(UINT i=0;i<slots;++i){
                    IDirect3DSurface9* rt=nullptr;
                    const auto hr=device->GetRenderTarget(i,&rt);
                    observed[i]=rt;
                    const bool ok=rt?SUCCEEDED(hr):(i&&(SUCCEEDED(hr)||hr==D3DERR_NOTFOUND));
                    ReleaseCom(rt);
                    if(!stable()||!ok)return bad();
                }
                IDirect3DSurface9* z=nullptr;
                const auto hr=device->GetDepthStencilSurface(&z);
                auto* const observedDepth=z;
                const bool depthOk=z?SUCCEEDED(hr):hr==D3DERR_NOTFOUND;
                ReleaseCom(z);
                std::array<float,16> actual{};D3DVIEWPORT9 vp{};RECT scissor{};
                if(!stable()||!depthOk||FAILED(device->GetViewport(&vp))||!stable()||
                    FAILED(device->GetScissorRect(&scissor))||!stable()||
                    FAILED(device->GetVertexShaderConstantF(64,actual.data(),4))||!stable())return bad();
                if(captured){
                    for(UINT i=0;i<slots;++i)if(colors[i]!=observed[i])return Fail(true);
                    if(depth!=observedDepth||std::memcmp(actual.data(),wvp.data(),sizeof(wvp))||
                        std::memcmp(&vp,&viewport,sizeof(vp))||std::memcmp(&scissor,&clip,sizeof(clip)))return Fail(true);
                }else{
                    if(!InternalStereoPass&&(observed[0]!=TrackedRenderTarget||observedDepth!=TrackedDepthStencil))return Fail(true);
                    for(UINT i=0;i<slots;++i)colors[i]=observed[i];
                    depth=observedDepth;wvp=actual;viewport=vp;clip=scissor;captured=true;
                }
                if(excluded){
                    if(!R7AuxiliarySurfaceEligible(excluded)||observedDepth==excluded)return Fail(false);
                    for(UINT i=0;i<slots;++i)if(observed[i]==excluded)return Fail(false);
                }
                return true;
            }
            bool OffscreenLeasesCurrent(const R7NativeAuxiliaryStamp& stamp,unsigned eye) noexcept {
                const auto& pair=ExternalAtomicCandidates;
                const auto serial=R7AuxiliaryContentSerial;
                auto current=[&](){return offscreen&&Owned()&&raw&&InternalStereoPass&&
                    pair.sceneTransferInFlight&&ExternalAtomicReplayEpoch==epoch&&
                    serial==R7AuxiliaryContentSerial&&(serial==graphSerial||serial==graphSerial+1)&&
                    slots==pair.simultaneousTargets&&TrackedRenderTarget==colors[0]&&
                    TrackedDepthStencil==depth&&!R7CandidateResetInFlight&&!R7VehicleStageInFlight&&
                    !OutRunVR::DinoSidecar::ActiveExternalStereoMesh&&stamp.Allowed()&&
                    Owned()&&serial==R7AuxiliaryContentSerial&&ExternalAtomicReplayEpoch==epoch;};
                if(!current())return false;
                for(UINT i=0;i<slots;++i){
                    if(!colors[i]){if(boundSlots[i]!=SceneCount)return false;continue;}
                    const auto j=boundSlots[i];
                    if(j>=SceneCount||j%2!=eye)return false;
                    const auto& c=pair.sceneCopies[j];const auto& b=boundLeases[i];
                    if(c.stock!=colors[i]||c.stock!=b.stock||c.mirror!=b.mirror||
                        c.stockTexture!=b.stockTexture||c.mirrorTexture!=b.mirrorTexture||
                        c.id!=b.id||c.epoch!=epoch||c.boundary!=boundary||c.colorValid!=b.colorValid||
                        (c.serial!=b.serial&&c.serial!=serial)||
                        c.stockDepth!=b.stockDepth||c.mirrorDepth!=b.mirrorDepth||
                        c.stockDepthTexture!=b.stockDepthTexture||c.mirrorDepthTexture!=b.mirrorDepthTexture||
                        c.depthSerial!=b.depthSerial||c.depthTextureId!=b.depthTextureId||
                        c.depthTextureEpoch!=b.depthTextureEpoch)return false;
                }
                if(depth){
                    if(depthOwner>=SceneCount||depthOwner%2!=eye)return false;
                    const auto& c=pair.sceneCopies[depthOwner];const auto& b=depthLease;
                    if(c.stock!=b.stock||c.mirror!=b.mirror||c.id!=b.id||c.epoch!=epoch||c.boundary!=boundary||
                        c.stockTexture!=b.stockTexture||c.mirrorTexture!=b.mirrorTexture||c.colorValid!=b.colorValid||
                        c.stockDepth!=depth||c.stockDepth!=b.stockDepth||c.mirrorDepth!=b.mirrorDepth||
                        c.stockDepthTexture!=b.stockDepthTexture||c.mirrorDepthTexture!=b.mirrorDepthTexture||
                        c.depthTextureId!=b.depthTextureId||c.depthTextureEpoch!=b.depthTextureEpoch||
                        !c.mirrorDepth||c.stockDepth==c.mirrorDepth||c.depthSerial!=graphSerial)return false;
                }
                return current();
            }
            bool OffscreenAliasesExact() const noexcept {
                const auto& pair=ExternalAtomicCandidates;
                for(UINT i=0;i<slots;++i){
                    if(!colors[i])continue;
                    const auto j=boundSlots[i];
                    if(j>=SceneCount)return false;
                    const auto& c=pair.sceneCopies[j];
                    if(R7SceneAuxiliaryPrivateSurface(c.stock))return false;
                    for(unsigned k=0;k<SceneCount;++k){
                        if(k==j)continue;
                        const auto& other=pair.sceneCopies[k];
                        if(c.mirror==other.stock||c.mirror==other.mirror||
                            c.mirror==other.stockDepth||c.mirror==other.mirrorDepth||
                            (c.stockTexture&&(c.stockTexture==other.mirrorTexture||
                             c.stockTexture==other.stockDepthTexture||c.stockTexture==other.mirrorDepthTexture))||
                            (other.stock==c.stock&&other.epoch==epoch&&other.boundary==boundary)||
                            (c.mirrorTexture&&(c.mirrorTexture==other.stockTexture||
                             c.mirrorTexture==other.mirrorTexture||c.mirrorTexture==other.stockDepthTexture||
                             c.mirrorTexture==other.mirrorDepthTexture)))return false;
                    }
                }
                if(depth){
                    const auto& b=depthLease;
                    for(unsigned j=0;j<SceneCount;++j){
                        const auto& c=pair.sceneCopies[j];
                        if(j!=depthOwner&&(c.stockDepth==depth&&c.depthSerial==graphSerial&&
                            c.epoch==epoch&&c.boundary==boundary))return false;
                        if(b.stockDepth==c.stock||b.stockDepth==c.mirror||b.stockDepth==c.mirrorDepth||
                            b.mirrorDepth==c.stock||b.mirrorDepth==c.mirror||b.mirrorDepth==c.stockDepth||
                            (j!=depthOwner&&b.mirrorDepth==c.mirrorDepth))return false;
                        if(b.stockDepthTexture&&(b.stockDepthTexture==c.stockTexture||
                            b.stockDepthTexture==c.mirrorTexture||b.stockDepthTexture==c.mirrorDepthTexture))return false;
                        if(b.mirrorDepthTexture&&(b.mirrorDepthTexture==c.stockTexture||
                            b.mirrorDepthTexture==c.mirrorTexture||b.mirrorDepthTexture==c.stockDepthTexture||
                            (j!=depthOwner&&b.mirrorDepthTexture==c.mirrorDepthTexture)))return false;
                    }
                }
                return true;
            }
            // The captured graph is re-read once after all COM queries.
            // Avoid a separate full MRT driver walk per private attachment.
            bool DetachedByWitness(IDirect3DSurface9* surface) const noexcept {
                if(!captured||!R7AuxiliarySurfaceEligible(surface)||surface==depth)return false;
                for(UINT i=0;i<slots;++i)if(surface==colors[i])return false;
                return true;
            }
            // Parent, device, creation tag, physical layout and retained Z
            // are re-proved before admission and after the final Release.
            // Mid-transaction checks use the frozen value/lease identities.
            bool VerifyOffscreen(const R7NativeAuxiliaryStamp& stamp,unsigned eye,bool capture) noexcept {
                const auto& pair=ExternalAtomicCandidates;
                const auto serial=R7AuxiliaryContentSerial;
                auto current=[&](){return serial==R7AuxiliaryContentSerial&&OffscreenLeasesCurrent(stamp,eye);};
                if(!current()||!OffscreenAliasesExact())return false;
                for(UINT i=0;i<slots;++i){
                    if(!colors[i])continue;
                    const auto& c=pair.sceneCopies[boundSlots[i]];
                    IDirect3DBaseTexture9* replacement=nullptr;Layout layout{};
                    bool ok=false;
                    if(c.colorValid){
                        ok=R7SceneColorSamplerProof(device,c,c.stockTexture,&replacement,current,true,&layout)&&
                            replacement==c.mirrorTexture;
                        ReleaseCom(replacement);
                    }else{
                        // RT0 is required by D3D9 even for a Z-only pass.
                        // Verify physical storage, never treat it as a color sample.
                        DWORD mask=~0u;
                        R7SceneExplicitEndpoint endpoint;
                        ok=i==0&&depth&&current()&&
                            SUCCEEDED(device->GetRenderState(D3DRS_COLORWRITEENABLE,&mask))&&!mask&&current()&&
                            endpoint.Check(device,c.stock,c.mirror,c.id,c.stockTexture,c.mirrorTexture,current);
                        layout=endpoint.layout;
                    }
                    if(!ok||!current()||(!capture&&!layout.Same(boundLayouts[i]))||
                        !DetachedByWitness(c.mirror)||!current())return false;
                    if(capture)boundLayouts[i]=layout;
                    if(i&&(layout.width!=boundLayouts[0].width||layout.height!=boundLayouts[0].height||
                        layout.samples!=boundLayouts[0].samples||layout.quality!=boundLayouts[0].quality))return false;
                }
                if(depth){
                    const auto& c=pair.sceneCopies[depthOwner];Layout layout{};
                    const bool ok=R7SceneRetainedDepthProof(device,c,current,layout);
                    if(!ok||!current()||(!capture&&!layout.Same(boundZLayout))||
                        layout.width!=boundLayouts[0].width||layout.height!=boundLayouts[0].height||
                        layout.samples!=boundLayouts[0].samples||layout.quality!=boundLayouts[0].quality||
                        !DetachedByWitness(c.mirrorDepth)||!current())return false;
                    if(capture)boundZLayout=layout;
                }
                return Check()&&current()&&OffscreenAliasesExact()&&current();
            }
            bool SceneEye(const R7NativeAuxiliaryStamp& stamp,unsigned eye) noexcept {
                if(!raw)return true;
                const auto& pair=ExternalAtomicCandidates;
                if(eye>=2||!enabled||!stamp.NeedsPhysicalTicket()||!stamp.Allowed()||
                    OutRunVR::DinoSidecar::ActiveExternalStereoMesh||R7CandidateResetInFlight||R7VehicleStageInFlight||
                    !Check()||!captured||!Owned()||!stamp.Allowed())return false;
                if(offscreen)return OffscreenLeasesCurrent(stamp,eye);
                if(TrackedRenderTarget==BackBuffer){
                    if(!R7RetainedMainDepthPair()||
                        (TrackedDepthStencil&&TrackedDepthStencil!=pair.provenLiveDepth[0])||
                        colors[0]!=(eye?RightEyeSurface:BackBuffer)||colors[0]!=pair.provenLiveColor[eye]||
                        depth!=(TrackedDepthStencil?pair.provenLiveDepth[eye]:nullptr))return false;
                    for(UINT i=1;i<slots;++i)if(colors[i])return false;
                    return Owned()&&raw==InternalStereoPass&&stamp.Allowed();
                }
                if(!colors[0]||colors[0]!=TrackedRenderTarget||depth!=TrackedDepthStencil||
                    !pair.sceneTransferInFlight||
                    (R7AuxiliaryFill.Current()&&R7AuxiliaryFill.rawIndependentOwner&&
                     !R7AuxiliaryFill.samplerIndependent))return false;
                graphSerial=R7AuxiliaryContentSerial;
                // The normal verified bind path can carry a retained Z
                // lease to another RT without moving its registry owner.
                // Require exactly one current owner, same eye, no alias.
                if(depth){
                    for(unsigned j=0;j<SceneCount;++j){
                        const auto& c=pair.sceneCopies[j];
                        if(c.stockDepth!=depth||c.depthSerial!=graphSerial||c.epoch!=epoch||c.boundary!=boundary)continue;
                        if(depthOwner!=SceneCount||j%2!=eye||!c.stock||!c.mirror||!c.id||!c.mirrorDepth||
                            bool(c.stockTexture)!=bool(c.mirrorTexture)||(c.colorValid&&!c.stockTexture))return false;
                        depthOwner=j;depthLease=c;
                    }
                    if(depthOwner==SceneCount)return false;
                }
                for(UINT i=0;i<slots;++i){
                    if(!colors[i])continue;
                    if(!R7AuxiliarySurfaceEligible(colors[i]))return false;
                    for(UINT n=0;n<i;++n)if(colors[n]==colors[i])return false;
                    unsigned found=SceneCount;
                    for(unsigned j=0;j<SceneCount;++j){
                        const auto& c=pair.sceneCopies[j];
                        if(c.stock!=colors[i]||c.epoch!=epoch||c.boundary!=boundary)continue;
                        if(found!=SceneCount||j%2!=eye||!c.id||!c.mirror||
                            bool(c.stockTexture)!=bool(c.mirrorTexture)||
                            (c.colorValid?!c.stockTexture:(!depth||i||j!=depthOwner))||
                            (!depth&&c.serial!=graphSerial))return false;
                        if(!c.colorValid)
                            for(UINT k=1;k<slots;++k)if(colors[k])return false;
                        // Valid texture-backed color can survive a verified
                        // bind; an invalid RT0 is only a Z-owned placeholder.
                        // Neither standalone nor uninitialized color becomes
                        // a sampleable receipt through this admission.
                        found=j;
                    }
                    if(found==SceneCount)return false;
                    boundSlots[i]=found;boundLeases[i]=pair.sceneCopies[found];
                }
                offscreen=true;
                return VerifyOffscreen(stamp,eye,true);
            }
            // A bound same-eye RT may be an explicit read source, never
            // a write destination. Its private image is detached and the
            // whole physical graph remains frozen throughout the copy.
            bool ReadSceneSource(const R7NativeAuxiliaryStamp& stamp,unsigned eye,
                IDirect3DSurface9* stock,IDirect3DSurface9* mirror) noexcept {
                if(!stock||!mirror||stock==mirror||stock==depth||mirror==depth)return false;
                if(offscreen){
                    for(UINT i=0;i<slots;++i)if(colors[i]==stock)
                        return boundSlots[i]<SceneCount&&boundSlots[i]%2==eye&&
                            boundLeases[i].colorValid&&boundLeases[i].mirror==mirror&&OffscreenLeasesCurrent(stamp,eye)&&
                            DetachedByWitness(mirror)&&Check()&&OffscreenLeasesCurrent(stamp,eye);
                }
                return R7AuxiliaryUnbound(device,stock,mirror);
            }
            bool PreservesBoundDepth(IDirect3DSurface9* destination) const noexcept {
                return !offscreen||!depth||(destination!=depthLease.stock&&destination!=depthLease.mirror&&
                    destination!=depthLease.stockDepth&&destination!=depthLease.mirrorDepth);
            }
            // Color-only explicit writes never modify the unrelated bound Z.
            // Carry exactly that retained lease after final graph readback,
            // and record normalized MRT/geometry roles in the native FIFO.
            bool FinishSceneEye(const R7NativeAuxiliaryStamp& stamp,unsigned eye,
                OutRunVR::DinoSidecar::NativeAuxiliaryInputGraph& inputs) noexcept {
                if(!offscreen)return !raw||SceneEye(stamp,eye);
                if(R7AuxiliaryContentSerial!=graphSerial+1||!VerifyOffscreen(stamp,eye,false))return false;
                auto& pair=ExternalAtomicCandidates;
                for(UINT i=0;i<slots;++i){
                    if(!colors[i])continue;
                    auto& c=pair.sceneCopies[boundSlots[i]];
                    if(c.serial!=boundLeases[i].serial&&c.serial!=R7AuxiliaryContentSerial)return false;
                    inputs.boundRoles[i]=OutRunVR::DinoSidecar::NativeSceneCopyRole(boundSlots[i]);
                    inputs.boundColor[i]=boundLayouts[i];
                    if(c.colorValid)inputs.boundColorValidMask|=static_cast<std::uint8_t>(1u<<i);
                }
                if(depth){
                    inputs.boundDepthRole=OutRunVR::DinoSidecar::NativeSceneCopyRole(depthOwner);inputs.boundDepth=boundZLayout;
                    pair.sceneCopies[depthOwner].depthSerial=R7AuxiliaryContentSerial;
                }
                // The unchanged, already valid bound color is now proved
                // in the same serial as its retained depth; no new pixels.
                for(UINT i=0;i<slots;++i)if(colors[i]&&boundLeases[i].colorValid)
                    pair.sceneCopies[boundSlots[i]].serial=R7AuxiliaryContentSerial;
                inputs.CaptureRaster(viewport,clip);
                return true;
            }
        };

        // The stock color may be reused by the opposite eye after a full
        // overwrite; the private color and both texture identities may not
        // alias another role or any depth attachment.
        bool R7ExplicitSceneAliasesExact(unsigned slot,IDirect3DSurface9* stock,IDirect3DSurface9* mirror,
            std::uint64_t id,IDirect3DTexture9* stockTexture,IDirect3DTexture9* mirrorTexture) noexcept
        {
            const auto& pair=ExternalAtomicCandidates;
            if(!stock||!mirror||stock==mirror||!id||(stockTexture&&stockTexture==mirrorTexture))return false;
            for(unsigned i=0;i<sizeof(pair.sceneCopies)/sizeof(pair.sceneCopies[0]);++i){
                const auto& c=pair.sceneCopies[i];
                if(stock==c.stockDepth||stock==c.mirrorDepth||mirror==c.stockDepth||mirror==c.mirrorDepth||
                    (stockTexture&&(stockTexture==c.stockDepthTexture||stockTexture==c.mirrorDepthTexture))||
                    (mirrorTexture&&(mirrorTexture==c.stockDepthTexture||mirrorTexture==c.mirrorDepthTexture)))return false;
                if(i==slot)continue;
                if(stock==c.mirror||mirror==c.stock||mirror==c.mirror||
                    (stockTexture&&stockTexture==c.mirrorTexture)||
                    (mirrorTexture&&(mirrorTexture==c.stockTexture||mirrorTexture==c.mirrorTexture)))return false;
                if(c.stock==stock&&(!stockTexture||c.stockTexture!=stockTexture||c.id!=id||i%2==slot%2))return false;
                if(stockTexture&&c.stockTexture==stockTexture&&c.stock!=stock)return false;
            }
            return true;
        }

        bool R7TrySceneAuxiliaryStretch(IDirect3DDevice9* device,
            IDirect3DSurface9* source,const RECT* sourceRect,
            IDirect3DSurface9* destination,const RECT* destinationRect,
            D3DTEXTUREFILTERTYPE filter,HRESULT& result,R7ExplicitWriteWitness& witness) noexcept
        {
            auto& pair=ExternalAtomicCandidates;
            if(!StereoBaseCallbacksArmed.load(std::memory_order_acquire)||!IsGameDevice(device)||
                !ExternalAtomicReplayEpoch||ExternalAtomicReplayEpoch!=PresentEpoch)return false;
            R7SceneTransferScope transfer(pair);
            if(!transfer.Current()){ExternalAtomicReplayEpoch=0;return false;}
            const int tainted=R7SceneAuxiliarySource(source);
            int srcEye=source&&source==BackBuffer?0:source&&source==RightEyeSurface?1:-1;
            const int dstEye=destination&&destination==BackBuffer?0:destination&&destination==RightEyeSurface?1:-1;
            const auto generation=pair.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            if(dstEye>=0){
                const bool screenAllowed=R7NativeOrderedMainScreenAllowed(false,true);
                if(pair.generation!=generation||PresentEpoch!=epoch||R7CandidateBoundarySerial!=boundary){
                    result=E_FAIL;return true; // old copy cannot write into successor
                }
                if(!screenAllowed){
                    ExternalAtomicReplayEpoch=0;
                    return false; // common owner executes the stock copy once
                }
            }
            const auto before=R7AuxiliaryContentSerial;
            const auto writer=OutRunVR::InternalWvp::Serial();
            // A copy is a physical submission with its own shape, not the
            // raster shape of any enclosing callback. Keep the exact rectangles
            // and filter stable across the two device calls.
            using namespace OutRunVR::DinoSidecar;
            const RECT savedSource=sourceRect?*sourceRect:RECT{};
            const RECT savedDestination=destinationRect?*destinationRect:RECT{};
            const NativeAuxiliaryRasterShape copyShape{NativeAuxiliaryRasterKind::Stretch,
                {static_cast<std::uint32_t>(filter),unsigned(bool(sourceRect))|unsigned(bool(destinationRect))*2u,
                 static_cast<std::uint32_t>(savedSource.left),static_cast<std::uint32_t>(savedSource.top),
                 static_cast<std::uint32_t>(savedSource.right),static_cast<std::uint32_t>(savedSource.bottom),
                 static_cast<std::uint32_t>(savedDestination.left),static_cast<std::uint32_t>(savedDestination.top),
                 static_cast<std::uint32_t>(savedDestination.right),static_cast<std::uint32_t>(savedDestination.bottom)}};
            ScopedNativeAuxiliaryRasterShape copyScope(copyShape);
            const R7NativeAuxiliaryStamp nativeStamp{};
            auto owner=[&](){return pair.generation==generation&&pair.device==device&&
                epoch==PresentEpoch&&boundary==R7CandidateBoundarySerial;};
            auto current=[&](std::uint64_t serial){return transfer.Current()&&owner()&&OutRunVR::InternalWvp::Serial()==writer&&nativeStamp.Allowed()&&ExternalAtomicReplayEpoch==epoch&&
                R7AuxiliaryContentSerial==serial&&!FrameStereoIncomplete&&!FrameRightDrawFailed&&
                !OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire)&&
                ActiveOcclusionQueries.load(std::memory_order_acquire)==0;};
            auto stock=[&](){return StretchRectHook.stdcall<HRESULT>(device,source,sourceRect,
                destination,destinationRect,filter);};
            auto sameRect=[](const RECT* actual,const RECT& saved){
                return !actual||(actual->left==saved.left&&actual->top==saved.top&&
                    actual->right==saved.right&&actual->bottom==saved.bottom);
            };
            auto rectsCurrent=[&](){return sameRect(sourceRect,savedSource)&&sameRect(destinationRect,savedDestination);};
            auto copy=[&](IDirect3DSurface9* s,IDirect3DSurface9* d){
                return StretchRectHook.stdcall<HRESULT>(device,s,sourceRect?&savedSource:nullptr,
                    d,destinationRect?&savedDestination:nullptr,filter);
            };
            std::uint64_t physicalTicket=0;
            auto retire=[&](){
                if(!owner())return;
                ExternalAtomicReplayEpoch=0;
                auto* active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
                if((physicalTicket||(witness.raw&&nativeStamp.NeedsPhysicalTicket()))&&active&&active==nativeStamp.replay&&active->key.Same(nativeStamp.key)&&
                    active->opened==nativeStamp.group&&active->physicalEntries==nativeStamp.entry&&
                    active->physicalDepth==nativeStamp.depth){
                    if(physicalTicket&&active->openRasterTicket==physicalTicket)active->openRasterTicket=0;
                    active->failed=true;
                }
            };
            const bool nativePhysical=nativeStamp.NeedsPhysicalTicket();
            const bool rawStock=InternalStereoPass;
            auto reserve=[&](){return physicalTicket=nativePhysical?nativeStamp.ReservePhysical():0;};
            NativeAuxiliaryAttachmentLayout copySource{},copyDestination{};
            auto liveLayoutExact=[&](unsigned eye,IDirect3DSurface9* live,IDirect3DSurface9* isolated,
                NativeAuxiliaryAttachmentLayout& frozen,const RECT* rectangle,std::uint64_t serial){
                auto valid=[&](){return current(serial)&&eye<2&&live&&isolated&&live!=isolated&&
                    pair.provenLiveColor[eye]==live&&pair.provenLiveLeases[eye].color==live&&
                    pair.eyes[eye].color==isolated;};
                if(!valid())return false;
                IDirect3DSurface9* a=nullptr,*b=nullptr;
                live->AddRef();a=live;
                if(valid()){isolated->AddRef();b=isolated;}
                D3DSURFACE_DESC sd{},md{};
                const bool ok=b&&valid()&&SUCCEEDED(a->GetDesc(&sd))&&valid()&&
                    SUCCEEDED(b->GetDesc(&md))&&valid()&&sd.Width&&sd.Height&&sd.Usage==md.Usage&&sd.Pool==md.Pool;
                const auto layout=NativeAuxiliaryAttachmentLayout::From(sd);
                const bool matched=ok&&layout.Same(NativeAuxiliaryAttachmentLayout::From(md))&&
                    (!frozen.width||frozen.Same(layout))&&
                    (!rectangle||(rectangle->left>=0&&rectangle->top>=0&&rectangle->right>rectangle->left&&
                        rectangle->bottom>rectangle->top&&static_cast<UINT>(rectangle->right)<=layout.width&&
                        static_cast<UINT>(rectangle->bottom)<=layout.height));
                ReleaseCom(b);ReleaseCom(a);
                if(!matched||!valid())return false;
                frozen=layout;return true;
            };
            auto complete=[&](std::uint64_t token,unsigned eye,NativeAuxiliaryRasterDomain domain,
                unsigned role,int sourceSlot,int destinationSlot){
                NativeAuxiliaryInputGraph inputs{};
                inputs.captured=true;
                inputs.copySource=copySource;inputs.copyDestination=copyDestination;
                if(sourceSlot>=0){
                    inputs.color=1u;inputs.aliases[0]=1u;
                    inputs.sceneRoles[0]=NativeSceneCopyRole(static_cast<unsigned>(sourceSlot));
                }
                if(destinationSlot>=0)
                    inputs.outputRoles[0]=NativeSceneCopyRole(static_cast<unsigned>(destinationSlot));
                if(nativePhysical&&(!token||!witness.FinishSceneEye(nativeStamp,eye,inputs)||
                    !current(before+1)||!nativeStamp.CompletePhysical(token)||
                    !nativeStamp.RecordEye(eye,domain,role,inputs)||!current(before+1)))retire();
            };
            constexpr unsigned copyCount=sizeof(pair.sceneCopies)/sizeof(pair.sceneCopies[0]);
            auto advanceOther=[&](unsigned selected,std::uint64_t serial){
                for(unsigned i=0;i<copyCount;++i){
                    auto& other=pair.sceneCopies[i];
                    if(i!=selected&&other.stock&&other.mirror&&other.epoch==epoch&&other.boundary==boundary&&
                        other.serial==before)other.serial=serial;
                }
            };
            if(tainted>=0&&dstEye>=0){
                // A scene snapshot may composite only into its exact live eye.
                int selected=tainted;
                bool found=false,ambiguous=false;
                for(unsigned i=static_cast<unsigned>(dstEye);i<copyCount;i+=2)
                    if(pair.sceneCopies[i].stock==source){
                        if(found)ambiguous=true;
                        selected=static_cast<int>(i);found=true;
                    }
                const auto proof=pair.sceneCopies[selected];
                R7SceneExplicitEndpoint sourceEndpoint;
                auto receiptCurrent=[&](){
                    const auto& c=pair.sceneCopies[selected];
                    return owner()&&c.colorValid&&c.stock==proof.stock&&c.mirror==proof.mirror&&
                        c.stockTexture==proof.stockTexture&&c.mirrorTexture==proof.mirrorTexture&&
                        c.id==proof.id&&c.epoch==proof.epoch&&c.boundary==proof.boundary&&c.serial==proof.serial;
                };
                auto sourceExact=[&](std::uint64_t serial){
                    auto valid=[&](){return current(serial)&&receiptCurrent();};
                    return valid()&&R7ExplicitSceneAliasesExact(static_cast<unsigned>(selected),source,proof.mirror,
                        proof.id,proof.stockTexture,proof.mirrorTexture)&&sourceEndpoint.Check(device,source,proof.mirror,
                        proof.id,proof.stockTexture,proof.mirrorTexture,valid)&&sourceEndpoint.Contains(sourceRect)&&
                        valid()&&witness.Check()&&valid();
                };
                const bool admitted=found&&!ambiguous&&dstEye==selected%2&&witness.SceneEye(nativeStamp,static_cast<unsigned>(dstEye))&&
                    proof.colorValid&&proof.mirror&&proof.epoch==epoch&&proof.boundary==boundary&&(proof.stockTexture||proof.serial==before)&&
                    pair.provenLiveColor[dstEye]==destination&&pair.eyes[dstEye].color&&
                    R7AuxiliaryCreationCovered&&R7CandidateReadbackCovered&&current(before)&&
                    sourceExact(before)&&current(before)&&
                    witness.ReadSceneSource(nativeStamp,static_cast<unsigned>(dstEye),source,proof.mirror)&&current(before)&&receiptCurrent();
                IDirect3DSurface9* mirror=nullptr;
                IDirect3DSurface9* target=nullptr;
                if(admitted){
                    mirror=proof.mirror;mirror->AddRef();
                    if(current(before)){target=pair.eyes[dstEye].color;target->AddRef();}
                }
                const bool layouts=mirror&&target&&sourceEndpoint.captured&&(copySource=sourceEndpoint.layout).width&&
                    liveLayoutExact(static_cast<unsigned>(dstEye),destination,target,copyDestination,destinationRect,before)&&receiptCurrent()&&
                    (!nativePhysical||!destinationRect||(savedDestination.left>=0&&savedDestination.top>=0&&
                    savedDestination.right>savedDestination.left&&savedDestination.bottom>savedDestination.top&&
                    static_cast<UINT>(savedDestination.right)<=copyDestination.width&&static_cast<UINT>(savedDestination.bottom)<=copyDestination.height));
                // Layout/lease capture may retire the owner before any
                // physical copy. Do not invalidate or raster its successor.
                if(!owner()){ReleaseCom(target);ReleaseCom(mirror);result=E_FAIL;return true;}
                R7InvalidateSealedContent();
                const auto serial=before+1;
                const auto ticket=layouts&&sourceExact(serial)&&liveLayoutExact(static_cast<unsigned>(dstEye),destination,target,copyDestination,destinationRect,serial)&&witness.Check()&&witness.SceneEye(nativeStamp,static_cast<unsigned>(dstEye))&&current(serial)&&rectsCurrent()?reserve():0;
                if(!layouts||!mirror||!target||!current(serial)||!rectsCurrent()||(nativePhysical&&!ticket))retire();
                if(!owner()){ReleaseCom(target);ReleaseCom(mirror);result=E_FAIL;return true;}
                result=stock();
                const bool stockSafe=witness.Check();
                if(stockSafe&&SUCCEEDED(result)&&mirror&&target&&current(serial)&&rectsCurrent()&&
                    receiptCurrent()&&pair.sceneCopies[selected].stock==source&&pair.sceneCopies[selected].mirror==mirror&&
                    liveLayoutExact(static_cast<unsigned>(dstEye),destination,target,copyDestination,destinationRect,serial)&&
                    sourceExact(serial)&&current(serial)&&
                    witness.ReadSceneSource(nativeStamp,static_cast<unsigned>(dstEye),source,mirror)&&current(serial)&&witness.Check()&&current(serial)&&
                    ([&](){const auto hr=copy(mirror,target);const bool safe=witness.Check();return safe&&SUCCEEDED(hr);})()&&current(serial)&&rectsCurrent()&&
                    sourceExact(serial)&&current(serial)&&
                    witness.ReadSceneSource(nativeStamp,static_cast<unsigned>(dstEye),source,mirror)&&current(serial)&&receiptCurrent()){
                    // The source is still unchanged; another immediate
                    // same-eye copy can use exactly the same private pixels.
                    pair.sceneCopies[selected].serial=serial;
                    advanceOther(selected,serial);
                }else retire();
                auto* const submittedMirror=mirror;auto* const submittedTarget=target;
                ReleaseCom(target);ReleaseCom(mirror);
                const auto& committed=pair.sceneCopies[selected];
                auto published=[&](){return current(serial)&&committed.stock==source&&committed.mirror==submittedMirror&&
                    committed.id==proof.id&&committed.stockTexture==proof.stockTexture&&committed.mirrorTexture==proof.mirrorTexture&&
                    committed.epoch==epoch&&committed.boundary==boundary&&committed.serial==serial&&committed.colorValid;};
                const bool finalSource=published()&&sourceEndpoint.Check(device,source,submittedMirror,proof.id,
                    proof.stockTexture,proof.mirrorTexture,published)&&sourceEndpoint.Contains(sourceRect)&&
                    R7ExplicitSceneAliasesExact(static_cast<unsigned>(selected),source,submittedMirror,proof.id,
                        proof.stockTexture,proof.mirrorTexture)&&published();
                if(!finalSource||!liveLayoutExact(static_cast<unsigned>(dstEye),destination,submittedTarget,copyDestination,destinationRect,serial)||!witness.Check()||!witness.SceneEye(nativeStamp,static_cast<unsigned>(dstEye))||!current(serial)||!rectsCurrent()||committed.stock!=source||committed.mirror!=submittedMirror||
                    committed.id!=proof.id||committed.stockTexture!=proof.stockTexture||
                    committed.mirrorTexture!=proof.mirrorTexture||committed.epoch!=epoch||committed.boundary!=boundary||
                    committed.serial!=serial||!committed.colorValid||pair.eyes[dstEye].color!=submittedTarget)retire();
                else complete(ticket,static_cast<unsigned>(dstEye),NativeAuxiliaryRasterDomain::CopyToScene,1u,selected,-1);
                return true;
            }
            // Propagate a full explicit copy through a scene-dependent RTT
            // graph, but only from the single current physical producer.
            // The stock copy still executes exactly once on every rejection.
            auto reject=[&](){
                // A false return delegates the physical copy to StretchRectDest.
                // Never delegate an old submission after its owner retired.
                if(!owner()){result=E_FAIL;return true;}
                if(tainted>=0||(rawStock&&srcEye>=0)||OutRunVR::InternalWvp::Serial()!=writer)retire();
                return false;
            };
            int upstream=-1;
            if(tainted>=0){
                for(unsigned i=0;i<copyCount;++i){
                    const auto& entry=pair.sceneCopies[i];
                    if(entry.colorValid&&entry.stock==source&&entry.mirror&&entry.epoch==epoch&&
                        entry.boundary==boundary&&(entry.stockTexture||entry.serial==before)){
                        if(upstream>=0)return reject();
                        upstream=static_cast<int>(i);
                    }
                }
                if(upstream<0)return reject();
                srcEye=upstream%2;
            }
            if(srcEye<0||dstEye>=0||
                !source||source==destination||!current(before)||!witness.SceneEye(nativeStamp,static_cast<unsigned>(srcEye))||
                !witness.PreservesBoundDepth(destination))
                return reject();
            const auto upstreamReceipt=pair.sceneCopies[upstream>=0?static_cast<unsigned>(upstream):0u];
            R7SceneExplicitEndpoint upstreamEndpoint,destinationEndpoint;
            auto* const input=upstream>=0?upstreamReceipt.mirror:pair.eyes[srcEye].color;
            auto inputCurrent=[&](std::uint64_t serial){
                if(!input||!current(serial))return false;
                if(upstream<0)return liveLayoutExact(static_cast<unsigned>(srcEye),source,input,copySource,sourceRect,serial);
                const auto& entry=pair.sceneCopies[upstream];
                auto same=[&](){return current(serial)&&entry.colorValid&&entry.stock==source&&entry.mirror==input&&
                    entry.id==upstreamReceipt.id&&entry.stockTexture==upstreamReceipt.stockTexture&&
                    entry.mirrorTexture==upstreamReceipt.mirrorTexture&&entry.epoch==epoch&&entry.boundary==boundary&&
                    (entry.stockTexture||entry.serial==before||entry.serial==serial);};
                return same()&&R7ExplicitSceneAliasesExact(static_cast<unsigned>(upstream),source,input,upstreamReceipt.id,
                    upstreamReceipt.stockTexture,upstreamReceipt.mirrorTexture)&&
                    upstreamEndpoint.Check(device,source,input,upstreamReceipt.id,upstreamReceipt.stockTexture,
                        upstreamReceipt.mirrorTexture,same)&&upstreamEndpoint.Contains(sourceRect)&&same()&&
                    witness.ReadSceneSource(nativeStamp,static_cast<unsigned>(srcEye),source,input)&&same();
            };
            if(!inputCurrent(before))return reject();
            auto proof=R7CaptureAuxiliaryFill(device,destination,rawStock);
            if(!proof.id||!current(before)||!R7SceneSurfaceProof(device,destination,proof.id)||
                !current(before))return reject();
            unsigned selected=copyCount;
            for(unsigned i=static_cast<unsigned>(srcEye);i<copyCount;i+=2){
                if(pair.sceneCopies[i].stock==destination){selected=i;break;}
                if(selected==copyCount&&!pair.sceneCopies[i].stock)selected=i;
            }
            if(selected==copyCount)return reject(); // retain all tainted identities; never evict one
            const auto existing=pair.sceneCopies[selected];
            auto destinationLeaseCurrent=[&](){
                const auto& c=pair.sceneCopies[selected];
                return owner()&&c.stock==existing.stock&&c.mirror==existing.mirror&&
                    c.stockTexture==existing.stockTexture&&c.mirrorTexture==existing.mirrorTexture&&c.id==existing.id&&
                    c.stockDepth==existing.stockDepth&&c.mirrorDepth==existing.mirrorDepth&&
                    c.stockDepthTexture==existing.stockDepthTexture&&c.mirrorDepthTexture==existing.mirrorDepthTexture;
            };
            D3DSURFACE_DESC desc{},actual{};
            if(FAILED(destination->GetDesc(&desc))||!current(before)||!desc.Width||!desc.Height||
                desc.Usage!=D3DUSAGE_RENDERTARGET||desc.Pool!=D3DPOOL_DEFAULT||
                desc.MultiSampleType!=D3DMULTISAMPLE_NONE||desc.MultiSampleQuality)return reject();
            // A crop/scale from a valid source can initialize the whole
            // destination, including an explicit full-sized destination RECT.
            // Only destination coverage determines whether old pixels survive.
            const bool fullDestination=!destinationRect||(!savedDestination.left&&!savedDestination.top&&
                savedDestination.right>0&&savedDestination.bottom>0&&
                static_cast<UINT>(savedDestination.right)==desc.Width&&
                static_cast<UINT>(savedDestination.bottom)==desc.Height);
            if(!fullDestination&&(!existing.colorValid||!existing.stock||!existing.mirror||existing.epoch!=epoch||
                existing.boundary!=boundary||(!existing.stockTexture&&existing.serial!=before)))return reject();
            IDirect3DSurface9* mirror=nullptr;
            IDirect3DTexture9* stockTexture=nullptr;
            IDirect3DTexture9* mirrorTexture=nullptr;
            if(!R7SceneSurfaceProof(device,destination,proof.id,&stockTexture)||!current(before)||
                (existing.stock&&(existing.stockTexture!=stockTexture||existing.id!=proof.id))){
                ReleaseCom(stockTexture);return reject();
            }
            for(unsigned i=0;i<copyCount;++i){
                const auto& entry=pair.sceneCopies[i];
                if(i==selected)continue;
                if(entry.stock==destination&&(!stockTexture||entry.stockTexture!=stockTexture||entry.id!=proof.id)){
                    ReleaseCom(stockTexture);return reject();
                }
                if(destination==entry.mirror||(stockTexture&&stockTexture==entry.mirrorTexture)){
                    ReleaseCom(stockTexture);return reject();
                }
            }
            IDirect3DSurface9* stockLease=destination;stockLease->AddRef();
            if(current(before)&&destinationLeaseCurrent()){
                if(existing.mirror){
                    mirror=existing.mirror;mirror->AddRef();
                    if(current(before)&&destinationLeaseCurrent()&&existing.mirrorTexture){
                        mirrorTexture=existing.mirrorTexture;mirrorTexture->AddRef();
                    }
                }else if(stockTexture){
                    R7AuxiliaryCreationScope scope;
                    if(FAILED(CandidateAuxTextureCreateHook.stdcall<HRESULT>(device,desc.Width,desc.Height,
                        1u,D3DUSAGE_RENDERTARGET,desc.Format,D3DPOOL_DEFAULT,&mirrorTexture,nullptr))||
                        !mirrorTexture||!current(before)||mirrorTexture==stockTexture||
                        mirrorTexture->GetLevelCount()!=1||!current(before)||
                        FAILED(mirrorTexture->GetSurfaceLevel(0,&mirror))||!current(before))
                        ReleaseCom(mirror);
                }else if(FAILED(CandidateAuxCreateHook.stdcall<HRESULT>(device,desc.Width,desc.Height,
                    desc.Format,desc.MultiSampleType,desc.MultiSampleQuality,FALSE,&mirror,nullptr)))
                    ReleaseCom(mirror);
            }
            // Verify that the returned private surface is level zero of the
            // independently allocated texture, not another live resource.
            if(mirror&&stockTexture){
                IDirect3DTexture9* parent=nullptr;
                const bool valid=mirrorTexture&&current(before)&&
                    SUCCEEDED(mirror->GetContainer(IID_IDirect3DTexture9,reinterpret_cast<void**>(&parent)))&&
                    parent==mirrorTexture&&current(before);
                ReleaseCom(parent);if(!valid)ReleaseCom(mirror);
            }
            bool distinctMirror=true;
            for(unsigned i=0;i<copyCount;++i){
                if(i==selected)continue;
                const auto& entry=pair.sceneCopies[i];
                if((mirror&&(mirror==entry.stock||mirror==entry.mirror||mirror==entry.stockDepth||
                    mirror==entry.mirrorDepth))||(mirrorTexture&&
                    (mirrorTexture==entry.stockTexture||mirrorTexture==entry.mirrorTexture||
                     mirrorTexture==entry.stockDepthTexture||mirrorTexture==entry.mirrorDepthTexture)))distinctMirror=false;
            }
            auto destinationExact=[&](std::uint64_t serial){
                auto valid=[&](){return current(serial)&&destinationLeaseCurrent();};
                return valid()&&R7ExplicitSceneAliasesExact(selected,destination,mirror,proof.id,stockTexture,mirrorTexture)&&
                    destinationEndpoint.Check(device,destination,mirror,proof.id,stockTexture,mirrorTexture,valid)&&
                    destinationEndpoint.Contains(destinationRect)&&destinationEndpoint.layout.Same(NativeAuxiliaryAttachmentLayout::From(desc))&&
                    valid()&&witness.Check(destination)&&valid();
            };
            IDirect3DSurface9* candidate=nullptr;
            if(distinctMirror&&mirror&&mirror!=destination&&mirror!=source&&R7SceneAuxiliarySource(mirror)<0&&
                mirror!=pair.eyes[0].color&&mirror!=pair.eyes[1].color&&
                mirror!=pair.eyes[0].depth&&mirror!=pair.eyes[1].depth&&
                mirror!=pair.provenLiveColor[0]&&mirror!=pair.provenLiveColor[1]&&
                mirror!=pair.provenLiveDepth[0]&&mirror!=pair.provenLiveDepth[1]&&
                mirror!=input&&current(before)&&
                SUCCEEDED(mirror->GetDesc(&actual))&&current(before)&&
                actual.Width==desc.Width&&actual.Height==desc.Height&&actual.Format==desc.Format&&
                actual.Usage==desc.Usage&&actual.Pool==desc.Pool&&
                actual.MultiSampleType==desc.MultiSampleType&&actual.MultiSampleQuality==desc.MultiSampleQuality&&
                R7RevalidateAuxiliaryWrite(device,destination,proof)&&current(before)&&
                R7AuxiliaryUnbound(device,mirror)&&destinationExact(before)&&inputCurrent(before)){
                candidate=input;candidate->AddRef();
            }
            // Before the stock write, capture source and destination layouts
            // while both private leases are alive. Null rectangles imply the
            // whole actual surface, not an equal region across different sizes.
            const bool layouts=candidate&&mirror&&(upstream<0?copySource.width!=0:
                upstreamEndpoint.captured&&(copySource=upstreamEndpoint.layout).width!=0)&&
                destinationEndpoint.captured&&(copyDestination=destinationEndpoint.layout).width&&destinationLeaseCurrent()&&
                (!nativePhysical||!sourceRect||(savedSource.left>=0&&savedSource.top>=0&&savedSource.right>savedSource.left&&
                 savedSource.bottom>savedSource.top&&static_cast<UINT>(savedSource.right)<=copySource.width&&
                 static_cast<UINT>(savedSource.bottom)<=copySource.height));
            // The stock surface can only contain the most recent physical
            // producer's pixels. Keep the other eye allocation but retire its
            // content receipt BEFORE overwrite; no stale private substitution.
            auto releaseCopyLeases=[&](){
                ReleaseCom(candidate);ReleaseCom(mirror);ReleaseCom(stockLease);
                ReleaseCom(mirrorTexture);ReleaseCom(stockTexture);
            };
            if(!owner()){releaseCopyLeases();result=E_FAIL;return true;}
            for(auto& entry:pair.sceneCopies)
                if(entry.stock==destination)R7RetireSceneColorReceipt(entry);
            R7ForgetSharedSurface(device,destination);
            if(!owner()){releaseCopyLeases();result=E_FAIL;return true;}
            if(!current(before))retire();
            R7InvalidateSealedContent();
            const auto serial=before+1;
            const auto ticket=layouts&&inputCurrent(serial)&&destinationExact(serial)&&witness.Check()&&witness.SceneEye(nativeStamp,static_cast<unsigned>(srcEye))&&current(serial)&&rectsCurrent()?reserve():0;
            if(!layouts||!candidate||!current(serial)||!rectsCurrent()||(nativePhysical&&!ticket))retire();
            if(!owner()){releaseCopyLeases();result=E_FAIL;return true;}
            result=stock();
            const bool stockSafe=witness.Check();
            proof.serial=serial;
            bool ok=stockSafe&&SUCCEEDED(result)&&candidate&&mirror&&current(serial)&&rectsCurrent()&&
                inputCurrent(serial)&&candidate==input&&destinationExact(serial)&&
                R7RevalidateAuxiliaryWrite(device,destination,proof)&&current(serial)&&
                R7AuxiliaryUnbound(device,mirror)&&current(serial)&&witness.Check()&&current(serial)&&
                ([&](){const auto hr=copy(candidate,mirror);const bool safe=witness.Check();return safe&&SUCCEEDED(hr);})()&&current(serial)&&rectsCurrent()&&inputCurrent(serial)&&
                R7RevalidateAuxiliaryWrite(device,destination,proof)&&current(serial)&&
                R7AuxiliaryUnbound(device,mirror)&&destinationExact(serial)&&current(serial);
            ReleaseCom(candidate);
            ok=ok&&witness.Check()&&inputCurrent(serial)&&destinationExact(serial)&&current(serial)&&destinationLeaseCurrent();
            if(ok){
                if(!existing.stock){
                    pair.sceneCopies[selected]={stockLease,mirror,proof.id,epoch,boundary,serial,stockTexture,mirrorTexture};
                    stockLease=nullptr;mirror=nullptr;stockTexture=nullptr;mirrorTexture=nullptr;
                }else if(pair.sceneCopies[selected].stock==destination&&
                    pair.sceneCopies[selected].mirror==mirror){
                    auto& entry=pair.sceneCopies[selected];
                    entry.id=proof.id;entry.epoch=epoch;entry.boundary=boundary;entry.serial=serial;entry.colorValid=true;
                    R7RetireSceneColorReceipt(entry,false);
                }else retire();
                if(current(serial))advanceOther(selected,serial);
            }else retire();
            const auto committed=pair.sceneCopies[selected];
            ReleaseCom(mirror);ReleaseCom(stockLease);ReleaseCom(mirrorTexture);ReleaseCom(stockTexture);
            auto published=[&](){const auto& c=pair.sceneCopies[selected];return current(serial)&&
                c.stock==committed.stock&&c.mirror==committed.mirror&&c.id==committed.id&&
                c.stockTexture==committed.stockTexture&&c.mirrorTexture==committed.mirrorTexture&&
                c.epoch==epoch&&c.boundary==boundary&&c.serial==serial&&c.colorValid;};
            const bool finalDestination=published()&&R7ExplicitSceneAliasesExact(selected,committed.stock,committed.mirror,
                committed.id,committed.stockTexture,committed.mirrorTexture)&&
                destinationEndpoint.Check(device,committed.stock,committed.mirror,committed.id,
                    committed.stockTexture,committed.mirrorTexture,published)&&destinationEndpoint.Contains(destinationRect)&&
                published()&&inputCurrent(serial);
            if(!finalDestination||!witness.Check()||!witness.SceneEye(nativeStamp,static_cast<unsigned>(srcEye))||!current(serial)||!rectsCurrent()||!committed.colorValid||committed.stock!=destination||
                committed.epoch!=epoch||committed.boundary!=boundary||committed.serial!=serial||
                pair.sceneCopies[selected].stock!=committed.stock||pair.sceneCopies[selected].mirror!=committed.mirror||
                pair.sceneCopies[selected].stockTexture!=committed.stockTexture||pair.sceneCopies[selected].mirrorTexture!=committed.mirrorTexture||
                pair.sceneCopies[selected].id!=committed.id||pair.sceneCopies[selected].epoch!=committed.epoch||
                pair.sceneCopies[selected].serial!=committed.serial)retire();
            else complete(ticket,static_cast<unsigned>(srcEye),NativeAuxiliaryRasterDomain::CopyToAuxiliary,
                upstream>=0?2u:1u,upstream,static_cast<int>(selected));
            return true;
        }

        // Copy/fill methods write explicit surfaces without a draw or Clear.
        // Mirror only operations with proven candidate color provenance; never
        // use StretchRect as a scene-depth reconstruction mechanism.
        template<class Write>
        HRESULT R7ExecuteAtomicSurfaceWrite(IDirect3DDevice9* device,
            IDirect3DSurface9* source,IDirect3DSurface9* destination,
            bool fill,Write&& write,R7ExplicitWriteWitness& witness,const std::uint64_t* sharedSerial=nullptr,
            bool nativeCopy=false,
            const OutRunVR::DinoSidecar::NativeSharedAuxiliaryInput* sharedIdentity=nullptr,
            const R7AuxiliaryFillProof* sharedProof=nullptr) noexcept
        {
            if(!StereoBaseCallbacksArmed.load(std::memory_order_acquire)||
                !IsGameDevice(device))
                return write(source,destination);
            const auto writeGeneration=ExternalAtomicCandidates.generation;
            const auto writeEpoch=PresentEpoch,writeBoundary=R7CandidateBoundarySerial;
            const auto writer=OutRunVR::InternalWvp::Serial();
            auto writeOwner=[&](){return writeGeneration==ExternalAtomicCandidates.generation&&
                writeEpoch==PresentEpoch&&writeBoundary==R7CandidateBoundarySerial;};
            const R7NativeAuxiliaryStamp nativeStamp{};
            R7InvalidateSealedContent();
            const auto expectedSharedSerial=sharedSerial?*sharedSerial:0;
            R7ForgetSharedSurface(device,destination);
            if(!writeOwner())return E_FAIL;
            const bool nativeAllowed=nativeStamp.Allowed();
            if(!writeOwner())return E_FAIL;
            if(OutRunVR::InternalWvp::Serial()!=writer||!nativeAllowed||
                (sharedSerial&&*sharedSerial!=expectedSharedSerial))ExternalAtomicReplayEpoch=0;
            auto sharedCurrent=[&](){return sharedSerial&&*sharedSerial==expectedSharedSerial;};
            if(destination&&destination==TrackedDepthStencil)
                LastMainDepthClearStamp.Invalidate();
            const bool active=ExternalAtomicReplayEpoch!=0&&ExternalAtomicReplayEpoch==PresentEpoch;
            if(!active)return write(source,destination);
            auto& pair=ExternalAtomicCandidates;
            auto eyeFor=[&](IDirect3DSurface9* s){
                if(!s)return -1;
                if(s==BackBuffer)return 0;
                if(s==RightEyeSurface)return 1;
                return -1;
            };
            const auto generation=pair.generation;
            const auto epoch=PresentEpoch;
            const auto boundary=R7CandidateBoundarySerial;
            const int dstEye=eyeFor(destination);
            const int srcEye=eyeFor(source);
            if(dstEye>=0){
                const bool screenAllowed=R7NativeOrderedMainScreenAllowed(false,true);
                if(!writeOwner())return E_FAIL;
                if(!screenAllowed){
                    ExternalAtomicReplayEpoch=0;
                    return write(source,destination);
                }
            }
            const auto writeSerial=R7AuxiliaryContentSerial;
            auto owner=[&](){return pair.generation==generation&&pair.device==device&&
                PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary;};
            std::uint64_t physicalTicket=0;
            auto retire=[&](){
                if(!owner())return;
                ExternalAtomicReplayEpoch=0;
                auto* active=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
                if(physicalTicket&&active&&active==nativeStamp.replay&&active->key.Same(nativeStamp.key)&&
                    active->opened==nativeStamp.group&&active->physicalEntries==nativeStamp.entry&&
                    active->physicalDepth==nativeStamp.depth){
                    if(active->openRasterTicket==physicalTicket)active->openRasterTicket=0;
                    active->failed=true;
                }
            };
            auto current=[&](){return owner()&&OutRunVR::InternalWvp::Serial()==writer&&nativeStamp.Allowed()&&
                ExternalAtomicReplayEpoch==epoch&&R7AuxiliaryContentSerial==writeSerial;};
            auto liveMatches=[&](int eye,IDirect3DSurface9* surface){
                return eye>=0&&pair.provenLiveColor[eye]==surface&&eyeFor(surface)==eye;
            };
            const bool protectedDepth=destination&&
                (destination==TrackedDepthStencil||destination==RightEyeDepth||
                 destination==pair.provenLiveDepth[0]||destination==pair.provenLiveDepth[1]);
            const bool privateWrite=destination&&
                (destination==pair.eyes[0].color||destination==pair.eyes[1].color||
                 destination==pair.eyes[0].depth||destination==pair.eyes[1].depth);
            // A stock/private scene read into an unrelated texture/surface
            // may feed a later composite after vehicle replacement. It is not
            // equivalent to a private-eye read, so retire even on failure.
            const bool protectedSource=source&&(srcEye>=0||
                source==pair.provenLiveDepth[0]||source==pair.provenLiveDepth[1]||
                source==pair.eyes[0].color||source==pair.eyes[1].color||
                source==pair.eyes[0].depth||source==pair.eyes[1].depth);
            if(protectedDepth||privateWrite||R7SceneAuxiliarySource(destination)>=0||
                R7SceneAuxiliaryPrivateSurface(destination)||R7SceneAuxiliaryPrivateSurface(source)||
                (!fill&&protectedSource&&dstEye<0))
                ExternalAtomicReplayEpoch=0;
            // Explicit live-eye copies use one ticket through the original
            // physical write and the private copy. A shared source must have
            // been proven by the caller; unknown writes receive no credit.
            const bool sharedInput=!fill&&sharedCurrent();
            const bool nativePhysical=(nativeCopy||fill)&&dstEye>=0&&nativeStamp.NeedsPhysicalTicket();
            OutRunVR::DinoSidecar::NativeAuxiliaryInputGraph copyInputs{};
            if(nativePhysical&&sharedInput){
                if(sharedIdentity&&sharedIdentity->Same(R7SharedInputIdentity(source))){
                    copyInputs.captured=true;copyInputs.shared=1;copyInputs.aliases[0]=1;
                    copyInputs.sharedInputs[0]=*sharedIdentity;
                }else ExternalAtomicReplayEpoch=0;
            }
            // Hold exact private surfaces through the stock callback, which
            // can retire or replace the pair. Never pick a new target after
            // an old physical submission, even if its pointer is reused.
            IDirect3DSurface9* privateSource=nullptr,*privateDestination=nullptr;
            auto release=[&](){ReleaseCom(privateSource);ReleaseCom(privateDestination);};
            auto layout=[&](IDirect3DSurface9* live,IDirect3DSurface9* isolated,
                OutRunVR::DinoSidecar::NativeAuxiliaryAttachmentLayout& captured){
                D3DSURFACE_DESC a{},b{};
                if(!live||!isolated||!current()||FAILED(live->GetDesc(&a))||!current()||
                    FAILED(isolated->GetDesc(&b))||!current())return false;
                captured=OutRunVR::DinoSidecar::NativeAuxiliaryAttachmentLayout::From(a);
                return captured.width&&captured.height&&captured.Same(
                    OutRunVR::DinoSidecar::NativeAuxiliaryAttachmentLayout::From(b));
            };
            auto exactLeases=[&](){
                return current()&&privateDestination&&liveMatches(dstEye,destination)&&
                    privateDestination==pair.eyes[dstEye].color&&privateDestination!=destination&&
                    (fill||(privateSource&&(privateSource!=privateDestination||source==destination)&&
                        (sharedInput?(sharedCurrent()&&privateSource==source):
                        (liveMatches(srcEye,source)&&privateSource==pair.eyes[srcEye].color&&privateSource!=source))));
            };
            bool captured=false;
            // Non-native physical copies also need exact leases. A stock
            // callback can replace the private eye without changing its address
            // in the outer game command. Never choose a new eye after stock.
            if(current()&&(!nativePhysical||nativeStamp.shape.Known())&&
                liveMatches(dstEye,destination)&&pair.eyes[dstEye].color&&
                (fill||sharedInput||(liveMatches(srcEye,source)&&pair.eyes[srcEye].color))){
                privateDestination=pair.eyes[dstEye].color;privateDestination->AddRef();
                if(current()&&!fill){
                    privateSource=sharedInput?source:pair.eyes[srcEye].color;
                    if(privateSource)privateSource->AddRef();
                }
                captured=exactLeases()&&(!nativePhysical||
                    (layout(destination,privateDestination,copyInputs.copyDestination)&&
                    (fill||layout(source,privateSource,copyInputs.copySource))))&&exactLeases();
                if(captured)copyInputs.captured=true;
            }
            auto exactSharedTag=[&](){
                if(!sharedInput)return true;
                if(!sharedProof||!current())return false;
                auto retained=*sharedProof;++retained.serial;
                return R7RevalidateAuxiliaryWrite(device,source,retained,true)&&current();
            };
            captured=captured&&exactSharedTag()&&witness.Check(sharedInput?source:nullptr)&&exactLeases();
            const auto token=physicalTicket=nativePhysical&&captured?nativeStamp.ReservePhysical():0;
            if(dstEye>=0&&(!captured||(nativePhysical&&!token)))retire();
            if(!owner()){release();return E_FAIL;}
            // Preserve the original operation and HRESULT exactly once. The
            // private replay cannot change bindings, viewport or input state.
            const HRESULT hr=write(source,destination);
            if(dstEye<0){
                release();witness.Check();
                // An outer copy/fill may physically overwrite a receipt
                // minted inside a nested driver callback. Revoke it on exit.
                if(pair.generation==generation&&PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary){
                    R7ForgetSharedSurface(device,destination);
                    if(writeSerial!=R7AuxiliaryContentSerial){pair.ClearSharedSamples();R7InvalidateSealedContent();}
                    if(OutRunVR::InternalWvp::Serial()!=writer||!nativeStamp.Allowed()||R7SceneAuxiliarySource(destination)>=0||R7SceneAuxiliaryPrivateSurface(destination))
                        ExternalAtomicReplayEpoch=0;
                }
                return hr;
            }
            if(FAILED(hr)||!current()||FrameStereoIncomplete||FrameRightDrawFailed||
                !liveMatches(dstEye,destination)||!pair.eyes[dstEye].color||
                (!fill&&!sharedCurrent()&&(!liveMatches(srcEye,source)||!pair.eyes[srcEye].color))){
                release();witness.Check();retire();
                return hr;
            }
            bool copied=captured&&(!nativePhysical||token)&&exactLeases()&&
                SUCCEEDED(write(privateSource,privateDestination))&&exactLeases();
            // Release can synchronously reenter Reset or another raster.
            // Complete either receipt only after all local ownership ends.
            // Keep comparison-only identities for the post-release proof.
            auto* const submittedSource=privateSource;
            auto* const submittedDestination=privateDestination;
            release();
            const bool releasedTag=exactSharedTag();
            const bool releasedSafe=witness.Check(sharedInput?source:nullptr)&&releasedTag;
            copied=copied&&releasedSafe&&current()&&liveMatches(dstEye,destination)&&
                submittedDestination==pair.eyes[dstEye].color&&
                (fill||(sharedInput?(sharedCurrent()&&submittedSource==source):
                    (liveMatches(srcEye,source)&&submittedSource==pair.eyes[srcEye].color)));
            if(!copied)retire();
            else if(nativePhysical&&(!nativeStamp.CompletePhysical(token)||
                !nativeStamp.RecordEye(static_cast<unsigned>(dstEye),
                    OutRunVR::DinoSidecar::NativeAuxiliaryRasterDomain::CopyToScene,
                    fill?5u:(sharedInput?2u:(srcEye==dstEye?3u:4u)),copyInputs)))
                retire();
            return hr;
        }

        HRESULT __stdcall StretchRectDest(IDirect3DDevice9* device,
            IDirect3DSurface9* source,const RECT* sourceRect,
            IDirect3DSurface9* destination,const RECT* destinationRect,
            D3DTEXTUREFILTERTYPE filter)
        {
            if(R7RetirePendingRawSceneDepth(device))
                return StretchRectHook.stdcall<HRESULT>(device,source,sourceRect,destination,destinationRect,filter);
            const auto copyGeneration=ExternalAtomicCandidates.generation;
            const auto copyEpoch=PresentEpoch,copyBoundary=R7CandidateBoundarySerial;
            const auto copyWriter=OutRunVR::InternalWvp::Serial();
            auto copyOwner=[&](){return copyGeneration==ExternalAtomicCandidates.generation&&
                copyEpoch==PresentEpoch&&copyBoundary==R7CandidateBoundarySerial;};
            R7ExplicitWriteWitness witness{device};
            witness.Check();
            if(!copyOwner())return E_FAIL;
            HRESULT sceneResult=E_FAIL;
            if(R7TrySceneAuxiliaryStretch(device,source,sourceRect,destination,destinationRect,filter,sceneResult,witness))
                return sceneResult;
            if(!copyOwner())return E_FAIL;
            // The direct shared/live-eye copy path has the same exact
            // rectangle/filter identity as the scene-derived path.
            using namespace OutRunVR::DinoSidecar;
            const RECT savedSource=sourceRect?*sourceRect:RECT{};
            const RECT savedDestination=destinationRect?*destinationRect:RECT{};
            const ScopedNativeAuxiliaryRasterShape copyScope({NativeAuxiliaryRasterKind::Stretch,
                {static_cast<std::uint32_t>(filter),unsigned(bool(sourceRect))|unsigned(bool(destinationRect))*2u,
                 static_cast<std::uint32_t>(savedSource.left),static_cast<std::uint32_t>(savedSource.top),
                 static_cast<std::uint32_t>(savedSource.right),static_cast<std::uint32_t>(savedSource.bottom),
                 static_cast<std::uint32_t>(savedDestination.left),static_cast<std::uint32_t>(savedDestination.top),
                 static_cast<std::uint32_t>(savedDestination.right),static_cast<std::uint32_t>(savedDestination.bottom)}});
            const R7NativeAuxiliaryStamp copyStamp{};
            auto sameRect=[](const RECT* actual,const RECT& saved){
                return !actual||(actual->left==saved.left&&actual->top==saved.top&&
                    actual->right==saved.right&&actual->bottom==saved.bottom);
            };
            auto rectsCurrent=[&](){return sameRect(sourceRect,savedSource)&&sameRect(destinationRect,savedDestination);};
            const bool liveDestination=destination==BackBuffer||destination==RightEyeSurface;
            // The live-copy witness also proves the source is not bound
            // to ANY physical color or depth slot. No second MRT walk.
            bool shared=R7SharedAuxiliarySource(device,source,liveDestination);
            auto proof=R7AuxiliaryFill;
            if(!shared)
                shared=R7SharedSurfaceCurrent(device,source,nullptr,&proof,liveDestination);
            // A full copy/resolve from a proven independent source can
            // initialize a second standalone target, without reading either
            // stock eye. Only creation-tagged level zero or standalone
            // surfaces qualify; all partial writes stay unknown.
            R7AuxiliaryFillProof propagated{};
            if(shared&&source!=destination&&!sourceRect&&!destinationRect&&
                destination!=BackBuffer&&destination!=RightEyeSurface){
                propagated=R7CaptureAuxiliaryFill(device,destination);
                shared=proof.Current();
            }
            const auto sharedIdentity=shared?R7SharedInputIdentity(source,proof.id):
                NativeSharedAuxiliaryInput{};
            if(!copyOwner())return E_FAIL;
            if(OutRunVR::InternalWvp::Serial()!=copyWriter)ExternalAtomicReplayEpoch=0;
            auto sharedCurrent=[&](){
                if(!shared)return true;
                auto retained=proof;
                ++retained.serial;
                const bool identityOk=copyOwner()&&copyStamp.Allowed()&&
                    (!copyStamp.NeedsPhysicalTicket()||sharedIdentity.Same(R7SharedInputIdentity(source,proof.id)))&&
                    R7SceneAuxiliarySource(source)<0&&!R7SceneAuxiliaryPrivateSurface(source)&&
                    R7RevalidateAuxiliaryWrite(device,source,retained,liveDestination);
                // Still detect a dirty graph if a concurrent source write
                // already invalidated the source receipt.
                const bool graphOk=!liveDestination||witness.Check(source);
                return identityOk&&graphOk&&retained.Current();
            };
            bool physical=false,stockSourceVerified=false;
            const HRESULT hr=R7ExecuteAtomicSurfaceWrite(device,source,destination,false,
                [&](IDirect3DSurface9* s,IDirect3DSurface9* d){
                    if(!physical){
                        if(!copyOwner())return E_FAIL;
                        physical=true;
                        if(!rectsCurrent()&&copyOwner())ExternalAtomicReplayEpoch=0;
                        const auto result=StretchRectHook.stdcall<HRESULT>(device,s,sourceRect,d,destinationRect,filter);
                        const bool rectOk=rectsCurrent();
                        // Between the stock return and the private call the
                        // common owner performs only serial/lease/FIFO checks.
                        // Combine post-stock proof and pre-private admission.
                        stockSourceVerified=rectOk&&(shared&&liveDestination?
                            sharedCurrent():witness.Check());
                        if(!stockSourceVerified&&copyOwner())ExternalAtomicReplayEpoch=0;
                        return result;
                    }
                    if(!rectsCurrent()||(shared&&liveDestination?!stockSourceVerified:
                        (!sharedCurrent()||!witness.Check())))return E_FAIL;
                    const auto result=StretchRectHook.stdcall<HRESULT>(device,s,sourceRect?&savedSource:nullptr,
                        d,destinationRect?&savedDestination:nullptr,filter);
                    return rectsCurrent()&&sharedCurrent()&&((shared&&liveDestination)||witness.Check())?result:E_FAIL;
                },witness,shared?&R7AuxiliaryContentSerial:nullptr,true,shared?&sharedIdentity:nullptr,
                    shared?&proof:nullptr);
            // A successful copy to a live eye does not mutate the unbound
            // shared source. Allow the other eye to consume the same proof.
            if(shared&&copyOwner()&&(liveDestination||witness.Check())&&copyOwner()&&OutRunVR::InternalWvp::Serial()==copyWriter&&copyStamp.Allowed()&&SUCCEEDED(hr)&&R7AuxiliaryContentSerial==proof.serial+1){
                if(destination==BackBuffer||destination==RightEyeSurface){
                    ++proof.serial;if(proof.Current()){R7AuxiliaryFill=proof;R7PublishSharedSamplerProof(proof);}
                }else if(propagated.id&&propagated.serial==proof.serial&&
                    propagated.generation==proof.generation&&propagated.epoch==proof.epoch&&
                    propagated.boundary==proof.boundary){
                    ++propagated.serial;
                    propagated.samplerIndependent=proof.samplerIndependent;
                    if(R7RevalidateAuxiliaryWrite(device,destination,propagated)&&witness.Check()&&copyOwner()&&OutRunVR::InternalWvp::Serial()==copyWriter&&copyStamp.Allowed()){
                        R7AuxiliaryFill=propagated;R7PublishSharedSamplerProof(propagated);
                    }
                }
            }
            return hr;
        }

        // Scene-derived RTT fill is an eye-specific write, never a new
        // shared mono receipt. Use only a uniquely initialized native eye.
        bool R7TryNativeSceneAuxiliaryFill(IDirect3DDevice9* device,
            IDirect3DSurface9* destination,const RECT* rect,const RECT& saved,D3DCOLOR color,
            const R7NativeAuxiliaryStamp& stamp,R7ExplicitWriteWitness& witness,HRESULT& result) noexcept
        {
            using namespace OutRunVR::DinoSidecar;
            auto& pair=ExternalAtomicCandidates;
            if(!stamp.NeedsPhysicalTicket()||!IsGameDevice(device)||
                !ExternalAtomicReplayEpoch||ExternalAtomicReplayEpoch!=PresentEpoch||
                R7SceneAuxiliarySource(destination)<0)return false;
            const auto generation=pair.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            const auto before=R7AuxiliaryContentSerial,writer=OutRunVR::InternalWvp::Serial();
            const bool rawStock=InternalStereoPass;
            R7SceneTransferScope transfer(pair);
            auto owner=[&](){return pair.device==device&&pair.generation==generation&&
                PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary;};
            auto current=[&](std::uint64_t serial){return owner()&&transfer.Current()&&
                ExternalAtomicReplayEpoch==epoch&&R7AuxiliaryContentSerial==serial&&
                OutRunVR::InternalWvp::Serial()==writer&&InternalStereoPass==rawStock&&
                !R7CandidateResetInFlight&&!R7VehicleStageInFlight&&!ActiveExternalStereoMesh&&
                !FrameStereoIncomplete&&!FrameRightDrawFailed&&
                !OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire)&&
                !ActiveOcclusionQueries.load(std::memory_order_acquire)&&
                R7AuxiliaryCreationCovered&&R7CandidateReadbackCovered&&stamp.Allowed()&&
                owner()&&transfer.Current()&&ExternalAtomicReplayEpoch==epoch&&R7AuxiliaryContentSerial==serial;};
            auto rectCurrent=[&](){return !rect||(rect->left==saved.left&&rect->top==saved.top&&
                rect->right==saved.right&&rect->bottom==saved.bottom);};
            std::uint64_t ticket=0;
            auto retire=[&](){
                if(!owner())return;
                for(auto& c:pair.sceneCopies)if(c.stock==destination){
                    c.epoch=0;c.depthSerial=0;c.depthTextureEpoch=0;
                }
                pair.ClearSharedSamples();ExternalAtomicReplayEpoch=0;
                auto* active=ActiveNativeVehicleStockReplay;
                if(active&&active==stamp.replay&&active->key.Same(stamp.key)&&
                    active->opened==stamp.group&&active->physicalEntries==stamp.entry&&active->physicalDepth==stamp.depth){
                    if(ticket&&active->openRasterTicket==ticket)active->openRasterTicket=0;
                    active->failed=true;
                }
            };
            auto decline=[&](){
                if(!owner()){result=E_FAIL;return true;}
                retire();return false; // common owner executes stock once
            };
            if(!current(before)||!rectCurrent())return decline();
            constexpr unsigned count=sizeof(pair.sceneCopies)/sizeof(pair.sceneCopies[0]);
            unsigned selected=count;
            for(unsigned i=0;i<count;++i){
                const auto& c=pair.sceneCopies[i];
                if(c.stock==destination&&c.colorValid&&c.mirror&&c.id&&c.epoch==epoch&&
                    c.boundary==boundary&&(c.stockTexture||c.serial==before)){
                    if(selected!=count)return decline();
                    selected=i;
                }
            }
            if(selected==count||!witness.SceneEye(stamp,selected%2)||!witness.PreservesBoundDepth(destination))return decline();
            const auto proof=pair.sceneCopies[selected];
            auto exactLease=[&](std::uint64_t serial){
                const auto& c=pair.sceneCopies[selected];
                return current(serial)&&c.colorValid&&c.stock==destination&&c.stock==proof.stock&&
                    c.mirror==proof.mirror&&c.stockTexture==proof.stockTexture&&c.mirrorTexture==proof.mirrorTexture&&
                    c.id==proof.id&&c.epoch==proof.epoch&&c.boundary==proof.boundary&&c.serial==proof.serial&&
                    c.stockDepth==proof.stockDepth&&c.mirrorDepth==proof.mirrorDepth&&
                    c.stockDepthTexture==proof.stockDepthTexture&&c.mirrorDepthTexture==proof.mirrorDepthTexture&&
                    c.depthSerial==proof.depthSerial&&c.depthTextureId==proof.depthTextureId&&
                    c.depthTextureEpoch==proof.depthTextureEpoch;
            };
            NativeAuxiliaryInputGraph inputs{};
            R7SceneExplicitEndpoint endpoint;
            auto surfacesExact=[&](std::uint64_t serial,bool capture){
                auto valid=[&](){return exactLease(serial);};
                if(!valid()||(!capture&&!endpoint.captured)||
                    !R7ExplicitSceneAliasesExact(selected,destination,proof.mirror,proof.id,proof.stockTexture,proof.mirrorTexture)||
                    !endpoint.Check(device,destination,proof.mirror,proof.id,proof.stockTexture,proof.mirrorTexture,valid)||
                    !endpoint.Contains(rect)||!valid())return false;
                return R7AuxiliaryUnbound(device,destination,proof.mirror)&&valid()&&
                    witness.Check(destination)&&witness.SceneEye(stamp,selected%2)&&witness.depth!=proof.mirror&&valid()&&rectCurrent();
            };
            if(!surfacesExact(before,true))return decline();
            IDirect3DSurface9* stock=destination;stock->AddRef();
            IDirect3DSurface9* mirror=nullptr;
            if(exactLease(before)){mirror=proof.mirror;mirror->AddRef();}
            auto release=[&](){ReleaseCom(mirror);ReleaseCom(stock);};
            if(!mirror||!surfacesExact(before,false)){release();return decline();}
            R7ForgetSharedSurface(device,destination);
            if(!exactLease(before)){release();return decline();}
            R7InvalidateSealedContent();
            const auto serial=before+1;
            if(surfacesExact(serial,false))ticket=stamp.ReservePhysical();
            if(!ticket||!exactLease(serial)||!rectCurrent()){release();return decline();}
            // One physical stock call; replay the frozen rectangle only
            // while the exact scene lease and original physical state hold.
            result=ColorFillHook.stdcall<HRESULT>(device,destination,rect,color);
            // Even a failing stock/private HRESULT can leave driver state
            // dirty. Do not short-circuit the physical restoration witness.
            const bool stockSafe=witness.Check();
            bool ok=stockSafe&&SUCCEEDED(result)&&surfacesExact(serial,false);
            if(ok){
                const auto isolated=ColorFillHook.stdcall<HRESULT>(device,mirror,rect?&saved:nullptr,color);
                const bool isolatedSafe=witness.Check();
                ok=isolatedSafe&&SUCCEEDED(isolated)&&surfacesExact(serial,false);
            }
            release();
            const bool releaseSafe=witness.Check();
            ok=ok&&releaseSafe&&surfacesExact(serial,false);
            if(!ok){retire();return true;}
            for(unsigned i=0;i<count;++i){
                auto& c=pair.sceneCopies[i];
                if(c.stock==destination){
                    R7RetireSceneColorReceipt(c,i!=selected);
                    if(i==selected){c.epoch=epoch;c.serial=serial;}
                }else if(c.stock&&c.mirror&&c.epoch==epoch&&c.boundary==boundary&&c.serial==before)c.serial=serial;
            }
            inputs.captured=true;inputs.copyDestination=endpoint.layout;
            inputs.outputRoles[0]=NativeSceneCopyRole(selected);
            if(!current(serial)||!witness.FinishSceneEye(stamp,selected%2,inputs)||!current(serial)||
                !stamp.CompletePhysical(ticket)||
                !stamp.RecordEye(selected%2,NativeAuxiliaryRasterDomain::CopyToAuxiliary,3u,inputs)||!current(serial))retire();
            return true;
        }

        HRESULT __stdcall ColorFillDest(IDirect3DDevice9* device,
            IDirect3DSurface9* destination,const RECT* rect,D3DCOLOR color)
        {
            if(R7RetirePendingRawSceneDepth(device))
                return ColorFillHook.stdcall<HRESULT>(device,destination,rect,color);
            using namespace OutRunVR::DinoSidecar;
            const RECT saved=rect?*rect:RECT{};
            const ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Fill,
                {static_cast<std::uint32_t>(color),unsigned(bool(rect)),static_cast<std::uint32_t>(saved.left),
                 static_cast<std::uint32_t>(saved.top),static_cast<std::uint32_t>(saved.right),
                 static_cast<std::uint32_t>(saved.bottom)}});
            const R7NativeAuxiliaryStamp nativeStamp{};
            const auto generation=ExternalAtomicCandidates.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            const auto fillWriter=OutRunVR::InternalWvp::Serial();
            R7ExplicitWriteWitness witness{device};witness.Check();
            auto sameOwner=[&](){return generation==ExternalAtomicCandidates.generation&&epoch==PresentEpoch&&boundary==R7CandidateBoundarySerial;};
            if(!sameOwner())return E_FAIL;
            HRESULT sceneResult=E_FAIL;
            if(R7TryNativeSceneAuxiliaryFill(device,destination,rect,saved,color,nativeStamp,witness,sceneResult))
                return sceneResult;
            if(!sameOwner())return E_FAIL;
            auto proof=rect?R7AuxiliaryFillProof{}:R7CaptureAuxiliaryFill(device,destination);
            if(!sameOwner())return E_FAIL;
            if(OutRunVR::InternalWvp::Serial()!=fillWriter)ExternalAtomicReplayEpoch=0;
            auto rectCurrent=[&](){return !rect||(rect->left==saved.left&&rect->top==saved.top&&rect->right==saved.right&&rect->bottom==saved.bottom);};
            bool physical=false;
            const HRESULT hr=R7ExecuteAtomicSurfaceWrite(device,nullptr,destination,true,
                [&](IDirect3DSurface9*,IDirect3DSurface9* d){
                    if(!physical){
                        if(!sameOwner())return E_FAIL;
                        physical=true;
                        if(!rectCurrent()&&sameOwner())ExternalAtomicReplayEpoch=0;
                        const auto result=ColorFillHook.stdcall<HRESULT>(device,d,rect,color);
                        if((!rectCurrent()||!witness.Check())&&sameOwner())ExternalAtomicReplayEpoch=0;
                        return result;
                    }
                    if(!rectCurrent()||!witness.Check())return E_FAIL;
                    const auto result=ColorFillHook.stdcall<HRESULT>(device,d,rect?&saved:nullptr,color);
                    return witness.Check()&&rectCurrent()?result:E_FAIL;
                },witness);
            if(proof.id&&sameOwner()&&witness.Check()&&sameOwner()&&OutRunVR::InternalWvp::Serial()==fillWriter&&nativeStamp.Allowed()&&SUCCEEDED(hr)&&R7AuxiliaryContentSerial==proof.serial+1){
                ++proof.serial;
                if(R7RevalidateAuxiliaryWrite(device,destination,proof)&&witness.Check()&&sameOwner()&&OutRunVR::InternalWvp::Serial()==fillWriter&&nativeStamp.Allowed()){
                    proof.samplerIndependent=true;R7AuxiliaryFill=proof;R7PublishSharedSamplerProof(proof);
                }
            }
            return hr;
        }

        // UpdateSurface can upload CPU pixels straight into a live color
        // attachment, bypassing raster, Clear and StretchRect. Its system-memory
        // source may itself be a readback of stock pixels; never assume it is
        // equivalent to a future externally staged candidate. Retire the
        // receipt before the original call, including on ambiguous failures.
        HRESULT __stdcall CandidateReadbackDest(IDirect3DDevice9* device,
            IDirect3DSurface9* source,IDirect3DSurface9* destination)
        {
            R7RetirePendingRawSceneDepth(device);
            if(StereoBaseCallbacksArmed.load(std::memory_order_acquire)&&
                IsGameDevice(device)&&source&&ExternalAtomicReplayEpoch==PresentEpoch)
            {
                const auto& pair=ExternalAtomicCandidates;
                if(R7SceneAuxiliarySource(source)>=0||R7SceneAuxiliaryPrivateSurface(source)||
                    source==pair.provenLiveColor[0]||source==pair.provenLiveColor[1]||
                    source==pair.provenLiveDepth[0]||source==pair.provenLiveDepth[1]||
                    source==pair.eyes[0].color||source==pair.eyes[1].color||
                    source==pair.eyes[0].depth||source==pair.eyes[1].depth){
                    R7InvalidateSealedContent();
                    ExternalAtomicReplayEpoch=0;
                }
            }
            return CandidateReadbackHook.stdcall<HRESULT>(device,source,destination);
        }

        HRESULT __stdcall UpdateSurfaceDest(IDirect3DDevice9* device,
            IDirect3DSurface9* source,const RECT* sourceRect,
            IDirect3DSurface9* destination,const POINT* destinationPoint)
        {
            R7RetirePendingRawSceneDepth(device);
            const bool owned=StereoBaseCallbacksArmed.load(std::memory_order_acquire)&&
                IsGameDevice(device)&&destination;
            const auto generation=ExternalAtomicCandidates.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            if(owned)
            {
                R7ForgetSharedSurface(device,destination);R7InvalidateSealedContent();
                if(destination==TrackedDepthStencil)
                    LastMainDepthClearStamp.Invalidate();
                const auto& pair=ExternalAtomicCandidates;
                if(R7SceneAuxiliarySource(source)>=0||R7SceneAuxiliarySource(destination)>=0||
                    R7SceneAuxiliaryPrivateSurface(source)||R7SceneAuxiliaryPrivateSurface(destination)||
                    destination==BackBuffer||destination==RightEyeSurface||
                    destination==TrackedDepthStencil||destination==RightEyeDepth||
                    destination==pair.provenLiveDepth[0]||destination==pair.provenLiveDepth[1]||
                    destination==pair.eyes[0].color||destination==pair.eyes[1].color||
                    destination==pair.eyes[0].depth||destination==pair.eyes[1].depth)
                    ExternalAtomicReplayEpoch=0;
            }
            const HRESULT hr=UpdateSurfaceHook.stdcall<HRESULT>(device,source,sourceRect,
                destination,destinationPoint);
            if(owned&&generation==ExternalAtomicCandidates.generation&&epoch==PresentEpoch&&boundary==R7CandidateBoundarySerial){
                R7ForgetSharedSurface(device,destination);
                if(R7SceneAuxiliarySource(source)>=0||R7SceneAuxiliarySource(destination)>=0||
                    R7SceneAuxiliaryPrivateSurface(source)||R7SceneAuxiliaryPrivateSurface(destination)){
                    R7InvalidateSealedContent();ExternalAtomicReplayEpoch=0;
                }
            }
            return hr;
        }

        void ReleaseStereoResources()
        {
            struct ReleaseScope{ReleaseScope(){++R7CoreReleaseDepth;}~ReleaseScope(){--R7CoreReleaseDepth;}} guard;
            ++R7CoreRetirementSerial;++R7TransportRetirementSerial;
            // Detach ALL core references before any driver Release. A nested
            // depth/RT bind may establish a new shadow while old refs retire.
            auto* right=RightEyeSurface;auto* rightZ=RightEyeDepth;
            auto* ls=LeftResolveSurface;auto* lt=LeftResolveTexture;
            auto* rs=RightResolveSurface;auto* rt=RightResolveTexture;
            auto* back=BackBuffer;auto* trackedRt=TrackedRenderTarget;auto* trackedZ=TrackedDepthStencil;
            RightEyeSurface=RightEyeDepth=LeftResolveSurface=RightResolveSurface=nullptr;
            LeftResolveTexture=RightResolveTexture=nullptr;
            BackBuffer=TrackedRenderTarget=TrackedDepthStencil=nullptr;
            R7SubmittedRasterEpoch=0;++R7SubmittedRasterSerial;
            ExternalAtomicReplayEpoch=0;ExternalAtomicAllocationAttemptEpoch=0;
            TrackedStencilFormatKnown=false;LastMainDepthClearStamp.Invalidate();
            DirectTransportFacts={};StereoResourcesReady=false;R7CoreDevice=nullptr;
            RetireDirectTransportFramePublications();
            DirectTransportResourcesReady=false;DirectTransportWidth=0;DirectTransportHeight=0;
            DirectEyeExtentGeneration.Reset();DirectTransportFormat=D3DFMT_UNKNOWN;
            ProjectionInverseValid=false;RightDepthSynchronized=true;RightStencilSynchronized=true;
            BackBufferDesc={};
            // No new core/transport allocation is admitted until this
            // retirement stack exits. Detach candidate and transport owners.
            ExternalAtomicCandidates.Reset();
            ReleaseDirectTransportSlotObjects();
            ReleaseDirectInteropProbe();
            ReleaseCom(right);ReleaseCom(rightZ);ReleaseCom(ls);ReleaseCom(lt);
            ReleaseCom(rs);ReleaseCom(rt);ReleaseCom(back);ReleaseCom(trackedRt);ReleaseCom(trackedZ);
        }
		bool CreateRightDepthForTracked(IDirect3DDevice9* device,bool* retired=nullptr)
        {
            if(retired)*retired=false;
            if(!device)return false;
            // All output pointers stay local until the original depth owner
            // survives the driver's AddRef, allocation and final Releases.
            static thread_local std::uint64_t allocationSerial=0;
            const auto serial=++allocationSerial;
            const auto generation=R7EyeStateGeneration();
            const auto frame=R7EyeStateFrame();
            auto* const tracked=TrackedDepthStencil;
            auto* const back=BackBuffer;
            const auto width=BackBufferDesc.Width,height=BackBufferDesc.Height;
            auto* const oldRight=RightEyeDepth;
            auto owner=[&](){return allocationSerial==serial&&R7EyeStateGeneration()==generation&&
                R7EyeStateFrame()==frame&&TrackedDepthStencil==tracked&&BackBuffer==back&&
                BackBufferDesc.Width==width&&BackBufferDesc.Height==height;};
            auto* source=tracked;
            if(source)source->AddRef();
            if(!owner()||RightEyeDepth!=oldRight){
                ReleaseCom(source);if(retired)*retired=true;return false;
            }
            RightEyeDepth=nullptr;
            RightDepthSynchronized=false;RightStencilSynchronized=false;
            if(oldRight)oldRight->Release();
            auto current=[&](){return owner()&&!RightEyeDepth;};
            IDirect3DSurface9* allocated=nullptr;
            D3DSURFACE_DESC depthDesc{};
            bool ok=current();
            if(ok&&source){
                ok=SUCCEEDED(source->GetDesc(&depthDesc))&&current()&&width&&height;
                if(ok)ok=SUCCEEDED(device->CreateDepthStencilSurface(width,height,
                    depthDesc.Format,depthDesc.MultiSampleType,depthDesc.MultiSampleQuality,
                    FALSE,&allocated,nullptr))&&allocated&&current();
            }
            ReleaseCom(source);
            if(!ok||!current()){
                // A failed HRESULT may nevertheless return a COM reference.
                // Never release a successor through the global output slot.
                ReleaseCom(allocated);
                if(retired)*retired=!current();
                return false;
            }
            RightEyeDepth=allocated;
            RightDepthSynchronized=!tracked;
            RightStencilSynchronized=!tracked||!FormatHasStencil(depthDesc.Format);
            return true;
        }
        bool InitializeAuxRenderTargetState(IDirect3DDevice9* device){for(DWORD index=1;index<=3;++index){IDirect3DSurface9*surface=nullptr;const HRESULT hr=device->GetRenderTarget(index,&surface);AuxRenderTargetActive[index-1]=SUCCEEDED(hr)&&surface!=nullptr;if(surface)surface->Release();}return true;}
		D3DFORMAT ChooseDirectTransportFormat(D3DFORMAT source){switch(source){case D3DFMT_A2B10G10R10:return D3DFMT_A2B10G10R10;case D3DFMT_A16B16G16R16F:return D3DFMT_A16B16G16R16F;case D3DFMT_A8R8G8B8:return D3DFMT_A8R8G8B8;default:return D3DFMT_A8R8G8B8;}}
		template<class Current>
        bool CanConvertForDirectTransport(IDirect3DDevice9* device,D3DFORMAT source,D3DFORMAT target,Current&& current)
        {
            if(!device||!current())return false;
            if(source==target)return true;
            D3DDEVICE_CREATION_PARAMETERS cp{};IDirect3D9* d3d=nullptr;
            const bool ok=SUCCEEDED(device->GetCreationParameters(&cp))&&current()&&
                SUCCEEDED(device->GetDirect3D(&d3d))&&d3d&&current()&&
                SUCCEEDED(d3d->CheckDeviceFormatConversion(cp.AdapterOrdinal,cp.DeviceType,source,target))&&current();
            ReleaseCom(d3d);return ok&&current();
        }
        bool FrameIdAtOrAfter(std::uint32_t candidate,std::uint32_t reference){return reference==0||static_cast<std::int32_t>(candidate-reference)>=0;}
		// Initial interop verification may need FLUSH to submit the probe query.
// The production DirectGPU post-Present path has already submitted commands:
// repeatedly forcing D3DGETDATA_FLUSH on that 1 ms grace path risks extra
// driver submission/stalls. Callers select the policy explicitly, while every
// unresolved/failed query remains unpublishable and ring-owned.
bool WaitForEventQuery(IDirect3DQuery9* query, ULONGLONG timeoutMs,
    DWORD dataFlags = D3DGETDATA_FLUSH)
{
    if (!query) return false;
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    for (;;)
    {
        const HRESULT ready = query->GetData(nullptr, 0, dataFlags);
        if (ready == S_OK) return true;
        if (ready != S_FALSE) return false;
        if (GetTickCount64() >= deadline) return false;
        Sleep(0);
    }
}

		bool QueryGameAdapterLuid(IDirect3DDevice9* device,LUID& luid)
        {
            if(!device||R7CoreReleaseDepth||R7DirectRetirementDepth)return false;
            BindDirectTransportFacts(device);
            if(DirectTransportFacts.adapterLuidKnown){
                luid=DirectTransportFacts.gameAdapterLuid;return true;
            }
            const auto core=R7CoreRetirementSerial,retirement=R7TransportRetirementSerial;
            const auto frame=R7EyeStateFrame();
            auto current=[&](){return !R7CoreReleaseDepth&&!R7DirectRetirementDepth&&
                core==R7CoreRetirementSerial&&retirement==R7TransportRetirementSerial&&
                frame==R7EyeStateFrame()&&DirectTransportFacts.device==device;};
            IDirect3DDevice9Ex* ex=nullptr;IDirect3D9* base=nullptr;IDirect3D9Ex* d3d=nullptr;
            D3DDEVICE_CREATION_PARAMETERS cp{};LUID candidate{};
            const bool hasEx=SUCCEEDED(device->QueryInterface(__uuidof(IDirect3DDevice9Ex),
                reinterpret_cast<void**>(&ex)))&&ex;
            const bool ok=hasEx&&current()&&SUCCEEDED(ex->GetCreationParameters(&cp))&&current()&&
                SUCCEEDED(ex->GetDirect3D(&base))&&base&&current()&&
                SUCCEEDED(base->QueryInterface(__uuidof(IDirect3D9Ex),reinterpret_cast<void**>(&d3d)))&&
                d3d&&current()&&SUCCEEDED(d3d->GetAdapterLUID(cp.AdapterOrdinal,&candidate))&&current();
            ReleaseCom(d3d);ReleaseCom(base);ReleaseCom(ex);
            if(!current())return false;
            if(!hasEx&&!FirstD3D9ExUnavailableLogged){
                FirstD3D9ExUnavailableLogged=true;
                spdlog::warn("VR direct transport: game device is not D3D9Ex; zero-copy disabled, SBS/Desktop Duplication remains active");
            }
            if(!ok)return false;
            DirectTransportFacts.gameAdapterLuid=candidate;
            DirectTransportFacts.adapterLuidKnown=true;luid=candidate;return true;
        }

        bool R7SameProbeHost(const OutRunVR::HostIdentity::Snapshot& a,
            const OutRunVR::HostIdentity::Snapshot& b) noexcept {
            return a.hostPid&&a.hostPid==b.hostPid&&a.adapterLuidLow==b.adapterLuidLow&&
                a.adapterLuidHigh==b.adapterLuidHigh;
        }
        bool R7ReadProbeHost(OutRunVR::SharedPoseState* shared,
            OutRunVR::HostIdentity::Snapshot& host) noexcept {
            return shared&&shared==SharedState&&
                OutRunVR::HostIdentity::TryRead(shared,host,[]() noexcept {MemoryBarrier();})&&
                (shared->flags&OutRunVR::HostDirectGpuTransport)!=0;
        }
        // An ACK is valid only for the exact locally retained probe and host.
        bool R7VerifiedInteropCurrent() noexcept {
            if(R7CoreReleaseDepth||R7DirectRetirementDepth||!DirectInteropVerified||
                !DirectInteropProbeToken||!DirectInteropProbeHandle||!DirectInteropProbeTexture||
                !DirectInteropProbeSurface||!DirectInteropProbeFence||!R7ProbeShared||!R7ProbeDevice||
                R7ProbeDevice!=R7CoreDevice||R7ProbeDevice!=DirectTransportFacts.device)return false;
            OutRunVR::HostIdentity::Snapshot host{};
            if(!R7ReadProbeHost(R7ProbeShared,host)||!R7SameProbeHost(host,R7ProbeHost))return false;
            return R7ProbeShared->clientInteropProbeToken==DirectInteropProbeToken&&
                R7ProbeShared->clientInteropProbeHandle==static_cast<std::uint32_t>(
                    reinterpret_cast<std::uintptr_t>(DirectInteropProbeHandle))&&
                R7ProbeShared->hostInteropProbeAckToken==DirectInteropProbeToken;
        }
        void ReleaseDirectTransportSlots();
        void R7RetireDirectInteropResources() noexcept {
            // No nested allocation between retiring the old ring and probe.
            struct Scope{Scope(){++R7DirectRetirementDepth;}~Scope(){--R7DirectRetirementDepth;}} guard;
            ReleaseDirectTransportSlots();ReleaseDirectInteropProbe();
        }
        bool EnsureDirectInteropProbe(IDirect3DDevice9* device)
        {
            if(!device||device!=R7CoreDevice||R7CoreReleaseDepth||R7DirectRetirementDepth||R7ProbeInFlight||
                !HostDirectTransportSupported()||!EnsureSharedState())return false;
            struct Scope{Scope(){R7ProbeInFlight=true;}~Scope(){R7ProbeInFlight=false;}} guard;
            auto* const shared=SharedState;
            const auto core=R7CoreRetirementSerial,transport=R7TransportRetirementSerial,probe=R7ProbeRetirementSerial;
            const auto frame=R7EyeStateFrame();
            OutRunVR::HostIdentity::Snapshot host{};
            if(!R7ReadProbeHost(shared,host))return false;
            auto current=[&](){OutRunVR::HostIdentity::Snapshot now{};
                return !R7CoreReleaseDepth&&!R7DirectRetirementDepth&&core==R7CoreRetirementSerial&&
                    transport==R7TransportRetirementSerial&&probe==R7ProbeRetirementSerial&&frame==R7EyeStateFrame()&&
                    R7CoreDevice==device&&R7ReadProbeHost(shared,now)&&R7SameProbeHost(host,now);};
            LUID gameLuid{};
            if(!QueryGameAdapterLuid(device,gameLuid)||!current())return false;
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&shared->clientAdapterLuidLow),static_cast<LONG>(gameLuid.LowPart));
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&shared->clientAdapterLuidHigh),static_cast<LONG>(gameLuid.HighPart));
            if(host.adapterLuidLow!=gameLuid.LowPart||host.adapterLuidHigh!=static_cast<std::uint32_t>(gameLuid.HighPart)){
                if(!FirstAdapterMismatchLogged){
                    FirstAdapterMismatchLogged=true;
                    spdlog::warn("VR direct transport: OpenXR D3D11 adapter LUID does not match the game D3D9Ex adapter; forcing SBS fallback");
                }
                return false;
            }
            if(DirectInteropProbeTexture||DirectInteropProbeToken){
                const bool exact=R7ProbeDevice==device&&R7ProbeShared==shared&&R7SameProbeHost(R7ProbeHost,host)&&
                    DirectInteropProbeTexture&&DirectInteropProbeSurface&&DirectInteropProbeFence&&DirectInteropProbeHandle&&
                    DirectInteropProbeToken&&shared->clientInteropProbeToken==DirectInteropProbeToken&&
                    shared->clientInteropProbeHandle==static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(DirectInteropProbeHandle));
                if(!exact){R7RetireDirectInteropResources();return false;}
                if(shared->hostInteropProbeAckToken!=DirectInteropProbeToken){
                    if(DirectInteropVerified)R7RetireDirectInteropResources();
                    return false;
                }
                if(!current())return false;
                DirectInteropVerified=true;
                if(!FirstInteropVerifiedLogged){FirstInteropVerifiedLogged=true;
                    spdlog::info("VR direct transport: D3D9Ex -> D3D11 shared-resource probe verified on the OpenXR adapter");}
                return R7VerifiedInteropCurrent();
            }
            struct PendingProbe{
                IDirect3DTexture9* texture=nullptr;IDirect3DSurface9* surface=nullptr;
                IDirect3DQuery9* fence=nullptr;HANDLE handle=nullptr;
                ~PendingProbe(){ReleaseCom(fence);ReleaseCom(surface);ReleaseCom(texture);}
            } pending;
            auto owner=[&](){return current()&&!DirectInteropProbeTexture&&!DirectInteropProbeSurface&&
                !DirectInteropProbeFence&&!DirectInteropProbeHandle&&!DirectInteropProbeToken;};
            auto fail=[&](){if(owner())++DirectInteropProbeFailures;return false;};
            if(!owner()||FAILED(device->CreateTexture(1,1,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,
                D3DPOOL_DEFAULT,&pending.texture,&pending.handle))||!pending.texture||!pending.handle||!owner()||
                FAILED(pending.texture->GetSurfaceLevel(0,&pending.surface))||!pending.surface||!owner()||
                pending.surface==BackBuffer||pending.surface==RightEyeSurface||pending.surface==TrackedRenderTarget||
                pending.surface==TrackedDepthStencil||pending.surface==RightEyeDepth||
                FAILED(device->ColorFill(pending.surface,nullptr,D3DCOLOR_ARGB(0xFF,0x7B,0x7B,0x7B)))||!owner()||
                FAILED(device->CreateQuery(D3DQUERYTYPE_EVENT,&pending.fence))||!pending.fence||!owner()||
                FAILED(pending.fence->Issue(D3DISSUE_END))||!owner())return fail();
            const auto deadline=GetTickCount64()+50;
            for(;;){
                if(!owner())return false;
                const auto ready=pending.fence->GetData(nullptr,0,D3DGETDATA_FLUSH);
                if(!owner())return false;
                if(ready==S_OK)break;
                if(ready!=S_FALSE||GetTickCount64()>=deadline)return fail();
                Sleep(0);
            }
            // Monotonic within a run: a delayed ACK cannot authorize a new
            // probe merely because two allocations occurred in one tick.
            static std::uint32_t nextToken=static_cast<std::uint32_t>(GetTickCount())^GetCurrentProcessId()^0x4F525652u;
            if(++nextToken==0)++nextToken;
            if(!owner())return false;
            DirectInteropProbeTexture=pending.texture;pending.texture=nullptr;
            DirectInteropProbeSurface=pending.surface;pending.surface=nullptr;
            DirectInteropProbeFence=pending.fence;pending.fence=nullptr;
            DirectInteropProbeHandle=pending.handle;DirectInteropProbeToken=nextToken;
            R7ProbeHost=host;R7ProbeShared=shared;R7ProbeDevice=device;DirectInteropVerified=false;
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&shared->hostInteropProbeAckToken),0);
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&shared->clientInteropProbeHandle),
                static_cast<LONG>(reinterpret_cast<std::uintptr_t>(DirectInteropProbeHandle)));
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&shared->clientInteropProbeToken),static_cast<LONG>(DirectInteropProbeToken));
            return false;
        }
        void ReleaseDirectTransportSlots(){
            ++R7TransportRetirementSerial;
            RetireDirectTransportFramePublications();
            DirectTransportResourcesReady=false;DirectTransportWidth=0;DirectTransportHeight=0;
            DirectEyeExtentGeneration.Reset();DirectTransportFormat=D3DFMT_UNKNOWN;
            ReleaseDirectTransportSlotObjects();
        }
		bool DirectTransportTargetSize(IDirect3DDevice9* device,UINT& width,UINT& height)
        {
            width = 0; height = 0;
            if (!device || !SharedState || SharedState->magic != OutRunVR::SharedMagic ||
                SharedState->protocolVersion != OutRunVR::SharedProtocolVersion ||
                SharedState->structSize != sizeof(OutRunVR::SharedPoseState))
                return false;
            BindDirectTransportFacts(device);
            if (!DirectTransportFacts.textureLimitsKnown)
            {
                const auto core=R7CoreRetirementSerial,retirement=R7TransportRetirementSerial;
                const auto frame=R7EyeStateFrame();auto* const shared=SharedState;
                D3DCAPS9 caps{};
                if (FAILED(device->GetDeviceCaps(&caps))||core!=R7CoreRetirementSerial||
                    retirement!=R7TransportRetirementSerial||frame!=R7EyeStateFrame()||
                    shared!=SharedState||DirectTransportFacts.device!=device||!R7VerifiedInteropCurrent()) return false;
                DirectTransportFacts.maxTextureWidth = caps.MaxTextureWidth;
                DirectTransportFacts.maxTextureHeight = caps.MaxTextureHeight;
                DirectTransportFacts.textureLimitsKnown = true;
            }
            OutRunVR::EyeExtent::Size published{};
            bool stable = false;
            for (int attempt = 0; attempt < 4; ++attempt)
            {
                const std::uint32_t before = SharedState->sequence;
                if (before & 1u) continue;
                MemoryBarrier();
                const auto w0 = SharedState->recommendedWidth[0];
                const auto h0 = SharedState->recommendedHeight[0];
                const auto w1 = SharedState->recommendedWidth[1];
                const auto h1 = SharedState->recommendedHeight[1];
                MemoryBarrier();
                const std::uint32_t after = SharedState->sequence;
                if (before != after || (after & 1u)) continue;
                // Host must publish both equal array-slice extents atomically.
                if (w0 != w1 || h0 != h1) return false;
                published = {w0, h0};
                stable = true;
                break;
            }
            if (!stable)
            {
                // Retain current valid allocation on transient seqlock contention.
                published = {DirectTransportWidth, DirectTransportHeight};
            }
            const auto exact = OutRunVR::EyeExtent::ResolveGame(
                published, {DirectTransportFacts.maxTextureWidth,
                            DirectTransportFacts.maxTextureHeight});
            if (!OutRunVR::EyeExtent::Valid(exact)) return false;
            width = exact.width;
            height = exact.height;
            return true;
        }
		template<class Current>
        HRESULT StretchDirectEye(IDirect3DDevice9* device,IDirect3DSurface9* source,
            IDirect3DSurface9* target,Current&& current)
        {
            if(!device||!source||!target||!current())return D3DERR_INVALIDCALL;
            HRESULT hr=device->StretchRect(source,nullptr,target,nullptr,D3DTEXF_LINEAR);
            if(FAILED(hr)&&current())hr=device->StretchRect(source,nullptr,target,nullptr,D3DTEXF_NONE);
            return current()?hr:E_FAIL;
        }
        bool EnsureDirectTransportResources(IDirect3DDevice9* device)
        {
            if(R7CoreReleaseDepth||R7DirectRetirementDepth||R7DirectAllocationInFlight||!device||device!=R7CoreDevice||
                !BackBufferDesc.Width||!BackBufferDesc.Height)return false;
            struct AllocationScope{AllocationScope(){R7DirectAllocationInFlight=true;}~AllocationScope(){R7DirectAllocationInFlight=false;}} guard;
            const auto core=R7CoreRetirementSerial;auto retirement=R7TransportRetirementSerial;
            const auto generation=DirectTransportGeneration;const auto frame=R7EyeStateFrame();
            auto* const back=BackBuffer;auto* const right=RightEyeSurface;
            const auto sourceFormat=BackBufferDesc.Format;
            const auto width=BackBufferDesc.Width,height=BackBufferDesc.Height;
            auto current=[&](){return !R7CoreReleaseDepth&&R7CoreRetirementSerial==core&&
                R7TransportRetirementSerial==retirement&&DirectTransportGeneration==generation&&
                R7EyeStateFrame()==frame&&R7CoreDevice==device&&BackBuffer==back&&RightEyeSurface==right&&
                BackBufferDesc.Width==width&&BackBufferDesc.Height==height&&BackBufferDesc.Format==sourceFormat;};
            if(!EnsureRenderFrameState()||!current()||!EnsureDirectInteropProbe(device)||!current())return false;
            UINT targetWidth=0,targetHeight=0;
            if(!DirectTransportTargetSize(device,targetWidth,targetHeight)||!current()||!R7VerifiedInteropCurrent())return false;
            if(DirectTransportResourcesReady&&DirectEyeExtentGeneration.Matches({targetWidth,targetHeight})&&
                DirectTransportWidth==targetWidth&&DirectTransportHeight==targetHeight)return true;
            if(DirectTransportResourcesReady){
                ++retirement;
                ReleaseDirectTransportSlots();
                if(!current())return false;
            }
            const auto run=RenderFrameRunGeneration;const auto probe=DirectInteropProbeToken;
            auto* const shared=SharedState;
            auto owner=[&](){return current()&&!DirectTransportResourcesReady&&
                RenderFrameRunGeneration==run&&DirectInteropProbeToken==probe&&SharedState==shared&&R7VerifiedInteropCurrent();};
            const auto format=ChooseDirectTransportFormat(sourceFormat);
            if(!owner()||!CanConvertForDirectTransport(device,sourceFormat,format,owner)||!owner())return false;
            // A failed HRESULT can still return a COM reference; only the
            // local owner releases it. No half-filled global ring is visible.
            struct PendingRing {
                decltype(DirectTransportSlots) slots{};
                ~PendingRing(){for(auto& slot:slots){
                    ReleaseCom(slot.fence);ReleaseCom(slot.leftSurface);ReleaseCom(slot.leftTexture);
                    ReleaseCom(slot.rightSurface);ReleaseCom(slot.rightTexture);
                }}
            } pending;
            for(auto& slot:pending.slots){
                if(!owner()||FAILED(device->CreateTexture(targetWidth,targetHeight,1,D3DUSAGE_RENDERTARGET,
                    format,D3DPOOL_DEFAULT,&slot.leftTexture,&slot.leftHandle))||
                    !slot.leftTexture||!slot.leftHandle||!owner()||
                    FAILED(device->CreateTexture(targetWidth,targetHeight,1,D3DUSAGE_RENDERTARGET,
                    format,D3DPOOL_DEFAULT,&slot.rightTexture,&slot.rightHandle))||
                    !slot.rightTexture||!slot.rightHandle||!owner()||
                    FAILED(slot.leftTexture->GetSurfaceLevel(0,&slot.leftSurface))||!slot.leftSurface||!owner()||
                    FAILED(slot.rightTexture->GetSurfaceLevel(0,&slot.rightSurface))||!slot.rightSurface||!owner()||
                    FAILED(device->CreateQuery(D3DQUERYTYPE_EVENT,&slot.fence))||!slot.fence||!owner())return false;
                if(slot.leftHandle==slot.rightHandle||slot.leftTexture==slot.rightTexture||
                    slot.leftSurface==slot.rightSurface||slot.leftSurface==back||slot.rightSurface==back||
                    slot.leftSurface==right||slot.rightSurface==right)return false;
                for(const auto& prior:pending.slots){
                    if(&prior==&slot)break;
                    if(slot.fence==prior.fence||slot.leftHandle==prior.leftHandle||slot.leftHandle==prior.rightHandle||
                        slot.rightHandle==prior.leftHandle||slot.rightHandle==prior.rightHandle||
                        slot.leftSurface==prior.leftSurface||slot.leftSurface==prior.rightSurface||
                        slot.rightSurface==prior.leftSurface||slot.rightSurface==prior.rightSurface||
                        slot.leftTexture==prior.leftTexture||slot.leftTexture==prior.rightTexture||
                        slot.rightTexture==prior.leftTexture||slot.rightTexture==prior.rightTexture)return false;
                }
            }
            UINT confirmedWidth=0,confirmedHeight=0;
            if(!owner()||!DirectTransportTargetSize(device,confirmedWidth,confirmedHeight)||!owner()||
                confirmedWidth!=targetWidth||confirmedHeight!=targetHeight)return false;
            // A slot from a retired transaction must never be overwritten.
            for(const auto& slot:DirectTransportSlots)
                if(slot.leftTexture||slot.rightTexture||slot.leftSurface||slot.rightSurface||slot.fence)return false;
            DirectTransportSlots=pending.slots;pending.slots={};
            DirectTransportWidth=targetWidth;DirectTransportHeight=targetHeight;DirectTransportFormat=format;
            DirectEyeExtentGeneration.Commit({targetWidth,targetHeight});
            if(!DirectTransportGeneration)DirectTransportGeneration=RenderFrameRunGeneration;
            if(++DirectTransportGeneration==0)++DirectTransportGeneration;
            DirectTransportResourcesReady=true;
            spdlog::info("VR stereo: verified 4-slot D3D9Ex shared eye ring ready {}x{} from desktop {}x{} (VDXR/OpenXR recommended) format={} generation={}",
                DirectTransportWidth,DirectTransportHeight,width,height,static_cast<int>(format),DirectTransportGeneration);
            return true;
        }
        // A3: select the entire private pair only at the existing unpublished
        // DirectGPU slot boundary. No StretchRect to either live eye.
        void R7ReportNativePair(const OutRunVR::DinoSidecar::IsolatedVehicleKey& key,
            const char* phase,HRESULT hr) noexcept
        {
            if(!Settings::VRExternalFerrariDiag||!key.Same(key))return;
            static thread_local std::uint64_t lastPresent=0;
            static thread_local unsigned samples=0;
            if(lastPresent!=key.present){lastPresent=key.present;++samples;}
            if(samples<=24u||samples%180u==0u)
                spdlog::info("VR EXTERNAL ATOMIC PAIR: phase={} present={} native={} pose={} generation={} hr=0x{:08X} source={} hmd=UNTESTED",
                    phase,key.present,key.nativeFrame,key.pose,key.resource,
                    static_cast<unsigned>(hr),OUTRUN_VR_BUILD_SHA);
        }
        template<class T> struct R7TransferLease {
            T* object;
            explicit R7TransferLease(T* p) noexcept:object(p){if(object)object->AddRef();}
            ~R7TransferLease(){if(object)object->Release();}
            R7TransferLease(const R7TransferLease&)=delete;
        };
        // A driver EVENT callback may recycle a slot without changing the
        // resource generation or COM query pointer. Snapshot the exact
        // pending publication as well as the allocations before polling.
        bool R7SameTransportStereo(const OutRunVRRenderer::LatchedStereoFrame& a,
            const OutRunVRRenderer::LatchedStereoFrame& b) noexcept;
        struct R7ProducerReceipt {
            const DirectTransportSlot& slot;
            IDirect3DSurface9* const left=slot.leftSurface;
            IDirect3DSurface9* const right=slot.rightSurface;
            decltype(slot.fence) const fence=slot.fence;
            decltype(slot.leftHandle) const leftHandle=slot.leftHandle,rightHandle=slot.rightHandle;
            const std::uint32_t frame=slot.frameId,pending=slot.pendingFrameId;
            const bool producerPending=slot.producerPending,published=slot.published;
            const bool quarantined=slot.atomicCopyQuarantined,complete=slot.atomicFenceComplete;
            const std::uint64_t epoch=slot.atomicPresentEpoch,boundary=slot.atomicBoundary,raster=slot.atomicRasterSerial;
            const std::uint32_t generation=slot.atomicTransportGeneration;
            const std::uint64_t writer=slot.atomicNativeWriter;
            const OutRunVR::DinoSidecar::IsolatedVehicleKey vehicle=slot.nativeVehicle;
            const OutRunVRRenderer::LatchedStereoFrame stereo=slot.atomicStereo;
            bool Current(bool expectedQuarantine) const noexcept {
                return slot.leftSurface==left&&slot.rightSurface==right&&slot.fence==fence&&
                    slot.leftHandle==leftHandle&&slot.rightHandle==rightHandle&&
                    slot.frameId==frame&&slot.pendingFrameId==pending&&slot.producerPending==producerPending&&
                    slot.published==published&&slot.atomicCopyQuarantined==expectedQuarantine&&
                    slot.atomicFenceComplete==complete&&slot.atomicPresentEpoch==epoch&&
                    slot.atomicBoundary==boundary&&slot.atomicRasterSerial==raster&&
                    slot.atomicTransportGeneration==generation&&slot.atomicNativeWriter==writer&&
                    (vehicle.Same(vehicle)?vehicle.Same(slot.nativeVehicle):!slot.nativeVehicle.Same(slot.nativeVehicle))&&
                    R7SameTransportStereo(stereo,slot.atomicStereo);
            }
            bool Current() const noexcept{return Current(quarantined);}
        };
        template<class Current>
        HRESULT R7PollOwnedProducer(const R7ProducerReceipt& receipt,Current&& current) noexcept {
            if(!current())return E_FAIL;
            if(!receipt.Current())return S_FALSE;
            // A failed spare copy can still own a successfully issued EVENT
            // without a publishable frame ID. Retire only after its exact
            // fence completes; never interpret it as a host publication.
            const bool deferred=!receipt.frame&&!receipt.published&&!receipt.epoch&&!receipt.complete;
            if(!receipt.producerPending||!receipt.fence||!receipt.pending||
                (receipt.frame!=receipt.pending&&!deferred))return S_FALSE;
            HRESULT hr=E_FAIL;
            {
                R7TransferLease lease(receipt.fence);
                if(!current())return E_FAIL;
                if(!receipt.Current())return S_FALSE;
                hr=receipt.fence->GetData(nullptr,0,0);
            }
            if(!current())return E_FAIL;
            return receipt.Current()?hr:S_FALSE;
        }
        // Only the R13 GPU-completion mapping owner may authorize reuse
        // of a published slot. Legacy global consumed-frame IDs are not ACKs.
        using R7ReserveAckReader=bool(*)(std::uint32_t (&)[OutRunVR::RenderFrameRingSize]) noexcept;
        std::atomic<R7ReserveAckReader> R7AtomicReserveAckReader{nullptr};
        struct R7StagedTransfer {bool handled=false;HRESULT hr=E_FAIL;bool copyFailed=true;};
        // A ring slot is an independent unpublished destination. A bad
        // allocation/owner must not turn a private copy into a live-eye write
        // or overwrite another slot still visible to the GPU/host.
        bool R7TransportTargetDisjoint(const DirectTransportSlot& slot,
            IDirect3DSurface9* stockLeft,IDirect3DSurface9* stockRight) noexcept
        {
            const auto* left=slot.leftSurface;const auto* right=slot.rightSurface;
            const auto lh=slot.leftHandle,rh=slot.rightHandle;
            if(!left||!right||left==right||!lh||!rh||lh==rh||!slot.fence||
                !stockLeft||!stockRight||stockLeft==stockRight||
                left==stockLeft||left==stockRight||right==stockLeft||right==stockRight)
                return false;
            for(const auto& eye:ExternalAtomicCandidates.eyes)
                if(left==eye.color||right==eye.color||left==eye.depth||right==eye.depth)return false;
            for(const auto* depth:ExternalAtomicCandidates.provenLiveDepth)
                if(left==depth||right==depth)return false;
            if(left==TrackedDepthStencil||right==TrackedDepthStencil||
                left==RightEyeDepth||right==RightEyeDepth)return false;
            for(const auto& other:DirectTransportSlots){
                if(&other==&slot)continue;
                if(left==other.leftSurface||left==other.rightSurface||
                    right==other.leftSurface||right==other.rightSurface||
                    lh==other.leftHandle||lh==other.rightHandle||
                    rh==other.leftHandle||rh==other.rightHandle||slot.fence==other.fence)return false;
            }
            return true;
        }
        template<class Current>
        R7StagedTransfer R7SubmitStockTransport(IDirect3DDevice9* device,DirectTransportSlot& slot,
            IDirect3DSurface9* stockLeft,IDirect3DSurface9* stockRight,bool exact,Current&& owner) noexcept
        {
            auto* const left=slot.leftSurface;auto* const right=slot.rightSurface;
            auto* const fence=slot.fence;
            const auto lh=slot.leftHandle,rh=slot.rightHandle;
            if(!device||!owner()||!R7TransportTargetDisjoint(slot,stockLeft,stockRight)||
                slot.published||slot.producerPending||slot.atomicCopyQuarantined)return {true,E_FAIL,true};
            slot.atomicCopyQuarantined=true;
            const R7ProducerReceipt reservation{slot};
            auto same=[&](){return owner()&&R7VerifiedInteropCurrent()&&reservation.Current()&&slot.leftSurface==left&&slot.rightSurface==right&&
                slot.fence==fence&&slot.leftHandle==lh&&slot.rightHandle==rh&&
                slot.atomicCopyQuarantined&&!slot.published&&!slot.producerPending&&
                BackBuffer==stockLeft&&RightEyeSurface==stockRight&&R7TransportTargetDisjoint(slot,stockLeft,stockRight);};
            HRESULT hr=E_FAIL;bool copied=false;
            {
                R7TransferLease leftLease(left),rightLease(right),stockLeftLease(stockLeft),stockRightLease(stockRight);
                R7TransferLease fenceLease(fence);
                auto copy=[&](IDirect3DSurface9* src,IDirect3DSurface9* dst)->HRESULT{
                    if(!same())return E_FAIL;
                    return exact?device->StretchRect(src,nullptr,dst,nullptr,D3DTEXF_NONE):
                        StretchDirectEye(device,src,dst,same);
                };
                hr=copy(stockLeft,left);
                if(SUCCEEDED(hr)&&same())hr=copy(stockRight,right);
                copied=SUCCEEDED(hr)&&same();
                if(copied)hr=fence->Issue(D3DISSUE_END);
            }
            if(!same())return {true,E_FAIL,true};
            if(!copied||FAILED(hr))return {true,FAILED(hr)?hr:E_FAIL,!copied};
            slot.atomicCopyQuarantined=false;
            return {true,S_OK,false};
        }
        bool R7VehicleResourcesCurrent(IDirect3DDevice9* device,
            const OutRunVR::DinoSidecar::ExternalVehicleStageInput& input,
            std::uint64_t epoch) noexcept
        {
            using namespace OutRunVR::DinoSidecar;
            return GlobalGpu().CandidateResourceCurrent(device,input.slot,input.carId,
                input.bodyGeneration,epoch)&&
                (input.includeDashboard?GlobalDashboardGpu().CandidateResourceCurrent(
                    device,FerrariModelSlot::GenericId,input.carId,input.dashboardGeneration,epoch):
                    input.dashboardGeneration==0);
        }
        // Pre-Present only: the stock graph is still physically available.
        // A recorded native constant writer invalidates candidate admission,
        // but does not by itself change already-rendered stock pixels. A
        // silent c64 or attachment mutation poisons both copies. Never write
        // old constants back, and never inspect a successor device/frame.
        struct R7AtomicStockWitness {
            IDirect3DDevice9* device;
            const std::uint64_t generation=ExternalAtomicCandidates.generation;
            const std::uint64_t epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            const UINT slots=ExternalAtomicCandidates.simultaneousTargets;
            IDirect3DSurface9* const rt=TrackedRenderTarget;
            IDirect3DSurface9* const depth=TrackedDepthStencil;
            std::uint64_t writer=OutRunVR::InternalWvp::Serial();
            std::array<float,16> wvp{};
            D3DVIEWPORT9 viewport{};RECT clip{};
            bool captured=false,failed=false;
            bool Owned() const noexcept {
                return device&&ExternalAtomicCandidates.device==device&&generation==ExternalAtomicCandidates.generation&&
                    epoch==PresentEpoch&&boundary==R7CandidateBoundarySerial&&!R7CandidateResetInFlight;
            }
            bool Fail() noexcept {
                if(!failed&&Owned()){
                    ExternalAtomicReplayEpoch=0;R7InvalidateSealedContent();
                    LastMainDepthClearStamp.Invalidate();RightDepthSynchronized=false;RightStencilSynchronized=false;
                    FrameStereoIncomplete=FrameRightDrawFailed=true;
                }
                failed=true;return false;
            }
            bool Graph() noexcept {
                const auto serial=R7AuxiliaryContentSerial;
                auto current=[&](){return Owned()&&slots==ExternalAtomicCandidates.simultaneousTargets&&
                    rt==TrackedRenderTarget&&depth==TrackedDepthStencil&&serial==R7AuxiliaryContentSerial;};
                IDirect3DSurface9* colors[4]{rt,nullptr,nullptr,nullptr};
                return current()&&R7VerifyAuxiliaryOutputGraph(device,slots,colors,depth,current)&&current();
            }
            bool Check() noexcept {
                if(failed||!Owned())return false;
                const auto observedWriter=OutRunVR::InternalWvp::Serial();
                std::array<float,16> actual{};D3DVIEWPORT9 vp{};RECT scissor{};
                if(FAILED(device->GetVertexShaderConstantF(64,actual.data(),4))||!Owned()||
                    FAILED(device->GetViewport(&vp))||!Owned()||FAILED(device->GetScissorRect(&scissor))||!Owned()||
                    !Graph()||!Owned()||observedWriter!=OutRunVR::InternalWvp::Serial())return Fail();
                if(captured&&((writer==observedWriter&&std::memcmp(actual.data(),wvp.data(),sizeof(wvp)))||
                    std::memcmp(&vp,&viewport,sizeof(vp))||std::memcmp(&scissor,&clip,sizeof(clip))))return Fail();
                // A new, stable recorded writer may own the stock constants.
                // The candidate ticket separately retains its old serial.
                writer=observedWriter;wvp=actual;viewport=vp;clip=scissor;captured=true;
                return true;
            }
        };
        bool R7SameTransportStereo(const OutRunVRRenderer::LatchedStereoFrame& a,
            const OutRunVRRenderer::LatchedStereoFrame& b) noexcept
        {
            return a.valid==b.valid&&a.poseSequence==b.poseSequence&&
                !std::memcmp(a.eyeFov,b.eyeFov,sizeof(a.eyeFov))&&
                !std::memcmp(a.eyeOffset,b.eyeOffset,sizeof(a.eyeOffset))&&
                !std::memcmp(a.eyeOrientation,b.eyeOrientation,sizeof(a.eyeOrientation))&&
                !std::memcmp(a.effectiveEyeOrientation,b.effectiveEyeOrientation,sizeof(a.effectiveEyeOrientation))&&
                !std::memcmp(a.effectiveEyePosition,b.effectiveEyePosition,sizeof(a.effectiveEyePosition));
        }
        bool R7TransportStereoCurrent(const OutRunVRRenderer::LatchedStereoFrame& stereo) noexcept
        {
            return stereo.valid&&stereo.poseSequence&&stereo.poseSequence==FrameStereoPoseSequence&&
                R7SameTransportStereo(stereo,FrameStereoMetadata);
        }
        bool R7StagedVehicleCurrent(IDirect3DDevice9* device,bool finishValidation=false) noexcept
        {
            using namespace OutRunVR::DinoSidecar;
            if(R7NativeFinishInFlight&&!finishValidation)return false;
            const auto key=R7StagedVehicle;
            // The committed opaque/glass input, not a new snapshot at
            // every transport check, is the authority for publication.
            const auto input=R7NativePublicationInput;
            const auto immutableInput=R7NativePublicationRaster;
            if(!immutableInput.Matches(input))return false;
            // Native validation may call a renderer owner synchronously.
            // Never recursively authorize a provisional candidate.
            static thread_local bool validating=false;
            if(validating)return false;
            struct ValidationScope {
                bool& flag;
                explicit ValidationScope(bool& f):flag(f){flag=true;}
                ~ValidationScope(){flag=false;}
            } validation(validating);
            const auto serial=R7AuxiliaryContentSerial;
            const auto writer=OutRunVR::InternalWvp::Serial();
            const auto stereo=R7StagedVehicleStereo;
            const UINT slots=R7StagedVehicleTargets;
            if(!stereo.valid||stereo.poseSequence!=key.pose||!slots||slots>4)return false;
            auto* const left=ExternalAtomicCandidates.eyes[0].color;
            auto* const right=ExternalAtomicCandidates.eyes[1].color;
            auto* const leftZ=ExternalAtomicCandidates.eyes[0].depth;
            auto* const rightZ=ExternalAtomicCandidates.eyes[1].depth;
            // Only the actual native model transaction can authorize a
            // staged pair. Validate the live native identity at each copy
            // and again after EVENT Issue, not merely the stored key.
            const auto current=[&](){
                return writer==OutRunVR::InternalWvp::Serial()&&
                    (!R7NativeFinishInFlight||finishValidation)&&
                    !ActiveNativeVehicleStockReplay&&R7NativeCompletedVehicle.Same(key)&&R7StagedVehicle.Same(key)&&
                    immutableInput.Matches(R7NativePublicationInput)&&
                    R7NativePublicationRaster.Matches(input)&&
                    key.Same({ExternalAtomicCandidates.generation,R7CandidateBoundarySerial,
                        PresentEpoch,input.nativeFrame,FrameStereoPoseSequence,input.player})&&
                    input.pose==key.pose&&R7VehicleResourcesCurrent(device,input,key.present)&&
                    R7TransportStereoCurrent(stereo)&&stereo.poseSequence==key.pose&&
                    ExternalAtomicCandidates.simultaneousTargets==slots&&
                    R7StagedVehicleTargets==slots&&R7SameTransportStereo(stereo,R7StagedVehicleStereo)&&
                    ExternalAtomicReplayEpoch==PresentEpoch&&!ExternalAtomicCandidates.sceneTransferInFlight&&!R7VehicleStageInFlight&&
                    !R7CandidateResetInFlight&&!OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire)&&
                    ActiveOcclusionQueries.load(std::memory_order_acquire)==0&&
                    !OutRunVR::State::StateBlockTracker::Recording()&&
                    ExternalAtomicCandidates.device==device&&!FrameStereoIncomplete&&!FrameRightDrawFailed&&
                    ExternalAtomicCandidates.provenLiveColor[0]==BackBuffer&&
                    ExternalAtomicCandidates.provenLiveColor[1]==RightEyeSurface&&
                    R7RetainedMainDepthPair()&&
                    (!TrackedDepthStencil||ExternalAtomicCandidates.provenLiveDepth[0]==TrackedDepthStencil)&&
                    left&&right&&leftZ&&rightZ&&left!=right&&leftZ!=rightZ&&
                    ExternalAtomicCandidates.eyes[0].color==left&&ExternalAtomicCandidates.eyes[0].depth==leftZ&&
                    ExternalAtomicCandidates.eyes[1].color==right&&ExternalAtomicCandidates.eyes[1].depth==rightZ&&
                    R7AuxiliaryContentSerial==serial&&writer==OutRunVR::InternalWvp::Serial();
            };
            return input.publishCurrent&&current()&&input.publishCurrent(input)&&current();
        }
        R7StagedTransfer R7TransferStagedVehicle(IDirect3DDevice9* device,
            DirectTransportSlot& slot,IDirect3DSurface9* stockLeft,
            IDirect3DSurface9* stockRight,D3DTEXTUREFILTERTYPE filter) noexcept
        {
            using namespace OutRunVR::DinoSidecar;
            // Direct callers must not clear a still-owned slot's receipt.
            if(slot.published||slot.producerPending||slot.pendingFrameId||slot.atomicCopyQuarantined)
                return {true,E_FAIL,true};
            // Retire the old unpublished receipt before the stock fallback.
            // A nested native finish can skip candidate validation, but must
            // never carry a previous candidate key onto newly copied stock.
            slot.nativeVehicle={};
            slot.atomicPresentEpoch=0;slot.atomicTransportGeneration=0;slot.atomicFenceComplete=false;
            slot.atomicBoundary=slot.atomicRasterSerial=slot.atomicNativeWriter=0;slot.atomicStereo={};
            if(R7NativeFinishInFlight)return {};
            const auto copyStereo=FrameStereoMetadata;
            const auto key=R7NativeCompletedVehicle;
            const auto generation=ExternalAtomicCandidates.generation;
            const auto boundary=R7CandidateBoundarySerial,epoch=PresentEpoch;
            const auto transport=DirectTransportGeneration;
            auto* const left=slot.leftSurface;auto* const right=slot.rightSurface;
            auto* const event=slot.fence;
            const auto lh=slot.leftHandle,rh=slot.rightHandle;
            const auto admissionSerial=R7AuxiliaryContentSerial;
            const R7ProducerReceipt reservation{slot};
            bool reserved=false;
            auto slotCurrent=[&](){return R7VerifiedInteropCurrent()&&reservation.Current(reserved)&&ExternalAtomicCandidates.generation==generation&&
                R7CandidateBoundarySerial==boundary&&PresentEpoch==epoch&&
                DirectTransportGeneration==transport&&DirectTransportResourcesReady&&!R7CandidateResetInFlight&&
                !slot.published&&!slot.producerPending&&slot.leftSurface==left&&slot.rightSurface==right&&
                slot.fence==event&&slot.leftHandle==lh&&slot.rightHandle==rh&&
                stockLeft==BackBuffer&&stockRight==RightEyeSurface&&R7TransportTargetDisjoint(slot,stockLeft,stockRight);};
            if(!slotCurrent())return {true,E_FAIL,true};
            // Do not add device reads to ordinary v0.03 stock transport.
            if(!key.Same(key))return {};
            const auto nativeWriter=OutRunVR::InternalWvp::Serial();
            R7AtomicStockWitness stockWitness{device};
            if(!stockWitness.Check()||!slotCurrent())return {true,E_FAIL,true};
            const bool admitted=R7StagedVehicleCurrent(device);
            if(!stockWitness.Check()||!slotCurrent()||slot.atomicCopyQuarantined)return {true,E_FAIL,true};
            if(!admitted||nativeWriter!=OutRunVR::InternalWvp::Serial()||R7AuxiliaryContentSerial!=admissionSerial){
                if(nativeWriter!=OutRunVR::InternalWvp::Serial()&&stockWitness.Owned())ExternalAtomicReplayEpoch=0;
                if(key.present==PresentEpoch&&key.resource==ExternalAtomicCandidates.generation)
                    R7ReportNativePair(key,"CANDIDATE_REVOKED_STOCK_ROUTE",S_OK);
                return slotCurrent()?R7StagedTransfer{}:R7StagedTransfer{true,E_FAIL,true};
            }
            R7SubmittedRasterEpoch=epoch;
            const auto rasterSerial=R7SubmittedRasterSerial;
            auto ownerCurrent=[&](){return slotCurrent()&&R7TransportStereoCurrent(copyStereo)&&
                R7SubmittedRasterEpoch==epoch&&R7SubmittedRasterSerial==rasterSerial&&
                slot.atomicCopyQuarantined==reserved&&!FrameStereoIncomplete&&!FrameRightDrawFailed;};
            auto* const candidateLeft=ExternalAtomicCandidates.eyes[0].color;
            auto* const candidateRight=ExternalAtomicCandidates.eyes[1].color;
            auto candidateCurrent=[&](){
                if(nativeWriter!=OutRunVR::InternalWvp::Serial())return false;
                const bool valid=key.Same(R7NativeCompletedVehicle)&&
                    ExternalAtomicCandidates.eyes[0].color==candidateLeft&&
                    ExternalAtomicCandidates.eyes[1].color==candidateRight&&R7StagedVehicleCurrent(device);
                // A validation callback may silently mutate live stock even
                // when it declines the candidate. Always verify its exit.
                return stockWitness.Check()&&valid&&nativeWriter==OutRunVR::InternalWvp::Serial()&&
                    key.Same(R7NativeCompletedVehicle)&&ExternalAtomicCandidates.eyes[0].color==candidateLeft&&
                    ExternalAtomicCandidates.eyes[1].color==candidateRight;
            };
            if(!ownerCurrent())return {true,E_FAIL,true};
            // Reserve before any driver calls; raw/reentrant ring scans cannot
            // select this slot while its EVENT has not yet been issued.
            slot.atomicCopyQuarantined=reserved=true;
            // Lease all participants before the first copy. A synchronous reset can
            // retire their global owners while the driver is still on this stack.
            HRESULT last=E_FAIL;
            auto result=IsolatedPairTransfer::FenceFailed;
            {
            R7TransferLease leftLease(left),rightLease(right),stockLeftLease(stockLeft),stockRightLease(stockRight);
            R7TransferLease eventLease(event);
            if(!ownerCurrent()||!candidateLeft||!candidateRight)return {true,E_FAIL,true};
            R7TransferLease candidateLeftLease(candidateLeft),candidateRightLease(candidateRight);
            result=TransferIsolatedPair(ownerCurrent,candidateCurrent,
                [&](bool candidate,unsigned eye){
                    auto* src=candidate?(eye?candidateRight:candidateLeft):
                        (eye?stockRight:stockLeft);
                    auto* dst=eye?right:left;
                    if(!ownerCurrent()||!stockWitness.Check()||!ownerCurrent())return false;
                    last=StretchRectHook.stdcall<HRESULT>(device,src,nullptr,dst,nullptr,filter);
                    if(!stockWitness.Check()||!ownerCurrent())return false;
                    if(FAILED(last)&&filter!=D3DTEXF_NONE&&ownerCurrent()&&
                        (!candidate||candidateCurrent())&&ownerCurrent())
                        last=StretchRectHook.stdcall<HRESULT>(device,src,nullptr,dst,nullptr,D3DTEXF_NONE);
                    return stockWitness.Check()&&ownerCurrent()&&SUCCEEDED(last);
                },
                [&](){last=event->Issue(D3DISSUE_END);return stockWitness.Check()&&ownerCurrent()&&SUCCEEDED(last);});
            }
            // The lease destructors can reenter the renderer after Issue.
            // Revalidate admission while the slot remains reserved. A
            // candidate-only revocation must not throw away a valid EVENT:
            // keep its ticket for pre-Present stock reserve or same-slot
            // stock rewrite, but permanently retire candidate admission.
            const bool candidateQueued=result==IsolatedPairTransfer::Candidate||
                result==IsolatedPairTransfer::CandidateRevokedAfterFence;
            const bool stockSafe=stockWitness.Check();
            if(candidateQueued&&stockSafe&&ownerCurrent()){
                if(result==IsolatedPairTransfer::Candidate&&!candidateCurrent())
                    result=IsolatedPairTransfer::CandidateRevokedAfterFence;
                if(ownerCurrent()){
                    if(result==IsolatedPairTransfer::CandidateRevokedAfterFence)ExternalAtomicReplayEpoch=0;
                    R7ReportNativePair(key,result==IsolatedPairTransfer::Candidate?
                        "CANDIDATE_PAIR_EVENT_QUEUED":"REVOKED_PAIR_EVENT_QUEUED_STOCK_REQUIRED",S_OK);
                    if(stockWitness.Check()&&ownerCurrent()){
                        // This key identifies fenced candidate pixels, not
                        // authorization. Descriptor admission still requires
                        // R7StagedVehicleCurrent and the exact stock reserve.
                        slot.atomicPresentEpoch=epoch;slot.atomicTransportGeneration=transport;
                        slot.atomicBoundary=boundary;slot.atomicRasterSerial=rasterSerial;
                        slot.atomicStereo=copyStereo;slot.atomicNativeWriter=nativeWriter;
                        slot.nativeVehicle=key;slot.atomicCopyQuarantined=false;
                        return {true,S_OK,false};
                    }
                }
            }
            if(result==IsolatedPairTransfer::Stock&&stockSafe&&ownerCurrent()){
                if(nativeWriter!=OutRunVR::InternalWvp::Serial())ExternalAtomicReplayEpoch=0;
                R7ReportNativePair(key,"STOCK_PAIR_EVENT_QUEUED",S_OK);
                if(stockWitness.Check()&&ownerCurrent()){
                    slot.atomicPresentEpoch=epoch;slot.atomicTransportGeneration=transport;
                    slot.atomicBoundary=boundary;slot.atomicRasterSerial=rasterSerial;
                    slot.atomicStereo=copyStereo;
                    slot.atomicCopyQuarantined=false;
                    return {true,S_OK,false};
                }
            }
            const auto hr=FAILED(last)?last:E_FAIL;
            // Never recycle a slot with a possibly unqueued EVENT. Do not
            // quarantine a replacement allocated by a reentrant reset.
            if(DirectTransportGeneration==transport&&DirectTransportResourcesReady&&reservation.Current(reserved))
                slot.atomicCopyQuarantined=true;
            R7ReportNativePair(key,"PAIR_REJECTED",hr);
            return {true,hr,result!=IsolatedPairTransfer::FenceFailed};
        }
		bool ResolveDirectTransport(IDirect3DDevice9* device,std::uint32_t frameId)
		{
			if(!frameId||!EnsureDirectTransportResources(device)||!BackBuffer||!RightEyeSurface)return false;
            if(R7StagedTransportFaultGeneration==DirectTransportGeneration)return false;
            const auto resolveGeneration=DirectTransportGeneration;
            const auto resolveEpoch=PresentEpoch,resolveBoundary=R7CandidateBoundarySerial;
            auto resolveCurrent=[&](){return DirectTransportResourcesReady&&
                DirectTransportGeneration==resolveGeneration&&PresentEpoch==resolveEpoch&&
                R7CandidateBoundarySerial==resolveBoundary&&!R7CandidateResetInFlight&&R7VerifiedInteropCurrent();};
            const auto completed=R7NativeCompletedVehicle;
            const bool hasCompletedSample=completed.Same(R7StagedVehicle)&&
                completed.present==resolveEpoch&&completed.boundary==resolveBoundary&&
                completed.resource==ExternalAtomicCandidates.generation;
            const auto completedStereo=R7StagedVehicleStereo;
            // Candidate-only asset revocation may fall back to the stock
            // pixels. A changed eye sample invalidates BOTH scenes. Never
            // route that failure through the ordinary untagged stock copy.
            auto sampleCurrent=[&](){
                if(!resolveCurrent())return false;
                if(!hasCompletedSample||R7TransportStereoCurrent(completedStereo))return true;
                ExternalAtomicReplayEpoch=0;
                PoisonFrame(OutRunVR::StereoFailurePoseSequenceMismatch);
                return false;
            };
            if(!sampleCurrent())return false;
			const std::uint32_t consumed=SharedState?SharedState->hostDirectConsumedFrameId:0;
			const std::uint32_t preferred=(frameId-1u)%OutRunVR::RenderFrameRingSize;
			std::uint32_t selected=OutRunVR::RenderFrameRingSize;

			// Search every ring slot. A slow query must not stall the game thread
			// or block an otherwise free slot.
			for(std::uint32_t offset=0;offset<OutRunVR::RenderFrameRingSize;++offset)
			{
				const std::uint32_t index=(preferred+offset)%OutRunVR::RenderFrameRingSize;
				auto&slot=DirectTransportSlots[index];
                if(slot.atomicCopyQuarantined)continue;
                // The classic base resolver can still receive a previously
                // atomic publication when an overlay retires. A legacy
                // consumed-frame ID does not prove completion of its GPU use.
                const bool atomicPublished=slot.published&&slot.atomicPresentEpoch;
                R7ReserveAckReader ackReader=nullptr;
                if(atomicPublished){
                    const R7ProducerReceipt receipt{slot};
                    ackReader=R7AtomicReserveAckReader.load(std::memory_order_acquire);
                    if(!receipt.frame||!ackReader)continue;
                    std::uint32_t completed[OutRunVR::RenderFrameRingSize]{};
                    const bool ack=ackReader(completed);
                    if(!resolveCurrent())return false;
                    if(!receipt.Current()||R7AtomicReserveAckReader.load(std::memory_order_acquire)!=ackReader||
                        !ack||!completed[index]||!FrameIdAtOrAfter(completed[index],receipt.frame))continue;
                }

				if(slot.producerPending)
				{
                    const R7ProducerReceipt receipt{slot};
                    const HRESULT ready=R7PollOwnedProducer(receipt,resolveCurrent);
                    if(!resolveCurrent())return false;
                    if(!receipt.Current())continue;
					if(ready==S_OK)
					{
						slot.producerPending=false;
						slot.pendingFrameId=0;
						// A frame whose fence missed its publication window was
						// never visible to the host, so reclaim it without ACK.
						if(!slot.published)slot.frameId=0;
					}
					else if(ready==S_FALSE)
					{
						continue;
					}
					else
					{
                        if(slot.atomicPresentEpoch||!slot.frameId){
                            // An unpublished failed-spare EVENT has no safe
                            // overwrite proof on a hard query error.
                            slot.atomicCopyQuarantined=true;
                            R7StagedTransportFaultGeneration=DirectTransportGeneration;return false;
                        }
						slot.producerPending=false;
						slot.pendingFrameId=0;
						slot.frameId=0;
						slot.published=false;
					}
				}

                // Preserve the stock legacy contract, but never downgrade an
                // atomic publication's dedicated GPU ACK to the legacy ID.
                if(atomicPublished&&R7AtomicReserveAckReader.load(std::memory_order_acquire)!=ackReader)continue;
                if(slot.published&&(!slot.frameId||(!atomicPublished&&!FrameIdAtOrAfter(consumed,slot.frameId))))continue;
                if(slot.published)
				{
					slot.frameId=0;
					slot.published=false;
				}
				selected=index;
				break;
			}

			if(selected>=OutRunVR::RenderFrameRingSize)
			{
				++DirectTransportRingBackpressure;
				return false;
			}

			auto&slot=DirectTransportSlots[selected];
            auto* const selectedLeft=slot.leftSurface;auto* const selectedRight=slot.rightSurface;
            auto* const selectedFence=slot.fence;
            const auto lh=slot.leftHandle,rh=slot.rightHandle;
            auto selectedCurrent=[&](){return sampleCurrent()&&slot.leftSurface==selectedLeft&&
                slot.rightSurface==selectedRight&&slot.fence==selectedFence&&slot.leftHandle==lh&&slot.rightHandle==rh&&
                !slot.published&&!slot.producerPending&&!slot.pendingFrameId;};
            if(!selectedCurrent())return false;
			{
				InternalPassScope guard;
                // Exact-size transfers do not need a scaling filter. Keep
                // the existing linear path for genuinely different extents.
                const auto stagedFilter=DirectTransportWidth==BackBufferDesc.Width&&
                    DirectTransportHeight==BackBufferDesc.Height?D3DTEXF_NONE:D3DTEXF_LINEAR;
                const auto staged=R7TransferStagedVehicle(device,slot,BackBuffer,RightEyeSurface,stagedFilter);
                if(!selectedCurrent())return false;
                if(staged.handled){
                    if(FAILED(staged.hr)){R7StagedTransportFaultGeneration=resolveGeneration;return false;}
                } else {
                    const auto stock=R7SubmitStockTransport(device,slot,BackBuffer,RightEyeSurface,false,selectedCurrent);
                    if(FAILED(stock.hr))return false;
                }
			}
            if(!selectedCurrent())return false;
			slot.producerPending=true;
			slot.pendingFrameId=frameId;
			slot.frameId=frameId;
			slot.published=false;
			ActiveDirectTransportSlot=selected;
			return true;
		}

        // A copied pair is not publishable until its exact producer EVENT
        // completes. Snapshot the slot before the owning physical Present.
        struct R7AtomicPresentTicket {
            std::uint64_t epoch=0;
            std::uint32_t generation=0,frame=0,index=0;
            OutRunVR::DinoSidecar::IsolatedVehicleKey nativeVehicle{};
            std::uint64_t boundary=0,rasterSerial=0;
            // Local-only identity, not an IPC or public ABI field. A fence
            // may not certify a replacement slot with the same frame ID.
            const void* left=nullptr;const void* right=nullptr;const void* event=nullptr;
            const void* leftHandle=nullptr;const void* rightHandle=nullptr;
            OutRunVRRenderer::LatchedStereoFrame stereo{};
            std::uint64_t nativeWriter=0;
            explicit operator bool() const noexcept{return frame!=0;}
            bool MatchesSlot(const DirectTransportSlot& slot) const noexcept {
                return left&&right&&event&&leftHandle&&rightHandle&&left!=right&&leftHandle!=rightHandle&&
                    left==slot.leftSurface&&right==slot.rightSurface&&event==slot.fence&&
                    leftHandle==slot.leftHandle&&rightHandle==slot.rightHandle;
            }
        };
        R7AtomicPresentTicket R7MakeAtomicPresentTicket(std::uint32_t index) noexcept
        {
            if(index>=DirectTransportSlots.size())return {};
            const auto& slot=DirectTransportSlots[index];
            return {slot.atomicPresentEpoch,slot.atomicTransportGeneration,slot.frameId,index,
                slot.nativeVehicle,slot.atomicBoundary,slot.atomicRasterSerial,
                slot.leftSurface,slot.rightSurface,slot.fence,slot.leftHandle,slot.rightHandle,slot.atomicStereo,slot.atomicNativeWriter};
        }
        R7AtomicPresentTicket R7CaptureAtomicPresent(std::uint32_t frameId) noexcept
        {
            if(!frameId||ActiveDirectTransportSlot>=DirectTransportSlots.size())return {};
            const auto& slot=DirectTransportSlots[ActiveDirectTransportSlot];
            if(!slot.atomicPresentEpoch||slot.frameId!=frameId)return {};
            return R7MakeAtomicPresentTicket(ActiveDirectTransportSlot);
        }
        bool R7AtomicTicketFrameCurrent(const R7AtomicPresentTicket& ticket) noexcept
        {
            return ticket&&ticket.index<DirectTransportSlots.size()&&
                ticket.MatchesSlot(DirectTransportSlots[ticket.index])&&
                ticket.epoch==PresentEpoch&&R7SubmittedRasterEpoch==ticket.epoch&&
                ticket.rasterSerial==R7SubmittedRasterSerial&&ticket.boundary==R7CandidateBoundarySerial&&
                ticket.generation&&ticket.generation==DirectTransportGeneration&&
                DirectTransportResourcesReady&&!R7CandidateResetInFlight&&R7VerifiedInteropCurrent()&&
                !FrameStereoIncomplete&&!FrameRightDrawFailed&&R7TransportStereoCurrent(ticket.stereo)&&
                R7SameTransportStereo(ticket.stereo,DirectTransportSlots[ticket.index].atomicStereo)&&
                ticket.nativeWriter==DirectTransportSlots[ticket.index].atomicNativeWriter;
        }
        // D3DSWAPEFFECT_DISCARD does not preserve the live backbuffer after
        // Present. Reserve a distinct, never-host-owned slot BEFORE Present.
        // No extra slot is required on the ordinary stock/legacy path.
        R7AtomicPresentTicket R7PrepareAtomicStockReserve(IDirect3DDevice9* device,
            const R7AtomicPresentTicket& primary) noexcept
        {
            if(!device||!primary.nativeVehicle.Same(primary.nativeVehicle)||
                !R7AtomicTicketFrameCurrent(primary)||primary.index>=DirectTransportSlots.size()||
                ActiveDirectTransportSlot!=primary.index||!BackBuffer||!RightEyeSurface)return {};
            const auto& selected=DirectTransportSlots[primary.index];
            auto* const stockLeft=BackBuffer;auto* const stockRight=RightEyeSurface;
            auto* const selectedLeft=selected.leftSurface;auto* const selectedRight=selected.rightSurface;
            auto* const selectedEvent=selected.fence;
            const auto selectedLH=selected.leftHandle,selectedRH=selected.rightHandle;
            const R7ProducerReceipt primaryReceipt{selected};
            auto primaryCurrent=[&](){return primaryReceipt.Current()&&R7AtomicTicketFrameCurrent(primary)&&
                ActiveDirectTransportSlot==primary.index&&BackBuffer==stockLeft&&RightEyeSurface==stockRight&&
                selected.producerPending&&!selected.published&&!selected.atomicCopyQuarantined&&
                selected.frameId==primary.frame&&selected.pendingFrameId==primary.frame&&
                selected.atomicPresentEpoch==primary.epoch&&selected.atomicTransportGeneration==primary.generation&&
                selected.atomicBoundary==primary.boundary&&selected.atomicRasterSerial==primary.rasterSerial&&
                primary.nativeVehicle.Same(selected.nativeVehicle)&&selectedLeft&&selectedRight&&selectedEvent&&
                selectedLH&&selectedRH&&selected.leftSurface==selectedLeft&&selected.rightSurface==selectedRight&&
                selected.fence==selectedEvent&&selected.leftHandle==selectedLH&&selected.rightHandle==selectedRH;};
            if(!primaryCurrent())return {};
            R7AtomicStockWitness stockWitness{device};
            if(!stockWitness.Check()||!primaryCurrent())return {};
            for(std::uint32_t index=0;index<DirectTransportSlots.size();++index){
                if(!primaryCurrent())return {};
                if(index==primary.index)continue;
                auto& slot=DirectTransportSlots[index];
                if(slot.atomicCopyQuarantined||
                    !slot.leftSurface||!slot.rightSurface||!slot.fence||
                    !slot.leftHandle||!slot.rightHandle||
                    slot.leftSurface==slot.rightSurface||slot.leftHandle==slot.rightHandle||
                    slot.leftHandle==selectedLH||slot.leftHandle==selectedRH||
                    slot.rightHandle==selectedLH||slot.rightHandle==selectedRH||
                    slot.leftSurface==selectedLeft||slot.leftSurface==selectedRight||
                    slot.rightSurface==selectedLeft||slot.rightSurface==selectedRight||
                    slot.leftSurface==stockLeft||slot.leftSurface==stockRight||
                    slot.rightSurface==stockLeft||slot.rightSurface==stockRight||
                    slot.fence==selectedEvent)continue;
                bool privateAlias=false;
                for(const auto& eye:ExternalAtomicCandidates.eyes)
                    privateAlias|=slot.leftSurface==eye.color||slot.rightSurface==eye.color||
                        slot.leftSurface==eye.depth||slot.rightSurface==eye.depth;
                if(privateAlias||!R7TransportTargetDisjoint(slot,stockLeft,stockRight))continue;
                auto* const left=slot.leftSurface;auto* const right=slot.rightSurface;
                auto* const event=slot.fence;
                const auto lh=slot.leftHandle,rh=slot.rightHandle;
                const auto priorFrame=slot.frameId,priorPending=slot.pendingFrameId;
                const bool wasPublished=slot.published,wasPending=slot.producerPending;
                const bool wasComplete=slot.atomicFenceComplete;
                const auto oldEpoch=slot.atomicPresentEpoch,oldBoundary=slot.atomicBoundary,oldRaster=slot.atomicRasterSerial;
                const auto oldGeneration=slot.atomicTransportGeneration;
                const auto oldWriter=slot.atomicNativeWriter;
                const auto oldStereo=slot.atomicStereo;
                const auto oldVehicle=slot.nativeVehicle;
                const R7ProducerReceipt previousReceipt{slot};
                const auto ackReader=R7AtomicReserveAckReader.load(std::memory_order_acquire);
                auto unchanged=[&](){return primaryCurrent()&&previousReceipt.Current()&&
                    (oldVehicle.Same(oldVehicle)?oldVehicle.Same(slot.nativeVehicle):!slot.nativeVehicle.Same(slot.nativeVehicle))&&
                    (!wasPublished||R7AtomicReserveAckReader.load(std::memory_order_acquire)==ackReader)&&slot.leftSurface==left&&slot.rightSurface==right&&
                    slot.leftHandle==lh&&slot.rightHandle==rh&&slot.fence==event&&!slot.atomicCopyQuarantined&&
                    slot.published==wasPublished&&slot.producerPending==wasPending&&
                    slot.frameId==priorFrame&&slot.pendingFrameId==priorPending&&
                    slot.atomicFenceComplete==wasComplete&&slot.atomicPresentEpoch==oldEpoch&&
                    slot.atomicTransportGeneration==oldGeneration&&slot.atomicBoundary==oldBoundary&&
                    slot.atomicRasterSerial==oldRaster&&slot.atomicNativeWriter==oldWriter&&R7SameTransportStereo(oldStereo,slot.atomicStereo);};
                if(wasPublished){
                    if(!priorFrame||priorFrame==primary.frame||!ackReader)continue;
                    // Read an ACK for this exact observed publication, not a
                    // later slot encountered after a reentrant callback.
                    std::uint32_t completed[OutRunVR::RenderFrameRingSize]{};
                    const bool ackValid=ackReader(completed);
                    if(!stockWitness.Check()||!primaryCurrent())return {};
                    if(!unchanged()||R7AtomicReserveAckReader.load(std::memory_order_acquire)!=ackReader||
                        !ackValid||!completed[index]||!FrameIdAtOrAfter(completed[index],priorFrame))continue;
                }
                if(wasPending){
                    if(!priorPending||priorPending==primary.frame||
                        (priorFrame&&priorFrame!=priorPending))continue;
                    HRESULT ready=E_FAIL;
                    {R7TransferLease eventLease(event);if(unchanged())ready=event->GetData(nullptr,0,0);}
                    if(!stockWitness.Check()||!primaryCurrent())return {};
                    if(!unchanged())continue;
                    if(ready==S_FALSE)continue;
                    if(ready!=S_OK){slot.atomicCopyQuarantined=true;continue;}
                }else if(priorPending)continue;
                if(!unchanged())continue;
                // Both owners are now released. No callback between retiring
                // this exact publication and reserving it for the stock copy.
                slot.published=false;slot.producerPending=false;
                slot.nativeVehicle={};slot.atomicFenceComplete=false;
                slot.atomicPresentEpoch=0;slot.atomicTransportGeneration=0;
                slot.atomicBoundary=slot.atomicRasterSerial=slot.atomicNativeWriter=0;slot.atomicStereo={};
                slot.frameId=0;slot.pendingFrameId=primary.frame;
                slot.producerPending=true;slot.atomicCopyQuarantined=true;
                const R7ProducerReceipt reservation{slot};
                auto owned=[&](){return reservation.Current()&&!slot.nativeVehicle.Same(slot.nativeVehicle)&&
                    R7SameTransportStereo(slot.atomicStereo,OutRunVRRenderer::LatchedStereoFrame{})&&
                    primary.generation==DirectTransportGeneration&&
                    DirectTransportResourcesReady&&slot.leftSurface==left&&slot.rightSurface==right&&
                    slot.fence==event&&slot.leftHandle==lh&&slot.rightHandle==rh&&
                    slot.producerPending&&slot.atomicCopyQuarantined&&
                    slot.pendingFrameId==primary.frame&&!slot.published;};
                auto current=[&](){return owned()&&primaryCurrent()&&R7TransportTargetDisjoint(slot,stockLeft,stockRight);};
                // Pending+quarantine precede all driver calls. A failed EVENT
                // must never allow a stale prior query result to recycle this slot.
                InternalPassScope guard;
                auto copy=[&](IDirect3DSurface9* src,IDirect3DSurface9* dst){
                    if(!current()||!stockWitness.Check()||!current())return false;
                    HRESULT hr=StretchRectHook.stdcall<HRESULT>(device,src,nullptr,dst,nullptr,D3DTEXF_NONE);
                    if(!stockWitness.Check()||!current())return false;
                    if(FAILED(hr)&&current())hr=StretchRectHook.stdcall<HRESULT>(device,src,nullptr,dst,nullptr,D3DTEXF_LINEAR);
                    return stockWitness.Check()&&SUCCEEDED(hr)&&current();
                };
                bool copied=false;HRESULT fenceHr=E_FAIL;
                {
                    R7TransferLease leftLease(left),rightLease(right),stockLeftLease(stockLeft),stockRightLease(stockRight);
                    R7TransferLease eventLease(event);
                    copied=copy(stockLeft,left)&&copy(stockRight,right);
                    if(owned())fenceHr=event->Issue(D3DISSUE_END);
                }
                if(!owned())return {};
                const bool stockSafe=stockWitness.Check();
                if(!owned())return {};
                if(FAILED(fenceHr)){if(!primaryCurrent())return {};continue;} // Keep this slot quarantined; try another free slot.
                // Even failed copy commands are now covered by an EVENT.
                // Leave them pending but unpublishable for the ordinary scan.
                const bool ready=stockSafe&&copied&&current();
                slot.atomicCopyQuarantined=false;
                if(!ready){if(!primaryCurrent())return {};continue;}
                slot.atomicPresentEpoch=primary.epoch;slot.atomicTransportGeneration=primary.generation;
                slot.atomicBoundary=primary.boundary;slot.atomicRasterSerial=primary.rasterSerial;
                slot.atomicStereo=primary.stereo;
                slot.frameId=primary.frame;
                return R7MakeAtomicPresentTicket(index);
            }
            return {};
        }
        // If every distinct spare is still owned by the GPU/host, do not
        // publish a candidate with no stock contingency. A signaled primary
        // EVENT permits a same-slot stock rewrite BEFORE the physical Present;
        // an outstanding or failed EVENT must leave that slot untouched.
        R7AtomicPresentTicket R7PrepareAtomicStockWithoutReserve(IDirect3DDevice9* device,
            const R7AtomicPresentTicket& primary) noexcept
        {
            if(!device||!primary.nativeVehicle.Same(primary.nativeVehicle)||
                !R7AtomicTicketFrameCurrent(primary)||primary.index>=DirectTransportSlots.size()||
                ActiveDirectTransportSlot!=primary.index||!BackBuffer||!RightEyeSurface)return {};
            auto& slot=DirectTransportSlots[primary.index];
            auto* const left=slot.leftSurface;auto* const right=slot.rightSurface;auto* const event=slot.fence;
            auto* const stockLeft=BackBuffer;auto* const stockRight=RightEyeSurface;
            const auto lh=slot.leftHandle,rh=slot.rightHandle;
            auto owner=[&](){return R7AtomicTicketFrameCurrent(primary)&&
                ActiveDirectTransportSlot==primary.index&&BackBuffer==stockLeft&&RightEyeSurface==stockRight&&
                slot.frameId==primary.frame&&slot.atomicPresentEpoch==primary.epoch&&
                slot.atomicTransportGeneration==primary.generation&&slot.atomicBoundary==primary.boundary&&
                slot.atomicRasterSerial==primary.rasterSerial&&left&&right&&event&&lh&&rh&&
                slot.leftSurface==left&&slot.rightSurface==right&&slot.fence==event&&
                slot.leftHandle==lh&&slot.rightHandle==rh&&!slot.published&&!slot.atomicFenceComplete;};
            const R7ProducerReceipt candidateReceipt{slot};
            auto pending=[&](){return candidateReceipt.Current()&&owner()&&slot.producerPending&&!slot.atomicCopyQuarantined&&
                slot.pendingFrameId==primary.frame&&primary.nativeVehicle.Same(slot.nativeVehicle);};
            if(!pending()||left==right||lh==rh||left==stockLeft||left==stockRight||
                right==stockLeft||right==stockRight)return {};
            for(const auto& eye:ExternalAtomicCandidates.eyes)
                if(left==eye.color||right==eye.color||left==eye.depth||right==eye.depth)return {};
            R7AtomicStockWitness stockWitness{device};
            if(!stockWitness.Check()||!pending())return {};
            HRESULT ready=E_FAIL;
            {R7TransferLease lease(event);if(pending())ready=event->GetData(nullptr,0,0);}
            if(!stockWitness.Check()||!pending())return {};
            if(ready==S_FALSE)return {};
            if(ready!=S_OK){slot.atomicCopyQuarantined=true;return {};}
            // Completion of the old candidate is not a publication. Reuse
            // only this private, never-host-owned slot and issue a NEW EVENT.
            slot.producerPending=false;slot.pendingFrameId=0;slot.nativeVehicle={};
            auto rewriting=[&](){return owner()&&!slot.nativeVehicle.Same(slot.nativeVehicle)&&
                !slot.producerPending&&!slot.pendingFrameId;};
            InternalPassScope guard;
            const auto stock=R7SubmitStockTransport(device,slot,stockLeft,stockRight,
                DirectTransportWidth==BackBufferDesc.Width&&DirectTransportHeight==BackBufferDesc.Height,
                [&](){return rewriting()&&stockWitness.Check()&&rewriting();});
            if(FAILED(stock.hr)||!stockWitness.Check()||!rewriting()||slot.atomicCopyQuarantined)return {};
            slot.atomicNativeWriter=0;
            slot.producerPending=true;slot.pendingFrameId=primary.frame;
            // Derive the stock ticket from the OLD exact slot identity,
            // not from a possibly replaced slot after telemetry reentry.
            auto stockTicket=primary;stockTicket.nativeVehicle={};stockTicket.nativeWriter=0;
            const R7ProducerReceipt stockReceipt{slot};
            R7ReportNativePair(primary.nativeVehicle,"STOCK_NO_RESERVE_EVENT_QUEUED",S_OK);
            if(!stockWitness.Check()||!stockReceipt.Current()||!R7AtomicTicketFrameCurrent(stockTicket)||
                ActiveDirectTransportSlot!=primary.index||slot.frameId!=primary.frame||
                slot.atomicPresentEpoch!=primary.epoch||slot.atomicTransportGeneration!=primary.generation||
                slot.atomicBoundary!=primary.boundary||slot.atomicRasterSerial!=primary.rasterSerial||
                !slot.producerPending||slot.pendingFrameId!=primary.frame||slot.published||slot.atomicFenceComplete||
                slot.nativeVehicle.Same(slot.nativeVehicle)||slot.atomicCopyQuarantined)return {};
            return stockTicket;
        }
        // This runs on the actual pre-Present path. If no backup or safe
        // same-slot rewrite exists, the selector must hold the last frame.
        R7AtomicPresentTicket R7PrepareAtomicPresentFallback(IDirect3DDevice9* device,
            R7AtomicPresentTicket& primary) noexcept
        {
            if(!primary.nativeVehicle.Same(primary.nativeVehicle))return {};
            const auto reserve=R7PrepareAtomicStockReserve(device,primary);
            if(!reserve){
                const auto stock=R7PrepareAtomicStockWithoutReserve(device,primary);
                if(stock)primary=stock;
            }
            return reserve;
        }
        struct R7ExpectedPhysicalPresentScope {
            IDirect3DDevice9* previous;
            IDirect3DSwapChain9* previousChain;
            IDirect3DSwapChain9* ownedChain=nullptr;
            bool previousEx,previousChainSeen;
            R7ExpectedPhysicalPresentScope(IDirect3DDevice9* device,bool atomic) noexcept
                :previous(R7ExpectedPhysicalPresentDevice),previousChain(R7ExpectedPhysicalPresentChain),
                 previousEx(R7ExpectedPresentExSeen),previousChainSeen(R7ExpectedChainPresentSeen)
            {
                R7ExpectedPhysicalPresentDevice=atomic?device:nullptr;
                R7ExpectedPhysicalPresentChain=nullptr;
                R7ExpectedPresentExSeen=R7ExpectedChainPresentSeen=false;
                if(atomic&&device&&device->GetNumberOfSwapChains()==1&&
                    SUCCEEDED(device->GetSwapChain(0,&ownedChain))&&ownedChain)
                    R7ExpectedPhysicalPresentChain=ownedChain;
                else if(atomic)R7InvalidateSealedContent();
            }
            ~R7ExpectedPhysicalPresentScope(){
                ReleaseCom(ownedChain);
                R7ExpectedPhysicalPresentDevice=previous;R7ExpectedPhysicalPresentChain=previousChain;
                R7ExpectedPresentExSeen=previousEx;R7ExpectedChainPresentSeen=previousChainSeen;
            }
            R7ExpectedPhysicalPresentScope(const R7ExpectedPhysicalPresentScope&)=delete;
        };
        bool R7CompleteAtomicPairAfterPresent(IDirect3DDevice9* device,
            const R7AtomicPresentTicket& ticket,std::uint64_t deadline=0) noexcept
        {
            if(!ticket||ticket.index>=DirectTransportSlots.size())return false;
            auto& slot=DirectTransportSlots[ticket.index];
            auto* const fence=slot.fence;
            auto* const left=slot.leftSurface;auto* const right=slot.rightSurface;
            const auto key=ticket.nativeVehicle;
            const bool candidate=key.Same(key);
            const R7ProducerReceipt receipt{slot};
            auto owned=[&](){return receipt.Current()&&R7AtomicTicketFrameCurrent(ticket)&&
                ActiveDirectTransportSlot==ticket.index&&
                slot.atomicPresentEpoch==ticket.epoch&&slot.atomicTransportGeneration==ticket.generation&&
                slot.atomicBoundary==ticket.boundary&&slot.atomicRasterSerial==ticket.rasterSerial&&
                !slot.atomicCopyQuarantined&&slot.frameId==ticket.frame&&slot.pendingFrameId==ticket.frame&&
                slot.producerPending&&!slot.published&&!slot.atomicFenceComplete&&fence&&left&&right&&
                slot.fence==fence&&slot.leftSurface==left&&slot.rightSurface==right&&
                (candidate?key.Same(slot.nativeVehicle):!slot.nativeVehicle.Same(slot.nativeVehicle));};
            auto current=[&](){return owned()&&!FrameStereoIncomplete&&!FrameRightDrawFailed&&
                (candidate?(ticket.nativeWriter==OutRunVR::InternalWvp::Serial()&&key.Same(slot.nativeVehicle)&&key.Same(R7NativeCompletedVehicle)&&
                    R7StagedVehicleCurrent(device)&&ticket.nativeWriter==OutRunVR::InternalWvp::Serial()):!slot.nativeVehicle.Same(slot.nativeVehicle))&&owned();};
            if(!current())return false;
            // Local COM lease: a GetData callback may retire the ring. Never
            // poll that retired query again or write into its replacement slot.
            fence->AddRef();
            if(!deadline)deadline=GetTickCount64()+1;
            bool ready=false;
            while(current()){
                const HRESULT hr=fence->GetData(nullptr,0,0);
                if(hr==S_OK){ready=true;break;}
                if(hr!=S_FALSE||!owned()||GetTickCount64()>=deadline)break;
                Sleep(0);
            }
            fence->Release();
            if(!owned())return false;
            if(!ready){++DirectTransportFenceTimeouts;return false;}
            const bool publish=current();
            if(!owned())return false;
            slot.producerPending=false;
            slot.pendingFrameId=0;
            if(!publish){
                slot.frameId=0;slot.nativeVehicle={};
                slot.atomicPresentEpoch=0;slot.atomicTransportGeneration=0;slot.atomicStereo={};
                return false;
            }
            // Producer completion is not host publication. The descriptor
            // writer alone transfers ownership to the consumer.
            slot.atomicFenceComplete=true;
            return true;
        }
        bool R7AuthorizeAtomicDescriptor(IDirect3DDevice9* device,
            const R7AtomicPresentTicket& ticket,std::uint32_t pose) noexcept
        {
            if(!ticket||ticket.index>=DirectTransportSlots.size())return false;
            auto& slot=DirectTransportSlots[ticket.index];
            const auto& key=ticket.nativeVehicle;
            const bool candidate=key.Same(key);
            const R7ProducerReceipt receipt{slot};
            auto owned=[&](){return receipt.Current()&&R7AtomicTicketFrameCurrent(ticket)&&
                ActiveDirectTransportSlot==ticket.index&&slot.atomicPresentEpoch==ticket.epoch&&
                slot.atomicTransportGeneration==ticket.generation&&slot.atomicBoundary==ticket.boundary&&
                slot.atomicRasterSerial==ticket.rasterSerial&&!slot.atomicCopyQuarantined&&slot.frameId==ticket.frame&&
                slot.atomicFenceComplete&&!slot.producerPending&&!slot.pendingFrameId&&!slot.published&&
                slot.leftSurface&&slot.rightSurface&&slot.leftHandle&&slot.rightHandle&&slot.fence&&
                (candidate?key.Same(slot.nativeVehicle):!slot.nativeVehicle.Same(slot.nativeVehicle));};
            if(!owned())return false;
            const bool current=pose&&pose==ticket.stereo.poseSequence&&
                R7TransportStereoCurrent(ticket.stereo)&&!FrameStereoIncomplete&&!FrameRightDrawFailed&&
                (candidate?(ticket.nativeWriter==OutRunVR::InternalWvp::Serial()&&key.pose==pose&&key.Same(slot.nativeVehicle)&&key.Same(R7NativeCompletedVehicle)&&
                    R7StagedVehicleCurrent(device)&&ticket.nativeWriter==OutRunVR::InternalWvp::Serial()):!slot.nativeVehicle.Same(slot.nativeVehicle));
            if(!owned())return false;
            if(!current){
                // Completed but never advertised: reclaim without a host ACK.
                slot.frameId=0;slot.nativeVehicle={};slot.atomicPresentEpoch=0;
                slot.atomicTransportGeneration=0;slot.atomicFenceComplete=false;slot.atomicStereo={};
                return false;
            }
            // Ownership is transferred only by the final shared descriptor writer.
            return true;
        }

		bool DirectTransportFrameReadyAfterPresent(std::uint32_t frameId)
		{
			if(!frameId||ActiveDirectTransportSlot>=DirectTransportSlots.size())return false;
			auto&slot=DirectTransportSlots[ActiveDirectTransportSlot];
			if(slot.atomicPresentEpoch||slot.frameId!=frameId||slot.pendingFrameId!=frameId||
                !slot.producerPending||slot.published||slot.atomicCopyQuarantined||!slot.fence)return false;
            const auto index=ActiveDirectTransportSlot;
            const auto generation=DirectTransportGeneration;
            const auto epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            const R7ProducerReceipt receipt{slot};
            auto current=[&](){return DirectTransportGeneration==generation&&
                ActiveDirectTransportSlot==index&&PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary&&
                !R7CandidateResetInFlight&&R7VerifiedInteropCurrent();};

			// Present has already flushed the frame. Allow at most 1 ms of bounded
			// completion grace here; the old 4 ms pre-Present wait consumed a large
			// part of a 90/120 Hz frame budget and was visible as VD hitching.
			// Present already submitted both StretchRect copies and the EVENT.
// Never inject an extra FLUSH while waiting for the producer completion.
const auto deadline=GetTickCount64()+1;
            HRESULT ready=E_FAIL;
            do{
                ready=R7PollOwnedProducer(receipt,current);
                if(!current()||!receipt.Current())return false;
                if(ready!=S_FALSE||GetTickCount64()>=deadline)break;
                Sleep(0);
            }while(current()&&receipt.Current());
            if(!current()||!receipt.Current())return false;
            if(ready==S_OK)
			{
				slot.producerPending=false;
				slot.pendingFrameId=0;
				slot.published=true;
				return true;
			}

			++DirectTransportFenceTimeouts;
			// Any unresolved EVENT stays quarantined here. Do not issue a second
			// GetData or clear producer ownership after the bounded wait: the next
			// ring scan is the single owner that distinguishes S_OK, S_FALSE, and
			// hard errors. This keeps an unproven shared slot immutable and lets
			// R13/R32 fail-closed rejection handle hard query failures.
			return false;
		}

        bool
        RestoreRightPassState(IDirect3DDevice9* device,IDirect3DSurface9* savedRt,
            IDirect3DSurface9* savedDepth,const D3DVIEWPORT9& savedViewport,
            const float* originalConstants,bool restoreWvp,std::uint64_t generation,
            std::pair<std::uint64_t,std::uint64_t> frame,std::uint64_t writer);

        // Initialization owns a physical single-RT transaction. MRT
        // capacity is queried once at allocation, not on each vehicle draw.
        template<class Current>
        bool R7VerifyInitialEyeGraph(IDirect3DDevice9* device,UINT slots,
            IDirect3DSurface9* color,IDirect3DSurface9* depth,
            const D3DVIEWPORT9& viewport,const RECT& scissor,Current&& current,
            IDirect3DSurface9* const* secondary=nullptr)
        {
            D3DVIEWPORT9 actualVp{};RECT actualClip{};
            if(!device||!color||!slots||slots>4||!current()||
                FAILED(device->GetViewport(&actualVp))||!current()||
                FAILED(device->GetScissorRect(&actualClip))||!current()||
                std::memcmp(&actualVp,&viewport,sizeof(viewport))||
                std::memcmp(&actualClip,&scissor,sizeof(scissor)))return false;
            // Check secondary attachments before the primary RT/Z. No
            // geometry getter follows the final destination proof.
            for(UINT n=1;n<slots;++n){
                IDirect3DSurface9* actual=nullptr;const auto hr=device->GetRenderTarget(n,&actual);
                const auto* wanted=secondary?secondary[n]:nullptr;
                const bool ok=actual==wanted&&(actual?SUCCEEDED(hr):(SUCCEEDED(hr)||hr==D3DERR_NOTFOUND));
                ReleaseCom(actual);if(!ok||!current())return false;
            }
            IDirect3DSurface9* actual=nullptr;
            const auto colorHr=device->GetRenderTarget(0,&actual);
            bool ok=SUCCEEDED(colorHr)&&actual==color;
            ReleaseCom(actual);if(!ok||!current())return false;
            const auto depthHr=device->GetDepthStencilSurface(&actual);
            ok=actual==depth&&(depth?SUCCEEDED(depthHr):depthHr==D3DERR_NOTFOUND);
            ReleaseCom(actual);return ok&&current();
        }

        bool R7InitializeRightAttachments(IDirect3DDevice9* device,
            IDirect3DSurface9* rightColor,IDirect3DSurface9* rightDepth,
            IDirect3DSurface9* savedRt,IDirect3DSurface9* savedDepth,
            const D3DVIEWPORT9& initViewport,const D3DVIEWPORT9& savedViewport,
            std::uint64_t generation,bool& dirty,UINT slots,const RECT& savedScissor,
            IDirect3DSurface9* const* secondary=nullptr)
        {
            const auto frame=R7EyeStateFrame();
            const auto retirement=R7CoreRetirementSerial;
            auto current=[&](){return R7EyeStateGeneration()==generation&&R7EyeStateFrame()==frame&&
                R7CoreRetirementSerial==retirement&&!R7CoreReleaseDepth;};
            dirty=false;
            if(!current()){dirty=true;return false;}
            if(!rightColor||rightColor==savedRt||(rightDepth&&rightDepth==savedDepth)||
                !R7VerifyInitialEyeGraph(device,slots,savedRt,savedDepth,savedViewport,savedScissor,current,secondary))
                {dirty=!current();return false;}
            const RECT fullClip{0,0,static_cast<LONG>(initViewport.Width),static_cast<LONG>(initViewport.Height)};
            InternalPassScope guard;
            auto bindDepth=[&](IDirect3DSurface9* surface){return SetDepthStencilSurfaceHook?
                SetDepthStencilSurfaceHook.stdcall<HRESULT>(device,surface):device->SetDepthStencilSurface(surface);};
            // Detach stock Z before switching the color/MSAA graph.
            bool ok=SUCCEEDED(bindDepth(nullptr))&&current();
            for(UINT n=1;ok&&n<slots;++n)
                if(secondary&&secondary[n])
                    ok=SUCCEEDED(SetRenderTargetHook.stdcall<HRESULT>(device,n,static_cast<IDirect3DSurface9*>(nullptr)))&&current();
            if(ok)ok=SUCCEEDED(SetRenderTargetHook.stdcall<HRESULT>(device,0u,rightColor))&&current();
            if(ok)ok=SUCCEEDED(bindDepth(rightDepth))&&current();
            if(ok)ok=SUCCEEDED(device->SetViewport(&initViewport))&&current();
            if(ok)ok=SUCCEEDED(device->SetScissorRect(&fullClip))&&current();
            DWORD flags=D3DCLEAR_TARGET;
            if(ok&&rightDepth){
                D3DSURFACE_DESC desc{};
                ok=SUCCEEDED(rightDepth->GetDesc(&desc))&&current();
                if(ok){flags|=D3DCLEAR_ZBUFFER;if(FormatHasStencil(desc.Format))flags|=D3DCLEAR_STENCIL;}
            }
            if(ok)ok=R7VerifyInitialEyeGraph(device,slots,rightColor,rightDepth,initViewport,fullClip,current);
            if(ok)ok=SUCCEEDED(ClearHook.stdcall<HRESULT>(device,0u,
                static_cast<const D3DRECT*>(nullptr),flags,D3DCOLOR_XRGB(0,0,0),1.0f,0u))&&
                current()&&R7VerifyInitialEyeGraph(device,slots,rightColor,rightDepth,initViewport,fullClip,current);
            // Restore independently of raster success. The original graph
            // must recover every saved MRT, including holes.
            bool recovered=current();
            if(recovered){
                if(FAILED(bindDepth(nullptr)))recovered=false;
                for(UINT n=1;n<slots&&current();++n){
                    IDirect3DSurface9* actual=nullptr;const auto hr=device->GetRenderTarget(n,&actual);
                    const bool bound=actual!=nullptr;ReleaseCom(actual);
                    if(!current())break;
                    if(FAILED(hr)&&hr!=D3DERR_NOTFOUND)recovered=false;
                    if(bound&&FAILED(SetRenderTargetHook.stdcall<HRESULT>(device,n,static_cast<IDirect3DSurface9*>(nullptr))))recovered=false;
                }
                if(current()&&FAILED(SetRenderTargetHook.stdcall<HRESULT>(device,0u,savedRt)))recovered=false;
                for(UINT n=1;n<slots&&current();++n)
                    if(secondary&&secondary[n]&&FAILED(SetRenderTargetHook.stdcall<HRESULT>(device,n,secondary[n])))recovered=false;
                if(current()&&FAILED(bindDepth(savedDepth)))recovered=false;
                if(current()&&FAILED(device->SetViewport(&savedViewport)))recovered=false;
                if(current()&&FAILED(device->SetScissorRect(&savedScissor)))recovered=false;
            }
            dirty=!recovered||!current()||
                !R7VerifyInitialEyeGraph(device,slots,savedRt,savedDepth,savedViewport,savedScissor,current,secondary);
            return ok&&!dirty;
        }

        // Every reference belongs to this uncommitted resource set until
        // successful allocation, physical clear and independent restore.
        struct R7PendingStereoResources {
            IDirect3DSurface9* back=nullptr,*stockRt=nullptr,*stockZ=nullptr;
            IDirect3DSurface9* right=nullptr,*rightZ=nullptr,*leftResolve=nullptr,*rightResolve=nullptr;
            IDirect3DTexture9* leftTexture=nullptr,*rightTexture=nullptr;
            IDirect3DSurface9* secondary[4]{};
            bool stencilPresent=false;
            void ReleaseAllocated() noexcept {
                ReleaseCom(right);ReleaseCom(rightZ);ReleaseCom(leftResolve);ReleaseCom(leftTexture);
                ReleaseCom(rightResolve);ReleaseCom(rightTexture);
            }
            ~R7PendingStereoResources(){ReleaseAllocated();for(auto& rt:secondary)ReleaseCom(rt);ReleaseCom(stockZ);ReleaseCom(stockRt);ReleaseCom(back);}
        };

        template<class Current>
        bool R7AllocateInitialStereoResources(IDirect3DDevice9* device,R7PendingStereoResources& p,
            const D3DSURFACE_DESC& desc,Current&& current)
        {
            if(!current()||!desc.Width||!desc.Height)return false;
            D3DSURFACE_DESC z{};
            if(p.stockZ&&(FAILED(p.stockZ->GetDesc(&z))||!current()))return false;
            p.stencilPresent=p.stockZ&&FormatHasStencil(z.Format);
            if(FAILED(device->CreateRenderTarget(desc.Width,desc.Height,desc.Format,
                desc.MultiSampleType,desc.MultiSampleQuality,FALSE,&p.right,nullptr))||!p.right||!current())return false;
            if(p.stockZ&&(FAILED(device->CreateDepthStencilSurface(desc.Width,desc.Height,z.Format,
                z.MultiSampleType,z.MultiSampleQuality,FALSE,&p.rightZ,nullptr))||!p.rightZ||!current()))return false;
            auto resolve=[&](IDirect3DTexture9*& texture,IDirect3DSurface9*& surface){
                return current()&&SUCCEEDED(device->CreateTexture(desc.Width,desc.Height,1,D3DUSAGE_RENDERTARGET,
                    desc.Format,D3DPOOL_DEFAULT,&texture,nullptr))&&texture&&current()&&
                    SUCCEEDED(texture->GetSurfaceLevel(0,&surface))&&surface&&current();
            };
            if(!resolve(p.leftTexture,p.leftResolve)||!resolve(p.rightTexture,p.rightResolve))return false;
            // Reject cross-eye or live attachment aliases before the first clear.
            IDirect3DSurface9* outputs[]{p.right,p.rightZ,p.leftResolve,p.rightResolve};
            for(unsigned i=0;i<4;++i)if(outputs[i]){
                if(outputs[i]==p.back||outputs[i]==p.stockRt||outputs[i]==p.stockZ)return false;
                for(auto* rt:p.secondary)if(outputs[i]==rt)return false;
                for(unsigned j=0;j<i;++j)if(outputs[i]==outputs[j])return false;
            }
            return p.leftTexture!=p.rightTexture&&current();
        }

        void NoteRestoreFailure(const char* what);
        bool CaptureStereoInitState(IDirect3DDevice9* device,
            IDirect3DSurface9*& back,IDirect3DSurface9*& rt,IDirect3DSurface9*& depth,
            D3DSURFACE_DESC& desc,D3DVIEWPORT9& viewport,bool& retired)
        {
            retired=false;
            const auto generation=R7EyeStateGeneration();
            const auto frame=R7EyeStateFrame();
            const auto retirement=R7CoreRetirementSerial;
            auto current=[&](){return R7EyeStateGeneration()==generation&&R7EyeStateFrame()==frame&&
                R7CoreRetirementSerial==retirement&&!R7CoreReleaseDepth;};
            auto fail=[&](){ReleaseCom(depth);ReleaseCom(rt);ReleaseCom(back);retired=!current();return false;};
            if(FAILED(device->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back))||!current()||
                !back||FAILED(back->GetDesc(&desc))||!current())return fail();
            if(FAILED(device->GetRenderTarget(0,&rt))||!current()||!rt)return fail();
            const auto depthHr=device->GetDepthStencilSurface(&depth);
            if(!current()||(depth?FAILED(depthHr):depthHr!=D3DERR_NOTFOUND))return fail();
            if(FAILED(device->GetViewport(&viewport))||!current())return fail();
            return true;
        }

        bool EnsureStereoResources(IDirect3DDevice9* device,bool* captureRetired=nullptr)
        {
            if(captureRetired)*captureRetired=false;
            if(!device||R7CoreReleaseDepth||R7CoreInitInFlight)return false;
            if(StereoResourcesReady&&R7CoreDevice==device&&BackBuffer&&RightEyeSurface&&LeftResolveSurface&&RightResolveSurface)return true;
            struct InitScope{InitScope(){R7CoreInitInFlight=true;}~InitScope(){R7CoreInitInFlight=false;}} guard;
            R7PendingStereoResources p;
            D3DSURFACE_DESC desc{};D3DVIEWPORT9 savedViewport{};RECT savedScissor{};
            D3DCAPS9 caps{};
            bool retired=false;
            const auto beforeGeneration=R7EyeStateGeneration();
            const auto frame=R7EyeStateFrame();const auto beforeRetirement=R7CoreRetirementSerial;
            auto before=[&](){return R7EyeStateGeneration()==beforeGeneration&&R7EyeStateFrame()==frame&&
                R7CoreRetirementSerial==beforeRetirement&&!R7CoreReleaseDepth;};
            if(!CaptureStereoInitState(device,p.back,p.stockRt,p.stockZ,desc,savedViewport,retired)||
                !before()||FAILED(device->GetScissorRect(&savedScissor))||!before()||
                FAILED(device->GetDeviceCaps(&caps))||!before()||!caps.NumSimultaneousRTs||caps.NumSimultaneousRTs>4){
                if(captureRetired)*captureRetired=retired||!before();
                return false;
            }
            bool hasMrt=false,valid=true;
            for(UINT n=1;n<caps.NumSimultaneousRTs&&valid;++n){
                const auto hr=device->GetRenderTarget(n,&p.secondary[n]);
                auto* rt=p.secondary[n];
                valid=before()&&(rt?SUCCEEDED(hr):(SUCCEEDED(hr)||hr==D3DERR_NOTFOUND));
                if(rt){
                    hasMrt=true;
                    if(rt==p.stockRt||rt==p.stockZ||rt==p.back)valid=false;
                    for(UINT k=1;k<n;++k)if(rt==p.secondary[k])valid=false;
                }
            }
            // A discard Z cannot survive an otherwise perfect restore.
            // The new sparse path requires explicit retention; preserve the
            // existing single-RT legacy path (not candidate authorization).
            if(p.stockZ&&valid&&hasMrt)
                valid=!R7DepthDiscardProven(p.stockZ)&&before()&&
                    R7DepthRetentionProven(p.stockZ)&&before();
            if(!valid||!before()||!R7VerifyInitialEyeGraph(device,caps.NumSimultaneousRTs,
                p.stockRt,p.stockZ,savedViewport,savedScissor,before,p.secondary)){
                if(captureRetired)*captureRetired=retired||!before();
                return false;
            }
            // Retirement may synchronously enter Reset or a new physical
            // frame. Never take a new baseline for these old capture refs.
            ReleaseStereoResources();
            auto expectedGeneration=beforeGeneration+1;if(!expectedGeneration)++expectedGeneration;
            const auto generation=expectedGeneration;const auto retirement=beforeRetirement+1;
            auto current=[&](){return R7EyeStateGeneration()==generation&&R7EyeStateFrame()==frame&&
                R7CoreRetirementSerial==retirement&&!R7CoreReleaseDepth&&!StereoResourcesReady&&
                !BackBuffer&&!TrackedRenderTarget&&!TrackedDepthStencil&&!RightEyeSurface&&!RightEyeDepth&&
                !LeftResolveSurface&&!RightResolveSurface&&!LeftResolveTexture&&!RightResolveTexture&&!R7CoreDevice;};
            auto fail=[&](bool dirty){
                p.ReleaseAllocated();
                const bool same=current();
                const bool clean=same&&R7VerifyInitialEyeGraph(device,caps.NumSimultaneousRTs,
                    p.stockRt,p.stockZ,savedViewport,savedScissor,current,p.secondary);
                if(captureRetired)*captureRetired=dirty||!clean;
                if(current()&&(dirty||!clean)){
                    ExternalAtomicReplayEpoch=0;RightDepthSynchronized=RightStencilSynchronized=false;
                    LastMainDepthClearStamp.Invalidate();NoteRestoreFailure("R7 stereo initialization transaction");
                }
                return false;
            };
            if(!current())return fail(false);
            if(!R7AllocateInitialStereoResources(device,p,desc,current))return fail(false);
            if(!R7VerifyInitialEyeGraph(device,caps.NumSimultaneousRTs,p.stockRt,p.stockZ,savedViewport,savedScissor,current,p.secondary))
                return fail(true);
            D3DVIEWPORT9 initViewport=savedViewport;
            initViewport.X=initViewport.Y=0;initViewport.Width=desc.Width;initViewport.Height=desc.Height;
            bool dirty=false;
            if(!R7InitializeRightAttachments(device,p.right,p.rightZ,p.stockRt,p.stockZ,
                initViewport,savedViewport,generation,dirty,caps.NumSimultaneousRTs,savedScissor,p.secondary)||!current())
                return fail(dirty);
            // Retire temporary MRT leases before the no-driver-call commit.
            // The bound device owns these exact identities; do not
            // dereference comparison-only pointers after local Release.
            IDirect3DSurface9* restoredSecondary[4]{};
            for(UINT n=1;n<caps.NumSimultaneousRTs;++n){
                restoredSecondary[n]=p.secondary[n];
                ReleaseCom(p.secondary[n]);
            }
            if(!current()||!R7VerifyInitialEyeGraph(device,caps.NumSimultaneousRTs,
                p.stockRt,p.stockZ,savedViewport,savedScissor,current,restoredSecondary))
                return fail(true);
            // Transfer all references as a single no-driver-call commit.
            BackBuffer=p.back;p.back=nullptr;BackBufferDesc=desc;
            TrackedRenderTarget=p.stockRt;p.stockRt=nullptr;TrackedDepthStencil=p.stockZ;p.stockZ=nullptr;
            RightEyeSurface=p.right;p.right=nullptr;RightEyeDepth=p.rightZ;p.rightZ=nullptr;
            LeftResolveTexture=p.leftTexture;p.leftTexture=nullptr;LeftResolveSurface=p.leftResolve;p.leftResolve=nullptr;
            RightResolveTexture=p.rightTexture;p.rightTexture=nullptr;RightResolveSurface=p.rightResolve;p.rightResolve=nullptr;
            AuxRenderTargetActive={};
            for(UINT n=1;n<caps.NumSimultaneousRTs;++n)AuxRenderTargetActive[n-1]=restoredSecondary[n]!=nullptr;
            RightDepthSynchronized=!TrackedDepthStencil;RightStencilSynchronized=!p.stencilPresent;
            R7CoreDevice=device;StereoResourcesReady=true;
            spdlog::info("VR stereo: full-size eye surfaces ready {}x{} format={} msaa={} quality={}",
                desc.Width,desc.Height,static_cast<int>(desc.Format),static_cast<int>(desc.MultiSampleType),desc.MultiSampleQuality);
            return true;
        }

		void NoteRestoreFailure(const char* what){FrameRightDrawFailed=true;PoisonFrame(OutRunVR::StereoFailureRestoreFailed);++RestoreFailures;if(!FirstRestoreFailureLogged){FirstRestoreFailureLogged=true;spdlog::warn("VR stereo: renderer state restore failed at {}; frame forced to mono fallback",what);}}
        // Candidate UP draws must not expose D3D9's input-unbind side effects.
        // The physical live draw alone owns those effects, even on the right eye.
        bool R7NativeStockOnlyDraw() noexcept
        {
            using namespace OutRunVR::DinoSidecar;
            auto* replay=ActiveNativeVehicleStockReplay;
            if(!replay||!replay->group)return false;
            const auto key=replay->key;
            auto retire=[&](){
                replay->failed=true;
                if(R7NativeFrameMatches(key))ExternalAtomicReplayEpoch=0;
                return false;
            };
            if(!R7NativeReceiptCurrent(replay,key)||!replay->StereoCurrent()||
                !R7NativeReceiptCurrent(replay,key))return retire();
            // Keep proven non-body physical commands in the isolated scene
            // even if they are nested under a valid native model entry.
            // Their R7/R29/R30 original eye transforms are unchanged.
            const auto command=OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
            if(R7NativeNonBodyCommand(command,
                OutRunVR::QuestCockpitV2::ExactPassengerRenderActive()))return false;
            // An unknown screen/effect owner is not proof of a body mesh.
            // Keep both stock eyes and retire the candidate, rather than
            // silently omit an overlay or infer a vehicle transform.
            if(!replay->StockOnly()||!R7NativeReceiptCurrent(replay,key)||
                command.DeniesGenericWorldFallback()||command.IsDirectWorldLensCentre())return retire();
            return true;
        }
        struct R7NativeOmissionTicket {
            OutRunVR::DinoSidecar::NativeVehicleStockReplay* owner=nullptr;
            OutRunVR::DinoSidecar::IsolatedVehicleKey key{};
            unsigned group=0,entry=0;
            bool auxiliary=false;
            R7NativeAuxiliaryStamp native{};
            std::uint64_t token=0;
            OutRunVR::DinoSidecar::NativeAuxiliaryInputGraph inputs{};
            std::uint64_t serial=0;
        };
        R7NativeOmissionTicket R7CaptureNativeStockOmission() noexcept
        {
            using namespace OutRunVR::DinoSidecar;
            auto* const replay=ActiveNativeVehicleStockReplay;
            if(!replay)return {};
            const auto key=replay->key;
            const auto serial=R7AuxiliaryContentSerial;
            const auto group=replay->opened,entry=replay->physicalEntries;
            std::uint64_t reserved=0;
            auto current=[&](){return R7NativeReceiptCurrent(replay,key)&&
                replay->opened==group&&replay->physicalEntries==entry&&R7AuxiliaryContentSerial==serial;};
            auto retire=[&]() -> R7NativeOmissionTicket {
                // The captured owner may have been replaced by a driver
                // callback. Only retire the same PMT entry and ticket.
                if(ActiveNativeVehicleStockReplay==replay&&replay->key.Same(key)&&
                    replay->opened==group&&replay->physicalEntries==entry){
                    if(reserved&&replay->openRasterTicket==reserved)replay->openRasterTicket=0;
                    replay->failed=true;
                }
                if(R7NativeFrameMatches(key))ExternalAtomicReplayEpoch=0;
                return {};
            };
            if(!current()||!replay->StereoCurrent()||!current())return retire();
            const bool body=R7NativeStockOnlyDraw();
            if(!current())return retire();
            if(body){
                const auto token=reserved=replay->ReserveRasterTicket();
                if(!token||!current())return retire();
                return {replay,key,group,entry,false,{},token,{},serial};
            }
            const R7NativeAuxiliaryStamp native{};
            if(!replay->AuxiliaryOwner())return current()?R7NativeOmissionTicket{}:retire();
            if(!current()||!native.Current()||!R7NativeNonBodyCommand(native.command,native.passenger))
                return retire();
            const auto token=reserved=replay->ReserveRasterTicket();
            if(!token||!current()||!native.Current())return retire();
            return {replay,key,group,entry,true,native,token,{},serial};
        }
        void R7RecordNativeStockOmission(const R7NativeOmissionTicket& ticket,
            unsigned eye,R7CandidateSeedResult result) noexcept
        {
            using namespace OutRunVR::DinoSidecar;
            auto* replay=ActiveNativeVehicleStockReplay;
            // Driver getters/Release can synchronously cross native callback
            // or Present boundaries. Credit only the exact PMT entry captured
            // BEFORE that proof, never whichever receipt is active afterward.
            const bool sameFrame=ticket.key.resource==ExternalAtomicCandidates.generation&&
                ticket.key.boundary==R7CandidateBoundarySerial&&ticket.key.present==PresentEpoch;
            if(!sameFrame)return;
            if(!ticket.owner||replay!=ticket.owner){
                ExternalAtomicReplayEpoch=0;return;
            }
            auto current=[&](){return R7NativeReceiptCurrent(replay,ticket.key)&&
                replay->opened==ticket.group&&replay->physicalEntries==ticket.entry&&
                ticket.serial==R7AuxiliaryContentSerial;};
            auto retire=[&](){
                if(ActiveNativeVehicleStockReplay==replay&&replay->key.Same(ticket.key)&&
                    replay->opened==ticket.group&&replay->physicalEntries==ticket.entry){
                    if(ticket.token&&replay->openRasterTicket==ticket.token)replay->openRasterTicket=0;
                    replay->failed=true;
                }
                if(R7NativeFrameMatches(ticket.key))ExternalAtomicReplayEpoch=0;
            };
            if(eye>=2||result!=R7CandidateSeedResult::Seeded||!current()||
                !(ticket.auxiliary?(ticket.native.Current()&&replay->AuxiliaryOwner()):R7NativeStockOnlyDraw())||
                !current()||!replay->ConsumeRasterTicket(ticket.token)||!current()){
                retire();return;
            }
            if(ticket.auxiliary){
                if(!ticket.native.RecordEye(eye,NativeAuxiliaryRasterDomain::Main,0,ticket.inputs)||!current())retire();
            }else ++replay->omitted[eye];
        }
        // The private omission proof is not a receipt for the physical
        // stock draw. Commit only after its exact trampoline has succeeded.
        void R7CompleteNativeStockOmission(const R7NativeOmissionTicket& ticket,
            unsigned eye,HRESULT stockHr) noexcept
        {
            if(!ticket.owner)return;
            R7RecordNativeStockOmission(ticket,eye,SUCCEEDED(stockHr)?
                R7CandidateSeedResult::Seeded:R7CandidateSeedResult::Unavailable);
        }
        template<class DrawCall>
        R7CandidateSeedResult R7ReplayInactiveDraw(IDirect3DDevice9* device,
            unsigned eye,IDirect3DSurface9* color,IDirect3DSurface9* depth,
            DrawCall& drawCall,bool up,bool indexedUp,bool allowStockOnly=true,
            R7NativeOmissionTicket* pendingOmission=nullptr,
            R7NativeStockSamplerIdentity* stockIdentity=nullptr,bool depthlessColorOnly=false) noexcept
        {
            if(pendingOmission)*pendingOmission={};
            const auto inputGeneration=ExternalAtomicCandidates.generation;
            const auto inputEpoch=PresentEpoch,inputBoundary=R7CandidateBoundarySerial;
            const auto inputWriter=OutRunVR::InternalWvp::Serial();
            auto sameWriter=[&](){return OutRunVR::InternalWvp::Serial()==inputWriter;};
            auto sameInputFrame=[&](){return ExternalAtomicCandidates.generation==inputGeneration&&
                PresentEpoch==inputEpoch&&R7CandidateBoundarySerial==inputBoundary;};
            if(!R7NativeOrderedMainScreenAllowed(!allowStockOnly,!depth)){
                if(sameInputFrame())ExternalAtomicReplayEpoch=0;
                return R7CandidateSeedResult::Unavailable;
            }
            auto omission=allowStockOnly?R7CaptureNativeStockOmission():R7NativeOmissionTicket{};
            // The native admission callbacks may have retired the physical
            // scene before any private target is selected. Do not replay
            // the old draw into a replacement generation.
            if(!sameInputFrame())return R7CandidateSeedResult::Unavailable;
            if(!sameWriter()){
                if(omission.owner)R7RecordNativeStockOmission(omission,eye,R7CandidateSeedResult::Unavailable);
                ExternalAtomicReplayEpoch=0;
                return R7CandidateSeedResult::DirtyRestore;
            }
            if(ExternalAtomicReplayEpoch!=inputEpoch){
                if(omission.owner)R7RecordNativeStockOmission(omission,eye,R7CandidateSeedResult::Unavailable);
                return R7CandidateSeedResult::Unavailable;
            }
            if(omission.owner&&!pendingOmission){
                R7RecordNativeStockOmission(omission,eye,R7CandidateSeedResult::Unavailable);
                return R7CandidateSeedResult::Unavailable;
            }
            const bool stockOnly=omission.owner&&!omission.auxiliary;
            bool inputRestoreFailed=false;
            auto candidateDraw=[&]() -> HRESULT {
                // Defense in depth: the stock-only read-only path above
                // never invokes this raster callback.
                if(stockOnly)return E_FAIL;
                const auto generation=ExternalAtomicCandidates.generation;
                const auto boundary=R7CandidateBoundarySerial,epoch=PresentEpoch;
                const auto serial=R7AuxiliaryContentSerial;
                auto current=[&](){return ExternalAtomicCandidates.generation==generation&&
                    ExternalAtomicCandidates.device==device&&R7CandidateBoundarySerial==boundary&&
                    PresentEpoch==epoch&&ExternalAtomicReplayEpoch==epoch&&R7AuxiliaryContentSerial==serial;};
                // The seed owns the exact private eye destination. The
                // sampler/UP transaction may call back into physical setters
                // after that initial proof, so recheck the output graph at
                // the last private draw boundary, not after pixels escape.
                if(eye>=2||!current()||!sameWriter())return E_FAIL;
                auto* const expectedColor=ExternalAtomicCandidates.eyes[eye].color;
                auto* const expectedDepth=depth?ExternalAtomicCandidates.eyes[eye].depth:nullptr;
                const auto slots=ExternalAtomicCandidates.simultaneousTargets;
                D3DVIEWPORT9 vp{};RECT clip{};
                auto attachments=[&](){
                    if(!current()||!expectedColor||!slots||slots>4||
                        ExternalAtomicCandidates.simultaneousTargets!=slots||
                        ExternalAtomicCandidates.eyes[eye].color!=expectedColor||
                        (depth&&ExternalAtomicCandidates.eyes[eye].depth!=expectedDepth))return false;
                    IDirect3DSurface9* actual=nullptr;
                    bool ok=SUCCEEDED(device->GetRenderTarget(0,&actual))&&actual==expectedColor;
                    ReleaseCom(actual);
                    for(UINT slot=1;ok&&current()&&slot<slots;++slot){
                        const auto hr=device->GetRenderTarget(slot,&actual);
                        ok=!actual&&(SUCCEEDED(hr)||hr==D3DERR_NOTFOUND);
                        ReleaseCom(actual);
                    }
                    if(!ok||!current())return false;
                    const auto hr=device->GetDepthStencilSurface(&actual);
                    ok=actual==expectedDepth&&(expectedDepth?SUCCEEDED(hr):hr==D3DERR_NOTFOUND);
                    ReleaseCom(actual);
                    return ok&&current()&&ExternalAtomicCandidates.simultaneousTargets==slots&&
                        ExternalAtomicCandidates.eyes[eye].color==expectedColor&&
                        (!depth||ExternalAtomicCandidates.eyes[eye].depth==expectedDepth);
                };
                if(!attachments()||FAILED(device->GetViewport(&vp))||!current()||
                    FAILED(device->GetScissorRect(&clip))||!attachments())return E_FAIL;
                auto verifyOutputs=[&](){
                    D3DVIEWPORT9 actualVp{};RECT actualClip{};
                    return attachments()&&SUCCEEDED(device->GetViewport(&actualVp))&&current()&&
                        SUCCEEDED(device->GetScissorRect(&actualClip))&&current()&&
                        !std::memcmp(&actualVp,&vp,sizeof(vp))&&
                        !std::memcmp(&actualClip,&clip,sizeof(clip))&&attachments();
                };
                auto guardedDraw=[&](){return verifyOutputs()&&sameWriter()?drawCall():E_FAIL;};
                auto sampledDraw=[&](){return allowStockOnly?
                    R7ExecuteSceneSamplerDraw(device,eye,guardedDraw,inputRestoreFailed,false,nullptr,nullptr,0,
                        omission.auxiliary?&omission.inputs:nullptr,
                        stockIdentity,[](void* p){return (*static_cast<decltype(verifyOutputs)*>(p))();},
                        &verifyOutputs):guardedDraw();};
                // Same physical stream/index restoration contract as the
                // offscreen RTT path, including verification after a
                // driver reports S_OK without actually restoring a slot.
                const HRESULT hr=R7SceneAuxiliaryInputDraw(device,sampledDraw,up,indexedUp,
                    inputRestoreFailed,current);
                // The enclosing seed verifies this exact private geometry
                // again AFTER the callback and restores the live graph.
                // Retain the existing physical readback without more getters.
                if(SUCCEEDED(hr)&&!inputRestoreFailed&&omission.auxiliary){
                    if(!current()||!omission.inputs.captured)return E_FAIL;
                    omission.inputs.CaptureRaster(vp,clip);
                }
                return hr;
            };
            const bool depthless=!depth&&!stockOnly&&(allowStockOnly||depthlessColorOnly);
            const auto result=R7ReplayInactiveEye(device,eye,color,depth,candidateDraw,stockOnly,depthless);
            if(!sameWriter()){
                if(sameInputFrame()){
                    if(omission.owner)R7RecordNativeStockOmission(omission,eye,R7CandidateSeedResult::Unavailable);
                    ExternalAtomicReplayEpoch=0;
                }
                return R7CandidateSeedResult::DirtyRestore;
            }
            if(!sameInputFrame()&&ExternalAtomicCandidates.generation==inputGeneration&&
                ExternalAtomicCandidates.device==device)
                return R7CandidateSeedResult::Unavailable;
            if(omission.auxiliary)omission.inputs.mainDepthAbsent=depthless;
            if(omission.owner){
                if(result==R7CandidateSeedResult::Seeded&&!inputRestoreFailed){
                    // R7ReplayInactiveEye advances the raster serial once.
                    // Fence the actual stock call and its outer restore.
                    omission.serial=R7AuxiliaryContentSerial;
                    *pendingOmission=omission;
                }
                else R7RecordNativeStockOmission(omission,eye,R7CandidateSeedResult::Unavailable);
            }
            if((inputRestoreFailed||result!=R7CandidateSeedResult::Seeded)&&sameInputFrame())
                ExternalAtomicReplayEpoch=0;
            return inputRestoreFailed?R7CandidateSeedResult::DirtyRestore:result;
        }
        // A successful setter is not evidence of the actual restored
        // attachment. Native ordered publication must observe the original
        // live binding after the outer RIGHT owner, not just the private seed.
        bool R7VerifyNativeOuterRestore(IDirect3DDevice9* device,
            IDirect3DSurface9* rt,IDirect3DSurface9* depth,const D3DVIEWPORT9& expected,
            std::uint64_t generation,const RECT* expectedScissor=nullptr,
            RECT* observedScissor=nullptr,bool* scissorRead=nullptr) noexcept
        {
            if(scissorRead)*scissorRead=false;
            const auto epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            const auto serial=R7AuxiliaryContentSerial;
            const UINT slots=ExternalAtomicCandidates.simultaneousTargets;
            if(!device||!slots||slots>4)return false;
            auto current=[&](){return ExternalAtomicCandidates.generation==generation&&
                PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary&&R7AuxiliaryContentSerial==serial&&
                slots==ExternalAtomicCandidates.simultaneousTargets;};
            D3DVIEWPORT9 viewport{};
            if(!rt||!current()||FAILED(device->GetViewport(&viewport))||!current()||
                viewport.X!=expected.X||viewport.Y!=expected.Y||
                viewport.Width!=expected.Width||viewport.Height!=expected.Height||
                viewport.MinZ!=expected.MinZ||viewport.MaxZ!=expected.MaxZ)return false;
            RECT clip{};
            if(expectedScissor||observedScissor){
                const bool read=SUCCEEDED(device->GetScissorRect(&clip));
                if(scissorRead)*scissorRead=read;
                if(!read||!current()||
                    (expectedScissor&&(clip.left!=expectedScissor->left||clip.top!=expectedScissor->top||
                    clip.right!=expectedScissor->right||clip.bottom!=expectedScissor->bottom)))return false;
            }
            // Geometry getters can dispatch a binding callback. Finish
            // with the physical attachment identities, not the viewport.
            IDirect3DSurface9* actual=nullptr;
            bool ok=SUCCEEDED(device->GetRenderTarget(0,&actual))&&actual==rt;
            ReleaseCom(actual);
            if(!ok||!current())return false;
            // Main native owners admit no secondary MRT. A no-op or
            // reentrant restore must not expose another attached surface.
            for(UINT slot=1;slot<slots;++slot){
                const auto targetHr=device->GetRenderTarget(slot,&actual);
                const bool detached=!actual&&(targetHr==D3DERR_NOTFOUND||SUCCEEDED(targetHr));
                ReleaseCom(actual);
                if(!detached||!current())return false;
            }
            const auto hr=device->GetDepthStencilSurface(&actual);
            ok=actual==depth&&(depth?SUCCEEDED(hr):hr==D3DERR_NOTFOUND);
            ReleaseCom(actual);
            ok=ok&&current()&&slots==ExternalAtomicCandidates.simultaneousTargets;
            if(ok&&observedScissor)*observedScissor=clip;
            return ok;
        }
        // A native auxiliary stock raster must use the same viewport,
        // clip and depth presence as the private eye, including depthless HUD.
        bool R7NativeDrawRasterMatches(const R7NativeOmissionTicket& ticket,
            IDirect3DSurface9* depth,const D3DVIEWPORT9& viewport,const RECT& scissor) noexcept
        {
            const auto& graph=ticket.inputs;
            return graph.captured&&graph.mainDepthAbsent==(depth==nullptr)&&
                graph.MatchesRaster(viewport,scissor);
        }
        bool R7VerifyNativeDrawStock(const R7NativeOmissionTicket& ticket,
            IDirect3DDevice9* device,IDirect3DSurface9* rt,IDirect3DSurface9* depth,
            const D3DVIEWPORT9& viewport,std::uint64_t generation,
            const RECT* scissor=nullptr) noexcept
        {
            RECT recorded{};
            if(ticket.owner&&ticket.auxiliary){
                const auto& graph=ticket.inputs;
                recorded={graph.scissor[0],graph.scissor[1],graph.scissor[2],graph.scissor[3]};
                if(!R7NativeDrawRasterMatches(ticket,depth,viewport,scissor?*scissor:recorded))return false;
                scissor=&recorded;
            }
            return R7VerifyNativeOuterRestore(device,rt,depth,viewport,generation,scissor);
        }
        // Candidate-only sampler verification can call the driver. Keep
        // sampler mismatch a soft fallback, but never raster stock into a
        // target or viewport that changed during the readback itself.
        bool R7VerifyStockSamplerBoundary(R7NativeStockSamplerIdentity& identity,
            IDirect3DDevice9* device,IDirect3DSurface9* rt,IDirect3DSurface9* depth,
            const D3DVIEWPORT9& viewport,std::uint64_t generation,
            const RECT* scissor=nullptr,const R7NativeOmissionTicket* ticket=nullptr) noexcept
        {
            if(identity.Captured())identity.Verify();
            // A mismatched private receipt is not a dirty stock restore.
            // When the caller has an independent original clip, retire
            // only this candidate and still prove the actual stock graph.
            if(ticket&&ticket->owner&&ticket->auxiliary&&scissor&&
                !R7NativeDrawRasterMatches(*ticket,depth,viewport,*scissor)){
                if(ticket->key.resource==ExternalAtomicCandidates.generation&&
                    ticket->key.present==PresentEpoch&&ticket->key.boundary==R7CandidateBoundarySerial)
                    ExternalAtomicReplayEpoch=0;
                return R7VerifyNativeOuterRestore(device,rt,depth,viewport,generation,scissor);
            }
            // A failed candidate has no sampler receipt, but the caller
            // still crossed the same physical restore/COM release boundary.
            return ticket?R7VerifyNativeDrawStock(*ticket,device,rt,depth,viewport,generation,scissor):
                R7VerifyNativeOuterRestore(device,rt,depth,viewport,generation,scissor);
        }
        // The ordinary HUD path incurs no additional getter or setter.
        // A captured stock clip survives candidate rejection, never a
        // retired resource generation or physical frame.
        bool R7CaptureNativeEyeClip(IDirect3DDevice9* device,bool active,
            const D3DVIEWPORT9& vp,RECT& clip,bool& known,std::uint64_t generation,
            std::pair<std::uint64_t,std::uint64_t> frame) noexcept
        {
            known=false;
            if(!active)return true;
            auto current=[&](){return ExternalAtomicCandidates.generation==generation&&
                R7EyeStateFrame()==frame;};
            if(!device||!current())return false;
            auto* const rt=TrackedRenderTarget;auto* const depth=TrackedDepthStencil;
            bool read=false;
            known=R7VerifyNativeOuterRestore(device,rt,depth,vp,generation,nullptr,&clip,&read)&&current();
            if(known)return true;
            if(!current())return false;
            ExternalAtomicReplayEpoch=0;
            // A missing clip getter alone may decline the optional candidate.
            // Never accept a known dirty stock attachment or viewport.
            return !read&&R7VerifyNativeOuterRestore(device,rt,depth,vp,generation)&&current();
        }
        bool R7ApplyNativeEyeClip(IDirect3DDevice9* device,bool known,const RECT& clip,
            IDirect3DSurface9* rt,IDirect3DSurface9* depth,const D3DVIEWPORT9& vp,
            std::uint64_t generation,std::pair<std::uint64_t,std::uint64_t> frame) noexcept
        {
            auto current=[&](){return ExternalAtomicCandidates.generation==generation&&
                R7EyeStateFrame()==frame;};
            if(!current())return false;
            if(!known)return true;
            if(!device)return false;
            RECT actual{};
            const bool graph=R7VerifyNativeOuterRestore(device,rt,depth,vp,generation,nullptr,&actual)&&current();
            const bool already=graph&&actual.left==clip.left&&actual.top==clip.top&&
                actual.right==clip.right&&actual.bottom==clip.bottom;
            // R22 or the driver may already have preserved the clip.
            // Skip its redundant setter and second graph scan.
            const bool ok=already||(graph&&SUCCEEDED(device->SetScissorRect(&clip))&&current()&&
                R7VerifyNativeOuterRestore(device,rt,depth,vp,generation,&clip)&&current());
            if(!ok&&current())ExternalAtomicReplayEpoch=0;
            return ok;
        }
        // The raw draw finishes before its upper owner restores the live
        // LEFT attachments or temporary HUD state. Keep the native leaf
        // unpublishable until that actual outer transaction completes.
        struct R7NativeOuterRasterScope {
            using Replay=OutRunVR::DinoSidecar::NativeVehicleStockReplay;
            Replay* owner=nullptr;
            OutRunVR::DinoSidecar::IsolatedVehicleKey key{};
            RECT stockClip{};
            bool clipKnown=false;
            explicit R7NativeOuterRasterScope(bool capture=true) noexcept {
                if(!capture)return;
                auto* r=OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
                if(!r)return;
                const auto captured=r->key;
                if(R7NativeReceiptCurrent(r,captured)&&r->AuxiliaryOwner()&&R7NativeReceiptCurrent(r,captured)){
                    owner=r;key=captured;++r->outerRasterScopes;
                }
            }
            bool Active() const noexcept {return owner!=nullptr;}
            bool SameOwner() const noexcept {
                return owner&&OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay==owner&&owner->key.Same(key);
            }
            bool FrameCurrent() const noexcept {
                return key.resource==ExternalAtomicCandidates.generation&&key.present==PresentEpoch&&
                    key.boundary==R7CandidateBoundarySerial;
            }
            bool Current() const noexcept {
                return R7NativeReceiptCurrent(owner,key)&&owner->StereoCurrent()&&
                    R7NativeReceiptCurrent(owner,key);
            }
            bool ReadbackCurrent(std::uint64_t serial) const noexcept {
                return Current()&&R7AuxiliaryContentSerial==serial;
            }
            bool CaptureClip(IDirect3DDevice9* device,const D3DVIEWPORT9& vp) noexcept {
                return R7CaptureNativeEyeClip(device,Active(),vp,stockClip,clipKnown,
                    key.resource,{key.present,key.boundary});
            }
            bool ApplyClip(IDirect3DDevice9* device,IDirect3DSurface9* rt,
                IDirect3DSurface9* depth,const D3DVIEWPORT9& vp) const noexcept {
                return !clipKnown||R7ApplyNativeEyeClip(device,true,stockClip,rt,depth,vp,
                    key.resource,{key.present,key.boundary});
            }
            void Complete(bool restored) noexcept {
                if(!owner)return;
                const bool ok=restored&&Current();
                if(SameOwner()){
                    if(owner->outerRasterScopes)--owner->outerRasterScopes;
                    else owner->failed=true;
                    if(!ok)owner->failed=true;
                }
                if(!ok&&FrameCurrent())ExternalAtomicReplayEpoch=0;
                owner=nullptr;
            }
            void Complete(bool restored,IDirect3DDevice9* device,IDirect3DSurface9* rt,
                IDirect3DSurface9* depth,const D3DVIEWPORT9& viewport) noexcept {
                if(!owner)return;
                Complete(restored&&Current()&&
                    R7VerifyNativeOuterRestore(device,rt,depth,viewport,key.resource,
                        clipKnown?&stockClip:nullptr)&&Current());
            }
            ~R7NativeOuterRasterScope(){Complete(false);}
            R7NativeOuterRasterScope(const R7NativeOuterRasterScope&)=delete;
            R7NativeOuterRasterScope& operator=(const R7NativeOuterRasterScope&)=delete;
        };
        // Raw R29/R30 owners already selected the eye and shader state.
        // InternalStereoPass alone cannot identify the eye or mono backup.
        // A known full-viewport main Clear owns no samplers. Only a
        // proven retained depth pair can receive Z/stencil writes.
        // Record its exact viewport and participating values through the
        // actual private AND stock operations, not just the candidate raster.
        struct R7NativeMainClearReceipt {
            R7NativeOmissionTicket ticket{};
            D3DVIEWPORT9 viewport{};
            RECT scissor{};
        };
        R7NativeMainClearReceipt R7CaptureNativeMainClear(IDirect3DDevice9* device,
            DWORD flags,bool wholeViewport,DWORD color,float z,DWORD stencil) noexcept
        {
            using namespace OutRunVR::DinoSidecar;
            auto* replay=ActiveNativeVehicleStockReplay;
            if(!replay||(!replay->opaqueStaged&&!replay->group&&!replay->physicalDepth))return {};
            const auto key=replay->key;
            const auto group=replay->opened,entry=replay->physicalEntries;
            std::uint64_t reserved=0;
            auto decline=[&](){
                if(ActiveNativeVehicleStockReplay==replay&&replay->key.Same(key)&&
                    replay->opened==group&&replay->physicalEntries==entry){
                    if(reserved&&replay->openRasterTicket==reserved)replay->openRasterTicket=0;
                    replay->failed=true;
                    if(key.resource==ExternalAtomicCandidates.generation&&key.boundary==R7CandidateBoundarySerial&&
                        key.present==PresentEpoch)ExternalAtomicReplayEpoch=0;
                }
                return R7NativeMainClearReceipt{};
            };
            const bool depthAbsent=!TrackedDepthStencil;
            auto retainedDepth=[&](){
                return R7RetainedMainDepthPair()&&(depthAbsent?!TrackedDepthStencil:
                    TrackedDepthStencil==ExternalAtomicCandidates.provenLiveDepth[0]);
            };
            if(!replay->AuxiliaryTail()||!flags||!wholeViewport||
                (flags&~(D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL))||
                (depthAbsent&&flags!=D3DCLEAR_TARGET)||
                !retainedDepth()||ExternalAtomicReplayEpoch!=PresentEpoch)return decline();
            const R7NativeAuxiliaryStamp before{};
            const auto serial=R7AuxiliaryContentSerial;
            D3DVIEWPORT9 viewport{};RECT scissor{};
            if(!before.Allowed()||FAILED(device->GetViewport(&viewport))||
                !viewport.Width||!viewport.Height||!before.Current()||
                serial!=R7AuxiliaryContentSerial||ExternalAtomicReplayEpoch!=PresentEpoch||
                FAILED(device->GetScissorRect(&scissor))||!before.Current()||
                serial!=R7AuxiliaryContentSerial||ExternalAtomicReplayEpoch!=PresentEpoch)
                return decline();
            auto clearShape=R7SceneClearShape(flags,color,z,stencil);
            clearShape.args[4]=viewport.X;clearShape.args[5]=viewport.Y;
            clearShape.args[6]=viewport.Width;clearShape.args[7]=viewport.Height;
            const ScopedNativeAuxiliaryRasterShape shape(clearShape);
            const R7NativeAuxiliaryStamp native{};
            const auto token=reserved=native.ReservePhysical();
            if(!token||!retainedDepth()||serial!=R7AuxiliaryContentSerial||
                !R7NativeReceiptCurrent(replay,key))return decline();
            R7NativeOmissionTicket ticket{replay,key,replay->opened,
                replay->physicalEntries,true,native,token,{},serial};
            ticket.inputs.captured=true;ticket.inputs.mainDepthAbsent=depthAbsent;
            // The native FIFO must compare the actual raster rectangle and
            // depth range even though this Clear does not write retained Z.
            auto& graph=ticket.inputs;
            graph.CaptureRaster(viewport,scissor);
            return {ticket,viewport,scissor};
        }
        bool R7NativeMainClearStockState(IDirect3DDevice9* device,const R7NativeMainClearReceipt& receipt,
            unsigned eye,R7CandidateSeedResult result,HRESULT stockHr) noexcept
        {
            using namespace OutRunVR::DinoSidecar;
            const auto& ticket=receipt.ticket;
            if(!ticket.owner)return true;
            const ScopedNativeAuxiliaryRasterShape shape(ticket.native.shape);
            const auto expected=ticket.serial+1;
            auto current=[&](){return ticket.native.Current()&&ExternalAtomicReplayEpoch==PresentEpoch&&
                R7AuxiliaryContentSerial==expected&&R7RetainedMainDepthPair()&&
                (ticket.inputs.mainDepthAbsent?!TrackedDepthStencil:
                    TrackedDepthStencil==ExternalAtomicCandidates.provenLiveDepth[0]);};
            if(eye>=2||result!=R7CandidateSeedResult::Seeded||FAILED(stockHr)||!current())return false;
            // A post-stock no-op restore or reentrant attachment change
            // cannot receive a physical receipt on the strength of S_OK.
            // The existing main readback also checks every secondary MRT.
            // Read scissor BEFORE the final physical attachment proof.
            // A successful scissor getter can itself change RT/Z/MRT.
            auto* const depth=ticket.inputs.mainDepthAbsent?nullptr:ExternalAtomicCandidates.provenLiveDepth[eye];
            return R7VerifyNativeOuterRestore(device,ExternalAtomicCandidates.provenLiveColor[eye],
                depth,receipt.viewport,ticket.key.resource,&receipt.scissor)&&current();
        }
        void R7CompleteNativeMainClear(IDirect3DDevice9* device,R7NativeMainClearReceipt receipt,
            unsigned eye,R7CandidateSeedResult result,HRESULT stockHr,bool stockVerified=false) noexcept
        {
            using namespace OutRunVR::DinoSidecar;
            auto& ticket=receipt.ticket;
            if(!ticket.owner)return;
            // RIGHT's physical readback precedes its outer restore; the
            // final receipt still requires that restore to have succeeded.
            const bool ok=result==R7CandidateSeedResult::Seeded&&SUCCEEDED(stockHr)&&
                (stockVerified||R7NativeMainClearStockState(device,receipt,eye,result,stockHr));
            const ScopedNativeAuxiliaryRasterShape shape(ticket.native.shape);
            ++ticket.serial;
            R7RecordNativeStockOmission(ticket,eye,ok?R7CandidateSeedResult::Seeded:
                R7CandidateSeedResult::Unavailable);
        }
        template<class DrawCall>
        HRESULT R7ExecuteRawCandidateVb(IDirect3DDevice9* device,DrawCall&& drawCall,
            bool up=false,bool indexedUp=false,DWORD clearFlags=0,
            bool knownClearViewport=false,DWORD clearColor=0,float clearZ=1.0f,DWORD clearStencil=0,
            bool rawClearCall=false) noexcept
        {
            // Even an outer failed witness or zero-flag Clear cannot leave
            // the unresolved native attachment owner alive on stock bypass.
            if(R7RetirePendingRawSceneDepth(device))return drawCall();
            if(!IsGameDevice(device)||ExternalAtomicReplayEpoch!=PresentEpoch){
                if(IsGameDevice(device))R7InvalidateSealedContent();
                RevokeDepthClearReplayBeforeLeftDraw(device);
                return drawCall();
            }
            // A zero-flag Clear is not a Draw even if an enclosing native
            // shape is active. It can never earn a shared raster receipt.
            if(rawClearCall&&!clearFlags){
                ExternalAtomicReplayEpoch=0;
                RevokeDepthClearReplayBeforeLeftDraw(device);
                return drawCall();
            }
            // The outer raw owner also crosses driver boundaries outside
            // the isolated raster transaction. A successful getter or Release
            // can synchronously retire the generation before the stock draw.
            const auto generation=ExternalAtomicCandidates.generation;
            const auto boundary=R7CandidateBoundarySerial;
            const auto epoch=PresentEpoch;
            const auto writer=OutRunVR::InternalWvp::Serial();
            auto writerCurrent=[&](){return OutRunVR::InternalWvp::Serial()==writer;};
            auto current=[&](){return ExternalAtomicCandidates.generation==generation;};
            auto rasterCurrent=[&](){return current()&&writerCurrent()&&R7CandidateBoundarySerial==boundary&&
                PresentEpoch==epoch&&ExternalAtomicReplayEpoch==epoch;};
            auto successor=[&](){return PresentEpoch!=epoch||R7CandidateBoundarySerial!=boundary;};
            // A mixed terminal graph can be detached, not rasterized as a
            // proven stereo main eye. Retire before any candidate driver
            // reads, then let the original physical owner execute once.
            if(R7RetireMixedRawMainRaster(device)){
                RevokeDepthClearReplayBeforeLeftDraw(device);
                return drawCall();
            }
            // Extend or fully initialize an eye-specific RTT through the raw
            // owner, including exact Clear/UP inputs and physical restoration.
            // No main-eye projection is inferred for offscreen attachments.
            HRESULT auxResult=E_FAIL;bool auxDirty=false;
            if(!OutRunVR::DinoSidecar::ActiveExternalStereoMesh&&
                R7TrySceneAuxiliaryRaster(device,drawCall,clearFlags!=0,auxResult,auxDirty,
                    clearFlags,knownClearViewport,up,indexedUp,knownClearViewport,
                    clearColor,clearZ,clearStencil,InternalStereoPass)){
                if((auxDirty||!writerCurrent())&&!successor()){
                    if(current())ExternalAtomicReplayEpoch=0;
                    LastMainDepthClearStamp.Invalidate();
                    RightDepthSynchronized=false;RightStencilSynchronized=false;
                    NoteRestoreFailure("R7 raw auxiliary scene raster restore");
                }
                return auxResult;
            }
            // A fresh independent raw Clear or subsequent Draw has no per-eye scene source.
            if(R7TryRawIndependentRaster(device,drawCall,clearFlags,knownClearViewport,
                clearColor,clearZ,clearStencil,auxResult))return auxResult;
            if(R7RetirePendingRawIndependentGraph(device)){
                RevokeDepthClearReplayBeforeLeftDraw(device);return drawCall();
            }
            // Raw owners may render a genuinely independent auxiliary pass.
            // Never bypass the ownership fence if the getters retired a pair.
            const bool disjoint=R7CandidateDisjointOffscreenRaster(device);
            if(!current()||!writerCurrent()||PresentEpoch!=epoch||R7CandidateBoundarySerial!=boundary)return E_FAIL;
            if(disjoint){
                // Raw Clear lacks rectangle/coverage arguments here; do not
                // promote it as a full-color producer.
                return R7ExecuteAuxiliaryRaster(device,drawCall,true,clearFlags==0);
            }
            if(!current())return E_FAIL;
            R7InvalidateSealedContent();
            const auto captureSerial=R7AuxiliaryContentSerial;
            auto captureCurrent=[&](){return rasterCurrent()&&R7AuxiliaryContentSerial==captureSerial;};
            IDirect3DSurface9* rt=nullptr;
            IDirect3DSurface9* depth=nullptr;
            int eye=-1;
            if(captureCurrent()&&!FrameStereoIncomplete&&!FrameRightDrawFailed&&
                !AnyAuxRenderTargetActive()&&
                !OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire)&&
                ActiveOcclusionQueries.load(std::memory_order_acquire)==0&&
                !OutRunVR::DinoSidecar::ActiveExternalStereoMesh&&
                TargetIsBackBuffer()&&captureCurrent()&&
                SUCCEEDED(device->GetRenderTarget(0,&rt))&&rt&&captureCurrent()){
                const auto depthHr=device->GetDepthStencilSurface(&depth);
                const bool attached=depth?SUCCEEDED(depthHr):
                    depthHr==D3DERR_NOTFOUND&&!TrackedDepthStencil&&R7RetainedMainDepthPair()&&
                    (!clearFlags||clearFlags==D3DCLEAR_TARGET);
                if(attached&&captureCurrent()){
                    if(rt==TrackedRenderTarget&&depth==TrackedDepthStencil)eye=0;
                    else if(rt==RightEyeSurface&&depth==R7EffectiveRightEyeDepth())eye=1;
                }
            }
            auto result=R7CandidateSeedResult::Unavailable;
            R7NativeOmissionTicket pendingOmission{};
            R7NativeMainClearReceipt clearReceipt{};
            R7NativeStockSamplerIdentity stockIdentity;
            D3DVIEWPORT9 stockViewport{};RECT stockScissor{};
            bool stockGeometryKnown=false;
            // Once a main eye was physically identified, it remains a
            // stock restore obligation even if a subsequent callback
            // revokes the optional private candidate.
            const bool stockEyeCaptured=eye>=0;
            if(current()&&!successor()){
                if(stockEyeCaptured&&captureCurrent()){
                    stockGeometryKnown=SUCCEEDED(device->GetViewport(&stockViewport))&&
                        captureCurrent()&&SUCCEEDED(device->GetScissorRect(&stockScissor))&&captureCurrent();
                }
                if(!captureCurrent()||!stockGeometryKnown)eye=-1;
                if(!successor())RevokeDepthClearReplayBeforeLeftDraw(device,eye>=0);
                // Depth/stencil write-mask queries may themselves retire
                // ownership or end the candidate frame.
                if(!rasterCurrent())eye=-1;
                if(!successor()&&clearFlags&&eye!=1)
                    LastMainDepthClearStamp.OnPotentialWrite(clearFlags&(D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL));
                if(eye>=0&&stockGeometryKnown&&rasterCurrent()&&clearFlags)
                    clearReceipt=R7CaptureNativeMainClear(device,clearFlags,knownClearViewport,clearColor,clearZ,clearStencil);
                if(eye>=0&&stockGeometryKnown&&rasterCurrent())
                    result=R7ReplayInactiveDraw(device,
                        static_cast<unsigned>(eye),rt,depth,drawCall,up,indexedUp,clearFlags==0,&pendingOmission,&stockIdentity,
                        clearFlags==D3DCLEAR_TARGET);
            }
            // The pair owns the proven live attachments. Keep only their
            // identities for the post-stock readback; do not dereference
            // the borrowed pointers after releasing these temporary refs.
            auto* expectedRT=rt;auto* expectedDepth=depth;
            ReleaseCom(depth);ReleaseCom(rt);
            // Every physical Present/chain retirement ends this raw command's
            // authority, even if the pair generation and bindings survive.
            // Never raster or clear the successor's stock attachments.
            if(successor())return E_FAIL;
            if(result!=R7CandidateSeedResult::Seeded||!rasterCurrent())
                ExternalAtomicReplayEpoch=0;
            if(!current()||!writerCurrent()||result==R7CandidateSeedResult::DirtyRestore){
                if(pendingOmission.owner)R7CompleteNativeStockOmission(pendingOmission,static_cast<unsigned>(eye),E_FAIL);
                if(clearReceipt.ticket.owner)R7RecordNativeStockOmission(clearReceipt.ticket,static_cast<unsigned>(eye),R7CandidateSeedResult::Unavailable);
                ExternalAtomicReplayEpoch=0;
                LastMainDepthClearStamp.Invalidate();
                RightDepthSynchronized=false;RightStencilSynchronized=false;
                NoteRestoreFailure("external inactive raw replay");
                return E_FAIL; // live attachment ownership not proven
            }
            // A same-frame candidate failure can still permit verified stock IO.
            // A retired physical frame never does.
            // Never take a new baseline after the final COM Release:
            // changed viewport/scissor are dirty just like changed RT/Z.
            const bool needsViewport=stockEyeCaptured||pendingOmission.owner||stockIdentity.Captured();
            const bool stockBoundary=!needsViewport||
                (stockGeometryKnown&&R7VerifyStockSamplerBoundary(stockIdentity,device,
                    expectedRT,expectedDepth,stockViewport,generation,&stockScissor,&pendingOmission));
            if(successor())return E_FAIL;
            if(!current()||!writerCurrent()||!stockBoundary){
                if(pendingOmission.owner)R7CompleteNativeStockOmission(pendingOmission,static_cast<unsigned>(eye),E_FAIL);
                if(clearReceipt.ticket.owner)R7RecordNativeStockOmission(clearReceipt.ticket,static_cast<unsigned>(eye),R7CandidateSeedResult::Unavailable);
                if(current())ExternalAtomicReplayEpoch=0;
                LastMainDepthClearStamp.Invalidate();
                RightDepthSynchronized=false;RightStencilSynchronized=false;
                NoteRestoreFailure("external raw stock viewport generation");
                return E_FAIL;
            }
            const HRESULT hr=drawCall();
            stockIdentity.Finish();
            if(successor())return hr;
            if(pendingOmission.owner){
                const bool verified=SUCCEEDED(hr)&&stockGeometryKnown&&rasterCurrent()&&
                    R7VerifyNativeDrawStock(pendingOmission,device,expectedRT,expectedDepth,
                        stockViewport,generation,&stockScissor)&&rasterCurrent();
                if(successor())return hr;
                R7CompleteNativeStockOmission(pendingOmission,static_cast<unsigned>(eye),verified?hr:E_FAIL);
            }
            if(successor())return hr;
            R7CompleteNativeMainClear(device,clearReceipt,static_cast<unsigned>(eye),
                writerCurrent()?result:R7CandidateSeedResult::Unavailable,hr);
            if((FAILED(hr)||!rasterCurrent())&&current()&&PresentEpoch==epoch&&
                R7CandidateBoundarySerial==boundary)ExternalAtomicReplayEpoch=0;
            return hr;
        }

		bool RestoreRightPassState(IDirect3DDevice9* device,IDirect3DSurface9* savedRt,
            IDirect3DSurface9* savedDepth,const D3DVIEWPORT9& savedViewport,
            const float* originalConstants,bool restoreWvp,std::uint64_t generation,
            std::pair<std::uint64_t,std::uint64_t> frame=R7EyeStateFrame(),
            std::uint64_t writer=OutRunVR::InternalWvp::Serial())
        {
            auto current=[&](){return ExternalAtomicCandidates.generation==generation&&R7EyeStateFrame()==frame;};
            bool ok=true;
            // A normal HRESULT failure still requires independent recovery.
            // A retired generation, however, must never receive old bindings.
            if(!current()||(savedRt&&FAILED(SetRenderTargetHook.stdcall<HRESULT>(device,0u,savedRt))))ok=false;
            if(!current())return false;
            const HRESULT depthHr=SetDepthStencilSurfaceHook?
                SetDepthStencilSurfaceHook.stdcall<HRESULT>(device,savedDepth):device->SetDepthStencilSurface(savedDepth);
            if(FAILED(depthHr))ok=false;
            if(!current())return false;
            if(FAILED(device->SetViewport(&savedViewport)))ok=false;
            if(!current())return false;
            if(restoreWvp&&(OutRunVR::InternalWvp::Serial()!=writer||
                !RestoreWvpOneRegisterAtATime(device,originalConstants)))ok=false;
            return ok&&current()&&(!restoreWvp||OutRunVR::InternalWvp::Serial()==writer);
        }
		bool TryBootstrapRightDepthFromRecentClear(IDirect3DDevice9*device,
			bool* restoreFailed=nullptr)
		{
			if(restoreFailed)*restoreFailed=false;
			++DepthBootstrapAttempts;
			if(!device||!RightEyeSurface||!RightEyeDepth||!TrackedRenderTarget||!TrackedDepthStencil||!LastMainDepthClearStamp.Current(PresentEpoch))return false;
			const auto generation=ExternalAtomicCandidates.generation;
            const auto frame=R7EyeStateFrame();
            auto current=[&](){return ExternalAtomicCandidates.generation==generation&&R7EyeStateFrame()==frame;};
            auto dirty=[&](){
                if(restoreFailed)*restoreFailed=true;
                if(PresentEpoch!=frame.first||(R7EyeStateFrame()!=frame&&ExternalAtomicReplayEpoch==PresentEpoch))return false;
                ExternalAtomicReplayEpoch=0;
                RightDepthSynchronized=false;RightStencilSynchronized=false;
                LastMainDepthClearStamp.Invalidate();
                NoteRestoreFailure("right-eye depth bootstrap");
                return false;
            };
            D3DSURFACE_DESC leftDesc{},rightDesc{};
            const HRESULT leftDescHr=TrackedDepthStencil->GetDesc(&leftDesc);
            if(!current())return dirty();
            if(FAILED(leftDescHr))return false;
            const HRESULT rightDescHr=RightEyeDepth->GetDesc(&rightDesc);
            if(!current())return dirty();
            if(FAILED(rightDescHr))return false;
			if(!DepthDescMatches(leftDesc,rightDesc)||!DepthDescMatches(leftDesc,LastMainDepthClearDesc))return false;
			DWORD replayFlags=0;if(!RightDepthSynchronized&&(LastMainDepthClearStamp.flags&D3DCLEAR_ZBUFFER))replayFlags|=D3DCLEAR_ZBUFFER;if(!RightStencilSynchronized&&(LastMainDepthClearStamp.flags&D3DCLEAR_STENCIL)&&FormatHasStencil(leftDesc.Format))replayFlags|=D3DCLEAR_STENCIL;if(!replayFlags)return false;
			D3DVIEWPORT9 savedViewport{};
            const HRESULT viewportHr=device->GetViewport(&savedViewport);
            if(!current())return dirty();
            if(FAILED(viewportHr))return false;
			// 01513: Clear(count=0) covers only the active viewport. Never
			// certify whole-surface RIGHT depth/stencil sync from a cropped
			// replay. Preserve the original viewport and fail closed instead
			// of adding GPU Clears or altering an already-live depth buffer.
			if(savedViewport.X!=0||savedViewport.Y!=0||
				savedViewport.Width!=BackBufferDesc.Width||
				savedViewport.Height!=BackBufferDesc.Height)return false;
			// Mirror the bootstrap while the actual RIGHT attachments are bound.
            // An unavailable candidate may fall back to the stock clear, but
            // dirty candidate restoration must not write to an unknown target.
            IDirect3DSurface9* savedRt=TrackedRenderTarget,*savedDepth=TrackedDepthStencil;
            HRESULT clearHr=E_FAIL;
            bool restoreOk=true,candidateDirty=false;
            {
                InternalPassScope guard;
                if(SUCCEEDED(SetRenderTargetHook.stdcall<HRESULT>(device,0u,RightEyeSurface))&&current()&&
                    SUCCEEDED(SetDepthStencilSurfaceHook.stdcall<HRESULT>(device,RightEyeDepth))&&current()&&
                    SUCCEEDED(device->SetViewport(&savedViewport))&&current()){
                    auto clearRight=[&](){return ClearHook.stdcall<HRESULT>(device,0u,
                        static_cast<const D3DRECT*>(nullptr),replayFlags,0,
                        LastMainDepthClearZ,LastMainDepthClearStencil);};
                    if(ExternalAtomicReplayEpoch&&ExternalAtomicReplayEpoch==PresentEpoch){
                        const auto replay=R7ReplayInactiveEye(device,1,RightEyeSurface,RightEyeDepth,clearRight);
                        candidateDirty=replay==R7CandidateSeedResult::DirtyRestore;
                        if(current()&&replay!=R7CandidateSeedResult::Seeded)ExternalAtomicReplayEpoch=0;
                    }
                    if(!candidateDirty&&current())clearHr=clearRight();
                }
                // Always attempt outer recovery, even after candidate failure.
                restoreOk=RestoreRightPassState(device,savedRt,savedDepth,savedViewport,nullptr,false,generation,frame);
            }
            if(!current())return dirty();
            if(FAILED(clearHr)||!restoreOk||candidateDirty)ExternalAtomicReplayEpoch=0;
            if(candidateDirty)restoreOk=false;
            // A failed restore is not an ordinary unavailable depth replay.
			// The live device may still target RIGHT; never certify this frame
			// or retry the clear from the same now-untrusted receipt.
			if(!restoreOk)return dirty();
			if(FAILED(clearHr))return false;
			if(replayFlags&D3DCLEAR_ZBUFFER)RightDepthSynchronized=true;
			if(replayFlags&D3DCLEAR_STENCIL)RightStencilSynchronized=true;
			++DepthBootstrapSuccesses;
			if(!FirstDepthBootstrapLogged){
				FirstDepthBootstrapLogged=true;
				spdlog::info("VR stereo: bootstrapped right-eye depth from same-Present full main clear flags=0x{:x} epoch={}",static_cast<unsigned>(replayFlags),PresentEpoch);
			}
			return true;
		}
		std::uint32_t NextStereoFrameId(){if(++StereoFrameCounter==0)++StereoFrameCounter;return StereoFrameCounter;}

		void PublishStereoState(std::uint32_t state,bool worldStereo,std::uint32_t poseSequence,std::uint32_t frameId)
		{
			if(!EnsureSharedState())return;InterlockedExchange(reinterpret_cast<volatile LONG*>(&SharedState->reserved[OutRunVR::ClientStereoFrameIndex]),0);const LONG stereoBits=static_cast<LONG>(OutRunVR::ClientStereoActive|OutRunVR::ClientStereoWorldDraw|OutRunVR::ClientStereoDrawDuplicated);InterlockedAnd(reinterpret_cast<volatile LONG*>(&SharedState->reserved[OutRunVR::ClientFlagsIndex]),~stereoBits);InterlockedExchange(reinterpret_cast<volatile LONG*>(&SharedState->reserved[OutRunVR::ClientStereoBackbufferWidthIndex]),static_cast<LONG>(BackBufferDesc.Width));InterlockedExchange(reinterpret_cast<volatile LONG*>(&SharedState->reserved[OutRunVR::ClientStereoBackbufferHeightIndex]),static_cast<LONG>(BackBufferDesc.Height));if(state!=OutRunVR::StereoSbsActive||poseSequence==0||frameId==0){InterlockedExchange(reinterpret_cast<volatile LONG*>(&SharedState->clientStereoPoseSequence),0);InterlockedExchange(reinterpret_cast<volatile LONG*>(&SharedState->reserved[OutRunVR::ClientStereoStateIndex]),static_cast<LONG>(state));return;}InterlockedExchange(reinterpret_cast<volatile LONG*>(&SharedState->clientStereoPoseSequence),static_cast<LONG>(poseSequence));LONG bits=static_cast<LONG>(OutRunVR::ClientStereoActive|OutRunVR::ClientStereoDrawDuplicated);if(worldStereo)bits|=static_cast<LONG>(OutRunVR::ClientStereoWorldDraw);InterlockedOr(reinterpret_cast<volatile LONG*>(&SharedState->reserved[OutRunVR::ClientFlagsIndex]),bits);InterlockedExchange(reinterpret_cast<volatile LONG*>(&SharedState->reserved[OutRunVR::ClientStereoStateIndex]),static_cast<LONG>(OutRunVR::StereoSbsActive));MemoryBarrier();InterlockedExchange(reinterpret_cast<volatile LONG*>(&SharedState->reserved[OutRunVR::ClientStereoFrameIndex]),static_cast<LONG>(frameId));
		}

        void WriteGameMirrorClientRect(
            OutRunVR::SharedRenderFrameState& frame) noexcept
        {
            if (!Game::D3DPresentParams ||
                !Game::D3DPresentParams->hDeviceWindow)
                return;
            const HWND window = Game::D3DPresentParams->hDeviceWindow;
            if (!IsWindow(window))
                return;
            RECT client{};
            if (!GetClientRect(window, &client))
                return;
            POINT tl{client.left, client.top};
            POINT br{client.right, client.bottom};
            if (!ClientToScreen(window, &tl) ||
                !ClientToScreen(window, &br) ||
                br.x <= tl.x || br.y <= tl.y)
                return;
            const std::int32_t left = static_cast<std::int32_t>(tl.x);
            const std::int32_t top = static_cast<std::int32_t>(tl.y);
            const std::uint32_t width =
                static_cast<std::uint32_t>(br.x - tl.x);
            const std::uint32_t height =
                static_cast<std::uint32_t>(br.y - tl.y);
            std::uint32_t leftBits = 0, topBits = 0;
            static_assert(sizeof(leftBits) == sizeof(left));
            static_assert(sizeof(topBits) == sizeof(top));
            std::memcpy(&leftBits, &left, sizeof(leftBits));
            std::memcpy(&topBits, &top, sizeof(topBits));
            frame.reserved[OutRunVR::RenderFrameMirrorLeftIndex] = leftBits;
            frame.reserved[OutRunVR::RenderFrameMirrorTopIndex] = topBits;
            frame.reserved[OutRunVR::RenderFrameMirrorWidthIndex] = width;
            frame.reserved[OutRunVR::RenderFrameMirrorHeightIndex] = height;
        }

		void WriteGameBuildTag(OutRunVR::SharedRenderFrameState& frame)
		{
			char tag[12]{};
			const char* source = OUTRUN_VR_BUILD_SHA;
			for (std::size_t i = 0; i < sizeof(tag) && source[i]; ++i)
				tag[i] = source[i];
			std::memcpy(
				&frame.reserved[OutRunVR::RenderFrameGameBuildTag0Index],
				tag, sizeof(tag));
		}

		bool PublishRenderFrame(std::uint32_t state,std::uint32_t frameId,std::uint32_t sourcePoseSequence,std::int64_t presentQpc,OutRunVR::StereoFailureReason failureReason,const OutRunVRRenderer::LatchedStereoFrame* stereo,bool presentInFlight=false,bool directTransport=false,const R7AtomicPresentTicket* atomicTicket=nullptr)
		{
            // No in-flight or implicit legacy descriptor may expose this pair.
            if(!atomicTicket&&directTransport&&R7CaptureAtomicPresent(frameId))return false;
            if(atomicTicket&&(!directTransport||presentInFlight||state!=OutRunVR::StereoSbsActive||
                atomicTicket->frame!=frameId||!stereo||!stereo->valid||
                sourcePoseSequence!=atomicTicket->stereo.poseSequence||
                !R7SameTransportStereo(*stereo,atomicTicket->stereo)||
                !R7AtomicTicketFrameCurrent(*atomicTicket)))return false;
            // Capture transport metadata before any mapping/window/native callback.
            const auto directWidth=DirectTransportWidth,directHeight=DirectTransportHeight;
            const auto directFormat=DirectTransportFormat;
            const auto directIndex=ActiveDirectTransportSlot;
            const auto directGeneration=DirectTransportGeneration;
            const auto directEpoch=PresentEpoch,directBoundary=R7CandidateBoundarySerial;
            if(directTransport&&directIndex>=DirectTransportSlots.size())return false;
            const auto descriptorReceipt=R7ProducerReceipt{DirectTransportSlots[directTransport?directIndex:0u]};
            auto descriptorCurrent=[&](){
                if(!directTransport)return true;
                if(!R7VerifiedInteropCurrent()||!DirectTransportResourcesReady||
                    directIndex!=ActiveDirectTransportSlot||directGeneration!=DirectTransportGeneration||
                    directEpoch!=PresentEpoch||directBoundary!=R7CandidateBoundarySerial||
                    !descriptorReceipt.Current()||descriptorReceipt.frame!=frameId||
                    !descriptorReceipt.leftHandle||!descriptorReceipt.rightHandle||
                    DirectTransportWidth!=directWidth||DirectTransportHeight!=directHeight||DirectTransportFormat!=directFormat)return false;
                return !atomicTicket||(R7AtomicTicketFrameCurrent(*atomicTicket)&&directIndex==atomicTicket->index);
            };
            if(!EnsureRenderFrameState()||!descriptorCurrent())return false;
            auto* const ring=RenderFrameRing;
            const auto run=RenderFrameRunGeneration;
            const auto ringSequence=ring->publishSequence;
            const auto self=GetCurrentProcessId();
            const auto stereoSnapshot=stereo?*stereo:OutRunVRRenderer::LatchedStereoFrame{};
            if(stereo)stereo=&stereoSnapshot;
            OutRunVR::SharedRenderFrameState frame{};
            const std::uint32_t slotIndex=frameId?(frameId-1u)%OutRunVR::RenderFrameRingSize:(ring->latestSlot+1u)%OutRunVR::RenderFrameRingSize;
            frame.magic=OutRunVR::RenderFrameMagic;frame.protocolVersion=OutRunVR::RenderFrameProtocolVersion;frame.structSize=sizeof(frame);frame.clientPid=self;frame.state=state;frame.frameId=frameId;frame.sourcePoseSequence=sourcePoseSequence;frame.presentationMode=GameplayActive()?OutRunVR::PresentationGameplay:OutRunVR::PresentationTheater;frame.flags=presentInFlight?static_cast<std::uint32_t>(OutRunVR::RenderFramePresentInFlight):0u;frame.failureReason=static_cast<std::uint32_t>(failureReason);const bool directSizedFrame=directTransport&&DirectTransportResourcesReady&&DirectTransportWidth&&DirectTransportHeight;frame.backbufferWidth=directSizedFrame?DirectTransportWidth:BackBufferDesc.Width;frame.backbufferHeight=directSizedFrame?DirectTransportHeight:BackBufferDesc.Height;frame.presentQpc=presentQpc;std::memset(frame.eye,0,sizeof(frame.eye));std::memset(frame.reserved,0,sizeof(frame.reserved));frame.reserved[OutRunVR::RenderFrameRunGenerationIndex]=RenderFrameRunGeneration;WriteGameBuildTag(frame);WriteGameMirrorClientRect(frame);frame.reserved[OutRunVR::RenderFrameCadenceRequestIndex]=OutRunVRRenderer::GetActiveCadenceRequestId();if(OutRunVR::Pacing::Enabled()&&!presentInFlight&&frameId){LARGE_INTEGER published{};QueryPerformanceCounter(&published);OutRunVR::Pacing::StampPublished(frame,published.QuadPart,false);}if(directTransport&&DirectTransportResourcesReady&&ActiveDirectTransportSlot<DirectTransportSlots.size()){const auto&transport=DirectTransportSlots[ActiveDirectTransportSlot];if(transport.leftHandle&&transport.rightHandle&&transport.frameId==frameId){frame.flags|=OutRunVR::RenderFrameDirectGpuTransport;frame.reserved[OutRunVR::RenderFrameDirectLeftHandleIndex]=static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(transport.leftHandle));frame.reserved[OutRunVR::RenderFrameDirectRightHandleIndex]=static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(transport.rightHandle));frame.reserved[OutRunVR::RenderFrameDirectWidthIndex]=DirectTransportWidth;frame.reserved[OutRunVR::RenderFrameDirectHeightIndex]=DirectTransportHeight;frame.reserved[OutRunVR::RenderFrameDirectFormatIndex]=static_cast<std::uint32_t>(DirectTransportFormat);frame.reserved[OutRunVR::RenderFrameDirectGenerationIndex]=DirectTransportGeneration;frame.reserved[OutRunVR::RenderFrameDirectSlotIndex]=ActiveDirectTransportSlot;}}if(!presentInFlight&&state==OutRunVR::StereoSbsActive&&stereo&&stereo->valid&&frameId){const std::uint32_t transportFlag=frame.flags&OutRunVR::RenderFrameDirectGpuTransport;frame.flags=transportFlag|OutRunVR::RenderFrameStereoComplete|OutRunVR::RenderFrameWorldStereo|OutRunVR::RenderFrameDrawDuplicated|OutRunVR::RenderFrameEffectivePoseValid;for(int eye=0;eye<2;++eye){std::memcpy(frame.eye[eye].orientation,stereo->effectiveEyeOrientation[eye],sizeof(frame.eye[eye].orientation));std::memcpy(frame.eye[eye].position,stereo->effectiveEyePosition[eye],sizeof(frame.eye[eye].position));frame.eye[eye].fov=stereo->eyeFov[eye];}}
            // Window queries, cadence and native validation can reenter the renderer.
            // No shared sequence is opened until the descriptor and exact owner are final.
            auto ringCurrent=[&](){return RenderFrameRing==ring&&RenderFrameRingClaimed&&
                RenderFrameRunGeneration==run&&ring->reserved0==run&&ring->clientPid==self&&
                ring->publishSequence==ringSequence&&!(ringSequence&1u);};
            if(!ringCurrent()||!descriptorCurrent()||(directTransport&&!(frame.flags&OutRunVR::RenderFrameDirectGpuTransport)))return false;
            if(atomicTicket){
                if(!(frame.flags&OutRunVR::RenderFrameDirectGpuTransport)||
                    frame.reserved[OutRunVR::RenderFrameDirectSlotIndex]!=atomicTicket->index||
                    frame.reserved[OutRunVR::RenderFrameDirectGenerationIndex]!=atomicTicket->generation||
                    !descriptorCurrent()||
                    !R7AuthorizeAtomicDescriptor(ExternalAtomicCandidates.device,*atomicTicket,sourcePoseSequence)||
                    !ringCurrent()||!descriptorCurrent())return false;
                auto& transport=DirectTransportSlots[atomicTicket->index];
                if(!R7AtomicTicketFrameCurrent(*atomicTicket)||ActiveDirectTransportSlot!=atomicTicket->index||
                    !transport.atomicFenceComplete||transport.published||transport.producerPending||
                    transport.frameId!=frameId||transport.pendingFrameId||transport.atomicCopyQuarantined||
                    frame.reserved[OutRunVR::RenderFrameDirectWidthIndex]!=directWidth||
                    frame.reserved[OutRunVR::RenderFrameDirectHeightIndex]!=directHeight||
                    frame.reserved[OutRunVR::RenderFrameDirectFormatIndex]!=static_cast<std::uint32_t>(directFormat)||
                    frame.reserved[OutRunVR::RenderFrameDirectLeftHandleIndex]!=static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(transport.leftHandle))||
                    frame.reserved[OutRunVR::RenderFrameDirectRightHandleIndex]!=static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(transport.rightHandle)))return false;
                // No callbacks between this ownership transfer and shared commit.
                transport.published=true;
            }
            auto& destination=ring->slots[slotIndex];
            LONG seq=InterlockedIncrement(reinterpret_cast<volatile LONG*>(&destination.sequence));
            if((seq&1)==0)InterlockedIncrement(reinterpret_cast<volatile LONG*>(&destination.sequence));
            MemoryBarrier();
            destination.magic=frame.magic;destination.protocolVersion=frame.protocolVersion;destination.structSize=frame.structSize;
            destination.clientPid=frame.clientPid;
            constexpr auto payloadOffset=offsetof(OutRunVR::SharedRenderFrameState,state);
            std::memcpy(reinterpret_cast<unsigned char*>(&destination)+payloadOffset,
                reinterpret_cast<const unsigned char*>(&frame)+payloadOffset,sizeof(frame)-payloadOffset);
            MemoryBarrier();
            seq=InterlockedIncrement(reinterpret_cast<volatile LONG*>(&destination.sequence));
            if(seq&1)InterlockedIncrement(reinterpret_cast<volatile LONG*>(&destination.sequence));
            LONG ringSeq=InterlockedIncrement(reinterpret_cast<volatile LONG*>(&ring->publishSequence));
            if((ringSeq&1)==0)InterlockedIncrement(reinterpret_cast<volatile LONG*>(&ring->publishSequence));
            MemoryBarrier();ring->clientPid=self;ring->latestSlot=slotIndex;MemoryBarrier();
            ringSeq=InterlockedIncrement(reinterpret_cast<volatile LONG*>(&ring->publishSequence));
            if(ringSeq&1)InterlockedIncrement(reinterpret_cast<volatile LONG*>(&ring->publishSequence));
            // Only the real shared-frame publisher may label a candidate
            // as published. Queued copies or a successful Issue are not
            // equivalent to GPU completion or headset display.
            if(!presentInFlight&&directTransport&&state==OutRunVR::StereoSbsActive&&
                ActiveDirectTransportSlot<DirectTransportSlots.size()){
                const auto& transport=DirectTransportSlots[ActiveDirectTransportSlot];
                if(transport.published&&transport.frameId==frameId&&
                    transport.nativeVehicle.pose==sourcePoseSequence&&
                    transport.nativeVehicle.Same(transport.nativeVehicle))
                    R7ReportNativePair(transport.nativeVehicle,"CANDIDATE_PAIR_SHARED_FRAME_PUBLISHED",S_OK);
            }
            return true;
		}

        // Select at most one complete descriptor. A late asset-only revocation
        // can use the already copied stock pair; a scene mutation or reset
        // invalidates both tickets and keeps the last verified host frame.
        bool R7PublishAtomicPairOrStock(IDirect3DDevice9* device,
            const R7AtomicPresentTicket& primary,const R7AtomicPresentTicket& reserve,
            std::uint32_t pose,std::int64_t presentQpc) noexcept
        {
            // Candidate and stock reserve share one post-Present grace period.
            // Even after expiry the reserve may receive one nonblocking poll.
            const auto deadline=GetTickCount64()+1;
            auto publish=[&](const R7AtomicPresentTicket& ticket){
                return R7CompleteAtomicPairAfterPresent(device,ticket,deadline)&&
                    PublishRenderFrame(OutRunVR::StereoSbsActive,ticket.frame,pose,presentQpc,
                        OutRunVR::StereoFailureNone,&FrameStereoMetadata,false,true,&ticket);
            };
            auto reserveCurrent=[&](){
                if(!reserve||reserve.index==primary.index||reserve.index>=DirectTransportSlots.size()||
                    reserve.frame!=primary.frame||reserve.epoch!=primary.epoch||
                    reserve.generation!=primary.generation||reserve.boundary!=primary.boundary||
                    reserve.rasterSerial!=primary.rasterSerial||reserve.nativeVehicle.Same(reserve.nativeVehicle)||
                    !R7SameTransportStereo(reserve.stereo,primary.stereo)||
                    ActiveDirectTransportSlot!=primary.index||!R7AtomicTicketFrameCurrent(reserve))return false;
                const auto& backup=DirectTransportSlots[reserve.index];
                return backup.producerPending&&!backup.published&&!backup.atomicCopyQuarantined&&
                    !backup.atomicFenceComplete&&backup.frameId==reserve.frame&&backup.pendingFrameId==reserve.frame&&
                    backup.atomicPresentEpoch==reserve.epoch&&backup.atomicTransportGeneration==reserve.generation&&
                    backup.atomicBoundary==reserve.boundary&&backup.atomicRasterSerial==reserve.rasterSerial&&
                    !backup.nativeVehicle.Same(backup.nativeVehicle)&&backup.leftSurface&&backup.rightSurface&&
                    backup.leftHandle&&backup.rightHandle&&backup.fence;
            };
            if(!primary||!pose||pose!=primary.stereo.poseSequence)return false;
            if(primary.nativeVehicle.Same(primary.nativeVehicle)&&!reserveCurrent())return false;
            if(publish(primary))return true;
            if(!reserveCurrent())return false;
            // The backup was never exposed and cannot require a consumer ACK.
            ActiveDirectTransportSlot=reserve.index;
            if(!publish(reserve))return false;
            R7ReportNativePair(primary.nativeVehicle,"STOCK_RESERVE_SHARED_FRAME_PUBLISHED",S_OK);
            return true;
        }

        void R7RetireDirectResetFrameIdentity()
        {
            // Do not reuse the pre-reset pose or certify a frame spanning reset.
            // Ex can retain D3D state: do not invent a fresh viewport/depth proof.
            if(++PresentEpoch==0)PresentEpoch=1;
            QuestNativePairLatch={};
            LastMainDepthClearStamp.Invalidate();
            LastMainDepthClearZ=1.0f;
            LastMainDepthClearStencil=0;
            LastMainDepthClearDesc={};
            LastBeginSceneCountAtPresent=OutRunVRRenderer::GetBeginSceneCallCount();
            InvalidateTrackedRenderStates();
            FrameHadDuplicatedDraw=false;
            FrameHadWorldStereo=false;
            FrameRightDrawFailed=false;
            FrameStereoPoseSequence=0;
            FrameStereoMetadata={};
            FramePoseMismatchLogged=false;
            PoisonFrame(OutRunVR::StereoFailureResourceUnavailable);
            PublishStereoState(OutRunVR::StereoDisabled,false,0,0);
            PublishRenderFrame(OutRunVR::StereoDisabled,0,0,0,
                OutRunVR::StereoFailureResourceUnavailable,nullptr);
        }

		struct ScreenVertex{float x,y,z,rhw;float u,v;};
		bool DrawTextureHalf(IDirect3DDevice9* device,IDirect3DTexture9* texture,bool right){if(!texture||!BackBufferDesc.Width||!BackBufferDesc.Height)return false;const float x0=right?static_cast<float>(BackBufferDesc.Width/2):0.0f;const float x1=right?static_cast<float>(BackBufferDesc.Width):static_cast<float>(BackBufferDesc.Width/2);const float y0=0.0f,y1=static_cast<float>(BackBufferDesc.Height);const ScreenVertex vertices[4]={{x0-0.5f,y0-0.5f,0.0f,1.0f,0.0f,0.0f},{x1-0.5f,y0-0.5f,0.0f,1.0f,1.0f,0.0f},{x0-0.5f,y1-0.5f,0.0f,1.0f,0.0f,1.0f},{x1-0.5f,y1-0.5f,0.0f,1.0f,1.0f,1.0f}};if(FAILED(device->SetTexture(0,texture)))return false;return SUCCEEDED(device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,vertices,static_cast<UINT>(sizeof(ScreenVertex))));}
		bool ComposeSbs(IDirect3DDevice9* device)
		{
			if(!StereoResourcesReady||!BackBuffer||!RightEyeSurface||!LeftResolveSurface||!RightResolveSurface)return false;
			if(FAILED(device->StretchRect(BackBuffer,nullptr,LeftResolveSurface,nullptr,D3DTEXF_NONE))||FAILED(device->StretchRect(RightEyeSurface,nullptr,RightResolveSurface,nullptr,D3DTEXF_NONE)))return false;
			IDirect3DStateBlock9*stateBlock=nullptr;
			if(FAILED(device->CreateStateBlock(D3DSBT_ALL,&stateBlock))||!stateBlock){if(stateBlock)stateBlock->Release();return false;}
			IDirect3DSurface9*savedRt=nullptr,*savedDepth=nullptr;D3DVIEWPORT9 savedViewport{};
			const HRESULT rtHr=device->GetRenderTarget(0,&savedRt),depthHr=device->GetDepthStencilSurface(&savedDepth),viewportHr=device->GetViewport(&savedViewport);
			const bool depthOk=SUCCEEDED(depthHr)||depthHr==D3DERR_NOTFOUND;
			if(FAILED(rtHr)||!savedRt||!depthOk||FAILED(viewportHr)){if(savedRt)savedRt->Release();if(savedDepth)savedDepth->Release();stateBlock->Release();return false;}
			bool success=false,beganScene=false;
			{InternalPassScope guard;if(SUCCEEDED(SetRenderTargetHook.stdcall<HRESULT>(device,0u,BackBuffer))&&SUCCEEDED(SetDepthStencilSurfaceHook.stdcall<HRESULT>(device,static_cast<IDirect3DSurface9*>(nullptr)))&&SUCCEEDED(device->BeginScene())){beganScene=true;bool setupOk=true;
				// Preserve every state submission, but do not publish stereo if any
				// setup HRESULT fails: the original SBS pixels are not proven (01511).
				setupOk = SUCCEEDED(device->SetVertexShader(nullptr)) && setupOk;
				setupOk = SUCCEEDED(device->SetPixelShader(nullptr)) && setupOk;
				setupOk = SUCCEEDED(device->SetFVF(D3DFVF_XYZRHW|D3DFVF_TEX1)) && setupOk;
				setupOk = SUCCEEDED(device->SetRenderState(D3DRS_ZENABLE,FALSE)) && setupOk;
				setupOk = SUCCEEDED(device->SetRenderState(D3DRS_ZWRITEENABLE,FALSE)) && setupOk;
				setupOk = SUCCEEDED(device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE)) && setupOk;
				setupOk = SUCCEEDED(device->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE)) && setupOk;
				setupOk = SUCCEEDED(device->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE)) && setupOk;
				setupOk = SUCCEEDED(device->SetRenderState(D3DRS_LIGHTING,FALSE)) && setupOk;
				setupOk = SUCCEEDED(device->SetRenderState(D3DRS_FOGENABLE,FALSE)) && setupOk;
				setupOk = SUCCEEDED(device->SetRenderState(D3DRS_STENCILENABLE,FALSE)) && setupOk;
				setupOk = SUCCEEDED(device->SetRenderState(D3DRS_SCISSORTESTENABLE,FALSE)) && setupOk;
				setupOk = SUCCEEDED(device->SetRenderState(D3DRS_SRGBWRITEENABLE,FALSE)) && setupOk;
				setupOk = SUCCEEDED(device->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1)) && setupOk;
				setupOk = SUCCEEDED(device->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_TEXTURE)) && setupOk;
				setupOk = SUCCEEDED(device->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1)) && setupOk;
				setupOk = SUCCEEDED(device->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_TEXTURE)) && setupOk;
				setupOk = SUCCEEDED(device->SetTextureStageState(0,D3DTSS_TEXCOORDINDEX,0)) && setupOk;
				setupOk = SUCCEEDED(device->SetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE)) && setupOk;
				setupOk = SUCCEEDED(device->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE)) && setupOk;
				setupOk = SUCCEEDED(device->SetSamplerState(0,D3DSAMP_MINFILTER,D3DTEXF_LINEAR)) && setupOk;
				setupOk = SUCCEEDED(device->SetSamplerState(0,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR)) && setupOk;
				setupOk = SUCCEEDED(device->SetSamplerState(0,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP)) && setupOk;
				setupOk = SUCCEEDED(device->SetSamplerState(0,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP)) && setupOk;
				setupOk = SUCCEEDED(device->SetSamplerState(0,D3DSAMP_SRGBTEXTURE,FALSE)) && setupOk;;D3DVIEWPORT9 full{0,0,BackBufferDesc.Width,BackBufferDesc.Height,0.0f,1.0f};const bool stateOk=setupOk&&SUCCEEDED(device->SetViewport(&full))&&SUCCEEDED(device->Clear(0,nullptr,D3DCLEAR_TARGET,D3DCOLOR_XRGB(0,0,0),1.0f,0));const bool leftOk=stateOk&&DrawTextureHalf(device,LeftResolveTexture,false);const bool rightOk=leftOk&&DrawTextureHalf(device,RightResolveTexture,true);device->SetTexture(0,nullptr);const HRESULT endHr=device->EndScene();beganScene=false;success=leftOk&&rightOk&&SUCCEEDED(endHr);}if(beganScene)device->EndScene();}
			const HRESULT applyHr=stateBlock->Apply();stateBlock->Release();bool restoreOk=SUCCEEDED(applyHr);
			if(FAILED(SetRenderTargetHook.stdcall<HRESULT>(device,0u,savedRt)))restoreOk=false;
			if(FAILED(SetDepthStencilSurfaceHook.stdcall<HRESULT>(device,savedDepth)))restoreOk=false;
			if(FAILED(device->SetViewport(&savedViewport)))restoreOk=false;
			savedRt->Release();if(savedDepth)savedDepth->Release();
			if(!restoreOk)NoteRestoreFailure("SBS composition state restore");
			return success&&restoreOk;
		}

		bool PrepareDuplicatedDraw(IDirect3DDevice9* device,DrawStereoState& draw,
			bool& bootstrapRestoreFailed)
		{
			bootstrapRestoreFailed=false;
			if(InternalStereoPass||!StereoWanted()||!TargetIsBackBuffer())return false;
            if(OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire)){PoisonFrame(OutRunVR::StereoFailureOcclusionQueryActive);++OcclusionStereoRejects;
            if(!FirstOcclusionTrackingUnavailableLogged){FirstOcclusionTrackingUnavailableLogged=true;spdlog::error("VR stereo: occlusion-query Issue tracking unavailable; stereo duplication fails closed to single-execution mono until tracking recovers");}return false;}
            if(AnyAuxRenderTargetActive()){PoisonFrame(OutRunVR::StereoFailureMrtActive);++MrtRejectedDraws;
            if(!FirstMrtRejectLogged){FirstMrtRejectLogged=true;spdlog::info("VR stereo: auxiliary MRT active; current Present is marked incomplete");}return false;}
            if(ActiveOcclusionQueries.load(std::memory_order_acquire)>0){++OcclusionStereoRejects;
            if(!FirstOcclusionRejectLogged){FirstOcclusionRejectLogged=true;spdlog::info("VR stereo: active D3D9 occlusion query kept single-eye; query result is shared without invalidating the stereo Present");}return false;}
            const auto frame=R7EyeStateFrame();
            const bool resourcesReady=EnsureStereoResources(device,&bootstrapRestoreFailed);
            if(R7EyeStateFrame()!=frame){bootstrapRestoreFailed=true;return false;}
            if(!resourcesReady){
                if(!bootstrapRestoreFailed)PoisonFrame(OutRunVR::StereoFailureResourceUnavailable);
                return false;
            }
            // Initial allocation legitimately changes the candidate generation.
            // Once resources are ready, the entire preflight must use one owner.
            const auto generation=R7EyeStateGeneration();
            auto current=[&](){return R7EyeStateGeneration()==generation&&R7EyeStateFrame()==frame;};
            auto retired=[&](){
                bootstrapRestoreFailed=true;
                if(R7EyeStateFrame()!=frame)return false;
                ExternalAtomicReplayEpoch=0;
                RightDepthSynchronized=false;RightStencilSynchronized=false;
                LastMainDepthClearStamp.Invalidate();
                NoteRestoreFailure("R7 draw preparation retired");
                return false;
            };
            if(TrackedDepthStencil&&(!RightDepthSynchronized||!RightStencilSynchronized)){
                TryBootstrapRightDepthFromRecentClear(device,&bootstrapRestoreFailed);
                if(bootstrapRestoreFailed)return false;
                if(!current())return retired();
            }
            if(TrackedDepthStencil&&!RightDepthSynchronized){
                const bool depthTest=DepthTestActive(device);
                if(!current())return retired();
                if(depthTest){PoisonFrame(OutRunVR::StereoFailureDepthUnsynchronized);return false;}
            }
            if(TrackedDepthStencil&&!RightStencilSynchronized){
                const bool stencilTest=StencilTestActive(device);
                if(!current())return retired();
                if(stencilTest){PoisonFrame(OutRunVR::StereoFailureStencilUnsynchronized);return false;}
            }
            OutRunVRRenderer::LatchedStereoFrame stereo{};
            const bool latched=OutRunVRRenderer::GetLatchedStereoFrame(stereo);
            if(!current())return retired();
            if(!latched){PoisonFrame(OutRunVR::StereoFailureMissingLatchedPose);return false;}
            draw.stereoFrame=stereo;
            const EyeBuildResult classification=BuildEyeConstants(device,stereo,draw);
            if(!current())return retired();
            if(classification==EyeBuildResult::FatalError){++WorldClassificationFailures;PoisonFrame(OutRunVR::StereoFailureWorldClassificationFailed);
            if(!FirstClassificationFailureLogged){FirstClassificationFailureLogged=true;spdlog::warn("VR stereo: verified world draw could not be classified/transformed safely; frame forced to mono fallback");}return false;}return true;
		}

		struct R7VisualTraceContext
		{
			OutRunVR::GameSemantic::PhysicalDrawCommand command{};
			OutRunVR::GameSemantic::LensOriginalCallReceipt lensInline{};
			OutRunVR::GameSemantic::LensDeferredPhysicalReceipt lensDeferred{};
			OutRunVR::GameSemantic::LensOpaqueFlushReceipt lensOpaque{};
			OutRunVR::GameSemantic::LensOpaquePmtEntryReceipt lensPmt{};
			const char* family="OTHER";
			bool enabled=false;
			bool lens=false;
		};

		const char* R7VisualTraceFamily(
			OutRunVR::GameSemantic::ProducerToken producer) noexcept
		{
			using OutRunVR::GameSemantic::ProducerToken;
			switch(producer)
			{
			case ProducerToken::StageExtensionTime:return "PLUS_TIME";
			case ProducerToken::ResultProgress:return "GOAL_PERCENT";
			case ProducerToken::ResultTextB9200:return "GOAL_TEXT";
			case ProducerToken::GoalTime020:
			case ProducerToken::GoalTime150:return "GOAL_TIME";
			case ProducerToken::OutRunStagePrintf:return "GOAL_STAGE_PRINTF";
			default:return "RESULT_OTHER";
			}
		}

		R7VisualTraceContext R7CaptureVisualTrace() noexcept
		{
			using namespace OutRunVR::GameSemantic;
			R7VisualTraceContext trace{};
			trace.command=CapturePhysicalDrawCommand();
			trace.lensInline=CurrentLensOriginalCall;
			trace.lensDeferred=CurrentLensDeferredPhysical;
			trace.lensOpaque=CurrentLensOpaqueFlush;
			trace.lensPmt=CurrentLensOpaquePmtEntry;
			trace.lens=
				trace.command.producer==ProducerToken::LensFlareCentre||
				trace.lensPmt.serial!=0||
				trace.lensOpaque.serial!=0||
				trace.lensInline.sourceSerial!=0||
				trace.lensDeferred.sourceSerial!=0||
				trace.command.scope==RenderScope::ProjectedScreenEffect2D||
				trace.command.scope==RenderScope::SceneEffect;
			trace.family=trace.lens?"LENS":R7VisualTraceFamily(trace.command.producer);
			trace.enabled=Settings::VRTelemetry&&
				(trace.lens||trace.command.IsExactFiniteResultHud());
			return trace;
		}

		void R7TraceVisualEyes(
			const R7VisualTraceContext& trace,const char* route,
			bool prepared,bool worldStereo,bool fixedFunctionWorld,
			std::uint32_t poseSequence,bool leftAttempted,HRESULT leftHr,
			bool rightAttempted,HRESULT rightHr,
			OutRunVR::StereoFailureReason rightFailure,bool restoreOk,
			OutRunVR::StereoFailureReason failureBefore,
			OutRunVR::StereoFailureReason failureAfter) noexcept
		{
			if(!trace.enabled)return;
			const bool exactPmtEntry=trace.lensPmt.serial!=0;
			const bool inlineLinked=trace.lensInline.sourceSerial!=0;
			const bool deferredCandidate=!inlineLinked&&
				trace.lensDeferred.sourceSerial!=0;
			LARGE_INTEGER qpc{};QueryPerformanceCounter(&qpc);
			const auto receiptSerial=R7VisualReceiptSerial.fetch_add(
				1,std::memory_order_relaxed)+1;
			spdlog::info(
				"VR TRACE R7 VISUAL EYES FULL: qpc={} r7Serial={} family={} route={} "
				"producer={} scope={} queued={} node=0x{:X} epoch={} prepared={} "
				"worldStereo={} fixedFunctionWorld={} pose={} "
				"leftAttempted={} left=0x{:08X} rightAttempted={} right=0x{:08X} "
				"rightFailure={} restore={} failureBefore={} failureAfter={} "
				"frameIncomplete={} rightFailed={} sourceCallSerial={} sequence={} "
				"sourceObj=0x{:06X} sourceSite={} ordinal={} windowAnchorSerial={} "
				"windowAnchorSequence={} windowAnchorObj=0x{:06X} "
				"windowAnchorOrdinal={} sourceAuthority={} opaqueFlushSerial={} "
				"opaqueFlushOrigin={} opaquePatchCount={} opaquePatchHash=0x{:016X} "
				"pmtEntrySerial={} pmtObjectId=0x{:06X} pmtObject=0x{:X} "
				"pmtNode=0x{:X} pmtMesh=0x{:X} pmtPass={} pmtFlags=0x{:08X} "
				"opaquePmtIdentity={}",
				qpc.QuadPart,receiptSerial,trace.family,
				route?route:"UNKNOWN",
				OutRunVR::GameSemantic::Name(trace.command.producer),
				OutRunVR::GameSemantic::Name(trace.command.scope),
				trace.command.queued?1:0,
				reinterpret_cast<std::uintptr_t>(trace.command.queueNode),
				trace.command.queueEpoch,prepared?1:0,worldStereo?1:0,
				fixedFunctionWorld?1:0,poseSequence,
				leftAttempted?1:0,static_cast<unsigned>(leftHr),
				rightAttempted?1:0,static_cast<unsigned>(rightHr),
				static_cast<unsigned>(rightFailure),restoreOk?1:0,
				static_cast<unsigned>(failureBefore),
				static_cast<unsigned>(failureAfter),
				FrameStereoIncomplete?1:0,FrameRightDrawFailed?1:0,
				inlineLinked?trace.lensInline.sourceSerial:0,
				inlineLinked?trace.lensInline.lastC993Sequence:
					(deferredCandidate?trace.lensDeferred.sequence:0),
				inlineLinked?trace.lensInline.objectId:
					(deferredCandidate?trace.lensDeferred.objectId:0),
				inlineLinked?static_cast<unsigned>(trace.lensInline.callsite):0,
				inlineLinked?static_cast<unsigned>(trace.lensInline.ordinal):0,
				deferredCandidate?trace.lensDeferred.sourceSerial:0,
				deferredCandidate?trace.lensDeferred.sequence:0,
				deferredCandidate?trace.lensDeferred.objectId:0,
				deferredCandidate?
					static_cast<unsigned>(trace.lensDeferred.ordinal):0,
				trace.lens?
					(exactPmtEntry?"EXACT_RETAIL_405890_404700_PMT_ENTRY":
						(inlineLinked?"INLINE_CALL_STACK_ONLY":
							(deferredCandidate?"DEFERRED_WINDOW_CANDIDATE":
								"UNOWNED_PHYSICAL"))):
					"EXACT_RESULT_PRODUCER",
				trace.lensOpaque.serial,
				OutRunVR::GameSemantic::Name(trace.lensOpaque.origin),
				trace.lensOpaque.patchCount,
				static_cast<unsigned long long>(
					trace.lensOpaque.patchLedgerHash),
				trace.lensPmt.serial,trace.lensPmt.objectId,
				trace.lensPmt.object,trace.lensPmt.node,
				trace.lensPmt.mesh,trace.lensPmt.pass,trace.lensPmt.flags,
				trace.lensPmt.serial!=0?"EXACT_405890_404700_ENTRY":
					(trace.lens?"UNVERIFIED":"NOT_APPLICABLE"));
		}

		template <typename DrawCall>
		HRESULT ExecuteStereoDraw(IDirect3DDevice9* device,DrawCall&& drawCall,bool candidateVb=false,
            bool up=false,bool indexedUp=false)
		{
            if(R7RetirePendingRawSceneDepth(device))return drawCall();
			const auto visualTrace=R7CaptureVisualTrace();
			const auto failureAtEntry=FrameFailureReason;
			if(!StereoBaseCallbacksArmed.load(std::memory_order_acquire)||!IsGameDevice(device))
			{
                if(OutRunVR::DinoSidecar::ActiveExternalStereoMesh) {
                    OutRunVR::DinoSidecar::ProveExternalNoPhysicalDraw();
                    return E_FAIL;
                }
				RevokeDepthClearReplayBeforeLeftDraw(device);
				const HRESULT hr=drawCall();
				R7TraceVisualEyes(visualTrace,"BASE_BYPASS_SINGLE",false,false,false,0,
					true,hr,false,E_PENDING,OutRunVR::StereoFailureNone,true,
					failureAtEntry,FrameFailureReason);
				return hr;
			}
            HRESULT nativeDepthResult=E_FAIL;
            if(candidateVb&&R7TryNormalIndependentDepthDraw(device,drawCall,nativeDepthResult))return nativeDepthResult;
			if(StereoWanted()&&!TargetIsBackBuffer())
			{
                if(OutRunVR::DinoSidecar::ActiveExternalStereoMesh) {
                    OutRunVR::DinoSidecar::ProveExternalNoPhysicalDraw();
                    return E_FAIL;
                }
				if(CurrentDrawMatchesVerifiedWorld(device))
				{
					++OffscreenVerifiedWorldDraws;
					if(!FirstOffscreenWorldLogged)
					{
						FirstOffscreenWorldLogged=true;
						D3DSURFACE_DESC rtDesc{},depthDesc{};
						const bool rtOk=TrackedRenderTarget&&SUCCEEDED(TrackedRenderTarget->GetDesc(&rtDesc));
						const bool depthOk=TrackedDepthStencil&&SUCCEEDED(TrackedDepthStencil->GetDesc(&depthDesc));
						spdlog::info("VR stereo: verified auxiliary/offscreen world pass kept mono; stereo backbuffer remains eligible. rt={}x{} fmt={} msaa={} depthFmt={} depthMsaa={}",rtOk?rtDesc.Width:0u,rtOk?rtDesc.Height:0u,rtOk?static_cast<int>(rtDesc.Format):-1,rtOk?static_cast<int>(rtDesc.MultiSampleType):-1,depthOk?static_cast<int>(depthDesc.Format):-1,depthOk?static_cast<int>(depthDesc.MultiSampleType):-1);
					}
				}
                HRESULT hr=E_FAIL;bool auxDirty=false;
                if(!candidateVb||!R7TrySceneAuxiliaryRaster(device,drawCall,false,hr,auxDirty,0,false,up,indexedUp))
                    hr=R7ExecuteAuxiliaryRaster(device,drawCall,false);
                if(auxDirty)NoteRestoreFailure("R7 auxiliary scene raster restore");
				R7TraceVisualEyes(visualTrace,"OFFSCREEN_SINGLE",false,false,false,0,
					true,hr,false,E_PENDING,OutRunVR::StereoFailureNone,true,
					failureAtEntry,FrameFailureReason);
				return hr;
			}

			// EXT16-007 fail-closed until the WHOLE vehicle can be staged in
			// isolated L/R color+depth and committed as one pair. R7 currently
			// writes LEFT live before RIGHT; neither HRESULT nor a late stereo
			// receipt can undo LEFT pixels if RIGHT subsequently fails.
			// Reject before the FIRST external DIP so the original 49F3E0
			// callback can draw the complete stock car in this same frame.
			if(OutRunVR::DinoSidecar::ActiveExternalStereoMesh &&
			   !OutRunVR::DinoSidecar::MaySubmitExternalCarLiveEye()) {
				OutRunVR::DinoSidecar::ProveExternalNoPhysicalDraw();
				return E_FAIL;
			}
			DrawStereoState draw{};
			bool bootstrapRestoreFailed=false;
			const auto drawFrame=R7EyeStateFrame();
            const auto drawWriter=OutRunVR::InternalWvp::Serial();
            const bool prepared=PrepareDuplicatedDraw(device,draw,bootstrapRestoreFailed);
            if(R7EyeStateFrame()!=drawFrame)return E_FAIL;
            // One owner from prepared state through fallback or both physical eyes.
            const auto leftGeneration=ExternalAtomicCandidates.generation;
            auto writerCurrent=[&](){return OutRunVR::InternalWvp::Serial()==drawWriter;};
            auto leftCurrent=[&](){return ExternalAtomicCandidates.generation==leftGeneration&&R7EyeStateFrame()==drawFrame&&writerCurrent();};
            auto retiredLeft=[&](){
                // Do not poison an explicitly newer frame or reseeded pair.
                if(PresentEpoch!=drawFrame.first||(R7EyeStateFrame()!=drawFrame&&ExternalAtomicReplayEpoch==PresentEpoch))return E_FAIL;
                ExternalAtomicReplayEpoch=0;
                RightDepthSynchronized=false;RightStencilSynchronized=false;
                LastMainDepthClearStamp.Invalidate();
                NoteRestoreFailure("R7 left-eye owner retired");
                OutRunVR::DinoSidecar::RecordExternalPreRasterRollback(false);
                return E_FAIL;
            };
			if(!prepared)
			{
				if(bootstrapRestoreFailed){
					OutRunVR::DinoSidecar::RecordExternalPreRasterRollback(false);
					return E_FAIL; // no raw LEFT fallback on an unproven target
				}
                // A failed PBR classification is NOT permission for a mono
                // fallback DIP; no pixels have been submitted yet.
                if(OutRunVR::DinoSidecar::ActiveExternalStereoMesh) {
                    OutRunVR::DinoSidecar::ProveExternalNoPhysicalDraw();
                    return E_FAIL;
                }
				if(StereoWanted()&&TargetIsBackBuffer())
					InvalidateRightDepthStencilIfLeftMayWrite(device);
                if(!leftCurrent())return retiredLeft();
				RevokeDepthClearReplayBeforeLeftDraw(device);
                if(!leftCurrent())return retiredLeft();
				const HRESULT hr=drawCall();
                if(!leftCurrent()){retiredLeft();return hr;}
				R7TraceVisualEyes(visualTrace,"PREPARE_REJECT_SINGLE",false,false,false,0,
					true,hr,false,E_PENDING,OutRunVR::StereoFailureNone,true,
					failureAtEntry,FrameFailureReason);
				return hr;
			}

            // The fixed-function diagnostic also needs an actual stereo
            // world owner. Never silently submit a mono external mesh.
            if(OutRunVR::DinoSidecar::ActiveExternalStereoMesh &&
               (!draw.worldStereo || !draw.fixedFunctionWorld)) {
                OutRunVR::DinoSidecar::ProveExternalNoPhysicalDraw();
                return E_FAIL;
            }
			// A programmable PBR DIP must have a proven world eye-pair.
            // Classification as NonWorld is not an acceptable mono draw.
            if(OutRunVR::DinoSidecar::ActiveExternalPbrStereo &&
               !draw.externalPbrWorld) {
                OutRunVR::DinoSidecar::ProveExternalNoPhysicalDraw();
                return E_FAIL;
            }
			D3DVIEWPORT9 savedViewport{};
            const HRESULT viewportHr=device->GetViewport(&savedViewport);
            if(!leftCurrent())return retiredLeft();
			if(FAILED(viewportHr))
			{
				InvalidateRightDepthStencilIfLeftMayWrite(device);
				PoisonFrame(OutRunVR::StereoFailureViewportUnavailable);
                if(OutRunVR::DinoSidecar::ActiveExternalStereoMesh) {
                    OutRunVR::DinoSidecar::ProveExternalNoPhysicalDraw();
                    return E_FAIL;
                }
				RevokeDepthClearReplayBeforeLeftDraw(device);
				if(!leftCurrent())return retiredLeft();
				const HRESULT hr=drawCall();
                if(!leftCurrent()){retiredLeft();return hr;}
				R7TraceVisualEyes(visualTrace,"VIEWPORT_REJECT_SINGLE",true,
					draw.worldStereo,draw.fixedFunctionWorld,draw.poseSequence,
					true,hr,false,E_PENDING,OutRunVR::StereoFailureNone,true,
					failureAtEntry,FrameFailureReason);
				return hr;
			}
			if(draw.worldStereo)
			{
				bool leftEyeOk=false;
				{
					InternalPassScope guard;
					leftEyeOk=draw.externalPbrWorld ?
                        SetExternalPbrEyeConstants(device,draw,0) :
                        (draw.fixedFunctionWorld ?
                        SetFixedFunctionEyeTransforms(device,draw,0) :
                        SetWvpOneRegisterAtATime(device,draw.eyeConstants[0]));
				}
                if(!leftCurrent())return retiredLeft();
				if(!leftEyeOk)
				{
					bool rolledBack=false;
					{
						InternalPassScope guard;
						rolledBack=draw.externalPbrWorld ?
                            RestoreExternalPbrConstants(device,draw) :
                            (draw.fixedFunctionWorld ?
                            RestoreFixedFunctionTransforms(device,draw) :
                            RestoreWvpOneRegisterAtATime(device,draw.originalConstants));
					}
                    if(!leftCurrent())return retiredLeft();
					InvalidateRightDepthStencilIfLeftMayWrite(device);
                    if(!leftCurrent())return retiredLeft();
					PoisonFrame(OutRunVR::StereoFailureLeftWvpUploadFailed);
					if(!rolledBack)
						NoteRestoreFailure(draw.fixedFunctionWorld?
							"left-eye fixed-function rollback":"left-eye c64 rollback");
					if(OutRunVR::DinoSidecar::ActiveExternalStereoMesh) {
                        // Partial GPU constant upload requires rollback proof.
                        OutRunVR::DinoSidecar::RecordExternalPreRasterRollback(rolledBack);
                        return E_FAIL;
                    }
					RevokeDepthClearReplayBeforeLeftDraw(device);
                    if(!leftCurrent())return retiredLeft();
					const HRESULT hr=drawCall();
                    if(!leftCurrent()){retiredLeft();return hr;}
                    // Partial LEFT-eye transform upload can fail during
                    // original transform rollback. An absent pair report
                    // would otherwise misclassify this as a safe soft retry.
                    OutRunVR::DinoSidecar::RecordExternalStereoMeshPair(
                        SUCCEEDED(hr),false,rolledBack,draw.poseSequence,
                        false,false,!rolledBack);
					R7TraceVisualEyes(visualTrace,"LEFT_WVP_REJECT_SINGLE",true,
						draw.worldStereo,draw.fixedFunctionWorld,draw.poseSequence,
						true,hr,false,E_PENDING,OutRunVR::StereoFailureNone,rolledBack,
						failureAtEntry,FrameFailureReason);
					return hr;
				}
			}
            // Candidate replay only on the regular two-eye physical path. All
            // fallback draws above use the invalidating raw boundary.
            const bool mirrorCandidate=candidateVb && !InternalStereoPass &&
                !FrameStereoIncomplete && !FrameRightDrawFailed &&
                !OutRunVR::DinoSidecar::ActiveExternalStereoMesh &&
                ExternalAtomicReplayEpoch==PresentEpoch;
            // Only opt-in native replay adds a scissor ownership obligation.
            // Preserve the exact LEFT clip across RT switches and restore.
            RECT nativeScissor{};
            const bool nativeClipRequired=mirrorCandidate&&
                OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay;
            bool nativeClipKnown=false;
            if(!R7CaptureNativeEyeClip(device,nativeClipRequired,savedViewport,nativeScissor,
                nativeClipKnown,leftGeneration,drawFrame)||!leftCurrent()){
                if(leftCurrent()){
                    ExternalAtomicReplayEpoch=0;
                    RightDepthSynchronized=false;RightStencilSynchronized=false;
                    LastMainDepthClearStamp.Invalidate();
                    NoteRestoreFailure("native LEFT raster capture");
                    if(draw.worldStereo){
                        InternalPassScope guard;
                        if(draw.externalPbrWorld)RestoreExternalPbrConstants(device,draw);
                        else if(draw.fixedFunctionWorld)RestoreFixedFunctionTransforms(device,draw);
                        else RestoreWvpOneRegisterAtATime(device,draw.originalConstants);
                    }
                    return E_FAIL;
                }
                return retiredLeft();
            }
            const RECT* nativeClip=nativeClipKnown?&nativeScissor:nullptr;
            RevokeDepthClearReplayBeforeLeftDraw(device,mirrorCandidate);
            if(!leftCurrent())return retiredLeft();
            R7NativeOmissionTicket leftOmission{};
            R7NativeStockSamplerIdentity leftStockIdentity;
            if(mirrorCandidate){
                auto replay=R7ReplayInactiveDraw(device,0,TrackedRenderTarget,
                    TrackedDepthStencil,drawCall,up,indexedUp,true,&leftOmission,&leftStockIdentity);
                if(!leftCurrent())return retiredLeft();
                if(replay!=R7CandidateSeedResult::DirtyRestore&&
                    !R7VerifyStockSamplerBoundary(leftStockIdentity,device,TrackedRenderTarget,
                        TrackedDepthStencil,savedViewport,leftGeneration,nativeClip,&leftOmission)){
                    if(leftCurrent())ExternalAtomicReplayEpoch=0;
                    replay=R7CandidateSeedResult::DirtyRestore;
                }
                if(!leftCurrent())return retiredLeft();
                if(replay==R7CandidateSeedResult::DirtyRestore){
                    R7CompleteNativeStockOmission(leftOmission,0,E_FAIL);
                    if(draw.worldStereo){
                        InternalPassScope guard;
                        if(draw.externalPbrWorld)RestoreExternalPbrConstants(device,draw);
                        else if(draw.fixedFunctionWorld)RestoreFixedFunctionTransforms(device,draw);
                        else RestoreWvpOneRegisterAtATime(device,draw.originalConstants);
                    }
                    if(!leftCurrent())return retiredLeft();
                    RightDepthSynchronized=false;RightStencilSynchronized=false;
                    LastMainDepthClearStamp.Invalidate();
                    NoteRestoreFailure("external inactive left replay");
                    return E_FAIL;
                }
            }
            if(!leftCurrent())return retiredLeft();
			const HRESULT leftHr=drawCall();
            leftStockIdentity.Finish();
            if(!leftCurrent()){retiredLeft();return leftHr;}
            const bool leftStockVerified=!leftOmission.owner||
                (SUCCEEDED(leftHr)&&leftCurrent()&&ExternalAtomicReplayEpoch==PresentEpoch&&
                    R7VerifyNativeDrawStock(leftOmission,device,TrackedRenderTarget,TrackedDepthStencil,
                        savedViewport,leftGeneration,nativeClip));
            if(!leftCurrent()){retiredLeft();return leftHr;}
            R7CompleteNativeStockOmission(leftOmission,0,leftStockVerified?leftHr:E_FAIL);
            if(!leftCurrent()){retiredLeft();return leftHr;}
			if(FAILED(leftHr))
			{
                ExternalAtomicReplayEpoch=0;
				InvalidateRightDepthStencilIfLeftMayWrite(device);
                if(!leftCurrent()){retiredLeft();return leftHr;}
				PoisonFrame(OutRunVR::StereoFailureLeftDrawFailed);
				bool restored=true;
				if(draw.worldStereo)
				{
					restored=false;
					{
						InternalPassScope guard;
						restored=draw.externalPbrWorld ?
                            RestoreExternalPbrConstants(device,draw) :
                            (draw.fixedFunctionWorld ?
                            RestoreFixedFunctionTransforms(device,draw) :
                            RestoreWvpOneRegisterAtATime(device,draw.originalConstants));
					}
                    if(!leftCurrent()){retiredLeft();return leftHr;}
					if(!restored)
						NoteRestoreFailure(draw.fixedFunctionWorld?
							"left draw fixed-function transforms":"left draw c64");
				}
                OutRunVR::DinoSidecar::RecordExternalStereoMeshPair(
                    false,false,restored,draw.poseSequence,false,false,!restored);
				R7TraceVisualEyes(visualTrace,"LEFT_DRAW_FAILURE",true,
					draw.worldStereo,draw.fixedFunctionWorld,draw.poseSequence,
					true,leftHr,false,E_PENDING,OutRunVR::StereoFailureNone,restored,
					failureAtEntry,FrameFailureReason);
				return leftHr;
			}
			const auto rightGeneration=leftGeneration;
            auto rightCurrent=[&](){return ExternalAtomicCandidates.generation==rightGeneration&&R7EyeStateFrame()==drawFrame;};
            IDirect3DSurface9*savedRt=TrackedRenderTarget,*savedDepth=TrackedDepthStencil;
			HRESULT rightHr=D3D_OK;
			OutRunVR::StereoFailureReason rightFailure=OutRunVR::StereoFailureRightStateFailed;
			bool restoreOk=true;
			bool rightDrawAttempted=false;
			{
				InternalPassScope guard;
				rightHr=SetRenderTargetHook.stdcall<HRESULT>(device,0u,RightEyeSurface);
				if(SUCCEEDED(rightHr)&&rightCurrent()){
                    if(savedDepth)
					    rightHr=SetDepthStencilSurfaceHook.stdcall<HRESULT>(device,RightEyeDepth);
                    else rightHr=SetDepthStencilSurfaceHook.stdcall<HRESULT>(device,nullptr);
                }
				if(SUCCEEDED(rightHr)&&rightCurrent())
					rightHr=device->SetViewport(&savedViewport);
                if(!rightCurrent()||!writerCurrent())rightHr=E_FAIL;
				if(SUCCEEDED(rightHr)&&draw.worldStereo)
				{
					const bool eyeOk=draw.externalPbrWorld ?
                        SetExternalPbrEyeConstants(device,draw,1) :
                        (draw.fixedFunctionWorld ?
                        SetFixedFunctionEyeTransforms(device,draw,1) :
                        SetWvpOneRegisterAtATime(device,draw.eyeConstants[1]));
					if(!eyeOk)
					{
						rightFailure=OutRunVR::StereoFailureRightWvpUploadFailed;
						rightHr=E_FAIL;
					}
				}
                if(SUCCEEDED(rightHr)&&nativeClip&&
                    !R7ApplyNativeEyeClip(device,true,*nativeClip,RightEyeSurface,R7EffectiveRightEyeDepth(),
                        savedViewport,rightGeneration,drawFrame))
                    rightHr=E_FAIL;
                if(!rightCurrent()||!writerCurrent())rightHr=E_FAIL;
                R7NativeOmissionTicket rightOmission{};
                R7NativeStockSamplerIdentity rightStockIdentity;
                const bool rightMirror=mirrorCandidate&&ExternalAtomicReplayEpoch==PresentEpoch;
                if(SUCCEEDED(rightHr)&&rightMirror){
                    auto replay=R7ReplayInactiveDraw(device,1,RightEyeSurface,R7EffectiveRightEyeDepth(),
                        drawCall,up,indexedUp,true,&rightOmission,&rightStockIdentity);
                    if(!rightCurrent()){retiredLeft();return leftHr;}
                    if(replay!=R7CandidateSeedResult::DirtyRestore&&
                        !R7VerifyStockSamplerBoundary(rightStockIdentity,device,RightEyeSurface,
                            R7EffectiveRightEyeDepth(),savedViewport,rightGeneration,nativeClip,&rightOmission)){
                        if(rightCurrent())ExternalAtomicReplayEpoch=0;
                        replay=R7CandidateSeedResult::DirtyRestore;
                    }
                    if(!rightCurrent()){retiredLeft();return leftHr;}
                    if(replay==R7CandidateSeedResult::DirtyRestore){
                        rightFailure=OutRunVR::StereoFailureRestoreFailed;
                        rightHr=E_FAIL;
                        LastMainDepthClearStamp.Invalidate();
                        RightDepthSynchronized=false;RightStencilSynchronized=false;
                        NoteRestoreFailure("external inactive right replay");
                    }
                }
                // Even a retired optional candidate may have installed
                // the saved clip on the RIGHT stock eye. A no-op setter
                // must not authorize stock raster on the reset rectangle.
                if(SUCCEEDED(rightHr)&&rightCurrent()&&nativeClip&&!rightMirror&&
                    !R7VerifyNativeOuterRestore(device,RightEyeSurface,R7EffectiveRightEyeDepth(),
                        savedViewport,rightGeneration,nativeClip)){
                    rightFailure=OutRunVR::StereoFailureRestoreFailed;rightHr=E_FAIL;
                }
				if(!rightCurrent()||!writerCurrent())rightHr=E_FAIL;
				if(SUCCEEDED(rightHr))
				{
					rightFailure=OutRunVR::StereoFailureRightDrawFailed;
					rightDrawAttempted=true;
					rightHr=drawCall();
				}
                rightStockIdentity.Finish();
                if(!rightCurrent()){retiredLeft();return leftHr;}
                const bool rightStockVerified=!rightOmission.owner||
                    (rightDrawAttempted&&SUCCEEDED(rightHr)&&rightCurrent()&&ExternalAtomicReplayEpoch==PresentEpoch&&
                        R7VerifyNativeDrawStock(rightOmission,device,RightEyeSurface,R7EffectiveRightEyeDepth(),
                            savedViewport,rightGeneration,nativeClip));
				restoreOk=RestoreRightPassState(device,savedRt,savedDepth,
					savedViewport,draw.originalConstants,
					draw.worldStereo&&!draw.fixedFunctionWorld,rightGeneration,drawFrame,drawWriter);
				if(!rightCurrent()||!writerCurrent())restoreOk=false;
                else if(draw.externalPbrWorld) {
                    if(!RestoreExternalPbrConstants(device,draw))restoreOk=false;
                } else if(draw.fixedFunctionWorld &&
                          !RestoreFixedFunctionTransforms(device,draw))
                    restoreOk=false;
                // Restore the old clip independently of other restore
                // failures, but never write it into a retired frame.
                if(nativeClip){
                    const bool clipRestored=rightCurrent()&&R7ApplyNativeEyeClip(device,true,*nativeClip,
                        savedRt,savedDepth,savedViewport,rightGeneration,drawFrame);
                    restoreOk=restoreOk&&clipRestored;
                }else if(restoreOk&&rightOmission.owner)
                    restoreOk=R7VerifyNativeOuterRestore(device,savedRt,savedDepth,savedViewport,rightGeneration);
                if(!rightCurrent())restoreOk=false;
                if(!rightCurrent()){retiredLeft();return leftHr;}
                if(!writerCurrent())restoreOk=false;
                R7CompleteNativeStockOmission(rightOmission,1,
                    restoreOk&&rightDrawAttempted&&rightStockVerified?rightHr:E_FAIL);
			}
			if(!rightCurrent()){retiredLeft();return leftHr;}
            if(FAILED(rightHr)||!restoreOk)ExternalAtomicReplayEpoch=0;
			FrameHadDuplicatedDraw=true;
			++DuplicatedDraws;
			if(draw.worldStereo)
			{
				if(FrameStereoPoseSequence==0)
				{
					FrameStereoPoseSequence=draw.poseSequence;
					FrameStereoMetadata=draw.stereoFrame;
				}
				else if(FrameStereoPoseSequence!=draw.poseSequence)
				{
					FrameRightDrawFailed=true;
					PoisonFrame(OutRunVR::StereoFailurePoseSequenceMismatch);
					if(!FramePoseMismatchLogged)
					{
						FramePoseMismatchLogged=true;
						++PoseSequenceMismatchFrames;
						spdlog::warn("VR stereo: multiple host pose sequences reached one Present; frame forced to mono fallback");
					}
				}
				FrameHadWorldStereo=true;
				++WorldStereoDraws;
				if(!FirstWorldStereoLogged)
				{
					FirstWorldStereoLogged=true;
					spdlog::info("VR stereo: TRUE GEOMETRY STEREO active; per-eye c64 + OpenXR asymmetric FOV confirmed");
				}
			}
			else
				++NonWorldDuplicatedDraws;
			if(FAILED(rightHr))
			{
				FrameRightDrawFailed=true;
				InvalidateRightDepthStencilIfLeftMayWrite(device);
				PoisonFrame(rightFailure);
			}
			if(!restoreOk)
			{
				InvalidateRightDepthStencilIfLeftMayWrite(device);
				NoteRestoreFailure("right-eye draw");
			}
            // Stereo routing alone is not evidence of binocular geometry:
            // identical LEFT/RIGHT view+projection pairs render mono twice.
            // Evaluate the 16-float matrices only for an active external DIP.
            const bool externalDistinctEyes=
                draw.worldStereo && draw.fixedFunctionWorld &&
                OutRunVR::DinoSidecar::ActiveExternalStereoMesh != nullptr &&
                sizeof(D3DMATRIX)==16u*sizeof(float) &&
                OutRunVR::DinoSidecar::DistinctFiniteExternalEyeTransforms(
                    reinterpret_cast<const float*>(&draw.fixedEyeView[0]),
                    reinterpret_cast<const float*>(&draw.fixedEyeView[1]),
                    reinterpret_cast<const float*>(&draw.fixedEyeProjection[0]),
                    reinterpret_cast<const float*>(&draw.fixedEyeProjection[1]));
			OutRunVR::DinoSidecar::RecordExternalStereoMeshPair(
                SUCCEEDED(leftHr),rightDrawAttempted&&SUCCEEDED(rightHr),
                restoreOk&&!FrameStereoIncomplete&&
                    FrameFailureReason==OutRunVR::StereoFailureNone,
                draw.poseSequence,externalDistinctEyes,
                FAILED(rightHr),!restoreOk); // physical D3D and restore evidence
            R7TraceVisualEyes(visualTrace,"STEREO_PAIR",true,
				draw.worldStereo,draw.fixedFunctionWorld,draw.poseSequence,
				true,leftHr,rightDrawAttempted,rightHr,rightFailure,restoreOk,
				failureAtEntry,FrameFailureReason);
			// Keep v0.03's normal game HRESULT, but external mesh
            // calls must not propagate LEFT S_OK after RIGHT/restore failure.
            return OutRunVR::DinoSidecar::CanCompleteExternalStereoDraw(
                SUCCEEDED(leftHr),
                OutRunVR::DinoSidecar::ActiveExternalStereoMesh)
                ? leftHr : E_FAIL;
		}

		HRESULT __stdcall DrawPrimitiveDest(IDirect3DDevice9*device,D3DPRIMITIVETYPE type,UINT startVertex,UINT primitiveCount){OutRunVR::DinoSidecar::ScopedNativeAuxiliaryRasterShape nativeShape({OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::Primitive,{static_cast<unsigned>(type),startVertex,primitiveCount}});auto call=[&](){return DrawPrimitiveHook.stdcall<HRESULT>(device,type,startVertex,primitiveCount);};return ExecuteStereoDraw(device,call,true);}
		HRESULT __stdcall DrawIndexedPrimitiveDest(IDirect3DDevice9*device,D3DPRIMITIVETYPE type,INT baseVertexIndex,UINT minVertexIndex,UINT numVertices,UINT startIndex,UINT primitiveCount)
		{
            OutRunVR::DinoSidecar::ScopedNativeAuxiliaryRasterShape nativeShape({OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::Indexed,{static_cast<unsigned>(type),static_cast<unsigned>(baseVertexIndex),minVertexIndex,numVertices,startIndex,primitiveCount}});
			const auto pmt=OutRunVR::GameSemantic::CurrentLensOpaquePmtEntry;
			if(Settings::VRTelemetry&&pmt.serial!=0)
			{
				static std::atomic<std::uint64_t> pmtDipSerial{0};
				const auto dipSerial=pmtDipSerial.fetch_add(
					1,std::memory_order_relaxed)+1;
				LARGE_INTEGER qpc{};QueryPerformanceCounter(&qpc);
				spdlog::info(
					"VR TRACE LENS PMT DIP FULL: qpc={} dipSerial={} "
					"pmtEntrySerial={} flushSerial={} flushOrigin={} "
					"objectId=0x{:06X} target570008={} object=0x{:X} "
					"node=0x{:X} mesh=0x{:X} pass={} flags=0x{:08X} "
					"type={} baseVertex={} minVertex={} numVertices={} "
					"startIndex={} primitiveCount={} "
					"authority=EXACT_404700_NATIVE_DIP",
					qpc.QuadPart,dipSerial,pmt.serial,pmt.flushSerial,
					OutRunVR::GameSemantic::Name(pmt.flushOrigin),
					pmt.objectId,pmt.objectId==0x570008u?1:0,
					pmt.object,pmt.node,pmt.mesh,pmt.pass,pmt.flags,
					static_cast<unsigned>(type),baseVertexIndex,minVertexIndex,
					numVertices,startIndex,primitiveCount);
			}
			const bool passengerDip=
				OutRunVR::QuestCockpitV2::ExactPassengerRenderActive();
			auto call=[&](){return DrawIndexedPrimitiveHook.stdcall<HRESULT>(
				device,type,baseVertexIndex,minVertexIndex,numVertices,startIndex,
				primitiveCount);};
			const HRESULT result=ExecuteStereoDraw(device,call,true);
			if(passengerDip)
			{
				static const bool diagEnabled=[]() noexcept {
					char value[8]{};
					const DWORD n=GetEnvironmentVariableA(
						"OUTRUN_VR_PASSENGER_DIAG",value,
						static_cast<DWORD>(sizeof(value)));
					return n==1u&&value[0]=='1';
				}();
				if(diagEnabled)
				{
					static thread_local std::uint64_t passengerDipSerial=0;
					const auto serial=++passengerDipSerial;
					if(serial<=32u||serial%180u==0u)
						spdlog::info(
							"VR PASSENGER NATIVE DIP: count={} hr=0x{:08X} "
							"type={} baseVertex={} minVertex={} numVertices={} "
							"startIndex={} primitiveCount={} scope={} "
							"producer={} authority=D3D9_DIP_VTABLE_82",
							serial,static_cast<std::uint32_t>(result),
							static_cast<unsigned>(type),baseVertexIndex,
							minVertexIndex,numVertices,startIndex,primitiveCount,
							OutRunVR::GameSemantic::Name(
								OutRunVR::GameSemantic::EffectiveScope()),
							OutRunVR::GameSemantic::Name(
								OutRunVR::GameSemantic::CurrentRenderProducerToken()));
				}
			}
			return result;
		}
        HRESULT __stdcall DrawPrimitiveUPDest(IDirect3DDevice9*device,D3DPRIMITIVETYPE type,UINT primitiveCount,const void*data,UINT stride)
        {
            OutRunVR::DinoSidecar::ScopedNativeAuxiliaryRasterShape nativeShape({OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::PrimitiveUP,{static_cast<unsigned>(type),primitiveCount,stride}});
            auto call=[&](){return DrawPrimitiveUPHook.stdcall<HRESULT>(device,type,primitiveCount,data,stride);};
            if(InternalStereoPass&&!OutRunVR::DinoSidecar::ActiveExternalStereoMesh)
                return R7ExecuteRawCandidateVb(device,call,true);
            return ExecuteStereoDraw(device,call,true,true);
        }
        HRESULT __stdcall DrawIndexedPrimitiveUPDest(IDirect3DDevice9*device,D3DPRIMITIVETYPE type,UINT minVertexIndex,UINT numVertices,UINT primitiveCount,const void*indexData,D3DFORMAT indexFormat,const void*vertexData,UINT stride)
        {
            OutRunVR::DinoSidecar::ScopedNativeAuxiliaryRasterShape nativeShape({OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::IndexedUP,{static_cast<unsigned>(type),minVertexIndex,numVertices,primitiveCount,static_cast<unsigned>(indexFormat),stride}});
            auto call=[&](){return DrawIndexedPrimitiveUPHook.stdcall<HRESULT>(device,type,minVertexIndex,numVertices,primitiveCount,indexData,indexFormat,vertexData,stride);};
            if(InternalStereoPass&&!OutRunVR::DinoSidecar::ActiveExternalStereoMesh)
                return R7ExecuteRawCandidateVb(device,call,true,true);
            return ExecuteStereoDraw(device,call,true,true,true);
        }

		HRESULT __stdcall ClearDest(IDirect3DDevice9*device,DWORD count,const D3DRECT*rects,DWORD flags,D3DCOLOR color,float z,DWORD stencil)
		{
			if(!IsGameDevice(device))
                return ClearHook.stdcall<HRESULT>(device,count,rects,flags,color,z,stencil);
            if(R7RetirePendingRawSceneDepth(device))
                return ClearHook.stdcall<HRESULT>(device,count,rects,flags,color,z,stencil);
            if(!StereoBaseCallbacksArmed.load(std::memory_order_acquire)){
                ExternalAtomicReplayEpoch=0;
                return ClearHook.stdcall<HRESULT>(device,count,rects,flags,color,z,stencil);
            }
            if(InternalStereoPass){
                auto call=[&](){return ClearHook.stdcall<HRESULT>(device,count,rects,flags,color,z,stencil);};
                return R7ExecuteRawCandidateVb(device,call,false,false,flags,count==0&&!rects,color,z,stencil,true);
            }
            const auto admissionGeneration=ExternalAtomicCandidates.generation;
            const auto admissionEpoch=PresentEpoch,admissionBoundary=R7CandidateBoundarySerial;
            auto admissionCurrent=[&](){return ExternalAtomicCandidates.generation==admissionGeneration&&
                PresentEpoch==admissionEpoch&&R7CandidateBoundarySerial==admissionBoundary;};
            auto retiredClear=[&](){
                if(PresentEpoch!=admissionEpoch||(R7CandidateBoundarySerial!=admissionBoundary&&ExternalAtomicReplayEpoch==PresentEpoch))return;
                ExternalAtomicReplayEpoch=0;
                LastMainDepthClearStamp.Invalidate();
                RightDepthSynchronized=false;RightStencilSynchronized=false;
                NoteRestoreFailure("R7 Clear attachment owner retired");
            };
            HRESULT sceneClear=E_FAIL;bool auxDirty=false;
            auto auxClear=[&](){return ClearHook.stdcall<HRESULT>(device,count,rects,flags,color,z,stencil);};
            if(R7TryNormalFirstIndependentRaster(device,auxClear,sceneClear,false,flags,count==0&&!rects,color,z,stencil))
                return sceneClear;
            if(flags&&R7TryRawIndependentRaster(device,auxClear,flags,count==0&&!rects,color,z,stencil,sceneClear,false))
                return sceneClear;
            // Unsupported writes must not leave an initialized native Z/MRT receipt.
            if(R7RetirePendingRawIndependentGraph(device,true))return auxClear();
            if(flags&&R7TrySceneAuxiliaryRaster(device,auxClear,true,sceneClear,auxDirty,flags,count==0&&!rects,
                false,false,true,color,z,stencil)){
                if(auxDirty)retiredClear();
                return sceneClear;
            }
            const auto deferredClear=+[](IDirect3DDevice9* d,DWORD f,D3DCOLOR c,float depth,DWORD st)->HRESULT{
                return ClearHook.stdcall<HRESULT>(d,0u,static_cast<const D3DRECT*>(nullptr),f,c,depth,st);
            };
            if(R7TryDeferredRetainedColorClear(device,count,rects,flags,auxClear,sceneClear,auxDirty,
                deferredClear,color,z,stencil)){
                if(auxDirty)retiredClear();
                return sceneClear;
            }
            if(R7CandidateDisjointOffscreenRaster(device)){
                if(!admissionCurrent())return E_FAIL;
                const HRESULT hr=R7ExecuteAuxiliaryClear(device,count,rects,flags,auxClear,
                    deferredClear,color,z,stencil);
                if(FAILED(hr)&&admissionCurrent())ExternalAtomicReplayEpoch=0;
                if(ExternalAtomicCandidates.generation!=admissionGeneration)retiredClear();
                return hr;
            }
            if(ExternalAtomicCandidates.generation!=admissionGeneration){
                retiredClear();return E_FAIL;
            }
            if(!admissionCurrent())return E_FAIL;
            R7InvalidateSealedContent();
            // A subsequent eligible Clear must update the existing isolated pair.
            // Never reseed from a partial/color-only clear or discard a valid
            // scene solely because the game clears its depth between passes.
            const bool screenAllowed=!flags||R7NativeOrderedMainScreenAllowed(true);
            if(!admissionCurrent())return E_FAIL;
            if(!screenAllowed)ExternalAtomicReplayEpoch=0;
            LastMainDepthClearStamp.OnPotentialWrite(flags&(D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL));
            const bool candidate=StereoWanted()&&TargetIsBackBuffer();
            bool duplicate=candidate;
            if(duplicate&&AnyAuxRenderTargetActive()){
                PoisonFrame(OutRunVR::StereoFailureMrtActive);duplicate=false;
            }
            bool captureRetired=false;
            if(duplicate&&!EnsureStereoResources(device,&captureRetired)){
                if(captureRetired)return E_FAIL;
                PoisonFrame(OutRunVR::StereoFailureResourceUnavailable);duplicate=false;
            }
            if(PresentEpoch!=admissionEpoch||R7CandidateBoundarySerial!=admissionBoundary)return E_FAIL;
            if(!duplicate||FrameStereoIncomplete||FrameRightDrawFailed)
                ExternalAtomicReplayEpoch=0;
            const auto clearGeneration=ExternalAtomicCandidates.generation;
            const auto clearFrame=R7EyeStateFrame();
            auto clearCurrent=[&](){return ExternalAtomicCandidates.generation==clearGeneration&&R7EyeStateFrame()==clearFrame;};
            auto clearCall=[&](){return ClearHook.stdcall<HRESULT>(device,count,rects,flags,color,z,stencil);};
            R7NativeMainClearReceipt leftClearReceipt{};
            auto leftClearResult=R7CandidateSeedResult::Unavailable;
            if(ExternalAtomicReplayEpoch==PresentEpoch){
                leftClearReceipt=R7CaptureNativeMainClear(device,flags,count==0&&!rects,color,z,stencil);
                if(!clearCurrent()){
                    R7CompleteNativeMainClear(device,leftClearReceipt,0,R7CandidateSeedResult::Unavailable,E_FAIL);
                    retiredClear();return E_FAIL;
                }
                leftClearResult=R7ReplayInactiveEye(device,0,TrackedRenderTarget,TrackedDepthStencil,clearCall,
                    false,!TrackedDepthStencil&&flags==D3DCLEAR_TARGET);
                if(!clearCurrent()){
                    R7CompleteNativeMainClear(device,leftClearReceipt,0,R7CandidateSeedResult::Unavailable,E_FAIL);
                    retiredClear();return E_FAIL;
                }
                if(leftClearResult!=R7CandidateSeedResult::Seeded)ExternalAtomicReplayEpoch=0;
                if(leftClearResult==R7CandidateSeedResult::DirtyRestore){
                    R7CompleteNativeMainClear(device,leftClearReceipt,0,R7CandidateSeedResult::Unavailable,E_FAIL);
                    RightDepthSynchronized=false;RightStencilSynchronized=false;
                    LastMainDepthClearStamp.Invalidate();
                    NoteRestoreFailure("external inactive LEFT clear");
                    return E_FAIL;
                }
            }
            if(!clearCurrent()){
                    R7CompleteNativeMainClear(device,leftClearReceipt,0,R7CandidateSeedResult::Unavailable,E_FAIL);
                    retiredClear();return E_FAIL;
                }
            const bool nativeClearClip=leftClearReceipt.ticket.owner!=nullptr;
            if(nativeClearClip&&(!R7VerifyNativeOuterRestore(device,TrackedRenderTarget,
                TrackedDepthStencil,leftClearReceipt.viewport,clearGeneration,&leftClearReceipt.scissor)||
                !clearCurrent())){
                R7CompleteNativeMainClear(device,leftClearReceipt,0,R7CandidateSeedResult::Unavailable,E_FAIL);
                retiredClear();return E_FAIL;
            }
            const HRESULT leftHr=clearCall();
            if(!clearCurrent()){
                R7CompleteNativeMainClear(device,leftClearReceipt,0,R7CandidateSeedResult::Unavailable,E_FAIL);
                retiredClear();return leftHr;
            }
            R7CompleteNativeMainClear(device,leftClearReceipt,0,leftClearResult,leftHr);
            if(!clearCurrent()){retiredClear();return leftHr;}
            if(SUCCEEDED(leftHr))RecordFullMainDepthClear(device,count,rects,flags,z,stencil);
            if(!clearCurrent()){retiredClear();return leftHr;}
            if(!duplicate||FAILED(leftHr)){
                ExternalAtomicReplayEpoch=0;
                if(candidate&&FAILED(leftHr))PoisonFrame(OutRunVR::StereoFailureClearFailed);
                if(SUCCEEDED(leftHr)&&candidate){
                    if(flags&D3DCLEAR_ZBUFFER)RightDepthSynchronized=false;
                    if((flags&D3DCLEAR_STENCIL)&&SurfaceHasStencil(TrackedDepthStencil))RightStencilSynchronized=false;
                }
                return leftHr;
            }
            D3DVIEWPORT9 savedViewport{};
            const HRESULT viewportHr=device->GetViewport(&savedViewport);
            if(!clearCurrent()){retiredClear();return leftHr;}
            if(nativeClearClip&&SUCCEEDED(viewportHr)&&
                !R7VerifyNativeOuterRestore(device,TrackedRenderTarget,TrackedDepthStencil,
                    leftClearReceipt.viewport,clearGeneration,&leftClearReceipt.scissor)){
                retiredClear();return E_FAIL;
            }
            if(!clearCurrent()){retiredClear();return leftHr;}
            if(FAILED(viewportHr)){
                ExternalAtomicReplayEpoch=0;
                if(flags&D3DCLEAR_ZBUFFER)RightDepthSynchronized=false;
                if((flags&D3DCLEAR_STENCIL)&&SurfaceHasStencil(TrackedDepthStencil))RightStencilSynchronized=false;
                PoisonFrame(OutRunVR::StereoFailureViewportUnavailable);return leftHr;
            }
            const auto rightGeneration=clearGeneration;
            auto rightCurrent=[&](){return clearCurrent();};
            IDirect3DSurface9* savedRt=TrackedRenderTarget,*savedDepth=TrackedDepthStencil;
            HRESULT rightHr=D3D_OK;
            bool restoreOk=true,candidateDirty=false;
            R7NativeMainClearReceipt rightClearReceipt{};
            auto rightClearResult=R7CandidateSeedResult::Unavailable;
            bool rightClearStockVerified=false;
            {
                InternalPassScope guard;
                rightHr=SetRenderTargetHook.stdcall<HRESULT>(device,0u,RightEyeSurface);
                if(SUCCEEDED(rightHr)&&rightCurrent()){
                    if(savedDepth)rightHr=SetDepthStencilSurfaceHook.stdcall<HRESULT>(device,RightEyeDepth);
                    else rightHr=SetDepthStencilSurfaceHook.stdcall<HRESULT>(device,nullptr);
                }
                if(SUCCEEDED(rightHr)&&rightCurrent())rightHr=device->SetViewport(&savedViewport);
                if(SUCCEEDED(rightHr)&&nativeClearClip&&
                    !R7ApplyNativeEyeClip(device,true,leftClearReceipt.scissor,RightEyeSurface,
                        savedDepth?RightEyeDepth:nullptr,savedViewport,rightGeneration,clearFrame))
                    rightHr=E_FAIL;
                if(!rightCurrent())rightHr=E_FAIL;
                if(SUCCEEDED(rightHr)&&ExternalAtomicReplayEpoch==PresentEpoch){
                    rightClearReceipt=R7CaptureNativeMainClear(device,flags,count==0&&!rects,color,z,stencil);
                    if(rightCurrent())rightClearResult=R7ReplayInactiveEye(device,1,RightEyeSurface,R7EffectiveRightEyeDepth(),clearCall,
                        false,!savedDepth&&flags==D3DCLEAR_TARGET);
                    if(rightCurrent()&&rightClearResult!=R7CandidateSeedResult::Seeded)ExternalAtomicReplayEpoch=0;
                    candidateDirty=rightClearResult==R7CandidateSeedResult::DirtyRestore;
                }
                if(!rightCurrent())rightHr=E_FAIL;
                if(SUCCEEDED(rightHr)&&!candidateDirty&&nativeClearClip&&
                    !R7VerifyNativeOuterRestore(device,RightEyeSurface,R7EffectiveRightEyeDepth(),
                        savedViewport,rightGeneration,&leftClearReceipt.scissor)){
                    candidateDirty=true;rightHr=E_FAIL;
                }
                if(!rightCurrent())rightHr=E_FAIL;
                if(SUCCEEDED(rightHr)&&!candidateDirty)rightHr=clearCall();
                if(!rightCurrent()){
                    R7CompleteNativeMainClear(device,rightClearReceipt,1,R7CandidateSeedResult::Unavailable,E_FAIL);
                    retiredClear();return E_FAIL;
                }
                rightClearStockVerified=R7NativeMainClearStockState(device,rightClearReceipt,1,
                    rightClearResult,rightHr);
                restoreOk=RestoreRightPassState(device,savedRt,savedDepth,savedViewport,nullptr,false,rightGeneration,clearFrame);
                if(nativeClearClip){
                    const bool clipRestored=rightCurrent()&&R7ApplyNativeEyeClip(device,true,
                        leftClearReceipt.scissor,savedRt,savedDepth,savedViewport,rightGeneration,clearFrame);
                    restoreOk=restoreOk&&clipRestored;
                }else if(restoreOk&&rightClearReceipt.ticket.owner)
                    restoreOk=R7VerifyNativeOuterRestore(device,savedRt,savedDepth,savedViewport,rightGeneration);
            }
            if(!rightCurrent()){
                R7CompleteNativeMainClear(device,rightClearReceipt,1,R7CandidateSeedResult::Unavailable,E_FAIL);
                retiredClear();return E_FAIL;
            }
            R7CompleteNativeMainClear(device,rightClearReceipt,1,rightClearResult,
                restoreOk&&!candidateDirty&&rightClearStockVerified?rightHr:E_FAIL,true);
            if(!rightCurrent()){retiredClear();return E_FAIL;}
            if(FAILED(rightHr)||!restoreOk||candidateDirty)ExternalAtomicReplayEpoch=0;
            // A dirty RT/depth/viewport restore invalidates attachment identity,
            // even when the requested Clear only wrote color. Do not certify
            // full coverage or replay the saved LEFT depth receipt afterwards.
            if(!restoreOk||candidateDirty){
                RightDepthSynchronized=false;
                RightStencilSynchronized=false;
                LastMainDepthClearStamp.Invalidate();
                NoteRestoreFailure("right-eye clear");
                return E_FAIL;
            }
            if(FAILED(rightHr)){FrameRightDrawFailed=true;if((flags&D3DCLEAR_ZBUFFER)!=0)RightDepthSynchronized=false;if((flags&D3DCLEAR_STENCIL)!=0&&SurfaceHasStencil(TrackedDepthStencil))RightStencilSynchronized=false;PoisonFrame(OutRunVR::StereoFailureClearFailed);}else {
                const bool covers=ClearCoversStereoBackbuffer(device,count,rects);
                if(!clearCurrent()){retiredClear();return leftHr;}
                if(!covers)return leftHr;
                const bool stencilCovered=(flags&D3DCLEAR_STENCIL)!=0&&SurfaceHasStencil(TrackedDepthStencil);
                if(!clearCurrent()){retiredClear();return leftHr;}
                if((flags&D3DCLEAR_ZBUFFER)!=0)RightDepthSynchronized=true;
                if(stencilCovered)RightStencilSynchronized=true;
                if(ExternalAtomicReplayEpoch!=PresentEpoch&&!FrameStereoIncomplete&&!FrameRightDrawFailed&&
                    !OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay&&
                    (flags&(D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER))==(D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER)&&
                    (Settings::VRExternalFerrariTest||Settings::VRF50ExternalModel))
                {
                    const auto seed=R7BeginExternalAtomicResourceTransaction(device,savedViewport,flags,color,z,stencil);
                    if(R7EyeStateFrame()!=clearFrame)return leftHr;
                    if(seed==R7CandidateSeedResult::DirtyRestore){
                        RightDepthSynchronized=false;RightStencilSynchronized=false;
                        LastMainDepthClearStamp.Invalidate();
                        NoteRestoreFailure("external inactive-pair seed");
                        return E_FAIL;
                    }
                }
            }return leftHr;
		}

        HRESULT __stdcall SetRenderTargetDest(IDirect3DDevice9* device,DWORD index,IDirect3DSurface9* surface)
        {
            const bool gameBind=!InternalStereoPass&&IsGameDevice(device);
            const auto bindSerial=gameBind?++R7TrackedRtBindSerial:R7TrackedRtBindSerial;
            const auto generation=ExternalAtomicCandidates.generation,epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            auto sameOwner=[&](){return generation==ExternalAtomicCandidates.generation&&
                epoch==PresentEpoch&&boundary==R7CandidateBoundarySerial&&bindSerial==R7TrackedRtBindSerial;};
            R7NormalNativeColorPublication publication;
            R7IndependentStockRaster witness;
            witness.normalPublication=gameBind?&publication:nullptr;
            const bool sceneHandoff=gameBind&&index<4&&R7RawSceneTargetHandoffEligible(device,index,surface);
            R7RawSceneShadowCompletion completion{device,sceneHandoff?R7RawSceneDepthPending:R7RawSceneDepthHandoff{}};
            if(gameBind&&!(index<4&&(R7RawIndependentHandoffEligible(device,index,surface)||
                sceneHandoff)))witness.Capture(device,sameOwner);
            if(!sameOwner())return E_FAIL;
            auto bind=[&](){return SetRenderTargetHook.stdcall<HRESULT>(device,index,surface);};
            HRESULT hr=E_FAIL;
            if(!(gameBind&&!sceneHandoff&&index<4&&R7FirstNormalIndependentBindCandidate(device,index,surface)&&
                R7TryRawSceneDetachedGraphBind(device,index,surface,bind,hr,&witness,&completion.initial)))
                hr=R7ExecuteAuxiliaryTargetBind(device,index,bind,surface,true,&witness);
            if(sameOwner()&&gameBind&&SUCCEEDED(hr)){
                if(!index){
                    if(!ReplaceSurfaceRef(TrackedRenderTarget,surface,sameOwner))return hr;
                }
                else if(index<=3){
                    if(surface&&TargetIsBackBuffer())ExternalAtomicReplayEpoch=0;
                    AuxRenderTargetActive[index-1]=surface!=nullptr;
                }
                const bool fresh=completion.VerifyFreshDepth(sameOwner);
                const bool verified=witness.Verify(device,sameOwner,true);
                const bool finalDepth=fresh&&verified&&completion.VerifyFirstTaggedAfterWitness(sameOwner,witness);
                completion.adopted=completion.initial.device&&finalDepth&&witness.captured&&sameOwner()&&
                    (!index?TrackedRenderTarget==surface:AuxRenderTargetActive[index-1]==(surface!=nullptr));
                if(publication.receipt.id)
                    R7FinishNormalNativeColorPublication(device,publication,witness,sameOwner);
            }
            return hr;
        }
		HRESULT __stdcall SetDepthStencilSurfaceDest(IDirect3DDevice9*device,IDirect3DSurface9*surface)
		{
            const auto generation=ExternalAtomicCandidates.generation;
            const auto epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
            const bool candidateActive=ExternalAtomicReplayEpoch&&ExternalAtomicReplayEpoch==epoch;
            const bool gameBind=!InternalStereoPass&&IsGameDevice(device);
            const auto bindSerial=gameBind?++R7TrackedDepthBindSerial:R7TrackedDepthBindSerial;
            auto sameOwner=[&](){return generation==ExternalAtomicCandidates.generation&&
                epoch==PresentEpoch&&boundary==R7CandidateBoundarySerial&&bindSerial==R7TrackedDepthBindSerial;};
            // Depth bind advances the content serial, carrying only an
            // exact physically verified non-writing attachment transition.
            const bool auxiliaryBind=candidateActive&&!InternalStereoPass&&IsGameDevice(device)&&
                (!TargetIsBackBuffer()||R7SceneBindingProof{device,generation,epoch,boundary,
                    R7AuxiliaryContentSerial}.HasDepth());
            R7IndependentStockRaster witness;
            const bool sceneHandoff=gameBind&&R7RawSceneDepthHandoffEligible(device,surface);
            R7RawSceneShadowCompletion completion{device,sceneHandoff?R7RawSceneDepthPending:R7RawSceneDepthHandoff{}};
            if(candidateActive&&!InternalStereoPass&&IsGameDevice(device)&&
                !R7RawIndependentHandoffEligible(device,4,surface)&&
                !sceneHandoff)witness.Capture(device,sameOwner);
            if(!sameOwner())return E_FAIL;
            if(witness.CandidateEvidenceMissing())ExternalAtomicReplayEpoch=0;
            if(!auxiliaryBind&&!witness.Verify(device,sameOwner))return E_FAIL;
            auto bind=[&](){return SetDepthStencilSurfaceHook.stdcall<HRESULT>(device,surface);};
            HRESULT hr=E_FAIL;
            if(!(gameBind&&!sceneHandoff&&R7FirstNormalIndependentBindCandidate(device,4,surface)&&
                R7TryRawSceneDetachedGraphBind(device,4,surface,bind,hr,&witness,&completion.initial)))
                hr=R7ExecuteAuxiliaryDepthBind(device,surface,auxiliaryBind,bind,&witness);
            if(!auxiliaryBind&&SUCCEEDED(hr))witness.depth=surface;
            if(!auxiliaryBind)witness.Verify(device,sameOwner,true);
            if(!sameOwner())return hr;
			if(!InternalStereoPass&&IsGameDevice(device)&&SUCCEEDED(hr))
			{
				const bool changed=TrackedDepthStencil!=surface;
                const bool resumed=changed&&TargetIsBackBuffer()&&
                    R7ResumeProvenMainDepth(device,surface,generation,epoch,boundary);
                if(!sameOwner())return hr;
                if(changed&&TargetIsBackBuffer()&&!resumed)ExternalAtomicReplayEpoch=0;
				LastMainDepthClearStamp.OnBindingChange(changed);
				if(changed) TrackedStencilFormatKnown=false;
                if(!ReplaceSurfaceRef(TrackedDepthStencil,surface,sameOwner))return hr;
                witness.Verify(device,sameOwner,true);
                // The tracked-reference handoff is also a COM boundary.
                // Recheck even an identical main Z bind: a driver callback
                // may have changed the actual attachments without a new shadow.
                if(candidateActive&&sameOwner()&&ExternalAtomicReplayEpoch==epoch&&TargetIsBackBuffer()){
                    const bool verified=R7ResumeProvenMainDepth(device,surface,generation,epoch,boundary);
                    if(!sameOwner())return hr;
                    if(!verified)ExternalAtomicReplayEpoch=0;
                }
                if(!sameOwner())return hr;
                // A verified null main Z binding is a non-writing HUD
                // transition. Retain the exact allocated right Z and its
                // synchronization state; physical right passes use the
                // effective null attachment until the original Z resumes.
                // Unproven/new depth bindings still use the stock path.
				if(changed&&!resumed&&StereoResourcesReady&&TargetIsBackBuffer())
				{
					if(!surface)
					{
						// Detach before Release: a nested reset/bind may install a successor.
                        auto* retired=RightEyeDepth;RightEyeDepth=nullptr;
                        if(retired)retired->Release();
                        if(!sameOwner()||TrackedDepthStencil!=surface||RightEyeDepth)return hr;
						RightDepthSynchronized=true;
						RightStencilSynchronized=true;
					}
					else
					{
						D3DSURFACE_DESC leftDesc{},rightDesc{};
						auto* const right=RightEyeDepth;
                        auto depthOwner=[&](){return sameOwner()&&TrackedDepthStencil==surface&&RightEyeDepth==right;};
                        const bool compatible=right&&
                            SUCCEEDED(surface->GetDesc(&leftDesc))&&depthOwner()&&
                            SUCCEEDED(right->GetDesc(&rightDesc))&&depthOwner()&&
							leftDesc.Width==BackBufferDesc.Width&&leftDesc.Height==BackBufferDesc.Height&&
							rightDesc.Width==BackBufferDesc.Width&&rightDesc.Height==BackBufferDesc.Height&&
							leftDesc.Format==rightDesc.Format&&
							leftDesc.MultiSampleType==rightDesc.MultiSampleType&&
							leftDesc.MultiSampleQuality==rightDesc.MultiSampleQuality;
                        // Descriptor getters can synchronously rebind or reset.
                        // Never write synchronization state into that successor.
                        if(!depthOwner()){
                            if(sameOwner())ExternalAtomicReplayEpoch=0;
                            return hr;
                        }
                        if(candidateActive&&!witness.Verify(device,sameOwner,true))return hr;
						if(compatible)
						{
							// Descriptor compatibility proves only that the existing RIGHT
							// allocation can be reused. A different LEFT COM surface has
							// independent contents, so the previous synchronization proof
							// must not survive this identity transition (review 01512).
							RightDepthSynchronized=false;
							RightStencilSynchronized=!FormatHasStencil(leftDesc.Format);
							if(!FirstMainDepthReuseLogged)
							{
								FirstMainDepthReuseLogged=true;
								spdlog::info("VR stereo: compatible main depth identity changed; reusing right-eye allocation with content sync invalidated");
							}
						}
						else
						{
							if(FrameHadDuplicatedDraw||FrameHadWorldStereo)
								PoisonFrame(OutRunVR::StereoFailureDepthStateChanged);
							bool allocationRetired=false;
                            const bool created=CreateRightDepthForTracked(device,&allocationRetired);
                            if(allocationRetired||!sameOwner()||TrackedDepthStencil!=surface)return hr;
                            if(!created)StereoResourcesReady=false;
						}
					}
				}
                // Allocation/release/descriptor callbacks may mutate the
                // bound main graph after the tracked-reference handoff.
                if(candidateActive&&sameOwner()){
                    const bool fresh=completion.VerifyFreshDepth(sameOwner);
                    const bool verified=witness.Verify(device,sameOwner,true);
                    const bool finalDepth=fresh&&verified&&completion.VerifyFirstTaggedAfterWitness(sameOwner,witness);
                    completion.adopted=completion.initial.device&&finalDepth&&witness.captured&&sameOwner()&&TrackedDepthStencil==surface;
                }
            }
			return hr;
		}

		HRESULT __stdcall QueryIssueDest(IDirect3DQuery9*query,DWORD issueFlags){const HRESULT hr=QueryIssueHook.stdcall<HRESULT>(query,issueFlags);if(FAILED(hr)||!query||query->GetType()!=D3DQUERYTYPE_OCCLUSION)return hr;IDirect3DDevice9*queryDevice=nullptr;if(FAILED(query->GetDevice(&queryDevice))||!queryDevice)return hr;const bool gameQuery=IsGameDevice(queryDevice);queryDevice->Release();if(!gameQuery)return hr;if((issueFlags&D3DISSUE_BEGIN)!=0){ActiveOcclusionQueries.fetch_add(1,std::memory_order_acq_rel);++OcclusionQueryBegins;}if((issueFlags&D3DISSUE_END)!=0){int current=ActiveOcclusionQueries.load(std::memory_order_acquire);while(current>0&&!ActiveOcclusionQueries.compare_exchange_weak(current,current-1,std::memory_order_acq_rel,std::memory_order_acquire)){}++OcclusionQueryEnds;}return hr;}
		HRESULT __stdcall CreateQueryDest(IDirect3DDevice9*device,D3DQUERYTYPE type,IDirect3DQuery9**query){const HRESULT hr=CreateQueryHook.stdcall<HRESULT>(device,type,query);if(!IsGameDevice(device)||FAILED(hr)||type!=D3DQUERYTYPE_OCCLUSION||!query||!*query)return hr;++OcclusionQueriesCreated;if(!QueryIssueHook){void**queryVtable=*reinterpret_cast<void***>(*query);if(queryVtable)QueryIssueHook=safetyhook::create_inline(queryVtable[QueryIssueVtableIndex],QueryIssueDest);if(QueryIssueHook){OcclusionQueryTrackingUnavailable.store(false,std::memory_order_release);spdlog::info("VR stereo: occlusion-query Issue hook armed; active query draws remain single-eye without invalidating stereo frames");}else{OcclusionQueryTrackingUnavailable.store(true,std::memory_order_release);spdlog::error("VR stereo: failed to hook IDirect3DQuery9::Issue; stereo duplication disabled fail-closed for query safety");}}return hr;}
		HRESULT __stdcall SetVertexShaderDest(IDirect3DDevice9*device,IDirect3DVertexShader9*shader){const HRESULT hr=SetVertexShaderHook.stdcall<HRESULT>(device,shader);if(!InternalStereoPass&&IsGameDevice(device)&&SUCCEEDED(hr)){const std::uintptr_t next=reinterpret_cast<std::uintptr_t>(shader),previous=CurrentVertexShaderIdentity.load(std::memory_order_acquire);if(next!=previous){CurrentVertexShaderIdentity.store(next,std::memory_order_release);std::uint64_t serial=VertexShaderSerial.fetch_add(1,std::memory_order_acq_rel)+1;if(serial==0)VertexShaderSerial.fetch_add(1,std::memory_order_acq_rel);}}return hr;}

		void MaybeLogSummary()
		{
			if(!Settings::VRTelemetry)return;const ULONGLONG now=GetTickCount64();if(now-LastSummaryMs<5000)return;LastSummaryMs=now;const DWORD gamePid=GetCurrentProcessId();const DWORD hostPid=SharedState?SharedState->hostPid:0;spdlog::info("VR identity: gameBuild={} gamePid={} hostPid={} runKey={}-{}",OUTRUN_VR_BUILD_SHA,gamePid,hostPid,hostPid,gamePid);spdlog::info("VR stereo: draws={} world={} ui/effect={} fixedFn={} fixedFnWorld={} offscreenWorld={} classifyFail={} composeOk={} composeFail={} rightFail={} mrtReject={} restoreFail={} poseMismatchFrames={} multiBeginPresent={} maxBeginPerPresent={} poseSeq={} direct[frames={},fallbacks={},fenceTimeout={}] occ[created={},begin={},end={},active={},reject={}] depthSync[fullClear={},bootstrapTry={},bootstrapOk={}] failures[pose={},res={},mrt={},viewport={},classify={},depth={},stencil={},clear={},rightState={},rightWvp={},rightDraw={},restore={},compose={},present={},depthState={},poseMismatch={},offscreen={},occlusion={}]",DuplicatedDraws,WorldStereoDraws,NonWorldDuplicatedDraws,FixedFunctionNonWorldDraws,FixedFunctionWorldStereoDraws,OffscreenVerifiedWorldDraws,WorldClassificationFailures,StereoComposeSuccess,StereoComposeFailure,FrameRightDrawFailed?1:0,MrtRejectedDraws,RestoreFailures,PoseSequenceMismatchFrames,MultiBeginScenePresents,MaxBeginScenesPerPresent,FrameStereoPoseSequence,DirectTransportFrames,DirectTransportFallbacks,DirectTransportFenceTimeouts,OcclusionQueriesCreated,OcclusionQueryBegins,OcclusionQueryEnds,ActiveOcclusionQueries.load(std::memory_order_acquire),OcclusionStereoRejects,FullMainDepthClears,DepthBootstrapAttempts,DepthBootstrapSuccesses,FailureCounts[OutRunVR::StereoFailureMissingLatchedPose],FailureCounts[OutRunVR::StereoFailureResourceUnavailable],FailureCounts[OutRunVR::StereoFailureMrtActive],FailureCounts[OutRunVR::StereoFailureViewportUnavailable],FailureCounts[OutRunVR::StereoFailureWorldClassificationFailed],FailureCounts[OutRunVR::StereoFailureDepthUnsynchronized],FailureCounts[OutRunVR::StereoFailureStencilUnsynchronized],FailureCounts[OutRunVR::StereoFailureClearFailed],FailureCounts[OutRunVR::StereoFailureRightStateFailed],FailureCounts[OutRunVR::StereoFailureRightWvpUploadFailed],FailureCounts[OutRunVR::StereoFailureRightDrawFailed],FailureCounts[OutRunVR::StereoFailureRestoreFailed],FailureCounts[OutRunVR::StereoFailureComposeFailed],FailureCounts[OutRunVR::StereoFailurePresentFailed],FailureCounts[OutRunVR::StereoFailureDepthStateChanged],FailureCounts[OutRunVR::StereoFailurePoseSequenceMismatch],FailureCounts[OutRunVR::StereoFailureOffscreenWorld],FailureCounts[OutRunVR::StereoFailureOcclusionQueryActive]);
		}

		// Original 4521C0 sky ownership has not yet been attested in this
        // rendering lane. Count only fixed-function sky-like classifications
        // and stereo failure transitions. This is a bounded A/B discriminator,
        // not a generic per-draw logger; no game GPU state is modified.
        void MaybeLogCockpitSkyProbe(bool requested,bool composed,
            bool direct,HRESULT presentHr) noexcept
        {
            if (!Settings::VRQuestCockpitV2Enabled ||
                !Settings::VRQuestCockpitV2SkyProbe) return;
            static std::uint32_t frames=0,skyFrames=0,badFrames=0;
            static std::uint32_t rightFailures=0,poisoned=0,depthMissing=0;
            static std::uint64_t lastSky=0,windowSky=0,windowWorld=0,windowShaderDepthOff=0;
            static std::uint64_t windowShaderNonSkyDepthOff=0;
            static std::uint64_t windowExact=0,windowNative=0,
                windowFallback=0,windowMixed=0,windowSwitches=0;
            static std::uint64_t totalPresent=0;
            static bool sawRequested=false,sawComposed=false,sawDirect=false;
            ++frames;
            ++totalPresent;
            sawRequested |= requested;
            sawComposed |= composed;
            sawDirect |= direct;
            if(FixedFunctionSkyRotationOnlyDraws>lastSky) ++skyFrames;
            lastSky=FixedFunctionSkyRotationOnlyDraws;
            if(FrameStereoIncomplete) ++badFrames;
            if(FrameRightDrawFailed) ++rightFailures;
            if(FrameFailureReason!=OutRunVR::StereoFailureNone) ++poisoned;
            if(!RightDepthSynchronized) ++depthMissing;
            if(frames>=90) {
                spdlog::info(
                    "VR SKY PROBE: present={} samples={} skyLikeFrames={} "
                    "skyLikeDraws={} otherFixedWorldDraws={} shaderDepthOffWorldDraws={} "
                    "shaderNonSkyDepthOffDraws={} shaderExactSkyDraws={} shaderSkyNative={} "
                    "shaderSkyFallback={} shaderSkyMixedEyes={} "
                    "shaderSkyModeSwitches={} incomplete={} "
                    "rightFailed={} poisoned={} depthUnsynced={} "
                    "requested={} composed={} direct={} lastFailure={} presentHr={}",
                    totalPresent,frames,skyFrames,
                    FixedFunctionSkyRotationOnlyDraws-windowSky,
                    FixedFunctionWorldStereoDraws-windowWorld,
                    ProgrammableDepthOffWorldDraws-windowShaderDepthOff,
                    ProgrammableNonSkyDepthOffWorldDraws-windowShaderNonSkyDepthOff,
                    ProgrammableExactWorldSkyDraws-windowExact,
                    ProgrammableSkyNativeViewDraws-windowNative,
                    ProgrammableSkyFallbackViewDraws-windowFallback,
                    ProgrammableSkyMixedEyeDraws-windowMixed,
                    ProgrammableSkyViewModeSwitches-windowSwitches,
                    badFrames,rightFailures,poisoned,depthMissing,
                    sawRequested,sawComposed,sawDirect,
                    static_cast<unsigned>(FrameFailureReason),
                    static_cast<unsigned>(presentHr));
                frames=skyFrames=badFrames=0;
                rightFailures=poisoned=depthMissing=0;
                sawRequested=sawComposed=sawDirect=false;
                windowSky=FixedFunctionSkyRotationOnlyDraws;
                windowWorld=FixedFunctionWorldStereoDraws;
                windowShaderDepthOff=ProgrammableDepthOffWorldDraws;
                windowShaderNonSkyDepthOff=ProgrammableNonSkyDepthOffWorldDraws;
                windowExact=ProgrammableExactWorldSkyDraws;
                windowNative=ProgrammableSkyNativeViewDraws;
                windowFallback=ProgrammableSkyFallbackViewDraws;
                windowMixed=ProgrammableSkyMixedEyeDraws;
                windowSwitches=ProgrammableSkyViewModeSwitches;
            }
        }

        HRESULT __stdcall PresentDest(IDirect3DDevice9*device,const RECT*sourceRect,const RECT*destRect,HWND destWindowOverride,const RGNDATA*dirtyRegion)
		{
			if(!StereoBaseCallbacksArmed.load(std::memory_order_acquire)||!IsGameDevice(device))return PresentHook.stdcall<HRESULT>(device,sourceRect,destRect,destWindowOverride,dirtyRegion);
            if(R7SubmittedRasterEpoch==PresentEpoch&&R7SubmittedRasterEpoch){
                R7InvalidateSealedContent();++R7CandidateBoundarySerial;
                return PresentHook.stdcall<HRESULT>(device,sourceRect,destRect,destWindowOverride,dirtyRegion);
            }
			const std::uint64_t beginNow=OutRunVRRenderer::GetBeginSceneCallCount(),beginDelta=beginNow>=LastBeginSceneCountAtPresent?beginNow-LastBeginSceneCountAtPresent:0;LastBeginSceneCountAtPresent=beginNow;if(GameplayActive()){if(beginDelta>1)++MultiBeginScenePresents;MaxBeginScenesPerPresent=std::max(MaxBeginScenesPerPresent,beginDelta);}

			const bool stereoRequested=StereoWanted();
			const std::uint32_t pendingFrameId=stereoRequested?NextStereoFrameId():0;
			const bool stereoFrameEligible=
				stereoRequested&&FrameHadWorldStereo&&FrameHadDuplicatedDraw&&
				!FrameRightDrawFailed&&!FrameStereoIncomplete&&
				FrameStereoPoseSequence&&FrameStereoMetadata.valid&&
				EnsureStereoResources(device);

			bool composedStereo=false;
			bool directTransport=false;
			bool directOnlyHold=false;
            R7AtomicPresentTicket atomicPair{};
			std::uint32_t pendingPoseSequence=0;

			auto markDirectOnlyHold=[&]()
			{
				if(directOnlyHold)return;
				directOnlyHold=true;
				++DirectTransportFallbacks;
				if(!FirstDirectDeferredLogged)
				{
					FirstDirectDeferredLogged=true;
					spdlog::warn("VR DIRECT-ONLY: shared-eye frame deferred without blocking; incomplete handles are never published and OpenXR reuses the last safe projection");
				}
			};

			if(stereoFrameEligible)
			{
				if(HostDirectTransportReady()){
					directTransport=ResolveDirectTransport(device,pendingFrameId);
                    if(directTransport)atomicPair=R7CaptureAtomicPresent(pendingFrameId);
                }

				if(directTransport)
				{
					composedStereo=true;
					pendingPoseSequence=FrameStereoPoseSequence;
					if(!FirstDirectTransportLogged)
					{
						FirstDirectTransportLogged=true;
						spdlog::info("VR stereo: 4-slot direct GPU transport uses bounded post-Present completion; source eye={}x{}",BackBufferDesc.Width,BackBufferDesc.Height);
					}
				}
				else if(Settings::VRDirectGpuOnly && Settings::VRHmdlessDebugMode == 0)
				{
					markDirectOnlyHold();
				}
				else if(ComposeSbs(device))
				{
					++StereoComposeSuccess;
					composedStereo=true;
					pendingPoseSequence=FrameStereoPoseSequence;
					++DirectTransportFallbacks;
					if(!FirstDirectFallbackLogged)
					{
						FirstDirectFallbackLogged=true;
						spdlog::warn("VR stereo: direct transport not ready; keeping SBS/Desktop Duplication fallback");
					}
				}
				else
				{
					++StereoComposeFailure;
					PoisonFrame(OutRunVR::StereoFailureComposeFailed);
				}
			}

			MaybeLogSummary();
			LARGE_INTEGER presentStart{};
			QueryPerformanceCounter(&presentStart);

			// Never advertise DirectGPU handles before their event query completes.
			// The classic path keeps its existing pre-Present correlation marker.
			if(OutRunVR::DirectGpuHold::PublishPrePresentMono(
					stereoRequested,directTransport,directOnlyHold))
				PublishRenderFrame(OutRunVR::StereoSbsFallbackMono,pendingFrameId,pendingPoseSequence,presentStart.QuadPart,FrameFailureReason,nullptr,true,false);

            const auto stockReserve=R7PrepareAtomicPresentFallback(device,atomicPair);
			const HRESULT hr=[&](){
                R7ExpectedPhysicalPresentScope scope(device,static_cast<bool>(atomicPair));
                return PresentHook.stdcall<HRESULT>(device,sourceRect,destRect,destWindowOverride,dirtyRegion);
            }();

			if(directTransport)
			{
				if(SUCCEEDED(hr)&&(atomicPair||DirectTransportFrameReadyAfterPresent(pendingFrameId)))
				{
					if(!atomicPair)++DirectTransportFrames;
				}
				else
				{
					directTransport=false;
					composedStereo=false;
					markDirectOnlyHold();
				}
			}

            if(composedStereo&&SUCCEEDED(hr)&&!FrameStereoIncomplete&&atomicPair){
                if(R7PublishAtomicPairOrStock(device,atomicPair,stockReserve,pendingPoseSequence,presentStart.QuadPart))
                    ++DirectTransportFrames;
                else{directTransport=false;composedStereo=false;markDirectOnlyHold();}
            }
            if(composedStereo&&SUCCEEDED(hr)&&!FrameStereoIncomplete&&directTransport&&!atomicPair&&
                !PublishRenderFrame(OutRunVR::StereoSbsActive,pendingFrameId,pendingPoseSequence,presentStart.QuadPart,
                    OutRunVR::StereoFailureNone,&FrameStereoMetadata,false,true)){
                directTransport=false;composedStereo=false;markDirectOnlyHold();
            }
			if(composedStereo&&SUCCEEDED(hr)&&!FrameStereoIncomplete)
			{
				PublishStereoState(OutRunVR::StereoSbsActive,true,pendingPoseSequence,pendingFrameId);
				if(!atomicPair&&!directTransport)PublishRenderFrame(OutRunVR::StereoSbsActive,pendingFrameId,pendingPoseSequence,presentStart.QuadPart,OutRunVR::StereoFailureNone,&FrameStereoMetadata,false,false);
				if(!FirstStereoActiveLogged)
				{
					FirstStereoActiveLogged=true;
					spdlog::info("VR stereo: TRUE STEREO active; transport={} sourceEye={}x{} PC={}",directTransport?"verified D3D9Ex->D3D11 ring":"SBS Desktop Duplication",BackBufferDesc.Width,BackBufferDesc.Height,(directTransport&&HostDirectTransportReady())?"left-eye mirror":"SBS fallback");
				}
			}
			else if(!(directOnlyHold&&stereoFrameEligible&&SUCCEEDED(hr)))
			{
				if(FAILED(hr)&&FrameFailureReason==OutRunVR::StereoFailureNone)PoisonFrame(OutRunVR::StereoFailurePresentFailed);
				const std::uint32_t fallback=stereoRequested?OutRunVR::StereoSbsFallbackMono:OutRunVR::StereoDisabled;
				PublishStereoState(fallback,false,0,0);
				PublishRenderFrame(fallback,0,0,presentStart.QuadPart,FrameFailureReason,nullptr);
			}
			// A transient DirectGPU miss in direct-only mode deliberately leaves the
			// previous valid stereo metadata intact. The host already owns/reuses the
			// last released OpenXR projection, avoiding a black/corrupt mode flip.

			OutRunVRRenderer::NotifyGamePresent();
			OutRunVR::Pacing::GamePresentComplete();
            MaybeLogCockpitSkyProbe(stereoRequested,composedStereo,
                directTransport,hr);
			FrameHadDuplicatedDraw=false;FrameHadWorldStereo=false;FrameRightDrawFailed=false;FrameStereoIncomplete=false;FramePoseMismatchLogged=false;FrameFailureReason=OutRunVR::StereoFailureNone;FrameStereoPoseSequence=0;FrameStereoMetadata={};ExternalAtomicReplayEpoch=0;if(++PresentEpoch==0)PresentEpoch=1;return hr;
		}

		HRESULT __stdcall ResetDest(IDirect3DDevice9*device,D3DPRESENT_PARAMETERS*params){if(!StereoBaseCallbacksArmed.load(std::memory_order_acquire)||!IsGameDevice(device))return ResetHook.stdcall<HRESULT>(device,params);R7ResetNotificationScope notification;const auto previousDepthGeneration=R7AutomaticDepthGeneration;InvalidateTrackedRenderStates();notification.Notify();R7ForgetAutomaticDepthProof();ReleaseStereoResources();AuxRenderTargetActive={};ActiveOcclusionQueries.store(0,std::memory_order_release);CurrentVertexShaderIdentity.store(0,std::memory_order_release);VertexShaderSerial.store(0,std::memory_order_release);LastStereoWanted=false;RightStencilSynchronized=true;FramePoseMismatchLogged=false;FirstMainDepthReuseLogged=false;FirstMainClearLogged=false;FirstDepthBootstrapLogged=false;PresentEpoch=1;QuestNativePairLatch={};LastMainDepthClearStamp.Invalidate();LastMainDepthClearZ=1.0f;LastMainDepthClearStencil=0;LastMainDepthClearDesc={};LastBeginSceneCountAtPresent=OutRunVRRenderer::GetBeginSceneCallCount();FrameStereoIncomplete=false;FrameFailureReason=OutRunVR::StereoFailureNone;FrameStereoMetadata={};PublishStereoState(OutRunVR::StereoDisabled,false,0,0);PublishRenderFrame(OutRunVR::StereoDisabled,0,0,0,OutRunVR::StereoFailureNone,nullptr);HRESULT hr=D3DERR_INVALIDCALL;if(OutRunVRD3D9ExUpgradeR13::IsCompatDevice(device)){if(!OutRunVRD3D9ExUpgradeR13::ResetCompatDevice(device,params,hr)){spdlog::error("VR stereo: promoted D3D9Ex device lost ResetEx fallback ownership");return D3DERR_INVALIDCALL;}if(notification.outermost&&SUCCEEDED(hr))R7RevalidateRetainedAutomaticDepth(device,previousDepthGeneration);}else {hr=ResetHook.stdcall<HRESULT>(device,params);if(SUCCEEDED(hr))R7CaptureFreshAutomaticDepth(device);}if(SUCCEEDED(hr)){PrimeTrackedRenderStates(device);EnsureStereoResources(device);}return hr;}

		constexpr std::uint32_t StereoInstallPending = 0;
		constexpr std::uint32_t StereoInstallReady = 1;
		constexpr std::uint32_t StereoInstallFailed = 2;
		std::atomic<std::uint32_t> StereoInstallState{StereoInstallPending};
		std::atomic<IDirect3DDevice9*> StereoInstalledDevice{nullptr};
		std::mutex StereoInstallMutex;

		void RollbackStereoHooks() noexcept
		{
			StereoBaseCallbacksArmed.store(false, std::memory_order_release);
			QueryIssueHook = {};
			CreateQueryHook = {};
			SetVertexShaderHook = {};
			SetRenderStateHook = {};
			DrawIndexedPrimitiveUPHook = {};
			DrawPrimitiveUPHook = {};
			DrawIndexedPrimitiveHook = {};
			DrawPrimitiveHook = {};
			ClearHook = {};
			SetDepthStencilSurfaceHook = {};
			ColorFillHook = {};
			StretchRectHook = {};
			UpdateSurfaceHook = {};
            R7CandidateReadbackCovered=false;CandidateReadbackHook={};
            R7AuxiliaryCreationCovered=false;R7AuxiliaryFill={};++R7AuxiliaryContentSerial;
            R7AuxiliaryTextureCovered=false;
            CandidateAuxTextureUpdateHook={};CandidateAuxTextureCreateHook={};
            CandidateAuxRectPatchHook={};CandidateAuxTriPatchHook={};
            CandidateAuxComposeHook={};CandidateAuxCreateExHook={};CandidateAuxCreateHook={};
			CreateDepthRetentionExHook = {};
			CreateDepthRetentionHook = {};
			SetRenderTargetHook = {};
			R7CandidatePresentBoundaryCovered=false;
			CandidatePresentExHook = {};
            R7CandidateResetBoundaryCovered=false;
            CandidateResetExHook={};
            R7CandidateSwapChainPresentTarget=nullptr;
            R7CandidateAdditionalChainSeen=false;
            CandidateAdditionalSwapChainHook={};
            CandidateSwapChainPresentHook={};
			PresentHook = {};
			ResetHook = {};
			StereoInstalledDevice.store(nullptr, std::memory_order_release);
		}

		bool InstallStereoHooks(IDirect3DDevice9*device,bool freshDevice=false)
		{
			std::lock_guard<std::mutex> installLock(StereoInstallMutex);
			if(StereoInstallState.load(std::memory_order_acquire)==StereoInstallReady)
				return StereoInstalledDevice.load(std::memory_order_acquire)==device;
			if(!device)
			{
				StereoInstallState.store(StereoInstallFailed,std::memory_order_release);
				return false;
			}
			void**vtable=*reinterpret_cast<void***>(device);
			if(!vtable)
			{
				StereoInstallState.store(StereoInstallFailed,std::memory_order_release);
				return false;
			}
			StereoInstallState.store(StereoInstallPending,std::memory_order_release);
			StereoBaseCallbacksArmed.store(false,std::memory_order_release);
			const auto disabled=safetyhook::InlineHook::StartDisabled;
			ResetHook=safetyhook::create_inline(vtable[ResetVtableIndex],ResetDest,disabled);
			PresentHook=safetyhook::create_inline(vtable[PresentVtableIndex],PresentDest,disabled);
			UpdateSurfaceHook=safetyhook::create_inline(vtable[UpdateSurfaceVtableIndex],UpdateSurfaceDest,disabled);
			StretchRectHook=safetyhook::create_inline(vtable[StretchRectVtableIndex],StretchRectDest,disabled);
			ColorFillHook=safetyhook::create_inline(vtable[ColorFillVtableIndex],ColorFillDest,disabled);
			SetRenderTargetHook=safetyhook::create_inline(vtable[SetRenderTargetVtableIndex],SetRenderTargetDest,disabled);
			SetDepthStencilSurfaceHook=safetyhook::create_inline(vtable[SetDepthStencilSurfaceVtableIndex],SetDepthStencilSurfaceDest,disabled);
			ClearHook=safetyhook::create_inline(vtable[ClearVtableIndex],ClearDest,disabled);
			DrawPrimitiveHook=safetyhook::create_inline(vtable[DrawPrimitiveVtableIndex],DrawPrimitiveDest,disabled);
			DrawIndexedPrimitiveHook=safetyhook::create_inline(vtable[DrawIndexedPrimitiveVtableIndex],DrawIndexedPrimitiveDest,disabled);
			DrawPrimitiveUPHook=safetyhook::create_inline(vtable[DrawPrimitiveUPVtableIndex],DrawPrimitiveUPDest,disabled);
			DrawIndexedPrimitiveUPHook=safetyhook::create_inline(vtable[DrawIndexedPrimitiveUPVtableIndex],DrawIndexedPrimitiveUPDest,disabled);
			SetRenderStateHook=safetyhook::create_inline(vtable[SetRenderStateVtableIndex],SetRenderStateDest,disabled);
			SetVertexShaderHook=safetyhook::create_inline(vtable[SetVertexShaderVtableIndex],SetVertexShaderDest,disabled);
			CreateQueryHook=safetyhook::create_inline(vtable[CreateQueryVtableIndex],CreateQueryDest,disabled);
			if(!ResetHook||!PresentHook||!UpdateSurfaceHook||!StretchRectHook||!ColorFillHook||!SetRenderTargetHook||!SetDepthStencilSurfaceHook||!ClearHook||!DrawPrimitiveHook||!DrawIndexedPrimitiveHook||!DrawPrimitiveUPHook||!DrawIndexedPrimitiveUPHook||!SetRenderStateHook||!SetVertexShaderHook||!CreateQueryHook)
			{
				RollbackStereoHooks();
				StereoInstallState.store(StereoInstallFailed,std::memory_order_release);
				spdlog::error("VR stereo: D3D9 hook transaction was partial; all base hooks rolled back immediately");
				return false;
			}
			SafetyHookInline*baseHooks[]{&UpdateSurfaceHook,&StretchRectHook,&ColorFillHook,&SetRenderTargetHook,&SetDepthStencilSurfaceHook,&SetRenderStateHook,&SetVertexShaderHook,&CreateQueryHook,&ClearHook,&DrawPrimitiveHook,&DrawIndexedPrimitiveHook,&DrawPrimitiveUPHook,&DrawIndexedPrimitiveUPHook,&PresentHook,&ResetHook};
			for(auto*hook:baseHooks)
			{
				if(!hook->enable().has_value())
				{
					RollbackStereoHooks();
					StereoInstallState.store(StereoInstallFailed,std::memory_order_release);
					spdlog::error("VR stereo: disabled-first D3D9 hook transaction could not be enabled completely; callbacks remain disarmed");
					return false;
				}
			}
            // Candidate provenance is optional: failure must not disable
            // the established stock stereo renderer. No new hook in v0.03 mode.
            if(Settings::VRExternalFerrariTest||Settings::VRF50ExternalModel){
                CandidateReadbackHook=safetyhook::create_inline(
                    vtable[GetRenderTargetDataVtableIndex],CandidateReadbackDest,disabled);
                if(CandidateReadbackHook&&CandidateReadbackHook.enable().has_value())
                    R7CandidateReadbackCovered=true;
                else CandidateReadbackHook={};
                CreateDepthRetentionHook=safetyhook::create_inline(
                    vtable[CreateDepthStencilSurfaceVtableIndex],CreateDepthRetentionDest,disabled);
                if(CreateDepthRetentionHook&&!CreateDepthRetentionHook.enable().has_value())
                    CreateDepthRetentionHook={};
                // Query the real Ex interface before indexing its extended
                // vtable. If identity/target is ambiguous, leave it unhooked.
                IDirect3DDevice9Ex* ex=nullptr;
                const HRESULT exQuery=device->QueryInterface(
                    __uuidof(IDirect3DDevice9Ex),reinterpret_cast<void**>(&ex));
                if(CreateDepthRetentionHook&&SUCCEEDED(exQuery)&&
                    ex&&static_cast<IDirect3DDevice9*>(ex)==device){
                    void** exTable=*reinterpret_cast<void***>(ex);
                    if(exTable&&exTable[CreateDepthStencilSurfaceExVtableIndex]&&
                        exTable[CreateDepthStencilSurfaceExVtableIndex]!=vtable[CreateDepthStencilSurfaceVtableIndex]){
                        CreateDepthRetentionExHook=safetyhook::create_inline(
                            exTable[CreateDepthStencilSurfaceExVtableIndex],CreateDepthRetentionExDest,disabled);
                        if(CreateDepthRetentionExHook&&!CreateDepthRetentionExHook.enable().has_value())
                            CreateDepthRetentionExHook={};
                    }
                }
                // With only a base hook on an Ex device, a direct Ex call
                // could delegate into base and impersonate the outer API.
                // Retire the base hook too unless classic D3D9 is confirmed.
                if(!CreateDepthRetentionExHook&&(exQuery!=E_NOINTERFACE||ex))
                    CreateDepthRetentionHook={};
                // Classic devices have only base Present; Ex must also own
                // the direct entrypoint. If optional installation fails, the
                // established renderer continues but candidate seeding stops.
                R7CandidatePresentBoundaryCovered=exQuery==E_NOINTERFACE&&!ex;
                if(SUCCEEDED(exQuery)&&ex&&static_cast<IDirect3DDevice9*>(ex)==device){
                    void** exTable=*reinterpret_cast<void***>(ex);
                    void* target=exTable?exTable[PresentExVtableIndex]:nullptr;
                    // Reject shared entrypoints with incompatible signatures.
                    for(unsigned slot=0;target&&slot<119;++slot)
                        if(target==vtable[slot])target=nullptr;
                    if(target&&target!=exTable[CreateDepthStencilSurfaceExVtableIndex]){
                        CandidatePresentExHook=safetyhook::create_inline(
                            target,R7CandidatePresentExDest,disabled);
                        if(CandidatePresentExHook&&!CandidatePresentExHook.enable().has_value())
                            CandidatePresentExHook={};
                        R7CandidatePresentBoundaryCovered=static_cast<bool>(CandidatePresentExHook);
                    }
                }
                R7CandidateResetBoundaryCovered=exQuery==E_NOINTERFACE&&!ex;
                if(SUCCEEDED(exQuery)&&ex&&static_cast<IDirect3DDevice9*>(ex)==device){
                    void** exTable=*reinterpret_cast<void***>(ex);
                    void* target=exTable?exTable[ResetExVtableIndex]:nullptr;
                    // Reject ABI aliases with any other base/Ex entrypoint.
                    for(unsigned slot=0;target&&slot<134;++slot)
                        if(slot!=ResetExVtableIndex&&target==exTable[slot])target=nullptr;
                    if(target){
                        CandidateResetExHook=safetyhook::create_inline(
                            target,R7CandidateResetExDest,disabled);
                        if(CandidateResetExHook&&!CandidateResetExHook.enable().has_value())
                            CandidateResetExHook={};
                        R7CandidateResetBoundaryCovered=static_cast<bool>(CandidateResetExHook);
                    }
                }
                // Optional writer coverage: base 28, Ex 129 and ComposeRects 120.
                // Reject incompatible vtable aliases; any installation failure
                // leaves the established renderer and unknown-source fallback intact.
                auto uniqueTarget=[](void** table,unsigned index,unsigned count)->void*{
                    if(!table||!table[index])return nullptr;
                    void* p=table[index];
                    for(unsigned i=0;i<count;++i)if(i!=index&&table[i]==p)return nullptr;
                    return p;
                };
                const bool classic=exQuery==E_NOINTERFACE&&!ex;
                const bool sameEx=SUCCEEDED(exQuery)&&ex&&static_cast<IDirect3DDevice9*>(ex)==device;
                void** auxTable=sameEx?*reinterpret_cast<void***>(ex):vtable;
                void* baseAux=(classic||sameEx)?uniqueTarget(auxTable,28,sameEx?134u:119u):nullptr;
                void* exAux=sameEx?uniqueTarget(auxTable,129,134):nullptr;
                void* compose=sameEx?uniqueTarget(auxTable,120,134):nullptr;
                void* rectPatch=(classic||sameEx)?uniqueTarget(auxTable,115,sameEx?134u:119u):nullptr;
                void* triPatch=(classic||sameEx)?uniqueTarget(auxTable,116,sameEx?134u:119u):nullptr;
                if(baseAux&&rectPatch&&triPatch&&(!sameEx||(exAux&&compose&&baseAux==vtable[28]&&rectPatch==vtable[115]&&triPatch==vtable[116]))){
                    CandidateAuxRectPatchHook=safetyhook::create_inline(rectPatch,R7AuxiliaryRectPatchDest,disabled);
                    CandidateAuxTriPatchHook=safetyhook::create_inline(triPatch,R7AuxiliaryTriPatchDest,disabled);
                    CandidateAuxCreateHook=safetyhook::create_inline(baseAux,R7AuxiliaryCreateDest,disabled);
                    if(sameEx){
                        CandidateAuxCreateExHook=safetyhook::create_inline(exAux,R7AuxiliaryCreateExDest,disabled);
                        CandidateAuxComposeHook=safetyhook::create_inline(compose,R7AuxiliaryComposeDest,disabled);
                    }
                    R7AuxiliaryCreationCovered=CandidateAuxCreateHook&&CandidateAuxRectPatchHook&&CandidateAuxTriPatchHook&&
                        (classic||(CandidateAuxCreateExHook&&CandidateAuxComposeHook))&&
                        CandidateAuxCreateHook.enable().has_value()&&CandidateAuxRectPatchHook.enable().has_value()&&
                        CandidateAuxTriPatchHook.enable().has_value()&&
                        (classic||(CandidateAuxCreateExHook.enable().has_value()&&CandidateAuxComposeHook.enable().has_value()));
                    if(!R7AuxiliaryCreationCovered){
                        CandidateAuxRectPatchHook={};CandidateAuxTriPatchHook={};
                        CandidateAuxComposeHook={};CandidateAuxCreateExHook={};CandidateAuxCreateHook={};
                    }
                }
                // Base CreateTexture=23, UpdateTexture=31. Keep the old
                // standalone path usable if these optional hooks are absent.
                void* textureCreate=(classic||sameEx)?uniqueTarget(auxTable,23,sameEx?134u:119u):nullptr;
                void* textureUpdate=(classic||sameEx)?uniqueTarget(auxTable,31,sameEx?134u:119u):nullptr;
                if(R7AuxiliaryCreationCovered&&textureCreate&&textureUpdate&&
                    textureCreate==vtable[23]&&textureUpdate==vtable[31]){
                    CandidateAuxTextureCreateHook=safetyhook::create_inline(textureCreate,R7AuxiliaryTextureCreateDest,disabled);
                    CandidateAuxTextureUpdateHook=safetyhook::create_inline(textureUpdate,R7AuxiliaryTextureUpdateDest,disabled);
                    R7AuxiliaryTextureCovered=CandidateAuxTextureCreateHook&&CandidateAuxTextureUpdateHook&&
                        CandidateAuxTextureCreateHook.enable().has_value()&&CandidateAuxTextureUpdateHook.enable().has_value();
                    if(!R7AuxiliaryTextureCovered){
                        CandidateAuxTextureUpdateHook={};CandidateAuxTextureCreateHook={};
                    }
                }
                ReleaseCom(ex);
                void* chainTarget=R7GetImplicitChainPresentTarget(device);
                void* additionalTarget=vtable[CreateAdditionalSwapChainVtableIndex];
                // Device and chain callbacks have different ABI signatures.
                for(unsigned slot=0;slot<119;++slot){
                    if(chainTarget&&chainTarget==vtable[slot])chainTarget=nullptr;
                    if(slot!=CreateAdditionalSwapChainVtableIndex&&additionalTarget==vtable[slot])
                        additionalTarget=nullptr;
                }
                if(chainTarget&&additionalTarget){
                    CandidateSwapChainPresentHook=safetyhook::create_inline(
                        chainTarget,R7CandidateSwapChainPresentDest,disabled);
                    CandidateAdditionalSwapChainHook=safetyhook::create_inline(
                        additionalTarget,R7CandidateAdditionalSwapChainDest,disabled);
                    if(CandidateSwapChainPresentHook&&CandidateAdditionalSwapChainHook&&
                        CandidateSwapChainPresentHook.enable().has_value()&&
                        CandidateAdditionalSwapChainHook.enable().has_value())
                        R7CandidateSwapChainPresentTarget=chainTarget;
                    else{
                        CandidateAdditionalSwapChainHook={};
                        CandidateSwapChainPresentHook={};
                    }
                }
                if(freshDevice)R7CaptureFreshAutomaticDepth(device);
            }
			IDirect3DVertexShader9*shader=nullptr;
			if(SUCCEEDED(device->GetVertexShader(&shader))&&shader)
			{
				CurrentVertexShaderIdentity.store(reinterpret_cast<std::uintptr_t>(shader),std::memory_order_release);
				VertexShaderSerial.store(1,std::memory_order_release);
				shader->Release();
			}
			PrimeTrackedRenderStates(device);
			IDirect3DQuery9*queryProbe=nullptr;
			if(SUCCEEDED(device->CreateQuery(D3DQUERYTYPE_OCCLUSION,&queryProbe))&&queryProbe)queryProbe->Release();
			InitializeAuxRenderTargetState(device);
			LastBeginSceneCountAtPresent=OutRunVRRenderer::GetBeginSceneCallCount();
			EnsureSharedState();
			EnsureRenderFrameState();
			// Resource creation is intentionally deferred beyond CreateDevice exposure.
			// D3D9Ex still installs Reset/Present ownership synchronously, but private
			// eye/backbuffer resources are first created only by the final R23 Present
			// owner after a successful real game Present.
			StereoInstalledDevice.store(device,std::memory_order_release);
			StereoBaseCallbacksArmed.store(true,std::memory_order_release);
			StereoInstallState.store(StereoInstallReady,std::memory_order_release);
			spdlog::info("VR stereo: D3D9 full-eye renderer installed (Reset/Present/RT/Depth/Clear/Draw*/RenderState/VS/CreateQuery); disabled-first callbacks armed atomically at the behavior boundary; R42 render-state shadow validates every 16 reads and c64 world checks use game upload shadow");
			return true;
		}

		DWORD WINAPI StereoInstallThread(void*)
		{
			// D3D9Ex devices are installed synchronously on their CreateDevice
			// caller thread. This worker remains only for the classic D3D9 path and
			// exits before touching a synchronously installed promoted device.
			for(int attempt=0;attempt<1200;++attempt)
			{
				if(StereoInstallState.load(std::memory_order_acquire)==StereoInstallReady)
					return 0;
				if(Game::D3DDevice_ptr&&*Game::D3DDevice_ptr)
				{
					if(!InstallStereoHooks(*Game::D3DDevice_ptr))
						spdlog::error("VR stereo: classic-path renderer hook installation failed closed");
					return 0;
				}
				Sleep(100);
			}
			StereoInstallState.store(StereoInstallFailed,std::memory_order_release);
			spdlog::warn("VR stereo: D3D9 device did not appear; stereo hooks not installed");
			return 0;
		}

	}

    // A1/A2 production transaction: use the already replayed scene pair,
    // run the ENTIRE body (and requested dashboard) once per explicit eye,
    // then retain both private depth attachments for subsequent scene replay.
    // Shared A2/A4 admission: reject an unusable pair before native omission.
    bool R7PrepareVehicleEyeTransforms(const OutRunVR::DinoSidecar::ExternalVehicleStageInput& input,
        D3DMATRIX (&eyeView)[2],D3DMATRIX (&eyeProjection)[2]) noexcept
    {
        using namespace OutRunVR::DinoSidecar;
        const auto stereo=FrameStereoMetadata;
        if(!stereo.valid||stereo.poseSequence!=input.pose||
            !MatrixFinite(input.world)||!MatrixFinite(input.centerView)||
            !MatrixFinite(input.centerProjection))return false;
        const auto* nativePair=GetQuestNativeEyePairForPresent(stereo.poseSequence);
        if(!nativePair)return false;
        // Snapshot both eyes before any subsequent native/current callback.
        D3DMATRIX nativeView[2]{};
        for(unsigned eye=0;eye<2;++eye)
            std::memcpy(&nativeView[eye],(*nativePair)[eye],sizeof(nativeView[eye]));
        for(unsigned eye=0;eye<2;++eye){
            if(!MatrixFinite(nativeView[eye]))return false;
            eyeView[eye]=MultiplyMatrix(input.centerView,nativeView[eye]);
            eyeProjection[eye]=ProjectionFromFov(input.centerProjection,stereo.eyeFov[eye]);
        }
        return DistinctFiniteExternalEyeTransforms(&eyeView[0].m[0][0],&eyeView[1].m[0][0],
            &eyeProjection[0].m[0][0],&eyeProjection[1].m[0][0]);
    }

    bool R7VehicleStageAssetsReady(IDirect3DDevice9* device,
        const OutRunVR::DinoSidecar::ExternalVehicleStageInput& input,std::uint64_t epoch) noexcept
    {
        using namespace OutRunVR::DinoSidecar;
        auto& body=GlobalGpu();auto& dash=GlobalDashboardGpu();
        return body.ReadyForCandidateSeed(device,input.slot,input.carId)&&body.HasGlassMeshes()&&
            body.IsolatedCandidateSeedAdmitted(epoch)&&
            (!input.includeDashboard||(dash.ReadyForCandidateSeed(device,FerrariModelSlot::GenericId,input.carId)&&
                dash.IsolatedCandidateSeedAdmitted(epoch)));
    }

    bool R7NativeStageInputMatches(const OutRunVR::DinoSidecar::NativeVehicleStageRaster& saved,
        const OutRunVR::DinoSidecar::ExternalVehicleStageInput& input) noexcept
    {
        return saved.Matches(input);
    }
    OutRunVR::DinoSidecar::NativeVehicleStageRaster R7CaptureNativeStageInput(
        const OutRunVR::DinoSidecar::ExternalVehicleStageInput& input) noexcept
    {
        return OutRunVR::DinoSidecar::NativeVehicleStageRaster::Capture(input);
    }

    // Shared reservation for the actual native admission callbacks and the
    // stage entrypoint. Admission is not permission to rasterize recursively.
    bool& R7NativeAdmissionActive() noexcept {
        static thread_local bool active=false;
        return active;
    }

    OutRunVR::DinoSidecar::IsolatedStageResult StageExternalVehiclePair(
        IDirect3DDevice9* device,
        const OutRunVR::DinoSidecar::ExternalVehicleStageInput& input,
        OutRunVR::DinoSidecar::NativeVehicleStockReplay* ordered,
        OutRunVR::DinoSidecar::IsolatedMeshPass phase) noexcept
    {
        using namespace OutRunVR::DinoSidecar;
        const bool split=ordered!=nullptr;
        if(split!=(phase!=IsolatedMeshPass::All)||R7NativeAdmissionActive()||
            R7VehicleStageInFlight||R7NativeFinishInFlight)return IsolatedStageResult::Unavailable;
        // Reserve before phaseCurrent invokes the ordered stereo witness.
        struct StageScope { StageScope(){R7VehicleStageInFlight=true;}
            ~StageScope(){R7VehicleStageInFlight=false;} } stageScope;
        const auto epoch=PresentEpoch,boundary=R7CandidateBoundarySerial;
        const auto generation=ExternalAtomicCandidates.generation;
        const auto stageSerial=R7AuxiliaryContentSerial;
        // Only fence one physical phase. Native queue draws between opaque
        // and glass legitimately upload their own original WVP.
        const auto writer=OutRunVR::InternalWvp::Serial();
        auto writerCurrent=[&](){return writer==OutRunVR::InternalWvp::Serial();};
        const auto stageStereo=FrameStereoMetadata;
        // Pose sequence alone does not prove the same projection. Pin both
        // eye transforms from admission through the last private raster and restore.
        auto projectionCurrent=[&](){return R7TransportStereoCurrent(stageStereo);};
        const UINT targetCount=ExternalAtomicCandidates.simultaneousTargets;
        const IsolatedVehicleKey stageKey{generation,boundary,epoch,input.nativeFrame,input.pose,input.player};
        const auto preparedInput=R7CaptureNativeStageInput(input);
        const auto nativeCurrent=input.nativeCurrent,publishCurrent=input.publishCurrent;
        auto phaseCurrent=[&](){
            // Even the unsplit stage must use one immutable native sample.
            // Never allow a reentrant owner to change gauge or geometry
            // between individual meshes/eyes under the same frame key.
            if(!stageKey.Same({generation,boundary,epoch,input.nativeFrame,input.pose,input.player})||
                nativeCurrent!=input.nativeCurrent||publishCurrent!=input.publishCurrent||
                !R7NativeStageInputMatches(preparedInput,input))return false;
            if(!split)return true;
            return ActiveNativeVehicleStockReplay==ordered&&ordered->orderedStage&&
                !ordered->failed&&!ordered->group&&!ordered->physicalDepth&&
                !ordered->openRasterTicket&&!ordered->outerRasterScopes&&ordered->key.Same(stageKey)&&
                ordered->StereoAdmitted()&&R7NativeStageInputMatches(ordered->stageRaster,input)&&
                (phase==IsolatedMeshPass::OpaqueOnly?
                    (!ordered->opened&&!ordered->closed&&!ordered->opaqueStaged&&!ordered->glassStaged):
                    (ordered->Ready()&&ordered->opaqueStaged&&!ordered->glassStaged&&ordered->stageRaster.valid));
        };
        if(!phaseCurrent()||R7NativeFinishInFlight||ExternalAtomicCandidates.sceneTransferInFlight||R7ExpectedPhysicalPresentDevice||InternalStereoPass||!IsGameDevice(device)||!GameplayActive()||
            !input.nativeCurrent||!input.nativeFrame||!input.pose||!input.player||
            FrameStereoIncomplete||FrameRightDrawFailed||
            FrameStereoPoseSequence!=input.pose||!FrameStereoMetadata.valid||
            !ExternalAtomicReplayEpoch||ExternalAtomicReplayEpoch!=PresentEpoch||
            !MatrixFinite(input.world)||!MatrixFinite(input.centerView)||
            !MatrixFinite(input.centerProjection)||!TargetIsBackBuffer()||
            !DrawIndexedPrimitiveHook||!SetRenderTargetHook||!SetDepthStencilSurfaceHook||
            epoch!=PresentEpoch||boundary!=R7CandidateBoundarySerial||
            generation!=ExternalAtomicCandidates.generation||stageSerial!=R7AuxiliaryContentSerial||
            !targetCount||targetCount>4||targetCount!=ExternalAtomicCandidates.simultaneousTargets)
            return IsolatedStageResult::Unavailable;
        // A repeated native leaf in the same Present must not blend a
        // second vehicle into the private depth/color pair. Until A4 proves
        // exactly-once ownership, discard this ambiguous candidate.
        if(R7StagedVehicle.present==PresentEpoch&&
            R7StagedVehicle.resource==ExternalAtomicCandidates.generation&&
            R7StagedVehicle.boundary==R7CandidateBoundarySerial){
            R7StagedVehicle={};ExternalAtomicReplayEpoch=0;
            return IsolatedStageResult::Unavailable;
        }
        R7StagedVehicle={};
        auto ownerCurrent=[&](){return ExternalAtomicCandidates.generation==generation&&
            ExternalAtomicCandidates.device==device&&!R7CandidateResetInFlight;};
        auto frameCurrent=[&](){return ownerCurrent()&&writerCurrent()&&PresentEpoch==epoch&&
            R7CandidateBoundarySerial==boundary&&ExternalAtomicReplayEpoch==epoch&&
            R7AuxiliaryContentSerial==stageSerial&&targetCount==ExternalAtomicCandidates.simultaneousTargets&&
            phaseCurrent()&&FrameStereoPoseSequence==input.pose&&projectionCurrent()&&
            stageStereo.poseSequence==input.pose&&!FrameStereoIncomplete&&!FrameRightDrawFailed&&
            !AnyAuxRenderTargetActive()&&!OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire)&&
            ActiveOcclusionQueries.load(std::memory_order_acquire)==0&&
            !OutRunVR::State::StateBlockTracker::Recording();};
        auto current=[&](){return frameCurrent()&&R7VehicleResourcesCurrent(device,input,epoch)&&
            frameCurrent()&&nativeCurrent(input)&&frameCurrent()&&
            R7VehicleResourcesCurrent(device,input,epoch)&&frameCurrent();};
        auto abort=[&](IsolatedStageResult result){
            const bool sameFrame=PresentEpoch==epoch&&ExternalAtomicCandidates.generation==generation&&
                R7CandidateBoundarySerial==boundary;
            if(sameFrame){ExternalAtomicReplayEpoch=0;R7StagedVehicle={};}
            if(result==IsolatedStageResult::DirtyRestore||!ownerCurrent()){
                if(sameFrame){LastMainDepthClearStamp.Invalidate();
                    RightDepthSynchronized=false;RightStencilSynchronized=false;
                    NoteRestoreFailure("external whole vehicle private stage");}
                return IsolatedStageResult::DirtyRestore;
            }
            return IsolatedStageResult::Unavailable;
        };
        auto* const liveColor=TrackedRenderTarget;
        auto* const liveDepth=TrackedDepthStencil;
        if(!liveColor||!liveDepth||liveColor!=ExternalAtomicCandidates.provenLiveColor[0]||
            liveDepth!=ExternalAtomicCandidates.provenLiveDepth[0]||
            RightEyeSurface!=ExternalAtomicCandidates.provenLiveColor[1]||
            RightEyeDepth!=ExternalAtomicCandidates.provenLiveDepth[1])
            return abort(IsolatedStageResult::Unavailable);
        // Capture the physical viewport/scissor once for the whole vehicle.
        // The per-eye seed restores both; a successful setter alone does not
        // prove that a reentrant state-block callback left them installed.
        D3DVIEWPORT9 originalViewport{};RECT originalScissor{};
        // Do not invoke a native validation callback until the live raster
        // is anchored and StageScope excludes recursive stage admission.
        if(!frameCurrent()||FAILED(device->GetViewport(&originalViewport))||!frameCurrent()||
            FAILED(device->GetScissorRect(&originalScissor))||!frameCurrent())
            return abort(IsolatedStageResult::Unavailable);
        auto restoreCurrent=[&](){return ownerCurrent()&&PresentEpoch==epoch&&R7CandidateBoundarySerial==boundary;};
        // The stage has no authority to write c64. Preserve the physical
        // phase baseline across private RT/depth bind and final COM release.
        // Native writes between separate ordered phases remain legal.
        std::array<float,16> phaseWvp{};
        if(!frameCurrent()||FAILED(device->GetVertexShaderConstantF(64,phaseWvp.data(),4))||!frameCurrent())
            return abort(IsolatedStageResult::Unavailable);
        auto wvpEscaped=[&](){
            if(!restoreCurrent()||!writerCurrent())return false;
            std::array<float,16> actual{};
            const HRESULT hr=device->GetVertexShaderConstantF(64,actual.data(),4);
            // A newer native writer is not an old-stage restore mismatch.
            return restoreCurrent()&&writerCurrent()&&
                (FAILED(hr)||std::memcmp(actual.data(),phaseWvp.data(),sizeof(phaseWvp))!=0);
        };
        auto verifyLiveRestore=[&](){
            return restoreCurrent()&&ExternalAtomicCandidates.simultaneousTargets==targetCount&&
                R7VerifyNativeOuterRestore(device,liveColor,liveDepth,originalViewport,generation,&originalScissor)&&
                restoreCurrent()&&ExternalAtomicCandidates.simultaneousTargets==targetCount;
        };
        // Read WVP before the attachment proof; a reentrant getter can
        // change the stock RT graph even if the returned c64 bytes match.
        auto liveEscaped=[&](){return restoreCurrent()&&
            (wvpEscaped()||!verifyLiveRestore())&&restoreCurrent();};
        if(liveEscaped())return abort(IsolatedStageResult::DirtyRestore);
        if(!frameCurrent())return abort(IsolatedStageResult::Unavailable);
        // The first native callback and all subsequent asset/eye admission
        // must leave the original live graph untouched, even on decline.
        auto declinePrepared=[&](){
            return abort(liveEscaped()?IsolatedStageResult::DirtyRestore:IsolatedStageResult::Unavailable);
        };
        // The prepared callback supplies only native center matrices.
        // Reuse R7's verified Quest native inverse pair for the SAME pose,
        // not caller-supplied arbitrary eye offsets or per-mesh relatching.
        D3DMATRIX eyeView[2]{},eyeProjection[2]{};
        if(!current()||!R7PrepareVehicleEyeTransforms(input,eyeView,eyeProjection)||!current())
            return declinePrepared();
        auto& body=GlobalGpu();auto& dash=GlobalDashboardGpu();
        // Asset loading is forbidden after original body omission.
        if(!R7VehicleStageAssetsReady(device,input,epoch)||!current())
            return declinePrepared();
        if(liveEscaped())return abort(IsolatedStageResult::DirtyRestore);
        if(!frameCurrent())return abort(IsolatedStageResult::Unavailable);
        // The selected body generation owns these immutable coverage masks.
        // Snapshot once for both eyes; do not rescan CPU bindings inside
        // private raster callbacks. A generation change still vetoes current().
        const unsigned embeddedNeedles=input.includeDashboard?body.HasEmbeddedSpeedAndRpm():0u;
        const unsigned embeddedGear=input.includeDashboard?body.EmbeddedGearMask():0u;
        const bool mergedGlass=input.includeDashboard&&dash.HasGlassMeshes();
        // Build both eye plans before the first private write. A malformed
        // plan cannot draw LEFT before failing RIGHT. Equal depths use the
        // encoded source index as a stable cross-owner tie break.
        std::array<GlassDepthItem,MaxGroups*2u> merged[2]{};
        unsigned mergedCount[2]{};
        if(mergedGlass){
            for(unsigned eye=0;eye<2;++eye){
                if(!current()||!body.CollectIsolatedGlass(input.world,eyeView[eye],eyeProjection[eye],
                    input.dashboard,0,0,merged[eye].data(),MaxGroups*2u,mergedCount[eye])||
                    !dash.CollectIsolatedGlass(input.world,eyeView[eye],eyeProjection[eye],
                    input.dashboard,embeddedNeedles,embeddedGear,merged[eye].data(),MaxGroups*2u,mergedCount[eye])||
                    !current())return declinePrepared();
                if(phase!=IsolatedMeshPass::OpaqueOnly)
                    SortGlassBackToFront(merged[eye].data(),mergedCount[eye]);
            }
            if(mergedCount[0]!=mergedCount[1])return declinePrepared();
        }
        if(!current())return declinePrepared();
        D3DVIEWPORT9 rasterViewport=originalViewport;
        RECT rasterScissor=originalScissor;
        static_assert(sizeof(eyeView)==sizeof(NativeVehicleStageRaster::view));
        static_assert(sizeof(eyeProjection)==sizeof(NativeVehicleStageRaster::projection));
        // Admission already proved these exact transforms before the stock
        // callback. Neither opaque nor glass may silently adopt a new pair.
        if(split&&(std::memcmp(ordered->stageRaster.view,eyeView,sizeof(eyeView))||
            std::memcmp(ordered->stageRaster.projection,eyeProjection,sizeof(eyeProjection))))
            return abort(IsolatedStageResult::Unavailable);
        if(phase==IsolatedMeshPass::GlassOnly){
            const auto& saved=ordered->stageRaster;
            rasterViewport={saved.viewport[0],saved.viewport[1],saved.viewport[2],saved.viewport[3],saved.minZ,saved.maxZ};
            rasterScissor={saved.scissor[0],saved.scissor[1],saved.scissor[2],saved.scissor[3]};
        }
        auto verifyAttachments=[&](IDirect3DSurface9* color,IDirect3DSurface9* depth,auto&& check){
            // The same physical graph proof as auxiliary producer/restore:
            // reject a changed MRT capacity and read depth after every color.
            IDirect3DSurface9* colors[4]{color,nullptr,nullptr,nullptr};
            return depth&&R7VerifyAuxiliaryOutputGraph(device,targetCount,colors,depth,check);
        };
        // The final geometry getter can synchronously change RT0, Z or MRT
        // without rasterizing. Recheck physical attachments after both geometry
        // getters before authorizing a private DIP or handing stock state back.
        auto verifyRaster=[&](IDirect3DSurface9* color,IDirect3DSurface9* depth,
            const D3DVIEWPORT9& expectedVp,const RECT& expectedClip,auto&& check,
            void* materialContext,IsolatedEyeRaster::MaterialCheck material){
            D3DVIEWPORT9 vp{};RECT scissor{};
            // The first physical output scan may reenter a driver owner and
            // alter a material. Check material after that scan, but retain the
            // final viewport/scissor and attachment proof after material.
            return verifyAttachments(color,depth,check)&&
                (!material||material(materialContext))&&check()&&
                SUCCEEDED(device->GetViewport(&vp))&&check()&&
                SUCCEEDED(device->GetScissorRect(&scissor))&&check()&&
                std::memcmp(&vp,&expectedVp,sizeof(vp))==0&&
                std::memcmp(&scissor,&expectedClip,sizeof(scissor))==0&&
                verifyAttachments(color,depth,check);
        };
        const auto result=StageWholeIsolatedVehicle(current,[&](unsigned eye){
            using Check=decltype(current);
            // Non-capturing raster thunk shares the physical attachment
            // proof with the final live-state readback.
            auto verifyPrivate=[&](IDirect3DSurface9* color,IDirect3DSurface9* depth,
                void* materialContext,IsolatedEyeRaster::MaterialCheck material){
                // The native/asset callbacks were checked immediately before
                // this physical readback. Do not invoke them between the final
                // attachment proof and the actual draw.
                // Material GetTexture/Release may retire either resource
                // owner without changing the D3D attachment generation.
                // Recheck both GPU owners at every physical graph boundary,
                // without invoking another native callback.
                auto rasterCurrent=[&](){return frameCurrent()&&
                    R7VehicleResourcesCurrent(device,input,epoch)&&frameCurrent();};
                return current()&&verifyRaster(color,depth,rasterViewport,rasterScissor,
                    rasterCurrent,materialContext,material);
            };
            // A saved StateBlock covers the entire GPU pipeline. On a
            // retired boundary it may only be applied while the old private
            // graph still owns the device. No extra reads in the hot path.
            auto restorePrivate=[&](IDirect3DSurface9* color,IDirect3DSurface9* depth){
                if(!ownerCurrent())return false;
                if(restoreCurrent())return true;
                const auto recoveryEpoch=PresentEpoch,recoveryBoundary=R7CandidateBoundarySerial;
                auto recovery=[&](){return ownerCurrent()&&PresentEpoch==recoveryEpoch&&
                    R7CandidateBoundarySerial==recoveryBoundary&&ExternalAtomicReplayEpoch!=PresentEpoch;};
                return verifyRaster(color,depth,rasterViewport,rasterScissor,recovery,nullptr,nullptr);
            };
            using Verify=decltype(verifyPrivate);
            using Restore=decltype(restorePrivate);
            struct RasterContext {
                IDirect3DDevice9* device;
                IDirect3DSurface9 *color,*depth;
                Check* check;
                Restore* restore;
                Verify* verify;
            } ctx{device,ExternalAtomicCandidates.eyes[eye].color,
                ExternalAtomicCandidates.eyes[eye].depth,&current,&restorePrivate,&verifyPrivate};
            IsolatedEyeRaster raster{&ctx,
                [](void* opaque) noexcept {
                    auto& c=*static_cast<RasterContext*>(opaque);
                    return (*c.check)();
                },
                [](void* opaque) noexcept {
                    auto& c=*static_cast<RasterContext*>(opaque);
                    return (*c.restore)(c.color,c.depth);
                },
                [](void* opaque,UINT vertices,UINT triangles,void* materialContext,
                    IsolatedEyeRaster::MaterialCheck material) noexcept -> HRESULT {
                    auto& c=*static_cast<RasterContext*>(opaque);
                    if(!vertices||!triangles||!material)return E_FAIL;
                    // One bounded material proof per DIP, between the
                    // initial output scan and final RT/depth/geometry proof.
                    if(!(*c.verify)(c.color,c.depth,materialContext,material))return E_FAIL;
                    const HRESULT hr=DrawIndexedPrimitiveHook.stdcall<HRESULT>(
                        c.device,D3DPT_TRIANGLELIST,0,0,vertices,0,triangles);
                    return SUCCEEDED(hr)&&!(*c.verify)(c.color,c.depth,nullptr,nullptr)?E_FAIL:hr;
                }};
            bool stateDirty=false;
            InternalPassScope guard;
            const auto seeded=R7SeedInactivePair(ExternalAtomicCandidates,device,
                liveColor,liveDepth,
                [&](IDirect3DSurface9* s){return SetRenderTargetHook.stdcall<HRESULT>(device,0u,s);},
                [&](IDirect3DSurface9* s){return SetDepthStencilSurfaceHook.stdcall<HRESULT>(device,s);},
                [&]() -> HRESULT {
                    if(!current())return E_FAIL;
                    // Keep one body state block across opaque and glass.
                    // The dashboard is independently saved/restored while
                    // the same isolated eye attachments remain bound.
                    auto drawDashboard=[&](bool& dirty) noexcept {
                        const auto overlay=dash.DrawNativeScene(device,input.world,eyeView[eye],
                            eyeProjection[eye],input.dashboard,embeddedNeedles,
                            input.nativeFrame,input.pose,embeddedGear,&raster,
                            mergedGlass?IsolatedMeshPass::OpaqueOnly:IsolatedMeshPass::All);
                        dirty=overlay.receipt.stateMayBeDirty;
                        return overlay.isolatedEyeComplete&&current();
                    };
                    if(mergedGlass){
                        // No transparent overlay may run in the opaque
                        // phase. Both owners establish depth first, then
                        // the sorted transparent runs share that same eye Z.
                        if(phase!=IsolatedMeshPass::GlassOnly){
                            const auto opaque=body.DrawNativeScene(device,input.world,eyeView[eye],
                                eyeProjection[eye],input.dashboard,0,input.nativeFrame,input.pose,0,
                                &raster,IsolatedMeshPass::OpaqueOnly);
                            stateDirty|=opaque.receipt.stateMayBeDirty;
                            if(!opaque.isolatedEyeComplete||stateDirty||!current())return E_FAIL;
                            bool dashboardDirty=false;
                            const bool dashboardOk=drawDashboard(dashboardDirty);
                            stateDirty|=dashboardDirty;
                            if(!dashboardOk||stateDirty||!current())return E_FAIL;
                        }
                        if(phase!=IsolatedMeshPass::OpaqueOnly){
                            // Coalesce adjacent items from the same GPU
                            // owner: one independent state block per run,
                            // never one state block per ordinary glass mesh.
                            for(unsigned first=0;first<mergedCount[eye];){
                                const bool overlay=merged[eye][first].index>=MaxGroups;
                                unsigned end=first+1;
                                while(end<mergedCount[eye]&&
                                    (merged[eye][end].index>=MaxGroups)==overlay)++end;
                                const IsolatedGlassRun run{merged[eye].data()+first,end-first,overlay?MaxGroups:0u};
                                auto& gpu=overlay?dash:body;
                                const auto glass=gpu.DrawNativeScene(device,input.world,eyeView[eye],eyeProjection[eye],
                                    input.dashboard,overlay?embeddedNeedles:0u,input.nativeFrame,input.pose,
                                    overlay?embeddedGear:0u,&raster,IsolatedMeshPass::GlassOnly,nullptr,&run);
                                stateDirty|=glass.receipt.stateMayBeDirty;
                                if(!glass.isolatedEyeComplete||stateDirty||!current())return E_FAIL;
                                first=end;
                            }
                        }
                        return current()?S_OK:E_FAIL;
                    }
                    const IsolatedMeshInterleave between{&drawDashboard,
                        [](void* context,bool& dirty) noexcept {
                            return (*static_cast<decltype(drawDashboard)*>(context))(dirty);
                        }};
                    const auto drawn=body.DrawNativeScene(device,input.world,eyeView[eye],
                        eyeProjection[eye],input.dashboard,0,input.nativeFrame,input.pose,0,&raster,
                        phase,phase==IsolatedMeshPass::All&&input.includeDashboard?&between:nullptr);
                    stateDirty=drawn.receipt.stateMayBeDirty;
                    if(!drawn.isolatedEyeComplete||!current())return E_FAIL;
                    // In ordered mode the body state block is restored
                    // before the independent dashboard begins. Native
                    // passenger/depth draws can then occur before glass.
                    if(phase==IsolatedMeshPass::OpaqueOnly&&input.includeDashboard){
                        bool dashboardDirty=false;
                        const bool dashboardOk=drawDashboard(dashboardDirty);
                        stateDirty|=dashboardDirty;
                        if(!dashboardOk||stateDirty||!current())return E_FAIL;
                    }
                    return S_OK;
                },eye,1,false,false,true,[](IDirect3DDevice9* d,UINT slot) noexcept {
                    return SetRenderTargetHook.stdcall<HRESULT>(d,slot,static_cast<IDirect3DSurface9*>(nullptr));
                },&rasterViewport,&rasterScissor);
            // A skipped state-block Apply is not a failure of the new
            // owner. It still cancels the entire old vehicle transaction.
            if(ownerCurrent()&&!restoreCurrent())return IsolatedStageResult::Unavailable;
            if(stateDirty||seeded==R7CandidateSeedResult::DirtyRestore)
                return IsolatedStageResult::DirtyRestore;
            // Same-generation Present is a clean candidate retirement, not a
            // license to inspect or modify the next frame's live attachments.
            const bool admitted=seeded==R7CandidateSeedResult::Seeded&&current();
            // Even a seed declined before invoking the mesh callback
            // may have crossed a physical attachment getter/Release.
            if(liveEscaped())
                return IsolatedStageResult::DirtyRestore;
            return admitted&&frameCurrent()?
                IsolatedStageResult::Complete:IsolatedStageResult::Unavailable;
        });
        if(result==IsolatedStageResult::DirtyRestore)return abort(result);
        const bool admitted=result==IsolatedStageResult::Complete&&current();
        // Even a rejected native admission callback can change stock state
        // after the last eye restore. Never call this a clean fallback until
        // the original physical raster has been proved in the same boundary.
        if(liveEscaped())
            return abort(IsolatedStageResult::DirtyRestore);
        if(!admitted||!frameCurrent()||!R7VehicleResourcesCurrent(device,input,epoch)||!frameCurrent())
            return declinePrepared();
        if(liveEscaped())return abort(IsolatedStageResult::DirtyRestore);
        if(!frameCurrent())return abort(IsolatedStageResult::Unavailable);
        if(phase==IsolatedMeshPass::OpaqueOnly){
            auto& saved=ordered->stageRaster;
            std::memcpy(saved.view,eyeView,sizeof(eyeView));
            std::memcpy(saved.projection,eyeProjection,sizeof(eyeProjection));
            saved.viewport[0]=rasterViewport.X;saved.viewport[1]=rasterViewport.Y;
            saved.viewport[2]=rasterViewport.Width;saved.viewport[3]=rasterViewport.Height;
            saved.minZ=rasterViewport.MinZ;saved.maxZ=rasterViewport.MaxZ;
            saved.scissor[0]=rasterScissor.left;saved.scissor[1]=rasterScissor.top;
            saved.scissor[2]=rasterScissor.right;saved.scissor[3]=rasterScissor.bottom;
            saved.valid=true;ordered->opaqueStaged=true;
        }else {
            R7StagedVehicleStereo=stageStereo;
            R7StagedVehicleTargets=targetCount;
            R7StagedVehicle=stageKey;
            if(split)ordered->glassStaged=true;
        }
        return IsolatedStageResult::Complete;
    }

    OutRunVR::DinoSidecar::IsolatedStageResult StageExternalVehiclePair(
        IDirect3DDevice9* device,
        const OutRunVR::DinoSidecar::ExternalVehicleStageInput& input) noexcept
    {
        return StageExternalVehiclePair(device,input,nullptr,OutRunVR::DinoSidecar::IsolatedMeshPass::All);
    }

    bool StageNativeVehicleQueueBoundary(IDirect3DDevice9* device,
        const OutRunVR::DinoSidecar::ExternalVehicleStageInput& input,
        OutRunVR::DinoSidecar::NativeVehicleStockReplay& replay,bool before) noexcept
    {
        using namespace OutRunVR::DinoSidecar;
        if(!replay.orderedStage||ActiveNativeVehicleStockReplay!=&replay)return false;
        // Queue bookkeeping may already have failed before invoking us.
        // Its stock operation still runs, but the corresponding private
        // scene must be retired immediately, not deferred until Finish.
        if(replay.failed){
            if(replay.key.resource==ExternalAtomicCandidates.generation&&
                replay.key.present==PresentEpoch&&replay.key.boundary==R7CandidateBoundarySerial&&
                ExternalAtomicCandidates.device==device){
                ExternalAtomicReplayEpoch=0;R7StagedVehicle={};
            }
            return false;
        }
        if(R7NativeAdmissionActive()||R7VehicleStageInFlight||R7NativeFinishInFlight)return false;
        // Even intermediate queue boundaries must belong to the immutable
        // vehicle sample. Otherwise a skipped stage would authorize a stale
        // omission in the successor frame before Finish can reject it.
        static thread_local bool boundaryActive=false;
        if(boundaryActive)return false;
        struct BoundaryScope {
            bool& active;
            explicit BoundaryScope(bool& a):active(a){active=true;}
            ~BoundaryScope(){active=false;}
        } scope(boundaryActive);
        const auto key=replay.key;
        const auto serial=R7AuxiliaryContentSerial;
        auto current=[&](){return ExternalAtomicCandidates.device==device&&
            ActiveNativeVehicleStockReplay==&replay&&!replay.failed&&replay.key.Same(key)&&
            key.Same({ExternalAtomicCandidates.generation,R7CandidateBoundarySerial,
                PresentEpoch,input.nativeFrame,input.pose,input.player})&&
            ExternalAtomicReplayEpoch==PresentEpoch&&serial==R7AuxiliaryContentSerial&&
            R7NativeStageInputMatches(replay.stageRaster,input);};
        if(!current()||!replay.StereoAdmitted()||!current()){
            replay.failed=true;
            if(key.resource==ExternalAtomicCandidates.generation&&
                key.present==PresentEpoch&&key.boundary==R7CandidateBoundarySerial){
                ExternalAtomicReplayEpoch=0;R7StagedVehicle={};
            }
            return false;
        }
        if(before?(replay.opened!=0):(replay.closed!=3)){
            // The real begin/end hooks also call this at the intervening
            // queue boundaries. Require the opaque stage and a closed
            // auxiliary FIFO before any further stock-only omission.
            if(replay.opaqueStaged&&!replay.glassStaged&&!replay.group&&
                !replay.physicalDepth&&replay.opened==replay.closed&&
                !replay.openRasterTicket&&!replay.pendingAuxCount&&
                replay.pendingAuxEye==2&&!replay.outerRasterScopes)return true;
            replay.failed=true;
            if(key.resource==ExternalAtomicCandidates.generation&&key.present==PresentEpoch&&
                key.boundary==R7CandidateBoundarySerial){ExternalAtomicReplayEpoch=0;R7StagedVehicle={};}
            return false;
        }
        const auto result=StageExternalVehiclePair(device,input,&replay,
            before?IsolatedMeshPass::OpaqueOnly:IsolatedMeshPass::GlassOnly);
        if(result==IsolatedStageResult::Complete)return true;
        if(result==IsolatedStageResult::DirtyRestore)replay.dirtyStageRestore=true;
        replay.failed=true;
        if(key.resource==ExternalAtomicCandidates.generation&&
            key.present==PresentEpoch&&key.boundary==R7CandidateBoundarySerial){
            ExternalAtomicReplayEpoch=0;R7StagedVehicle={};
        }
        return false;
    }

    const char* NativeVehicleReplacementBlockReason() noexcept
    {
        using namespace OutRunVR::DinoSidecar;
        if(!(Settings::VRExternalFerrariTest||Settings::VRF50ExternalModel))return "MODEL_OFF";
        if(!NativeVehicleModelEdgesReady.load(std::memory_order_acquire))return "NATIVE_MODEL_EDGE_MISSING";
        if(!NativeVehiclePmtConsumerReady.load(std::memory_order_acquire))return "NATIVE_PMT_CONSUMER_MISSING";
        if(!StereoBaseCallbacksArmed.load(std::memory_order_acquire))return "STEREO_HOOKS_NOT_READY";
        if(!Settings::VRDirectGpuOnly||!HostDirectTransportReady())return "DIRECTGPU_NOT_READY";
        if(!GameplayActive()||InternalStereoPass||R7VehicleStageInFlight||R7NativeFinishInFlight||ExternalAtomicCandidates.sceneTransferInFlight||R7ExpectedPhysicalPresentDevice||
            ActiveNativeVehicleStockReplay)return "NOT_MAIN_GAMEPLAY_OWNER";
        if(R7CandidateResetInFlight||!R7CandidatePresentBoundaryCovered||
            !R7CandidateResetBoundaryCovered)return "BOUNDARY_NOT_READY";
        if(!ExternalAtomicReplayEpoch||ExternalAtomicReplayEpoch!=PresentEpoch||
            !ExternalAtomicCandidates.device)return "PRIVATE_SCENE_NOT_SEEDED_OR_REVOKED";
        if(!FrameStereoMetadata.valid||!FrameStereoPoseSequence||
            FrameStereoMetadata.poseSequence!=FrameStereoPoseSequence||
            FrameStereoIncomplete||FrameRightDrawFailed)return "STEREO_FRAME_NOT_COMPLETE";
        if(!TargetIsBackBuffer()||AnyAuxRenderTargetActive())return "NOT_MAIN_ATTACHMENT";
        if(OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire)||
            ActiveOcclusionQueries.load(std::memory_order_acquire)!=0||
            OutRunVR::State::StateBlockTracker::Recording())return "QUERY_OR_STATEBLOCK";
        return nullptr;
    }
    bool NativeVehicleReplacementBackendReady() noexcept
    {
        return NativeVehicleReplacementBlockReason()==nullptr;
    }
    void RetireRepeatedNativeVehicle(std::uintptr_t player) noexcept
    {
        const auto& key=R7NativeCompletedVehicle;
        if(player&&key.player==player&&key.present==PresentEpoch&&
            key.resource==ExternalAtomicCandidates.generation&&
            key.boundary==R7CandidateBoundarySerial){
            ExternalAtomicReplayEpoch=0;
            R7NativeCompletedVehicle={};
            R7NativePublicationInput={};
            R7NativePublicationRaster={};
        }
    }
    bool BeginNativeVehicleReplacement(IDirect3DDevice9* device,
        const OutRunVR::DinoSidecar::ExternalVehicleStageInput& input,
        OutRunVR::DinoSidecar::NativeVehicleStockReplay& replay) noexcept
    {
        using namespace OutRunVR::DinoSidecar;
        auto& admitting=R7NativeAdmissionActive();
        if(admitting||R7VehicleStageInFlight||R7NativeFinishInFlight)return false;
        struct AdmissionScope {
            bool& active;
            explicit AdmissionScope(bool& flag):active(flag){active=true;}
            ~AdmissionScope(){active=false;}
        } admission(admitting);
        const IsolatedVehicleKey key{ExternalAtomicCandidates.generation,R7CandidateBoundarySerial,
            PresentEpoch,input.nativeFrame,input.pose,input.player};
        const auto writer=OutRunVR::InternalWvp::Serial();
        const auto prepared=R7CaptureNativeStageInput(input);
        const auto stereo=FrameStereoMetadata;
        const auto sameOwner=[&](){return writer==OutRunVR::InternalWvp::Serial()&&key.Same({ExternalAtomicCandidates.generation,
            R7CandidateBoundarySerial,PresentEpoch,input.nativeFrame,input.pose,input.player})&&
            R7NativeStageInputMatches(prepared,input)&&stereo.poseSequence==input.pose&&
            R7TransportStereoCurrent(stereo);};
        if(!NativeVehicleReplacementBackendReady()||!IsGameDevice(device)||
            !TrackedDepthStencil||!R7RetainedMainDepthPair()||
            ExternalAtomicCandidates.provenLiveDepth[0]!=TrackedDepthStencil||
            ExternalAtomicCandidates.device!=device||!prepared.nativeCurrent||!prepared.publishCurrent||
            !sameOwner()||FrameStereoPoseSequence!=input.pose||!input.nativeFrame||!input.player||
            (R7StagedVehicle.present==PresentEpoch&&
             R7StagedVehicle.resource==ExternalAtomicCandidates.generation&&
             R7StagedVehicle.boundary==R7CandidateBoundarySerial))return false;
        // Native admission runs before the actual stock callback and
        // before any opaque stage. Preserve the physical graph across both
        // validators; never authorize omission against a changed viewport.
        const auto serial=R7AuxiliaryContentSerial;
        auto* const rt=TrackedRenderTarget;
        auto* const depth=TrackedDepthStencil;
        const UINT slots=ExternalAtomicCandidates.simultaneousTargets;
        auto frameOwner=[&](){return ExternalAtomicCandidates.device==device&&
            key.resource==ExternalAtomicCandidates.generation&&key.present==PresentEpoch&&
            key.boundary==R7CandidateBoundarySerial;};
        D3DVIEWPORT9 viewport{};RECT scissor{};
        std::array<float,16> admissionWvp{};
        bool constantEscaped=false;
        // Anchor the physical native c64 before geometry/validator callbacks.
        // A recorded new writer invalidates admission but owns its own state;
        // a silent mutation must never become the new stock baseline.
        auto verify=[&](){
            if(!frameOwner())return false;
            if(writer==OutRunVR::InternalWvp::Serial()){
                std::array<float,16> actual{};
                const HRESULT hr=device->GetVertexShaderConstantF(64,actual.data(),4);
                if(!frameOwner())return false;
                if(writer==OutRunVR::InternalWvp::Serial()&&(FAILED(hr)||
                    std::memcmp(actual.data(),admissionWvp.data(),sizeof(admissionWvp)))){
                    constantEscaped=true;return false;
                }
            }
            return slots==ExternalAtomicCandidates.simultaneousTargets&&
                R7VerifyNativeOuterRestore(device,rt,depth,viewport,key.resource,&scissor)&&frameOwner()&&
                slots==ExternalAtomicCandidates.simultaneousTargets;
        };
        if(!slots||slots>4||!frameOwner()||FAILED(device->GetVertexShaderConstantF(64,admissionWvp.data(),4))||
            !frameOwner()||!sameOwner()||FAILED(device->GetViewport(&viewport))||!frameOwner()||
            FAILED(device->GetScissorRect(&scissor))||!frameOwner())return false;
        auto poison=[&](){
            if(frameOwner()){
                ExternalAtomicReplayEpoch=0;
                LastMainDepthClearStamp.Invalidate();
                RightDepthSynchronized=false;RightStencilSynchronized=false;
                NoteRestoreFailure("native vehicle admission raster changed");
            }
            return false;
        };
        if(!verify())return constantEscaped?poison():false;
        if(!sameOwner()||serial!=R7AuxiliaryContentSerial)return false;
        auto decline=[&](){
            if(frameOwner()&&!verify())return poison();
            return false;
        };
        if(!prepared.nativeCurrent(input)||!sameOwner()||
            !prepared.publishCurrent(input)||!sameOwner()||
            serial!=R7AuxiliaryContentSerial||!NativeVehicleReplacementBackendReady())
            return decline();
        // The native sample may need a gear overlay that the initial Clear
        // did not need. Never start stock omission when either participating
        // asset was not admitted at the same Present's seed.
        D3DMATRIX eyeView[2]{},eyeProjection[2]{};
        if(!R7PrepareVehicleEyeTransforms(input,eyeView,eyeProjection)||
            !sameOwner()||!R7VehicleStageAssetsReady(device,input,key.present)||
            !R7VehicleResourcesCurrent(device,input,key.present)||!sameOwner()||
            !NativeVehicleReplacementBackendReady()||!R7NativeStageInputMatches(prepared,input))
            return decline();
        if(!verify()||!sameOwner()||serial!=R7AuxiliaryContentSerial)
            return decline();
        replay=OutRunVR::DinoSidecar::NativeVehicleStockReplay{};
        replay.key=key;
        replay.stageRaster=prepared;
        std::memcpy(replay.stageRaster.view,eyeView,sizeof(eyeView));
        std::memcpy(replay.stageRaster.projection,eyeProjection,sizeof(eyeProjection));
        if(!replay.stereoWitness.CaptureFull(stereo,slots))return false;
        replay.stereoCurrent=[](const NativeVehicleStereoWitness& witness) noexcept {
            return witness.pose==FrameStereoPoseSequence&&
                witness.MatchesFull(FrameStereoMetadata,ExternalAtomicCandidates.simultaneousTargets);
        };
        return replay.StereoAdmitted();
    }
    OutRunVR::DinoSidecar::IsolatedStageResult FinishNativeVehicleReplacement(
        IDirect3DDevice9* device,const OutRunVR::DinoSidecar::ExternalVehicleStageInput& input,
        const OutRunVR::DinoSidecar::NativeVehicleStockReplay& replay) noexcept
    {
        using namespace OutRunVR::DinoSidecar;
        if(R7NativeFinishInFlight)return IsolatedStageResult::Unavailable;
        const IsolatedVehicleKey now{ExternalAtomicCandidates.generation,R7CandidateBoundarySerial,
            PresentEpoch,input.nativeFrame,input.pose,input.player};
        auto discard=[&](){
            // Only retire the frame whose native model was omitted; a reset
            // may already have installed a different replay generation.
            if(replay.key.resource==ExternalAtomicCandidates.generation&&
                replay.key.present==PresentEpoch&&replay.key.boundary==R7CandidateBoundarySerial){
                ExternalAtomicReplayEpoch=0;
                R7NativeCompletedVehicle={};
                R7NativePublicationInput={};
                R7NativePublicationRaster={};
            }
        };
        // Ordered opaque/glass already reported and poisoned a dirty
        // physical restore at its actual stage boundary. Keep the result
        // through the stock callback without touching a successor frame.
        if(replay.dirtyStageRestore){
            discard();return IsolatedStageResult::DirtyRestore;
        }
        if(!replay.Ready()||!replay.key.Same(now)||!replay.StereoAdmitted()||!NativeVehicleReplacementBackendReady()||
            !R7NativeStageInputMatches(replay.stageRaster,input)){
            discard();return IsolatedStageResult::Unavailable;
        }
        // An ordered leaf has already inserted opaque/dashboard and glass
        // at the native queue boundaries. Never draw it a second time.
        const auto result=replay.orderedStage?
            (replay.opaqueStaged&&replay.glassStaged&&replay.stageRaster.valid?IsolatedStageResult::Complete:IsolatedStageResult::Unavailable):
            StageExternalVehiclePair(device,input);
        if(result!=IsolatedStageResult::Complete||!R7StagedVehicle.Same(replay.key)){
            discard();return result==IsolatedStageResult::DirtyRestore?result:IsolatedStageResult::Unavailable;
        }
        if(!replay.StereoAdmitted()||!R7NativeStageInputMatches(replay.stageRaster,input)){
            discard();return IsolatedStageResult::Unavailable;
        }
        // Keep provisional receipts invisible to transport and new native
        // admission until every final physical readback has completed.
        struct NativeFinishScope {
            NativeFinishScope(){R7NativeFinishInFlight=true;}
            ~NativeFinishScope(){R7NativeFinishInFlight=false;}
        } finishScope;
        // Finish invokes the native publication validator after the last
        // ordered glass/stock raster. Preserve its actual live graph as
        // carefully as the admission and per-eye stage boundaries.
        auto frameOwner=[&](){return replay.key.resource==ExternalAtomicCandidates.generation&&
            replay.key.present==PresentEpoch&&replay.key.boundary==R7CandidateBoundarySerial&&
            ExternalAtomicCandidates.device==device;};
        const auto serial=R7AuxiliaryContentSerial;
        const auto writer=OutRunVR::InternalWvp::Serial();
        auto writerCurrent=[&](){return writer==OutRunVR::InternalWvp::Serial();};
        auto* const rt=TrackedRenderTarget;auto* const depth=TrackedDepthStencil;
        const UINT slots=ExternalAtomicCandidates.simultaneousTargets;
        D3DVIEWPORT9 viewport{};RECT scissor{};
        std::array<float,16> finishWvp{};
        auto verify=[&](){
            if(!frameOwner())return false;
            // The publication validator is not a native c64 writer. A
            // silent physical mutation is dirty; a newer recorded writer
            // merely retires this receipt. Never restore obsolete c64.
            if(writerCurrent()){
                std::array<float,16> actual{};
                const HRESULT hr=device->GetVertexShaderConstantF(64,actual.data(),4);
                if(!frameOwner())return false;
                if(writerCurrent()&&(FAILED(hr)||
                    std::memcmp(actual.data(),finishWvp.data(),sizeof(finishWvp))!=0))return false;
            }
            // Keep attachment proof after the new potentially reentrant
            // constant getter, not before it.
            return slots==ExternalAtomicCandidates.simultaneousTargets&&
                R7VerifyNativeOuterRestore(device,rt,depth,viewport,replay.key.resource,&scissor)&&
                frameOwner()&&slots==ExternalAtomicCandidates.simultaneousTargets;
        };
        auto reject=[&](bool dirty){
            discard();
            if(dirty&&frameOwner()){
                LastMainDepthClearStamp.Invalidate();
                RightDepthSynchronized=false;RightStencilSynchronized=false;
                NoteRestoreFailure("native vehicle finish raster changed");
                return IsolatedStageResult::DirtyRestore;
            }
            return IsolatedStageResult::Unavailable;
        };
        if(!frameOwner()||!slots||slots>4||FAILED(device->GetViewport(&viewport))||!frameOwner()||
            FAILED(device->GetScissorRect(&scissor))||!frameOwner()||!writerCurrent()||
            FAILED(device->GetVertexShaderConstantF(64,finishWvp.data(),4))||!frameOwner()||!writerCurrent())
            return reject(false);
        if(!verify())return reject(frameOwner());
        if(!writerCurrent()||serial!=R7AuxiliaryContentSerial||!R7StagedVehicle.Same(replay.key)||
            !R7NativeStageInputMatches(replay.stageRaster,input))
            return reject(false);
        R7NativePublicationInput=input;
        R7NativePublicationRaster=replay.stageRaster;
        R7NativeCompletedVehicle=R7StagedVehicle;
        const bool admitted=R7StagedVehicleCurrent(device,true);
        if(!frameOwner())return reject(false);
        if(!verify())return reject(frameOwner());
        if(!admitted||!writerCurrent()||!replay.StereoAdmitted()||serial!=R7AuxiliaryContentSerial||!R7StagedVehicle.Same(replay.key)||
            !R7NativeCompletedVehicle.Same(replay.key)||
            !R7NativeStageInputMatches(replay.stageRaster,input)||
            !R7NativeStageInputMatches(replay.stageRaster,R7NativePublicationInput)){
            return reject(false);
        }
        return IsolatedStageResult::Complete;
    }

    void R7SetDirectResetRasterOwner(void(*owner)() noexcept) noexcept
    {
        R7DirectResetRasterOwner.store(owner,std::memory_order_release);
    }

    void R7SetDirectResetLifecycleOwner(void(*owner)(bool,HRESULT) noexcept) noexcept
    {
        R7DirectResetLifecycleOwner.store(owner,std::memory_order_release);
    }

	bool InstallStereoHooksSynchronously(IDirect3DDevice9* device) noexcept
	{
		const bool installed=InstallStereoHooks(device,true);
		if(installed)
			spdlog::info("VR stereo: synchronous CreateDevice-thread base hook handoff READY; promoted D3D9Ex device exposed only after Reset ownership transferred");
		return installed;
	}

	bool IsInternalStereoPassActive(){return InternalStereoPass;}
	bool GetCurrentShaderEpoch(std::uintptr_t&shaderIdentity,std::uint64_t&serial){for(int attempt=0;attempt<3;++attempt){const std::uint64_t before=VertexShaderSerial.load(std::memory_order_acquire);const std::uintptr_t identity=CurrentVertexShaderIdentity.load(std::memory_order_acquire);const std::uint64_t after=VertexShaderSerial.load(std::memory_order_acquire);if(before==after){shaderIdentity=identity;serial=after;return identity!=0&&after!=0;}}shaderIdentity=0;serial=0;return false;}
	class VRStereoHook:public Hook
	{
	public:
		std::string_view description() override{return "OpenXRVRStereo";}
		bool validate() override{return true;}
		bool apply() override{HANDLE thread=CreateThread(nullptr,0,StereoInstallThread,nullptr,0,nullptr);if(!thread){StereoInstallState.store(StereoInstallFailed,std::memory_order_release);spdlog::error("VR stereo: failed to create installer thread: {}",GetLastError());return false;}CloseHandle(thread);return true;}
		static VRStereoHook instance;
	};
	VRStereoHook VRStereoHook::instance;
}