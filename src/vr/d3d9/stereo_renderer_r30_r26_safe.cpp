// R30 screen-space asymmetric-FOV correction overlay.
//
// R29 restores conservative world/effect classification and removes the steady-
// state third mono draw. R30 fixes the remaining HUD convergence problem without
// moving the world image: only main-backbuffer orthographic/ScreenSpace2D draws
// receive an eye-specific clip-space X affine. The affine maps one common
// head-relative tangent-angle interval into each eye's actual asymmetric OpenXR
// FOV, so the same HUD feature lands on the same visual ray in both eyes.
//
// This is intentionally an interim projection-layer HUD solution. It does not
// pretend to be XrCompositionLayerQuad: perspective world draws and fragile
// perspective effects remain entirely owned by R29/R13.

#include "stereo_renderer_r26.cpp"
#include "r30_indexed_up_bounds.hpp"
#include "r30_shadow_ranges.hpp"
#include "r30_shadow_bytes.hpp"
#include "r30_shadow_scratch.hpp"
#include "lens_centre_source_provenance.hpp"
#include "lens_centre_relative_eye_pose.hpp"
#include "projected_sun_ray.hpp"
#include "projected_lens_r85_source_policy.hpp"
#include "stage_extension_eye_plane.hpp"
#include "f11_screen_2d.hpp"
#include "ko_desktop_runtime.hpp"
#include "hud_1080p_reference.hpp"
#include "r30_early_rhw_shadow.hpp"
#include "vr/game/render_semantics.hpp"
#include "vr/game/projected_lens_inline_source.hpp"
#include "vr/d3d9/reset_trace.hpp"
#include <d3dcompiler.h>
#include <algorithm>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace Settings
{
    extern Setting<float> VRHudScale;
    extern Setting<bool> VRRankDx11ReferenceEyePose;
    extern Setting<bool> VRRankDx11ProducerReference;
    extern Setting<bool> VRHud1080pReference;
    extern Setting<float> VRHudPlaneDistance;
    extern Setting<float> VRStereoDepth;
    extern Setting<int> SkyGlowFactor;
    extern Setting<bool> SkyGlowTwoStep;
}

namespace OutRunVRRenderer
{
    bool GetLastRawGameWvpCameraSynced() noexcept;
    bool IsCullingCameraSyncedNow() noexcept;
    bool GetLastProjectedLensRawWvp(float outConstants[16],
        OutRunVR::ProjectedLens::RawWvpStamp& stamp) noexcept;
    std::uint64_t GetLastGameWvpLensCentreCallEpoch() noexcept;
    std::uint64_t GetCurrentLatchedPoseEpoch() noexcept;
    std::uint64_t GetLastGameWvpPoseEpoch() noexcept;
    bool GetLastRawGameWvpWrite(float outConstants[16],
        std::uint64_t& writeSerial, std::uint64_t& topLevelDrawSerial,
        std::uintptr_t& shaderIdentity, std::uint64_t& shaderSerial) noexcept;
    bool GetLastGameWvpSemanticProvenance(
        OutRunVR::GameSemantic::RenderScope& semanticScope,
        std::uint64_t& queueNodeEpoch,
        const void*& queueNode,
        OutRunVR::GameSemantic::ProducerToken& producerToken) noexcept;
}

namespace OutRunVRStereo
{
    namespace
    {
        // Default R26+HUD raw screen routes also need candidate replay.
        // When no private scene is seeded, execute the exact stock call.
        template<class Draw>
        HRESULT R30SafeCandidateRaw(IDirect3DDevice9* device,Draw&& draw,
            OutRunVR::DinoSidecar::NativeAuxiliaryRasterShape shape,
            bool up=false,bool indexedUp=false) noexcept
        {
            if(!ExternalAtomicReplayEpoch||ExternalAtomicReplayEpoch!=PresentEpoch)
                return draw();
            OutRunVR::DinoSidecar::ScopedNativeAuxiliaryRasterShape physicalShape(shape);
            return R7ExecuteRawCandidateVb(device,draw,up,indexedUp);
        }

        // R26-safe comparison owner: R26 remains the world/effect authority;
        // only R30 HUD, XYZRHW correction and stereo SkyGlow are layered above.
        std::uint64_t R30SafeTwoEyeDraws = 0;

        void R30ArmSafeFallback(std::uint64_t = 2) noexcept
        {
            FrameStereoIncomplete = true;
            if (R9MonoSeeded && !R9MonoBackupGap)
                R13ForceMonoShadow = true;
        }

        bool R30SafeStereoBase(
            IDirect3DDevice9* device,
            const char** rejectReason = nullptr) noexcept
        {
            if (rejectReason)
                *rejectReason = "ADMITTED";
            const auto reject = [&](const char* reason) noexcept {
                if (rejectReason)
                    *rejectReason = reason;
                return false;
            };

            if (!IsGameDevice(device))
                return reject("NOT_GAME_DEVICE");
            if (InternalStereoPass)
                return reject("INTERNAL_STEREO_PASS");
            if (!TargetIsBackBuffer())
                return reject("NOT_BACKBUFFER");
            if (!StereoWanted())
                return reject("STEREO_NOT_WANTED");
            if (!R9StereoSeeded)
                return reject("R9_NOT_SEEDED");
            if (!OutRunVR::RuntimeEligibility::MayInjectStereo())
                return reject("RUNTIME_NOT_ELIGIBLE");
            if (OutRunVR::RuntimeEligibility::RecoveryPending.load(
                    std::memory_order_acquire))
                return reject("RECOVERY_PENDING");
            if (OutRunVR::RuntimeEligibility::PoseWarmupAllowed())
                return reject("POSE_WARMUP");
            if (FrameStereoIncomplete)
                return reject("FRAME_STEREO_INCOMPLETE");
            if (R9DeferredDepth)
                return reject("R9_DEFERRED_DEPTH");
            if (!R9CurrentDepthCanMirror())
                return reject("DEPTH_NOT_MIRRORABLE");
            if (AnyAuxRenderTargetActive())
                return reject("AUX_RENDER_TARGET");
            if (R13ForceMonoShadow)
                return reject("FORCE_MONO_SHADOW");
            if (OcclusionQueryTrackingUnavailable.load(
                    std::memory_order_acquire))
                return reject("OCCLUSION_TRACKING_UNAVAILABLE");
            if (ActiveOcclusionQueries.load(std::memory_order_acquire) > 0)
                return reject("ACTIVE_OCCLUSION_QUERY");
            return true;
        }

        // Original one-shot masks exhausted GOAL evidence for later races.
        // Re-arm on a new race-end state only; never once per draw/present.
        // Diagnostics-only: game pixels, shader state and HUD routing untouched.
        std::atomic<int> R30GoalTraceObservedState{ -1 };
        std::atomic<std::uint32_t> R30GoalTraceFormMask[9]{};
        std::atomic<std::uint32_t> R30GoalTraceEarlyMask[12]{};

        void R30RearmGoalTraceOnStateChange() noexcept
        {
            if (!Game::current_mode)
                return;
            const int state = static_cast<int>(*Game::current_mode);
            const int old = R30GoalTraceObservedState.exchange(
                state, std::memory_order_relaxed);
            if (old == state ||
                (state != static_cast<int>(GameState::STATE_GOAL) &&
                 state != static_cast<int>(GameState::STATE_TIMEUP) &&
                 state != static_cast<int>(GameState::STATE_LINK_TIMEUP)))
                return;
            for (auto& slot : R30GoalTraceFormMask)
                slot.store(0u, std::memory_order_relaxed);
            for (auto& slot : R30GoalTraceEarlyMask)
                slot.store(0u, std::memory_order_relaxed);
        }

        // GOAL/TIMEUP occurs BEFORE the correctly mono 2D restart menu.
        // The white/translucent finish-time glyph could be VS/c64, XYZRHW
        // or indexed fixed-function FVF 0x142, like historical rank 4/5.
        // Keep a bounded first-per-producer/state/route trace so source logs
        // distinguish the *actual* route without inferring scope from alpha.
        // This is diagnostic-only and never changes stereo ownership.
        void R30TracePreRestartHudDrawForm(
            IDirect3DDevice9* device, unsigned route) noexcept
        {
            if (!Settings::VRTelemetry || !device ||
                !Game::current_mode || route >= 3u)
                return;
            R30RearmGoalTraceOnStateChange();
            if (!OutRunVR::GameSemantic::QueueRenderActive())
                return;

            const auto phase = *Game::current_mode;
            unsigned phaseIndex = 0;
            if (phase == GameState::STATE_GOAL)
                phaseIndex = 0;
            else if (phase == GameState::STATE_TIMEUP)
                phaseIndex = 1;
            else if (phase == GameState::STATE_LINK_TIMEUP)
                phaseIndex = 2;
            else
                return;

            const auto producer =
                OutRunVR::GameSemantic::CurrentQueueProducerToken();
            const unsigned producerIndex = static_cast<unsigned>(producer);
            if (producerIndex >= 32u)
                return;

            const unsigned slot = route * 3u + phaseIndex;
            const std::uint32_t bit = 1u << producerIndex;
            if ((R30GoalTraceFormMask[slot].fetch_or(
                    bit, std::memory_order_relaxed) & bit) != 0u)
                return;

            DWORD fvf = 0xFFFFFFFFu;
            DWORD blendEnabled = 0xFFFFFFFFu;
            DWORD srcBlend = 0xFFFFFFFFu;
            DWORD dstBlend = 0xFFFFFFFFu;
            if (FAILED(device->GetFVF(&fvf)))
                fvf = 0xFFFFFFFFu;
            if (FAILED(device->GetRenderState(
                    D3DRS_ALPHABLENDENABLE, &blendEnabled)))
                blendEnabled = 0xFFFFFFFFu;
            if (FAILED(device->GetRenderState(
                    D3DRS_SRCBLEND, &srcBlend)))
                srcBlend = 0xFFFFFFFFu;
            if (FAILED(device->GetRenderState(
                    D3DRS_DESTBLEND, &dstBlend)))
                dstBlend = 0xFFFFFFFFu;

            constexpr const char* routeNames[3] = {
                "SHADER_C64_CANDIDATE",
                "XYZRHW_CANDIDATE",
                "D3DX_XYZ_FVF142_CANDIDATE"
            };
            spdlog::info(
                "VR P0 PRE_RESTART_HUD_FORM: route={} state={} mode={} producer={} scope={} fvf=0x{:08X} shader={} alpha={} srcBlend={} dstBlend={} queueEpoch={}",
                routeNames[route], static_cast<int>(phase),
                Game::game_mode ? *Game::game_mode : -1,
                OutRunVR::GameSemantic::Name(producer),
                OutRunVR::GameSemantic::Name(
                    OutRunVR::GameSemantic::EffectiveScope()),
                static_cast<unsigned>(fvf),
                CurrentVertexShaderIdentity.load(
                    std::memory_order_acquire) != 0 ? 1 : 0,
                static_cast<unsigned>(blendEnabled),
                static_cast<unsigned>(srcBlend),
                static_cast<unsigned>(dstBlend),
                OutRunVR::GameSemantic::CurrentQueueNodeEpoch());
        }

        // R23 may reject the first GOAL eye/depth bootstrap before any
        // screen-space classifier or R62/XYZRHW candidate is entered.
        // The candidate-only GOAL logs therefore *cannot* distinguish
        // absent sprite from a rejected stereo seed. Record the exact
        // queue owner at the outer draw hook before R30SafeStereoBase().
        // No render state change, no geometry inference from alpha/color.
        void R30TracePreRestartHudEligibility(
            IDirect3DDevice9* device, unsigned method) noexcept
        {
            if (!Settings::VRTelemetry || !device ||
                !Game::current_mode || method >= 4u ||
                !IsGameDevice(device) || InternalStereoPass)
                return;
            R30RearmGoalTraceOnStateChange();
            if (!OutRunVR::GameSemantic::QueueRenderActive())
                return;
            const auto state = *Game::current_mode;
            unsigned stateIndex = 0;
            if (state == GameState::STATE_GOAL)
                stateIndex = 0u;
            else if (state == GameState::STATE_TIMEUP)
                stateIndex = 1u;
            else if (state == GameState::STATE_LINK_TIMEUP)
                stateIndex = 2u;
            else
                return;
            const auto producer =
                OutRunVR::GameSemantic::CurrentQueueProducerToken();
            const unsigned token = static_cast<unsigned>(producer);
            if (token >= 32u)
                return;
            const unsigned index = method * 3u + stateIndex;
            const std::uint32_t bit = 1u << token;
            if ((R30GoalTraceEarlyMask[index].fetch_or(
                    bit, std::memory_order_relaxed) & bit) != 0u)
                return;
            constexpr const char* kDrawMethods[4] = {
                "DrawPrimitive", "DrawIndexedPrimitive",
                "DrawPrimitiveUP", "DrawIndexedPrimitiveUP"
            };
            spdlog::info(
                "VR P0 GOAL EARLY_GATE: method={} state={} producer={} scope={} queueEpoch={} gameplayEligible={} hostEligible={} seeded={} allowed={} frameIncomplete={} mainBackbuffer={} deferredDepth={} auxRT={}",
                kDrawMethods[method], static_cast<int>(state),
                OutRunVR::GameSemantic::Name(producer),
                OutRunVR::GameSemantic::Name(
                    OutRunVR::GameSemantic::EffectiveScope()),
                OutRunVR::GameSemantic::CurrentQueueNodeEpoch(),
                // StereoWanted() changes LastStereoWanted and depth-sync
                // state when a VR session becomes eligible. Telemetry must
                // NEVER invoke it outside the actual render gate.
                GameplayActive() ? 1 : 0,
                HostRenderEligible() ? 1 : 0,
                R9StereoSeeded ? 1 : 0,
                OutRunVR::RuntimeEligibility::MayInjectStereo() ? 1 : 0,
                FrameStereoIncomplete ? 1 : 0,
                TargetIsBackBuffer() ? 1 : 0,
                R9DeferredDepth ? 1 : 0,
                AnyAuxRenderTargetActive() ? 1 : 0);
        }

        SafetyHookInline R30DrawPrimitiveR29Hook{};
        SafetyHookInline R30DrawIndexedPrimitiveR29Hook{};
        SafetyHookInline R30DrawPrimitiveUPR29Hook{};
        SafetyHookInline R30DrawIndexedPrimitiveUPR29Hook{};

        std::atomic<OutRunVR::RuntimeEligibility::InstallState> R30InstallState{
            OutRunVR::RuntimeEligibility::InstallState::Pending };

        std::uint64_t R30ScreenSpaceFovDraws = 0;
        std::uint64_t R30ScreenSpaceFallbacks = 0;
        std::uint64_t R30ScreenSpaceBuildFailures = 0;
        bool R30FirstScreenSpaceLogged = false;
        bool R30FirstFlatPerspectiveLogged = false;
        bool R30FirstPerspectiveHudLogged = false;

        std::uint64_t R30XyzrhwHudDraws = 0;
        std::uint64_t R30XyzrhwWorldLockedHudDraws = 0;
        std::uint64_t R30XyzrhwWorldEffectDraws = 0;
        std::uint64_t R47SemanticHudAccepted = 0; // fixed-function XYZRHW
        std::uint64_t R51VsSemanticHudAccepted = 0;
        std::uint64_t R51VsSemanticHudC64SameNode = 0;
        std::uint64_t R51VsSemanticHudC64OtherNode = 0;
        std::uint64_t R51VsSemanticHudC64NoNode = 0;
        std::uint64_t R51ProducerFingerprintDraws = 0;
        std::uint64_t R51ProducerFingerprintSameNode = 0;
        std::uint64_t R51ProducerFingerprintOtherNode = 0;
        std::uint64_t R51ProducerFingerprintNoNode = 0;
        std::uint64_t R51ProducerFingerprintScopeMismatch = 0;
        std::uint32_t R51ProducerFingerprintLoggedMask = 0;
        std::uint64_t R47SemanticUnknownRejected = 0;
        std::uint64_t R50SemanticOverlay2DAccepted = 0;
        std::uint64_t R50ScreenOverlay2DDraws = 0;
        std::uint64_t R30Hud2DDraws = 0;
        std::uint64_t R30PerspectiveHudDraws = 0;
        std::uint64_t R30WorldBillboardDraws = 0;
        // Diagnostic-only projected-marker observability. These counters never
        // participate in ownership/classification decisions; they exist so one
        // HMD session can distinguish semantic lifetime, payload transport and
        // per-eye reprojection failures.
        std::uint64_t R57ProjectedSemanticObserved = 0;
        std::uint64_t R57ProjectedPayloadMissing = 0;
        std::uint64_t R57ProjectedBuildAttempts = 0;
        std::uint64_t R57ProjectedBuildSuccesses = 0;
        std::uint64_t R57ProjectedBuildFailures = 0;
        std::uint64_t R44OverlayOwnedWvpHits = 0;
        std::uint64_t R44OverlayOwnedWvpGroupHits = 0;
        std::uint64_t R44SpatialBillboardClassifications = 0;
        std::uint64_t R44FlatOverlayClassifications = 0;
        std::uint64_t R30XyzrhwRhwWorldPromotions = 0;
        std::uint64_t R30XyzrhwRhwOnlyDepthEvidence = 0;
        std::uint64_t R30XyzrhwZOnlyDepthEvidence = 0;
        std::uint64_t R30XyzrhwFallbacks = 0;
        bool R30FirstXyzrhwHudLogged = false;
        bool R30FirstXyzrhwWorldLogged = false;
        bool R30FirstXyzrhwRhwPromotionLogged = false;
        bool R30FirstXyzrhwRhwOnlyEvidenceLogged = false;
        std::uint64_t R30XyzrhwAtomicFallbacks = 0;
        std::uint64_t R30XyzrhwDepthPreserveFallbacks = 0;
        bool R30FirstXyzrhwAtomicFallbackLogged = false;
        std::uint64_t R30XyzrhwBilateralFallbacks = 0;
        bool R30FirstXyzrhwBilateralFallbackLogged = false;


        // R30.6 CPU shadows for XYZRHW vertex/index buffers.
        //
        // The old VB/IB conversion path called Lock(READONLY) from inside Draw,
        // which can block behind the GPU and also fails for WRITEONLY buffers.
        // Observe the game's own Lock/Unlock writes instead and keep the exact
        // CPU byte ranges that are known current. Draw then consumes only this
        // shadow and fails open to R29 when a range was never observed.
        constexpr std::size_t R30CreateVertexBufferVtableIndex = 26;
        constexpr std::size_t R30CreateIndexBufferVtableIndex = 27;
        constexpr std::size_t R30BufferReleaseVtableIndex = 2;
        constexpr std::size_t R30BufferLockVtableIndex = 11;
        constexpr std::size_t R30BufferUnlockVtableIndex = 12;
        constexpr UINT R30MaxShadowBytes = 16u * 1024u * 1024u;
        constexpr std::size_t R30TotalShadowBudgetBytes = 64u * 1024u * 1024u;
        std::size_t R30ShadowReservedBytes = 0; // protected by registry mutex
        std::uint64_t R30ShadowBudgetRejects = 0;

        SafetyHookInline R30CreateVertexBufferHook{};
        SafetyHookInline R30CreateIndexBufferHook{};
        SafetyHookInline R30VertexBufferReleaseHook{};
        SafetyHookInline R30VertexBufferLockHook{};
        SafetyHookInline R30VertexBufferUnlockHook{};
        SafetyHookInline R30IndexBufferReleaseHook{};
        SafetyHookInline R30IndexBufferLockHook{};
        SafetyHookInline R30IndexBufferUnlockHook{};

        // R26+HUD is the shipped owner; reuse the portable interval invariant
        // rather than its old erase-per-overlap and linear draw-time scans.
        using R30ByteRange = OutRunVR::R30ShadowRanges::ByteRange;

        struct R30BufferShadow
        {
            std::mutex mutex;
            UINT size = 0;
            DWORD usage = 0;
            D3DPOOL pool = D3DPOOL_DEFAULT;
            D3DFORMAT indexFormat = D3DFMT_UNKNOWN;
            OutRunVR::R30ShadowBytes::LazyUninitializedBuffer bytes;
            std::vector<R30ByteRange> valid;
            void* lockPtr = nullptr;
            UINT lockOffset = 0;
            UINT lockSize = 0;
            DWORD lockFlags = 0;
            bool writeLock = false;
            // This is set before CreateVertexBuffer returns to its caller.
            std::atomic<bool> createdWithXyzrhwFvf{ false };
        };

        using R30ShadowPtr = std::shared_ptr<R30BufferShadow>;
        std::mutex R30ShadowRegistryMutex;
        std::mutex R30ShadowHookMutex;
        std::unordered_map<IDirect3DVertexBuffer9*, R30ShadowPtr>
            R30VertexShadows;
        std::unordered_map<IDirect3DIndexBuffer9*, R30ShadowPtr>
            R30IndexShadows;
        std::uint64_t R30ShadowWrites = 0;
        std::uint64_t R30ShadowReadHits = 0;
        std::uint64_t R30ShadowReadMisses = 0;
        std::uint64_t R30ShadowDiscardInvalidations = 0;
        std::atomic<bool> R30BufferShadowCaptureArmed{ false };
        // A known XYZ/RHW FVF may be written before the first eligible Draw.
        // Keep its CPU shadow ready without arming capture of every world VB.
        std::atomic<bool> R30EarlyRhwRegistered{ false };
        bool R30FirstShadowMissLogged = false;
        bool R30FirstShadowArmLogged = false;

        struct R30ScratchBuffers
        {
            // All bytes are filled from a validated game shadow or exact UP index
            // loop before use. Retain capacity across variable draw sizes without
            // zeroing previously unused scratch bytes every stereo draw.
            OutRunVR::R30ScratchBytes::WriteOnlyByteScratch source;
            OutRunVR::R30ScratchBytes::WriteOnlyByteScratch indexSource;
            // Both eye outputs receive the complete game-source vertex window
            // before reprojection; no value-initialization is needed on growth.
            OutRunVR::R30ScratchBytes::WriteOnlyByteScratch left;
            OutRunVR::R30ScratchBytes::WriteOnlyByteScratch right;
            std::vector<std::uint8_t> used;
            std::vector<std::uint32_t> physical;
            std::vector<std::uint16_t> indices16;
            std::vector<std::uint32_t> indices32;
            bool busy = false;
        };
        thread_local R30ScratchBuffers R30Scratch;

        struct R30ScratchLease
        {
            R30ScratchBuffers* buffers = nullptr;
            R30ScratchLease() noexcept
            {
                if (!R30Scratch.busy)
                {
                    R30Scratch.busy = true;
                    buffers = &R30Scratch;
                }
            }
            ~R30ScratchLease()
            {
                if (buffers)
                    buffers->busy = false;
            }
            explicit operator bool() const noexcept { return buffers != nullptr; }
        };

        void R30MergeValidRange(std::vector<R30ByteRange>& ranges,
            UINT begin, UINT end)
        {
            OutRunVR::R30ShadowRanges::Merge(ranges, begin, end);
        }

        bool R30RangeValid(const std::vector<R30ByteRange>& ranges,
            UINT begin, UINT end) noexcept
        {
            return OutRunVR::R30ShadowRanges::Contains(ranges, begin, end);
        }

        R30ShadowPtr R30FindVertexShadow(IDirect3DVertexBuffer9* buffer)
        {
            std::lock_guard<std::mutex> lock(R30ShadowRegistryMutex);
            const auto it = R30VertexShadows.find(buffer);
            return it == R30VertexShadows.end() ? nullptr : it->second;
        }

        R30ShadowPtr R30FindIndexShadow(IDirect3DIndexBuffer9* buffer)
        {
            std::lock_guard<std::mutex> lock(R30ShadowRegistryMutex);
            const auto it = R30IndexShadows.find(buffer);
            return it == R30IndexShadows.end() ? nullptr : it->second;
        }

        R30ShadowPtr R30EnsureVertexShadow(IDirect3DVertexBuffer9* buffer)
        {
            if (!buffer)
                return nullptr;
            if (auto existing = R30FindVertexShadow(buffer))
                return existing;
            D3DVERTEXBUFFER_DESC desc{};
            if (FAILED(buffer->GetDesc(&desc)) || !desc.Size ||
                desc.Size > R30MaxShadowBytes)
                return nullptr;
            auto entry = std::make_shared<R30BufferShadow>();
            entry->size = desc.Size;
            entry->usage = desc.Usage;
            entry->pool = desc.Pool;
            std::lock_guard<std::mutex> lock(R30ShadowRegistryMutex);
            if (desc.Size > R30TotalShadowBudgetBytes -
                    R30ShadowReservedBytes)
            {
                ++R30ShadowBudgetRejects;
                return nullptr;
            }
            auto [it, inserted] = R30VertexShadows.emplace(buffer, entry);
            if (inserted)
                R30ShadowReservedBytes += desc.Size;
            return inserted ? entry : it->second;
        }

        R30ShadowPtr R30EnsureIndexShadow(IDirect3DIndexBuffer9* buffer)
        {
            if (!buffer)
                return nullptr;
            if (auto existing = R30FindIndexShadow(buffer))
                return existing;
            D3DINDEXBUFFER_DESC desc{};
            if (FAILED(buffer->GetDesc(&desc)) || !desc.Size ||
                desc.Size > R30MaxShadowBytes ||
                (desc.Format != D3DFMT_INDEX16 &&
                 desc.Format != D3DFMT_INDEX32))
                return nullptr;
            auto entry = std::make_shared<R30BufferShadow>();
            entry->size = desc.Size;
            entry->usage = desc.Usage;
            entry->pool = desc.Pool;
            entry->indexFormat = desc.Format;
            std::lock_guard<std::mutex> lock(R30ShadowRegistryMutex);
            if (desc.Size > R30TotalShadowBudgetBytes -
                    R30ShadowReservedBytes)
            {
                ++R30ShadowBudgetRejects;
                return nullptr;
            }
            auto [it, inserted] = R30IndexShadows.emplace(buffer, entry);
            if (inserted)
                R30ShadowReservedBytes += desc.Size;
            return inserted ? entry : it->second;
        }

        void R30BeginObservedLock(const R30ShadowPtr& entry,
            UINT offset, UINT size, void* data, DWORD flags)
        {
            if (!entry || !data)
                return;
            std::lock_guard<std::mutex> lock(entry->mutex);
            if (offset > entry->size)
                return;
            const UINT effectiveSize =
                size == 0 ? entry->size - offset : size;
            if (!effectiveSize || effectiveSize > entry->size - offset)
                return;
            entry->lockPtr = data;
            entry->lockOffset = offset;
            entry->lockSize = effectiveSize;
            entry->lockFlags = flags;
            entry->writeLock = (flags & D3DLOCK_READONLY) == 0;
            if (entry->writeLock && (flags & D3DLOCK_DISCARD))
            {
                entry->valid.clear();
                ++R30ShadowDiscardInvalidations;
            }
        }

        void R30FinishObservedLock(const R30ShadowPtr& entry,
            bool unlockSucceeded)
        {
            if (!entry)
                return;
            std::lock_guard<std::mutex> lock(entry->mutex);
            if (unlockSucceeded && entry->writeLock && entry->lockPtr &&
                entry->lockSize && entry->lockOffset <= entry->size &&
                entry->lockSize <= entry->size - entry->lockOffset)
            {
                try
                {
                    if (entry->bytes.size() != entry->size)
                        entry->bytes.resize(entry->size);
                    std::memcpy(entry->bytes.data() + entry->lockOffset,
                        entry->lockPtr, entry->lockSize);
                    R30MergeValidRange(entry->valid, entry->lockOffset,
                        entry->lockOffset + entry->lockSize);
                    ++R30ShadowWrites;
                }
                catch (...)
                {
                    entry->bytes.clear();
                    entry->valid.clear();
                }
            }
            else if (!unlockSucceeded && entry->writeLock)
            {
                entry->valid.clear();
            }
            entry->lockPtr = nullptr;
            entry->lockOffset = 0;
            entry->lockSize = 0;
            entry->lockFlags = 0;
            entry->writeLock = false;
        }

        bool R30CopyVertexShadow(IDirect3DVertexBuffer9* buffer,
            UINT offset, UINT size, OutRunVR::R30ScratchBytes::WriteOnlyByteScratch& out)
        {
            const auto entry = R30FindVertexShadow(buffer);
            if (!entry)
            {
                ++R30ShadowReadMisses;
                return false;
            }
            std::lock_guard<std::mutex> lock(entry->mutex);
            if (offset > entry->size || size > entry->size - offset ||
                entry->bytes.size() != entry->size ||
                !R30RangeValid(entry->valid, offset, offset + size))
            {
                ++R30ShadowReadMisses;
                if (!R30FirstShadowMissLogged)
                {
                    R30FirstShadowMissLogged = true;
                    spdlog::info(
                        "VR R30.6 BUFFER SHADOW: draw-time GPU Lock removed; an unobserved VB/IB range will fail open until the game's next write Lock/Unlock supplies CPU bytes");
                }
                return false;
            }
            try
            {
                out.resize(size);
                std::memcpy(out.data(), entry->bytes.data() + offset, size);
            }
            catch (...)
            {
                return false;
            }
            ++R30ShadowReadHits;
            return true;
        }

        bool R30CopyIndexShadow(IDirect3DIndexBuffer9* buffer,
            UINT offset, UINT size, OutRunVR::R30ScratchBytes::WriteOnlyByteScratch& out)
        {
            const auto entry = R30FindIndexShadow(buffer);
            if (!entry)
            {
                ++R30ShadowReadMisses;
                return false;
            }
            std::lock_guard<std::mutex> lock(entry->mutex);
            if (offset > entry->size || size > entry->size - offset ||
                entry->bytes.size() != entry->size ||
                !R30RangeValid(entry->valid, offset, offset + size))
            {
                ++R30ShadowReadMisses;
                return false;
            }
            try
            {
                out.resize(size);
                std::memcpy(out.data(), entry->bytes.data() + offset, size);
            }
            catch (...)
            {
                return false;
            }
            ++R30ShadowReadHits;
            return true;
        }

        HRESULT __stdcall R30VertexBufferLockDest(
            IDirect3DVertexBuffer9* buffer, UINT offset, UINT size,
            void** data, DWORD flags)
        {
            const HRESULT hr = R30VertexBufferLockHook.stdcall<HRESULT>(
                buffer, offset, size, data, flags);
            const bool fullCapture = R30BufferShadowCaptureArmed.load(
                std::memory_order_acquire);
            // Explicit XYZ/RHW FVF buffers are registered when created, before
            // their first Lock. Do not shadow unrelated world VB writes until
            // the normal lazy XYZRHW draw enables full capture.
            const auto earlyShadow =
                !fullCapture && R30EarlyRhwRegistered.load(
                    std::memory_order_acquire)
                ? R30FindVertexShadow(buffer) : R30ShadowPtr{};
            if (OutRunVR::R30EarlyRhwShadow::ObserveVertexLock(
                    fullCapture,
                    earlyShadow && earlyShadow->createdWithXyzrhwFvf.load(
                        std::memory_order_acquire),
                    OutRunVR::GameSemantic::ExternalOverlaySemanticDepth != 0,
                    SUCCEEDED(hr), data && *data))
                R30BeginObservedLock(
                    fullCapture ? R30EnsureVertexShadow(buffer) : earlyShadow,
                    offset, size, *data, flags);
            return hr;
        }

        HRESULT __stdcall R30VertexBufferUnlockDest(
            IDirect3DVertexBuffer9* buffer)
        {
            const auto entry = R30FindVertexShadow(buffer);
            // The pointer returned by Lock is guaranteed valid until Unlock,
            // so snapshot bytes before forwarding the real Unlock.
            if (entry)
                R30FinishObservedLock(entry, true);
            const HRESULT hr =
                R30VertexBufferUnlockHook.stdcall<HRESULT>(buffer);
            if (FAILED(hr) && entry)
            {
                std::lock_guard<std::mutex> lock(entry->mutex);
                entry->valid.clear();
            }
            return hr;
        }

        ULONG __stdcall R30VertexBufferReleaseDest(
            IDirect3DVertexBuffer9* buffer)
        {
            const ULONG refs =
                R30VertexBufferReleaseHook.stdcall<ULONG>(buffer);
            if (refs == 0)
            {
                std::lock_guard<std::mutex> lock(R30ShadowRegistryMutex);
                const auto it = R30VertexShadows.find(buffer);
                if (it != R30VertexShadows.end())
                {
                    R30ShadowReservedBytes -= it->second->size;
                    R30VertexShadows.erase(it);
                }
            }
            return refs;
        }

        HRESULT __stdcall R30IndexBufferLockDest(
            IDirect3DIndexBuffer9* buffer, UINT offset, UINT size,
            void** data, DWORD flags)
        {
            const HRESULT hr = R30IndexBufferLockHook.stdcall<HRESULT>(
                buffer, offset, size, data, flags);
            if (R30BufferShadowCaptureArmed.load(
                    std::memory_order_acquire) &&
                OutRunVR::GameSemantic::ExternalOverlaySemanticDepth == 0 &&
                SUCCEEDED(hr) && data && *data)
                R30BeginObservedLock(
                    R30EnsureIndexShadow(buffer), offset, size, *data, flags);
            return hr;
        }

        HRESULT __stdcall R30IndexBufferUnlockDest(
            IDirect3DIndexBuffer9* buffer)
        {
            const auto entry = R30FindIndexShadow(buffer);
            if (entry)
                R30FinishObservedLock(entry, true);
            const HRESULT hr =
                R30IndexBufferUnlockHook.stdcall<HRESULT>(buffer);
            if (FAILED(hr) && entry)
            {
                std::lock_guard<std::mutex> lock(entry->mutex);
                entry->valid.clear();
            }
            return hr;
        }

        ULONG __stdcall R30IndexBufferReleaseDest(
            IDirect3DIndexBuffer9* buffer)
        {
            const ULONG refs =
                R30IndexBufferReleaseHook.stdcall<ULONG>(buffer);
            if (refs == 0)
            {
                std::lock_guard<std::mutex> lock(R30ShadowRegistryMutex);
                const auto it = R30IndexShadows.find(buffer);
                if (it != R30IndexShadows.end())
                {
                    R30ShadowReservedBytes -= it->second->size;
                    R30IndexShadows.erase(it);
                }
            }
            return refs;
        }

        bool R30EnsureVertexBufferHooks(IDirect3DVertexBuffer9* buffer)
        {
            if (!buffer)
                return false;
            std::lock_guard<std::mutex> lock(R30ShadowHookMutex);
            auto** vtable = *reinterpret_cast<void***>(buffer);
            if (!R30VertexBufferLockHook)
                R30VertexBufferLockHook = safetyhook::create_inline(
                    vtable[R30BufferLockVtableIndex],
                    R30VertexBufferLockDest);
            if (!R30VertexBufferUnlockHook)
                R30VertexBufferUnlockHook = safetyhook::create_inline(
                    vtable[R30BufferUnlockVtableIndex],
                    R30VertexBufferUnlockDest);
            if (!R30VertexBufferReleaseHook)
                R30VertexBufferReleaseHook = safetyhook::create_inline(
                    vtable[R30BufferReleaseVtableIndex],
                    R30VertexBufferReleaseDest);
            return R30VertexBufferLockHook &&
                R30VertexBufferUnlockHook && R30VertexBufferReleaseHook;
        }

        bool R30EnsureIndexBufferHooks(IDirect3DIndexBuffer9* buffer)
        {
            if (!buffer)
                return false;
            std::lock_guard<std::mutex> lock(R30ShadowHookMutex);
            auto** vtable = *reinterpret_cast<void***>(buffer);
            if (!R30IndexBufferLockHook)
                R30IndexBufferLockHook = safetyhook::create_inline(
                    vtable[R30BufferLockVtableIndex],
                    R30IndexBufferLockDest);
            if (!R30IndexBufferUnlockHook)
                R30IndexBufferUnlockHook = safetyhook::create_inline(
                    vtable[R30BufferUnlockVtableIndex],
                    R30IndexBufferUnlockDest);
            if (!R30IndexBufferReleaseHook)
                R30IndexBufferReleaseHook = safetyhook::create_inline(
                    vtable[R30BufferReleaseVtableIndex],
                    R30IndexBufferReleaseDest);
            return R30IndexBufferLockHook &&
                R30IndexBufferUnlockHook && R30IndexBufferReleaseHook;
        }

        HRESULT __stdcall R30CreateVertexBufferDest(
            IDirect3DDevice9* device, UINT length, DWORD usage, DWORD fvf,
            D3DPOOL pool, IDirect3DVertexBuffer9** out, HANDLE* shared)
        {
            const HRESULT hr = R30CreateVertexBufferHook.stdcall<HRESULT>(
                device, length, usage, fvf, pool, out, shared);
            if (SUCCEEDED(hr) && out && *out)
            {
                const bool hooksReady = R30EnsureVertexBufferHooks(*out);
                const bool gameOwner =
                    OutRunVR::GameSemantic::ExternalOverlaySemanticDepth == 0;
                // D3D9 FVF gives us positive POSITIONT provenance at buffer
                // creation. Snapshot its first game Lock/Unlock so the first
                // eligible Draw can stereo-convert without a GPU readback.
                // FVF=0/declaration and ordinary world buffers remain lazy.
                if (hooksReady && gameOwner && Settings::VREnabled &&
                    OutRunVR::R30EarlyRhwShadow::ExplicitXyzrhwFvf(
                        fvf, D3DFVF_POSITION_MASK, D3DFVF_XYZRHW) &&
                    R30EnsureVertexShadow(*out))
                {
                    const auto registered = R30FindVertexShadow(*out);
                    if (registered)
                    {
                        registered->createdWithXyzrhwFvf.store(
                            true, std::memory_order_release);
                        R30EarlyRhwRegistered.store(
                            true, std::memory_order_release);
                    }
                }
                else if (gameOwner &&
                    R30BufferShadowCaptureArmed.load(
                        std::memory_order_acquire))
                    R30EnsureVertexShadow(*out);
            }
            return hr;
        }

        HRESULT __stdcall R30CreateIndexBufferDest(
            IDirect3DDevice9* device, UINT length, DWORD usage,
            D3DFORMAT format, D3DPOOL pool,
            IDirect3DIndexBuffer9** out, HANDLE* shared)
        {
            const HRESULT hr = R30CreateIndexBufferHook.stdcall<HRESULT>(
                device, length, usage, format, pool, out, shared);
            if (SUCCEEDED(hr) && out && *out)
            {
                R30EnsureIndexBufferHooks(*out);
                if (R30BufferShadowCaptureArmed.load(
                        std::memory_order_acquire) &&
                    OutRunVR::GameSemantic::ExternalOverlaySemanticDepth == 0)
                    R30EnsureIndexShadow(*out);
            }
            return hr;
        }

        void R30InstallBufferCreationHooks(IDirect3DDevice9* device)
        {
            if (!device)
                return;
            auto** vtable = *reinterpret_cast<void***>(device);
            if (!R30CreateVertexBufferHook)
                R30CreateVertexBufferHook = safetyhook::create_inline(
                    vtable[R30CreateVertexBufferVtableIndex],
                    R30CreateVertexBufferDest);
            if (!R30CreateIndexBufferHook)
                R30CreateIndexBufferHook = safetyhook::create_inline(
                    vtable[R30CreateIndexBufferVtableIndex],
                    R30CreateIndexBufferDest);
            if (!R30CreateVertexBufferHook || !R30CreateIndexBufferHook)
                spdlog::warn(
                    "VR R30.6 BUFFER SHADOW: creation hook incomplete; existing/dynamic buffers still register lazily on draw/Lock");
        }

        void R30RollbackBufferShadowHooks() noexcept
        {
            // Unhook entry points before dropping registry ownership. Any draw
            // holding a COM reference also holds a shared_ptr acquired from the
            // registry, so clearing the maps cannot invalidate an in-flight
            // shadow object.
            R30CreateIndexBufferHook = {};
            R30CreateVertexBufferHook = {};
            R30IndexBufferUnlockHook = {};
            R30IndexBufferLockHook = {};
            R30IndexBufferReleaseHook = {};
            R30VertexBufferUnlockHook = {};
            R30VertexBufferLockHook = {};
            R30VertexBufferReleaseHook = {};
            {
                std::lock_guard<std::mutex> lock(
                    R30ShadowRegistryMutex);
                R30IndexShadows.clear();
                R30VertexShadows.clear();
                R30ShadowReservedBytes = 0;
                R30EarlyRhwRegistered.store(
                    false, std::memory_order_release);
            }
        }


        // R30.6 stereo sky glow.
        //
        // The original game samples D3DBACKBUFFER_TYPE_MONO and owns only one
        // glow chain. In true stereo that is necessarily the left eye. Keep the
        // original mono post-process disabled and run a completely separate
        // reduced/blurred chain for each completed eye immediately before the
        // renderer composes/publishes the stereo frame.
        SafetyHookInline R30PresentR29Hook{};
        SafetyHookInline R30ResetR29Hook{};

        struct R30SkyGlowResources
        {
            IDirect3DTexture9* reduced[2]{};
            IDirect3DTexture9* temp[2]{};
            IDirect3DPixelShader9* bright = nullptr;
            IDirect3DPixelShader9* blur = nullptr;
            IDirect3DPixelShader9* composite = nullptr;
            UINT eyeWidth = 0;
            UINT eyeHeight = 0;
            UINT glowWidth = 0;
            UINT glowHeight = 0;
            int factor = 0;
        };
        R30SkyGlowResources R30SkyGlow{};
        std::uint64_t R30SkyGlowFrames = 0;
        std::uint64_t R30SkyGlowFailures = 0;
        // A zero PresentEpoch is valid before the first completed Present.
        // Use an impossible sentinel so it never denotes a clean capture.
        constexpr std::uint64_t R30NoSkyGlowEpoch =
            static_cast<std::uint64_t>(-1);
        std::uint64_t R30SkyGlowSceneCaptureEpoch = R30NoSkyGlowEpoch;
        std::uint64_t R30SkyGlowScreenDrawEpoch = R30NoSkyGlowEpoch;
        std::uint64_t R30SkyGlowUiCaptureSkips = 0;
        bool R30FirstSkyGlowLogged = false;
        bool R30FirstSkyGlowFailureLogged = false;

        void R30ReleaseSkyGlowResources() noexcept
        {
            for (int eye = 0; eye < 2; ++eye)
            {
                ReleaseCom(R30SkyGlow.reduced[eye]);
                ReleaseCom(R30SkyGlow.temp[eye]);
            }
            ReleaseCom(R30SkyGlow.bright);
            ReleaseCom(R30SkyGlow.blur);
            ReleaseCom(R30SkyGlow.composite);
            R30SkyGlow.eyeWidth = 0;
            R30SkyGlow.eyeHeight = 0;
            R30SkyGlow.glowWidth = 0;
            R30SkyGlow.glowHeight = 0;
            R30SkyGlow.factor = 0;
            // A reallocated reduced texture no longer owns the old pre-HUD
            // scene. An epoch stamp alone must not authorize sampling it.
            R30SkyGlowSceneCaptureEpoch = R30NoSkyGlowEpoch;
        }

        bool R30CompilePixelShader(IDirect3DDevice9* device,
            const char* source, const char* entry,
            IDirect3DPixelShader9** shader)
        {
            if (!device || !source || !entry || !shader)
                return false;
            ID3DBlob* bytecode = nullptr;
            ID3DBlob* errors = nullptr;
            const HRESULT compile = D3DCompile(
                source, std::strlen(source),
                "OutRunVR-StereoSkyGlow", nullptr, nullptr,
                entry, "ps_2_0",
                D3DCOMPILE_OPTIMIZATION_LEVEL3,
                0, &bytecode, &errors);
            if (FAILED(compile) || !bytecode)
            {
                if (errors && errors->GetBufferPointer())
                    spdlog::warn(
                        "VR SKY GLOW: pixel shader compile failed: {}",
                        static_cast<const char*>(
                            errors->GetBufferPointer()));
                ReleaseCom(errors);
                ReleaseCom(bytecode);
                return false;
            }
            const HRESULT create = device->CreatePixelShader(
                static_cast<const DWORD*>(bytecode->GetBufferPointer()),
                shader);
            ReleaseCom(errors);
            ReleaseCom(bytecode);
            return SUCCEEDED(create) && *shader;
        }

        bool R30EnsureSkyGlowResources(IDirect3DDevice9* device)
        {
            if (!device || !BackBufferDesc.Width || !BackBufferDesc.Height)
                return false;
            const int factor =
                std::clamp(Settings::SkyGlowFactor.get(), 1, 16);
            const UINT glowWidth = std::max<UINT>(
                160u, BackBufferDesc.Width /
                    static_cast<UINT>(factor));
            const UINT glowHeight = std::max<UINT>(
                120u, BackBufferDesc.Height /
                    static_cast<UINT>(factor));

            if (R30SkyGlow.reduced[0] && R30SkyGlow.reduced[1] &&
                R30SkyGlow.temp[0] && R30SkyGlow.temp[1] &&
                R30SkyGlow.bright && R30SkyGlow.blur &&
                R30SkyGlow.composite &&
                R30SkyGlow.eyeWidth == BackBufferDesc.Width &&
                R30SkyGlow.eyeHeight == BackBufferDesc.Height &&
                R30SkyGlow.glowWidth == glowWidth &&
                R30SkyGlow.glowHeight == glowHeight &&
                R30SkyGlow.factor == factor)
                return true;

            R30ReleaseSkyGlowResources();

            for (int eye = 0; eye < 2; ++eye)
            {
                if (FAILED(device->CreateTexture(
                        glowWidth, glowHeight, 1,
                        D3DUSAGE_RENDERTARGET,
                        D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
                        &R30SkyGlow.reduced[eye], nullptr)) ||
                    FAILED(device->CreateTexture(
                        glowWidth, glowHeight, 1,
                        D3DUSAGE_RENDERTARGET,
                        D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
                        &R30SkyGlow.temp[eye], nullptr)))
                {
                    R30ReleaseSkyGlowResources();
                    return false;
                }
            }

            static constexpr char BrightPs[] = R"(
                sampler Scene : register(s0);
                float4 Bright(float2 uv : TEXCOORD0) : COLOR0
                {
                    float4 c = tex2D(Scene, uv);
                    float peak = max(c.r, max(c.g, c.b));
                    float bright = saturate((peak - 0.58) * 2.75);
                    // World HDR/exposure draws normally leave useful alpha below
                    // one, while most fixed HUD art is opaque. This is not used
                    // for eye identity; it only suppresses UI contamination.
                    float worldMask = max(0.15,
                        saturate((1.0 - c.a) * 2.0));
                    float m = bright * worldMask;
                    return float4(c.rgb * m, m);
                })";
            static constexpr char BlurPs[] = R"(
                sampler Source : register(s0);
                float4 Texel : register(c0);
                float4 Blur(float2 uv : TEXCOORD0) : COLOR0
                {
                    float2 d = Texel.xy;
                    float4 c = tex2D(Source, uv) * 0.40;
                    c += tex2D(Source, uv + d * 1.5) * 0.24;
                    c += tex2D(Source, uv - d * 1.5) * 0.24;
                    c += tex2D(Source, uv + d * 3.5) * 0.06;
                    c += tex2D(Source, uv - d * 3.5) * 0.06;
                    return c;
                })";
            static constexpr char CompositePs[] = R"(
                sampler Glow : register(s0);
                float4 Params : register(c0);
                float4 Composite(float2 uv : TEXCOORD0) : COLOR0
                {
                    float4 g = tex2D(Glow, uv);
                    return float4(g.rgb * Params.x, 0.0);
                })";

            if (!R30CompilePixelShader(
                    device, BrightPs, "Bright",
                    &R30SkyGlow.bright) ||
                !R30CompilePixelShader(
                    device, BlurPs, "Blur",
                    &R30SkyGlow.blur) ||
                !R30CompilePixelShader(
                    device, CompositePs, "Composite",
                    &R30SkyGlow.composite))
            {
                R30ReleaseSkyGlowResources();
                return false;
            }

            R30SkyGlow.eyeWidth = BackBufferDesc.Width;
            R30SkyGlow.eyeHeight = BackBufferDesc.Height;
            R30SkyGlow.glowWidth = glowWidth;
            R30SkyGlow.glowHeight = glowHeight;
            R30SkyGlow.factor = factor;
            return true;
        }

        struct R30GlowVertex
        {
            float x, y, z, rhw;
            float u, v;
        };

        bool R30DrawSkyGlowPass(IDirect3DDevice9* device,
            IDirect3DSurface9* target, UINT width, UINT height,
            IDirect3DTexture9* source,
            IDirect3DPixelShader9* shader,
            const float constant[4],
            bool additive)
        {
            if (!device || !target || !source || !shader ||
                !width || !height)
                return false;

            if (FAILED(device->SetRenderTarget(0, target)) ||
                FAILED(device->SetDepthStencilSurface(nullptr)))
                return false;

            D3DVIEWPORT9 viewport{};
            viewport.Width = width;
            viewport.Height = height;
            viewport.MinZ = 0.0f;
            viewport.MaxZ = 1.0f;
            if (FAILED(device->SetViewport(&viewport)))
                return false;

            const R30GlowVertex v[4]{
                { -0.5f, -0.5f, 0.0f, 1.0f, 0.0f, 0.0f },
                { static_cast<float>(width) - 0.5f, -0.5f,
                    0.0f, 1.0f, 1.0f, 0.0f },
                { -0.5f, static_cast<float>(height) - 0.5f,
                    0.0f, 1.0f, 0.0f, 1.0f },
                { static_cast<float>(width) - 0.5f,
                    static_cast<float>(height) - 0.5f,
                    0.0f, 1.0f, 1.0f, 1.0f }
            };

            device->SetVertexShader(nullptr);
            device->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
            device->SetPixelShader(shader);
            device->SetTexture(0, source);
            device->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
            device->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
            device->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
            device->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
            device->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
            device->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
            device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
            device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
            device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
            device->SetRenderState(D3DRS_ALPHABLENDENABLE,
                additive ? TRUE : FALSE);
            if (additive)
            {
                device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
                device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
                device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
                device->SetRenderState(D3DRS_COLORWRITEENABLE,
                    D3DCOLORWRITEENABLE_RED |
                    D3DCOLORWRITEENABLE_GREEN |
                    D3DCOLORWRITEENABLE_BLUE);
            }
            else
            {
                device->SetRenderState(D3DRS_COLORWRITEENABLE,
                    D3DCOLORWRITEENABLE_RED |
                    D3DCOLORWRITEENABLE_GREEN |
                    D3DCOLORWRITEENABLE_BLUE |
                    D3DCOLORWRITEENABLE_ALPHA);
            }
            device->SetPixelShaderConstantF(0, constant, 1);
            const HRESULT hr = device->DrawPrimitiveUP(
                D3DPT_TRIANGLESTRIP, 2, v, sizeof(R30GlowVertex));
            device->SetTexture(0, nullptr);
            return SUCCEEDED(hr);
        }

        bool R30CaptureSkyGlowSceneBeforeHud(
            IDirect3DDevice9* device)
        {
            if (!device || Settings::SkyGlowFactor <= 0 ||
                !FrameHadWorldStereo || !FrameHadDuplicatedDraw ||
                FrameRightDrawFailed || FrameStereoIncomplete ||
                !BackBuffer || !RightEyeSurface)
                return false;

            if (R30SkyGlowSceneCaptureEpoch == PresentEpoch)
                return true;
            if (!R30EnsureSkyGlowResources(device))
                return false;

            IDirect3DSurface9* eyeSurface[2]{
                BackBuffer, RightEyeSurface
            };
            bool ok = true;
            for (int eye = 0; eye < 2 && ok; ++eye)
            {
                IDirect3DSurface9* reduced = nullptr;
                if (FAILED(R30SkyGlow.reduced[eye]->GetSurfaceLevel(
                        0, &reduced)) || !reduced)
                {
                    ok = false;
                    break;
                }
                ok = SUCCEEDED(device->StretchRect(
                    eyeSurface[eye], nullptr, reduced, nullptr,
                    D3DTEXF_LINEAR));
                reduced->Release();
            }
            if (ok)
                R30SkyGlowSceneCaptureEpoch = PresentEpoch;
            return ok;
        }

        // This runs before any delegated R29/R26 draw too. A HUD rejected by
        // our stereo owner still reaches the screen and may contaminate the
        // Present-time bright-pass source if the clean snapshot failed.
        void R30BeforeScreenDrawForSkyGlow(
            IDirect3DDevice9* device,
            OutRunVR::GameSemantic::RenderScope scope)
        {
            if (!device || Settings::SkyGlowFactor <= 0 ||
                !IsGameDevice(device) || InternalStereoPass ||
                !TargetIsBackBuffer() ||
                !OutRunVR::GameSemantic::IsSkyGlowPreHudBoundary(scope) ||
                R30SkyGlowScreenDrawEpoch == PresentEpoch)
                return;

            // Stamp before attempting capture. A failed capture must never be
            // retried after this (possibly R29-owned) HUD draw reaches an eye.
            R30SkyGlowScreenDrawEpoch = PresentEpoch;
            R30CaptureSkyGlowSceneBeforeHud(device);
        }

        bool R30ApplyStereoSkyGlow(IDirect3DDevice9* device)
        {
            if (!device || Settings::SkyGlowFactor <= 0 ||
                !StereoWanted() || !FrameHadWorldStereo ||
                !FrameHadDuplicatedDraw || FrameRightDrawFailed ||
                FrameStereoIncomplete || !BackBuffer ||
                !RightEyeSurface)
                return true;

            // During OutRun's GOAL/TIMEUP and mission finish or stage warp,
            // the sky is redrawn at a scene boundary while old eye history
            // may still exist. Never add a second glow layer extracted from
            // those transient buffers. Normal gameplay keeps its independent
            // left/right bloom; world stereo and HUD draw calls are intact.
            if (Game::current_mode)
            {
                switch (static_cast<GameState>(*Game::current_mode))
                {
                case GameState::STATE_WARP:
                case GameState::STATE_RESTART:
                case GameState::STATE_GOAL:
                case GameState::STATE_TIMEUP:
                case GameState::STATE_LINK_TIMEUP:
                case GameState::STATE_GIVEUP:
                    return true;
                default:
                    break;
                }
            }

            // A screen draw was already submitted but its pre-HUD stereo scene
            // was never captured. Never use the current HUD-filled backbuffers
            // for bloom: +TIME, finish text and F11 otherwise become halos.
            // When there was no UI draw, retain the original Present fallback.
            if (R30SkyGlowSceneCaptureEpoch != PresentEpoch &&
                R30SkyGlowScreenDrawEpoch == PresentEpoch)
            {
                ++R30SkyGlowUiCaptureSkips;
                if (Settings::VRTelemetry && R30SkyGlowUiCaptureSkips == 1)
                    spdlog::warn(
                        "VR SKY GLOW: no clean pre-HUD scene; skipping additive glow instead of blooming HUD");
                return true;
            }

            if (!R30EnsureSkyGlowResources(device))
                return false;

            // Ensure may recreate both reduced eye textures after the first
            // pre-HUD capture (SkyGlow factor/eye extent changed mid-Present).
            // Once a screen producer has drawn, copying the live backbuffer
            // would bloom HUD/+TIME/F11. Skip only this optional glow pass.
            if (R30SkyGlowScreenDrawEpoch == PresentEpoch &&
                R30SkyGlowSceneCaptureEpoch != PresentEpoch)
            {
                ++R30SkyGlowUiCaptureSkips;
                return true;
            }

            IDirect3DStateBlock9* stateBlock = nullptr;
            IDirect3DSurface9* savedRt = nullptr;
            IDirect3DSurface9* savedDepth = nullptr;
            D3DVIEWPORT9 savedViewport{};
            if (FAILED(device->CreateStateBlock(
                    D3DSBT_ALL, &stateBlock)) ||
                !stateBlock ||
                FAILED(device->GetRenderTarget(0, &savedRt)) ||
                !savedRt ||
                FAILED(device->GetViewport(&savedViewport)))
            {
                if (savedRt) savedRt->Release();
                if (stateBlock) stateBlock->Release();
                return false;
            }
            const HRESULT depthHr =
                device->GetDepthStencilSurface(&savedDepth);
            const bool depthOk =
                SUCCEEDED(depthHr) || depthHr == D3DERR_NOTFOUND;
            if (!depthOk)
            {
                savedRt->Release();
                stateBlock->Release();
                return false;
            }

            bool ok = true;
            IDirect3DSurface9* eyeSurface[2]{
                BackBuffer, RightEyeSurface
            };
            for (int eye = 0; eye < 2 && ok; ++eye)
            {
                IDirect3DSurface9* reduced = nullptr;
                IDirect3DSurface9* temp = nullptr;
                if (FAILED(R30SkyGlow.reduced[eye]->GetSurfaceLevel(
                        0, &reduced)) || !reduced ||
                    FAILED(R30SkyGlow.temp[eye]->GetSurfaceLevel(
                        0, &temp)) || !temp)
                {
                    if (temp) temp->Release();
                    if (reduced) reduced->Release();
                    ok = false;
                    break;
                }

                if (R30SkyGlowSceneCaptureEpoch != PresentEpoch)
                {
                    ok = SUCCEEDED(device->StretchRect(
                        eyeSurface[eye], nullptr, reduced, nullptr,
                        D3DTEXF_LINEAR));
                }
                const float zero[4]{ 0, 0, 0, 0 };
                if (ok)
                {
                    // Bright pass overwrites the entire reduced target, so no
                    // Clear is needed. Clearing here before rebinding the RT
                    // would clear the game's current eye backbuffer.
                    ok = R30DrawSkyGlowPass(
                        device, temp,
                        R30SkyGlow.glowWidth,
                        R30SkyGlow.glowHeight,
                        R30SkyGlow.reduced[eye],
                        R30SkyGlow.bright, zero, false);
                }

                const float horizontal[4]{
                    1.0f /
                        static_cast<float>(R30SkyGlow.glowWidth),
                    0.0f, 0.0f, 0.0f
                };
                if (ok)
                    ok = R30DrawSkyGlowPass(
                        device, reduced,
                        R30SkyGlow.glowWidth,
                        R30SkyGlow.glowHeight,
                        R30SkyGlow.temp[eye],
                        R30SkyGlow.blur, horizontal, false);

                // TwoStep exists to reduce aliasing after a downsample.
                // At factor=1 there is no downsample, so a second full-resolution
                // blur only doubles bandwidth. Also make sure the vertical pass,
                // when requested for factor>1, is actually the composite source.
                const bool effectiveTwoStep =
                    Settings::SkyGlowTwoStep.get() &&
                    R30SkyGlow.factor > 1;
                // Horizontal blur writes reduced[eye]. If TwoStep is
                // disabled, that texture is the completed blur; temp[eye]
                // still contains only the earlier bright-pass image.
                IDirect3DTexture9* compositeSource =
                    R30SkyGlow.reduced[eye];
                if (effectiveTwoStep)
                {
                    const float vertical[4]{
                        0.0f,
                        1.0f /
                            static_cast<float>(R30SkyGlow.glowHeight),
                        0.0f, 0.0f
                    };
                    if (ok)
                        ok = R30DrawSkyGlowPass(
                            device, temp,
                            R30SkyGlow.glowWidth,
                            R30SkyGlow.glowHeight,
                            R30SkyGlow.reduced[eye],
                            R30SkyGlow.blur, vertical, false);
                    if (ok)
                        // Vertical blur writes temp[eye]. Composite from
                        // that *final* pass, never the old horizontal input.
                        compositeSource = R30SkyGlow.temp[eye];
                }

                const float composite[4]{ 0.38f, 0, 0, 0 };
                if (ok)
                    ok = R30DrawSkyGlowPass(
                        device, eyeSurface[eye],
                        BackBufferDesc.Width,
                        BackBufferDesc.Height,
                        compositeSource,
                        R30SkyGlow.composite, composite, true);

                temp->Release();
                reduced->Release();
            }

            // Apply the captured pipeline state first, then explicitly restore
            // RT/depth/viewport last. This guarantees the game bindings win even
            // if a driver/state-block implementation restores more state than
            // the code path historically relied on.
            bool restoreOk = SUCCEEDED(stateBlock->Apply());
            restoreOk =
                SUCCEEDED(device->SetRenderTarget(0, savedRt)) &&
                restoreOk;
            const HRESULT restoreDepth =
                device->SetDepthStencilSurface(savedDepth);
            restoreOk =
                (SUCCEEDED(restoreDepth) ||
                 (!savedDepth && restoreDepth == D3D_OK)) &&
                restoreOk;
            restoreOk =
                SUCCEEDED(device->SetViewport(&savedViewport)) &&
                restoreOk;
            savedRt->Release();
            if (savedDepth) savedDepth->Release();
            stateBlock->Release();

            if (ok && restoreOk)
            {
                ++R30SkyGlowFrames;
                if (!R30FirstSkyGlowLogged)
                {
                    R30FirstSkyGlowLogged = true;
                    spdlog::info(
                        "VR SKY GLOW: independent L/R extract + stereo blur + additive composite ACTIVE factor={} requestedTwoStep={} effectiveTwoStep={} buffer={}x{}",
                        R30SkyGlow.factor,
                        Settings::SkyGlowTwoStep.get() ? 1 : 0,
                        (Settings::SkyGlowTwoStep.get() && R30SkyGlow.factor > 1) ? 1 : 0,
                        R30SkyGlow.glowWidth,
                        R30SkyGlow.glowHeight);
                }
                return true;
            }

            ++R30SkyGlowFailures;
            if (!R30FirstSkyGlowFailureLogged)
            {
                R30FirstSkyGlowFailureLogged = true;
                spdlog::warn(
                    "VR SKY GLOW: stereo eye post-process failed; frame continues without enabling the stock mono glow chain");
            }
            return false;
        }

        ULONGLONG R30LastTelemetryMs = 0;

        void R30MaybeLogTelemetry()
        {
            if (!Settings::VRTelemetry)
                return;
            const ULONGLONG now = GetTickCount64();
            if (now - R30LastTelemetryMs < 5000)
                return;
            R30LastTelemetryMs = now;
            spdlog::info(
                "VR R51: bufferShadow[armed={},writes={},hits={},misses={},discardInvalid={},drawReadLocks=0] xyzrhw[world={},hud={},hudWorldLock={},semanticHudAcceptedXyzrhw={},semanticUnknownRejected={},overlay2DAccepted={},overlay2DDraws={},rhwPromote={},rhwOnlyDepth={},zOnlyDepth={},atomicFallback={},depthPreserve={},bilateralFallback={}] screen[all={},hud2d={},perspectiveHud={},worldBillboard={},semanticHudAcceptedVs={},c64SameNode={},c64OtherNode={},c64NoNode={}] fingerprint[draws={},sameNode={},otherNode={},noNode={},scopeMismatch={}] projected[semantic={},missingPayload={},buildAttempts={},buildOk={},buildFail={}] registry[published={},registered={},consumed={},staleCleared={}] r44[ownedWvp={},groupReuse={},spatial={},flat={}] skyGlow[frames={},failures={},factor={},buffer={}x{}]",
                R30BufferShadowCaptureArmed.load(std::memory_order_acquire) ? 1 : 0,
                R30ShadowWrites, R30ShadowReadHits, R30ShadowReadMisses,
                R30ShadowDiscardInvalidations,
                R30XyzrhwWorldEffectDraws, R30XyzrhwHudDraws,
                R30XyzrhwWorldLockedHudDraws,
                R47SemanticHudAccepted,
                R47SemanticUnknownRejected,
                R50SemanticOverlay2DAccepted,
                R50ScreenOverlay2DDraws,
                R30XyzrhwRhwWorldPromotions,
                R30XyzrhwRhwOnlyDepthEvidence,
                R30XyzrhwZOnlyDepthEvidence,
                R30XyzrhwAtomicFallbacks,
                R30XyzrhwDepthPreserveFallbacks,
                R30XyzrhwBilateralFallbacks,
                R30ScreenSpaceFovDraws, R30Hud2DDraws,
                R30PerspectiveHudDraws, R30WorldBillboardDraws,
                R51VsSemanticHudAccepted,
                R51VsSemanticHudC64SameNode,
                R51VsSemanticHudC64OtherNode,
                R51VsSemanticHudC64NoNode,
                R51ProducerFingerprintDraws,
                R51ProducerFingerprintSameNode,
                R51ProducerFingerprintOtherNode,
                R51ProducerFingerprintNoNode,
                R51ProducerFingerprintScopeMismatch,
                R57ProjectedSemanticObserved,
                R57ProjectedPayloadMissing,
                R57ProjectedBuildAttempts,
                R57ProjectedBuildSuccesses,
                R57ProjectedBuildFailures,
                OutRunVR::GameSemantic::SpriteNodeSemanticPublishedCount.load(
                    std::memory_order_relaxed),
                OutRunVR::GameSemantic::SpriteNodeSemanticRegistered.load(
                    std::memory_order_relaxed),
                OutRunVR::GameSemantic::SpriteNodeSemanticConsumed.load(
                    std::memory_order_relaxed),
                OutRunVR::GameSemantic::SpriteNodeSemanticStaleCleared.load(
                    std::memory_order_relaxed),
                R44OverlayOwnedWvpHits, R44OverlayOwnedWvpGroupHits,
                R44SpatialBillboardClassifications,
                R44FlatOverlayClassifications,
                R30SkyGlowFrames, R30SkyGlowFailures,
                R30SkyGlow.factor, R30SkyGlow.glowWidth,
                R30SkyGlow.glowHeight);
        }

        HRESULT __stdcall PresentDestR30(
            IDirect3DDevice9* device, const RECT* sourceRect,
            const RECT* destRect, HWND destWindowOverride,
            const RGNDATA* dirtyRegion)
        {
            R30MaybeLogTelemetry();
            if (Settings::SkyGlowFactor > 0 &&
                StereoWanted() && FrameHadWorldStereo &&
                FrameHadDuplicatedDraw &&
                !FrameRightDrawFailed && !FrameStereoIncomplete)
            {
                InternalPassScope guard;
                R30ApplyStereoSkyGlow(device);
            }
            return R30PresentR29Hook.stdcall<HRESULT>(
                device, sourceRect, destRect,
                destWindowOverride, dirtyRegion);
        }

        HRESULT __stdcall ResetDestR30(
            IDirect3DDevice9* device,
            D3DPRESENT_PARAMETERS* params)
        {
            R30ReleaseSkyGlowResources();
            R30SkyGlowSceneCaptureEpoch = R30NoSkyGlowEpoch;
            R30SkyGlowScreenDrawEpoch = R30NoSkyGlowEpoch;
            R30BufferShadowCaptureArmed.store(
                false, std::memory_order_release);
            return R30ResetR29Hook.stdcall<HRESULT>(device, params);
        }

        // User-adjustable projection-space HUD scale. The per-eye FOV affine
        // remains automatic; this value is only a common-centre size trim after
        // the headset-specific mapping.
        float R30HudScaleValue() noexcept
        {
            return std::clamp(Settings::VRHudScale.get(), 0.30f, 1.20f);
        }

        bool R57ProjectViewPoint(
            const OutRunVR::GameSemantic::ProjectedMarkerInfo& marker,
            const D3DMATRIX& transform,
            float& ndcX, float& ndcY) noexcept
        {
            if (!marker.valid ||
                !std::isfinite(marker.viewX) ||
                !std::isfinite(marker.viewY) ||
                !std::isfinite(marker.viewZ) ||
                !MatrixFinite(transform))
                return false;

            const float clipX =
                marker.viewX * transform._11 +
                marker.viewY * transform._21 +
                marker.viewZ * transform._31 +
                transform._41;
            const float clipY =
                marker.viewX * transform._12 +
                marker.viewY * transform._22 +
                marker.viewZ * transform._32 +
                transform._42;
            const float clipW =
                marker.viewX * transform._14 +
                marker.viewY * transform._24 +
                marker.viewZ * transform._34 +
                transform._44;
            // Working DX11 R57 mode 6 only rejects zero/near-zero W
            // for the game's original vehicle ordinal anchor. The later
            // R26 positive-W-only rejection can discard valid original
            // negative-view-Z vehicle markers before eye correction. Admit
            // signed W ONLY for an exact original ordinal source in the
            // explicit DX11 comparison mode; sky/lens/general world and
            // non-ordinal projected anchors retain the strict positive gate.
            const bool dx11OrdinalClipW =
                Settings::VRRankDx11ProducerReference.get() &&
                marker.exactOrdinalEyeCant;
            if (!std::isfinite(clipX) || !std::isfinite(clipY) ||
                !std::isfinite(clipW) ||
                (dx11OrdinalClipW
                    ? std::fabs(clipW) <= 1.0e-6f
                    : clipW <= 1.0e-6f))
                return false;

            ndcX = clipX / clipW;
            ndcY = clipY / clipW;
            return std::isfinite(ndcX) && std::isfinite(ndcY);
        }

        bool R57BuildProjectedMarkerDelta(
            const OutRunVRRenderer::LatchedStereoFrame& stereo,
            const D3DMATRIX& baseProjection,
            float deltaX[2], float deltaY[2],
            float* baseXOut = nullptr,
            float* baseYOut = nullptr) noexcept
        {
            const auto* marker =
                OutRunVR::GameSemantic::CurrentProjectedMarker();
            if (!marker || !marker->valid || !MatrixFinite(baseProjection))
                return false;

            float baseX = 0.0f;
            float baseY = 0.0f;
            if (!R57ProjectViewPoint(
                    *marker, baseProjection, baseX, baseY))
                return false;
            if (baseXOut)
                *baseXOut = baseX;
            if (baseYOut)
                *baseYOut = baseY;

            float headRaw[16]{};
            std::uint32_t headPoseSequence = 0;
            D3DMATRIX headInverse{};
            if (!OutRunVRRenderer::GetLatchedHeadInverse(
                    headRaw, headPoseSequence) ||
                headPoseSequence != stereo.poseSequence)
                return false;
            std::memcpy(&headInverse, headRaw, sizeof(headInverse));
            if (!MatrixFinite(headInverse))
                return false;

            const float centerEye[3]{
                0.5f * (stereo.eyeOffset[0][0] + stereo.eyeOffset[1][0]),
                0.5f * (stereo.eyeOffset[0][1] + stereo.eyeOffset[1][1]),
                0.5f * (stereo.eyeOffset[0][2] + stereo.eyeOffset[1][2])
            };
            const float identityOrientation[4]{
                0.0f, 0.0f, 0.0f, 1.0f
            };

            // The normal RenderScope + verified Calc3D2D marker MUST already
            // admit this projected draw. Original rank source provenance only
            // selects an eye-pose formula; it cannot grant renderer ownership.
            // The HMD-proven rival has no ordinal flag and remains bit-for-bit
            // on the previous R26 identity-eye/IPD path. No producer token
            // is consulted at this physical draw boundary.
            // The same rank source works in the user's DX11 build using
            // R57 mode 6: shared HeadInverse + identity eye orientation +
            // relative IPD/FOV. R26's ordinal-only canted-eye hypothesis
            // did not resolve Quest3 rank depth and is opt-in for A/B only.
            // Keep the exact Calc3D2D/valid-anchor admission and preserve
            // rival's existing identity-eye path.
            const bool exactOrdinalRank = marker->exactOrdinalEyeCant &&
                !Settings::VRRankDx11ReferenceEyePose.get();
            float exactEyeOffsets[2][3]{};
            float exactEyeOrientations[2][4]{};
            const float worldScale =
                Settings::VRWorldScale * Settings::VRStereoDepth;
            if (exactOrdinalRank &&
                (!std::isfinite(worldScale) || worldScale <= 0.0f ||
                 !OutRunVR::LensCentre::BuildHeadRelativeEyePose(
                     stereo.eyeOffset, stereo.eyeOrientation,
                     exactEyeOffsets, exactEyeOrientations)))
                return false;

            for (int eye = 0; eye < 2; ++eye)
            {
                const float relativeEye[3]{
                    stereo.eyeOffset[eye][0] - centerEye[0],
                    stereo.eyeOffset[eye][1] - centerEye[1],
                    stereo.eyeOffset[eye][2] - centerEye[2]
                };
                const D3DMATRIX eyePose =
                    MatrixFromQuaternionTranslation(
                        exactOrdinalRank ? exactEyeOrientations[eye] : identityOrientation,
                        exactOrdinalRank ? exactEyeOffsets[eye] : relativeEye,
                        worldScale);
                const D3DMATRIX eyeInverse = InverseRigid(eyePose);
                const D3DMATRIX eyeProjection =
                    ProjectionFromFov(
                        baseProjection, stereo.eyeFov[eye]);
                const D3DMATRIX eyeTransform =
                    MultiplyMatrix(
                        MultiplyMatrix(headInverse, eyeInverse),
                        eyeProjection);

                float eyeX = 0.0f;
                float eyeY = 0.0f;
                if (!R57ProjectViewPoint(
                        *marker, eyeTransform, eyeX, eyeY))
                    return false;
                deltaX[eye] = eyeX - baseX;
                deltaY[eye] = eyeY - baseY;
                if (!std::isfinite(deltaX[eye]) ||
                    !std::isfinite(deltaY[eye]) ||
                    std::fabs(deltaX[eye]) > 2.0f ||
                    std::fabs(deltaY[eye]) > 2.0f)
                    return false;
            }
            return true;
        }

        float R30HudAspectCompensation(
            const OutRunVRRenderer::LatchedStereoFrame& stereo) noexcept
        {
            if (!BackBufferDesc.Width || !BackBufferDesc.Height)
                return 1.0f;

            const float sourceAspect =
                static_cast<float>(BackBufferDesc.Width) /
                static_cast<float>(BackBufferDesc.Height);

            // R35.4: SharedPoseState already carries the runtime's actual
            // recommended per-eye render-target size. That pixel aspect is the
            // quantity that finally stretches a screen-space HUD sprite in the
            // OpenXR projection swapchain. Using angular FOV aspect was close,
            // but on Quest/VDXR it leaves circular HUD elements slightly tall.
            float targetAspectSum = 0.0f;
            int targetEyes = 0;
            if (SharedState &&
                SharedState->magic == OutRunVR::SharedMagic &&
                SharedState->protocolVersion ==
                    OutRunVR::SharedProtocolVersion)
            {
                for (int eye = 0; eye < 2; ++eye)
                {
                    const std::uint32_t w =
                        SharedState->recommendedWidth[eye];
                    const std::uint32_t h =
                        SharedState->recommendedHeight[eye];
                    if (!w || !h)
                        continue;
                    const float aspect =
                        static_cast<float>(w) /
                        static_cast<float>(h);
                    if (!std::isfinite(aspect) ||
                        aspect < 0.25f || aspect > 4.0f)
                        continue;
                    targetAspectSum += aspect;
                    ++targetEyes;
                }
            }

            // Fall back to the old angular estimate only if the host has not
            // published swapchain dimensions yet (startup/recovery).
            if (!targetEyes)
            {
                for (int eye = 0; eye < 2; ++eye)
                {
                    const float left =
                        std::tan(stereo.eyeFov[eye].angleLeft);
                    const float right =
                        std::tan(stereo.eyeFov[eye].angleRight);
                    const float up =
                        std::tan(stereo.eyeFov[eye].angleUp);
                    const float down =
                        std::tan(stereo.eyeFov[eye].angleDown);
                    const float horizontal = right - left;
                    const float vertical = up - down;
                    if (!std::isfinite(horizontal) ||
                        !std::isfinite(vertical) ||
                        horizontal <= 0.05f || vertical <= 0.05f)
                        continue;
                    const float aspect = horizontal / vertical;
                    if (!std::isfinite(aspect) ||
                        aspect < 0.25f || aspect > 4.0f)
                        continue;
                    targetAspectSum += aspect;
                    ++targetEyes;
                }
            }

            if (!targetEyes)
                return 1.0f;

            const float targetAspect =
                targetAspectSum / static_cast<float>(targetEyes);
            const float compensation = sourceAspect / targetAspect;
            if (!std::isfinite(compensation))
                return 1.0f;
            return std::clamp(compensation, 0.75f, 3.50f);
        }

        float R30HudPlaneViewZ(bool gameplayHudOwner) noexcept
        {
            // Keep external F11 ImGui's original plane and scale untouched.
            return gameplayHudOwner
                ? OutRunVRHud1080p::PlaneViewZ(
                    Settings::VRHudPlaneDistance.get()) : -2.50f;
        }

        void R30HudContainScale(
            const OutRunVRRenderer::LatchedStereoFrame& stereo,
            float& scaleX, float& scaleY) noexcept
        {
            (void)stereo;
            const float userScale = R30HudScaleValue();

            // R43: the finite HUD plane is reconstructed through the game's
            // base projection and then through each OpenXR eye projection.
            // Applying sourceAspect/eyeAspect again here was a second,
            // anisotropic aspect correction. On this run sourceOverTarget=2.569,
            // so HudScale=0.55 became X=0.55/Y=0.214 and visibly squashed the
            // complete HUD. Keep HUD scale uniform; projection handles aspect.
            // Original UIScaling handles 640x480 sprite positions first.
            // Fit the *final VR HUD* into the virtual 1920x1080 viewing
            // canvas without changing original positions or eye resolution.
            const float referenceFit =
                Settings::VRHud1080pReference.get()
                    ? OutRunVRHud1080p::ContainedScale(
                        BackBufferDesc.Width, BackBufferDesc.Height)
                    : 1.0f;
            scaleX = userScale * referenceFit;
            scaleY = userScale * referenceFit;
        }

        enum class R30ScreenSpaceKind : std::uint8_t
        {
            None,
            Hud2D,
            PerspectiveHud,
            ScreenOverlay2D,
            ProjectedScreenEffect2D,
            WorldBillboard,
            ProjectedWorldMarker2D
        };

        constexpr std::uint64_t R44OverlayWvpDrawWindow = 12u;
        // Original HUD glyphs may share the last game c64 for more than 12
        // draws, but a different shader epoch or older-frame WVP is not proof.
        constexpr std::uint64_t R30ExactHudRawWvpDrawWindow = 128u;
        std::uint64_t R30ExactHudExtendedRawWvp = 0;
        std::uint64_t R30ExactHudRawWvpMiss = 0;

        // Old HMD-proven R64 used live c64 when its 12-draw owner expired,
        // whereas modern R51 correctly fails closed to prevent head injection
        // twice. The user-observed 6th/6 regression may occur precisely at
        // that new fallback boundary. Observe which *original GOAL producer*
        // loses its genuine raw c64 rather than reverting the unsafe policy.
        void R30TraceGoalOriginalC64Status(bool recovered) noexcept
        {
            if (!Settings::VRTelemetry || !Game::current_mode ||
                !OutRunVR::GameSemantic::QueueRenderActive())
                return;
            const auto state = *Game::current_mode;
            unsigned stateIndex = 0;
            if (state == GameState::STATE_GOAL)
                stateIndex = 0u;
            else if (state == GameState::STATE_TIMEUP)
                stateIndex = 1u;
            else if (state == GameState::STATE_LINK_TIMEUP)
                stateIndex = 2u;
            else
                return;
            const auto producer =
                OutRunVR::GameSemantic::CurrentQueueProducerToken();
            const unsigned token = static_cast<unsigned>(producer);
            if (token >= 32u)
                return;
            static std::atomic<std::uint32_t> seen[6]{};
            const unsigned group = 2u * stateIndex +
                (recovered ? 1u : 0u);
            const std::uint32_t bit = 1u << token;
            if ((seen[group].fetch_or(
                    bit, std::memory_order_relaxed) & bit) != 0u)
                return;
            spdlog::info(
                "VR P0 GOAL RAW_C64_OWNER: status={} state={} producer={} scope={} queueEpoch={} missTotal={} recoveredTotal={}",
                recovered ? "RECOVERED" : "MISSING_FALLBACK_TO_R29",
                static_cast<int>(state),
                OutRunVR::GameSemantic::Name(producer),
                OutRunVR::GameSemantic::Name(
                    OutRunVR::GameSemantic::EffectiveScope()),
                OutRunVR::GameSemantic::CurrentQueueNodeEpoch(),
                R30ExactHudRawWvpMiss, R30ExactHudExtendedRawWvp);
        }

        bool R30GetExtendedRawWvpForExactHud(float outConstants[16]) noexcept
        {
            // Only exact ScreenHud qualifies for this route. Generic
            // queue-owned sprites use R30GetRecentRawWvpForQueueSprite,
            // with independent queue and shader epoch proof.
            if (!outConstants ||
                !OutRunVR::GameSemantic::CorroboratesHud(
                    OutRunVR::GameSemantic::EffectiveScope()))
                return false;
            std::uint64_t writeSerial = 0;
            std::uint64_t writeDrawSerial = 0;
            std::uintptr_t writeShader = 0;
            std::uint64_t writeShaderSerial = 0;
            std::uintptr_t currentShader = 0;
            std::uint64_t currentShaderSerial = 0;
            if (!OutRunVRRenderer::GetLastRawGameWvpWrite(
                    outConstants, writeSerial, writeDrawSerial,
                    writeShader, writeShaderSerial) ||
                !GetCurrentShaderEpoch(currentShader, currentShaderSerial) ||
                writeShader == 0 || writeShader != currentShader ||
                writeShaderSerial == 0 ||
                writeShaderSerial != currentShaderSerial)
                return false;
            const std::uint64_t currentDraw = TopLevelDrawSerial() + 1u;
            if (currentDraw <= writeDrawSerial ||
                currentDraw - writeDrawSerial > R30ExactHudRawWvpDrawWindow)
                return false;
            return true;
        }

        // Generic queued screen sprites and explicitly projected world
        // markers may share one game c64 for more than twelve draws. Prefer
        // the original same-shader c64 to any live, possibly head-injected
        // GPU register. Do not infer semantic ownership from ProducerToken;
        // a projected world marker also requires the actual recovered
        // Calc3D2D anchor. Verified world/non-marker routes stay untouched.
        bool R30GetRecentRawWvpForQueueSprite(
            float outConstants[16]) noexcept
        {
            if (!outConstants || !OutRunVR::GameSemantic::QueueRenderActive())
                return false;
            const auto scope = OutRunVR::GameSemantic::EffectiveScope();
            const bool screenOverlay =
                OutRunVR::GameSemantic::CorroboratesScreenOverlay2D(scope);
            const bool projectedMarker =
                OutRunVR::GameSemantic::CorroboratesProjectedWorldMarker(scope) &&
                OutRunVR::GameSemantic::CurrentProjectedMarker() != nullptr;
            if (!screenOverlay && !projectedMarker)
                return false;
            std::uint64_t writeSerial = 0;
            std::uint64_t writeDrawSerial = 0;
            std::uintptr_t writeShader = 0;
            std::uint64_t writeShaderSerial = 0;
            std::uintptr_t currentShader = 0;
            std::uint64_t currentShaderSerial = 0;
            if (!OutRunVRRenderer::GetLastRawGameWvpWrite(
                    outConstants, writeSerial, writeDrawSerial,
                    writeShader, writeShaderSerial) ||
                !GetCurrentShaderEpoch(currentShader, currentShaderSerial) ||
                writeShader == 0 || writeShader != currentShader ||
                writeShaderSerial == 0 ||
                writeShaderSerial != currentShaderSerial)
                return false;
            const std::uint64_t currentDraw = TopLevelDrawSerial() + 1u;
            return currentDraw > writeDrawSerial &&
                currentDraw - writeDrawSerial <= R30ExactHudRawWvpDrawWindow;
        }

        bool R30ExactSceneEffectScope() noexcept
        {
            const auto scope = OutRunVR::GameSemantic::EffectiveScope();
            return scope == OutRunVR::GameSemantic::RenderScope::SceneEffect ||
                OutRunVR::GameSemantic::CorroboratesProjectedScreenEffect(scope);
        }

        bool R30GetExtendedRawWvpForExactSceneEffect(
            float outConstants[16]) noexcept
        {
            // Never grant generic alpha/unknown draws this ownership. The
            // original mod scopes Clr_SceneEffect and EXE+0xCABE precisely.
            if (!outConstants || !R30ExactSceneEffectScope())
                return false;
            std::uint64_t writeSerial = 0;
            std::uint64_t writeDrawSerial = 0;
            std::uintptr_t writeShader = 0;
            std::uint64_t writeShaderSerial = 0;
            std::uintptr_t currentShader = 0;
            std::uint64_t currentShaderSerial = 0;
            if (!OutRunVRRenderer::GetLastRawGameWvpWrite(
                    outConstants, writeSerial, writeDrawSerial,
                    writeShader, writeShaderSerial) ||
                !GetCurrentShaderEpoch(currentShader, currentShaderSerial) ||
                writeShader == 0 || writeShader != currentShader ||
                writeShaderSerial == 0 ||
                writeShaderSerial != currentShaderSerial)
                return false;
            const std::uint64_t currentDraw = TopLevelDrawSerial() + 1u;
            return currentDraw > writeDrawSerial &&
                currentDraw - writeDrawSerial <= R30ExactHudRawWvpDrawWindow;
        }

        bool R44GetOwnedRawOverlayWvp(
            float outConstants[16], std::uint64_t* drawAge = nullptr) noexcept
        {
            if (!outConstants ||
                CurrentVertexShaderIdentity.load(std::memory_order_acquire) == 0)
                return false;

            std::uint64_t writeSerial = 0;
            std::uint64_t writeDrawSerial = 0;
            std::uintptr_t writeShader = 0;
            std::uint64_t writeShaderSerial = 0;
            std::uintptr_t currentShader = 0;
            std::uint64_t currentShaderSerial = 0;
            if (!OutRunVRRenderer::GetLastRawGameWvpWrite(
                    outConstants, writeSerial, writeDrawSerial,
                    writeShader, writeShaderSerial) ||
                !GetCurrentShaderEpoch(currentShader, currentShaderSerial) ||
                writeShader != currentShader ||
                writeShaderSerial != currentShaderSerial)
                return false;

            // R45: R30 is the outer draw hook and R23 increments its top-level
            // serial only after this classifier calls down into R26/R23. The
            // active HUD path therefore queries R23 through the neutral owner
            // API and classifies the current outer draw as serial + 1.
            const std::uint64_t currentOuterDrawSerial =
                TopLevelDrawSerial() + 1u;
            if (currentOuterDrawSerial <= writeDrawSerial)
                return false;
            const std::uint64_t age =
                currentOuterDrawSerial - writeDrawSerial;
            if (age == 0 || age > R44OverlayWvpDrawWindow)
                return false;

            ++R44OverlayOwnedWvpHits;
            if (age > 1)
                ++R44OverlayOwnedWvpGroupHits;
            if (drawAge)
                *drawAge = age;
            return true;
        }


        // Strict original-game C993 source proof. Bind the captured game c64
        // to the pose generation that produced it; a failed BeginScene or a
        // re-latch can occur without a successful Present invalidating c64.
        // The same shader, short draw
        // distance, or a live (possibly already head-injected) GPU c64 do not
        // establish which original sun/halo uploaded these constants.
        bool R30GetExactLensCentreRawWvp(float out[16]) noexcept
        {
            using namespace OutRunVR::GameSemantic;
            const auto drawCommand = CapturePhysicalDrawCommand();
            const auto currentLensCentreCallEpoch =
                CurrentLensCentreCallEpoch;
            if (!out || QueueRenderActive() ||
                EffectiveScope() != RenderScope::WorldBillboard ||
                CurrentRenderProducerToken() != ProducerToken::LensFlareCentre ||
                currentLensCentreCallEpoch == 0 ||
                currentLensCentreCallEpoch != drawCommand.lensCentreCallEpoch ||
                !drawCommand.IsDirectWorldLensCentre())
                return false;
            std::uint64_t writeSerial = 0, writeDraw = 0;
            std::uintptr_t writeShader = 0, currentShader = 0;
            std::uint64_t writeShaderEpoch = 0, currentShaderEpoch = 0;
            RenderScope sourceScope = RenderScope::None;
            std::uint64_t queueEpoch = 0;
            const void* queueNode = nullptr;
            ProducerToken sourceProducer = ProducerToken::None;
            if (!OutRunVRRenderer::GetLastRawGameWvpWrite(
                    out, writeSerial, writeDraw, writeShader, writeShaderEpoch) ||
                !OutRunVRRenderer::GetLastGameWvpSemanticProvenance(
                    sourceScope, queueEpoch, queueNode, sourceProducer) ||
                !GetCurrentShaderEpoch(currentShader, currentShaderEpoch))
                return false;

            // Keep the R26 protected path in sync with the already-reviewed
            // R84 C993 source proof. The physical draw serial is incremented
            // before this hook, so advancing it again makes the immediately
            // preceding original c64 upload appear one draw too old. Also
            // accept the exact same-call SceneEffect upload that the original
            // C993 producer legitimately performs before restoring its
            // WorldBillboard scope for the physical sun draw.
            const auto writtenCall =
                OutRunVRRenderer::GetLastGameWvpLensCentreCallEpoch();
            const auto currentDraw = TopLevelDrawSerial();
            const bool spatialCentreSource =
                OutRunVR::LensCentre::AdmitsCentreRawSourceScope(
                    sourceScope, sourceProducer, queueNode,
                    currentLensCentreCallEpoch, writtenCall,
                    currentDraw, writeDraw);
            const bool owned = OutRunVR::LensCentre::OwnsRawWvp({
                currentLensCentreCallEpoch,
                writtenCall,
                OutRunVRRenderer::GetCurrentLatchedPoseEpoch(),
                OutRunVRRenderer::GetLastGameWvpPoseEpoch(),
                currentDraw, writeDraw,
                currentShader, writeShader,
                currentShaderEpoch, writeShaderEpoch,
                spatialCentreSource,
                sourceProducer == ProducerToken::LensFlareCentre,
                queueNode == nullptr
            });
            if (Settings::VRTelemetry)
            {
                spdlog::info(
                    "VR TRACE LENS C64 PROOF FULL: owned={} scope={} producer={} "
                    "currentCall={} writtenCall={} currentDraw={} writtenDraw={} "
                    "currentShader=0x{:X} writtenShader=0x{:X} "
                    "currentShaderEpoch={} writtenShaderEpoch={} "
                    "currentPoseEpoch={} writtenPoseEpoch={} spatialCentreSource={} "
                    "producerMatch={} noQueue={}",
                    owned ? 1 : 0, static_cast<unsigned>(sourceScope),
                    OutRunVR::GameSemantic::Name(sourceProducer),
                    currentLensCentreCallEpoch, writtenCall, currentDraw, writeDraw,
                    currentShader, writeShader, currentShaderEpoch, writeShaderEpoch,
                    OutRunVRRenderer::GetCurrentLatchedPoseEpoch(),
                    OutRunVRRenderer::GetLastGameWvpPoseEpoch(),
                    spatialCentreSource ? 1 : 0,
                    sourceProducer == ProducerToken::LensFlareCentre ? 1 : 0,
                    queueNode == nullptr ? 1 : 0);
                static std::atomic<std::uint64_t> proofChecks{ 0 };
                const auto n = proofChecks.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if (n <= 16 || (n & (n - 1)) == 0)
                    spdlog::info(
                        "VR SUN C993 SOURCE PROOF: owned={} scope={} producer={} currentCall={} writtenCall={} currentDraw={} writtenDraw={} shaderMatch={} shaderEpochMatch={} poseMatch={} noQueue={} checks={}",
                        owned ? 1 : 0,
                        static_cast<unsigned>(sourceScope),
                        OutRunVR::GameSemantic::Name(sourceProducer),
                        currentLensCentreCallEpoch, writtenCall,
                        currentDraw, writeDraw,
                        currentShader != 0 && currentShader == writeShader ? 1 : 0,
                        currentShaderEpoch != 0 &&
                            currentShaderEpoch == writeShaderEpoch ? 1 : 0,
                        OutRunVRRenderer::GetCurrentLatchedPoseEpoch() != 0 &&
                            OutRunVRRenderer::GetCurrentLatchedPoseEpoch() ==
                                OutRunVRRenderer::GetLastGameWvpPoseEpoch() ? 1 : 0,
                        queueNode == nullptr ? 1 : 0, n);
            }
            return owned;
        }

        enum class R44OverlayMatrixKind : std::uint8_t
        {
            Unknown,
            FlatHud,
            SpatialBillboard
        };

        R44OverlayMatrixKind R44ClassifyOwnedOverlayMatrix(
            float rawWvp[16]) noexcept
        {
            if (!rawWvp)
                return R44OverlayMatrixKind::Unknown;

            float projectionRaw[16]{};
            if (!OutRunVRRenderer::GetRendererBaseProjection(projectionRaw))
                return R44OverlayMatrixKind::Unknown;

            D3DMATRIX uploadedT{};
            D3DMATRIX baseProjection{};
            D3DMATRIX inverseProjection{};
            std::memcpy(&uploadedT, rawWvp, sizeof(uploadedT));
            std::memcpy(&baseProjection, projectionRaw, sizeof(baseProjection));
            const D3DMATRIX stockWvp = TransposeMatrix(uploadedT);
            if (!MatrixFinite(stockWvp) || !MatrixFinite(baseProjection) ||
                !InvertMatrix(baseProjection, inverseProjection))
                return R44OverlayMatrixKind::Unknown;

            const D3DMATRIX worldView =
                MultiplyMatrix(stockWvp, inverseProjection);
            if (!MatrixFinite(worldView))
                return R44OverlayMatrixKind::Unknown;

            const float affineError =
                std::fabs(worldView._14) + std::fabs(worldView._24) +
                std::fabs(worldView._34) + std::fabs(worldView._44 - 1.0f);
            const float viewDepth = std::fabs(worldView._43);
            const float clipW =
                worldView._43 * baseProjection._34 + baseProjection._44;
            if (!std::isfinite(affineError) || !std::isfinite(viewDepth) ||
                !std::isfinite(clipW) || clipW <= 0.05f)
                return R44OverlayMatrixKind::Unknown;

            // R44: OutRun often uploads one c64 then emits several glyph/sprite
            // draws with the same shader. A spatial vehicle marker remains an
            // affine WorldView at real scene depth. Results/time-record text is
            // a near/screen overlay and must converge on the HUD plane instead
            // of falling through to R13 zero-disparity replay.
            if (affineError <= 0.02f &&
                viewDepth >= 1.25f && viewDepth < 1000000.0f)
                return R44OverlayMatrixKind::SpatialBillboard;
            if (viewDepth < 1.25f || affineError > 0.02f)
                return R44OverlayMatrixKind::FlatHud;
            return R44OverlayMatrixKind::Unknown;
        }

        R30ScreenSpaceKind R30ClassifyScreenSpacePass(
            IDirect3DDevice9* device) noexcept
        {
            if (!device || !TargetIsBackBuffer())
                return R30ScreenSpaceKind::None;

            const auto semanticScope =
                OutRunVR::GameSemantic::EffectiveScope();
            R30TracePreRestartHudDrawForm(device, 0u);

            // Exact R71/R74 result/+TIME producer evidence survives queue
            // ownership only if this draw sees the original registered node.
            // A first-hit diagnostic separates missing producer tags from
            // shader c64/FVF/recovery rejection without changing render policy.
            if (Settings::VRTelemetry &&
                OutRunVR::GameSemantic::QueueRenderActive())
            {
                const auto producer =
                    OutRunVR::GameSemantic::CurrentQueueProducerToken();
                const unsigned family = static_cast<unsigned>(producer);
                constexpr unsigned first = static_cast<unsigned>(
                    OutRunVR::GameSemantic::ProducerToken::OutRunStagePrintf);
                // Include the two distinct GOAL helper parents appended
                // after legacy families; their exact source identity is
                // only diagnostic and never grants rendering permission.
                constexpr unsigned last = static_cast<unsigned>(
                    OutRunVR::GameSemantic::ProducerToken::GoalTime150);
                if (family >= first && family <= last && family < 32)
                {
                    static std::uint32_t reportedResultProducerBits = 0;
                    const std::uint32_t bit = 1u << family;
                    if ((reportedResultProducerBits & bit) == 0)
                    {
                        reportedResultProducerBits |= bit;
                        spdlog::info(
                            "VR P0 RESULT DRAW ROUTE: producer={} scope={} gameState={} mode={} queueEpoch={} shaderPresent={}",
                            OutRunVR::GameSemantic::Name(producer),
                            OutRunVR::GameSemantic::Name(semanticScope),
                            Game::current_mode
                                ? static_cast<int>(*Game::current_mode) : -1,
                            Game::game_mode ? *Game::game_mode : -1,
                            OutRunVR::GameSemantic::CurrentQueueNodeEpoch(),
                            CurrentVertexShaderIdentity.load(
                                std::memory_order_acquire) != 0 ? 1 : 0);
                    }
                }
            }
            const bool semanticHud =
                OutRunVR::GameSemantic::CorroboratesHud(semanticScope);
            const bool semanticSceneEffect =
                semanticScope == OutRunVR::GameSemantic::RenderScope::SceneEffect;
            const bool semanticProjectedScreen =
                OutRunVR::GameSemantic::CorroboratesProjectedScreenEffect(
                    semanticScope);
            const bool semanticWorld =
                OutRunVR::GameSemantic::CorroboratesWorld(semanticScope);
            const bool semanticProjectedWorld =
                OutRunVR::GameSemantic::CorroboratesProjectedWorldMarker(
                    semanticScope);
            const bool semanticOverlay2D =
                OutRunVR::GameSemantic::CorroboratesScreenOverlay2D(
                    semanticScope);
            // Source-call time windows cannot identify one child in the
            // multi-object flare flush. The current retail 405890 PMT receipt
            // can, and preserves that child's own native WVP.
            const bool exactOpaqueAxisLensPmt =
                semanticSceneEffect &&
                OutRunVR::GameSemantic::ExactProjectedLensAxisPmtActive();


            // Diagnostic-only exact-producer fingerprint. This deliberately
            // does not participate in any return/classification decision:
            // existing RenderScope + projection/world gates remain authoritative.
            OutRunVR::GameSemantic::RenderScope c64Scope =
                OutRunVR::GameSemantic::RenderScope::None;
            std::uint64_t c64NodeEpoch = 0;
            const void* c64Node = nullptr;
            OutRunVR::GameSemantic::ProducerToken c64Producer =
                OutRunVR::GameSemantic::ProducerToken::None;
            // All c64/node-relation counters below are diagnostics emitted
            // only by R30MaybeLogTelemetry(). Keep their provenance lookup off
            // the normal HUD draw path when telemetry is disabled.
            bool c64Provenance = false;
            if (Settings::VRTelemetry)
            {
                c64Provenance =
                    OutRunVRRenderer::GetLastGameWvpSemanticProvenance(
                        c64Scope, c64NodeEpoch, c64Node, c64Producer);
            }
            if (Settings::VRTelemetry && c64Provenance &&
                c64Producer != OutRunVR::GameSemantic::ProducerToken::None)
            {
                ++R51ProducerFingerprintDraws;
                const auto drawNode =
                    OutRunVR::GameSemantic::CurrentQueueNode();
                const auto drawEpoch =
                    OutRunVR::GameSemantic::CurrentQueueNodeEpoch();
                const bool sameNode = drawNode && c64Node == drawNode &&
                    c64NodeEpoch == drawEpoch;
                if (sameNode)
                    ++R51ProducerFingerprintSameNode;
                else if (c64Node)
                    ++R51ProducerFingerprintOtherNode;
                else
                    ++R51ProducerFingerprintNoNode;
                if (c64Scope != semanticScope)
                    ++R51ProducerFingerprintScopeMismatch;

                const auto producerIndex =
                    static_cast<unsigned>(c64Producer);
                if (producerIndex < 32)
                {
                    const std::uint32_t producerBit =
                        1u << producerIndex;
                    if ((R51ProducerFingerprintLoggedMask &
                            producerBit) == 0)
                    {
                        R51ProducerFingerprintLoggedMask |= producerBit;
                        spdlog::info(
                            "VR R51 DRAW FINGERPRINT: producer={} c64Scope={} drawScope={} nodeRelation={}",
                            OutRunVR::GameSemantic::Name(c64Producer),
                            OutRunVR::GameSemantic::Name(c64Scope),
                            OutRunVR::GameSemantic::Name(semanticScope),
                            sameNode ? "SAME" :
                                (c64Node ? "OTHER" : "NONE"));
                    }
                }
            }

            // The exact projected route requires both explicit semantic
            // ownership and the recovered Calc3D2D payload on this queue node.
            // ProducerToken remains diagnostic-only and never grants ownership.
            if (semanticProjectedWorld)
            {
                const auto* marker =
                    OutRunVR::GameSemantic::CurrentProjectedMarker();
                if (Settings::VRTelemetry)
                {
                    ++R57ProjectedSemanticObserved;
                    if (!marker || !marker->valid)
                        ++R57ProjectedPayloadMissing;

                }
                return marker && marker->valid
                    ? R30ScreenSpaceKind::ProjectedWorldMarker2D
                    : R30ScreenSpaceKind::None;
            }

            // R69: the exact CABE lens producer has already converted its
            // world anchor to centre-eye screen coordinates through Calc3D2D.
            // Treat it as its own screen-effect class so it can be fused at the
            // same centre-eye placement in both HMD eyes. Do not route it
            // through WorldBillboard/PerspectiveHud and apply head/IPD twice.
            if (semanticProjectedScreen)
                return R30ScreenSpaceKind::ProjectedScreenEffect2D;
            if (exactOpaqueAxisLensPmt)
                return R30ScreenSpaceKind::ProjectedScreenEffect2D;

            // Generic queue membership is not an exact named HUD or
            // world producer, but R51's *accepted* ScreenOverlay2D VS
            // route also enters R30BuildScreenSpaceEyeConstants' finite,
            // recentered common HUD plane (after original c64 proof).
            // The fixed-function XYZRHW route independently builds that
            // finite plane. Do not confuse this early semantic return
            // with the final per-eye transformation or widen unknown alpha.
            if (semanticOverlay2D)
                return R30ScreenSpaceKind::ScreenOverlay2D;

            // R48 final-test policy: screen/perspective HUD ownership comes only
            // from exact game semantics. SceneEffect is separately exact:
            // hooks_graphics scopes Clr_SceneEffect from the original mod, so
            // its own recovered WVP may be reviewed without reopening the old
            // broad alpha-draw heuristic.
            if (!semanticHud && !semanticWorld && !semanticSceneEffect &&
                !semanticProjectedScreen)
                return R30ScreenSpaceKind::None;

            float projection[16]{};
            if (!OutRunVRRenderer::GetRendererBaseProjection(projection))
                return R30ScreenSpaceKind::None;

            const auto projectionClass =
                OutRunVR::PassPolicy::ClassifyProjectionSignature(
                    projection[11], projection[15]);

            if (semanticSceneEffect)
            {
                // P0: EXE+0xCABE is the exact lens producer. SceneEffect remains
                // the original-mod scope for other screen effects. Both routes
                // require an owned game WVP; neither may promote generic alpha.
                // Original FixZBufferPrecision deliberately scopes
                // Clr_SceneEffect around screen effects/lens flare. Historical
                // R41 HMD work showed lens-player/billboard effects can carry
                // a real affine WorldView despite depth-disabled alpha state.
                // Re-enable that matrix proof only inside this exact scope.
                if (projectionClass !=
                    OutRunVR::PassPolicy::ProjectionClass::Perspective3D)
                    return R30ScreenSpaceKind::None;

                float rawWvp[16]{};
                if (!R44GetOwnedRawOverlayWvp(rawWvp) &&
                    !R30GetExtendedRawWvpForExactSceneEffect(rawWvp))
                    return R30ScreenSpaceKind::None;
                const auto matrixKind =
                    R44ClassifyOwnedOverlayMatrix(rawWvp);
                if (matrixKind == R44OverlayMatrixKind::SpatialBillboard)
                {
                    ++R44SpatialBillboardClassifications;
                    return R30ScreenSpaceKind::WorldBillboard;
                }
                if (matrixKind == R44OverlayMatrixKind::FlatHud)
                {
                    ++R44FlatOverlayClassifications;
                    // 2026-10-30 Quest3 runtime falsified the experimental
                    // deferred-ray promotion: it split the entire flare into
                    // two binocular images. Keep deferred flat lens children
                    // on their original finite PerspectiveHud classification.
                    // Exact C993 / explicit ProjectedScreenEffect2D retains its
                    // independent optical-ray path and is not a UI-canvas draw.
                    return R30ScreenSpaceKind::PerspectiveHud;
                }
                return R30ScreenSpaceKind::None;
            }

            if (semanticWorld)
            {
                // Exact rival-car WORLD_BILLBOARD tags never become HUD.
                // If the live draw already has a verified/rebindable world WVP,
                // let the lower R9/R28 world owner handle it directly. R30 only
                // reconstructs a billboard when those stricter world owners
                // cannot prove the current draw.
                if (projectionClass ==
                    OutRunVR::PassPolicy::ProjectionClass::Perspective3D)
                {
                    // C993's centre is an independently sourced original
                    // game c64. A previously verified road shader/epoch is NOT
                    // ownership evidence for this different sun object.
                    // Route the exact centre before both historical world
                    // gates, or leave its original game draw untouched when
                    // the source/pose proof is missing. Do not promote CABE
                    // outer discs or queued/other world billboards.
                    const bool exactCentre =
                        !OutRunVR::GameSemantic::QueueRenderActive() &&
                        OutRunVR::GameSemantic::CurrentRenderProducerToken() ==
                            OutRunVR::GameSemantic::ProducerToken::LensFlareCentre;
                    float centreRaw[16]{};
                    const bool exactRawOwned =
                        exactCentre && R30GetExactLensCentreRawWvp(centreRaw);
                    const auto centreRoute =
                        OutRunVR::LensCentre::SelectWorldRoute(
                            exactCentre, exactRawOwned);
                    // HMD 2026-10-21: user sees two suns even after C993
                    // was suppressed. Probe exact WVP admission BEFORE any
                    // world promotion: do not invent coordinates from a
                    // neighboring SceneEffect, sky draw or CABE disc.
                    if (exactCentre && Settings::VRTelemetry)
                    {
                        static std::uint64_t sunRouteHits = 0;
                        const auto hits = ++sunRouteHits;
                        if (hits <= 8 || (hits & (hits - 1)) == 0)
                            spdlog::info(
                                "VR SUN C993 WORLD PROOF: hits={} rawOwned={} "
                                "worldRoute={} drawSerial={} poseEpoch={} "
                                "lensEpoch={}",
                                hits, exactRawOwned ? 1 : 0,
                                static_cast<int>(centreRoute),
                                TopLevelDrawSerial() + 1u,
                                OutRunVRRenderer::GetCurrentLatchedPoseEpoch(),
                                OutRunVR::GameSemantic::CurrentLensCentreCallEpoch);
                    }
                    if (centreRoute ==
                        OutRunVR::LensCentre::WorldRoute::PreserveOriginal)
                        return R30ScreenSpaceKind::None;
                    if (centreRoute ==
                        OutRunVR::LensCentre::WorldRoute::ExactCentreStereo)
                    {
                        ++R44SpatialBillboardClassifications;
                        return R30ScreenSpaceKind::WorldBillboard;
                    }

                    // Ordinary confirmed world geometry retains the original
                    // verified/rebindable R26/R28 lower-owner fast path.
                    if (CurrentDrawMatchesVerifiedWorld(device))
                        return R30ScreenSpaceKind::None;
                    std::uintptr_t reboundShader = 0;
                    std::uint64_t reboundSerial = 0;
                    if (R28CanRebindVerifiedWorld(
                            device, reboundShader, reboundSerial))
                        return R30ScreenSpaceKind::None;
                    ++R44SpatialBillboardClassifications;
                    return R30ScreenSpaceKind::WorldBillboard;
                }
                return R30ScreenSpaceKind::None;
            }

            if (semanticHud)
            {
                if (Settings::VRTelemetry)
                {
                    ++R51VsSemanticHudAccepted;
                    if (c64Provenance)
                    {
                        const auto drawNode =
                            OutRunVR::GameSemantic::CurrentQueueNode();
                        const auto drawEpoch =
                            OutRunVR::GameSemantic::CurrentQueueNodeEpoch();
                        if (drawNode && c64Node == drawNode &&
                            c64NodeEpoch == drawEpoch)
                            ++R51VsSemanticHudC64SameNode;
                        else if (c64Node)
                            ++R51VsSemanticHudC64OtherNode;
                        else
                            ++R51VsSemanticHudC64NoNode;
                    }
                    else
                    {
                        ++R51VsSemanticHudC64NoNode;
                    }
                }
            }

            if (projectionClass ==
                OutRunVR::PassPolicy::ProjectionClass::Orthographic2D)
                return R30ScreenSpaceKind::Hud2D;
            if (projectionClass !=
                OutRunVR::PassPolicy::ProjectionClass::Perspective3D)
                return R30ScreenSpaceKind::None;

            // A SCREEN_HUD node may still use the game's perspective sprite
            // shader (+TIME, checkpoint, goal/finish results, 6th/6 and glyphs).
            // The canonical EXE producer and consumed SpriteNode semantic are
            // stronger than a *stale* verified-world shader/c64 match left by
            // the preceding road/car draw. This exact branch may never use the
            // generic R28 world-rebind gate as a veto: that was forcing HUD
            // content back down R9/R13 into identical-eye/head-locked replay.
            // Conversely, the semanticWorld path above retains both strict
            // world verification gates, so no unknown/world draw is promoted.
            ++R44FlatOverlayClassifications;
            return R30ScreenSpaceKind::PerspectiveHud;
        }

        bool R30BuildEyeAffine(
            const OutRunVRRenderer::LatchedStereoFrame& stereo,
            float eyeScale[2], float eyeOffset[2]) noexcept
        {
            float tanLeft[2]{};
            float tanRight[2]{};
            float width[2]{};
            for (int eye = 0; eye < 2; ++eye)
            {
                tanLeft[eye] = std::tan(stereo.eyeFov[eye].angleLeft);
                tanRight[eye] = std::tan(stereo.eyeFov[eye].angleRight);
                width[eye] = tanRight[eye] - tanLeft[eye];
                if (!std::isfinite(tanLeft[eye]) ||
                    !std::isfinite(tanRight[eye]) ||
                    !std::isfinite(width[eye]) || width[eye] <= 0.05f)
                    return false;
            }

            const float commonLeft = 0.5f * (tanLeft[0] + tanLeft[1]);
            const float commonRight = 0.5f * (tanRight[0] + tanRight[1]);
            const float commonWidth = commonRight - commonLeft;
            const float commonSum = commonRight + commonLeft;
            if (!std::isfinite(commonWidth) || commonWidth <= 0.05f)
                return false;

            for (int eye = 0; eye < 2; ++eye)
            {
                const float eyeSum = tanRight[eye] + tanLeft[eye];
                const float scale = commonWidth / width[eye];
                const float offset = (commonSum - eyeSum) / width[eye];
                if (!std::isfinite(scale) || !std::isfinite(offset) ||
                    scale < 0.50f || scale > 1.50f ||
                    std::fabs(offset) > 0.50f)
                    return false;
                eyeScale[eye] = scale;
                eyeOffset[eye] = offset;
            }
            return true;
        }

        struct R30XyzrhwState
        {
            OutRunVRRenderer::LatchedStereoFrame stereo{};
            D3DVIEWPORT9 viewport{};
            float eyeScale[2]{};
            float eyeOffset[2]{};
            float worldScaleX[2]{};
            float worldOffsetX[2]{};
            float worldScaleY[2]{};
            float worldOffsetY[2]{};
            float parallaxPerRhwX[2]{};
            float parallaxPerRhwY[2]{};
            D3DMATRIX baseProjection{};
            D3DMATRIX inverseBaseProjection{};
            D3DMATRIX eyeProjection[2]{};
            D3DMATRIX eyeInverse[2]{};
            D3DMATRIX hudViewProjection[2]{};
            float hudClipX[2][3]{};
            float hudClipY[2][3]{};
            float hudClipW[2][3]{};
            bool hudWorldLockValid = false;
            // Game/UI vertices can be authored on the forced 1920x1080
            // logical canvas while the physical D3D9Ex backbuffer is the live
            // OpenXR eye extent. CPU-projected world particles are a DIFFERENT
            // source space: retail 418CF0 derives XY from the original
            // 0x740C8C/90 screen coefficients before submitting FVF 0x144
            // XYZRHW. Keep that world source separate from HUD ownership.
            bool logicalUiSourceCanvas = false;
            bool gameProjectedWorldSourceCanvas = false;
            float gameProjectedWorldCenterX = 0.0f;
            float gameProjectedWorldCenterY = 0.0f;
            bool screenOverlay2D = false;
            bool projectedWorldMarker = false;
            float projectedDeltaX[2]{};
            float projectedDeltaY[2]{};
            float projectedBaseX = 0.0f;
            float projectedBaseY = 0.0f;
            bool fullWorldReprojection = false;
            bool depthTestEnabled = false;
            // Exact 418CF0 fast-state proof. SetRenderTarget(0) resets the
            // viewport to the full new target automatically; when the source
            // viewport is already that full target, explicit right/restore
            // SetViewport calls are redundant. If both Z and stencil tests are
            // disabled, the matching LEFT depth surface may remain bound while
            // drawing the RIGHT color target, avoiding two more state binds.
            bool fullTargetViewport = false;
            bool depthStencilUnused = false;
            bool rhwDepthEvidence = false;
            bool worldEffect = false;
            bool worldEvidenceAuthoritative = false;
        };

        // Shared exact-result ownership is needed by both the shader HUD
        // path and the fixed-function/XYZRHW path below. Declare it before
        // the first consumer; unrelated HUD, menus and world effects retain R26.
        bool R30IsExactResultHudDraw() noexcept;
        bool R30ConfigureXyzrhwWorldEffect(
            IDirect3DDevice9* device, const void* source,
            UINT vertexCount, UINT stride, R30XyzrhwState& state,
            const std::vector<std::uint8_t>* usedMask) noexcept;

        enum class R30XyzrhwPrepareReject : std::uint8_t
        {
            None = 0,
            SafeStereoBase,
            ExactDirectLensCentre,
            CachedVsIdentity,
            LiveVsReadFailed,
            LiveVsBound,
            FvfReadFailed,
            FvfNotXyzrhw,
            StereoResources,
            ViewportReadFailed,
            ViewportInvalid,
            ZStateReadFailed,
            StereoFrameUnavailable,
            PoseSequenceInvalid,
            PoseSequenceMismatch,
            EyeAffineInvalid
        };

        const char* R30XyzrhwPrepareRejectName(
            R30XyzrhwPrepareReject reason) noexcept
        {
            switch (reason)
            {
            case R30XyzrhwPrepareReject::None: return "ADMITTED";
            case R30XyzrhwPrepareReject::SafeStereoBase: return "SAFE_STEREO_BASE";
            case R30XyzrhwPrepareReject::ExactDirectLensCentre: return "EXACT_DIRECT_LENS_CENTRE";
            case R30XyzrhwPrepareReject::CachedVsIdentity: return "CACHED_VS_IDENTITY";
            case R30XyzrhwPrepareReject::LiveVsReadFailed: return "LIVE_VS_READ_FAILED";
            case R30XyzrhwPrepareReject::LiveVsBound: return "LIVE_VS_BOUND";
            case R30XyzrhwPrepareReject::FvfReadFailed: return "FVF_READ_FAILED";
            case R30XyzrhwPrepareReject::FvfNotXyzrhw: return "FVF_NOT_XYZRHW";
            case R30XyzrhwPrepareReject::StereoResources: return "STEREO_RESOURCES";
            case R30XyzrhwPrepareReject::ViewportReadFailed: return "VIEWPORT_READ_FAILED";
            case R30XyzrhwPrepareReject::ViewportInvalid: return "VIEWPORT_INVALID";
            case R30XyzrhwPrepareReject::ZStateReadFailed: return "ZSTATE_READ_FAILED";
            case R30XyzrhwPrepareReject::StereoFrameUnavailable: return "STEREO_FRAME_UNAVAILABLE";
            case R30XyzrhwPrepareReject::PoseSequenceInvalid: return "POSE_SEQUENCE_INVALID";
            case R30XyzrhwPrepareReject::PoseSequenceMismatch: return "POSE_SEQUENCE_MISMATCH";
            case R30XyzrhwPrepareReject::EyeAffineInvalid: return "EYE_AFFINE_INVALID";
            }
            return "UNKNOWN";
        }

        bool R30PrepareXyzrhwState(
            IDirect3DDevice9* device, R30XyzrhwState& state,
            R30XyzrhwPrepareReject* rejectReason = nullptr,
            const char** safeBaseRejectReason = nullptr) noexcept
        {
            if (rejectReason)
                *rejectReason = R30XyzrhwPrepareReject::None;
            if (safeBaseRejectReason)
                *safeBaseRejectReason = "ADMITTED";
            const auto reject = [&](R30XyzrhwPrepareReject reason) noexcept {
                if (rejectReason)
                    *rejectReason = reason;
                return false;
            };

            // Exact D3A5/C993 centre is source-proven WorldBillboard and its
            // semantic contract explicitly forbids generic XYZRHW stereo.
            // Enforce that policy before any POSITIONT/game-canvas path can
            // run, so the later exact original-WVP/c64 route (or one unchanged
            // native fallback) remains authoritative.
            const auto drawCommand =
                OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
            if (drawCommand.IsDirectWorldLensCentre())
            {
                if (Settings::VRTelemetry)
                {
                    static std::atomic<std::uint64_t> exactLensXyzVetoes{0};
                    const auto n = exactLensXyzVetoes.fetch_add(
                        1, std::memory_order_relaxed) + 1;
                    if (n <= 16 || (n & (n - 1)) == 0)
                        spdlog::info(
                            "VR TRACE LENS C993 XYZRHW VETO: hits={} "
                            "scope={} producer={} lensEpoch={} "
                            "policy=EXACT_WORLD_WVP_ONLY",
                            n,
                            OutRunVR::GameSemantic::Name(drawCommand.scope),
                            OutRunVR::GameSemantic::Name(drawCommand.producer),
                            drawCommand.lensCentreCallEpoch);
                }
                return reject(
                    R30XyzrhwPrepareReject::ExactDirectLensCentre);
            }

            if (!R30SafeStereoBase(device, safeBaseRejectReason))
                return reject(R30XyzrhwPrepareReject::SafeStereoBase);

            // D3DX StateBlocks can leave CurrentVertexShaderIdentity stale.
            // Only an exact result batch may bypass that cache hint; the live
            // device getter below is still authoritative and a real shader
            // always rejects the XYZRHW fixed-function route.
            const bool exactResult = R30IsExactResultHudDraw();
            const auto projectedProducer =
                OutRunVR::GameSemantic::CurrentRenderProducerToken();
            const bool exactProjectedRival =
                OutRunVR::GameSemantic::QueueRenderActive() &&
                OutRunVR::GameSemantic::EffectiveScope() ==
                    OutRunVR::GameSemantic::RenderScope::ProjectedWorldMarker2D &&
                projectedProducer ==
                    OutRunVR::GameSemantic::ProducerToken::RivalMarkerSprani &&
                OutRunVR::GameSemantic::CurrentProjectedMarker() != nullptr;
            const bool exactProjectedRank =
                OutRunVR::GameSemantic::QueueRenderActive() &&
                OutRunVR::GameSemantic::EffectiveScope() ==
                    OutRunVR::GameSemantic::RenderScope::ProjectedWorldMarker2D &&
                (projectedProducer ==
                    OutRunVR::GameSemantic::ProducerToken::RankMarkerSprani ||
                 projectedProducer ==
                    OutRunVR::GameSemantic::ProducerToken::RankMarkerClipSprite) &&
                OutRunVR::GameSemantic::CurrentProjectedMarker() != nullptr;
            // Rank 1/2/3 sprani and rank 4/5 clip digits now use the same
            // authoritative live VS/FVF admission as the HMD-known-good rival.
            // Only exact queue-owned vehicle markers with a live Calc3D2D
            // anchor bypass the stale cached VS hint; a real bound VS still
            // rejects below before any stereo GPU draw.
            if (!exactResult && !exactProjectedRival &&
                !exactProjectedRank &&
                CurrentVertexShaderIdentity.load(std::memory_order_acquire) != 0)
                return reject(R30XyzrhwPrepareReject::CachedVsIdentity);

            IDirect3DVertexShader9* shader = nullptr;
            if (FAILED(device->GetVertexShader(&shader)))
                return reject(R30XyzrhwPrepareReject::LiveVsReadFailed);
            if (shader)
            {
                shader->Release();
                return reject(R30XyzrhwPrepareReject::LiveVsBound);
            }

            DWORD fvf = 0;
            if (FAILED(device->GetFVF(&fvf)))
                return reject(R30XyzrhwPrepareReject::FvfReadFailed);
            if ((fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZRHW)
                return reject(R30XyzrhwPrepareReject::FvfNotXyzrhw);

            if (!EnsureStereoResources(device))
                return reject(R30XyzrhwPrepareReject::StereoResources);
            if (FAILED(device->GetViewport(&state.viewport)))
                return reject(R30XyzrhwPrepareReject::ViewportReadFailed);
            if (state.viewport.Width == 0 || state.viewport.Height == 0 ||
                !std::isfinite(state.viewport.MinZ) ||
                !std::isfinite(state.viewport.MaxZ) ||
                state.viewport.MaxZ <= state.viewport.MinZ)
                return reject(R30XyzrhwPrepareReject::ViewportInvalid);
            state.fullTargetViewport =
                state.viewport.X == 0u && state.viewport.Y == 0u &&
                state.viewport.Width == BackBufferDesc.Width &&
                state.viewport.Height == BackBufferDesc.Height &&
                std::fabs(state.viewport.MinZ) <= 1.0e-6f &&
                std::fabs(state.viewport.MaxZ - 1.0f) <= 1.0e-6f;

            DWORD zEnable = D3DZB_FALSE;
            if (!ReadTrackedRenderState(device, D3DRS_ZENABLE, zEnable))
                return reject(R30XyzrhwPrepareReject::ZStateReadFailed);
            state.depthTestEnabled = zEnable != D3DZB_FALSE;
            DWORD stencilEnable = FALSE;
            const bool stencilKnown =
                ReadTrackedRenderState(
                    device, D3DRS_STENCILENABLE, stencilEnable);
            state.depthStencilUnused =
                !state.depthTestEnabled && stencilKnown &&
                stencilEnable == FALSE;

            if (!OutRunVRRenderer::GetLatchedStereoFrame(state.stereo))
                return reject(R30XyzrhwPrepareReject::StereoFrameUnavailable);
            if (state.stereo.poseSequence == 0)
                return reject(R30XyzrhwPrepareReject::PoseSequenceInvalid);
            if (FrameStereoPoseSequence != 0 &&
                FrameStereoPoseSequence != state.stereo.poseSequence)
                return reject(R30XyzrhwPrepareReject::PoseSequenceMismatch);
            if (!R30BuildEyeAffine(state.stereo,
                    state.eyeScale, state.eyeOffset))
                return reject(R30XyzrhwPrepareReject::EyeAffineInvalid);

            return true;
        }

        bool R30XyzrhwHasProjectedDepthSignature(
            const void* source, UINT vertexCount, UINT stride,
            const R30XyzrhwState& state, const D3DMATRIX& projection,
            const std::vector<std::uint8_t>* usedMask) noexcept
        {
            if (!source || vertexCount == 0 || stride < sizeof(float) * 4)
                return false;

            const float depthSpan =
                state.viewport.MaxZ - state.viewport.MinZ;
            if (!std::isfinite(depthSpan) || depthSpan <= 1.0e-6f ||
                std::fabs(projection._34) <= 1.0e-5f ||
                std::fabs(projection._13) > 1.0e-4f ||
                std::fabs(projection._23) > 1.0e-4f)
                return false;

            UINT sampled = 0;
            UINT valid = 0;
            UINT projected = 0;
            UINT nonUnitRhw = 0;
            UINT plausibleRhwDepth = 0;
            UINT plausibleScreenZDepth = 0;
            for (UINT i = 0; i < vertexCount && sampled < 512u; ++i)
            {
                if (usedMask &&
                    (i >= usedMask->size() || (*usedMask)[i] == 0))
                    continue;
                ++sampled;
                const float* p = reinterpret_cast<const float*>(
                    static_cast<const std::uint8_t*>(source) +
                    static_cast<std::size_t>(i) * stride);
                const float z = p[2];
                const float rhw = p[3];
                if (!std::isfinite(z) || !std::isfinite(rhw) ||
                    rhw <= 1.0e-6f || rhw >= 1000.0f)
                    continue;

                const float clipW = 1.0f / rhw;
                const float viewZ =
                    (clipW - projection._44) / projection._34;
                const float clipZ =
                    viewZ * projection._33 + projection._43;
                const float expectedNdcZ = clipZ / clipW;
                const float actualNdcZ =
                    (z - state.viewport.MinZ) / depthSpan;
                if (!std::isfinite(expectedNdcZ) ||
                    !std::isfinite(actualNdcZ))
                    continue;

                ++valid;

                // RHW is often forced to 1.0 by OutRun's pretransformed
                // particle/marker path. Screen-Z still contains the perspective
                // depth. Solve the projection equation directly and accept
                // interior Z only when it reconstructs to a real world distance.
                const float zDenominator =
                    actualNdcZ * projection._34 - projection._33;
                if (actualNdcZ > 1.0e-5f &&
                    actualNdcZ < 0.99999f &&
                    std::fabs(zDenominator) > 1.0e-6f)
                {
                    const float zOnlyViewZ =
                        (projection._43 -
                         actualNdcZ * projection._44) /
                        zDenominator;
                    if (std::isfinite(zOnlyViewZ) &&
                        std::fabs(zOnlyViewZ) >= 0.75f &&
                        std::fabs(zOnlyViewZ) < 1000000.0f)
                        ++plausibleScreenZDepth;
                }

                const bool carriesPerspectiveDepth =
                    std::fabs(rhw - 1.0f) > 0.02f;
                if (carriesPerspectiveDepth)
                {
                    ++nonUnitRhw;
                    // Some OutRun CPU-projected smoke/skid/decal vertices bias
                    // or clamp screen-Z after projection. RHW still preserves
                    // clip-W, so accept it as depth evidence when the implied
                    // view depth is finite and physically plausible.
                    if (std::isfinite(viewZ) &&
                        std::fabs(viewZ) > 1.0e-4f &&
                        std::fabs(viewZ) < 1.0e6f)
                        ++plausibleRhwDepth;
                }

                // Strongest path: screen-Z and RHW both match the perspective
                // projection. HUD glyphs with RHW=1 never satisfy this.
                if (carriesPerspectiveDepth &&
                    std::fabs(expectedNdcZ - actualNdcZ) <= 0.10f)
                    ++projected;
            }

            const bool enoughEvidence =
                sampled >= 3u && valid >= 3u &&
                valid * 2u >= sampled;
            if (!enoughEvidence)
                return false;

            const bool exactProjected =
                projected * 4u >= valid * 3u;
            const bool rhwDepthOnly =
                nonUnitRhw * 4u >= valid * 3u &&
                plausibleRhwDepth * 4u >= nonUnitRhw * 3u;
            const bool screenZDepthOnly =
                plausibleScreenZDepth * 4u >= valid * 3u;
            if (screenZDepthOnly && !exactProjected && !rhwDepthOnly)
            {
                ++R30XyzrhwZOnlyDepthEvidence;
                if (!R30FirstXyzrhwRhwOnlyEvidenceLogged)
                {
                    R30FirstXyzrhwRhwOnlyEvidenceLogged = true;
                    spdlog::info(
                        "VR R30.11 XYZRHW DEPTH: perspective screen-Z accepted as world depth even when RHW=1; near-plane HUD Z remains excluded");
                }
            }
            if (rhwDepthOnly && !exactProjected)
            {
                ++R30XyzrhwRhwOnlyDepthEvidence;
                if (!R30FirstXyzrhwRhwOnlyEvidenceLogged)
                {
                    R30FirstXyzrhwRhwOnlyEvidenceLogged = true;
                    spdlog::info(
                        "VR R30.10 XYZRHW DEPTH: stable non-unit RHW accepted as world depth when screen-Z is post-projection biased; RHW=1 HUD remains excluded");
                }
            }
            return exactProjected || rhwDepthOnly || screenZDepthOnly;
        }

        bool R30XyzrhwLooksLikeHudPlane(
            const void* source, UINT vertexCount, UINT stride,
            const R30XyzrhwState& state,
            const std::vector<std::uint8_t>* usedMask) noexcept
        {
            if (!source || vertexCount == 0 || stride < sizeof(float) * 4)
                return false;
            const float depthSpan = state.viewport.MaxZ - state.viewport.MinZ;
            if (!std::isfinite(depthSpan) || depthSpan <= 1.0e-6f)
                return false;
            UINT sampled = 0, valid = 0, unitRhw = 0;
            float minZ = 1.0f, maxZ = 0.0f;
            for (UINT i = 0; i < vertexCount && sampled < 512u; ++i)
            {
                if (usedMask &&
                    (i >= usedMask->size() || (*usedMask)[i] == 0))
                    continue;
                ++sampled;
                const float* p = reinterpret_cast<const float*>(
                    static_cast<const std::uint8_t*>(source) +
                    static_cast<std::size_t>(i) * stride);
                const float z = p[2], rhw = p[3];
                if (!std::isfinite(z) || !std::isfinite(rhw))
                    continue;
                const float ndcZ = (z - state.viewport.MinZ) / depthSpan;
                if (!std::isfinite(ndcZ) || ndcZ < -0.01f || ndcZ > 1.01f)
                    continue;
                ++valid;
                if (std::fabs(rhw - 1.0f) <= 0.02f) ++unitRhw;
                minZ = std::min(minZ, ndcZ);
                maxZ = std::max(maxZ, ndcZ);
            }
            return sampled >= 3u && valid >= 3u &&
                valid * 2u >= sampled &&
                unitRhw * 4u >= valid * 3u &&
                std::isfinite(minZ) && std::isfinite(maxZ) &&
                maxZ - minZ <= 0.0025f;
        }

        // Gameplay HUD continues to obey HudScale. F11 is a distinct
        // external ImGui surface: the 2026-10-22 Quest3 trace proved the
        // FOV-only 1.0 projection is both head-locked and much too large.
        // Keep its size independent from HudScale while placing it on the
        // same finite world-locked plane machinery.
        constexpr float R30ExternalF11Scale = 0.65f;
        constexpr float R30PlaneScaleForOwner(
            float gameHudScale, bool gameplayHudOwner) noexcept
        {
            return gameplayHudOwner ? gameHudScale : R30ExternalF11Scale;
        }
        static_assert(R30PlaneScaleForOwner(0.55f, false) == 0.65f,
            "F11 keeps its independent 0.65 finite-plane scale");
        static_assert(R30PlaneScaleForOwner(0.55f, true) == 0.55f,
            "original gameplay HUD scale must survive");
        static_assert(R30PlaneScaleForOwner(1.5f, false) == 0.65f,
            "F11 must ignore enlarged gameplay HUD settings");

        bool R30BuildHudPlaneCoefficients(
            R30XyzrhwState& state, bool gameplayHudOwner) noexcept
        {
            const float HudPlaneViewZ =
                R30HudPlaneViewZ(gameplayHudOwner);
            float scaleX = 1.0f, scaleY = 1.0f;
            R30HudContainScale(state.stereo, scaleX, scaleY);
            scaleX = R30PlaneScaleForOwner(scaleX, gameplayHudOwner);
            scaleY = R30PlaneScaleForOwner(scaleY, gameplayHudOwner);
            const D3DMATRIX& bp = state.baseProjection;
            const float clipW = HudPlaneViewZ * bp._34 + bp._44;
            const float cx = HudPlaneViewZ * bp._31 + bp._41;
            const float cy = HudPlaneViewZ * bp._32 + bp._42;
            const float det = bp._11 * bp._22 - bp._21 * bp._12;
            if (!std::isfinite(clipW) || !std::isfinite(cx) ||
                !std::isfinite(cy) || !std::isfinite(det) ||
                std::fabs(clipW) <= 1.0e-6f ||
                std::fabs(det) <= 1.0e-6f)
                return false;

            const float vxX = bp._22 * clipW * scaleX / det;
            const float vxY = -bp._21 * clipW * scaleY / det;
            const float vxC = (-cx * bp._22 + bp._21 * cy) / det;
            const float vyX = -bp._12 * clipW * scaleX / det;
            const float vyY = bp._11 * clipW * scaleY / det;
            const float vyC = (-bp._11 * cy + bp._12 * cx) / det;

            for (int eye = 0; eye < 2; ++eye)
            {
                const auto& m = state.hudViewProjection[eye];
                auto build = [&](int col, float out[3]) noexcept {
                    out[0] = vxX * m.m[0][col] + vyX * m.m[1][col];
                    out[1] = vxY * m.m[0][col] + vyY * m.m[1][col];
                    out[2] = vxC * m.m[0][col] + vyC * m.m[1][col] +
                        HudPlaneViewZ * m.m[2][col] + m.m[3][col];
                };
                build(0, state.hudClipX[eye]);
                build(1, state.hudClipY[eye]);
                build(3, state.hudClipW[eye]);
                for (int i = 0; i < 3; ++i)
                    if (!std::isfinite(state.hudClipX[eye][i]) ||
                        !std::isfinite(state.hudClipY[eye][i]) ||
                        !std::isfinite(state.hudClipW[eye][i]))
                        return false;
            }
            return true;
        }


        // The pinned Dear ImGui DX9 backend uses a null VS and fixed-function
        // XYZ|DIFFUSE|TEX1 with an orthographic projection, NOT XYZRHW. Only
        // the explicit F11 external overlay may enter this path. The normal
        // game/selector XYZ geometry remains owned by R26/R23.
        std::uint64_t R30ExternalImGuiStereoDraws = 0;
        std::uint64_t R30ExternalImGuiEyeAttempts = 0;
        std::uint64_t R30AmbiguousFlatWorldDraws = 0;
        bool R30ExternalImGuiIdentity(const D3DMATRIX& m) noexcept
        {
            if (!MatrixFinite(m))
                return false;
            constexpr float identity[16]{
                1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1
            };
            const float* v = reinterpret_cast<const float*>(&m);
            for (int i = 0; i < 16; ++i)
                if (std::fabs(v[i] - identity[i]) > 1.0e-4f)
                    return false;
            return true;
        }

        bool R30PrepareExternalImGuiProjection(
            IDirect3DDevice9* device, R30XyzrhwState& state,
            D3DMATRIX& stockProjection, D3DMATRIX eyes[2],
            RECT& stockScissor, RECT eyeScissors[2],
            D3DVIEWPORT9& eyeViewport) noexcept
        {
            const bool koHud=KoDesktop::hudRenderActive();
            const auto expectedScope=koHud?OutRunVR::GameSemantic::RenderScope::ScreenHud:
                OutRunVR::GameSemantic::RenderScope::ScreenOverlay2D;
            if (!device || !R30SafeStereoBase(device) ||
                !FrameHadWorldStereo || !FrameHadDuplicatedDraw ||
                OutRunVR::GameSemantic::ExternalOverlaySemanticDepth == 0 ||
                OutRunVR::GameSemantic::EffectiveScope() != expectedScope ||
                CurrentVertexShaderIdentity.load(std::memory_order_acquire))
                return false;
            // AC pending opaque/glass ordering remains authoritative.
            if(koHud && (OutRunVR::DinoSidecar::ActiveExternalStereoMesh ||
                         OutRunVR::GameSemantic::ExternalVehicleSemanticDepth!=0 ||
                         OutRunVR::GameSemantic::QueueRenderActive() ||
                         !R7NativeOrderedMainScreenAllowed()))return false;

            IDirect3DVertexShader9* shader = nullptr;
            if (FAILED(device->GetVertexShader(&shader)))
                return false;
            if (shader)
            {
                shader->Release();
                return false;
            }
            DWORD fvf = 0;
            if (FAILED(device->GetFVF(&fvf)) ||
                (fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZ ||
                (fvf & D3DFVF_DIFFUSE) == 0 ||
                (fvf & D3DFVF_TEXCOUNT_MASK) != D3DFVF_TEX1)
                return false;

            D3DMATRIX world{}, view{};
            DWORD zEnable = D3DZB_TRUE, scissorEnabled = FALSE;
            if (FAILED(device->GetTransform(D3DTS_WORLD, &world)) ||
                FAILED(device->GetTransform(D3DTS_VIEW, &view)) ||
                FAILED(device->GetTransform(D3DTS_PROJECTION,
                    &stockProjection)) ||
                !R30ExternalImGuiIdentity(world) ||
                !R30ExternalImGuiIdentity(view) ||
                !MatrixFinite(stockProjection) ||
                std::fabs(stockProjection._34) > 1.0e-5f ||
                std::fabs(stockProjection._44 - 1.0f) > 1.0e-4f ||
                std::fabs(stockProjection._11) < 1.0e-6f ||
                std::fabs(stockProjection._22) < 1.0e-6f ||
                FAILED(device->GetRenderState(D3DRS_ZENABLE, &zEnable)) ||
                zEnable != D3DZB_FALSE ||
                FAILED(device->GetRenderState(D3DRS_SCISSORTESTENABLE,
                    &scissorEnabled)) || scissorEnabled == FALSE ||
                FAILED(device->GetScissorRect(&stockScissor)) ||
                FAILED(device->GetViewport(&state.viewport)) ||
                !state.viewport.Width || !state.viewport.Height)
                return false;

            // ImGui's Win32 backend authors pixels in the desktop client.
            // Its DX9 backend installs that client-sized viewport even when
            // the main VR render target is a larger OpenXR eye. Preserve the
            // source orthographic projection/scissor input, but rasterize the
            // transformed content over the FULL eye on both submissions.
            // Keep state.viewport unchanged for exact caller restoration.
            if (!BackBufferDesc.Width || !BackBufferDesc.Height)
                return false;
            eyeViewport = state.viewport;
            eyeViewport.X = eyeViewport.Y = 0;
            eyeViewport.Width = BackBufferDesc.Width;
            eyeViewport.Height = BackBufferDesc.Height;

            // F11 is an external 2D screen overlay, not a gameplay HUD at
            // finite view-Z. The old R26 finite HeadInverse/IPD route placed
            // ImGui twice at incompatible screen coordinates on Quest3.
            // Build one shared tangent-space rectangle and remap it to each
            // asymmetric XR FOV. No head pose, gameplay HUD scale, 3D marker
            // projection or 640x480 native sprite transform participates.
            if (!OutRunVRRenderer::GetLatchedStereoFrame(state.stereo) ||
                !state.stereo.poseSequence ||
                (FrameStereoPoseSequence &&
                 FrameStereoPoseSequence != state.stereo.poseSequence))
                return false;

            // The 2026-10-22 Quest3 evidence recorded 3,136 F11_IMGUI
            // draws on the old FOV-only route. That route intentionally omitted
            // HeadInverse/IPD and therefore behaved like a head-locked oversized
            // desktop sheet. Reuse the already-proven finite HUD-plane math for
            // this exact external overlay instead. If finite-plane provenance is
            // unavailable, retain the previous FOV-only affine as a fail-safe.
            const bool finiteWorldLock =
                R30ConfigureXyzrhwWorldEffect(
                    device, nullptr, 0, 0, state, nullptr) &&
                state.hudWorldLockValid;

            if(koHud&&!finiteWorldLock)return false;
            OutRunVRF11Screen2D::EyeAffine f11Affine[2]{};
            if (!finiteWorldLock)
            {
                OutRunVRF11Screen2D::TangentBounds bounds[2]{};
                for (int eye = 0; eye < 2; ++eye)
                {
                    const auto& fov = state.stereo.eyeFov[eye];
                    bounds[eye] = {
                        std::tan(fov.angleLeft), std::tan(fov.angleRight),
                        std::tan(fov.angleDown), std::tan(fov.angleUp)
                    };
                }
                if (!OutRunVRF11Screen2D::Build(bounds, f11Affine))
                    return false;
            }

            for (int eye = 0; eye < 2; ++eye)
            {
                D3DMATRIX projected{};
                if (finiteWorldLock)
                {
                    const float hudPlaneViewZ = R30HudPlaneViewZ(koHud);
                    const float planeClipW =
                        hudPlaneViewZ * state.baseProjection._34 +
                        state.baseProjection._44;
                    const float planeClipZ =
                        hudPlaneViewZ * state.baseProjection._33 +
                        state.baseProjection._43;
                    if (!std::isfinite(planeClipW) ||
                        !std::isfinite(planeClipZ) ||
                        std::fabs(planeClipW) <= 1.0e-6f)
                        return false;
                    const float planeNdcZ = planeClipZ / planeClipW;
                    if (!std::isfinite(planeNdcZ))
                        return false;

                    D3DMATRIX clipMap{};
                    clipMap._11 = state.hudClipX[eye][0];
                    clipMap._21 = state.hudClipX[eye][1];
                    clipMap._41 = state.hudClipX[eye][2];
                    clipMap._12 = state.hudClipY[eye][0];
                    clipMap._22 = state.hudClipY[eye][1];
                    clipMap._42 = state.hudClipY[eye][2];
                    clipMap._14 = state.hudClipW[eye][0];
                    clipMap._24 = state.hudClipW[eye][1];
                    clipMap._44 = state.hudClipW[eye][2];
                    clipMap._13 = planeNdcZ * clipMap._14;
                    clipMap._23 = planeNdcZ * clipMap._24;
                    clipMap._43 = planeNdcZ * clipMap._44;
                    projected = MultiplyMatrix(stockProjection, clipMap);
                }
                else
                {
                    for (int row = 0; row < 4; ++row)
                    {
                        const float w = stockProjection.m[row][3];
                        projected.m[row][0] =
                            stockProjection.m[row][0] *
                                f11Affine[eye].scaleX +
                            w * f11Affine[eye].offsetX;
                        projected.m[row][1] =
                            stockProjection.m[row][1] *
                                f11Affine[eye].scaleY +
                            w * f11Affine[eye].offsetY;
                        projected.m[row][2] = 0.5f * w;
                        projected.m[row][3] = w;
                    }
                }
                if (!MatrixFinite(projected))
                    return false;
                eyes[eye] = projected;

                // Dear ImGui sets one scissor per command. Its original
                // pixel rectangle must follow the transformed eye content;
                // leaving the stock scissor in place clips shifted glyphs.
                float minX = 1.0e30f, minY = 1.0e30f;
                float maxX = -1.0e30f, maxY = -1.0e30f;
                for (int corner = 0; corner < 4; ++corner)
                {
                    const float x = static_cast<float>(
                        (corner & 1) ? stockScissor.right : stockScissor.left);
                    const float y = static_cast<float>(
                        (corner & 2) ? stockScissor.bottom : stockScissor.top);
                    const float clipX = x * projected._11 +
                        y * projected._21 + projected._41;
                    const float clipY = x * projected._12 +
                        y * projected._22 + projected._42;
                    const float clipW = x * projected._14 +
                        y * projected._24 + projected._44;
                    if (!std::isfinite(clipX) ||
                        !std::isfinite(clipY) ||
                        !std::isfinite(clipW) || clipW <= 1.0e-5f)
                        return false;
                    const float px = eyeViewport.X +
                        (clipX / clipW + 1.0f) * 0.5f *
                        eyeViewport.Width;
                    const float py = eyeViewport.Y +
                        (1.0f - clipY / clipW) * 0.5f *
                        eyeViewport.Height;
                    if (!std::isfinite(px) || !std::isfinite(py))
                        return false;
                    minX = std::min(minX, px);
                    minY = std::min(minY, py);
                    maxX = std::max(maxX, px);
                    maxY = std::max(maxY, py);
                }
                const float xMin = static_cast<float>(eyeViewport.X);
                const float yMin = static_cast<float>(eyeViewport.Y);
                const float xMax = xMin + eyeViewport.Width;
                const float yMax = yMin + eyeViewport.Height;
                eyeScissors[eye] = {
                    static_cast<LONG>(std::floor(std::clamp(minX, xMin, xMax))),
                    static_cast<LONG>(std::floor(std::clamp(minY, yMin, yMax))),
                    static_cast<LONG>(std::ceil(std::clamp(maxX, xMin, xMax))),
                    static_cast<LONG>(std::ceil(std::clamp(maxY, yMin, yMax)))
                };
                if (eyeScissors[eye].right <= eyeScissors[eye].left ||
                    eyeScissors[eye].bottom <= eyeScissors[eye].top)
                    return false;
            }
            return true;
        }

        template <typename ActualDraw>
        HRESULT R30TryExternalImGuiIndexed(
            IDirect3DDevice9* device, ActualDraw&& draw)
        {
            const bool koHud=KoDesktop::hudRenderActive();
            // Every early return denies the next frame's mask.
            struct KoAcDrawReceipt {
                bool active,success=false;
                ~KoAcDrawReceipt(){if(active)KoDesktop::hudStereoResult(success);}
            } koReceipt{koHud};
            R30XyzrhwState state{};
            D3DMATRIX stockProjection{}, eyeProjection[2]{};
            RECT stockScissor{}, eyeScissors[2]{};
            D3DVIEWPORT9 eyeViewport{};
            if (!R30PrepareExternalImGuiProjection(device, state,
                    stockProjection, eyeProjection, stockScissor, eyeScissors,
                    eyeViewport))
                return koHud?D3D_OK:E_NOTIMPL;

            const bool koHadReplay=koHud&&PresentEpoch!=0&&ExternalAtomicReplayEpoch==PresentEpoch;
            const auto rightGeneration = ExternalAtomicCandidates.generation;
            const auto rightFrame = R7EyeStateFrame();
            auto rightCurrent = [&]() { return ExternalAtomicCandidates.generation == rightGeneration && R7EyeStateFrame()==rightFrame; };
            R30CaptureSkyGlowSceneBeforeHud(device);
            if(!rightCurrent())return E_FAIL;
            R7NativeOuterRasterScope nativeOuter;
            auto setEye = [&](int eye) {
                InternalPassScope guard;
                return rightCurrent() && SUCCEEDED(device->SetViewport(&eyeViewport)) && rightCurrent() &&
                       SUCCEEDED(device->SetTransform(
                           D3DTS_PROJECTION, &eyeProjection[eye])) && rightCurrent() &&
                       SUCCEEDED(device->SetScissorRect(&eyeScissors[eye])) && rightCurrent();
            };
            auto restoreRaster = [&]() {
                InternalPassScope guard;
                if (!rightCurrent()) return false;
                const bool proj = SUCCEEDED(device->SetTransform(
                    D3DTS_PROJECTION, &stockProjection));
                if (!rightCurrent()) return false;
                const bool scissors = SUCCEEDED(
                    device->SetScissorRect(&stockScissor));
                if (!rightCurrent()) return false;
                const bool viewport = SUCCEEDED(
                    device->SetViewport(&state.viewport));
                return proj && scissors && viewport && rightCurrent();
            };
            if (!setEye(0))
            {
                const bool restoredFirstEye = restoreRaster();
                if(!rightCurrent())return E_FAIL;
                if (!restoredFirstEye)
                {
                    NoteRestoreFailure("R30/F11 initial projection");
                    R30ArmSafeFallback();
                }
                return restoredFirstEye ? (koHud?D3D_OK:E_NOTIMPL) : E_FAIL;
            }

            R9NoteStereoDrawWithoutMonoBackup();
            if(!rightCurrent())return E_FAIL;
            const HRESULT leftHr = draw();
            if(!rightCurrent())return leftHr;
            if (FAILED(leftHr))
            {
                const bool restoredLeft=restoreRaster();
                if(!rightCurrent())return leftHr;
                if (!restoredLeft)
                    NoteRestoreFailure("R30/F11 left projection");
                R9Poison(OutRunVR::StereoFailureLeftDrawFailed,
                    "R30/F11 ImGui-left", leftHr);
                R30ArmSafeFallback();
                return leftHr;
            }

            if (!rightCurrent()) return leftHr;
            IDirect3DSurface9* const savedRt = TrackedRenderTarget;
            IDirect3DSurface9* const savedDepth = TrackedDepthStencil;
            HRESULT rightHr = D3D_OK;
            OutRunVR::StereoFailureReason rightReason =
                OutRunVR::StereoFailureRightStateFailed;
            bool restored = true;
            {
                InternalPassScope guard;
                rightHr = rightCurrent()?SetRenderTargetHook.stdcall<HRESULT>(
                    device, 0u, RightEyeSurface):E_FAIL;
                if (SUCCEEDED(rightHr) && rightCurrent())
                    rightHr = SetDepthStencilSurfaceHook.stdcall<HRESULT>(
                        device, savedDepth ? RightEyeDepth : nullptr);
                if (SUCCEEDED(rightHr) && rightCurrent() && !setEye(1))
                    rightHr = E_FAIL;
                if (SUCCEEDED(rightHr) && rightCurrent())
                {
                    rightReason = OutRunVR::StereoFailureRightDrawFailed;
                    rightHr = draw();
                }
                if (!rightCurrent()) rightHr = E_FAIL;
                restored = RestoreRightPassState(device,
                    savedRt, savedDepth, state.viewport, nullptr, false, rightGeneration,rightFrame);
            }
            restored = restoreRaster() && restored;
            bool nativeRasterRestored=restored;
            if(nativeOuter.Active()&&nativeRasterRestored&&nativeOuter.Current()){
                const auto serial=R7AuxiliaryContentSerial;
                RECT scissor{};D3DMATRIX projection{};
                nativeRasterRestored=SUCCEEDED(device->GetScissorRect(&scissor))&&nativeOuter.ReadbackCurrent(serial)&&
                    scissor.left==stockScissor.left&&scissor.top==stockScissor.top&&
                    scissor.right==stockScissor.right&&scissor.bottom==stockScissor.bottom&&
                    SUCCEEDED(device->GetTransform(D3DTS_PROJECTION,&projection))&&nativeOuter.ReadbackCurrent(serial)&&
                    std::memcmp(&projection,&stockProjection,sizeof(projection))==0;
            }
            nativeOuter.Complete(SUCCEEDED(rightHr)&&nativeRasterRestored,device,savedRt,savedDepth,state.viewport);
            if(!rightCurrent())return leftHr;
            // Review 01499: a failed RIGHT setter/draw or raster restore did
            // not submit a complete stereo pair. Preserve the existing
            // caller HRESULT and Present poison; only fix false success
            // accounting without replaying ImGui's LEFT draw.
            const bool f11PairComplete = SUCCEEDED(rightHr) && restored;
            // Native outer Complete validates RT/Z/viewport and retires a
            // failing private replay. Two stock HRESULTs alone are insufficient.
            koReceipt.success = koHud && f11PairComplete && nativeRasterRestored &&
                rightCurrent() && !FrameStereoIncomplete && !FrameRightDrawFailed &&
                (!koHadReplay || ExternalAtomicReplayEpoch==PresentEpoch);
            const auto f11Attempt = koHud?0u:++R30ExternalImGuiEyeAttempts;
            if (f11PairComplete)
            {
                FrameHadDuplicatedDraw = true;
                ++DuplicatedDraws;
                ++NonWorldDuplicatedDraws;
                ++R30SafeTwoEyeDraws;
                if(!koHud)++R30ExternalImGuiStereoDraws;
            }
            if (!koHud && f11PairComplete && R30ExternalImGuiStereoDraws == 1)
                spdlog::info(
                    "VR R30 F11 IMGUI SCREEN2D: exact external XYZ/orthographic UI "
                    "uses finite world-locked L/R HUD-plane projection at independent "
                    "0.65 scale; FOV-only affine remains fail-safe only");
            // The 2026-10-20 Quest3 F11 was doubled in the upper-left with
            // the entire game rendered into a 2496x2688 portrait XR extent.
            // Trace actual SOURCE and per-eye raster placement after the
            // landscape-game-source fix, without changing render routing.
            if (!koHud && Settings::VRTelemetry &&
                (f11Attempt <= 8 ||
                 (f11Attempt & (f11Attempt - 1)) == 0))
                spdlog::info(
                    "VR F11 SOURCE-ASPECT PROBE: hits={} game={}x{} "
                    "viewport={},{},{},{} mode={} "
                    "eyeViewport={},{},{},{} "
                    "scissorL={},{},{},{} scissorR={},{},{},{} "
                    "leftHr=0x{:08X} rightHr=0x{:08X} restored={} pairComplete={}",
                    f11Attempt,
                    BackBufferDesc.Width, BackBufferDesc.Height,
                    state.viewport.X, state.viewport.Y,
                    state.viewport.Width, state.viewport.Height,
                    state.hudWorldLockValid
                        ? "FINITE_WORLD_LOCK_065"
                        : "FOV_ONLY_FAILSAFE",
                    eyeViewport.X, eyeViewport.Y,
                    eyeViewport.Width, eyeViewport.Height,
                    eyeScissors[0].left, eyeScissors[0].top,
                    eyeScissors[0].right, eyeScissors[0].bottom,
                    eyeScissors[1].left, eyeScissors[1].top,
                    eyeScissors[1].right, eyeScissors[1].bottom,
                    static_cast<unsigned>(leftHr),
                    static_cast<unsigned>(rightHr), restored,
                    f11PairComplete ? 1 : 0);
            if (FAILED(rightHr))
            {
                FrameRightDrawFailed = true;
                InvalidateRightDepthStencilIfLeftMayWrite(device);
                R9Poison(rightReason, "R30/F11 ImGui-right", rightHr);
                R30ArmSafeFallback();
            }
            if (!restored)
            {
                InvalidateRightDepthStencilIfLeftMayWrite(device);
                NoteRestoreFailure("R30/F11 stereo projection/scissor");
                R30ArmSafeFallback();
            }
            return leftHr;
        }

        bool R30IsExactResultHudDraw() noexcept
        {
            const auto command =
                OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
            // Direct draws retain the homogeneous D3DX Flush/End proof;
            // queued draws must still carry their live node and epoch.
            return OutRunVR::GameSemantic::ExternalOverlaySemanticDepth == 0 &&
                command.IsExactFiniteResultHud() &&
                (!command.queued ||
                 (command.queueNode && command.queueEpoch != 0));
        }

        bool R30ConfigureXyzrhwWorldEffect(
            IDirect3DDevice9* device, const void* source,
            UINT vertexCount, UINT stride, R30XyzrhwState& state,
            const std::vector<std::uint8_t>* usedMask = nullptr) noexcept
        {
            float projectionRaw[16]{};
            D3DMATRIX baseProjection{};
            const bool haveBaseProjection =
                OutRunVRRenderer::GetRendererBaseProjection(projectionRaw);
            if (haveBaseProjection)
                std::memcpy(&baseProjection, projectionRaw, sizeof(baseProjection));

            state.rhwDepthEvidence =
                haveBaseProjection &&
                R30XyzrhwHasProjectedDepthSignature(
                    source, vertexCount, stride, state,
                    baseProjection, usedMask);

            // R47: semantic ownership is authoritative. The canonical EXE
            // sprite-queue renderer marks ordinary queued 2D nodes SCREEN_HUD;
            // exact original-mod call sites can tag individual nodes as
            // WORLD_BILLBOARD. Never promote an unknown XYZRHW draw from D3D
            // state, RHW shape, ZENABLE, blend mode, or primitive count.
            //
            // Positive projected-depth evidence remains sufficient for known
            // world effects. Everything else fails closed to the R26/R23 owner.
            const auto semanticScope =
                OutRunVR::GameSemantic::EffectiveScope();
            R30TracePreRestartHudDrawForm(device, 1u);
            const bool semanticHud =
                OutRunVR::GameSemantic::CorroboratesHud(semanticScope);
            const bool semanticWorld =
                OutRunVR::GameSemantic::CorroboratesWorld(semanticScope);
            const bool semanticProjectedWorld =
                OutRunVR::GameSemantic::CorroboratesProjectedWorldMarker(
                    semanticScope);
            const bool semanticOverlay2D =
                OutRunVR::GameSemantic::CorroboratesScreenOverlay2D(
                    semanticScope);
            const auto uiCommand =
                OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
            state.logicalUiSourceCanvas =
                Settings::VRHud1080pReference.get() &&
                OutRunVR::GameSemantic::UsesLogicalUiCanvas(semanticScope);
            // Exact executable lens draw at 0xCABE and original Clr_SceneEffect
            // both enter the fixed-function XYZRHW path on some effects.
            // Shader-only R44 semantic recognition must not be a prerequisite.
            const bool exactSceneEffect =
                semanticScope == OutRunVR::GameSemantic::RenderScope::SceneEffect ||
                OutRunVR::GameSemantic::CorroboratesProjectedScreenEffect(
                    semanticScope);

            // R51 ownership precedence is explicit:
            // exact WORLD_BILLBOARD > queue-owned 2D/HUD > geometric evidence.
            // Runtime 750453f2 proved FOV-only queue placement converges the
            // image but remains head-locked. Queue-owned 2D now uses the same
            // finite recentered HUD plane as SCREEN_HUD, while keeping its
            // distinct semantic class so it can never be mistaken for 3D.
            state.screenOverlay2D = semanticOverlay2D;
            if (semanticOverlay2D)
                ++R50SemanticOverlay2DAccepted;

            // 00519 HMD evidence showed ProjectedWorldMarker2D reaching this
            // fixed-function XYZRHW path while the shader/c64 R57 builder ran
            // zero times. Preserve the game's sprite geometry but move its
            // recovered Calc3D2D anchor to the correct per-eye projection.
            if (semanticProjectedWorld)
            {
                if (Settings::VRTelemetry)
                    ++R57ProjectedSemanticObserved;
                const auto command =
                    OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
                const bool exactRival =
                    Settings::VRTelemetry &&
                    command.producer ==
                        OutRunVR::GameSemantic::ProducerToken::RivalMarkerSprani;
                const auto* marker =
                    OutRunVR::GameSemantic::CurrentProjectedMarker();
                if (!marker || !marker->valid ||
                    !haveBaseProjection || !MatrixFinite(baseProjection))
                {
                    if (Settings::VRTelemetry)
                        ++R57ProjectedPayloadMissing;
                    if (exactRival)
                    {
                        static std::atomic<std::uint64_t> rivalMissing{0};
                        const auto hit = rivalMissing.fetch_add(
                            1, std::memory_order_relaxed) + 1;
                        if (hit <= 8 || (hit & (hit - 1)) == 0)
                            spdlog::info(
                                "VR RIVAL XYZRHW PROJECTED: hits={} stage=REJECT_SOURCE marker={} baseProjection={} queued={} node={} epoch={}",
                                hit, marker && marker->valid ? 1 : 0,
                                haveBaseProjection && MatrixFinite(baseProjection) ? 1 : 0,
                                command.queued ? 1 : 0, command.queueNode,
                                command.queueEpoch);
                    }
                    return false;
                }

                state.baseProjection = baseProjection;
                if (Settings::VRTelemetry)
                    ++R57ProjectedBuildAttempts;
                const bool projectedBuilt =
                    R57BuildProjectedMarkerDelta(
                        state.stereo, baseProjection,
                        state.projectedDeltaX, state.projectedDeltaY,
                        &state.projectedBaseX, &state.projectedBaseY);
                if (exactRival)
                {
                    static std::atomic<std::uint64_t> rivalProjected{0};
                    const auto hit = rivalProjected.fetch_add(
                        1, std::memory_order_relaxed) + 1;
                    if (hit <= 8 || (hit & (hit - 1)) == 0)
                        spdlog::info(
                            "VR RIVAL XYZRHW PROJECTED: hits={} stage={} queued={} node={} epoch={} viewZ={} leftDelta={},{} rightDelta={},{} base={},{}",
                            hit, projectedBuilt ? "ADMITTED" : "REJECT_DELTA",
                            command.queued ? 1 : 0, command.queueNode,
                            command.queueEpoch, marker->viewZ,
                            state.projectedDeltaX[0], state.projectedDeltaY[0],
                            state.projectedDeltaX[1], state.projectedDeltaY[1],
                            state.projectedBaseX, state.projectedBaseY);
                }
                if (!projectedBuilt)
                {
                    if (Settings::VRTelemetry)
                        ++R57ProjectedBuildFailures;
                    return false;
                }
                if (Settings::VRTelemetry)
                    ++R57ProjectedBuildSuccesses;
                state.projectedWorldMarker = true;
                state.worldEffect = true;
                state.worldEvidenceAuthoritative = true;
                return true;
            }

            if (semanticWorld)
                state.worldEffect = true;
            else if (semanticHud || semanticOverlay2D)
                state.worldEffect = false;
            else if (exactSceneEffect)
            {
                // Never infer that flat lens pixels are in the game world
                // simply because an earlier World/Scene c64 is still live.
                // Only genuine referenced screen-depth evidence allows the
                // original EXE-scoped effect to take the world stereo path.
                // Otherwise render it once per eye on the same finite,
                // head-recentered plane as the already-authored HUD, rather
                // than silently replaying its source pixels head-locked.
                state.worldEffect = state.rhwDepthEvidence &&
                    !R30XyzrhwLooksLikeHudPlane(
                        source, vertexCount, stride, state, usedMask);
            }
            else
                state.worldEffect = state.rhwDepthEvidence;

            // Canonical retail particle path (r4dius/outrun2-decomp
            // e1e1c592, race_particles_draw.cpp::draw_418cf0) computes:
            //   sx = Gx * (viewX / W) + Gx
            //   sy = -Gy * (viewY / W) + Gy
            // where Gx/Gy are EXE 0x740C8C/90. In this fork those exact
            // addresses are Game::screen_resolution and remain the LOGICAL
            // game source while the D3D9Ex viewport follows XR. Therefore a
            // depth-proven CPU-projected world draw must invert its XY using
            // the same Gx/Gy centres, not the portrait XR viewport extent.
            // This does NOT grant HUD ownership: eye reconstruction and final
            // output still use the world path and physical XR viewport.
            // Exact CABE/C993 SceneEffect/ProjectedScreenEffect2D uses its own
            // optical source and must never borrow the retail particle canvas.
            if (state.worldEffect && state.rhwDepthEvidence &&
                !state.projectedWorldMarker && !exactSceneEffect &&
                Game::screen_resolution)
            {
                // FixParticleRendering halves the PC 0x740C8C/90-derived
                // screen-space output. The live variables still contain the
                // full logical 1920x1080 values (runtime log evidence), so the
                // post-fix retail projection centre is 960x540. Treating the
                // raw values themselves as the centre maps every grass/gravel
                // quad into the upper-left quarter of the XR backbuffer.
                const float rawGameScreenX = Game::screen_resolution->x;
                const float rawGameScreenY = Game::screen_resolution->y;
                const float gameCenterX = rawGameScreenX * 0.5f;
                const float gameCenterY = rawGameScreenY * 0.5f;
                if (std::isfinite(gameCenterX) &&
                    std::isfinite(gameCenterY) &&
                    gameCenterX >= 320.0f && gameCenterY >= 240.0f &&
                    gameCenterX <= 8192.0f && gameCenterY <= 8192.0f)
                {
                    state.gameProjectedWorldSourceCanvas = true;
                    state.gameProjectedWorldCenterX = gameCenterX;
                    state.gameProjectedWorldCenterY = gameCenterY;
                    if (Settings::VRTelemetry)
                    {
                        static std::atomic<std::uint64_t>
                            projectedWorldSourceHits{0};
                        const auto hit = projectedWorldSourceHits.fetch_add(
                            1, std::memory_order_relaxed) + 1;
                        if (hit <= 32 || (hit & (hit - 1)) == 0)
                        {
                            const auto command =
                                OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
                            spdlog::info(
                                "VR TRACE WORLD PROJECTED SOURCE: hit={} draw={} "
                                "scope={} producer={} rawGameScreen={:.9g},{:.9g} "
                                "gameCenter={:.9g},{:.9g} "
                                "physicalViewport={},{},{}x{} rhwDepthEvidence=1 "
                                "authority=FIX_PARTICLE_RENDERING_POST_HALF_CANVAS",
                                hit, TopLevelDrawSerial(),
                                OutRunVR::GameSemantic::Name(semanticScope),
                                OutRunVR::GameSemantic::Name(command.producer),
                                rawGameScreenX, rawGameScreenY,
                                gameCenterX, gameCenterY,
                                state.viewport.X, state.viewport.Y,
                                state.viewport.Width, state.viewport.Height);
                        }
                    }
                }
            }

            // R30 perspective screen-Z can look like real world depth even
            // for an untagged flat RHW=1 overlay. Keep rendering that effect
            // without granting it authority to declare a valid world stereo
            // frame to the OpenXR host. Exact known world owners are exempt.
            state.worldEvidenceAuthoritative = state.worldEffect &&
                (semanticWorld ||
                 !R30XyzrhwLooksLikeHudPlane(
                     source, vertexCount, stride, state, usedMask));

            if (!state.worldEffect && !semanticHud && !semanticOverlay2D &&
                !exactSceneEffect)
            {
                ++R47SemanticUnknownRejected;
                if (Settings::VRTelemetry)
                {
                    static std::atomic<std::uint64_t> unownedFlat2D{0};
                    const auto hit = unownedFlat2D.fetch_add(
                        1, std::memory_order_relaxed) + 1;
                    if (hit <= 64 || (hit & (hit - 1)) == 0)
                    {
                        float firstX = 0.0f;
                        float firstY = 0.0f;
                        if (source && vertexCount != 0 &&
                            stride >= sizeof(float) * 2)
                        {
                            const auto* bytes =
                                static_cast<const std::uint8_t*>(source);
                            std::memcpy(&firstX, bytes, sizeof(firstX));
                            std::memcpy(&firstY, bytes + sizeof(firstX),
                                sizeof(firstY));
                        }
                        spdlog::info(
                            "VR TRACE UI UNOWNED XYZRHW: hit={} draw={} "
                            "scope={} producer={} queued={} node=0x{:X} epoch={} "
                            "firstXY={:.9g},{:.9g} viewport={},{},{}x{} "
                            "rhwDepthEvidence={} logicalCanvas={} gameState={}",
                            hit, TopLevelDrawSerial(),
                            OutRunVR::GameSemantic::Name(semanticScope),
                            OutRunVR::GameSemantic::Name(uiCommand.producer),
                            uiCommand.queued ? 1 : 0,
                            reinterpret_cast<std::uintptr_t>(
                                uiCommand.queueNode),
                            uiCommand.queueEpoch, firstX, firstY,
                            state.viewport.X, state.viewport.Y,
                            state.viewport.Width, state.viewport.Height,
                            state.rhwDepthEvidence ? 1 : 0,
                            state.logicalUiSourceCanvas ? 1 : 0,
                            Game::current_mode
                                ? static_cast<int>(*Game::current_mode) : -1);
                    }
                }
                return false;
            }
            if (!state.worldEffect)
            {
                if (semanticHud)
                    ++R47SemanticHudAccepted;
                // R41: most of OutRun's HUD is fixed-function XYZRHW, not the
                // shader/c64 path. Build a synthetic finite HUD plane in the
                // recentered gameplay space, then transform that plane by the
                // current head inverse and relative-eye IPD/FOV. Preserve the
                // original screen Z/RHW later so only placement is changed.
                if (!haveBaseProjection || !MatrixFinite(baseProjection))
                    return false;
                state.baseProjection = baseProjection;

                float headRaw[16]{};
                std::uint32_t headPoseSequence = 0;
                D3DMATRIX headInverse{};
                if (!OutRunVRRenderer::GetLatchedHeadInverse(
                        headRaw, headPoseSequence) ||
                    headPoseSequence != state.stereo.poseSequence)
                    return false;
                std::memcpy(&headInverse, headRaw, sizeof(headInverse));
                if (!MatrixFinite(headInverse))
                    return false;

                const float centerEye[3]{
                    0.5f * (state.stereo.eyeOffset[0][0] +
                            state.stereo.eyeOffset[1][0]),
                    0.5f * (state.stereo.eyeOffset[0][1] +
                            state.stereo.eyeOffset[1][1]),
                    0.5f * (state.stereo.eyeOffset[0][2] +
                            state.stereo.eyeOffset[1][2])
                };
                const float identityOrientation[4]{
                    0.0f, 0.0f, 0.0f, 1.0f
                };
                // +TIME/GOAL/result are ordinary finite-plane HUD again.
                // The historical R26 path used head-relative translation plus
                // identity eye orientation here. A later exact-result-only
                // eye-cant path split these screen HUD elements in the HMD.
                // Keep source ownership/provenance, but do not apply a second
                // eye-local rotation after HeadInverse.
                for (int eye = 0; eye < 2; ++eye)
                {
                    const float relativeEye[3]{
                        state.stereo.eyeOffset[eye][0] - centerEye[0],
                        state.stereo.eyeOffset[eye][1] - centerEye[1],
                        state.stereo.eyeOffset[eye][2] - centerEye[2]
                    };
                    const D3DMATRIX eyePose =
                        MatrixFromQuaternionTranslation(
                            identityOrientation, relativeEye,
                            Settings::VRWorldScale *
                                Settings::VRStereoDepth);
                    const D3DMATRIX eyeInverse = InverseRigid(eyePose);
                    const D3DMATRIX eyeProjection =
                        ProjectionFromFov(
                            baseProjection,
                            state.stereo.eyeFov[eye]);
                    state.hudViewProjection[eye] =
                        MultiplyMatrix(
                            MultiplyMatrix(headInverse, eyeInverse),
                            eyeProjection);
                    if (!MatrixFinite(state.hudViewProjection[eye]))
                        return false;
                }
                // Game SpriteNode HUD/overlay keeps the existing gameplay
                // scale. Only the explicit external F11 semantic depth uses
                // the independent smaller F11 finite-plane scale.
                const bool externalF11 =
                    OutRunVR::GameSemantic::ExternalOverlaySemanticDepth != 0 &&
                    semanticOverlay2D;
                if (!R30BuildHudPlaneCoefficients(state, !externalF11))
                    return false;
                state.hudWorldLockValid = true;
                return true;
            }

            if (TrackedDepthStencil &&
                (!RightDepthSynchronized || !RightStencilSynchronized))
                TryBootstrapRightDepthFromRecentClear(device);
            if (TrackedDepthStencil &&
                !RightDepthSynchronized && DepthTestActive(device))
                return false;
            if (TrackedDepthStencil &&
                !RightStencilSynchronized && StencilTestActive(device))
                return false;

            if (!haveBaseProjection)
                return false;
            state.baseProjection = baseProjection;
            if (!MatrixFinite(baseProjection) ||
                std::fabs(baseProjection._11) < 0.01f ||
                std::fabs(baseProjection._22) < 0.01f ||
                std::fabs(baseProjection._34) < 0.25f ||
                !InvertMatrix(baseProjection, state.inverseBaseProjection) ||
                !MatrixFinite(state.inverseBaseProjection))
                return false;
            state.fullWorldReprojection = true;

            const float center[3]{
                0.5f * (state.stereo.eyeOffset[0][0] +
                        state.stereo.eyeOffset[1][0]),
                0.5f * (state.stereo.eyeOffset[0][1] +
                        state.stereo.eyeOffset[1][1]),
                0.5f * (state.stereo.eyeOffset[0][2] +
                        state.stereo.eyeOffset[1][2])
            };
            const float zero[3]{};

            for (int eye = 0; eye < 2; ++eye)
            {
                // Use the exact same per-eye rigid transform convention as the
                // normal fixed-function/world path: view * eyeInverse *
                // eyeProjection. The reconstructed CPU-projected point is
                // already in game view space, so only eyeInverse is applied
                // here; common head/camera motion must not be applied twice.
                // CPU-projected XYZRHW effects were generated from OutRun's
                // already head-synchronised camera. Reapplying the absolute HMD
                // eye orientation here rotates them twice and shifts smoke/skid
                // away from the road. Apply only the eye pose relative to the
                // common head centre; the asymmetric eye projection still owns
                // the final FOV.
                const float relativeEye[3]{
                    state.stereo.eyeOffset[eye][0] - center[0],
                    state.stereo.eyeOffset[eye][1] - center[1],
                    state.stereo.eyeOffset[eye][2] - center[2]
                };
                const float identityOrientation[4]{
                    0.0f, 0.0f, 0.0f, 1.0f
                };
                const D3DMATRIX eyePose =
                    MatrixFromQuaternionTranslation(
                        identityOrientation, relativeEye,
                        Settings::VRWorldScale * Settings::VRStereoDepth);
                state.eyeInverse[eye] = InverseRigid(eyePose);
                state.eyeProjection[eye] =
                    ProjectionFromFov(baseProjection,
                        state.stereo.eyeFov[eye]);

                // Preserve a conservative affine fallback for vertices whose
                // clip reconstruction is unsafe. Its parallax uses the old
                // centered IPD estimate, but both eyes are forced to choose the
                // same fallback mode by R30TransformXyzrhwStereo().
                const float rel[3]{
                    state.stereo.eyeOffset[eye][0] - center[0],
                    state.stereo.eyeOffset[eye][1] - center[1],
                    state.stereo.eyeOffset[eye][2] - center[2]
                };
                // The source camera already owns common head rotation, so the
                // conservative affine fallback also uses head-relative IPD only.
                const float localX = rel[0];
                const float localY = rel[1];

                const D3DMATRIX& eyeProjection = state.eyeProjection[eye];
                state.worldScaleX[eye] =
                    eyeProjection._11 / baseProjection._11;
                state.worldOffsetX[eye] =
                    (eyeProjection._31 -
                     baseProjection._31 * state.worldScaleX[eye]) /
                    baseProjection._34;
                state.worldScaleY[eye] =
                    eyeProjection._22 / baseProjection._22;
                state.worldOffsetY[eye] =
                    (eyeProjection._32 -
                     baseProjection._32 * state.worldScaleY[eye]) /
                    baseProjection._34;
                state.parallaxPerRhwX[eye] =
                    -localX * Settings::VRWorldScale * Settings::VRStereoDepth *
                    eyeProjection._11;
                state.parallaxPerRhwY[eye] =
                    -localY * Settings::VRWorldScale * Settings::VRStereoDepth *
                    eyeProjection._22;

                if (!std::isfinite(state.worldScaleX[eye]) ||
                    !std::isfinite(state.worldOffsetX[eye]) ||
                    !std::isfinite(state.worldScaleY[eye]) ||
                    !std::isfinite(state.worldOffsetY[eye]) ||
                    !std::isfinite(state.parallaxPerRhwX[eye]) ||
                    !std::isfinite(state.parallaxPerRhwY[eye]) ||
                    !MatrixFinite(state.eyeProjection[eye]) ||
                    !MatrixFinite(state.eyeInverse[eye]) ||
                    state.worldScaleX[eye] < 0.20f ||
                    state.worldScaleX[eye] > 5.0f ||
                    state.worldScaleY[eye] < 0.20f ||
                    state.worldScaleY[eye] > 5.0f)
                    return false;
            }

            if (state.rhwDepthEvidence && !state.depthTestEnabled)
            {
                ++R30XyzrhwRhwWorldPromotions;
                if (!R30FirstXyzrhwRhwPromotionLogged)
                {
                    R30FirstXyzrhwRhwPromotionLogged = true;
                    spdlog::info(
                        "VR R30.6 XYZRHW WORLD: referenced RHW/depth signature promoted a depth-disabled particle/decal; normal-world eyeInverse/projection transform is shared");
                }
            }
            return true;
        }

        UINT R30PrimitiveElementCount(
            D3DPRIMITIVETYPE type, UINT primitiveCount) noexcept
        {
            // Never treat wrapped primitive counts as a small valid draw.
            // Zero returns E_NOTIMPL to preserve the game's raw draw fallback.
            return OutRunVR::R30IndexedUpBounds::PrimitiveElements(
                static_cast<std::uint32_t>(type), primitiveCount);
        }

        bool R30TransformXyzrhwVertices(
            const void* source, UINT vertexCount, UINT stride,
            const R30XyzrhwState& state, int eye,
            OutRunVR::R30ScratchBytes::WriteOnlyByteScratch& out,
            const std::vector<std::uint8_t>* usedMask,
            bool allowFullReprojection, bool& usedFullReprojection) noexcept
        {
            usedFullReprojection = false;
            if (!source || vertexCount == 0 || stride < sizeof(float) * 4 ||
                eye < 0 || eye > 1)
                return false;
            const std::size_t bytes =
                static_cast<std::size_t>(vertexCount) * stride;
            if (bytes == 0 || bytes > 4u * 1024u * 1024u)
                return false;
            if (usedMask && usedMask->size() < vertexCount)
                return false;

            const float x0 = static_cast<float>(state.viewport.X);
            const float y0 = static_cast<float>(state.viewport.Y);
            const float width = static_cast<float>(state.viewport.Width);
            const float height = static_cast<float>(state.viewport.Height);
            const float minZ = state.viewport.MinZ;
            const float maxZ = state.viewport.MaxZ;
            const float depthSpan = maxZ - minZ;
            if (width <= 0.0f || height <= 0.0f ||
                !std::isfinite(depthSpan) || depthSpan <= 1.0e-6f)
                return false;

            // Build the source-pixel -> NDC transform once. UI uses the
            // explicit 1920x1080 canvas. Depth-proven CPU-projected world
            // particles use retail 418CF0's Gx/Gy centre convention:
            // ndcX=(x-Gx)/Gx, ndcY=(Gy-y)/Gy. Only native physical-pixel
            // sources normalize against the XR viewport itself.
            float sourceScaleX = 2.0f / width;
            float sourceBiasX = -1.0f - x0 * sourceScaleX;
            float sourceScaleY = -2.0f / height;
            float sourceBiasY = 1.0f - y0 * sourceScaleY;
            if (state.logicalUiSourceCanvas)
            {
                sourceScaleX =
                    2.0f / static_cast<float>(
                        OutRunVRHud1080p::ReferenceWidth);
                sourceBiasX = -1.0f;
                sourceScaleY =
                    -2.0f / static_cast<float>(
                        OutRunVRHud1080p::ReferenceHeight);
                sourceBiasY = 1.0f;
            }
            else if (state.gameProjectedWorldSourceCanvas)
            {
                sourceScaleX = 1.0f / state.gameProjectedWorldCenterX;
                sourceBiasX = -1.0f;
                sourceScaleY = -1.0f / state.gameProjectedWorldCenterY;
                sourceBiasY = 1.0f;
            }
            if (!std::isfinite(sourceScaleX) ||
                !std::isfinite(sourceScaleY) ||
                !std::isfinite(sourceBiasX) ||
                !std::isfinite(sourceBiasY))
                return false;

            // Fail before the expensive clone for invalid viewport state.
            // Fully overwrite the logical payload (including attributes and
            // unused indexed vertices) before changing either eye's XYZRHW.
            // A rejected full projection may re-copy original bytes below.
            try
            {
                out.resize(bytes);
            }
            catch (...)
            {
                return false;
            }
            std::memcpy(out.data(), source, bytes);

            auto selected = [&](UINT i) noexcept
            {
                return !usedMask || (*usedMask)[i] != 0;
            };
            auto sourceVertex = [&](UINT i) noexcept -> const float*
            {
                return reinterpret_cast<const float*>(
                    static_cast<const std::uint8_t*>(source) +
                    static_cast<std::size_t>(i) * stride);
            };
            auto outputVertex = [&](UINT i) noexcept -> float*
            {
                return reinterpret_cast<float*>(
                    out.data() + static_cast<std::size_t>(i) * stride);
            };

            // M5 evidence only. A game-presented XYZRHW pixel must not be
            // assumed to share the backbuffer/eye viewport coordinate space.
            // Preserve all existing projection math until actual producer
            // source extent is proven from captures on the same physical draw.
            if (Settings::VRTelemetry && !state.worldEffect)
            {
                const auto command =
                    OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
                if (OutRunVR::GameSemantic::ExternalOverlaySemanticDepth == 0 &&
                    command.IsExactFiniteResultHud() &&
                    (!command.queued ||
                     (command.queueNode && command.queueEpoch != 0)))
                {
                    // Keep independent budgets: the gameplay +TIME event
                    // normally happens before GOAL and previously consumed the
                    // shared first-16/power-of-two samples, hiding the exact
                    // GOAL raw XY which this diagnostic is meant to prove.
                    static std::atomic<std::uint64_t> plusTimePixelProbes{0};
                    static std::atomic<std::uint64_t> goalProgressPixelProbes{0};
                    static std::atomic<std::uint64_t> goalTimePixelProbes{0};
                    static std::atomic<std::uint64_t> goalTextPixelProbes{0};
                    static std::atomic<std::uint64_t> otherResultPixelProbes{0};
                    std::atomic<std::uint64_t>* familyCounter =
                        &otherResultPixelProbes;
                    switch (command.producer)
                    {
                    case OutRunVR::GameSemantic::ProducerToken::StageExtensionTime:
                        familyCounter = &plusTimePixelProbes;
                        break;
                    case OutRunVR::GameSemantic::ProducerToken::ResultProgress:
                        familyCounter = &goalProgressPixelProbes;
                        break;
                    case OutRunVR::GameSemantic::ProducerToken::GoalTime020:
                    case OutRunVR::GameSemantic::ProducerToken::GoalTime150:
                        familyCounter = &goalTimePixelProbes;
                        break;
                    case OutRunVR::GameSemantic::ProducerToken::OutRunStagePrintf:
                    case OutRunVR::GameSemantic::ProducerToken::ResultTextB9200:
                        familyCounter = &goalTextPixelProbes;
                        break;
                    default:
                        break;
                    }
                    const auto n = familyCounter->fetch_add(
                        1, std::memory_order_relaxed) + 1;
                    if (n <= 32 || (n & (n - 1)) == 0)
                    {
                        UINT firstUsed = 0;
                        while (usedMask && firstUsed < vertexCount &&
                               !(*usedMask)[firstUsed])
                            ++firstUsed;
                        if (firstUsed < vertexCount)
                        {
                            const float* v = sourceVertex(firstUsed);
                            spdlog::info(
                                "VR R26 RESULT_XYZRHW_PIXEL_PROBE: stage=TRANSFORM_CANDIDATE producer={} queued={} node={} epoch={} eye={} firstUsed={} xy={},{} vertices={} backbuffer={}x{} viewport={},{},{},{} sourceExtent={} hits={}",
                                OutRunVR::GameSemantic::Name(command.producer),
                                command.queued, command.queueNode,
                                command.queueEpoch, eye, firstUsed,
                                v[0], v[1], vertexCount,
                                BackBufferDesc.Width, BackBufferDesc.Height,
                                state.viewport.X, state.viewport.Y,
                                state.viewport.Width, state.viewport.Height,
                                state.logicalUiSourceCanvas
                                    ? "LOGICAL_1920X1080"
                                    : (state.gameProjectedWorldSourceCanvas
                                        ? "GAME_PROJECTED_WORLD_740C8C_90"
                                        : "PHYSICAL_VIEWPORT"),
                                n);
                        }
                    }
                }
            }

            if (state.worldEffect && state.fullWorldReprojection &&
                allowFullReprojection)
            {
                bool fullDrawOk = true;
                bool usedScreenZOnlyDepth = false;
                UINT selectedVertices = 0;
                for (UINT i = 0; i < vertexCount; ++i)
                {
                    if (!selected(i))
                        continue;
                    ++selectedVertices;

                    const float* src = sourceVertex(i);
                    float* dst = outputVertex(i);
                    const float x = src[0];
                    const float y = src[1];
                    const float screenZ = src[2];
                    const float rhw = src[3];
                    if (!std::isfinite(x) || !std::isfinite(y) ||
                        !std::isfinite(screenZ) || !std::isfinite(rhw) ||
                        rhw <= 1.0e-6f || rhw >= 1000.0f)
                    {
                        fullDrawOk = false;
                        break;
                    }

                    const float ndcX =
                        x * sourceScaleX + sourceBiasX;
                    const float ndcY =
                        y * sourceScaleY + sourceBiasY;
                    float clipW = 1.0f / rhw;
                    float screenZViewZ = 0.0f;
                    bool screenZViewZValid = false;

                    float restoredView[4]{};
                    bool restored = false;

                    // Retail 418CF0 grass/screen-quad particles explicitly
                    // write RHW=1.0 even though screen-Z carries perspective
                    // depth. R30XyzrhwHasProjectedDepthSignature already
                    // recognizes that source; full reprojection must use the
                    // SAME evidence instead of turning RHW=1 into one fixed
                    // view-Z. Non-unit-RHW smoke/skid keeps the clip-W path.
                    const D3DMATRIX& bp = state.baseProjection;
                    const bool standardPerspective =
                        std::fabs(bp._14) <= 1.0e-5f &&
                        std::fabs(bp._24) <= 1.0e-5f &&
                        std::fabs(bp._34) > 1.0e-5f;
                    const bool unitRhwSource =
                        std::fabs(rhw - 1.0f) <= 0.02f;
                    if (unitRhwSource && standardPerspective)
                    {
                        const float actualNdcZ =
                            (screenZ - minZ) / depthSpan;
                        const float zDenominator =
                            actualNdcZ * bp._34 - bp._33;
                        if (!std::isfinite(actualNdcZ) ||
                            actualNdcZ <= 1.0e-5f ||
                            actualNdcZ >= 0.99999f ||
                            !std::isfinite(zDenominator) ||
                            std::fabs(zDenominator) <= 1.0e-6f)
                        {
                            fullDrawOk = false;
                            break;
                        }
                        screenZViewZ =
                            (bp._43 - actualNdcZ * bp._44) /
                            zDenominator;
                        clipW =
                            screenZViewZ * bp._34 + bp._44;
                        if (!std::isfinite(screenZViewZ) ||
                            std::fabs(screenZViewZ) < 0.75f ||
                            std::fabs(screenZViewZ) >= 1000000.0f ||
                            !std::isfinite(clipW) ||
                            clipW <= 1.0e-6f)
                        {
                            fullDrawOk = false;
                            break;
                        }
                        screenZViewZValid = true;
                        usedScreenZOnlyDepth = true;
                    }

                    const float clipX = ndcX * clipW;
                    const float clipY = ndcY * clipW;

                    // For the normal OutRun perspective matrix, recover
                    // view-Z from either the retail screen-Z-only particle
                    // source above or non-unit RHW/clip-W, then solve X/Y.
                    if (standardPerspective)
                    {
                        const float viewZ = screenZViewZValid
                            ? screenZViewZ
                            : (clipW - bp._44) / bp._34;
                        const float rhsX =
                            clipX - viewZ * bp._31 - bp._41;
                        const float rhsY =
                            clipY - viewZ * bp._32 - bp._42;
                        const float det =
                            bp._11 * bp._22 - bp._21 * bp._12;
                        if (std::isfinite(viewZ) &&
                            std::isfinite(rhsX) &&
                            std::isfinite(rhsY) &&
                            std::isfinite(det) &&
                            std::fabs(det) > 1.0e-6f)
                        {
                            const float viewX =
                                (rhsX * bp._22 -
                                 bp._21 * rhsY) / det;
                            const float viewY =
                                (bp._11 * rhsY -
                                 rhsX * bp._12) / det;
                            if (std::isfinite(viewX) &&
                                std::isfinite(viewY))
                            {
                                restoredView[0] = viewX;
                                restoredView[1] = viewY;
                                restoredView[2] = viewZ;
                                restoredView[3] = 1.0f;
                                restored = true;
                            }
                        }
                    }

                    // Compatibility fallback for an unusual projection shape:
                    // retain the previous inverse-projection reconstruction.
                    if (!restored)
                    {
                        const float ndcZ =
                            (screenZ - minZ) / depthSpan;
                        if (!std::isfinite(ndcZ) ||
                            ndcZ < -0.25f || ndcZ > 1.25f)
                        {
                            fullDrawOk = false;
                            break;
                        }
                        const float clip[4]{
                            clipX, clipY, ndcZ * clipW, clipW
                        };
                        float restoredViewH[4]{};
                        for (int col = 0; col < 4; ++col)
                            for (int row = 0; row < 4; ++row)
                                restoredViewH[col] += clip[row] *
                                    state.inverseBaseProjection.m[row][col];

                        if (!std::isfinite(restoredViewH[0]) ||
                            !std::isfinite(restoredViewH[1]) ||
                            !std::isfinite(restoredViewH[2]) ||
                            !std::isfinite(restoredViewH[3]) ||
                            std::fabs(restoredViewH[3]) <= 1.0e-6f)
                        {
                            fullDrawOk = false;
                            break;
                        }

                        const float invRestoredW =
                            1.0f / restoredViewH[3];
                        restoredView[0] =
                            restoredViewH[0] * invRestoredW;
                        restoredView[1] =
                            restoredViewH[1] * invRestoredW;
                        restoredView[2] =
                            restoredViewH[2] * invRestoredW;
                        restoredView[3] = 1.0f;
                    }

                    // Match the normal world path exactly: the reconstructed
                    // game-view point receives the same rigid eyeInverse that
                    // BuildEyeConstants/fixed-function world draws use.
                    float eyeView[4]{};
                    for (int col = 0; col < 4; ++col)
                        for (int row = 0; row < 4; ++row)
                            eyeView[col] += restoredView[row] *
                                state.eyeInverse[eye].m[row][col];

                    float clipEye[4]{};
                    for (int col = 0; col < 4; ++col)
                        for (int row = 0; row < 4; ++row)
                            clipEye[col] += eyeView[row] *
                                state.eyeProjection[eye].m[row][col];

                    // D3D9 perspective clip-W must stay in front of the eye.
                    // abs(W) would accept a point behind the camera and mirror
                    // it back into the visible image.
                    if (!std::isfinite(clipEye[0]) ||
                        !std::isfinite(clipEye[1]) ||
                        !std::isfinite(clipEye[2]) ||
                        !std::isfinite(clipEye[3]) ||
                        clipEye[3] <= 1.0e-6f)
                    {
                        fullDrawOk = false;
                        break;
                    }

                    const float invEyeW = 1.0f / clipEye[3];
                    const float fullX = clipEye[0] * invEyeW;
                    const float fullY = clipEye[1] * invEyeW;
                    const float fullZ = clipEye[2] * invEyeW;
                    if (!std::isfinite(fullX) ||
                        !std::isfinite(fullY) ||
                        !std::isfinite(fullZ))
                    {
                        fullDrawOk = false;
                        break;
                    }

                    const float transformedX =
                        x0 + (fullX + 1.0f) * 0.5f * width;
                    const float transformedY =
                        y0 + (1.0f - fullY) * 0.5f * height;

                    // Decals/particles can intentionally bias screen Z beyond
                    // the strict viewport interval. Preserve the game's Z in
                    // that case, while still using the accurately reprojected
                    // eye X/Y and RHW. Falling the whole quad back to an affine
                    // shift was the visible left/right smoke/skid offset.
                    float transformedZ = screenZ;
                    if (fullZ >= 0.0f && fullZ <= 1.0f)
                    {
                        transformedZ = minZ + fullZ * depthSpan;
                    }
                    else
                    {
                        ++R30XyzrhwDepthPreserveFallbacks;
                    }
                    if (!std::isfinite(transformedX) ||
                        !std::isfinite(transformedY) ||
                        !std::isfinite(transformedZ))
                    {
                        fullDrawOk = false;
                        break;
                    }

                    dst[0] = transformedX;
                    dst[1] = transformedY;
                    dst[2] = transformedZ;
                    dst[3] = invEyeW;
                }

                if (fullDrawOk && selectedVertices != 0)
                {
                    if (usedScreenZOnlyDepth && Settings::VRTelemetry)
                    {
                        static std::atomic<std::uint64_t>
                            screenZWorldReprojections{0};
                        const auto hit = screenZWorldReprojections.fetch_add(
                            1, std::memory_order_relaxed) + 1;
                        if (hit <= 32 || (hit & (hit - 1)) == 0)
                            spdlog::info(
                                "VR TRACE WORLD SCREENZ REPROJECT: hit={} draw={} "
                                "vertices={} sourceCenter={:.9g},{:.9g} "
                                "physicalViewport={},{},{}x{}",
                                hit, TopLevelDrawSerial(), selectedVertices,
                                state.gameProjectedWorldCenterX,
                                state.gameProjectedWorldCenterY,
                                state.viewport.X, state.viewport.Y,
                                state.viewport.Width, state.viewport.Height);
                    }
                    usedFullReprojection = true;
                    return true;
                }

                ++R30XyzrhwAtomicFallbacks;
                if (!R30FirstXyzrhwAtomicFallbackLogged)
                {
                    R30FirstXyzrhwAtomicFallbackLogged = true;
                    spdlog::info(
                        "VR R30.6 XYZRHW WORLD: full reprojection rejected for a referenced vertex; this eye candidate is discarded before bilateral fallback selection");
                }
                std::memcpy(out.data(), source, bytes);
            }

            for (UINT i = 0; i < vertexCount; ++i)
            {
                if (!selected(i))
                    continue;

                float* p = outputVertex(i);
                const float x = p[0];
                const float y = p[1];
                const float z = p[2];
                const float rhw = p[3];
                if (!std::isfinite(x) || !std::isfinite(y) ||
                    !std::isfinite(z) || !std::isfinite(rhw))
                    return false;

                const float ndcX =
                    x * sourceScaleX + sourceBiasX;
                const float ndcY =
                    y * sourceScaleY + sourceBiasY;

                if (Settings::VRTelemetry &&
                    state.logicalUiSourceCanvas && eye == 0)
                {
                    static std::atomic<std::uint64_t> logicalCanvasHits{0};
                    const auto hit = logicalCanvasHits.fetch_add(
                        1, std::memory_order_relaxed) + 1;
                    if (hit <= 64 || (hit & (hit - 1)) == 0)
                    {
                        const auto command =
                            OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
                        spdlog::info(
                            "VR TRACE UI LOGICAL CANVAS: route=XYZRHW hit={} producer={} "
                            "source={}x{} physicalViewport={},{},{},{} firstXY={:.9g},{:.9g}",
                            hit, OutRunVR::GameSemantic::Name(command.producer),
                            OutRunVRHud1080p::ReferenceWidth,
                            OutRunVRHud1080p::ReferenceHeight,
                            state.viewport.X, state.viewport.Y,
                            state.viewport.Width, state.viewport.Height,
                            x, y);
                    }
                }

                float correctedX = 0.0f;
                float correctedY = 0.0f;
                if (state.projectedWorldMarker)
                {
                    // Match the shader/c64 ProjectedWorldMarker2D route:
                    // scale around the recovered stock anchor, then apply the
                    // per-eye reprojection delta. This preserves rank digit/
                    // rival sprite offsets while keeping them attached to the
                    // same vehicle during head motion.
                    const float markerScale = R30HudScaleValue();
                    correctedX =
                        markerScale * ndcX +
                        state.projectedDeltaX[eye] +
                        (1.0f - markerScale) * state.projectedBaseX;
                    correctedY =
                        markerScale * ndcY +
                        state.projectedDeltaY[eye] +
                        (1.0f - markerScale) * state.projectedBaseY;
                }
                else if (state.worldEffect)
                {
                    correctedX =
                        state.worldScaleX[eye] * ndcX +
                        state.worldOffsetX[eye];
                    correctedY =
                        state.worldScaleY[eye] * ndcY +
                        state.worldOffsetY[eye];
                    if (rhw > 0.0f && rhw < 1000.0f)
                    {
                        correctedX +=
                            state.parallaxPerRhwX[eye] * rhw;
                        correctedY +=
                            state.parallaxPerRhwY[eye] * rhw;
                    }
                    // Fallback keeps the game's original Z/RHW pair intact.
                }
                else
                {
                    // R51: both exact SCREEN_HUD and generic canonical
                    // SCREEN_OVERLAY_2D are queue-owned 2D. Put them on the
                    // finite recentered world-fixed plane so they no longer
                    // rotate with the HMD. WORLD_BILLBOARD never enters here.
                    if (!state.hudWorldLockValid)
                        return false;

                    const float clipX =
                        state.hudClipX[eye][0] * ndcX +
                        state.hudClipX[eye][1] * ndcY +
                        state.hudClipX[eye][2];
                    const float clipY =
                        state.hudClipY[eye][0] * ndcX +
                        state.hudClipY[eye][1] * ndcY +
                        state.hudClipY[eye][2];
                    const float clipW =
                        state.hudClipW[eye][0] * ndcX +
                        state.hudClipW[eye][1] * ndcY +
                        state.hudClipW[eye][2];
                    if (!std::isfinite(clipX) ||
                        !std::isfinite(clipY) ||
                        !std::isfinite(clipW) ||
                        clipW <= 1.0e-6f)
                        return false;
                    correctedX = clipX / clipW;
                    correctedY = clipY / clipW;
                    if (!std::isfinite(correctedX) ||
                        !std::isfinite(correctedY))
                        return false;
                }

                const float transformedX =
                    x0 + (correctedX + 1.0f) * 0.5f * width;
                const float transformedY =
                    y0 + (1.0f - correctedY) * 0.5f * height;
                if (!std::isfinite(transformedX) ||
                    !std::isfinite(transformedY))
                    return false;
                p[0] = transformedX;
                p[1] = transformedY;
            }
            return true;
        }

        bool R30TransformXyzrhwStereo(
            const void* source, UINT vertexCount, UINT stride,
            const R30XyzrhwState& state,
            OutRunVR::R30ScratchBytes::WriteOnlyByteScratch& left,
            OutRunVR::R30ScratchBytes::WriteOnlyByteScratch& right,
            const std::vector<std::uint8_t>* usedMask = nullptr) noexcept
        {
            bool leftFull = false;
            bool rightFull = false;
            if (!R30TransformXyzrhwVertices(source, vertexCount, stride,
                    state, 0, left, usedMask, true, leftFull) ||
                !R30TransformXyzrhwVertices(source, vertexCount, stride,
                    state, 1, right, usedMask, true, rightFull))
                return false;

            if (leftFull != rightFull)
            {
                ++R30XyzrhwBilateralFallbacks;
                if (!R30FirstXyzrhwBilateralFallbackLogged)
                {
                    R30FirstXyzrhwBilateralFallbackLogged = true;
                    spdlog::info(
                        "VR R30.6 XYZRHW WORLD: one eye rejected full reprojection; both eyes are forced onto the same affine fallback policy");
                }
                bool ignored = false;
                if (!R30TransformXyzrhwVertices(source, vertexCount, stride,
                        state, 0, left, usedMask, false, ignored) ||
                    !R30TransformXyzrhwVertices(source, vertexCount, stride,
                        state, 1, right, usedMask, false, ignored))
                    return false;
            }

            if (Settings::VRTelemetry && state.worldEffect &&
                state.gameProjectedWorldSourceCanvas && source &&
                stride >= sizeof(float) * 4u && vertexCount != 0)
            {
                UINT sampleIndex = 0;
                while (sampleIndex < vertexCount && usedMask &&
                    (sampleIndex >= usedMask->size() ||
                     (*usedMask)[sampleIndex] == 0))
                    ++sampleIndex;
                if (sampleIndex < vertexCount)
                {
                    const auto read4 = [stride, sampleIndex](
                        const void* base, float out[4]) noexcept {
                        const auto* bytes =
                            static_cast<const std::uint8_t*>(base) +
                            static_cast<std::size_t>(sampleIndex) * stride;
                        std::memcpy(out, bytes, sizeof(float) * 4u);
                    };
                    float src[4]{}, l[4]{}, r[4]{};
                    read4(source, src);
                    read4(left.data(), l);
                    read4(right.data(), r);
                    static std::atomic<std::uint64_t> samples{0};
                    const auto hit = samples.fetch_add(
                        1, std::memory_order_relaxed) + 1;
                    if (hit <= 32 || (hit & (hit - 1)) == 0)
                        spdlog::info(
                            "VR TRACE WORLD PARTICLE XY FULL: hit={} serial={} "
                            "vertex={} count={} stride={} sourceCenter={:.9g},{:.9g} "
                            "viewport={},{},{}x{} "
                            "src={:.9g},{:.9g},{:.9g},{:.9g} "
                            "left={:.9g},{:.9g},{:.9g},{:.9g} "
                            "right={:.9g},{:.9g},{:.9g},{:.9g} "
                            "leftFull={} rightFull={} "
                            "authority=RETAIL_418CF0_SCREEN_QUAD_CANDIDATE",
                            hit, TopLevelDrawSerial() + 1u,
                            sampleIndex, vertexCount, stride,
                            state.gameProjectedWorldCenterX,
                            state.gameProjectedWorldCenterY,
                            state.viewport.X, state.viewport.Y,
                            state.viewport.Width, state.viewport.Height,
                            src[0], src[1], src[2], src[3],
                            l[0], l[1], l[2], l[3],
                            r[0], r[1], r[2], r[3],
                            leftFull ? 1 : 0, rightFull ? 1 : 0);
                }
            }
            return true;
        }

        // Optional per-stage result-HUD evidence. The renderer still returns
        // its historical left-eye HRESULT; right-eye failures poison the frame.
        // Do not interpret the return value as both eyes having succeeded.
        struct R30StereoPassTrace
        {
            HRESULT leftHr = E_PENDING;
            HRESULT rightTargetHr = E_PENDING;
            HRESULT rightDepthHr = E_PENDING;
            HRESULT rightViewportHr = E_PENDING;
            HRESULT rightHr = E_PENDING;
            bool restoreOk = false;
        };

        struct R30VisualRouteTrace
        {
            OutRunVR::GameSemantic::PhysicalDrawCommand command{};
            OutRunVR::GameSemantic::LensOriginalCallReceipt lensInline{};
            OutRunVR::GameSemantic::LensDeferredPhysicalReceipt lensDeferred{};
            OutRunVR::GameSemantic::LensOpaqueFlushReceipt lensOpaque{};
            OutRunVR::GameSemantic::LensOpaquePmtEntryReceipt lensPmt{};
            const char* family = "OTHER";
            bool enabled = false;
            bool lens = false;
        };

        const char* R30VisualTraceFamily(
            OutRunVR::GameSemantic::ProducerToken producer) noexcept
        {
            using OutRunVR::GameSemantic::ProducerToken;
            switch (producer)
            {
            case ProducerToken::StageExtensionTime: return "PLUS_TIME";
            case ProducerToken::ResultProgress: return "GOAL_PERCENT";
            case ProducerToken::ResultTextB9200: return "GOAL_TEXT";
            case ProducerToken::GoalTime020:
            case ProducerToken::GoalTime150: return "GOAL_TIME";
            case ProducerToken::OutRunStagePrintf: return "GOAL_STAGE_PRINTF";
            default: return "RESULT_OTHER";
            }
        }

        R30VisualRouteTrace R30CaptureVisualRouteTrace() noexcept
        {
            using namespace OutRunVR::GameSemantic;
            R30VisualRouteTrace trace{};
            trace.command = CapturePhysicalDrawCommand();
            trace.lensInline = CurrentLensOriginalCall;
            trace.lensDeferred = CurrentLensDeferredPhysical;
            trace.lensOpaque = CurrentLensOpaqueFlush;
            trace.lensPmt = CurrentLensOpaquePmtEntry;
            trace.lens =
                trace.command.producer == ProducerToken::LensFlareCentre ||
                trace.lensPmt.serial != 0 ||
                trace.lensOpaque.serial != 0 ||
                trace.lensInline.sourceSerial != 0 ||
                trace.lensDeferred.sourceSerial != 0 ||
                trace.command.scope == RenderScope::ProjectedScreenEffect2D ||
                trace.command.scope == RenderScope::SceneEffect;
            trace.family = trace.lens
                ? "LENS" : R30VisualTraceFamily(trace.command.producer);
            trace.enabled = Settings::VRTelemetry &&
                (trace.lens || trace.command.IsExactFiniteResultHud());
            return trace;
        }

        void R30TraceXyzrhwVisualReceipt(
            const R30VisualRouteTrace& visual,
            const R30XyzrhwState& state,
            const R30StereoPassTrace& pass,
            HRESULT result,
            const char* api,
            UINT primitiveCount,
            UINT vertexCount,
            UINT stride) noexcept
        {
            if (!visual.enabled)
                return;
            const bool exactPmtEntry = visual.lensPmt.serial != 0;
            const bool inlineLinked =
                visual.lensInline.sourceSerial != 0;
            const bool deferredCandidate =
                !inlineLinked && visual.lensDeferred.sourceSerial != 0;
            const char* sourceAuthority = visual.lens
                ? (exactPmtEntry
                    ? "EXACT_RETAIL_405890_404700_PMT_ENTRY"
                    : (inlineLinked
                        ? "INLINE_CALL_STACK_ONLY"
                        : (deferredCandidate
                            ? "DEFERRED_WINDOW_CANDIDATE"
                            : "UNOWNED_PHYSICAL")))
                : "EXACT_RESULT_PRODUCER";
            LARGE_INTEGER qpc{};
            QueryPerformanceCounter(&qpc);
            spdlog::info(
                "VR TRACE XYZRHW VISUAL EYES FULL: qpc={} serial={} family={} api={} "
                "producer={} scope={} queued={} node=0x{:X} epoch={} "
                "primitiveCount={} vertexCount={} stride={} worldEffect={} "
                "rhwDepthEvidence={} gameProjectedWorldCanvas={} "
                "hudWorldLock={} screenOverlay={} "
                "left=0x{:08X} rightTarget=0x{:08X} rightDepth=0x{:08X} "
                "rightViewport=0x{:08X} right=0x{:08X} restore={} result=0x{:08X} "
                "sourceCallSerial={} sequence={} sourceObj=0x{:06X} sourceSite={} "
                "ordinal={} windowAnchorSerial={} windowAnchorSequence={} "
                "windowAnchorObj=0x{:06X} windowAnchorOrdinal={} "
                "sourceAuthority={} opaqueFlushSerial={} opaqueFlushOrigin={} "
                "opaquePatchCount={} opaquePatchHash=0x{:016X} "
                "pmtEntrySerial={} pmtObjectId=0x{:06X} pmtObject=0x{:X} "
                "pmtNode=0x{:X} pmtMesh=0x{:X} pmtPass={} pmtFlags=0x{:08X} "
                "opaquePmtIdentity={}",
                qpc.QuadPart, TopLevelDrawSerial(), visual.family,
                api ? api : "UNKNOWN",
                OutRunVR::GameSemantic::Name(visual.command.producer),
                OutRunVR::GameSemantic::Name(visual.command.scope),
                visual.command.queued ? 1 : 0,
                reinterpret_cast<std::uintptr_t>(visual.command.queueNode),
                visual.command.queueEpoch,
                primitiveCount, vertexCount, stride,
                state.worldEffect ? 1 : 0,
                state.rhwDepthEvidence ? 1 : 0,
                state.gameProjectedWorldSourceCanvas ? 1 : 0,
                state.hudWorldLockValid ? 1 : 0,
                state.screenOverlay2D ? 1 : 0,
                static_cast<unsigned>(pass.leftHr),
                static_cast<unsigned>(pass.rightTargetHr),
                static_cast<unsigned>(pass.rightDepthHr),
                static_cast<unsigned>(pass.rightViewportHr),
                static_cast<unsigned>(pass.rightHr),
                pass.restoreOk ? 1 : 0,
                static_cast<unsigned>(result),
                inlineLinked ? visual.lensInline.sourceSerial : 0,
                inlineLinked ? visual.lensInline.lastC993Sequence :
                    (deferredCandidate ? visual.lensDeferred.sequence : 0),
                inlineLinked ? visual.lensInline.objectId :
                    (deferredCandidate ? visual.lensDeferred.objectId : 0),
                inlineLinked
                    ? static_cast<unsigned>(visual.lensInline.callsite) : 0,
                inlineLinked
                    ? static_cast<unsigned>(visual.lensInline.ordinal) : 0,
                deferredCandidate ? visual.lensDeferred.sourceSerial : 0,
                deferredCandidate ? visual.lensDeferred.sequence : 0,
                deferredCandidate ? visual.lensDeferred.objectId : 0,
                deferredCandidate
                    ? static_cast<unsigned>(visual.lensDeferred.ordinal) : 0,
                sourceAuthority,
                visual.lensOpaque.serial,
                OutRunVR::GameSemantic::Name(visual.lensOpaque.origin),
                visual.lensOpaque.patchCount,
                static_cast<unsigned long long>(
                    visual.lensOpaque.patchLedgerHash),
                visual.lensPmt.serial, visual.lensPmt.objectId,
                visual.lensPmt.object, visual.lensPmt.node,
                visual.lensPmt.mesh, visual.lensPmt.pass,
                visual.lensPmt.flags,
                visual.lensPmt.serial != 0
                    ? "EXACT_405890_404700_ENTRY"
                    : (visual.lens ? "UNVERIFIED" : "NOT_APPLICABLE"));
        }

        template <typename LeftDraw, typename RightDraw>
        HRESULT R30ExecuteXyzrhwStereo(
            IDirect3DDevice9* device, const R30XyzrhwState& state,
            LeftDraw&& leftDraw, RightDraw&& rightDraw,
            const char* site, R30StereoPassTrace* trace = nullptr,
            const bool* physicalLeftDrawAttempted = nullptr)
        {
            const auto rightGeneration = ExternalAtomicCandidates.generation;
            const auto rightFrame = R7EyeStateFrame();
            auto rightCurrent = [&]() { return ExternalAtomicCandidates.generation == rightGeneration && R7EyeStateFrame()==rightFrame; };
            if (!state.worldEffect)
                R30CaptureSkyGlowSceneBeforeHud(device);
            if(!rightCurrent())return E_FAIL;

            // Most routes enter with a physical LEFT Draw next. R62 can fail
            // its private projection SetTransform before the raw Draw, so let
            // that caller defer accounting until an actual GPU submission.
            R7NativeOuterRasterScope nativeOuter;
            if(!nativeOuter.CaptureClip(device,state.viewport)||!rightCurrent())return E_FAIL;
            const bool deferLeftAccounting =
                physicalLeftDrawAttempted != nullptr;
            if (!deferLeftAccounting)
            {
                R9NoteStereoDrawWithoutMonoBackup();
                if (LeftDrawMayWriteDepth(device) ||
                    LeftDrawMayWriteStencil(device))
                    R9NoteMainDepthContentWrite();
            }

            if(!rightCurrent())return E_FAIL;
            const HRESULT leftHr = leftDraw();
            if(!rightCurrent())return leftHr;
            const bool leftWasPhysicallyAttempted =
                !physicalLeftDrawAttempted || *physicalLeftDrawAttempted;
            if (deferLeftAccounting && leftWasPhysicallyAttempted)
            {
                R9NoteStereoDrawWithoutMonoBackup();
                if (LeftDrawMayWriteDepth(device) ||
                    LeftDrawMayWriteStencil(device))
                    R9NoteMainDepthContentWrite();
            }
            if(!rightCurrent())return leftHr;
            if (trace)
                trace->leftHr = leftHr;
            if (FAILED(leftHr))
            {
                if (!leftWasPhysicallyAttempted)
                {
                    // No driver Draw occurred. R62 restores its original
                    // projection and may delegate the untouched command to
                    // the original fixed-function path.
                    return leftHr;
                }
                R9Poison(OutRunVR::StereoFailureLeftDrawFailed,
                    site, leftHr);
                R30ArmSafeFallback();
                return leftHr;
            }

            IDirect3DSurface9* savedRt = TrackedRenderTarget;
            IDirect3DSurface9* savedDepth = TrackedDepthStencil;
            // Exact retail 418CF0 particles can issue thousands of tiny
            // transparent DPUPs. Avoid redundant D3D9 state traffic only when
            // source ownership and state make the omitted binds provably inert.
            const bool particleFastRoute =
                state.worldEffect && state.gameProjectedWorldSourceCanvas;
            const bool particleViewportFast =
                particleFastRoute && state.fullTargetViewport;
            const bool particleDepthFast =
                particleFastRoute && state.depthStencilUnused;
            if ((particleViewportFast || particleDepthFast) &&
                Settings::VRTelemetry)
            {
                static std::atomic<std::uint64_t> particleFastHits{0};
                const auto hit = particleFastHits.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if (hit == 1)
                    spdlog::info(
                        "VR R30 PARTICLE STATE FASTPATH: exact 418CF0 viewportSkip={} depthBindSkip={} quality=UNCHANGED",
                        particleViewportFast ? 1 : 0,
                        particleDepthFast ? 1 : 0);
            }
            HRESULT rightHr = D3D_OK;
            OutRunVR::StereoFailureReason rightFailure =
                OutRunVR::StereoFailureRightStateFailed;
            bool restoreOk = true;
            {
                InternalPassScope guard;
                rightHr = rightCurrent()?SetRenderTargetHook.stdcall<HRESULT>(
                    device, 0u, RightEyeSurface):E_FAIL;
                if (trace)
                    trace->rightTargetHr = rightHr;
                if (SUCCEEDED(rightHr) && rightCurrent())
                {
                    if (!particleDepthFast)
                        rightHr = SetDepthStencilSurfaceHook.stdcall<HRESULT>(
                            device, TrackedDepthStencil ? RightEyeDepth : nullptr);
                    if (trace)
                        trace->rightDepthHr = rightHr;
                }
                if (SUCCEEDED(rightHr) && rightCurrent())
                {
                    // SetRenderTarget(0) already resets to the full target
                    // viewport. Exact 418CF0 uses that full viewport, so the
                    // explicit setter is unnecessary in the particle storm.
                    if (!particleViewportFast)
                        rightHr = device->SetViewport(&state.viewport);
                    if (trace)
                        trace->rightViewportHr = rightHr;
                }
                if(SUCCEEDED(rightHr)&&rightCurrent()&&
                    !nativeOuter.ApplyClip(device,RightEyeSurface,
                        savedDepth?RightEyeDepth:nullptr,state.viewport))
                    rightHr=E_FAIL;
                if (SUCCEEDED(rightHr) && rightCurrent())
                {
                    rightFailure =
                        OutRunVR::StereoFailureRightDrawFailed;
                    rightHr = rightDraw();
                }
                if (!rightCurrent()) rightHr = E_FAIL;
                if (particleViewportFast || particleDepthFast)
                {
                    // Mirror RestoreRightPassState, but omit only the state
                    // which is already correct by the exact fast-route proof.
                    restoreOk = true;
                    if (!rightCurrent()) restoreOk = false;
                    if (rightCurrent() && savedRt && FAILED(SetRenderTargetHook.stdcall<HRESULT>(
                            device, 0u, savedRt)))
                        restoreOk = false;
                    if (rightCurrent() && !particleDepthFast)
                    {
                        const HRESULT depthHr =
                            SetDepthStencilSurfaceHook
                            ? SetDepthStencilSurfaceHook.stdcall<HRESULT>(
                                device, savedDepth)
                            : device->SetDepthStencilSurface(savedDepth);
                        if (FAILED(depthHr))
                            restoreOk = false;
                    }
                    // Restoring RT0 resets to the full saved target viewport,
                    // which is exactly state.viewport under particleViewportFast.
                    if (rightCurrent() && !particleViewportFast &&
                        FAILED(device->SetViewport(&state.viewport)))
                        restoreOk = false;
                    if (!rightCurrent()) restoreOk = false;
                }
                else
                {
                    restoreOk = RestoreRightPassState(device,
                        savedRt, savedDepth, state.viewport, nullptr, false, rightGeneration,rightFrame);
                }
                if(!rightCurrent()||!nativeOuter.ApplyClip(device,savedRt,savedDepth,state.viewport))
                    restoreOk=false;
            }
            if (trace)
            {
                trace->rightHr = rightHr;
                trace->restoreOk = restoreOk;
            }

            // Only a submitted RIGHT Draw with the original state restored
            // completes a physical stereo pair. The existing failure path
            // still poisons the frame and retains the LEFT HRESULT.
            const bool pairComplete = SUCCEEDED(rightHr) && restoreOk;
            nativeOuter.Complete(pairComplete,device,savedRt,savedDepth,state.viewport);
            if(!rightCurrent())return leftHr;

            if (pairComplete)
            {
                FrameHadDuplicatedDraw = true;
                ++DuplicatedDraws;
                ++R30SafeTwoEyeDraws;
                if (state.worldEffect)
                {
                    ++R30XyzrhwWorldEffectDraws;
                    // Only verified world evidence may mark this Present as
                    // world-stereo ready for host packet publication.
                    if (state.worldEvidenceAuthoritative)
                    {
                        if (FrameStereoPoseSequence == 0)
                        {
                            FrameStereoPoseSequence = state.stereo.poseSequence;
                            FrameStereoMetadata = state.stereo;
                        }
                        else if (FrameStereoPoseSequence != state.stereo.poseSequence)
                        {
                            FrameRightDrawFailed = true;
                            PoisonFrame(OutRunVR::StereoFailurePoseSequenceMismatch);
                        }
                        FrameHadWorldStereo = true;
                        ++WorldStereoDraws;
                        if (!R30FirstXyzrhwWorldLogged)
                        {
                            R30FirstXyzrhwWorldLogged = true;
                            spdlog::info(
                                "VR R30.4 XYZRHW WORLD: verified depth/semantic evidence yielded per-eye projected effect");
                        }
                    }
                    else
                    {
                        ++R30AmbiguousFlatWorldDraws;
                        if (R30AmbiguousFlatWorldDraws == 1)
                            spdlog::info(
                                "VR R30 XYZRHW: untagged flat RHW=1 depth "
                                "effect rendered but cannot seed host WorldStereo");
                    }
                }
                else
                {
                    ++NonWorldDuplicatedDraws;
                    ++R30XyzrhwHudDraws;
                    if (state.hudWorldLockValid)
                        ++R30XyzrhwWorldLockedHudDraws;
                    if (state.screenOverlay2D)
                        ++R50ScreenOverlay2DDraws;
                    if (!R30FirstXyzrhwHudLogged)
                    {
                        R30FirstXyzrhwHudLogged = true;
                        spdlog::info(
                            "VR R50 XYZRHW 2D: generic SpriteNode content uses asymmetric-FOV common-ray affine only; exact SCREEN_HUD may still use the finite recentered world-locked plane");
                    }
                }

            }
            if (FAILED(rightHr))
            {
                FrameRightDrawFailed = true;
                InvalidateRightDepthStencilIfLeftMayWrite(device);
                R9Poison(rightFailure, site, rightHr);
                R30ArmSafeFallback();
            }
            if (!restoreOk)
            {
                InvalidateRightDepthStencilIfLeftMayWrite(device);
                NoteRestoreFailure("R30.2 XYZRHW right-eye draw");
                R30ArmSafeFallback();
            }
            return leftHr;
        }

        HRESULT R30TryXyzrhwPrimitiveUP(
            IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
            UINT primitiveCount, const void* data, UINT stride)
        {
            // Original 0x42A3A0 rival animation is a 28-byte DPUP quad.
            // Sample the LIVE FVF/VS before any XYZRHW admission. This proves
            // whether it uses the historical fixed-function path or reaches
            // the later R33 shader/c64 transaction; no state is changed.
            const auto rivalCommand =
                OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
            const bool exactRival =
                Settings::VRTelemetry &&
                rivalCommand.scope ==
                    OutRunVR::GameSemantic::RenderScope::ProjectedWorldMarker2D &&
                rivalCommand.producer ==
                    OutRunVR::GameSemantic::ProducerToken::RivalMarkerSprani;
            DWORD rivalFvf = 0xFFFFFFFFu;
            bool rivalFvfOk = false;
            bool rivalVsReadOk = false;
            bool rivalVsBound = false;
            const auto rivalCachedVs =
                CurrentVertexShaderIdentity.load(std::memory_order_acquire);
            if (exactRival && device)
            {
                rivalFvfOk = SUCCEEDED(device->GetFVF(&rivalFvf));
                IDirect3DVertexShader9* liveVs = nullptr;
                rivalVsReadOk = SUCCEEDED(device->GetVertexShader(&liveVs));
                rivalVsBound = rivalVsReadOk && liveVs != nullptr;
                if (liveVs)
                    liveVs->Release();
            }

            R30XyzrhwState state{};
            R30XyzrhwPrepareReject rivalPrepareReject =
                R30XyzrhwPrepareReject::None;
            const char* rivalSafeBaseReject = "ADMITTED";
            const bool prepared = R30PrepareXyzrhwState(
                device, state,
                exactRival ? &rivalPrepareReject : nullptr,
                exactRival ? &rivalSafeBaseReject : nullptr);
            if (exactRival)
            {
                static std::atomic<std::uint64_t> rivalPrepare{0};
                const auto hit = rivalPrepare.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if (hit <= 8 || (hit & (hit - 1)) == 0)
                {
                    const char* rejectClass =
                        R30XyzrhwPrepareRejectName(rivalPrepareReject);
                    spdlog::info(
                        "VR RIVAL XYZRHW PREPARE: hits={} prepared={} reject={} safeBase={} stride={} primitives={} fvfOk={} fvf=0x{:08X} posMask=0x{:03X} vsReadOk={} vsBound={} cachedVs=0x{:X} queued={} node={} epoch={}",
                        hit, prepared ? 1 : 0, rejectClass,
                        rivalSafeBaseReject ? rivalSafeBaseReject : "UNKNOWN",
                        stride, primitiveCount,
                        rivalFvfOk ? 1 : 0, static_cast<unsigned>(rivalFvf),
                        static_cast<unsigned>(rivalFvf & D3DFVF_POSITION_MASK),
                        rivalVsReadOk ? 1 : 0, rivalVsBound ? 1 : 0,
                        static_cast<unsigned long long>(rivalCachedVs),
                        rivalCommand.queued ? 1 : 0, rivalCommand.queueNode,
                        rivalCommand.queueEpoch);
                }
            }
            if (!prepared)
                return E_NOTIMPL;
            const UINT vertexCount =
                R30PrimitiveElementCount(type, primitiveCount);
            if (!vertexCount || vertexCount > 262144u)
                return E_NOTIMPL;
            if (!R30ConfigureXyzrhwWorldEffect(
                    device, data, vertexCount, stride, state))
            {
                ++R30XyzrhwFallbacks;
                return E_NOTIMPL;
            }

            R30ScratchLease lease;
            if (!lease)
                return E_NOTIMPL;
            auto& scratch = *lease.buffers;
            if (!R30TransformXyzrhwStereo(
                    data, vertexCount, stride, state,
                    scratch.left, scratch.right))
            {
                ++R30XyzrhwFallbacks;
                return E_NOTIMPL;
            }

            auto leftDraw = [&]() {
                return R30SafeCandidateRaw(device,[&](){return DrawPrimitiveUPHook.stdcall<HRESULT>(
                    device, type, primitiveCount,
                    scratch.left.data(), stride);},
                    {OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::PrimitiveUP,{static_cast<unsigned>(type),primitiveCount,stride}},true);
            };
            auto rightDraw = [&]() {
                return R30SafeCandidateRaw(device,[&](){return DrawPrimitiveUPHook.stdcall<HRESULT>(
                    device, type, primitiveCount,
                    scratch.right.data(), stride);},
                    {OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::PrimitiveUP,{static_cast<unsigned>(type),primitiveCount,stride}},true);
            };
            const auto sourceCommand =
                OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
            const bool exactRivalReceipt =
                Settings::VRTelemetry &&
                sourceCommand.producer ==
                    OutRunVR::GameSemantic::ProducerToken::RivalMarkerSprani &&
                sourceCommand.scope ==
                    OutRunVR::GameSemantic::RenderScope::ProjectedWorldMarker2D;
            const auto visualRoute = R30CaptureVisualRouteTrace();
            R30StereoPassTrace physicalTrace{};
            const HRESULT stereoHr = R30ExecuteXyzrhwStereo(
                device, state, leftDraw, rightDraw,
                "R30.6/DrawPrimitiveUP-XYZRHW",
                (exactRivalReceipt || visualRoute.enabled)
                    ? &physicalTrace : nullptr);
            R30TraceXyzrhwVisualReceipt(
                visualRoute, state, physicalTrace, stereoHr,
                "DPUP", primitiveCount, vertexCount, stride);
            if (exactRivalReceipt)
            {
                static std::atomic<std::uint64_t> rivalXyzReceipts{0};
                const auto hit = rivalXyzReceipts.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if (hit <= 8 || (hit & (hit - 1)) == 0)
                    spdlog::info(
                        "VR RIVAL XYZRHW EYE RECEIPT: hits={} stride={} primitives={} left=0x{:08X} rightTarget=0x{:08X} rightDepth=0x{:08X} rightViewport=0x{:08X} right=0x{:08X} restore={} projected={} worldAuth={} node={} epoch={}",
                        hit, stride, primitiveCount,
                        static_cast<unsigned>(physicalTrace.leftHr),
                        static_cast<unsigned>(physicalTrace.rightTargetHr),
                        static_cast<unsigned>(physicalTrace.rightDepthHr),
                        static_cast<unsigned>(physicalTrace.rightViewportHr),
                        static_cast<unsigned>(physicalTrace.rightHr),
                        physicalTrace.restoreOk ? 1 : 0,
                        state.projectedWorldMarker ? 1 : 0,
                        state.worldEvidenceAuthoritative ? 1 : 0,
                        sourceCommand.queueNode, sourceCommand.queueEpoch);
            }
            return stereoHr;
        }

        HRESULT R30TryXyzrhwIndexedPrimitiveUP(
            IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
            UINT minVertexIndex, UINT numVertices, UINT primitiveCount,
            const void* indexData, D3DFORMAT indexFormat,
            const void* vertexData, UINT stride)
        {
            R30XyzrhwState state{};
            if (!R30PrepareXyzrhwState(device, state))
                return E_NOTIMPL;

            const UINT indexCount =
                R30PrimitiveElementCount(type, primitiveCount);
            if (!indexData || !vertexData || indexCount == 0 ||
                indexCount > OutRunVR::R30IndexedUpBounds::MaxIndices ||
                stride < sizeof(float) * 4 ||
                (indexFormat != D3DFMT_INDEX16 &&
                 indexFormat != D3DFMT_INDEX32))
                return E_NOTIMPL;

            // The D3D9 UP stream is addressed by absolute indices. Restrict
            // stereo scratch data to the exact declared vertex window and
            // reject overflow before reading any source vertex or index.
            UINT declaredEnd = 0;
            if (!OutRunVR::R30IndexedUpBounds::DeclaredWindow(
                    minVertexIndex, numVertices, declaredEnd))
                return E_NOTIMPL;
            const UINT vertexCount = numVertices;
            const std::uint64_t byteOffset =
                static_cast<std::uint64_t>(minVertexIndex) * stride;
            if (byteOffset >
                static_cast<std::uint64_t>(
                    (std::numeric_limits<std::size_t>::max)()))
                return E_NOTIMPL;
            const auto* windowVertexData =
                static_cast<const std::uint8_t*>(vertexData) +
                static_cast<std::size_t>(byteOffset);

            R30ScratchLease lease;
            if (!lease)
                return E_NOTIMPL;
            auto& scratch = *lease.buffers;
            try
            {
                scratch.used.assign(vertexCount, 0);
            }
            catch (...)
            {
                return E_NOTIMPL;
            }
            for (UINT i = 0; i < indexCount; ++i)
            {
                const std::uint32_t raw =
                    indexFormat == D3DFMT_INDEX16
                    ? static_cast<const std::uint16_t*>(indexData)[i]
                    : static_cast<const std::uint32_t*>(indexData)[i];
                std::uint32_t local = 0;
                if (!OutRunVR::R30IndexedUpBounds::LocalIndex(
                        raw, minVertexIndex, declaredEnd, local))
                    return E_NOTIMPL;
                scratch.used[local] = 1;
            }

            if (!R30ConfigureXyzrhwWorldEffect(
                    device, windowVertexData, vertexCount, stride, state,
                    &scratch.used))
            {
                ++R30XyzrhwFallbacks;
                return E_NOTIMPL;
            }

            if (!R30TransformXyzrhwStereo(
                    windowVertexData, vertexCount, stride, state,
                    scratch.left, scratch.right, &scratch.used))
            {
                ++R30XyzrhwFallbacks;
                return E_NOTIMPL;
            }

            const void* drawIndices = indexData;
            UINT drawMinVertex = minVertexIndex;
            if (minVertexIndex != 0)
            {
                // D3D9 sees the compacted source window as vertex zero.
                // Rebase each index once and share it across both eye draws.
                const UINT indexBytes =
                    indexFormat == D3DFMT_INDEX16 ? 2u : 4u;
                try
                {
                    scratch.indexSource.resize(
                        static_cast<std::size_t>(indexCount) * indexBytes);
                }
                catch (...)
                {
                    return E_NOTIMPL;
                }
                for (UINT i = 0; i < indexCount; ++i)
                {
                    const std::uint32_t raw =
                        indexFormat == D3DFMT_INDEX16
                        ? static_cast<const std::uint16_t*>(indexData)[i]
                        : static_cast<const std::uint32_t*>(indexData)[i];
                    const std::uint32_t local = raw - minVertexIndex;
                    if (indexBytes == 2u)
                    {
                        const auto v = static_cast<std::uint16_t>(local);
                        std::memcpy(scratch.indexSource.data() +
                            static_cast<std::size_t>(i) * indexBytes,
                            &v, sizeof(v));
                    }
                    else
                    {
                        std::memcpy(scratch.indexSource.data() +
                            static_cast<std::size_t>(i) * indexBytes,
                            &local, sizeof(local));
                    }
                }
                drawMinVertex = 0;
                drawIndices = scratch.indexSource.data();
            }
            auto leftDraw = [&]() {
                return R30SafeCandidateRaw(device,[&](){return DrawIndexedPrimitiveUPHook.stdcall<HRESULT>(
                    device, type, drawMinVertex, numVertices,
                    primitiveCount, drawIndices, indexFormat,
                    scratch.left.data(), stride);},
                    {OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::IndexedUP,{static_cast<unsigned>(type),drawMinVertex,numVertices,primitiveCount,static_cast<unsigned>(indexFormat),stride}},true,true);
            };
            auto rightDraw = [&]() {
                return R30SafeCandidateRaw(device,[&](){return DrawIndexedPrimitiveUPHook.stdcall<HRESULT>(
                    device, type, drawMinVertex, numVertices,
                    primitiveCount, drawIndices, indexFormat,
                    scratch.right.data(), stride);},
                    {OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::IndexedUP,{static_cast<unsigned>(type),drawMinVertex,numVertices,primitiveCount,static_cast<unsigned>(indexFormat),stride}},true,true);
            };
            const auto visualRoute = R30CaptureVisualRouteTrace();
            R30StereoPassTrace physicalTrace{};
            const HRESULT stereoHr = R30ExecuteXyzrhwStereo(
                device, state, leftDraw, rightDraw,
                "R30.6/DrawIndexedPrimitiveUP-XYZRHW",
                visualRoute.enabled ? &physicalTrace : nullptr);
            R30TraceXyzrhwVisualReceipt(
                visualRoute, state, physicalTrace, stereoHr,
                "DIPUP", primitiveCount, vertexCount, stride);
            return stereoHr;
        }


        HRESULT R30TryXyzrhwPrimitiveVB(
            IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
            UINT startVertex, UINT primitiveCount)
        {
            R30XyzrhwState state{};
            if (!R30PrepareXyzrhwState(device, state))
                return E_NOTIMPL;

            const UINT vertexCount =
                R30PrimitiveElementCount(type, primitiveCount);
            if (!vertexCount || vertexCount > 262144u)
                return E_NOTIMPL;

            IDirect3DVertexBuffer9* vb = nullptr;
            UINT streamOffset = 0;
            UINT stride = 0;
            if (FAILED(device->GetStreamSource(
                    0, &vb, &streamOffset, &stride)) ||
                !vb || stride < sizeof(float) * 4)
            {
                if (vb) vb->Release();
                return E_NOTIMPL;
            }

            R30EnsureVertexBufferHooks(vb);
            const bool wasArmed = R30BufferShadowCaptureArmed.exchange(
                true, std::memory_order_acq_rel);
            R30EnsureVertexShadow(vb);
            if (!wasArmed && !R30FirstShadowArmLogged)
            {
                R30FirstShadowArmLogged = true;
                spdlog::info(
                    "VR R30 BUFFER SHADOW: lazy capture armed only after a real XYZRHW VB draw; ordinary world buffers no longer pay per-Lock shadow memcpy cost");
            }

            D3DVERTEXBUFFER_DESC desc{};
            const std::uint64_t firstByte =
                static_cast<std::uint64_t>(streamOffset) +
                static_cast<std::uint64_t>(startVertex) * stride;
            const std::uint64_t byteCount =
                static_cast<std::uint64_t>(vertexCount) * stride;
            if (FAILED(vb->GetDesc(&desc)) || firstByte > desc.Size ||
                byteCount > desc.Size - firstByte ||
                firstByte > UINT_MAX || byteCount > UINT_MAX)
            {
                vb->Release();
                return E_NOTIMPL;
            }

            R30ScratchLease lease;
            if (!lease)
            {
                vb->Release();
                return E_NOTIMPL;
            }
            auto& scratch = *lease.buffers;
            if (!R30CopyVertexShadow(vb,
                    static_cast<UINT>(firstByte),
                    static_cast<UINT>(byteCount), scratch.source))
            {
                vb->Release();
                ++R30XyzrhwFallbacks;
                return E_NOTIMPL;
            }

            if (!R30ConfigureXyzrhwWorldEffect(
                    device, scratch.source.data(), vertexCount,
                    stride, state) ||
                !R30TransformXyzrhwStereo(
                    scratch.source.data(), vertexCount, stride, state,
                    scratch.left, scratch.right))
            {
                vb->Release();
                ++R30XyzrhwFallbacks;
                return E_NOTIMPL;
            }

            auto leftDraw = [&]() {
                return R30SafeCandidateRaw(device,[&](){return DrawPrimitiveUPHook.stdcall<HRESULT>(
                    device, type, primitiveCount,
                    scratch.left.data(), stride);},
                    {OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::PrimitiveUP,{static_cast<unsigned>(type),primitiveCount,stride}},true);
            };
            auto rightDraw = [&]() {
                return R30SafeCandidateRaw(device,[&](){return DrawPrimitiveUPHook.stdcall<HRESULT>(
                    device, type, primitiveCount,
                    scratch.right.data(), stride);},
                    {OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::PrimitiveUP,{static_cast<unsigned>(type),primitiveCount,stride}},true);
            };
            const auto visualRoute = R30CaptureVisualRouteTrace();
            R30StereoPassTrace physicalTrace{};
            R7NativeOuterRasterScope streamOuter;
            const HRESULT hr = R30ExecuteXyzrhwStereo(
                device, state, leftDraw, rightDraw,
                "R30.6/DrawPrimitiveVB-ShadowXYZRHW",
                visualRoute.enabled ? &physicalTrace : nullptr);
            R30TraceXyzrhwVisualReceipt(
                visualRoute, state, physicalTrace, hr,
                "DP", primitiveCount, vertexCount, stride);

            bool streamRestored=false;
            {
                InternalPassScope guard;
                streamRestored=SUCCEEDED(device->SetStreamSource(0,vb,streamOffset,stride));
                if (!streamRestored)
                {
                    NoteRestoreFailure("R30.6 VB stream restore");
                    R30ArmSafeFallback();
                }
            }
            const auto restoreSerial=R7AuxiliaryContentSerial;
            if(streamOuter.Active()&&streamRestored&&streamOuter.Current()){
                IDirect3DVertexBuffer9* actual=nullptr;UINT offset=0,actualStride=0;
                streamRestored=SUCCEEDED(device->GetStreamSource(0,&actual,&offset,&actualStride))&&
                    streamOuter.ReadbackCurrent(restoreSerial)&&actual==vb&&offset==streamOffset&&actualStride==stride;
                ReleaseCom(actual);
            }
            vb->Release();
            streamOuter.Complete(SUCCEEDED(hr)&&streamRestored&&streamOuter.ReadbackCurrent(restoreSerial));
            return hr;
        }

        HRESULT R30TryXyzrhwIndexedPrimitiveVB(
            IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
            INT baseVertexIndex, UINT minVertexIndex, UINT numVertices,
            UINT startIndex, UINT primitiveCount)
        {
            R30XyzrhwState state{};
            if (!R30PrepareXyzrhwState(device, state))
                return E_NOTIMPL;

            const UINT indexCount =
                R30PrimitiveElementCount(type, primitiveCount);
            if (!indexCount || !numVertices || indexCount > 524288u)
                return E_NOTIMPL;

            IDirect3DVertexBuffer9* vb = nullptr;
            IDirect3DIndexBuffer9* ib = nullptr;
            UINT streamOffset = 0;
            UINT stride = 0;
            if (FAILED(device->GetStreamSource(
                    0, &vb, &streamOffset, &stride)) ||
                !vb || stride < sizeof(float) * 4 ||
                FAILED(device->GetIndices(&ib)) || !ib)
            {
                if (ib) ib->Release();
                if (vb) vb->Release();
                return E_NOTIMPL;
            }

            R30EnsureVertexBufferHooks(vb);
            R30EnsureIndexBufferHooks(ib);
            const bool wasArmed = R30BufferShadowCaptureArmed.exchange(
                true, std::memory_order_acq_rel);
            R30EnsureVertexShadow(vb);
            R30EnsureIndexShadow(ib);
            if (!wasArmed && !R30FirstShadowArmLogged)
            {
                R30FirstShadowArmLogged = true;
                spdlog::info(
                    "VR R30 BUFFER SHADOW: lazy capture armed only after a real XYZRHW VB/IB draw; ordinary world buffers no longer pay per-Lock shadow memcpy cost");
            }

            D3DINDEXBUFFER_DESC ibDesc{};
            if (FAILED(ib->GetDesc(&ibDesc)) ||
                (ibDesc.Format != D3DFMT_INDEX16 &&
                 ibDesc.Format != D3DFMT_INDEX32))
            {
                ib->Release();
                vb->Release();
                return E_NOTIMPL;
            }
            const UINT indexSize =
                ibDesc.Format == D3DFMT_INDEX16 ? 2u : 4u;
            const std::uint64_t firstIndexByte =
                static_cast<std::uint64_t>(startIndex) * indexSize;
            const std::uint64_t indexBytes =
                static_cast<std::uint64_t>(indexCount) * indexSize;
            if (firstIndexByte > ibDesc.Size ||
                indexBytes > ibDesc.Size - firstIndexByte ||
                firstIndexByte > UINT_MAX || indexBytes > UINT_MAX)
            {
                ib->Release();
                vb->Release();
                return E_NOTIMPL;
            }

            R30ScratchLease lease;
            if (!lease)
            {
                ib->Release();
                vb->Release();
                return E_NOTIMPL;
            }
            auto& scratch = *lease.buffers;
            if (!R30CopyIndexShadow(ib,
                    static_cast<UINT>(firstIndexByte),
                    static_cast<UINT>(indexBytes), scratch.indexSource))
            {
                ib->Release();
                vb->Release();
                ++R30XyzrhwFallbacks;
                return E_NOTIMPL;
            }

            try
            {
                scratch.physical.resize(indexCount);
            }
            catch (...)
            {
                ib->Release();
                vb->Release();
                return E_NOTIMPL;
            }

            std::int64_t minPhysical = INT64_MAX;
            std::int64_t maxPhysical = INT64_MIN;
            for (UINT i = 0; i < indexCount; ++i)
            {
                const std::uint32_t raw =
                    ibDesc.Format == D3DFMT_INDEX16
                    ? static_cast<const std::uint16_t*>(
                        static_cast<const void*>(scratch.indexSource.data()))[i]
                    : static_cast<const std::uint32_t*>(
                        static_cast<const void*>(scratch.indexSource.data()))[i];
                const std::int64_t p =
                    static_cast<std::int64_t>(baseVertexIndex) + raw;
                if (p < 0 || p > UINT_MAX)
                {
                    ib->Release();
                    vb->Release();
                    return E_NOTIMPL;
                }
                scratch.physical[i] = static_cast<std::uint32_t>(p);
                minPhysical = std::min(minPhysical, p);
                maxPhysical = std::max(maxPhysical, p);
            }

            if (minPhysical == INT64_MAX || maxPhysical < minPhysical)
            {
                ib->Release();
                vb->Release();
                return E_NOTIMPL;
            }

            const std::uint64_t vertexCount64 =
                static_cast<std::uint64_t>(maxPhysical - minPhysical) + 1u;
            if (!vertexCount64 || vertexCount64 > 262144u)
            {
                ib->Release();
                vb->Release();
                return E_NOTIMPL;
            }
            const UINT vertexCount = static_cast<UINT>(vertexCount64);

            D3DVERTEXBUFFER_DESC vbDesc{};
            const std::uint64_t firstVertexByte =
                static_cast<std::uint64_t>(streamOffset) +
                static_cast<std::uint64_t>(minPhysical) * stride;
            const std::uint64_t vertexBytes =
                static_cast<std::uint64_t>(vertexCount) * stride;
            if (FAILED(vb->GetDesc(&vbDesc)) ||
                firstVertexByte > vbDesc.Size ||
                vertexBytes > vbDesc.Size - firstVertexByte ||
                firstVertexByte > UINT_MAX || vertexBytes > UINT_MAX)
            {
                ib->Release();
                vb->Release();
                return E_NOTIMPL;
            }

            if (!R30CopyVertexShadow(vb,
                    static_cast<UINT>(firstVertexByte),
                    static_cast<UINT>(vertexBytes), scratch.source))
            {
                ib->Release();
                vb->Release();
                ++R30XyzrhwFallbacks;
                return E_NOTIMPL;
            }

            try
            {
                scratch.used.assign(vertexCount, 0);
            }
            catch (...)
            {
                ib->Release();
                vb->Release();
                return E_NOTIMPL;
            }
            for (UINT i = 0; i < indexCount; ++i)
            {
                const std::uint64_t local =
                    scratch.physical[i] -
                    static_cast<std::uint64_t>(minPhysical);
                if (local >= vertexCount)
                {
                    ib->Release();
                    vb->Release();
                    return E_NOTIMPL;
                }
                scratch.used[static_cast<std::size_t>(local)] = 1;
            }

            if (!R30ConfigureXyzrhwWorldEffect(
                    device, scratch.source.data(), vertexCount,
                    stride, state, &scratch.used) ||
                !R30TransformXyzrhwStereo(
                    scratch.source.data(), vertexCount, stride, state,
                    scratch.left, scratch.right, &scratch.used))
            {
                ib->Release();
                vb->Release();
                ++R30XyzrhwFallbacks;
                return E_NOTIMPL;
            }

            const void* rebased = nullptr;
            if (ibDesc.Format == D3DFMT_INDEX16)
            {
                try { scratch.indices16.resize(indexCount); }
                catch (...) {
                    ib->Release();
                    vb->Release();
                    return E_NOTIMPL;
                }
                for (UINT i = 0; i < indexCount; ++i)
                {
                    const std::uint64_t v =
                        scratch.physical[i] -
                        static_cast<std::uint64_t>(minPhysical);
                    if (v > 0xFFFFu)
                    {
                        ib->Release();
                        vb->Release();
                        return E_NOTIMPL;
                    }
                    scratch.indices16[i] = static_cast<std::uint16_t>(v);
                }
                rebased = scratch.indices16.data();
            }
            else
            {
                try { scratch.indices32.resize(indexCount); }
                catch (...) {
                    ib->Release();
                    vb->Release();
                    return E_NOTIMPL;
                }
                for (UINT i = 0; i < indexCount; ++i)
                    scratch.indices32[i] =
                        scratch.physical[i] -
                        static_cast<std::uint32_t>(minPhysical);
                rebased = scratch.indices32.data();
            }

            auto leftDraw = [&]() {
                return R30SafeCandidateRaw(device,[&](){return DrawIndexedPrimitiveUPHook.stdcall<HRESULT>(
                    device, type, 0u, vertexCount, primitiveCount,
                    rebased, ibDesc.Format, scratch.left.data(), stride);},
                    {OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::IndexedUP,{static_cast<unsigned>(type),0u,vertexCount,primitiveCount,static_cast<unsigned>(ibDesc.Format),stride}},true,true);
            };
            auto rightDraw = [&]() {
                return R30SafeCandidateRaw(device,[&](){return DrawIndexedPrimitiveUPHook.stdcall<HRESULT>(
                    device, type, 0u, vertexCount, primitiveCount,
                    rebased, ibDesc.Format, scratch.right.data(), stride);},
                    {OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::IndexedUP,{static_cast<unsigned>(type),0u,vertexCount,primitiveCount,static_cast<unsigned>(ibDesc.Format),stride}},true,true);
            };
            const auto visualRoute = R30CaptureVisualRouteTrace();
            R30StereoPassTrace physicalTrace{};
            R7NativeOuterRasterScope streamOuter;
            const HRESULT hr = R30ExecuteXyzrhwStereo(
                device, state, leftDraw, rightDraw,
                "R30.6/DrawIndexedPrimitiveVB-ShadowXYZRHW",
                visualRoute.enabled ? &physicalTrace : nullptr);
            R30TraceXyzrhwVisualReceipt(
                visualRoute, state, physicalTrace, hr,
                "DIP", primitiveCount, vertexCount, stride);

            bool streamRestored=false;
            {
                InternalPassScope guard;
                streamRestored=SUCCEEDED(device->SetStreamSource(0,vb,streamOffset,stride));
                streamRestored=SUCCEEDED(device->SetIndices(ib))&&streamRestored;
                if (!streamRestored)
                {
                    NoteRestoreFailure("R30.6 VB/IB restore");
                    R30ArmSafeFallback();
                }
            }
            const auto restoreSerial=R7AuxiliaryContentSerial;
            if(streamOuter.Active()&&streamRestored&&streamOuter.Current()){
                IDirect3DVertexBuffer9* actual=nullptr;IDirect3DIndexBuffer9* actualIndices=nullptr;
                UINT offset=0,actualStride=0;
                streamRestored=SUCCEEDED(device->GetStreamSource(0,&actual,&offset,&actualStride))&&
                    streamOuter.ReadbackCurrent(restoreSerial)&&actual==vb&&offset==streamOffset&&actualStride==stride&&
                    SUCCEEDED(device->GetIndices(&actualIndices))&&streamOuter.ReadbackCurrent(restoreSerial)&&actualIndices==ib;
                ReleaseCom(actualIndices);ReleaseCom(actual);
            }
            ib->Release();
            vb->Release();
            streamOuter.Complete(SUCCEEDED(hr)&&streamRestored&&streamOuter.ReadbackCurrent(restoreSerial));
            return hr;
        }

        bool R30GetExactInlineProjectedLensRawWvp(
            float out[16], bool& sourceCameraSynced) noexcept
        {
            using namespace OutRunVR::GameSemantic;
            sourceCameraSynced = false;
            if (!out || QueueRenderActive() ||
                EffectiveScope() != RenderScope::ProjectedScreenEffect2D)
                return false;

            const auto& call = CurrentLensOriginalCall;
            const auto& pmt = OutRunVR::ProjectedLens::CurrentInlinePmt;
            OutRunVR::ProjectedLens::RawWvpStamp raw{};
            if (!OutRunVRRenderer::GetLastProjectedLensRawWvp(out, raw))
                return false;

            std::uintptr_t currentShader = 0;
            std::uint64_t currentShaderEpoch = 0;
            if (!GetCurrentShaderEpoch(currentShader, currentShaderEpoch))
                return false;
            const std::uint64_t currentDraw = TopLevelDrawSerial() + 1u;
            const bool owned = OutRunVR::ProjectedLens::OwnsRawWvp(
                raw, pmt,
                call.sourceSerial, call.lastC993Sequence,
                call.objectId, call.callsite,
                OutRunVRRenderer::GetCurrentLatchedPoseEpoch(),
                currentDraw, currentShader, currentShaderEpoch);
            if (!owned)
                return false;

            sourceCameraSynced = raw.cameraSynced;
            if (Settings::VRTelemetry)
            {
                static std::atomic<std::uint64_t> recoveries{0};
                const auto hit = recoveries.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if (hit <= 32 || (hit & (hit - 1)) == 0)
                    spdlog::info(
                        "VR LENS EXACT PROJECTED RAW WVP: hit={} draw={} "
                        "sourceSerial={} sequence={} object=0x{:06X} "
                        "writtenDraw={} poseEpoch={} shader=0x{:X} "
                        "shaderEpoch={} cameraSynced={} "
                        "authority=SAME_SOURCE_INLINE_PMT_NATIVE_C64",
                        hit, currentDraw, call.sourceSerial,
                        call.lastC993Sequence, call.objectId,
                        raw.writtenDraw, raw.poseEpoch, raw.shader,
                        raw.shaderEpoch, sourceCameraSynced ? 1 : 0);
            }
            return true;
        }

        bool R30GetExact570002LiveWvp(
            IDirect3DDevice9* device, float out[16],
            bool& sourceCameraSynced) noexcept
        {
            using namespace OutRunVR::GameSemantic;
            sourceCameraSynced = false;
            if (!device || !out || QueueRenderActive() ||
                EffectiveScope() != RenderScope::ProjectedScreenEffect2D)
                return false;

            const auto& call = CurrentLensOriginalCall;
            const auto& flush = OutRunVR::ProjectedLens::CurrentInlineFlush;
            const auto& pmt = OutRunVR::ProjectedLens::CurrentInlinePmt;
            // HMD log 20261031-215308: 0x570002 reaches this exact C993
            // inline PMT without ANY game c64 callback, whereas 0x570006
            // publishes c64 normally. The D3D9 state machine therefore keeps
            // the source matrix already bound by the original game. Admit
            // this read only while all exact synchronous owners agree.
            if (call.objectId != 0x570002u || call.callsite != 1u ||
                call.sourceSerial == 0 || call.lastC993Sequence == 0 ||
                !flush.valid || flush.objectId != 0x570002u ||
                flush.sourceSerial != call.sourceSerial ||
                flush.sequence != call.lastC993Sequence ||
                !pmt.valid || pmt.objectId != 0x570002u ||
                pmt.sourceSerial != call.sourceSerial ||
                pmt.sequence != call.lastC993Sequence ||
                pmt.pass != 1u || pmt.object == 0 ||
                pmt.node == 0 || pmt.mesh == 0)
                return false;

            std::uintptr_t currentShader = 0;
            std::uint64_t currentShaderEpoch = 0;
            if (!GetCurrentShaderEpoch(currentShader, currentShaderEpoch) ||
                currentShader == 0 || currentShaderEpoch == 0)
                return false;

            IDirect3DVertexShader9* liveVs = nullptr;
            const HRESULT vsHr = device->GetVertexShader(&liveVs);
            const auto liveShader =
                reinterpret_cast<std::uintptr_t>(liveVs);
            if (liveVs)
                liveVs->Release();
            if (FAILED(vsHr) || liveShader == 0 ||
                liveShader != currentShader)
                return false;

            if (FAILED(device->GetVertexShaderConstantF(
                    OutRunWvpRegister, out, OutRunWvpRegisterCount)))
                return false;
            for (float* value = out; value != out + 16; ++value)
                if (!std::isfinite(*value))
                    return false;

            sourceCameraSynced =
                OutRunVRRenderer::IsCullingCameraSyncedNow();
            if (Settings::VRTelemetry)
            {
                static std::atomic<std::uint64_t> liveHits{0};
                const auto hit = liveHits.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if (hit <= 32 || (hit & (hit - 1)) == 0)
                    spdlog::info(
                        "VR LENS EXACT 570002 LIVE C64: hit={} draw={} "
                        "sourceSerial={} sequence={} object=0x{:06X} "
                        "flushSerial={} pmtObject=0x{:X} pmtNode=0x{:X} "
                        "pmtMesh=0x{:X} shader=0x{:X} shaderEpoch={} "
                        "cameraSynced={} "
                        "authority=EXACT_C993_INLINE_FLUSH_PMT_PRE_EYE",
                        hit, TopLevelDrawSerial() + 1u,
                        call.sourceSerial, call.lastC993Sequence,
                        call.objectId, flush.sourceSerial,
                        pmt.object, pmt.node, pmt.mesh,
                        currentShader, currentShaderEpoch,
                        sourceCameraSynced ? 1 : 0);
            }
            return true;
        }

        bool R30GetExactOpaqueAxisLensLiveWvp(
            IDirect3DDevice9* device, float out[16],
            bool& sourceCameraSynced) noexcept
        {
            using namespace OutRunVR::GameSemantic;
            sourceCameraSynced = false;
            if (!device || !out || !ExactProjectedLensAxisPmtActive())
                return false;

            const auto scope = EffectiveScope();
            if (scope != RenderScope::SceneEffect &&
                scope != RenderScope::ProjectedScreenEffect2D)
                return false;

            const auto& pmt = CurrentLensAxisOpaquePmt;
            if (!pmt.valid || !IsProjectedLensPmtObject(pmt.objectId))
                return false;

            // 405890 has already loaded this exact entry's matrix through
            // world_411060 before calling 404700. This wrapper is still on the
            // stack at the physical D3D9 Draw, so c64 is the current entry's
            // native matrix. Do not require the renderer's cached shader epoch:
            // the original 404700 material path is allowed to rebind its VS.
            IDirect3DVertexShader9* liveVs = nullptr;
            const HRESULT vsHr = device->GetVertexShader(&liveVs);
            const auto liveShader =
                reinterpret_cast<std::uintptr_t>(liveVs);
            if (liveVs)
                liveVs->Release();
            if (FAILED(vsHr) || liveShader == 0)
                return false;

            if (FAILED(device->GetVertexShaderConstantF(
                    OutRunWvpRegister, out, OutRunWvpRegisterCount)))
                return false;
            for (float* value = out; value != out + 16; ++value)
                if (!std::isfinite(*value))
                    return false;

            sourceCameraSynced =
                OutRunVRRenderer::IsCullingCameraSyncedNow();
            if (Settings::VRTelemetry)
            {
                static std::atomic<std::uint64_t> liveHits{0};
                const auto hit = liveHits.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if (hit <= 96 || (hit & (hit - 1)) == 0)
                    spdlog::info(
                        "VR LENS EXACT PMT NATIVE C64: hit={} draw={} "
                        "sourceSerial={} sequence={} objectId=0x{:06X} "
                        "pass={} entry=0x{:X} object=0x{:X} node=0x{:X} "
                        "mesh=0x{:X} shader=0x{:X} cameraSynced={} "
                        "authority=EXACT_405890_PMT_NATIVE_C64_PRE_EYE",
                        hit, TopLevelDrawSerial() + 1u,
                        pmt.sourceSerial, pmt.sequence, pmt.objectId, pmt.pass,
                        pmt.entry, pmt.object, pmt.node, pmt.mesh,
                        liveShader, sourceCameraSynced ? 1 : 0);
            }
            return true;
        }

        bool R30BuildScreenSpaceEyeConstants(
            IDirect3DDevice9* device,
            const OutRunVRRenderer::LatchedStereoFrame& stereo,
            R30ScreenSpaceKind screenKind,
            float original[16], float eyeConstants[2][16],
            float eyeScale[2], float eyeOffset[2]) noexcept
        {
            if (!device)
                return false;
            bool exactProjectedLensRaw = false;
            bool exactProjectedLensPmtRaw = false;
            bool exactProjectedLensCameraSynced = false;
            if (CurrentVertexShaderIdentity.load(
                    std::memory_order_acquire) == 0)
            {
                // Diagnostics only: R13 can intentionally mask the tracked
                // shader during a fragile effect. A live VS by itself is
                // never permission to borrow a shader/c64 epoch or reroute
                // an exact result/rival draw. Keep the established fallback
                // until live runtime evidence proves a stale-negative cache.
                const auto command =
                    OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
                const bool exactRival =
                    Settings::VRTelemetry &&
                    command.scope ==
                        OutRunVR::GameSemantic::RenderScope::ProjectedWorldMarker2D &&
                    command.producer ==
                        OutRunVR::GameSemantic::ProducerToken::RivalMarkerSprani &&
                    command.queued && command.queueNode &&
                    command.queueEpoch != 0 &&
                    OutRunVR::GameSemantic::CurrentProjectedMarker() != nullptr;
                if (Settings::VRTelemetry &&
                    (R30IsExactResultHudDraw() || exactRival))
                {
                    static std::atomic<std::uint64_t> cacheZeroHits{ 0 };
                    const auto n = cacheZeroHits.fetch_add(
                        1, std::memory_order_relaxed) + 1;
                    if (n <= 16 || (n & (n - 1)) == 0)
                    {
                        IDirect3DVertexShader9* liveVs = nullptr;
                        const HRESULT vsHr =
                            device->GetVertexShader(&liveVs);
                        if (exactRival)
                        {
                            spdlog::info(
                                "VR RIVAL R30 SHADER CACHE ZERO: decision=FALLBACK cachedVS=0 liveVS={} vsHr=0x{:08X} queued={} node={} epoch={} poseSeq={} drawSerial={} hits={}",
                                static_cast<const void*>(liveVs),
                                static_cast<unsigned>(vsHr),
                                command.queued, command.queueNode,
                                command.queueEpoch, stereo.poseSequence,
                                TopLevelDrawSerial() + 1u, n);
                        }
                        else
                        {
                            spdlog::info(
                                "VR R26 RESULT_HUD_SHADER_GATE: decision=FALLBACK_CACHE_ZERO cachedVS=0 liveVS={} vsHr=0x{:08X} producer={} queued={} node={} epoch={} poseSeq={} drawSerial={} hits={}",
                                static_cast<const void*>(liveVs),
                                static_cast<unsigned>(vsHr),
                                OutRunVR::GameSemantic::Name(command.producer),
                                command.queued, command.queueNode,
                                command.queueEpoch, stereo.poseSequence,
                                TopLevelDrawSerial() + 1u, n);
                        }
                        if (liveVs)
                            liveVs->Release();
                    }
                }
                return false;
            }

            if (screenKind == R30ScreenSpaceKind::PerspectiveHud ||
                screenKind == R30ScreenSpaceKind::Hud2D ||
                screenKind == R30ScreenSpaceKind::WorldBillboard ||
                screenKind == R30ScreenSpaceKind::ProjectedWorldMarker2D ||
                screenKind == R30ScreenSpaceKind::ProjectedScreenEffect2D ||
                screenKind == R30ScreenSpaceKind::ScreenOverlay2D)
            {
                // R44: glyph/billboard batches commonly reuse one game c64 for
                // several consecutive draws. Use the original game upload, not
                // a live register that may already contain our head correction.
                // Central lens must never rebuild WorldView from live c64
                // left behind by an earlier eye or a different alpha object.
                const bool exactCentre =
                    screenKind == R30ScreenSpaceKind::WorldBillboard &&
                    OutRunVR::GameSemantic::CurrentRenderProducerToken() ==
                        OutRunVR::GameSemantic::ProducerToken::LensFlareCentre;
                if (exactCentre)
                {
                    if (!R30GetExactLensCentreRawWvp(original))
                        return false;
                }
                else if (screenKind ==
                    R30ScreenSpaceKind::ProjectedScreenEffect2D)
                {
                    // Exact CABE is screen-projected by the game before this
                    // draw. Preserve only an original game WVP with bounded
                    // exact SceneEffect/CABE provenance; never borrow the live
                    // c64 after a previous eye has injected head correction.
                    exactProjectedLensPmtRaw =
                        R30GetExactOpaqueAxisLensLiveWvp(
                            device, original,
                            exactProjectedLensCameraSynced);
                    exactProjectedLensRaw = exactProjectedLensPmtRaw;
                    if (!exactProjectedLensRaw)
                        exactProjectedLensRaw =
                            R30GetExactInlineProjectedLensRawWvp(
                                original, exactProjectedLensCameraSynced);
                    // 0x570002 has no game c64 callback in the failing Quest
                    // trace. Its exact C993 inline flush + exact PMT are still
                    // live here, before R30 writes either eye. Read the D3D9
                    // source c64 only under that exact owner; 0x570006 keeps
                    // the normal cached native-upload path above.
                    if (!exactProjectedLensRaw)
                        exactProjectedLensRaw =
                            R30GetExact570002LiveWvp(
                                device, original,
                                exactProjectedLensCameraSynced);
                    if (!exactProjectedLensRaw &&
                        !R44GetOwnedRawOverlayWvp(original) &&
                        !R30GetExtendedRawWvpForExactSceneEffect(original))
                        return false;
                }
                else if (!R44GetOwnedRawOverlayWvp(original))
                {
                    if (screenKind == R30ScreenSpaceKind::PerspectiveHud)
                    {
                        // The queued +TIME/goal/result/6th text is explicitly
                        // ScreenHud. With a stale 12-draw owner, the *live* GPU
                        // c64 may contain the renderer's head-injected world
                        // WVP. Applying the HUD inverse on that again produces
                        // eye mismatch or head-following double correction.
                        // Accept only the last original game upload with the
                        // same shader epoch and a bounded draw age. Never use
                        // a live potentially already-injected c64 for HUD.
                        // A flat exact SceneEffect/lens also classifies as
                        // PerspectiveHud, but is not a game text ScreenHud.
                        // Recover the matching original matrix for *either*
                        // exact owner, never a possibly injected live c64.
                        if (!R30GetExtendedRawWvpForExactHud(original) &&
                            !R30GetExtendedRawWvpForExactSceneEffect(original))
                        {
                            ++R30ExactHudRawWvpMiss;
                            R30TraceGoalOriginalC64Status(false);
                            return false;
                        }
                        ++R30ExactHudExtendedRawWvp;
                        R30TraceGoalOriginalC64Status(true);
                    }
                    else if (screenKind == R30ScreenSpaceKind::Hud2D)
                    {
                        // Exact orthographic HUD must not recycle live GPU c64
                        // after a prior draw applied head/eye correction.
                        // Recover the original same-shader game upload only.
                        if (!R30GetExtendedRawWvpForExactHud(original))
                        {
                            ++R30ExactHudRawWvpMiss;
                            R30TraceGoalOriginalC64Status(false);
                            return false;
                        }
                        ++R30ExactHudExtendedRawWvp;
                        R30TraceGoalOriginalC64Status(true);
                    }
                    else if (R30ExactSceneEffectScope())
                    {
                        // Spatial exact lens effect keeps its original game
                        // world WVP rather than rereading injected GPU c64.
                        if (!R30GetExtendedRawWvpForExactSceneEffect(original))
                            return false;
                    }
                    else if (screenKind == R30ScreenSpaceKind::ScreenOverlay2D)
                    {
                        // Never apply the HUD plane to head-injected live
                        // c64 for an unproven queued 2D sprite.
                        if (!R30GetRecentRawWvpForQueueSprite(original))
                            return false;
                    }
                    else if (screenKind ==
                        R30ScreenSpaceKind::ProjectedWorldMarker2D)
                    {
                        // The same vehicle anchor cannot be reprojected using
                        // a live head-injected GPU c64 after its original
                        // upload expires. Either prove the raw same-shader
                        // game c64, or let the outer renderer reject this
                        // candidate; never apply the headset transform twice.
                        if (!R30GetRecentRawWvpForQueueSprite(original))
                            return false;
                    }
                    else
                    {
                        // True WorldBillboard / rival retains its established
                        // verified-world ownership and safe fallback path.
                        if (FAILED(device->GetVertexShaderConstantF(
                                OutRunWvpRegister, original,
                                OutRunWvpRegisterCount)))
                            return false;
                    }
                }
            }
            else if (FAILED(device->GetVertexShaderConstantF(
                    OutRunWvpRegister, original, OutRunWvpRegisterCount)))
            {
                return false;
            }
            if (!R30BuildEyeAffine(stereo, eyeScale, eyeOffset))
                return false;

            D3DMATRIX uploadedT{};
            std::memcpy(&uploadedT, original, sizeof(uploadedT));
            const D3DMATRIX stockWvp = TransposeMatrix(uploadedT);
            if (!MatrixFinite(stockWvp))
                return false;

            // The split-render build keeps game/UI authoring at 1920x1080
            // while the device viewport/backbuffer follows the XR eye extent.
            // Some stock orthographic c64 uploads are therefore still built
            // against the physical target (2/Wp,-2/Hp), which maps logical UI
            // into the upper-left. Normalize only explicit screen UI, never
            // world/lens/rival geometry, and preserve the HMD-confirmed +TIME
            // route until separate evidence says otherwise.
            D3DMATRIX logicalUiWvp = stockWvp;
            const auto uiCommand =
                OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
            const bool logicalUiRoute =
                Settings::VRHud1080pReference.get() &&
                OutRunVR::GameSemantic::UsesLogicalUiCanvas(
                    uiCommand.scope) &&
                (screenKind == R30ScreenSpaceKind::Hud2D ||
                 screenKind == R30ScreenSpaceKind::PerspectiveHud ||
                 screenKind == R30ScreenSpaceKind::ScreenOverlay2D ||
                 screenKind == R30ScreenSpaceKind::ProjectedWorldMarker2D);
            bool logicalUiRemapped = false;
            if (logicalUiRoute && BackBufferDesc.Width &&
                BackBufferDesc.Height)
            {
                const float expectedX =
                    2.0f / static_cast<float>(BackBufferDesc.Width);
                const float expectedY =
                    2.0f / static_cast<float>(BackBufferDesc.Height);
                const bool physicalPixelOrtho =
                    std::fabs(std::fabs(stockWvp._11) - expectedX) <=
                        std::max(1.0e-7f, expectedX * 0.12f) &&
                    std::fabs(std::fabs(stockWvp._22) - expectedY) <=
                        std::max(1.0e-7f, expectedY * 0.12f) &&
                    std::fabs(stockWvp._34) <= 1.0e-4f &&
                    std::fabs(stockWvp._44 - 1.0f) <= 1.0e-3f;
                if (physicalPixelOrtho)
                {
                    const float sx =
                        static_cast<float>(BackBufferDesc.Width) /
                        static_cast<float>(OutRunVRHud1080p::ReferenceWidth);
                    const float sy =
                        static_cast<float>(BackBufferDesc.Height) /
                        static_cast<float>(OutRunVRHud1080p::ReferenceHeight);
                    D3DMATRIX logicalRemap = IdentityMatrix();
                    logicalRemap._11 = sx;
                    logicalRemap._22 = sy;
                    logicalRemap._41 = sx - 1.0f;
                    logicalRemap._42 = 1.0f - sy;
                    logicalUiWvp =
                        MultiplyMatrix(stockWvp, logicalRemap);
                    logicalUiRemapped = MatrixFinite(logicalUiWvp);
                    if (!logicalUiRemapped)
                        logicalUiWvp = stockWvp;
                    if (logicalUiRemapped && Settings::VRTelemetry)
                    {
                        static std::atomic<std::uint64_t> shaderCanvasHits{0};
                        const auto hit = shaderCanvasHits.fetch_add(
                            1, std::memory_order_relaxed) + 1;
                        if (hit <= 64 || (hit & (hit - 1)) == 0)
                            spdlog::info(
                                "VR TRACE UI LOGICAL CANVAS: route=SHADER hit={} "
                                "producer={} source={}x{} physical={}x{} remap={:.9g},{:.9g}",
                                hit,
                                OutRunVR::GameSemantic::Name(uiCommand.producer),
                                OutRunVRHud1080p::ReferenceWidth,
                                OutRunVRHud1080p::ReferenceHeight,
                                BackBufferDesc.Width, BackBufferDesc.Height,
                                sx, sy);
                    }
                }
            }

            float baseRaw[16]{};
            D3DMATRIX baseProjection{};
            D3DMATRIX inverseBaseProjection{};
            if (!OutRunVRRenderer::GetRendererBaseProjection(baseRaw))
                return false;
            std::memcpy(&baseProjection, baseRaw, sizeof(baseProjection));
            if (!MatrixFinite(baseProjection) ||
                !InvertMatrix(baseProjection, inverseBaseProjection))
                return false;

            if (screenKind == R30ScreenSpaceKind::ProjectedScreenEffect2D)
            {
                // Quest/VDXR uses asymmetric per-eye FOVs. One centre-eye
                // clip/WVP copied byte-for-byte to both eye RTs is not one
                // angular ray. Preserve one source ray and zero IPD
                // translation, but project it through each eye's real FOV.
                float headRaw[16]{};
                std::uint32_t headSequence = 0;
                if (!OutRunVRRenderer::GetLatchedHeadInverse(
                        headRaw, headSequence) ||
                    headSequence != stereo.poseSequence)
                    return false;
                D3DMATRIX headInverse{};
                std::memcpy(&headInverse, headRaw, sizeof(headInverse));
                if (!MatrixFinite(headInverse))
                    return false;

                constexpr float R85LensVisualScale = 0.50f;
                constexpr float R85LensStereoTranslationScale = 0.025f;
                const bool recordedCameraSynced =
                    exactProjectedLensRaw
                        ? exactProjectedLensCameraSynced
                        : OutRunVRRenderer::GetLastRawGameWvpCameraSynced();

                // Quest 2026-11-01 01:51 HMD proof separates two owners:
                // the sun/light source is now directionally correct when its
                // camera-synchronized PMT keeps the game camera rotation,
                // while the optical flare discs move with the headset when
                // that same rule is applied to them. Keep the source families
                // distinct instead of toggling one global PMT rule.
                const auto sourceReceipt =
                    OutRunVR::GameSemantic::CurrentLensOriginalCall;
                const auto deferredReceipt =
                    OutRunVR::GameSemantic::CurrentLensDeferredPhysical;
                const std::uint32_t pmtObjectId =
                    exactProjectedLensPmtRaw
                        ? OutRunVR::GameSemantic::CurrentLensAxisOpaquePmt.objectId
                        : 0u;
                const std::uint32_t projectedObjectId =
                    pmtObjectId != 0u
                        ? pmtObjectId
                        : (sourceReceipt.objectId != 0u
                            ? sourceReceipt.objectId
                            : deferredReceipt.objectId);
                const auto isOuterFlareObject =
                    [](std::uint32_t objectId) noexcept
                    {
                        switch (objectId)
                        {
                        case 0x570003u: case 0x570004u: case 0x570005u:
                        case 0x570007u: case 0x570008u: case 0x570009u:
                        case 0x57000Au: case 0x57000Bu: case 0x57000Cu:
                        case 0x57000Du: case 0x57000Eu:
                            return true;
                        default:
                            return false;
                        }
                    };
                const bool outerFlareObject =
                    isOuterFlareObject(projectedObjectId);
                // 2026-11-01 Quest DEBUG C993/PMT exact 0x570006 receipt:
                // cameraSyncedRecorded=1, cameraSyncedApplied=1 and the
                // second optical flare followed the headset. Keep the known
                // good sun 0x570002/0x57000F/0x570010 path unchanged; route
                // ONLY 0x570006 through the common head inverse, like the
                // already-working outer flare discs.
                const bool sourceCameraSynced =
                    OutRunVR::LensCentre::R85UseRecordedCameraSync(
                        projectedObjectId, outerFlareObject,
                        recordedCameraSynced);
                for (int eye = 0; eye < 2; ++eye)
                {
                    const D3DMATRIX eyeProjection =
                        ProjectionFromFov(
                            baseProjection, stereo.eyeFov[eye]);
                    // Keep the successful single-image angular-ray repair,
                    // but restore a tiny finite stereo depth. The eye inverse
                    // contains translation only: no per-eye cant/rotation is
                    // introduced here, avoiding a return of the old split flare.
                    D3DMATRIX lensEyeInverse = IdentityMatrix();
                    const float eyeDepth =
                        Settings::VRWorldScale.get() *
                        Settings::VRStereoDepth.get();
                    lensEyeInverse._41 =
                        -stereo.eyeOffset[eye][0] * eyeDepth;
                    lensEyeInverse._42 =
                        -stereo.eyeOffset[eye][1] * eyeDepth;
                    lensEyeInverse._43 =
                        -stereo.eyeOffset[eye][2] * eyeDepth;
                    D3DMATRIX projected{};
                    if (!OutRunVR::LensCentre::BuildProjectedSunRay(
                            stockWvp, inverseBaseProjection, headInverse,
                            lensEyeInverse, eyeProjection, projected,
                            sourceCameraSynced,
                            R85LensVisualScale,
                            R85LensStereoTranslationScale))
                        return false;
                    const D3DMATRIX projectedT = TransposeMatrix(projected);
                    std::memcpy(eyeConstants[eye], &projectedT,
                        sizeof(projectedT));
                }
                if (Settings::VRTelemetry)
                {
                    static std::atomic<std::uint64_t> r85BuildReceipts{0};
                    const auto hit = r85BuildReceipts.fetch_add(
                        1, std::memory_order_relaxed) + 1;
                    if (hit <= 64 || (hit & (hit - 1)) == 0)
                        spdlog::info(
                            "VR TRACE LENS R85 BUILD: hit={} draw={} pose={} headSeq={} "
                            "cameraSyncedRecorded={} cameraSyncedApplied={} "
                            "outerFlareObject={} innerHeadInverse={} projectedObj=0x{:06X} pmtObj=0x{:06X} "
                            "sourceCallSerial={} sourceObj=0x{:06X} "
                            "sourceSite={} ordinal={} deferredSerial={} deferredObj=0x{:06X} "
                            "deferredOrdinal={} stockT={:.9g},{:.9g},{:.9g} "
                            "headR=[{:.9g},{:.9g},{:.9g};{:.9g},{:.9g},{:.9g};{:.9g},{:.9g},{:.9g}] "
                            "headT={:.9g},{:.9g},{:.9g} "
                            "fovL={:.9g},{:.9g},{:.9g},{:.9g} "
                            "fovR={:.9g},{:.9g},{:.9g},{:.9g} "
                            "visualScale={:.3f} stereoTranslationScale={:.4f}",
                            hit, TopLevelDrawSerial(),
                            stereo.poseSequence, headSequence,
                            recordedCameraSynced ? 1 : 0,
                            sourceCameraSynced ? 1 : 0,
                            outerFlareObject ? 1 : 0,
                            OutRunVR::LensCentre::R85InnerOpticalFlareNeedsHeadInverse(
                                projectedObjectId) ? 1 : 0,
                            projectedObjectId, pmtObjectId,
                            sourceReceipt.sourceSerial, sourceReceipt.objectId,
                            static_cast<unsigned>(sourceReceipt.callsite),
                            static_cast<unsigned>(sourceReceipt.ordinal),
                            deferredReceipt.sourceSerial, deferredReceipt.objectId,
                            static_cast<unsigned>(deferredReceipt.ordinal),
                            stockWvp._41, stockWvp._42, stockWvp._43,
                            headInverse._11, headInverse._12, headInverse._13,
                            headInverse._21, headInverse._22, headInverse._23,
                            headInverse._31, headInverse._32, headInverse._33,
                            headInverse._41, headInverse._42, headInverse._43,
                            stereo.eyeFov[0].angleLeft, stereo.eyeFov[0].angleRight,
                            stereo.eyeFov[0].angleUp, stereo.eyeFov[0].angleDown,
                            stereo.eyeFov[1].angleLeft, stereo.eyeFov[1].angleRight,
                            stereo.eyeFov[1].angleUp, stereo.eyeFov[1].angleDown,
                            R85LensVisualScale,
                            R85LensStereoTranslationScale);
                }
                static bool firstAsymmetricFlareRayLogged = false;
                if (!firstAsymmetricFlareRayLogged)
                {
                    firstAsymmetricFlareRayLogged = true;
                    spdlog::info(
                        "VR R85 FLARE RAY: sun PMTs preserve synchronized game-camera rotation; exact inner 570006 and outer optical flare artifacts receive common head inverse, then both use L/R asymmetric FOV with shallow 2.5% eye translation");
                }
                return true;
            }

            if (screenKind ==
                R30ScreenSpaceKind::ProjectedWorldMarker2D)
            {
                if (Settings::VRTelemetry)
                    ++R57ProjectedBuildAttempts;

                float deltaX[2]{};
                float deltaY[2]{};
                float baseAnchorX = 0.0f;
                float baseAnchorY = 0.0f;
                if (!R57BuildProjectedMarkerDelta(
                        stereo, baseProjection, deltaX, deltaY,
                        &baseAnchorX, &baseAnchorY))
                {
                    if (Settings::VRTelemetry)
                        ++R57ProjectedBuildFailures;
                    return false;
                }

                const float markerScale = R30HudScaleValue();
                for (int eye = 0; eye < 2; ++eye)
                {
                    D3DMATRIX clipShift = IdentityMatrix();
                    clipShift._11 = markerScale;
                    clipShift._22 = markerScale;
                    clipShift._41 =
                        deltaX[eye] +
                        (1.0f - markerScale) * baseAnchorX;
                    clipShift._42 =
                        deltaY[eye] +
                        (1.0f - markerScale) * baseAnchorY;
                    const D3DMATRIX corrected =
                        MultiplyMatrix(logicalUiWvp, clipShift);
                    if (!MatrixFinite(corrected))
                    {
                        if (Settings::VRTelemetry)
                            ++R57ProjectedBuildFailures;
                        return false;
                    }
                    const D3DMATRIX correctedT =
                        TransposeMatrix(corrected);
                    std::memcpy(eyeConstants[eye], &correctedT,
                        sizeof(correctedT));
                }
                if (Settings::VRTelemetry)
                    ++R57ProjectedBuildSuccesses;
                return true;
            }

            // R51: SCREEN_OVERLAY_2D continues below into the same finite,
            // recentered world-fixed plane transform as SCREEN_HUD. R49/R51
            // keeps its c64 raw so R30 remains the sole transform owner.

            const float centerEye[3]{
                0.5f * (stereo.eyeOffset[0][0] + stereo.eyeOffset[1][0]),
                0.5f * (stereo.eyeOffset[0][1] + stereo.eyeOffset[1][1]),
                0.5f * (stereo.eyeOffset[0][2] + stereo.eyeOffset[1][2])
            };
            const float identityOrientation[4]{
                0.0f, 0.0f, 0.0f, 1.0f
            };

            if (screenKind == R30ScreenSpaceKind::WorldBillboard)
            {
                // R41: this path is reached only after the verified/rebindable
                // renderer-world paths reject the current c64. Therefore the
                // stock WVP cannot be assumed to contain our latched head
                // correction. Rebuild the spatial billboard from its stock
                // WorldView, then apply the same common head inverse and full
                // head-local eye pose used by raw world geometry.
                const D3DMATRIX worldView =
                    MultiplyMatrix(stockWvp, inverseBaseProjection);
                if (!MatrixFinite(worldView))
                    return false;

                float headRaw[16]{};
                std::uint32_t headPoseSequence = 0;
                D3DMATRIX headInverse{};
                if (!OutRunVRRenderer::GetLatchedHeadInverse(
                        headRaw, headPoseSequence) ||
                    headPoseSequence != stereo.poseSequence)
                    return false;
                std::memcpy(&headInverse, headRaw, sizeof(headInverse));
                if (!MatrixFinite(headInverse))
                    return false;

                for (int eye = 0; eye < 2; ++eye)
                {
                    const D3DMATRIX eyePose =
                        MatrixFromQuaternionTranslation(
                            stereo.eyeOrientation[eye],
                            stereo.eyeOffset[eye],
                            Settings::VRWorldScale *
                                Settings::VRStereoDepth);
                    const D3DMATRIX eyeInverse = InverseRigid(eyePose);
                    const D3DMATRIX eyeProjection =
                        ProjectionFromFov(
                            baseProjection, stereo.eyeFov[eye]);
                    const D3DMATRIX corrected =
                        MultiplyMatrix(
                            MultiplyMatrix(
                                MultiplyMatrix(worldView, headInverse),
                                eyeInverse),
                            eyeProjection);
                    if (!MatrixFinite(corrected))
                        return false;
                    const D3DMATRIX correctedT = TransposeMatrix(corrected);
                    std::memcpy(eyeConstants[eye], &correctedT,
                        sizeof(correctedT));
                }
                return true;
            }

            if (screenKind != R30ScreenSpaceKind::Hud2D &&
                screenKind != R30ScreenSpaceKind::PerspectiveHud &&
                screenKind != R30ScreenSpaceKind::ScreenOverlay2D)
                return false;

            // R26 result-HUD rollback: +TIME/GOAL/result use the same
            // finite-plane HUD stereo transform as the historically stable
            // R26 path. Exact ownership remains for batching/provenance only;
            // do not re-apply eye-local rotation after HeadInverse.
            // Match the historical R26 finite-HUD stereo transform for
            // +TIME/GOAL/result too: source ownership remains exact, but eye
            // orientation is not re-applied after the shared HeadInverse.
            const float worldScale =
                Settings::VRWorldScale * Settings::VRStereoDepth;

            // R40: turn all screen HUD into one finite, recentered view plane.
            // This removes head-lock. HudScale/contain is applied before the
            // plane conversion, so perspective HUD such as the large 6th/6 uses
            // exactly the same size rule as ordinary HUD.
            float headRaw[16]{};
            std::uint32_t headPoseSequence = 0;
            D3DMATRIX headInverse{};
            if (!OutRunVRRenderer::GetLatchedHeadInverse(
                    headRaw, headPoseSequence) ||
                headPoseSequence != stereo.poseSequence)
                return false;
            std::memcpy(&headInverse, headRaw, sizeof(headInverse));
            if (!MatrixFinite(headInverse))
                return false;

            float hudScaleX = 1.0f;
            float hudScaleY = 1.0f;
            if (screenKind == R30ScreenSpaceKind::ScreenOverlay2D)
            {
                // Original ESC/overlay scaling is independent of the new
                // gameplay-only 1080p HUD containment. No F11/pause shrink.
                hudScaleX = R30HudScaleValue();
                hudScaleY = hudScaleX;
            }
            else
                R30HudContainScale(stereo, hudScaleX, hudScaleY);
            D3DMATRIX hudScale = IdentityMatrix();
            hudScale._11 = hudScaleX;
            hudScale._22 = hudScaleY;
            const D3DMATRIX scaledClip =
                MultiplyMatrix(logicalUiWvp, hudScale);

            const float HudPlaneViewZ =
                R30HudPlaneViewZ(
                    screenKind != R30ScreenSpaceKind::ScreenOverlay2D);
            const float planeClipW =
                HudPlaneViewZ * baseProjection._34 +
                baseProjection._44;
            const float planeClipZ =
                HudPlaneViewZ * baseProjection._33 +
                baseProjection._43;
            if (!std::isfinite(planeClipW) ||
                !std::isfinite(planeClipZ) ||
                std::fabs(planeClipW) <= 1.0e-4f)
                return false;
            const float planeNdcZ = planeClipZ / planeClipW;
            if (!std::isfinite(planeNdcZ))
                return false;

            D3DMATRIX depthReset = IdentityMatrix();
            depthReset._33 = 0.0f;
            depthReset._43 = planeNdcZ;
            const D3DMATRIX commonViewPlane =
                MultiplyMatrix(
                    MultiplyMatrix(scaledClip, depthReset),
                    inverseBaseProjection);
            if (!MatrixFinite(commonViewPlane))
                return false;

            for (int eye = 0; eye < 2; ++eye)
            {
                const float relativeEye[3]{
                    stereo.eyeOffset[eye][0] - centerEye[0],
                    stereo.eyeOffset[eye][1] - centerEye[1],
                    stereo.eyeOffset[eye][2] - centerEye[2]
                };
                const D3DMATRIX eyePose =
                    MatrixFromQuaternionTranslation(
                        identityOrientation, relativeEye, worldScale);
                const D3DMATRIX eyeInverse = InverseRigid(eyePose);
                const D3DMATRIX eyeProjection =
                    ProjectionFromFov(
                        baseProjection, stereo.eyeFov[eye]);
                const D3DMATRIX corrected =
                    MultiplyMatrix(
                        MultiplyMatrix(
                            MultiplyMatrix(commonViewPlane, headInverse),
                            eyeInverse),
                        eyeProjection);
                if (!MatrixFinite(corrected))
                    return false;
                const D3DMATRIX correctedT = TransposeMatrix(corrected);
                std::memcpy(eyeConstants[eye], &correctedT,
                    sizeof(correctedT));
            }
            return true;
        }


        void R30TraceLatchedStereoFull(
            const char* family, std::uint64_t serial,
            const OutRunVRRenderer::LatchedStereoFrame& stereo)
        {
            if (!Settings::VRTelemetry)
                return;
            LARGE_INTEGER traceQpc{};
            QueryPerformanceCounter(&traceQpc);
            spdlog::info(
                "VR TRACE STEREO POSE FULL: family={} serial={} qpc={} pose={} framePose={} "
                "fovL={:.9g},{:.9g},{:.9g},{:.9g} fovR={:.9g},{:.9g},{:.9g},{:.9g} "
                "eyeOffsetL={:.9g},{:.9g},{:.9g} eyeOffsetR={:.9g},{:.9g},{:.9g} "
                "eyeOriL={:.9g},{:.9g},{:.9g},{:.9g} eyeOriR={:.9g},{:.9g},{:.9g},{:.9g} "
                "effectiveOriL={:.9g},{:.9g},{:.9g},{:.9g} "
                "effectiveOriR={:.9g},{:.9g},{:.9g},{:.9g} "
                "effectivePosL={:.9g},{:.9g},{:.9g} effectivePosR={:.9g},{:.9g},{:.9g}",
                family ? family : "UNKNOWN", serial, traceQpc.QuadPart,
                stereo.poseSequence, FrameStereoPoseSequence,
                stereo.eyeFov[0].angleLeft, stereo.eyeFov[0].angleRight,
                stereo.eyeFov[0].angleUp, stereo.eyeFov[0].angleDown,
                stereo.eyeFov[1].angleLeft, stereo.eyeFov[1].angleRight,
                stereo.eyeFov[1].angleUp, stereo.eyeFov[1].angleDown,
                stereo.eyeOffset[0][0], stereo.eyeOffset[0][1],
                stereo.eyeOffset[0][2], stereo.eyeOffset[1][0],
                stereo.eyeOffset[1][1], stereo.eyeOffset[1][2],
                stereo.eyeOrientation[0][0], stereo.eyeOrientation[0][1],
                stereo.eyeOrientation[0][2], stereo.eyeOrientation[0][3],
                stereo.eyeOrientation[1][0], stereo.eyeOrientation[1][1],
                stereo.eyeOrientation[1][2], stereo.eyeOrientation[1][3],
                stereo.effectiveEyeOrientation[0][0],
                stereo.effectiveEyeOrientation[0][1],
                stereo.effectiveEyeOrientation[0][2],
                stereo.effectiveEyeOrientation[0][3],
                stereo.effectiveEyeOrientation[1][0],
                stereo.effectiveEyeOrientation[1][1],
                stereo.effectiveEyeOrientation[1][2],
                stereo.effectiveEyeOrientation[1][3],
                stereo.effectiveEyePosition[0][0],
                stereo.effectiveEyePosition[0][1],
                stereo.effectiveEyePosition[0][2],
                stereo.effectiveEyePosition[1][0],
                stereo.effectiveEyePosition[1][1],
                stereo.effectiveEyePosition[1][2]);
        }

        // Observational only. Failed/not-attempted queries remain explicit;
        // target pointers are transient identities, never ownership proofs.
        struct R30LensRasterTrace
        {
            bool captured = false;
            std::int64_t qpc = 0;
            D3DVIEWPORT9 viewport{};
            RECT scissor{};
            DWORD scissorEnabled = 0;
            HRESULT viewportHr = E_PENDING;
            HRESULT scissorHr = E_PENDING;
            HRESULT scissorEnableHr = E_PENDING;
            HRESULT rtHr = E_PENDING;
            HRESULT depthHr = E_PENDING;
            std::uintptr_t rt = 0, depth = 0;

            void Capture(IDirect3DDevice9* device)
            {
                captured = true;
                LARGE_INTEGER now{};
                QueryPerformanceCounter(&now);
                qpc = now.QuadPart;
                viewportHr = device->GetViewport(&viewport);
                scissorHr = device->GetScissorRect(&scissor);
                scissorEnableHr = device->GetRenderState(D3DRS_SCISSORTESTENABLE, &scissorEnabled);
                IDirect3DSurface9* surface = nullptr;
                rtHr = device->GetRenderTarget(0, &surface);
                if (SUCCEEDED(rtHr)) rt = reinterpret_cast<std::uintptr_t>(surface);
                if (surface) surface->Release();
                surface = nullptr;
                depthHr = device->GetDepthStencilSurface(&surface);
                if (SUCCEEDED(depthHr)) depth = reinterpret_cast<std::uintptr_t>(surface);
                if (surface) surface->Release();
            }

            void Log(const char* phase, std::uint64_t serial) const
            {
                spdlog::info(
                    "VR LENS R30 EYE RASTER: schema=1 serial={} phase={} "
                    "thread={} captured={} qpc={} viewportHr=0x{:08X} "
                    "viewport={},{},{}x{} viewportZ={:.9g},{:.9g} "
                    "scissorHr=0x{:08X} scissor={},{},{},{} "
                    "scissorEnableHr=0x{:08X} scissorEnabled={} "
                    "rtHr=0x{:08X} rt=0x{:X} depthHr=0x{:08X} depth=0x{:X}",
                    serial, phase, GetCurrentThreadId(), captured ? 1 : 0, qpc,
                    static_cast<unsigned>(viewportHr), viewport.X, viewport.Y,
                    viewport.Width, viewport.Height, viewport.MinZ, viewport.MaxZ,
                    static_cast<unsigned>(scissorHr), scissor.left, scissor.top,
                    scissor.right, scissor.bottom,
                    static_cast<unsigned>(scissorEnableHr), scissorEnabled,
                    static_cast<unsigned>(rtHr), rt,
                    static_cast<unsigned>(depthHr), depth);
            }
        };

        struct R30LensTransactionTrace
        {
            bool enabled = false, sample = false;
            std::uint64_t serial = 0, pose = 0, sourceSerial = 0;
            const char* site = "unknown";
            const char* rightStage = "NOT_ATTEMPTED";
            OutRunVR::D3D9ResetTrace::Snapshot reset{};
            R30LensRasterTrace left{}, right{}, post{};
            bool leftWvpOk = false, rightWvpAttempted = false, rightWvpOk = false;
            bool leftDrawAttempted = false, rightDrawAttempted = false;
            bool restoreAttempted = false, restoreOk = false;
            HRESULT leftDrawHr = E_PENDING;
            HRESULT rightDrawHr = E_PENDING;
            HRESULT rightResultHr = E_PENDING;

            void Begin(bool traceEnabled, std::uint64_t drawSerial,
                std::uint64_t poseSequence, std::uint64_t sourceCallSerial,
                const char* drawSite)
            {
                enabled = traceEnabled;
                if (!enabled) return;
                serial = drawSerial;
                pose = poseSequence;
                sourceSerial = sourceCallSerial;
                site = drawSite ? drawSite : "unknown";
                reset = OutRunVR::D3D9ResetTrace::Read();
                static thread_local std::uint64_t total = 0;
                static thread_local std::uint64_t sampledEpoch = 0;
                static thread_local unsigned epochSamples = 0;
                if (reset.readStable && reset.resetSerial != sampledEpoch)
                {
                    sampledEpoch = reset.resetSerial;
                    epochSamples = 0;
                }
                if (epochSamples < 9) ++epochSamples;
                const auto n = ++total;
                sample = n <= 32 || (n & (n - 1)) == 0 || epochSamples <= 8;
            }

            void Emit(const char* stage, HRESULT returnHr) const
            {
                if (!enabled) return;
                const bool pairComplete = leftDrawAttempted && rightDrawAttempted &&
                    SUCCEEDED(leftDrawHr) && SUCCEEDED(rightDrawHr) &&
                    restoreAttempted && restoreOk;
                bool failureSample = false;
                if (!pairComplete)
                {
                    static thread_local std::uint64_t failures = 0;
                    ++failures;
                    failureSample = failures <= 16 || (failures & (failures - 1)) == 0;
                }
                if (!sample && !failureSample) return;
                LARGE_INTEGER now{};
                QueryPerformanceCounter(&now);
                const auto endReset = OutRunVR::D3D9ResetTrace::Read();
                spdlog::info(
                    "VR LENS R30 TRANSACTION: schema=1 serial={} pose={} sourceCallSerial={} "
                    "site={} thread={} qpc={} stage={} rasterSample={} "
                    "leftWvpOk={} leftDrawAttempted={} leftDrawHr=0x{:08X} "
                    "rightWvpAttempted={} rightWvpOk={} rightDrawAttempted={} "
                    "rightDrawHr=0x{:08X} rightResultHr=0x{:08X} "
                    "restoreAttempted={} restore={} pairComplete={} returnHr=0x{:08X} "
                    "resetEpoch={} resetSnapshotStable={} resetEpochEnd={} "
                    "resetSnapshotStableEnd={} evidence=R30_TRANSACTION_NOT_PIXEL_PROOF",
                    serial, pose, sourceSerial, site, GetCurrentThreadId(), now.QuadPart,
                    stage, sample ? 1 : 0, leftWvpOk ? 1 : 0,
                    leftDrawAttempted ? 1 : 0, static_cast<unsigned>(leftDrawHr),
                    rightWvpAttempted ? 1 : 0, rightWvpOk ? 1 : 0,
                    rightDrawAttempted ? 1 : 0, static_cast<unsigned>(rightDrawHr),
                    static_cast<unsigned>(rightResultHr), restoreAttempted ? 1 : 0,
                    restoreOk ? 1 : 0, pairComplete ? 1 : 0,
                    static_cast<unsigned>(returnHr), reset.resetSerial,
                    reset.readStable ? 1 : 0, endReset.resetSerial,
                    endReset.readStable ? 1 : 0);
                left.Log("LEFT_PRE_DRAW", serial);
                right.Log("RIGHT_PRE_DRAW", serial);
                post.Log("POST_RESTORE", serial);
            }
        };

        void R30TraceVisualPipelineFull(
            IDirect3DDevice9* device, const char* family,
            std::uint64_t serial)
        {
            if (!Settings::VRTelemetry || !device)
                return;

            LARGE_INTEGER traceQpc{};
            QueryPerformanceCounter(&traceQpc);

            D3DVIEWPORT9 viewport{};
            RECT scissor{};
            const HRESULT viewportHr = device->GetViewport(&viewport);
            const HRESULT scissorHr = device->GetScissorRect(&scissor);

            IDirect3DPixelShader9* ps = nullptr;
            const HRESULT psHr = device->GetPixelShader(&ps);
            const std::uintptr_t psPtr =
                reinterpret_cast<std::uintptr_t>(ps);
            if (ps) ps->Release();

            IDirect3DVertexDeclaration9* decl = nullptr;
            const HRESULT declHr = device->GetVertexDeclaration(&decl);
            const std::uintptr_t declPtr =
                reinterpret_cast<std::uintptr_t>(decl);
            if (decl) decl->Release();

            DWORD alphaRef=0, alphaFunc=0, blendOp=0;
            DWORD sepAlpha=0, srcAlpha=0, dstAlpha=0, blendOpAlpha=0;
            DWORD cull=0, fogEnable=0, fogColor=0, stencilEnable=0;
            DWORD stencilFunc=0, stencilRef=0, stencilMask=0, stencilWriteMask=0;
            DWORD scissorEnable=0, srgbWrite=0, multisample=0;
            DWORD depthBias=0, slopeDepthBias=0, textureFactor=0;
            DWORD clipEnable=0, lighting=0, ambient=0;
            DWORD colorVertex=0, diffuseSource=0, specularSource=0;
            DWORD ambientSource=0, emissiveSource=0, clipping=0;
            device->GetRenderState(D3DRS_ALPHAREF,&alphaRef);
            device->GetRenderState(D3DRS_ALPHAFUNC,&alphaFunc);
            device->GetRenderState(D3DRS_BLENDOP,&blendOp);
            device->GetRenderState(D3DRS_SEPARATEALPHABLENDENABLE,&sepAlpha);
            device->GetRenderState(D3DRS_SRCBLENDALPHA,&srcAlpha);
            device->GetRenderState(D3DRS_DESTBLENDALPHA,&dstAlpha);
            device->GetRenderState(D3DRS_BLENDOPALPHA,&blendOpAlpha);
            device->GetRenderState(D3DRS_CULLMODE,&cull);
            device->GetRenderState(D3DRS_FOGENABLE,&fogEnable);
            device->GetRenderState(D3DRS_FOGCOLOR,&fogColor);
            device->GetRenderState(D3DRS_STENCILENABLE,&stencilEnable);
            device->GetRenderState(D3DRS_STENCILFUNC,&stencilFunc);
            device->GetRenderState(D3DRS_STENCILREF,&stencilRef);
            device->GetRenderState(D3DRS_STENCILMASK,&stencilMask);
            device->GetRenderState(D3DRS_STENCILWRITEMASK,&stencilWriteMask);
            device->GetRenderState(D3DRS_SCISSORTESTENABLE,&scissorEnable);
            device->GetRenderState(D3DRS_SRGBWRITEENABLE,&srgbWrite);
            device->GetRenderState(D3DRS_MULTISAMPLEANTIALIAS,&multisample);
            device->GetRenderState(D3DRS_DEPTHBIAS,&depthBias);
            device->GetRenderState(D3DRS_SLOPESCALEDEPTHBIAS,&slopeDepthBias);
            device->GetRenderState(D3DRS_TEXTUREFACTOR,&textureFactor);
            device->GetRenderState(D3DRS_CLIPPLANEENABLE,&clipEnable);
            device->GetRenderState(D3DRS_LIGHTING,&lighting);
            device->GetRenderState(D3DRS_AMBIENT,&ambient);
            device->GetRenderState(D3DRS_COLORVERTEX,&colorVertex);
            device->GetRenderState(D3DRS_DIFFUSEMATERIALSOURCE,&diffuseSource);
            device->GetRenderState(D3DRS_SPECULARMATERIALSOURCE,&specularSource);
            device->GetRenderState(D3DRS_AMBIENTMATERIALSOURCE,&ambientSource);
            device->GetRenderState(D3DRS_EMISSIVEMATERIALSOURCE,&emissiveSource);
            device->GetRenderState(D3DRS_CLIPPING,&clipping);

            spdlog::info(
                "VR TRACE PIPELINE FULL: family={} serial={} qpc={} psHr=0x{:08X} ps=0x{:X} "
                "declHr=0x{:08X} decl=0x{:X} viewportHr=0x{:08X} "
                "viewport={},{},{},{},{:.9g},{:.9g} scissorHr=0x{:08X} "
                "scissor={},{},{},{} scissorEnable={} alphaRef={} alphaFunc={} "
                "blendOp={} separateAlpha={} srcAlpha={} dstAlpha={} blendOpAlpha={} "
                "cull={} fog={} fogColor=0x{:08X} stencil={} stencilFunc={} "
                "stencilRef={} stencilMask=0x{:08X} stencilWriteMask=0x{:08X} "
                "sRGBWrite={} multisample={} depthBiasBits=0x{:08X} "
                "slopeDepthBiasBits=0x{:08X} textureFactor=0x{:08X} "
                "clipEnable=0x{:08X} lighting={} ambient=0x{:08X} "
                "colorVertex={} diffuseSource={} specularSource={} "
                "ambientSource={} emissiveSource={} clipping={}",
                family ? family : "UNKNOWN", serial, traceQpc.QuadPart,
                static_cast<unsigned>(psHr), psPtr,
                static_cast<unsigned>(declHr), declPtr,
                static_cast<unsigned>(viewportHr),
                viewport.X, viewport.Y, viewport.Width, viewport.Height,
                viewport.MinZ, viewport.MaxZ,
                static_cast<unsigned>(scissorHr),
                scissor.left, scissor.top, scissor.right, scissor.bottom,
                scissorEnable ? 1 : 0, alphaRef, alphaFunc, blendOp,
                sepAlpha ? 1 : 0, srcAlpha, dstAlpha, blendOpAlpha,
                cull, fogEnable ? 1 : 0, fogColor,
                stencilEnable ? 1 : 0, stencilFunc, stencilRef,
                stencilMask, stencilWriteMask, srgbWrite ? 1 : 0,
                multisample ? 1 : 0, depthBias, slopeDepthBias,
                textureFactor, clipEnable, lighting ? 1 : 0, ambient,
                colorVertex ? 1 : 0, diffuseSource, specularSource,
                ambientSource, emissiveSource, clipping ? 1 : 0);


            D3DMATRIX world{}, view{}, projection{}, texMtx0{}, texMtx1{};
            const HRESULT worldHr=device->GetTransform(D3DTS_WORLD,&world);
            const HRESULT viewHr=device->GetTransform(D3DTS_VIEW,&view);
            const HRESULT projectionHr=device->GetTransform(D3DTS_PROJECTION,&projection);
            const HRESULT texMtx0Hr=device->GetTransform(D3DTS_TEXTURE0,&texMtx0);
            const HRESULT texMtx1Hr=device->GetTransform(D3DTS_TEXTURE1,&texMtx1);
            spdlog::info(
                "VR TRACE FIXEDFN MATRIX FULL: family={} serial={} qpc={} "
                "worldHr=0x{:08X} world=[{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g}] "
                "viewHr=0x{:08X} view=[{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g}] "
                "projHr=0x{:08X} proj=[{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g}] "
                "tex0Hr=0x{:08X} texMtx0=[{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g}] "
                "tex1Hr=0x{:08X} texMtx1=[{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g}]",
                family ? family : "UNKNOWN", serial, traceQpc.QuadPart,
                static_cast<unsigned>(worldHr),
                world._11,world._12,world._13,world._14,world._21,world._22,world._23,world._24,
                world._31,world._32,world._33,world._34,world._41,world._42,world._43,world._44,
                static_cast<unsigned>(viewHr),
                view._11,view._12,view._13,view._14,view._21,view._22,view._23,view._24,
                view._31,view._32,view._33,view._34,view._41,view._42,view._43,view._44,
                static_cast<unsigned>(projectionHr),
                projection._11,projection._12,projection._13,projection._14,
                projection._21,projection._22,projection._23,projection._24,
                projection._31,projection._32,projection._33,projection._34,
                projection._41,projection._42,projection._43,projection._44,
                static_cast<unsigned>(texMtx0Hr),
                texMtx0._11,texMtx0._12,texMtx0._13,texMtx0._14,
                texMtx0._21,texMtx0._22,texMtx0._23,texMtx0._24,
                texMtx0._31,texMtx0._32,texMtx0._33,texMtx0._34,
                texMtx0._41,texMtx0._42,texMtx0._43,texMtx0._44,
                static_cast<unsigned>(texMtx1Hr),
                texMtx1._11,texMtx1._12,texMtx1._13,texMtx1._14,
                texMtx1._21,texMtx1._22,texMtx1._23,texMtx1._24,
                texMtx1._31,texMtx1._32,texMtx1._33,texMtx1._34,
                texMtx1._41,texMtx1._42,texMtx1._43,texMtx1._44);

            IDirect3DSurface9* traceRt=nullptr;
            IDirect3DSurface9* traceDs=nullptr;
            const HRESULT rtHr=device->GetRenderTarget(0,&traceRt);
            const HRESULT dsHr=device->GetDepthStencilSurface(&traceDs);
            D3DSURFACE_DESC rtDesc{}, dsDesc{};
            const HRESULT rtDescHr=traceRt ? traceRt->GetDesc(&rtDesc) : E_FAIL;
            const HRESULT dsDescHr=traceDs ? traceDs->GetDesc(&dsDesc) : E_FAIL;
            const std::uintptr_t rtPtr=reinterpret_cast<std::uintptr_t>(traceRt);
            const std::uintptr_t dsPtr=reinterpret_cast<std::uintptr_t>(traceDs);
            if(traceRt) traceRt->Release();
            if(traceDs) traceDs->Release();
            spdlog::info(
                "VR TRACE TARGET FULL: family={} serial={} qpc={} "
                "rtHr=0x{:08X} rt=0x{:X} rtDescHr=0x{:08X} rt={}x{}:{} "
                "dsHr=0x{:08X} ds=0x{:X} dsDescHr=0x{:08X} ds={}x{}:{} "
                "rightRt=0x{:X} rightDepth=0x{:X} depthSynced={} stencilSynced={}",
                family ? family : "UNKNOWN", serial, traceQpc.QuadPart,
                static_cast<unsigned>(rtHr),rtPtr,static_cast<unsigned>(rtDescHr),
                rtDesc.Width,rtDesc.Height,static_cast<unsigned>(rtDesc.Format),
                static_cast<unsigned>(dsHr),dsPtr,static_cast<unsigned>(dsDescHr),
                dsDesc.Width,dsDesc.Height,static_cast<unsigned>(dsDesc.Format),
                reinterpret_cast<std::uintptr_t>(RightEyeSurface),
                reinterpret_cast<std::uintptr_t>(RightEyeDepth),
                RightDepthSynchronized ? 1 : 0,
                RightStencilSynchronized ? 1 : 0);

            std::uintptr_t texPtr[4]{};
            UINT texW[4]{}, texH[4]{};
            D3DFORMAT texFmt[4]{
                D3DFMT_UNKNOWN,D3DFMT_UNKNOWN,
                D3DFMT_UNKNOWN,D3DFMT_UNKNOWN};
            for (DWORD stage=0; stage<4; ++stage)
            {
                IDirect3DBaseTexture9* tex=nullptr;
                if (SUCCEEDED(device->GetTexture(stage,&tex)) && tex)
                {
                    texPtr[stage]=reinterpret_cast<std::uintptr_t>(tex);
                    if (tex->GetType()==D3DRTYPE_TEXTURE)
                    {
                        D3DSURFACE_DESC d{};
                        if (SUCCEEDED(static_cast<IDirect3DTexture9*>(tex)
                            ->GetLevelDesc(0,&d)))
                        {
                            texW[stage]=d.Width; texH[stage]=d.Height;
                            texFmt[stage]=d.Format;
                        }
                    }
                    tex->Release();
                }
            }

            DWORD samp[2][9]{};
            DWORD tss[2][8]{};
            for (DWORD stage=0; stage<2; ++stage)
            {
                device->GetSamplerState(stage,D3DSAMP_ADDRESSU,&samp[stage][0]);
                device->GetSamplerState(stage,D3DSAMP_ADDRESSV,&samp[stage][1]);
                device->GetSamplerState(stage,D3DSAMP_ADDRESSW,&samp[stage][2]);
                device->GetSamplerState(stage,D3DSAMP_MINFILTER,&samp[stage][3]);
                device->GetSamplerState(stage,D3DSAMP_MAGFILTER,&samp[stage][4]);
                device->GetSamplerState(stage,D3DSAMP_MIPFILTER,&samp[stage][5]);
                device->GetSamplerState(stage,D3DSAMP_MAXANISOTROPY,&samp[stage][6]);
                device->GetSamplerState(stage,D3DSAMP_MIPMAPLODBIAS,&samp[stage][7]);
                device->GetSamplerState(stage,D3DSAMP_SRGBTEXTURE,&samp[stage][8]);
                device->GetTextureStageState(stage,D3DTSS_COLOROP,&tss[stage][0]);
                device->GetTextureStageState(stage,D3DTSS_COLORARG1,&tss[stage][1]);
                device->GetTextureStageState(stage,D3DTSS_COLORARG2,&tss[stage][2]);
                device->GetTextureStageState(stage,D3DTSS_ALPHAOP,&tss[stage][3]);
                device->GetTextureStageState(stage,D3DTSS_ALPHAARG1,&tss[stage][4]);
                device->GetTextureStageState(stage,D3DTSS_ALPHAARG2,&tss[stage][5]);
                device->GetTextureStageState(stage,D3DTSS_TEXCOORDINDEX,&tss[stage][6]);
                device->GetTextureStageState(stage,D3DTSS_TEXTURETRANSFORMFLAGS,&tss[stage][7]);
            }
            spdlog::info(
                "VR TRACE TEXTURE FULL: family={} serial={} "
                "t0=0x{:X}:{}x{}:{} t1=0x{:X}:{}x{}:{} "
                "t2=0x{:X}:{}x{}:{} t3=0x{:X}:{}x{}:{} "
                "s0={},{},{},{},{},{},{},0x{:08X},{} "
                "s1={},{},{},{},{},{},{},0x{:08X},{} "
                "tss0={},{},{},{},{},{},{},{} tss1={},{},{},{},{},{},{},{}",
                family ? family : "UNKNOWN", serial,
                texPtr[0],texW[0],texH[0],static_cast<unsigned>(texFmt[0]),
                texPtr[1],texW[1],texH[1],static_cast<unsigned>(texFmt[1]),
                texPtr[2],texW[2],texH[2],static_cast<unsigned>(texFmt[2]),
                texPtr[3],texW[3],texH[3],static_cast<unsigned>(texFmt[3]),
                samp[0][0],samp[0][1],samp[0][2],samp[0][3],samp[0][4],
                samp[0][5],samp[0][6],samp[0][7],samp[0][8],
                samp[1][0],samp[1][1],samp[1][2],samp[1][3],samp[1][4],
                samp[1][5],samp[1][6],samp[1][7],samp[1][8],
                tss[0][0],tss[0][1],tss[0][2],tss[0][3],tss[0][4],
                tss[0][5],tss[0][6],tss[0][7],
                tss[1][0],tss[1][1],tss[1][2],tss[1][3],tss[1][4],
                tss[1][5],tss[1][6],tss[1][7]);

            float vsConstants[32]{}, psConstants[32]{};
            const HRESULT vsConstHr =
                device->GetVertexShaderConstantF(0,vsConstants,8);
            const HRESULT psConstHr =
                device->GetPixelShaderConstantF(0,psConstants,8);
            auto hashFloats=[](const float* values,std::size_t count) noexcept
            {
                const auto* bytes=
                    reinterpret_cast<const unsigned char*>(values);
                std::uint64_t hash=1469598103934665603ull;
                for (std::size_t i=0;i<count*sizeof(float);++i)
                {
                    hash^=bytes[i]; hash*=1099511628211ull;
                }
                return hash;
            };
            const auto vsHash=hashFloats(vsConstants,32);
            const auto psHash=hashFloats(psConstants,32);
            spdlog::info(
                "VR TRACE SHADER CONSTANTS FULL: family={} serial={} "
                "vsHr=0x{:08X} vsC0C7Hash=0x{:016X} "
                "psHr=0x{:08X} psC0C7Hash=0x{:016X} "
                "vsC0C3=[{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},"
                "{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g}] "
                "psC0C3=[{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},"
                "{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g}]",
                family ? family : "UNKNOWN", serial,
                static_cast<unsigned>(vsConstHr),
                static_cast<unsigned long long>(vsHash),
                static_cast<unsigned>(psConstHr),
                static_cast<unsigned long long>(psHash),
                vsConstants[0],vsConstants[1],vsConstants[2],vsConstants[3],
                vsConstants[4],vsConstants[5],vsConstants[6],vsConstants[7],
                vsConstants[8],vsConstants[9],vsConstants[10],vsConstants[11],
                vsConstants[12],vsConstants[13],vsConstants[14],vsConstants[15],
                psConstants[0],psConstants[1],psConstants[2],psConstants[3],
                psConstants[4],psConstants[5],psConstants[6],psConstants[7],
                psConstants[8],psConstants[9],psConstants[10],psConstants[11],
                psConstants[12],psConstants[13],psConstants[14],psConstants[15]);
        }

        template <typename ActualDraw>
        HRESULT R30TryScreenSpaceFovDraw(
            IDirect3DDevice9* device, ActualDraw&& actualDraw,
            const char* site)
        {
            // Rival-only physical raster evidence, independent of rank's
            // aggregated projected counters. No producer token changes
            // render-route eligibility; this samples what the GPU draw
            // *actually* inherited from the original native source.
            const bool rivalGpuProbe = Settings::VRTelemetry &&
                OutRunVR::GameSemantic::CurrentRenderProducerToken() ==
                    OutRunVR::GameSemantic::ProducerToken::RivalMarkerSprani;
            const auto visualRoute = R30CaptureVisualRouteTrace();
            const bool baseAdmitted = R30SafeStereoBase(device);
            if (rivalGpuProbe)
            {
                static std::atomic<std::uint64_t> rivalR30Entries{0};
                const auto n = rivalR30Entries.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if (n <= 8 || (n & (n - 1)) == 0)
                    spdlog::info(
                        "VR RIVAL R30 GPU ENTRY: hits={} baseAdmitted={} scope={} queue={} anchorValid={} site={}",
                        n, baseAdmitted ? 1 : 0,
                        OutRunVR::GameSemantic::Name(
                            OutRunVR::GameSemantic::EffectiveScope()),
                        OutRunVR::GameSemantic::QueueRenderActive() ? 1 : 0,
                        OutRunVR::GameSemantic::CurrentProjectedMarker() ? 1 : 0,
                        site ? site : "unknown");
            }
            // Scoped source identity is a bounded *inline call stack* hint.
            // A queued 405360 descriptor can flush after wrapper return, and
            // even a synchronous nested call does not prove PMT mesh lineage.
            const auto lensInline =
                OutRunVR::GameSemantic::CurrentLensOriginalCall;
            const auto lensDeferred =
                OutRunVR::GameSemantic::CurrentLensDeferredPhysical;
            const bool lensInlineLinked = lensInline.sourceSerial != 0;
            const bool lensDeferredCandidate =
                !lensInlineLinked && lensDeferred.sourceSerial != 0;
            // Only the inline wrapper is an exact source-call receipt. A
            // deferred interval spans a multi-object 4052C0 queue and must
            // never be relabeled as an exact 570008 physical identity.
            const std::uint64_t lensSourceSerial =
                lensInlineLinked ? lensInline.sourceSerial : 0;
            const std::uint64_t lensSourceSequence =
                lensInlineLinked ? lensInline.lastC993Sequence : 0;
            const std::uint32_t lensSourceObject =
                lensInlineLinked ? lensInline.objectId : 0;
            const unsigned lensSourceOrdinal =
                lensInlineLinked ? static_cast<unsigned>(lensInline.ordinal) : 0;
            const unsigned lensSourceSite =
                lensInlineLinked ? static_cast<unsigned>(lensInline.callsite) : 0;
            const std::uint64_t lensWindowAnchorSerial =
                lensDeferredCandidate ? lensDeferred.sourceSerial : 0;
            const std::uint64_t lensWindowAnchorSequence =
                lensDeferredCandidate ? lensDeferred.sequence : 0;
            const std::uint32_t lensWindowAnchorObject =
                lensDeferredCandidate ? lensDeferred.objectId : 0;
            const unsigned lensWindowAnchorOrdinal = lensDeferredCandidate
                ? static_cast<unsigned>(lensDeferred.ordinal) : 0;
            const char* lensSourceProvenance = lensInlineLinked
                ? "CALL_STACK_INLINE"
                : (lensDeferredCandidate
                    ? "DEFERRED_WINDOW_CANDIDATE" : "NONE");
            if (Settings::VRTelemetry && lensInline.sourceSerial != 0)
            {
                static std::atomic<std::uint64_t> lensInlineSamples{0};
                const auto n = lensInlineSamples.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if (n <= 32 || (n & (n - 1)) == 0)
                    spdlog::info(
                        "VR LENS R30 INLINE SOURCE ENTRY: sample={} serial={} "
                        "sourceCallSerial={} sourceObj=0x{:X} sourceSite={} "
                        "lastC993Seq={} scope={} baseAdmitted={} site={} "
                        "nativeExecuted=UNOBSERVED opaqueDescriptor=UNLINKED "
                        "provenance=CALL_STACK_ONLY",
                        n, TopLevelDrawSerial(),
                        lensInline.sourceSerial, lensInline.objectId,
                        static_cast<unsigned>(lensInline.callsite),
                        lensInline.lastC993Sequence,
                        OutRunVR::GameSemantic::Name(
                            OutRunVR::GameSemantic::EffectiveScope()),
                        baseAdmitted ? 1 : 0, site ? site : "unknown");
            }
            if (Settings::VRTelemetry &&
                (lensInlineLinked || lensDeferredCandidate))
            {
                static std::atomic<std::uint64_t> lensJoinSamples{0};
                const auto n = lensJoinSamples.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if (n <= 64 || (n & (n - 1)) == 0)
                    spdlog::info(
                        "VR LENS R30 SOURCE JOIN: sample={} serial={} "
                        "sourceCallSerial={} sequence={} sourceObj=0x{:X} "
                        "sourceSite={} ordinal={} exactSourceLinked={} "
                        "windowAnchorSerial={} windowAnchorSequence={} "
                        "windowAnchorObj=0x{:X} windowAnchorOrdinal={} "
                        "provenance={} scope={} baseAdmitted={} site={}",
                        n, TopLevelDrawSerial(), lensSourceSerial,
                        lensSourceSequence, lensSourceObject,
                        lensSourceSite, lensSourceOrdinal,
                        lensInlineLinked ? 1 : 0,
                        lensWindowAnchorSerial, lensWindowAnchorSequence,
                        lensWindowAnchorObject, lensWindowAnchorOrdinal,
                        lensSourceProvenance,
                        OutRunVR::GameSemantic::Name(
                            OutRunVR::GameSemantic::EffectiveScope()),
                        baseAdmitted ? 1 : 0, site ? site : "unknown");
            }
            if (Settings::VRTelemetry &&
                (lensInlineLinked || lensDeferredCandidate))
                spdlog::info(
                    "VR TRACE LENS R30 ENTRY FULL: serial={} sourceCallSerial={} "
                    "sequence={} sourceObj=0x{:06X} sourceSite={} ordinal={} "
                    "exactSourceLinked={} windowAnchorSerial={} "
                    "windowAnchorSequence={} windowAnchorObj=0x{:06X} "
                    "windowAnchorOrdinal={} provenance={} scope={} baseAdmitted={} "
                    "queueActive={} queueEpoch={} site={}",
                    TopLevelDrawSerial(), lensSourceSerial, lensSourceSequence,
                    lensSourceObject, lensSourceSite, lensSourceOrdinal,
                    lensInlineLinked ? 1 : 0, lensWindowAnchorSerial,
                    lensWindowAnchorSequence, lensWindowAnchorObject,
                    lensWindowAnchorOrdinal, lensSourceProvenance,
                    OutRunVR::GameSemantic::Name(
                        OutRunVR::GameSemantic::EffectiveScope()),
                    baseAdmitted ? 1 : 0,
                    OutRunVR::GameSemantic::QueueRenderActive() ? 1 : 0,
                    OutRunVR::GameSemantic::CurrentQueueNodeEpoch(),
                    site ? site : "unknown");
            if (!baseAdmitted)
                return E_NOTIMPL;

            const R30ScreenSpaceKind screenKind =
                R30ClassifyScreenSpacePass(device);
            if (rivalGpuProbe)
            {
                static std::atomic<std::uint64_t> rivalR30Classes{0};
                const auto n = rivalR30Classes.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if (n <= 8 || (n & (n - 1)) == 0)
                    spdlog::info(
                        "VR RIVAL R30 GPU CLASS: hits={} kind={} projected={} site={}",
                        n, static_cast<unsigned>(screenKind),
                        screenKind == R30ScreenSpaceKind::ProjectedWorldMarker2D
                            ? 1 : 0,
                        site ? site : "unknown");
            }
            // Observe only the effective semantic at the actual GPU entry.
            // Original 4056D0 may queue a CABE/C993 draw past its wrapper;
            // therefore this event NEVER attests an original object ID.
            const auto lensPhysicalScope =
                OutRunVR::GameSemantic::EffectiveScope();
            const bool lensPhysicalCandidate = Settings::VRTelemetry &&
                (lensPhysicalScope == OutRunVR::GameSemantic::RenderScope::ProjectedScreenEffect2D ||
                 lensPhysicalScope == OutRunVR::GameSemantic::RenderScope::SceneEffect);

            std::uintptr_t lensTexture0Ptr = 0;
            std::uintptr_t lensVb0Ptr = 0;
            std::uintptr_t lensIbPtr = 0;
            std::uintptr_t lensRt0Ptr = 0;
            UINT lensVb0Offset = 0;
            UINT lensVb0Stride = 0;
            DWORD lensColorWrite = 0;
            DWORD lensAlphaBlend = 0;
            DWORD lensSrcBlend = 0;
            DWORD lensDstBlend = 0;
            DWORD lensZEnable = 0;
            DWORD lensZWrite = 0;
            DWORD lensAlphaTest = 0;
            UINT lensTexWidth = 0;
            UINT lensTexHeight = 0;
            D3DFORMAT lensTexFormat = D3DFMT_UNKNOWN;
            UINT lensRtWidth = 0;
            UINT lensRtHeight = 0;
            D3DFORMAT lensRtFormat = D3DFMT_UNKNOWN;

            if (lensPhysicalCandidate)
            {
                IDirect3DBaseTexture9* lensTexture0 = nullptr;
                if (SUCCEEDED(device->GetTexture(0, &lensTexture0)) &&
                    lensTexture0)
                {
                    lensTexture0Ptr =
                        reinterpret_cast<std::uintptr_t>(lensTexture0);
                    if (lensTexture0->GetType() == D3DRTYPE_TEXTURE)
                    {
                        D3DSURFACE_DESC desc{};
                        if (SUCCEEDED(static_cast<IDirect3DTexture9*>(
                                lensTexture0)->GetLevelDesc(0, &desc)))
                        {
                            lensTexWidth = desc.Width;
                            lensTexHeight = desc.Height;
                            lensTexFormat = desc.Format;
                        }
                    }
                    lensTexture0->Release();
                }
                IDirect3DVertexBuffer9* lensVb0 = nullptr;
                if (SUCCEEDED(device->GetStreamSource(
                        0, &lensVb0, &lensVb0Offset, &lensVb0Stride)) &&
                    lensVb0)
                {
                    lensVb0Ptr = reinterpret_cast<std::uintptr_t>(lensVb0);
                    lensVb0->Release();
                }
                IDirect3DIndexBuffer9* lensIb = nullptr;
                if (SUCCEEDED(device->GetIndices(&lensIb)) && lensIb)
                {
                    lensIbPtr = reinterpret_cast<std::uintptr_t>(lensIb);
                    lensIb->Release();
                }
                IDirect3DSurface9* lensRt0 = nullptr;
                if (SUCCEEDED(device->GetRenderTarget(0, &lensRt0)) &&
                    lensRt0)
                {
                    lensRt0Ptr = reinterpret_cast<std::uintptr_t>(lensRt0);
                    D3DSURFACE_DESC desc{};
                    if (SUCCEEDED(lensRt0->GetDesc(&desc)))
                    {
                        lensRtWidth = desc.Width;
                        lensRtHeight = desc.Height;
                        lensRtFormat = desc.Format;
                    }
                    lensRt0->Release();
                }
                device->GetRenderState(
                    D3DRS_COLORWRITEENABLE, &lensColorWrite);
                device->GetRenderState(
                    D3DRS_ALPHABLENDENABLE, &lensAlphaBlend);
                device->GetRenderState(D3DRS_SRCBLEND, &lensSrcBlend);
                device->GetRenderState(D3DRS_DESTBLEND, &lensDstBlend);
                device->GetRenderState(D3DRS_ZENABLE, &lensZEnable);
                device->GetRenderState(D3DRS_ZWRITEENABLE, &lensZWrite);
                device->GetRenderState(D3DRS_ALPHATESTENABLE, &lensAlphaTest);
                static std::atomic<std::uint64_t> lensClassSamples{0};
                const auto n = lensClassSamples.fetch_add(1,
                    std::memory_order_relaxed) + 1;
                if (n <= 32 || (n & (n - 1)) == 0)
                {
                    // Query only on sampled, telemetry-enabled physical
                    // entries. The COM getter AddRefs the live VS; Release
                    // it immediately and never touch renderer state.
                    IDirect3DVertexShader9* liveVs = nullptr;
                    const HRESULT vsHr = device->GetVertexShader(&liveVs);
                    const bool shaderBound = SUCCEEDED(vsHr) && liveVs;
                    if (liveVs)
                        liveVs->Release();
                    DWORD liveFvf = 0;
                    const HRESULT fvfHr = device->GetFVF(&liveFvf);
                    spdlog::info(
                        "VR LENS R30 PHYSICAL CLASS: sample={} serial={} site={} "
                        "kind={} scope={} producer={} spriteQueue={} "
                        "vsHr=0x{:08X} vsBound={} fvfHr=0x{:08X} "
                        "fvf=0x{:08X} sourceCallSerial={} sequence={} "
                        "sourceObj=0x{:X} sourceSite={} ordinal={} "
                        "exactSourceLinked={} windowAnchorSerial={} "
                        "windowAnchorObj=0x{:X} windowAnchorOrdinal={} provenance={} "
                        "tex0=0x{:X} tex={}x{} fmt={} vb0=0x{:X} offset={} stride={} "
                        "ib=0x{:X} rt0=0x{:X} rt={}x{} rtfmt={} "
                        "colorWrite=0x{:X} alphaBlend={} srcBlend={} dstBlend={} "
                        "zEnable={} zWrite={} alphaTest={} opaqueObject=WINDOW_LINKED_ONLY",
                        n, TopLevelDrawSerial(), site ? site : "unknown",
                        static_cast<unsigned>(screenKind),
                        OutRunVR::GameSemantic::Name(lensPhysicalScope),
                        static_cast<unsigned>(
                            OutRunVR::GameSemantic::CurrentRenderProducerToken()),
                        OutRunVR::GameSemantic::QueueRenderActive() ? 1 : 0,
                        static_cast<unsigned>(vsHr), shaderBound ? 1 : 0,
                        static_cast<unsigned>(fvfHr),
                        static_cast<unsigned>(liveFvf),
                        lensSourceSerial, lensSourceSequence,
                        lensSourceObject, lensSourceSite,
                        lensSourceOrdinal, lensInlineLinked ? 1 : 0,
                        lensWindowAnchorSerial, lensWindowAnchorObject,
                        lensWindowAnchorOrdinal, lensSourceProvenance,
                        lensTexture0Ptr, lensTexWidth, lensTexHeight,
                        static_cast<unsigned>(lensTexFormat),
                        lensVb0Ptr, lensVb0Offset, lensVb0Stride, lensIbPtr,
                        lensRt0Ptr, lensRtWidth, lensRtHeight,
                        static_cast<unsigned>(lensRtFormat),
                        static_cast<unsigned>(lensColorWrite),
                        lensAlphaBlend ? 1 : 0,
                        static_cast<unsigned>(lensSrcBlend),
                        static_cast<unsigned>(lensDstBlend),
                        static_cast<unsigned>(lensZEnable),
                        lensZWrite ? 1 : 0, lensAlphaTest ? 1 : 0);
                }
            }
            if (lensPhysicalCandidate)
            {
                static std::atomic<std::uint64_t> lensPhysicalReceipts{0};
                const auto receipt = lensPhysicalReceipts.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                LARGE_INTEGER receiptQpc{};
                QueryPerformanceCounter(&receiptQpc);
                spdlog::info(
                    "VR TRACE LENS PHYSICAL CORRELATION: receipt={} qpc={} serial={} "
                    "site={} kind={} scope={} sourceCallSerial={} sequence={} "
                    "sourceObj=0x{:06X} sourceSite={} ordinal={} exactSourceLinked={} "
                    "windowAnchorSerial={} windowAnchorSequence={} "
                    "windowAnchorObj=0x{:06X} windowAnchorOrdinal={} provenance={} "
                    "tex0=0x{:X} vb0=0x{:X} ib=0x{:X} rt0=0x{:X} "
                    "pmtEntrySerial={} pmtObjectId=0x{:06X} pmtObject=0x{:X} "
                    "pmtNode=0x{:X} pmtMesh=0x{:X} pmtPass={} "
                    "correlationAuthority={} opaquePmtIdentity={}",
                    receipt, receiptQpc.QuadPart, TopLevelDrawSerial(),
                    site ? site : "unknown", static_cast<unsigned>(screenKind),
                    OutRunVR::GameSemantic::Name(lensPhysicalScope),
                    lensSourceSerial, lensSourceSequence, lensSourceObject,
                    lensSourceSite, lensSourceOrdinal,
                    lensInlineLinked ? 1 : 0, lensWindowAnchorSerial,
                    lensWindowAnchorSequence, lensWindowAnchorObject,
                    lensWindowAnchorOrdinal, lensSourceProvenance,
                    lensTexture0Ptr, lensVb0Ptr, lensIbPtr, lensRt0Ptr,
                    visualRoute.lensPmt.serial,
                    visualRoute.lensPmt.objectId,
                    visualRoute.lensPmt.object,
                    visualRoute.lensPmt.node,
                    visualRoute.lensPmt.mesh,
                    visualRoute.lensPmt.pass,
                    visualRoute.lensPmt.serial != 0
                        ? "EXACT_RETAIL_405890_404700_PMT_ENTRY"
                        : (lensInlineLinked
                            ? "INLINE_CALL_STACK_PMT_UNVERIFIED"
                            : (lensDeferredCandidate
                                ? "WINDOW_CANDIDATE_NOT_EXACT_OBJECT"
                                : "UNOWNED_PHYSICAL")),
                    visualRoute.lensPmt.serial != 0
                        ? "EXACT_405890_404700_ENTRY" : "UNVERIFIED");
                IDirect3DVertexShader9* traceVs = nullptr;
                const HRESULT traceVsHr = device->GetVertexShader(&traceVs);
                const std::uintptr_t traceVsPtr =
                    reinterpret_cast<std::uintptr_t>(traceVs);
                if (traceVs) traceVs->Release();
                DWORD traceFvf = 0;
                const HRESULT traceFvfHr = device->GetFVF(&traceFvf);
                spdlog::info(
                    "VR TRACE LENS GPU STATE FULL: serial={} site={} kind={} scope={} "
                    "producer={} queueActive={} queueEpoch={} sourceCallSerial={} sequence={} "
                    "sourceObj=0x{:06X} sourceSite={} ordinal={} exactSourceLinked={} "
                    "windowAnchorSerial={} windowAnchorSequence={} windowAnchorObj=0x{:06X} "
                    "windowAnchorOrdinal={} provenance={} vsHr=0x{:08X} vs=0x{:X} "
                    "fvfHr=0x{:08X} fvf=0x{:08X} tex0=0x{:X} tex={}x{} texFmt={} "
                    "vb0=0x{:X} vbOffset={} vbStride={} ib=0x{:X} rt0=0x{:X} "
                    "rt={}x{} rtFmt={} colorWrite=0x{:X} alphaBlend={} srcBlend={} "
                    "dstBlend={} zEnable={} zWrite={} alphaTest={} lensCentreEpoch={}",
                    TopLevelDrawSerial(), site ? site : "unknown",
                    static_cast<unsigned>(screenKind),
                    OutRunVR::GameSemantic::Name(lensPhysicalScope),
                    OutRunVR::GameSemantic::Name(
                        OutRunVR::GameSemantic::CurrentRenderProducerToken()),
                    OutRunVR::GameSemantic::QueueRenderActive() ? 1 : 0,
                    OutRunVR::GameSemantic::CurrentQueueNodeEpoch(),
                    lensSourceSerial, lensSourceSequence, lensSourceObject,
                    lensSourceSite, lensSourceOrdinal, lensInlineLinked ? 1 : 0,
                    lensWindowAnchorSerial, lensWindowAnchorSequence,
                    lensWindowAnchorObject, lensWindowAnchorOrdinal,
                    lensSourceProvenance, static_cast<unsigned>(traceVsHr),
                    traceVsPtr, static_cast<unsigned>(traceFvfHr),
                    static_cast<unsigned>(traceFvf), lensTexture0Ptr,
                    lensTexWidth, lensTexHeight,
                    static_cast<unsigned>(lensTexFormat), lensVb0Ptr,
                    lensVb0Offset, lensVb0Stride, lensIbPtr, lensRt0Ptr,
                    lensRtWidth, lensRtHeight,
                    static_cast<unsigned>(lensRtFormat),
                    static_cast<unsigned>(lensColorWrite),
                    lensAlphaBlend ? 1 : 0, static_cast<unsigned>(lensSrcBlend),
                    static_cast<unsigned>(lensDstBlend),
                    static_cast<unsigned>(lensZEnable),
                    lensZWrite ? 1 : 0, lensAlphaTest ? 1 : 0,
                    OutRunVR::GameSemantic::CurrentLensCentreCallEpoch);
                R30TraceVisualPipelineFull(
                    device, "LENS", TopLevelDrawSerial());
            }
            if (screenKind == R30ScreenSpaceKind::None)
                return E_NOTIMPL;

            // D3D state can describe a candidate shape, but it never owns it.
            // Promotion requires the canonical EXE/original-mod semantic scope.
            const auto semanticScope =
                OutRunVR::GameSemantic::EffectiveScope();
            const bool exactSceneEffect =
                semanticScope == OutRunVR::GameSemantic::RenderScope::SceneEffect ||
                OutRunVR::GameSemantic::CorroboratesProjectedScreenEffect(
                    semanticScope);
            if (screenKind == R30ScreenSpaceKind::WorldBillboard)
            {
                if (!OutRunVR::GameSemantic::CorroboratesWorld(
                        semanticScope) && !exactSceneEffect)
                    return E_NOTIMPL;
            }
            else if (screenKind ==
                R30ScreenSpaceKind::ProjectedWorldMarker2D)
            {
                if (!OutRunVR::GameSemantic::CorroboratesProjectedWorldMarker(
                        semanticScope) ||
                    !OutRunVR::GameSemantic::CurrentProjectedMarker())
                    return E_NOTIMPL;
            }
            else if (screenKind == R30ScreenSpaceKind::ScreenOverlay2D)
            {
                if (!OutRunVR::GameSemantic::CorroboratesScreenOverlay2D(
                        semanticScope))
                    return E_NOTIMPL;
            }
            else if (screenKind ==
                R30ScreenSpaceKind::ProjectedScreenEffect2D)
            {
                if (semanticScope != OutRunVR::GameSemantic::RenderScope::
                        ProjectedScreenEffect2D)
                    return E_NOTIMPL;
            }
            else if (!OutRunVR::GameSemantic::CorroboratesHud(
                         semanticScope) && !exactSceneEffect)
            {
                return E_NOTIMPL;
            }

            if (!EnsureStereoResources(device))
                return E_NOTIMPL;

            if (TrackedDepthStencil &&
                (!RightDepthSynchronized || !RightStencilSynchronized))
                TryBootstrapRightDepthFromRecentClear(device);
            if (TrackedDepthStencil && !RightDepthSynchronized &&
                DepthTestActive(device))
                return E_NOTIMPL;
            if (TrackedDepthStencil && !RightStencilSynchronized &&
                StencilTestActive(device))
                return E_NOTIMPL;

            OutRunVRRenderer::LatchedStereoFrame stereo{};
            if (!OutRunVRRenderer::GetLatchedStereoFrame(stereo) ||
                stereo.poseSequence == 0)
                return E_NOTIMPL;

            if (lensPhysicalCandidate)
                R30TraceLatchedStereoFull(
                    "LENS", TopLevelDrawSerial(), stereo);
            if (visualRoute.enabled && !visualRoute.lens)
            {
                R30TraceLatchedStereoFull(
                    visualRoute.family, TopLevelDrawSerial(), stereo);
                R30TraceVisualPipelineFull(
                    device, visualRoute.family, TopLevelDrawSerial());
            }

            // If perspective world geometry already established this Present's
            // pose sequence, screen-space correction must use that exact packet.
            if (FrameStereoPoseSequence != 0 &&
                FrameStereoPoseSequence != stereo.poseSequence)
                return E_NOTIMPL;

            float original[16]{};
            float eyeConstants[2][16]{};
            float eyeScale[2]{};
            float eyeOffset[2]{};
            if (!R30BuildScreenSpaceEyeConstants(device, stereo,
                    screenKind, original, eyeConstants,
                    eyeScale, eyeOffset))
            {
                ++R30ScreenSpaceBuildFailures;
                if (rivalGpuProbe)
                {
                    static std::atomic<std::uint64_t> rivalBuildFailed{0};
                    const auto n = rivalBuildFailed.fetch_add(
                        1, std::memory_order_relaxed) + 1;
                    if (n <= 8 || (n & (n - 1)) == 0)
                        spdlog::info(
                            "VR RIVAL R30 GPU REJECT: hits={} reason=EYE_WVP_BUILD_FAILED kind={} pose={} markerValid={}",
                            n, static_cast<unsigned>(screenKind),
                            stereo.poseSequence,
                            OutRunVR::GameSemantic::CurrentProjectedMarker()
                                ? 1 : 0);
                }
                return E_NOTIMPL;
            }

            D3DVIEWPORT9 savedViewport{};
            if (FAILED(device->GetViewport(&savedViewport)))
                return E_NOTIMPL;

            OutRunVR::D3D9ResetTrace::Snapshot lensResetTrace{};
            RECT lensPreDrawScissor{};
            bool lensPreDrawScissorValid = false;
            if (lensPhysicalCandidate)
            {
                lensResetTrace = OutRunVR::D3D9ResetTrace::Read();
                lensPreDrawScissorValid =
                    SUCCEEDED(device->GetScissorRect(&lensPreDrawScissor));
            }

            R30LensTransactionTrace lensTransaction{};
            lensTransaction.Begin(lensPhysicalCandidate, TopLevelDrawSerial(),
                stereo.poseSequence, lensSourceSerial, site);

            // The screen's first exact HUD/overlay draw is the bloom cutoff.
            // The outer hook also guards delegated draws, but this owned-eye
            // path must NOT snapshot world billboards such as the central sun
            // or non-HUD SceneEffect; world lighting still belongs to the
            // scene until an actual screen producer starts.
            const auto rightGeneration = ExternalAtomicCandidates.generation;
            const auto rightFrame = R7EyeStateFrame();
            auto rightCurrent = [&]() { return ExternalAtomicCandidates.generation == rightGeneration && R7EyeStateFrame()==rightFrame; };
            if (OutRunVR::GameSemantic::IsSkyGlowPreHudBoundary(semanticScope))
                R30CaptureSkyGlowSceneBeforeHud(device);
            if(!rightCurrent())return E_FAIL;

            // This candidate still has no native GPU Draw until the LEFT WVP
            // upload succeeds. Do not dirty R9's mono history on a clean
            // E_NOTIMPL fallthrough into the lower renderer (review 01521).
            bool leftWvpOk = false;
            {
                InternalPassScope guard;
                leftWvpOk = SetWvpOneRegisterAtATime(
                    device, eyeConstants[0]);
            }
            if(!rightCurrent())return E_FAIL;
            lensTransaction.leftWvpOk = leftWvpOk;
            if (!leftWvpOk)
            {
                bool restored = false;
                {
                    InternalPassScope guard;
                    restored = RestoreWvpOneRegisterAtATime(device, original);
                }
                if(!rightCurrent())return E_FAIL;
                lensTransaction.restoreAttempted = true;
                lensTransaction.restoreOk = restored;
                if (lensTransaction.sample) lensTransaction.post.Capture(device);
                if (!restored)
                {
                    lensTransaction.Emit("LEFT_WVP", E_FAIL);
                    if (visualRoute.enabled && !visualRoute.lens)
                        spdlog::info(
                            "VR TRACE RESULT SCREENSPACE REJECT FULL: serial={} family={} "
                            "site={} producer={} queued={} node=0x{:X} epoch={} "
                            "reason=LEFT_WVP_RESTORE_FAILED restore=0",
                            TopLevelDrawSerial(), visualRoute.family,
                            site ? site : "unknown",
                            OutRunVR::GameSemantic::Name(
                                visualRoute.command.producer),
                            visualRoute.command.queued ? 1 : 0,
                            reinterpret_cast<std::uintptr_t>(
                                visualRoute.command.queueNode),
                            visualRoute.command.queueEpoch);
                    R9Poison(OutRunVR::StereoFailureRestoreFailed,
                        "R30/HUD-left-WVP-rollback");
                    R30ArmSafeFallback();
                    return E_FAIL;
                }
                lensTransaction.Emit("LEFT_WVP", E_NOTIMPL);
                if (visualRoute.enabled && !visualRoute.lens)
                    spdlog::info(
                        "VR TRACE RESULT SCREENSPACE REJECT FULL: serial={} family={} "
                        "site={} producer={} queued={} node=0x{:X} epoch={} "
                        "reason=LEFT_WVP_REJECT restore={}",
                        TopLevelDrawSerial(), visualRoute.family,
                        site ? site : "unknown",
                        OutRunVR::GameSemantic::Name(
                            visualRoute.command.producer),
                        visualRoute.command.queued ? 1 : 0,
                        reinterpret_cast<std::uintptr_t>(
                            visualRoute.command.queueNode),
                        visualRoute.command.queueEpoch,
                        restored ? 1 : 0);
                return E_NOTIMPL;
            }

            // The first physical LEFT Draw is now imminent: from this point
            // the R30-owned path has no independent mono-shadow backup.
            R9NoteStereoDrawWithoutMonoBackup();
            if (LeftDrawMayWriteDepth(device) ||
                LeftDrawMayWriteStencil(device))
                R9NoteMainDepthContentWrite();

            R7NativeOuterRasterScope nativeOuter;
            if(!nativeOuter.CaptureClip(device,savedViewport)||!rightCurrent())return E_FAIL;
            if (lensTransaction.sample) lensTransaction.left.Capture(device);
            if(!rightCurrent())return E_FAIL;
            lensTransaction.leftDrawAttempted = true;
            const HRESULT leftHr = actualDraw();
            if(!rightCurrent())return leftHr;
            lensTransaction.leftDrawHr = leftHr;
            if (FAILED(leftHr))
            {
                bool restored = false;
                {
                    InternalPassScope guard;
                    restored = RestoreWvpOneRegisterAtATime(device, original);
                }
                if(!rightCurrent())return leftHr;
                lensTransaction.restoreAttempted = true;
                lensTransaction.restoreOk = restored;
                if (lensTransaction.sample) lensTransaction.post.Capture(device);
                if(!rightCurrent())return leftHr;
                lensTransaction.Emit("LEFT_DRAW", leftHr);
                if (visualRoute.enabled && !visualRoute.lens)
                {
                    LARGE_INTEGER resultQpc{};
                    QueryPerformanceCounter(&resultQpc);
                    spdlog::info(
                        "VR TRACE RESULT SCREENSPACE LEFT FAILURE FULL: qpc={} "
                        "serial={} family={} site={} kind={} producer={} queued={} "
                        "node=0x{:X} epoch={} pose={} leftAttempted={} "
                        "left=0x{:08X} restore={} resultRoute=SHADER_C64_SCREENSPACE",
                        resultQpc.QuadPart, TopLevelDrawSerial(),
                        visualRoute.family, site ? site : "unknown",
                        static_cast<unsigned>(screenKind),
                        OutRunVR::GameSemantic::Name(
                            visualRoute.command.producer),
                        visualRoute.command.queued ? 1 : 0,
                        reinterpret_cast<std::uintptr_t>(
                            visualRoute.command.queueNode),
                        visualRoute.command.queueEpoch, stereo.poseSequence,
                        lensTransaction.leftDrawAttempted ? 1 : 0,
                        static_cast<unsigned>(leftHr),
                        restored ? 1 : 0);
                }
                if (lensPhysicalCandidate)
                {
                    LARGE_INTEGER physicalQpc{};
                    QueryPerformanceCounter(&physicalQpc);
                    spdlog::info(
                        "VR TRACE LENS PHYSICAL LEFT FAILURE: serial={} pose={} "
                        "site={} sourceCallSerial={} sequence={} sourceObj=0x{:X} "
                        "sourceSite={} ordinal={} exactInline={} windowAnchorSerial={} "
                        "windowAnchorSequence={} windowAnchorObj=0x{:X} "
                        "windowAnchorOrdinal={} correlationAuthority={} "
                        "leftAttempted={} leftHr=0x{:08X} restore={} "
                        "tex0=0x{:X} vb0=0x{:X} ib=0x{:X} entryRT=0x{:X} "
                        "qpc={} thread={} opaqueFlushSerial={} opaqueFlushOrigin={} "
                        "opaquePatchCount={} opaquePatchHash=0x{:016X} "
                        "pmtEntrySerial={} pmtObjectId=0x{:06X} pmtObject=0x{:X} "
                        "pmtNode=0x{:X} pmtMesh=0x{:X} pmtPass={} "
                        "opaquePmtIdentity={} "
                        "evidence=FAILED_LEFT_NATIVE_DRAW_NOT_PIXEL_PROOF",
                        TopLevelDrawSerial(), stereo.poseSequence,
                        site ? site : "unknown", lensSourceSerial,
                        lensSourceSequence, lensSourceObject, lensSourceSite,
                        lensSourceOrdinal, lensInlineLinked ? 1 : 0,
                        lensWindowAnchorSerial, lensWindowAnchorSequence,
                        lensWindowAnchorObject, lensWindowAnchorOrdinal,
                        visualRoute.lensPmt.serial != 0
                            ? "EXACT_RETAIL_405890_404700_PMT_ENTRY"
                            : (lensInlineLinked
                                ? "INLINE_CALL_STACK_PMT_UNVERIFIED"
                                : (lensWindowAnchorSerial != 0
                                    ? "WINDOW_CANDIDATE_NOT_EXACT_OBJECT" : "NONE")),
                        lensTransaction.leftDrawAttempted ? 1 : 0,
                        static_cast<unsigned>(leftHr), restored ? 1 : 0,
                        lensTexture0Ptr, lensVb0Ptr, lensIbPtr, lensRt0Ptr,
                        physicalQpc.QuadPart, GetCurrentThreadId(),
                        visualRoute.lensOpaque.serial,
                        OutRunVR::GameSemantic::Name(
                            visualRoute.lensOpaque.origin),
                        visualRoute.lensOpaque.patchCount,
                        static_cast<unsigned long long>(
                            visualRoute.lensOpaque.patchLedgerHash),
                        visualRoute.lensPmt.serial,
                        visualRoute.lensPmt.objectId,
                        visualRoute.lensPmt.object,
                        visualRoute.lensPmt.node,
                        visualRoute.lensPmt.mesh,
                        visualRoute.lensPmt.pass,
                        visualRoute.lensPmt.serial != 0
                            ? "EXACT_405890_404700_ENTRY" : "UNVERIFIED");
                }
                R9Poison(OutRunVR::StereoFailureLeftDrawFailed,
                    site, leftHr);
                if (!restored)
                    NoteRestoreFailure("R30 HUD left draw c64");
                R30ArmSafeFallback();
                return leftHr;
            }

            IDirect3DSurface9* savedRt = TrackedRenderTarget;
            IDirect3DSurface9* savedDepth = TrackedDepthStencil;
            std::uintptr_t lensLeftRtPtr = 0;
            std::uintptr_t lensRightRtPtr = 0;
            UINT lensLeftRtWidth = 0;
            UINT lensLeftRtHeight = 0;
            UINT lensRightRtWidth = 0;
            UINT lensRightRtHeight = 0;
            D3DFORMAT lensLeftRtFormat = D3DFMT_UNKNOWN;
            D3DFORMAT lensRightRtFormat = D3DFMT_UNKNOWN;
            if (lensPhysicalCandidate)
            {
                if (savedRt)
                {
                    lensLeftRtPtr = reinterpret_cast<std::uintptr_t>(savedRt);
                    D3DSURFACE_DESC desc{};
                    if (SUCCEEDED(savedRt->GetDesc(&desc)))
                    {
                        lensLeftRtWidth = desc.Width;
                        lensLeftRtHeight = desc.Height;
                        lensLeftRtFormat = desc.Format;
                    }
                }
                if (rightCurrent() && RightEyeSurface)
                {
                    lensRightRtPtr =
                        reinterpret_cast<std::uintptr_t>(RightEyeSurface);
                    D3DSURFACE_DESC desc{};
                    if (SUCCEEDED(RightEyeSurface->GetDesc(&desc)))
                    {
                        lensRightRtWidth = desc.Width;
                        lensRightRtHeight = desc.Height;
                        lensRightRtFormat = desc.Format;
                    }
                }
            }
            HRESULT rightHr = D3D_OK;
            OutRunVR::StereoFailureReason rightFailure =
                OutRunVR::StereoFailureRightStateFailed;
            bool restoreOk = true;
            {
                InternalPassScope guard;
                lensTransaction.rightStage = "RIGHT_RT";
                rightHr = rightCurrent() ? SetRenderTargetHook.stdcall<HRESULT>(
                    device, 0u, RightEyeSurface) : E_FAIL;
                if (SUCCEEDED(rightHr) && rightCurrent())
                {
                    lensTransaction.rightStage = "RIGHT_DEPTH";
                    rightHr = SetDepthStencilSurfaceHook.stdcall<HRESULT>(
                        device, TrackedDepthStencil ? RightEyeDepth : nullptr);
                }
                if (SUCCEEDED(rightHr) && rightCurrent())
                {
                    lensTransaction.rightStage = "RIGHT_VIEWPORT";
                    rightHr = device->SetViewport(&savedViewport);
                }
                if (SUCCEEDED(rightHr) && rightCurrent())
                {
                    lensTransaction.rightStage = "RIGHT_WVP";
                    lensTransaction.rightWvpAttempted = true;
                    lensTransaction.rightWvpOk =
                        SetWvpOneRegisterAtATime(device, eyeConstants[1]);
                    if (!lensTransaction.rightWvpOk)
                    {
                        rightFailure =
                            OutRunVR::StereoFailureRightWvpUploadFailed;
                        rightHr = E_FAIL;
                    }
                }
                if(SUCCEEDED(rightHr)&&rightCurrent()&&
                    !nativeOuter.ApplyClip(device,RightEyeSurface,
                        savedDepth?RightEyeDepth:nullptr,savedViewport))
                    rightHr=E_FAIL;
                if (SUCCEEDED(rightHr) && rightCurrent())
                {
                    rightFailure = OutRunVR::StereoFailureRightDrawFailed;
                    lensTransaction.rightStage = "RIGHT_DRAW";
                    if (lensTransaction.sample) lensTransaction.right.Capture(device);
                    if (rightCurrent()) {
                        lensTransaction.rightDrawAttempted = true;
                        rightHr = actualDraw();
                    } else rightHr = E_FAIL;
                    lensTransaction.rightDrawHr = rightHr;
                }
                if (!rightCurrent()) rightHr = E_FAIL;
                lensTransaction.rightResultHr = rightHr;
                restoreOk = RestoreRightPassState(device, savedRt, savedDepth,
                    savedViewport, original, true, rightGeneration,rightFrame);
                if(!rightCurrent()||!nativeOuter.ApplyClip(device,savedRt,savedDepth,savedViewport))
                    restoreOk=false;
                lensTransaction.restoreAttempted = true;
                lensTransaction.restoreOk = restoreOk;
                if (rightCurrent() && lensTransaction.sample) lensTransaction.post.Capture(device);
            }
            bool nativeWvpRestored=restoreOk;
            if(nativeOuter.Active()&&nativeWvpRestored&&nativeOuter.Current()){
                const auto serial=R7AuxiliaryContentSerial;
                float restoredWvp[16]{};
                nativeWvpRestored=SUCCEEDED(device->GetVertexShaderConstantF(
                    OutRunWvpRegister,restoredWvp,OutRunWvpRegisterCount))&&
                    nativeOuter.ReadbackCurrent(serial)&&std::memcmp(restoredWvp,original,sizeof(restoredWvp))==0;
            }
            nativeOuter.Complete(SUCCEEDED(rightHr)&&nativeWvpRestored,device,savedRt,savedDepth,savedViewport);
            if(!rightCurrent())return leftHr;
            lensTransaction.Emit(lensTransaction.rightStage, leftHr);

            if (visualRoute.enabled && !visualRoute.lens)
            {
                LARGE_INTEGER resultQpc{};
                QueryPerformanceCounter(&resultQpc);
                spdlog::info(
                    "VR TRACE RESULT SCREENSPACE EYES FULL: qpc={} serial={} family={} "
                    "site={} kind={} producer={} queued={} node=0x{:X} epoch={} pose={} "
                    "leftAttempted={} left=0x{:08X} rightAttempted={} "
                    "right=0x{:08X} rightStage={} rightWvpAttempted={} "
                    "rightWvpOk={} restore={} resultRoute=SHADER_C64_SCREENSPACE",
                    resultQpc.QuadPart, TopLevelDrawSerial(),
                    visualRoute.family, site ? site : "unknown",
                    static_cast<unsigned>(screenKind),
                    OutRunVR::GameSemantic::Name(
                        visualRoute.command.producer),
                    visualRoute.command.queued ? 1 : 0,
                    reinterpret_cast<std::uintptr_t>(
                        visualRoute.command.queueNode),
                    visualRoute.command.queueEpoch, stereo.poseSequence,
                    lensTransaction.leftDrawAttempted ? 1 : 0,
                    static_cast<unsigned>(leftHr),
                    lensTransaction.rightDrawAttempted ? 1 : 0,
                    static_cast<unsigned>(rightHr),
                    lensTransaction.rightStage
                        ? lensTransaction.rightStage : "NONE",
                    lensTransaction.rightWvpAttempted ? 1 : 0,
                    lensTransaction.rightWvpOk ? 1 : 0,
                    restoreOk ? 1 : 0);
            }

            // Post-native-draw lens receipt belongs here, inside the exact
            // R30 screen-space transaction where source provenance, both eye
            // attempts and restore state are all simultaneously in scope.
            if (lensPhysicalCandidate)
            {
                static std::atomic<std::uint64_t> lensPhysicalResultSamples{0};
                const auto physicalSample = lensPhysicalResultSamples.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                const bool lensPairComplete =
                    lensTransaction.leftDrawAttempted &&
                    lensTransaction.rightDrawAttempted &&
                    SUCCEEDED(leftHr) && SUCCEEDED(rightHr) &&
                    lensTransaction.restoreOk;
                if (physicalSample <= 64 ||
                    (physicalSample & (physicalSample - 1)) == 0 ||
                    !lensPairComplete ||
                    lensSourceSerial != 0 ||
                    lensWindowAnchorSerial != 0)
                {
                    LARGE_INTEGER physicalQpc{};
                    QueryPerformanceCounter(&physicalQpc);
                    spdlog::info(
                        "VR TRACE LENS PHYSICAL RESULT FULL: sample={} serial={} pose={} "
                        "site={} sourceCallSerial={} sequence={} sourceObj=0x{:X} "
                        "sourceSite={} ordinal={} exactInline={} windowAnchorSerial={} "
                        "windowAnchorSequence={} windowAnchorObj=0x{:X} "
                        "windowAnchorOrdinal={} correlationAuthority={} "
                        "leftAttempted={} leftHr=0x{:08X} rightAttempted={} "
                        "rightHr=0x{:08X} restore={} pairComplete={} "
                        "rightStage={} rightWvpAttempted={} rightWvpOk={} "
                        "tex0=0x{:X} vb0=0x{:X} ib=0x{:X} entryRT=0x{:X} "
                        "leftRT=0x{:X} leftRt={}x{} leftRtFmt={} "
                        "rightRT=0x{:X} rightRt={}x{} rightRtFmt={} "
                        "qpc={} thread={} opaqueFlushSerial={} opaqueFlushOrigin={} "
                        "opaquePatchCount={} opaquePatchHash=0x{:016X} "
                        "pmtEntrySerial={} pmtObjectId=0x{:06X} pmtObject=0x{:X} "
                        "pmtNode=0x{:X} pmtMesh=0x{:X} pmtPass={} "
                        "opaquePmtIdentity={} evidence=POST_NATIVE_DRAW_NOT_PIXEL_PROOF",
                        physicalSample, TopLevelDrawSerial(), stereo.poseSequence,
                        site ? site : "unknown", lensSourceSerial,
                        lensSourceSequence, lensSourceObject, lensSourceSite,
                        lensSourceOrdinal, lensInlineLinked ? 1 : 0,
                        lensWindowAnchorSerial, lensWindowAnchorSequence,
                        lensWindowAnchorObject, lensWindowAnchorOrdinal,
                        visualRoute.lensPmt.serial != 0
                            ? "EXACT_RETAIL_405890_404700_PMT_ENTRY"
                            : (lensInlineLinked
                                ? "INLINE_CALL_STACK_PMT_UNVERIFIED"
                                : (lensWindowAnchorSerial != 0
                                    ? "WINDOW_CANDIDATE_NOT_EXACT_OBJECT" : "NONE")),
                        lensTransaction.leftDrawAttempted ? 1 : 0,
                        static_cast<unsigned>(leftHr),
                        lensTransaction.rightDrawAttempted ? 1 : 0,
                        static_cast<unsigned>(rightHr), restoreOk ? 1 : 0,
                        lensPairComplete ? 1 : 0,
                        lensTransaction.rightStage ? lensTransaction.rightStage : "NONE",
                        lensTransaction.rightWvpAttempted ? 1 : 0,
                        lensTransaction.rightWvpOk ? 1 : 0,
                        lensTexture0Ptr, lensVb0Ptr, lensIbPtr, lensRt0Ptr,
                        lensLeftRtPtr, lensLeftRtWidth, lensLeftRtHeight,
                        static_cast<unsigned>(lensLeftRtFormat),
                        lensRightRtPtr, lensRightRtWidth, lensRightRtHeight,
                        static_cast<unsigned>(lensRightRtFormat),
                        physicalQpc.QuadPart, GetCurrentThreadId(),
                        visualRoute.lensOpaque.serial,
                        OutRunVR::GameSemantic::Name(
                            visualRoute.lensOpaque.origin),
                        visualRoute.lensOpaque.patchCount,
                        static_cast<unsigned long long>(
                            visualRoute.lensOpaque.patchLedgerHash),
                        visualRoute.lensPmt.serial,
                        visualRoute.lensPmt.objectId,
                        visualRoute.lensPmt.object,
                        visualRoute.lensPmt.node,
                        visualRoute.lensPmt.mesh,
                        visualRoute.lensPmt.pass,
                        visualRoute.lensPmt.serial != 0
                            ? "EXACT_405890_404700_ENTRY" : "UNVERIFIED");
                }
            }

            // Observational L/R receipt for this specific R30 transaction.
            // Equal c64 matrices may be correct for a directional infinity
            // sun; native eye targets alone do not establish flare origin.
            if (lensPhysicalCandidate)
            {
                auto lensMatrixHash = [](const float* values) noexcept
                {
                    const auto* bytes =
                        reinterpret_cast<const unsigned char*>(values);
                    std::uint64_t hash = 1469598103934665603ull;
                    for (unsigned i = 0; i < sizeof(float) * 16; ++i)
                    {
                        hash ^= bytes[i];
                        hash *= 1099511628211ull;
                    }
                    return hash;
                };
                const std::uint64_t originalWvpHash =
                    lensMatrixHash(original);
                const std::uint64_t leftWvpHash =
                    lensMatrixHash(eyeConstants[0]);
                const std::uint64_t rightWvpHash =
                    lensMatrixHash(eyeConstants[1]);
                const bool resetViewportProof =
                    lensResetTrace.readStable &&
                    lensResetTrace.resetSerial != 0 &&
                    lensResetTrace.has(
                        OutRunVR::D3D9ResetTrace::ResetSucceeded) &&
                    lensResetTrace.has(
                        OutRunVR::D3D9ResetTrace::ViewportValid);
                const bool resetViewportExtentMatchesPre =
                    resetViewportProof &&
                    lensResetTrace.viewportWidth == savedViewport.Width &&
                    lensResetTrace.viewportHeight == savedViewport.Height;
                const bool resetViewportRectMatchesPre =
                    resetViewportExtentMatchesPre &&
                    lensResetTrace.viewportX == savedViewport.X &&
                    lensResetTrace.viewportY == savedViewport.Y;
                const bool resetScissorMatchesPre =
                    lensResetTrace.readStable &&
                    lensResetTrace.has(
                        OutRunVR::D3D9ResetTrace::ScissorValid) &&
                    lensPreDrawScissorValid &&
                    lensResetTrace.scissorLeft == lensPreDrawScissor.left &&
                    lensResetTrace.scissorTop == lensPreDrawScissor.top &&
                    lensResetTrace.scissorRight == lensPreDrawScissor.right &&
                    lensResetTrace.scissorBottom == lensPreDrawScissor.bottom;
                static std::atomic<std::uint64_t> lensEyeSamples{0};
                const auto n = lensEyeSamples.fetch_add(1,
                    std::memory_order_relaxed) + 1;
                if (n <= 32 || (n & (n - 1)) == 0)
                    spdlog::info(
                        "VR LENS R30 PHYSICAL EYES: sample={} serial={} site={} "
                        "kind={} scope={} pose={} cameraSyncedLate={} "
                        "leftHr=0x{:08X} rightHr=0x{:08X} restore={} "
                        "wvpEqual={} wvpT_L={:.5f},{:.5f},{:.5f} "
                        "wvpT_R={:.5f},{:.5f},{:.5f} "
                        "rawWvpHash=0x{:016X} leftWvpHash=0x{:016X} "
                        "rightWvpHash=0x{:016X} sourceCallSerial={} "
                        "sequence={} sourceObj=0x{:X} sourceSite={} ordinal={} "
                        "exactSourceLinked={} windowAnchorSerial={} "
                        "windowAnchorObj=0x{:X} windowAnchorOrdinal={} provenance={} "
                        "tex0=0x{:X} vb0=0x{:X} ib=0x{:X} "
                        "colorWrite=0x{:X} "
                        "leftRT=0x{:X} leftRTDesc={}x{}:{} "
                        "rightRT=0x{:X} rightRTDesc={}x{}:{} sameRT={} "
                        "preViewport={},{},{}x{} preScissorValid={} "
                        "preScissor={},{},{},{} "
                        "resetTraceSchema=3 resetEpoch={} resetQpc={} resetFlags=0x{:X} "
                        "resetSnapshotStable={} resetRequested={}x{} "
                        "resetEffective={}x{} resetActual={}x{} "
                        "resetViewport={},{},{}x{} "
                        "resetViewportExtentMatchesPre={} "
                        "resetViewportRectMatchesPre={} resetScissorMatchesPre={} "
                        "eyeRT=LEFT_RIGHT_TRANSACTION",
                        n, TopLevelDrawSerial(), site ? site : "unknown",
                        static_cast<unsigned>(screenKind),
                        OutRunVR::GameSemantic::Name(lensPhysicalScope),
                        stereo.poseSequence,
                        OutRunVRRenderer::GetLastRawGameWvpCameraSynced() ? 1 : 0,
                        static_cast<unsigned>(leftHr),
                        static_cast<unsigned>(rightHr), restoreOk ? 1 : 0,
                        std::memcmp(eyeConstants[0], eyeConstants[1],
                            sizeof(eyeConstants[0])) == 0 ? 1 : 0,
                        eyeConstants[0][12], eyeConstants[0][13],
                        eyeConstants[0][14], eyeConstants[1][12],
                        eyeConstants[1][13], eyeConstants[1][14],
                        originalWvpHash, leftWvpHash, rightWvpHash,
                        lensSourceSerial, lensSourceSequence,
                        lensSourceObject, lensSourceSite,
                        lensSourceOrdinal, lensInlineLinked ? 1 : 0,
                        lensWindowAnchorSerial, lensWindowAnchorObject,
                        lensWindowAnchorOrdinal, lensSourceProvenance,
                        lensTexture0Ptr, lensVb0Ptr, lensIbPtr,
                        static_cast<unsigned>(lensColorWrite),
                        lensLeftRtPtr, lensLeftRtWidth, lensLeftRtHeight,
                        static_cast<unsigned>(lensLeftRtFormat),
                        lensRightRtPtr, lensRightRtWidth, lensRightRtHeight,
                        static_cast<unsigned>(lensRightRtFormat),
                        lensLeftRtPtr != 0 &&
                            lensLeftRtPtr == lensRightRtPtr ? 1 : 0,
                        savedViewport.X, savedViewport.Y,
                        savedViewport.Width, savedViewport.Height,
                        lensPreDrawScissorValid ? 1 : 0,
                        lensPreDrawScissor.left, lensPreDrawScissor.top,
                        lensPreDrawScissor.right, lensPreDrawScissor.bottom,
                        lensResetTrace.resetSerial, lensResetTrace.qpc,
                        lensResetTrace.flags,
                        lensResetTrace.readStable ? 1 : 0,
                        lensResetTrace.requestedWidth,
                        lensResetTrace.requestedHeight,
                        lensResetTrace.effectiveWidth,
                        lensResetTrace.effectiveHeight,
                        lensResetTrace.actualWidth,
                        lensResetTrace.actualHeight,
                        lensResetTrace.viewportX,
                        lensResetTrace.viewportY,
                        lensResetTrace.viewportWidth,
                        lensResetTrace.viewportHeight,
                        resetViewportExtentMatchesPre ? 1 : 0,
                        resetViewportRectMatchesPre ? 1 : 0,
                        resetScissorMatchesPre ? 1 : 0);
            }

            if (lensPhysicalCandidate)
                spdlog::info(
                    "VR TRACE LENS MATRIX FULL: serial={} pose={} "
                    "raw=[{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g}] "
                    "left=[{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g}] "
                    "right=[{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g}]",
                    TopLevelDrawSerial(), stereo.poseSequence,
                    original[0],original[1],original[2],original[3],
                    original[4],original[5],original[6],original[7],
                    original[8],original[9],original[10],original[11],
                    original[12],original[13],original[14],original[15],
                    eyeConstants[0][0],eyeConstants[0][1],eyeConstants[0][2],eyeConstants[0][3],
                    eyeConstants[0][4],eyeConstants[0][5],eyeConstants[0][6],eyeConstants[0][7],
                    eyeConstants[0][8],eyeConstants[0][9],eyeConstants[0][10],eyeConstants[0][11],
                    eyeConstants[0][12],eyeConstants[0][13],eyeConstants[0][14],eyeConstants[0][15],
                    eyeConstants[1][0],eyeConstants[1][1],eyeConstants[1][2],eyeConstants[1][3],
                    eyeConstants[1][4],eyeConstants[1][5],eyeConstants[1][6],eyeConstants[1][7],
                    eyeConstants[1][8],eyeConstants[1][9],eyeConstants[1][10],eyeConstants[1][11],
                    eyeConstants[1][12],eyeConstants[1][13],eyeConstants[1][14],eyeConstants[1][15]);

            // Only a submitted RIGHT Draw with the original state restored
            // completes a physical stereo pair. The existing failure path
            // still poisons the frame and retains the LEFT HRESULT.
            const bool pairComplete = SUCCEEDED(rightHr) && restoreOk;
            if (pairComplete)
            {
                FrameHadDuplicatedDraw = true;
                ++DuplicatedDraws;
                ++NonWorldDuplicatedDraws;
                ++R30SafeTwoEyeDraws;
                ++R30ScreenSpaceFovDraws;
                if (screenKind == R30ScreenSpaceKind::Hud2D)
                    ++R30Hud2DDraws;
                else if (screenKind == R30ScreenSpaceKind::PerspectiveHud)
                    ++R30PerspectiveHudDraws;
                else if (screenKind == R30ScreenSpaceKind::WorldBillboard ||
                         screenKind == R30ScreenSpaceKind::ProjectedWorldMarker2D)
                    ++R30WorldBillboardDraws;

                if (!R30FirstScreenSpaceLogged)
                {
                    R30FirstScreenSpaceLogged = true;
                    spdlog::info(
                        "VR R30 HUD: asymmetric-FOV convergence correction ACTIVE; common-centre offset[L/R]={:.4f}/{:.4f} hudScale={:.2f} sourceOverTarget={:.3f}",
                        eyeOffset[0], eyeOffset[1], R30HudScaleValue(),
                        R30HudAspectCompensation(stereo));
                }
            }
            if (screenKind == R30ScreenSpaceKind::ProjectedScreenEffect2D)
            {
                const bool exactC993ProjectedSource =
                    lensInlineLinked && lensSourceSerial != 0 &&
                    (lensSourceObject == 0x570002u ||
                     lensSourceObject == 0x570006u ||
                     lensSourceObject == 0x57000Fu ||
                     lensSourceObject == 0x570010u);
                if (Settings::VRTelemetry &&
                    !OutRunVR::GameSemantic::QueueRenderActive() &&
                    exactC993ProjectedSource)
                {
                    static std::uint64_t centreDraws = 0;
                    const auto n = ++centreDraws;
                    if (n <= 8 || (n & (n - 1)) == 0)
                        spdlog::info(
                            "VR LENS C993 RAY EYES: pose={} draw={} "
                            "sourceCallSerial={} sourceObj=0x{:06X} sourceSite={} ordinal={} "
                            "left=0x{:08X} right=0x{:08X} restore={} "
                            "cameraSyncedLate={} hits={} "
                            "mode=ASYMMETRIC_FOV_PROJECTED_RAY_ZERO_IPD",
                            stereo.poseSequence, TopLevelDrawSerial(),
                            lensSourceSerial, lensSourceObject,
                            lensSourceSite, lensSourceOrdinal,
                            static_cast<unsigned>(leftHr),
                            static_cast<unsigned>(rightHr), restoreOk ? 1 : 0,
                            OutRunVRRenderer::GetLastRawGameWvpCameraSynced()
                                ? 1 : 0, n);
                }
                static bool firstProjectedScreenEffectLogged = false;
                if (pairComplete && !firstProjectedScreenEffectLogged)
                {
                    firstProjectedScreenEffectLogged = true;
                    spdlog::info(
                        "VR R69 FLARE FIX: complete projected-screen flare family uses head-corrected centre-eye mono fusion in both eyes");
                }
            }
            if (pairComplete && screenKind == R30ScreenSpaceKind::WorldBillboard &&
                !R30FirstFlatPerspectiveLogged)
            {
                R30FirstFlatPerspectiveLogged = true;
                spdlog::info(
                    "VR R30 FLAT EFFECT: depth-disabled alpha perspective overlay is world-locked on a finite virtual plane; R45 spatial vehicle/rank billboards use corrected outer-hook c64 ownership and rebuild stock WorldView with head+eye transform");
            }
            if (pairComplete && screenKind == R30ScreenSpaceKind::PerspectiveHud &&
                !R30FirstPerspectiveHudLogged)
            {
                R30FirstPerspectiveHudLogged = true;
                spdlog::info(
                    "VR R45 PERSPECTIVE HUD: outer-hook draw serial fixed; 6th/6 and flat white overlays use the raw game c64 before stereo head correction, then uniform HudScale on the world-locked finite HUD plane");
            }

            if (rivalGpuProbe)
            {
                static std::atomic<std::uint64_t> rivalStereoCompletions{0};
                const auto n = rivalStereoCompletions.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if (n <= 8 || (n & (n - 1)) == 0)
                    spdlog::info(
                        "VR RIVAL R30 GPU EYES: hits={} kind={} left=0x{:08X} right=0x{:08X} restore={} pose={} site={}",
                        n, static_cast<unsigned>(screenKind),
                        static_cast<unsigned>(leftHr),
                        static_cast<unsigned>(rightHr),
                        restoreOk ? 1 : 0, stereo.poseSequence,
                        site ? site : "unknown");
            }
            if (FAILED(rightHr))
            {
                FrameRightDrawFailed = true;
                InvalidateRightDepthStencilIfLeftMayWrite(device);
                R9Poison(rightFailure, site, rightHr);
                R30ArmSafeFallback();
            }
            if (!restoreOk)
            {
                InvalidateRightDepthStencilIfLeftMayWrite(device);
                NoteRestoreFailure("R30 HUD right-eye draw");
                R30ArmSafeFallback();
            }
            return leftHr;
        }

        template <typename ActualDraw, typename R29Draw>
        HRESULT R30GuardScreenSpace(IDirect3DDevice9* device,
            ActualDraw&& actualDraw, R29Draw&& r29Draw,
            const char* site)
        {
            const HRESULT hr = R30TryScreenSpaceFovDraw(
                device, std::forward<ActualDraw>(actualDraw), site);
            if (hr != E_NOTIMPL)
                return hr;
            const auto lensFallbackScope =
                OutRunVR::GameSemantic::EffectiveScope();
            if (Settings::VRTelemetry &&
                (lensFallbackScope == OutRunVR::GameSemantic::RenderScope::ProjectedScreenEffect2D ||
                 lensFallbackScope == OutRunVR::GameSemantic::RenderScope::SceneEffect))
            {
                spdlog::info(
                    "VR TRACE LENS LOWER FALLBACK FULL: serial={} site={} scope={} "
                    "producer={} queueActive={} queueEpoch={} reason=R30_NOT_ADMITTED",
                    TopLevelDrawSerial(), site ? site : "unknown",
                    OutRunVR::GameSemantic::Name(lensFallbackScope),
                    OutRunVR::GameSemantic::Name(
                        OutRunVR::GameSemantic::CurrentRenderProducerToken()),
                    OutRunVR::GameSemantic::QueueRenderActive() ? 1 : 0,
                    OutRunVR::GameSemantic::CurrentQueueNodeEpoch());
                static std::atomic<std::uint64_t> lensLowerSamples{0};
                const auto n = lensLowerSamples.fetch_add(1,
                    std::memory_order_relaxed) + 1;
                if (n <= 32 || (n & (n - 1)) == 0)
                    spdlog::info(
                        "VR LENS R30 LOWER FALLBACK: sample={} serial={} "
                        "site={} scope={} reason=R30_NOT_ADMITTED "
                        "lowerActualDraw=NOT_YET_OBSERVED object=UNLINKED",
                        n, TopLevelDrawSerial(), site ? site : "unknown",
                        OutRunVR::GameSemantic::Name(lensFallbackScope));
            }
            const auto lowerVisual = R30CaptureVisualRouteTrace();
            std::uintptr_t lowerTex0Ptr = 0;
            std::uintptr_t lowerRt0Ptr = 0;
            if (lowerVisual.enabled && device)
            {
                IDirect3DBaseTexture9* texture0 = nullptr;
                if (SUCCEEDED(device->GetTexture(0, &texture0)) && texture0)
                {
                    lowerTex0Ptr =
                        reinterpret_cast<std::uintptr_t>(texture0);
                    texture0->Release();
                }
                IDirect3DSurface9* rt0 = nullptr;
                if (SUCCEEDED(device->GetRenderTarget(0, &rt0)) && rt0)
                {
                    lowerRt0Ptr =
                        reinterpret_cast<std::uintptr_t>(rt0);
                    rt0->Release();
                }
            }
            ++R30ScreenSpaceFallbacks;
            const HRESULT lowerHr = r29Draw();
            if (lowerVisual.enabled)
            {
                const bool inlineLinked =
                    lowerVisual.lensInline.sourceSerial != 0;
                const bool deferredCandidate =
                    !inlineLinked &&
                    lowerVisual.lensDeferred.sourceSerial != 0;
                LARGE_INTEGER lowerQpc{};
                QueryPerformanceCounter(&lowerQpc);
                spdlog::info(
                    "VR TRACE VISUAL LOWER PHYSICAL RESULT FULL: qpc={} serial={} "
                    "family={} site={} producer={} scope={} queued={} node=0x{:X} "
                    "epoch={} hr=0x{:08X} tex0=0x{:X} rt0=0x{:X} "
                    "sourceCallSerial={} sequence={} sourceObj=0x{:06X} "
                    "sourceSite={} ordinal={} windowAnchorSerial={} "
                    "windowAnchorSequence={} windowAnchorObj=0x{:06X} "
                    "windowAnchorOrdinal={} sourceAuthority={} "
                    "opaqueFlushSerial={} opaqueFlushOrigin={} opaquePatchCount={} "
                    "opaquePatchHash=0x{:016X} pmtEntrySerial={} "
                    "pmtObjectId=0x{:06X} pmtObject=0x{:X} pmtNode=0x{:X} "
                    "pmtMesh=0x{:X} pmtPass={} opaquePmtIdentity={} "
                    "resultRoute=R29_FALLBACK",
                    lowerQpc.QuadPart, TopLevelDrawSerial(),
                    lowerVisual.family, site ? site : "unknown",
                    OutRunVR::GameSemantic::Name(
                        lowerVisual.command.producer),
                    OutRunVR::GameSemantic::Name(
                        lowerVisual.command.scope),
                    lowerVisual.command.queued ? 1 : 0,
                    reinterpret_cast<std::uintptr_t>(
                        lowerVisual.command.queueNode),
                    lowerVisual.command.queueEpoch,
                    static_cast<unsigned>(lowerHr),
                    lowerTex0Ptr, lowerRt0Ptr,
                    inlineLinked
                        ? lowerVisual.lensInline.sourceSerial : 0,
                    inlineLinked
                        ? lowerVisual.lensInline.lastC993Sequence
                        : (deferredCandidate
                            ? lowerVisual.lensDeferred.sequence : 0),
                    inlineLinked
                        ? lowerVisual.lensInline.objectId
                        : (deferredCandidate
                            ? lowerVisual.lensDeferred.objectId : 0),
                    inlineLinked
                        ? static_cast<unsigned>(
                            lowerVisual.lensInline.callsite) : 0,
                    inlineLinked
                        ? static_cast<unsigned>(
                            lowerVisual.lensInline.ordinal) : 0,
                    deferredCandidate
                        ? lowerVisual.lensDeferred.sourceSerial : 0,
                    deferredCandidate
                        ? lowerVisual.lensDeferred.sequence : 0,
                    deferredCandidate
                        ? lowerVisual.lensDeferred.objectId : 0,
                    deferredCandidate
                        ? static_cast<unsigned>(
                            lowerVisual.lensDeferred.ordinal) : 0,
                    lowerVisual.lens
                        ? (inlineLinked
                            ? "INLINE_CALL_STACK_ONLY"
                            : (deferredCandidate
                                ? "DEFERRED_WINDOW_CANDIDATE"
                                : "UNOWNED_PHYSICAL"))
                        : "EXACT_RESULT_PRODUCER",
                    lowerVisual.lensOpaque.serial,
                    OutRunVR::GameSemantic::Name(
                        lowerVisual.lensOpaque.origin),
                    lowerVisual.lensOpaque.patchCount,
                    static_cast<unsigned long long>(
                        lowerVisual.lensOpaque.patchLedgerHash),
                    lowerVisual.lensPmt.serial,
                    lowerVisual.lensPmt.objectId,
                    lowerVisual.lensPmt.object,
                    lowerVisual.lensPmt.node,
                    lowerVisual.lensPmt.mesh,
                    lowerVisual.lensPmt.pass,
                    lowerVisual.lensPmt.serial != 0
                        ? "EXACT_405890_404700_ENTRY"
                        : (lowerVisual.lens ? "UNVERIFIED" : "NOT_APPLICABLE"));
            }
            return lowerHr;
        }

        // Share the existing R62 projection/restore transaction across native
        // APIs. The indexed entry keeps its historical HUD/rank admission;
        // new API entries below are restricted to exact +TIME ownership.
        template <typename RawDraw>
        HRESULT R62TryFixedFunctionSpriteStereo(
            IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
            UINT primitiveCount, RawDraw&& rawDraw, const char* drawApi)
        {
            if (!device || type != D3DPT_TRIANGLELIST ||
                !TargetIsBackBuffer() || !R30SafeStereoBase(device))
                return E_NOTIMPL;

            const auto semanticScope =
                OutRunVR::GameSemantic::EffectiveScope();
            const bool projected =
                OutRunVR::GameSemantic::CorroboratesProjectedWorldMarker(
                    semanticScope);
            const bool hud =
                OutRunVR::GameSemantic::CorroboratesHud(semanticScope);
            if (!projected && !hud)
                return E_NOTIMPL;

            // R61 HMD trace proved the missing kind-0 path is D3DXSprite's
            // fixed-function XYZ|DIFFUSE|TEX1 indexed quad:
            // DrawIndexedPrimitive(TRIANGLELIST), FVF 0x142, no vertex shader.
            // Do not widen this to arbitrary fixed-function content.
            // Snapshot source identity once at the physical R62 entry.
            // Later D3DX/COM calls may reenter, so diagnostic recapture
            // must not replace the original draw's producer/node/epoch.
            const auto sourceCommand =
                OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
            const bool exactResult =
                OutRunVR::GameSemantic::ExternalOverlaySemanticDepth == 0 &&
                sourceCommand.IsExactFiniteResultHud() &&
                (!sourceCommand.queued ||
                 (sourceCommand.queueNode && sourceCommand.queueEpoch != 0));
            const bool resultTraceCandidate =
                Settings::VRTelemetry &&
                sourceCommand.IsExactFiniteResultHud();
            if (resultTraceCandidate)
                spdlog::info(
                    "VR TRACE RESULT R62 ENTRY FULL: serial={} api={} scope={} "
                    "producer={} queued={} node=0x{:X} epoch={} exactResult={} "
                    "externalDepth={} cachedVs=0x{:X} primitiveCount={}",
                    TopLevelDrawSerial(), drawApi,
                    OutRunVR::GameSemantic::Name(sourceCommand.scope),
                    OutRunVR::GameSemantic::Name(sourceCommand.producer),
                    sourceCommand.queued ? 1 : 0,
                    reinterpret_cast<std::uintptr_t>(sourceCommand.queueNode),
                    sourceCommand.queueEpoch, exactResult ? 1 : 0,
                    OutRunVR::GameSemantic::ExternalOverlaySemanticDepth,
                    static_cast<unsigned long long>(
                        CurrentVertexShaderIdentity.load(
                            std::memory_order_acquire)),
                    primitiveCount);
            const bool exactProjectedRival =
                OutRunVR::GameSemantic::ExternalOverlaySemanticDepth == 0 &&
                sourceCommand.scope ==
                    OutRunVR::GameSemantic::RenderScope::ProjectedWorldMarker2D &&
                sourceCommand.producer ==
                    OutRunVR::GameSemantic::ProducerToken::RivalMarkerSprani &&
                sourceCommand.queued && sourceCommand.queueNode &&
                sourceCommand.queueEpoch != 0 &&
                OutRunVR::GameSemantic::CurrentProjectedMarker() != nullptr;
            const bool exactProjectedRank =
                OutRunVR::GameSemantic::ExternalOverlaySemanticDepth == 0 &&
                sourceCommand.scope ==
                    OutRunVR::GameSemantic::RenderScope::ProjectedWorldMarker2D &&
                (sourceCommand.producer ==
                    OutRunVR::GameSemantic::ProducerToken::RankMarkerSprani ||
                 sourceCommand.producer ==
                    OutRunVR::GameSemantic::ProducerToken::RankMarkerClipSprite) &&
                sourceCommand.queued && sourceCommand.queueNode &&
                sourceCommand.queueEpoch != 0 &&
                OutRunVR::GameSemantic::CurrentProjectedMarker() != nullptr;
            // D3DX StateBlocks may leave a stale shader tracking hint.
            // A proven result batch and an exact queue-owned vehicle marker use
            // the authoritative live getter below; a real VS still rejects
            // this fixed-function path before any stereo GPU submission.
            if (!exactResult && !exactProjectedRival &&
                !exactProjectedRank &&
                CurrentVertexShaderIdentity.load(
                    std::memory_order_acquire) != 0)
                return E_NOTIMPL;
            IDirect3DVertexShader9* shader = nullptr;
            const HRESULT liveVsHr = device->GetVertexShader(&shader);
            if (FAILED(liveVsHr))
            {
                if (resultTraceCandidate)
                    spdlog::info(
                        "VR TRACE RESULT R62 REJECT FULL: serial={} api={} producer={} "
                        "reason=LIVE_VS_READ_FAILED hr=0x{:08X}",
                        TopLevelDrawSerial(), drawApi,
                        OutRunVR::GameSemantic::Name(sourceCommand.producer),
                        static_cast<unsigned>(liveVsHr));
                return E_NOTIMPL;
            }
            if (shader)
            {
                if (Settings::VRTelemetry && exactProjectedRival)
                {
                    static std::atomic<std::uint64_t> rivalLiveVsRejects{0};
                    const auto n = rivalLiveVsRejects.fetch_add(
                        1, std::memory_order_relaxed) + 1;
                    if (n <= 8 || (n & (n - 1)) == 0)
                        spdlog::info(
                            "VR RIVAL R62 FIXEDFN PREPARE: admitted=0 reject=LIVE_VS_BOUND cachedVs=0x{:X} node={} epoch={} hits={}",
                            static_cast<unsigned long long>(
                                CurrentVertexShaderIdentity.load(
                                    std::memory_order_acquire)),
                            sourceCommand.queueNode, sourceCommand.queueEpoch, n);
                }
                if (resultTraceCandidate)
                    spdlog::info(
                        "VR TRACE RESULT R62 REJECT FULL: serial={} api={} producer={} "
                        "reason=LIVE_VS_BOUND vs=0x{:X}",
                        TopLevelDrawSerial(), drawApi,
                        OutRunVR::GameSemantic::Name(sourceCommand.producer),
                        reinterpret_cast<std::uintptr_t>(shader));
                shader->Release();
                return E_NOTIMPL;
            }

            DWORD fvf = 0;
            const HRESULT fvfHr = device->GetFVF(&fvf);
            if (FAILED(fvfHr) || fvf != 0x00000142u)
            {
                if (Settings::VRTelemetry && exactProjectedRival)
                {
                    static std::atomic<std::uint64_t> rivalFvfRejects{0};
                    const auto n = rivalFvfRejects.fetch_add(
                        1, std::memory_order_relaxed) + 1;
                    if (n <= 8 || (n & (n - 1)) == 0)
                        spdlog::info(
                            "VR RIVAL R62 FIXEDFN PREPARE: admitted=0 reject={} cachedVs=0x{:X} fvfHr=0x{:08X} fvf=0x{:08X} node={} epoch={} hits={}",
                            FAILED(fvfHr) ? "FVF_READ_FAILED" : "FVF_NOT_0X142",
                            static_cast<unsigned long long>(
                                CurrentVertexShaderIdentity.load(
                                    std::memory_order_acquire)),
                            static_cast<unsigned>(fvfHr),
                            static_cast<unsigned>(fvf),
                            sourceCommand.queueNode, sourceCommand.queueEpoch, n);
                }
                if (resultTraceCandidate)
                    spdlog::info(
                        "VR TRACE RESULT R62 REJECT FULL: serial={} api={} producer={} "
                        "reason={} fvfHr=0x{:08X} fvf=0x{:08X}",
                        TopLevelDrawSerial(), drawApi,
                        OutRunVR::GameSemantic::Name(sourceCommand.producer),
                        FAILED(fvfHr) ? "FVF_READ_FAILED" : "FVF_NOT_0X142",
                        static_cast<unsigned>(fvfHr),
                        static_cast<unsigned>(fvf));
                return E_NOTIMPL;
            }
            if (resultTraceCandidate)
                spdlog::info(
                    "VR TRACE RESULT R62 LIVE STATE FULL: serial={} api={} producer={} "
                    "admitted=1 fvf=0x{:08X} poseGate=PENDING",
                    TopLevelDrawSerial(), drawApi,
                    OutRunVR::GameSemantic::Name(sourceCommand.producer),
                    static_cast<unsigned>(fvf));
            if (Settings::VRTelemetry && exactProjectedRival)
            {
                static std::atomic<std::uint64_t> rivalFixedFnAdmissions{0};
                const auto n = rivalFixedFnAdmissions.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if (n <= 8 || (n & (n - 1)) == 0)
                    spdlog::info(
                        "VR RIVAL R62 FIXEDFN PREPARE: admitted=1 reject=ADMITTED cachedVs=0x{:X} fvf=0x{:08X} node={} epoch={} hits={}",
                        static_cast<unsigned long long>(
                            CurrentVertexShaderIdentity.load(
                                std::memory_order_acquire)),
                        static_cast<unsigned>(fvf),
                        sourceCommand.queueNode, sourceCommand.queueEpoch, n);
            }
            R30TracePreRestartHudDrawForm(device, 2u);

            R30XyzrhwState state{};
            if (!EnsureStereoResources(device) ||
                FAILED(device->GetViewport(&state.viewport)) ||
                state.viewport.Width == 0 || state.viewport.Height == 0 ||
                !OutRunVRRenderer::GetLatchedStereoFrame(state.stereo) ||
                state.stereo.poseSequence == 0 ||
                (FrameStereoPoseSequence != 0 &&
                 FrameStereoPoseSequence != state.stereo.poseSequence) ||
                !R30BuildEyeAffine(
                    state.stereo, state.eyeScale, state.eyeOffset))
                return E_NOTIMPL;

            DWORD zEnable = D3DZB_FALSE;
            if (!ReadTrackedRenderState(device, D3DRS_ZENABLE, zEnable))
                return E_NOTIMPL;
            state.depthTestEnabled = zEnable != D3DZB_FALSE;

            // For exact HUD / projected-marker ownership this configuration
            // path depends only on semantic + captured anchor; XYZRHW source
            // geometry is not required.
            if (!R30ConfigureXyzrhwWorldEffect(
                    device, nullptr, 0, 0, state))
                return E_NOTIMPL;

            D3DMATRIX originalProjection{};
            if (FAILED(device->GetTransform(
                    D3DTS_PROJECTION, &originalProjection)) ||
                !MatrixFinite(originalProjection))
                return E_NOTIMPL;

            // D3DXSprite's fixed-function XYZ path can install an
            // orthographic matrix built for the physical XR backbuffer while
            // its vertices are still authored in the logical 1920x1080 game
            // canvas. Normalize that source projection before either the HUD
            // finite-plane map or the vehicle-anchor clip shift. The physical
            // render target remains full XR resolution.
            D3DMATRIX logicalSourceProjection = originalProjection;
            bool logicalSourceProjectionRemapped = false;
            if (state.logicalUiSourceCanvas &&
                BackBufferDesc.Width && BackBufferDesc.Height)
            {
                const float expectedX =
                    2.0f / static_cast<float>(BackBufferDesc.Width);
                const float expectedY =
                    2.0f / static_cast<float>(BackBufferDesc.Height);
                const bool physicalPixelOrtho =
                    std::fabs(std::fabs(originalProjection._11) - expectedX) <=
                        std::max(1.0e-7f, expectedX * 0.12f) &&
                    std::fabs(std::fabs(originalProjection._22) - expectedY) <=
                        std::max(1.0e-7f, expectedY * 0.12f) &&
                    std::fabs(originalProjection._34) <= 1.0e-4f &&
                    std::fabs(originalProjection._44 - 1.0f) <= 1.0e-3f;
                if (physicalPixelOrtho)
                {
                    const float sx =
                        static_cast<float>(BackBufferDesc.Width) /
                        static_cast<float>(OutRunVRHud1080p::ReferenceWidth);
                    const float sy =
                        static_cast<float>(BackBufferDesc.Height) /
                        static_cast<float>(OutRunVRHud1080p::ReferenceHeight);
                    D3DMATRIX logicalRemap = IdentityMatrix();
                    logicalRemap._11 = sx;
                    logicalRemap._22 = sy;
                    logicalRemap._41 = sx - 1.0f;
                    logicalRemap._42 = 1.0f - sy;
                    const D3DMATRIX candidate =
                        MultiplyMatrix(originalProjection, logicalRemap);
                    if (MatrixFinite(candidate))
                    {
                        logicalSourceProjection = candidate;
                        logicalSourceProjectionRemapped = true;
                    }
                }
            }
            if (logicalSourceProjectionRemapped && Settings::VRTelemetry)
            {
                static std::atomic<std::uint64_t> fixedUiCanvasHits{0};
                const auto n = fixedUiCanvasHits.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if (n <= 64 || (n & (n - 1)) == 0)
                    spdlog::info(
                        "VR TRACE UI LOGICAL CANVAS: route=FIXEDFN142 hit={} "
                        "producer={} source={}x{} physical={}x{} node={} epoch={}",
                        n, OutRunVR::GameSemantic::Name(sourceCommand.producer),
                        OutRunVRHud1080p::ReferenceWidth,
                        OutRunVRHud1080p::ReferenceHeight,
                        BackBufferDesc.Width, BackBufferDesc.Height,
                        sourceCommand.queueNode, sourceCommand.queueEpoch);
            }

            D3DMATRIX eyeProjection[2]{};
            if (projected)
            {
                // Apply the exact same clip-space delta/anchor scale already
                // proven by mode 6 for kind-1 rank markers. D3DXSprite supplies
                // XYZ vertices, so post-multiply its logical-canvas projection
                // rather than trying to rewrite a nonexistent XYZRHW/RHW field.
                const float markerScale = R30HudScaleValue();
                for (int eye = 0; eye < 2; ++eye)
                {
                    D3DMATRIX clipShift = IdentityMatrix();
                    clipShift._11 = markerScale;
                    clipShift._22 = markerScale;
                    clipShift._41 =
                        state.projectedDeltaX[eye] +
                        (1.0f - markerScale) * state.projectedBaseX;
                    clipShift._42 =
                        state.projectedDeltaY[eye] +
                        (1.0f - markerScale) * state.projectedBaseY;
                    eyeProjection[eye] =
                        MultiplyMatrix(logicalSourceProjection, clipShift);
                    if (!MatrixFinite(eyeProjection[eye]))
                        return E_NOTIMPL;
                }
            }
            else
            {
                // Exact SCREEN_HUD kind-0 sprites use the same finite,
                // head-stable HUD plane as the working XYZRHW path. Encode the
                // already-derived projective NDC mapping as a clip-space matrix
                // after D3DXSprite's own fixed-function projection.
                if (!state.hudWorldLockValid)
                    return E_NOTIMPL;
                const float HudPlaneViewZ =
                    R30HudPlaneViewZ(true);
                const float planeClipW =
                    HudPlaneViewZ * state.baseProjection._34 +
                    state.baseProjection._44;
                const float planeClipZ =
                    HudPlaneViewZ * state.baseProjection._33 +
                    state.baseProjection._43;
                if (!std::isfinite(planeClipW) ||
                    !std::isfinite(planeClipZ) ||
                    std::fabs(planeClipW) <= 1.0e-6f)
                    return E_NOTIMPL;
                const float planeNdcZ = planeClipZ / planeClipW;
                if (!std::isfinite(planeNdcZ))
                    return E_NOTIMPL;

                for (int eye = 0; eye < 2; ++eye)
                {
                    D3DMATRIX clipMap{};
                    clipMap._11 = state.hudClipX[eye][0];
                    clipMap._21 = state.hudClipX[eye][1];
                    clipMap._41 = state.hudClipX[eye][2];

                    clipMap._12 = state.hudClipY[eye][0];
                    clipMap._22 = state.hudClipY[eye][1];
                    clipMap._42 = state.hudClipY[eye][2];

                    clipMap._14 = state.hudClipW[eye][0];
                    clipMap._24 = state.hudClipW[eye][1];
                    clipMap._44 = state.hudClipW[eye][2];

                    clipMap._13 = planeNdcZ * clipMap._14;
                    clipMap._23 = planeNdcZ * clipMap._24;
                    clipMap._43 = planeNdcZ * clipMap._44;

                    eyeProjection[eye] =
                        MultiplyMatrix(logicalSourceProjection, clipMap);
                    if (!MatrixFinite(eyeProjection[eye]))
                        return E_NOTIMPL;
                }
            }

            const bool detailedTimeGoalTrace =
                Settings::VRTelemetry && exactResult &&
                (sourceCommand.producer ==
                    OutRunVR::GameSemantic::ProducerToken::StageExtensionTime ||
                 sourceCommand.producer ==
                    OutRunVR::GameSemantic::ProducerToken::ResultProgress ||
                 sourceCommand.producer ==
                    OutRunVR::GameSemantic::ProducerToken::ResultTextB9200 ||
                 sourceCommand.producer ==
                    OutRunVR::GameSemantic::ProducerToken::GoalTime020 ||
                 sourceCommand.producer ==
                    OutRunVR::GameSemantic::ProducerToken::GoalTime150 ||
                 sourceCommand.producer ==
                    OutRunVR::GameSemantic::ProducerToken::OutRunStagePrintf);
            const char* detailedTimeGoalFamily =
                sourceCommand.producer ==
                    OutRunVR::GameSemantic::ProducerToken::StageExtensionTime
                    ? "PLUS_TIME" :
                sourceCommand.producer ==
                    OutRunVR::GameSemantic::ProducerToken::ResultProgress
                    ? "GOAL_PERCENT" :
                sourceCommand.producer ==
                    OutRunVR::GameSemantic::ProducerToken::ResultTextB9200
                    ? "GOAL_TEXT" :
                (sourceCommand.producer ==
                    OutRunVR::GameSemantic::ProducerToken::GoalTime020 ||
                 sourceCommand.producer ==
                    OutRunVR::GameSemantic::ProducerToken::GoalTime150)
                    ? "GOAL_TIME" :
                sourceCommand.producer ==
                    OutRunVR::GameSemantic::ProducerToken::OutRunStagePrintf
                    ? "GOAL_STAGE_PRINTF" : "OTHER";

            if (detailedTimeGoalTrace)
            {
                R30TraceLatchedStereoFull(
                    detailedTimeGoalFamily, TopLevelDrawSerial(), state.stereo);
                R30TraceVisualPipelineFull(
                    device, detailedTimeGoalFamily, TopLevelDrawSerial());
            }

            std::uintptr_t resultTex0Ptr = 0;
            std::uintptr_t resultVb0Ptr = 0;
            std::uintptr_t resultIbPtr = 0;
            std::uintptr_t resultRt0Ptr = 0;
            UINT resultVb0Offset = 0;
            UINT resultVb0Stride = 0;
            UINT resultTexWidth = 0;
            UINT resultTexHeight = 0;
            D3DFORMAT resultTexFormat = D3DFMT_UNKNOWN;
            UINT resultRtWidth = 0;
            UINT resultRtHeight = 0;
            D3DFORMAT resultRtFormat = D3DFMT_UNKNOWN;
            DWORD resultColorWrite = 0;
            DWORD resultAlphaBlend = 0;
            DWORD resultSrcBlend = 0;
            DWORD resultDstBlend = 0;
            DWORD resultZEnable = 0;
            DWORD resultZWrite = 0;
            DWORD resultAlphaTest = 0;
            std::uint64_t resultProjectionHash[3]{};

            auto resultMatrixHash = [](const D3DMATRIX& matrix) noexcept
            {
                const auto* bytes =
                    reinterpret_cast<const unsigned char*>(&matrix);
                std::uint64_t hash = 1469598103934665603ull;
                for (unsigned i = 0; i < sizeof(D3DMATRIX); ++i)
                {
                    hash ^= bytes[i];
                    hash *= 1099511628211ull;
                }
                return hash;
            };

            if (detailedTimeGoalTrace)
            {
                resultProjectionHash[0] = resultMatrixHash(originalProjection);
                resultProjectionHash[1] = resultMatrixHash(eyeProjection[0]);
                resultProjectionHash[2] = resultMatrixHash(eyeProjection[1]);

                IDirect3DBaseTexture9* texture0 = nullptr;
                if (SUCCEEDED(device->GetTexture(0, &texture0)) && texture0)
                {
                    resultTex0Ptr = reinterpret_cast<std::uintptr_t>(texture0);
                    if (texture0->GetType() == D3DRTYPE_TEXTURE)
                    {
                        D3DSURFACE_DESC desc{};
                        if (SUCCEEDED(static_cast<IDirect3DTexture9*>(
                                texture0)->GetLevelDesc(0, &desc)))
                        {
                            resultTexWidth = desc.Width;
                            resultTexHeight = desc.Height;
                            resultTexFormat = desc.Format;
                        }
                    }
                    texture0->Release();
                }

                IDirect3DVertexBuffer9* vb0 = nullptr;
                if (SUCCEEDED(device->GetStreamSource(
                        0, &vb0, &resultVb0Offset, &resultVb0Stride)) && vb0)
                {
                    resultVb0Ptr = reinterpret_cast<std::uintptr_t>(vb0);
                    vb0->Release();
                }
                IDirect3DIndexBuffer9* ib = nullptr;
                if (SUCCEEDED(device->GetIndices(&ib)) && ib)
                {
                    resultIbPtr = reinterpret_cast<std::uintptr_t>(ib);
                    ib->Release();
                }
                IDirect3DSurface9* rt0 = nullptr;
                if (SUCCEEDED(device->GetRenderTarget(0, &rt0)) && rt0)
                {
                    resultRt0Ptr = reinterpret_cast<std::uintptr_t>(rt0);
                    D3DSURFACE_DESC desc{};
                    if (SUCCEEDED(rt0->GetDesc(&desc)))
                    {
                        resultRtWidth = desc.Width;
                        resultRtHeight = desc.Height;
                        resultRtFormat = desc.Format;
                    }
                    rt0->Release();
                }

                device->GetRenderState(
                    D3DRS_COLORWRITEENABLE, &resultColorWrite);
                device->GetRenderState(
                    D3DRS_ALPHABLENDENABLE, &resultAlphaBlend);
                device->GetRenderState(D3DRS_SRCBLEND, &resultSrcBlend);
                device->GetRenderState(D3DRS_DESTBLEND, &resultDstBlend);
                device->GetRenderState(D3DRS_ZENABLE, &resultZEnable);
                device->GetRenderState(D3DRS_ZWRITEENABLE, &resultZWrite);
                device->GetRenderState(
                    D3DRS_ALPHATESTENABLE, &resultAlphaTest);

                static std::atomic<std::uint64_t> detailedTimeGoalPre{0};
                const auto n = detailedTimeGoalPre.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if (n <= 64 || (n & (n - 1)) == 0)
                    spdlog::info(
                        "VR TRACE RESULT PHYSICAL PRE: sample={} family={} api={} "
                        "producer={} queued={} node={} epoch={} pose={} prim={} "
                        "fvf=0x{:08X} viewport={},{},{},{} "
                        "tex0=0x{:X} tex={}x{} texFmt={} vb0=0x{:X} "
                        "vbOffset={} vbStride={} ib=0x{:X} rt0=0x{:X} "
                        "rt={}x{} rtFmt={} rightRt=0x{:X} "
                        "colorWrite=0x{:X} alphaBlend={} srcBlend={} dstBlend={} "
                        "zEnable={} zWrite={} alphaTest={} "
                        "projHashRaw=0x{:016X} projHashL=0x{:016X} projHashR=0x{:016X}",
                        n, detailedTimeGoalFamily, drawApi,
                        OutRunVR::GameSemantic::Name(sourceCommand.producer),
                        sourceCommand.queued ? 1 : 0,
                        sourceCommand.queueNode, sourceCommand.queueEpoch,
                        state.stereo.poseSequence, primitiveCount,
                        static_cast<unsigned>(fvf),
                        state.viewport.X, state.viewport.Y,
                        state.viewport.Width, state.viewport.Height,
                        resultTex0Ptr, resultTexWidth, resultTexHeight,
                        static_cast<unsigned>(resultTexFormat),
                        resultVb0Ptr, resultVb0Offset, resultVb0Stride,
                        resultIbPtr, resultRt0Ptr,
                        resultRtWidth, resultRtHeight,
                        static_cast<unsigned>(resultRtFormat),
                        reinterpret_cast<std::uintptr_t>(RightEyeSurface),
                        static_cast<unsigned>(resultColorWrite),
                        resultAlphaBlend ? 1 : 0,
                        static_cast<unsigned>(resultSrcBlend),
                        static_cast<unsigned>(resultDstBlend),
                        static_cast<unsigned>(resultZEnable),
                        resultZWrite ? 1 : 0,
                        resultAlphaTest ? 1 : 0,
                        static_cast<unsigned long long>(resultProjectionHash[0]),
                        static_cast<unsigned long long>(resultProjectionHash[1]),
                        static_cast<unsigned long long>(resultProjectionHash[2]));
            }

            if (detailedTimeGoalTrace)
            {
                spdlog::info(
                    "VR TRACE RESULT GPU STATE FULL: serial={} family={} api={} producer={} "
                    "queued={} node=0x{:X} epoch={} pose={} prim={} fvf=0x{:08X} "
                    "viewport={},{},{},{} tex0=0x{:X} tex={}x{} texFmt={} vb0=0x{:X} "
                    "vbOffset={} vbStride={} ib=0x{:X} rt0=0x{:X} rt={}x{} rtFmt={} "
                    "rightRt=0x{:X} colorWrite=0x{:X} alphaBlend={} srcBlend={} dstBlend={} "
                    "zEnable={} zWrite={} alphaTest={} projHashRaw=0x{:016X} "
                    "projHashL=0x{:016X} projHashR=0x{:016X} eyeScale={:.9g},{:.9g} "
                    "eyeOffset={:.9g},{:.9g} projectedBase={:.9g},{:.9g} hudWorldLockValid={}",
                    TopLevelDrawSerial(), detailedTimeGoalFamily, drawApi,
                    OutRunVR::GameSemantic::Name(sourceCommand.producer),
                    sourceCommand.queued ? 1 : 0,
                    reinterpret_cast<std::uintptr_t>(sourceCommand.queueNode),
                    sourceCommand.queueEpoch, state.stereo.poseSequence,
                    primitiveCount, static_cast<unsigned>(fvf),
                    state.viewport.X,state.viewport.Y,state.viewport.Width,state.viewport.Height,
                    resultTex0Ptr,resultTexWidth,resultTexHeight,
                    static_cast<unsigned>(resultTexFormat),resultVb0Ptr,
                    resultVb0Offset,resultVb0Stride,resultIbPtr,resultRt0Ptr,
                    resultRtWidth,resultRtHeight,static_cast<unsigned>(resultRtFormat),
                    reinterpret_cast<std::uintptr_t>(RightEyeSurface),
                    static_cast<unsigned>(resultColorWrite),
                    resultAlphaBlend ? 1 : 0,static_cast<unsigned>(resultSrcBlend),
                    static_cast<unsigned>(resultDstBlend),static_cast<unsigned>(resultZEnable),
                    resultZWrite ? 1 : 0,resultAlphaTest ? 1 : 0,
                    static_cast<unsigned long long>(resultProjectionHash[0]),
                    static_cast<unsigned long long>(resultProjectionHash[1]),
                    static_cast<unsigned long long>(resultProjectionHash[2]),
                    state.eyeScale[0],state.eyeScale[1],state.eyeOffset[0],state.eyeOffset[1],
                    state.projectedBaseX,state.projectedBaseY,state.hudWorldLockValid ? 1 : 0);
                spdlog::info(
                    "VR TRACE RESULT MATRIX FULL: serial={} family={} "
                    "raw=[{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g}] "
                    "left=[{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g}] "
                    "right=[{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g}]",
                    TopLevelDrawSerial(),detailedTimeGoalFamily,
                    originalProjection._11,originalProjection._12,originalProjection._13,originalProjection._14,
                    originalProjection._21,originalProjection._22,originalProjection._23,originalProjection._24,
                    originalProjection._31,originalProjection._32,originalProjection._33,originalProjection._34,
                    originalProjection._41,originalProjection._42,originalProjection._43,originalProjection._44,
                    eyeProjection[0]._11,eyeProjection[0]._12,eyeProjection[0]._13,eyeProjection[0]._14,
                    eyeProjection[0]._21,eyeProjection[0]._22,eyeProjection[0]._23,eyeProjection[0]._24,
                    eyeProjection[0]._31,eyeProjection[0]._32,eyeProjection[0]._33,eyeProjection[0]._34,
                    eyeProjection[0]._41,eyeProjection[0]._42,eyeProjection[0]._43,eyeProjection[0]._44,
                    eyeProjection[1]._11,eyeProjection[1]._12,eyeProjection[1]._13,eyeProjection[1]._14,
                    eyeProjection[1]._21,eyeProjection[1]._22,eyeProjection[1]._23,eyeProjection[1]._24,
                    eyeProjection[1]._31,eyeProjection[1]._32,eyeProjection[1]._33,eyeProjection[1]._34,
                    eyeProjection[1]._41,eyeProjection[1]._42,eyeProjection[1]._43,eyeProjection[1]._44);
                spdlog::info(
                    "VR TRACE RESULT AFFINE FULL: serial={} family={} "
                    "hudClipXL={:.9g},{:.9g},{:.9g} hudClipXR={:.9g},{:.9g},{:.9g} "
                    "hudClipYL={:.9g},{:.9g},{:.9g} hudClipYR={:.9g},{:.9g},{:.9g} "
                    "hudClipWL={:.9g},{:.9g},{:.9g} hudClipWR={:.9g},{:.9g},{:.9g}",
                    TopLevelDrawSerial(),detailedTimeGoalFamily,
                    state.hudClipX[0][0],state.hudClipX[0][1],state.hudClipX[0][2],
                    state.hudClipX[1][0],state.hudClipX[1][1],state.hudClipX[1][2],
                    state.hudClipY[0][0],state.hudClipY[0][1],state.hudClipY[0][2],
                    state.hudClipY[1][0],state.hudClipY[1][1],state.hudClipY[1][2],
                    state.hudClipW[0][0],state.hudClipW[0][1],state.hudClipW[0][2],
                    state.hudClipW[1][0],state.hudClipW[1][1],state.hudClipW[1][2]);
            }

            HRESULT eyeHr[2]{ E_PENDING, E_PENDING };
            HRESULT projectionSetHr[2]{ E_PENDING, E_PENDING };
            HRESULT drawHr[2]{ E_PENDING, E_PENDING };
            bool drawAttempted[2]{ false, false };
            auto drawEye = [&](int eye) -> HRESULT {
                InternalPassScope guard;
                projectionSetHr[eye] = device->SetTransform(
                    D3DTS_PROJECTION, &eyeProjection[eye]);
                eyeHr[eye] = projectionSetHr[eye];
                if (FAILED(projectionSetHr[eye]))
                    return E_FAIL;
                drawAttempted[eye] = true;
                drawHr[eye] = rawDraw();
                eyeHr[eye] = drawHr[eye];
                return eyeHr[eye];
            };
            auto leftDraw = [&]() { return drawEye(0); };
            auto rightDraw = [&]() { return drawEye(1); };

            R30StereoPassTrace passTrace{};
            const bool tracePhysicalEyes =
                Settings::VRTelemetry &&
                (exactResult || exactProjectedRival ||
                 exactProjectedRank);
            R7NativeOuterRasterScope projectionOuter;
            const HRESULT hr = R30ExecuteXyzrhwStereo(
                device, state, leftDraw, rightDraw,
                projected
                    ? "R62/D3DXSprite-ProjectedXYZ"
                    : "R62/D3DXSprite-ScreenHudXYZ",
                tracePhysicalEyes ? &passTrace : nullptr,
                &drawAttempted[0]);

            HRESULT projectionRestoreHr = E_PENDING;
            {
                InternalPassScope guard;
                projectionRestoreHr = device->SetTransform(
                    D3DTS_PROJECTION, &originalProjection);
            }
            const bool restored = SUCCEEDED(projectionRestoreHr);
            bool nativeProjectionRestored=restored;
            if(projectionOuter.Active()&&nativeProjectionRestored&&projectionOuter.Current()){
                const auto serial=R7AuxiliaryContentSerial;
                D3DMATRIX projection{};
                nativeProjectionRestored=SUCCEEDED(device->GetTransform(D3DTS_PROJECTION,&projection))&&
                    projectionOuter.ReadbackCurrent(serial)&&std::memcmp(&projection,&originalProjection,sizeof(projection))==0;
            }
            projectionOuter.Complete(SUCCEEDED(hr)&&nativeProjectionRestored);
            if (!restored)
            {
                NoteRestoreFailure(
                    "R62 D3DXSprite fixed-function projection restore");
                R30ArmSafeFallback();
            }

            static std::atomic<std::uint64_t> projectedDraws{ 0 };
            static std::atomic<std::uint64_t> hudDraws{ 0 };
            auto& counter = projected ? projectedDraws : hudDraws;
            const auto hit =
                counter.fetch_add(1, std::memory_order_relaxed) + 1;
            if ((hit & (hit - 1)) == 0)
                spdlog::info(
                    "VR R62 FIXEDFN KIND0: owner={} producer={} fvf=0x{:08X} prim={} marker={} hits={}",
                    projected ? "PROJECTED_WORLD_MARKER_2D" : "SCREEN_HUD",
                    OutRunVR::GameSemantic::Name(
                        OutRunVR::GameSemantic::CurrentQueueProducerToken()),
                    static_cast<unsigned>(fvf),
                    primitiveCount,
                    OutRunVR::GameSemantic::CurrentProjectedMarker() ? 1 : 0,
                    hit);
            if (exactProjectedRival && Settings::VRTelemetry)
            {
                static std::atomic<std::uint64_t> rivalEyeReceipts{0};
                const auto n = rivalEyeReceipts.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if (n <= 8 || (n & (n - 1)) == 0)
                    spdlog::info(
                        "VR RIVAL R62 FIXEDFN EYE RECEIPT: hits={} api={} fvf=0x{:08X} leftProjection=0x{:08X} leftDrawAttempt={} leftDraw=0x{:08X} rightTarget=0x{:08X} rightDepth=0x{:08X} rightViewport=0x{:08X} rightProjection=0x{:08X} rightDrawAttempt={} rightDraw=0x{:08X} restoreRight={} projectionRestore=0x{:08X} node={} epoch={}",
                        n, drawApi, static_cast<unsigned>(fvf),
                        static_cast<unsigned>(projectionSetHr[0]),
                        drawAttempted[0] ? 1 : 0,
                        static_cast<unsigned>(drawHr[0]),
                        static_cast<unsigned>(passTrace.rightTargetHr),
                        static_cast<unsigned>(passTrace.rightDepthHr),
                        static_cast<unsigned>(passTrace.rightViewportHr),
                        static_cast<unsigned>(projectionSetHr[1]),
                        drawAttempted[1] ? 1 : 0,
                        static_cast<unsigned>(drawHr[1]),
                        passTrace.restoreOk ? 1 : 0,
                        static_cast<unsigned>(projectionRestoreHr),
                        sourceCommand.queueNode, sourceCommand.queueEpoch);
            }
            if (exactProjectedRank && Settings::VRTelemetry)
            {
                static std::atomic<std::uint64_t> rankEyeReceipts{0};
                const auto n = rankEyeReceipts.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if (n <= 16 || (n & (n - 1)) == 0)
                    spdlog::info(
                        "VR RANK R62 FIXEDFN EYE RECEIPT: hits={} producer={} api={} "
                        "fvf=0x{:08X} leftProjection=0x{:08X} leftDrawAttempt={} "
                        "leftDraw=0x{:08X} rightTarget=0x{:08X} rightDepth=0x{:08X} "
                        "rightViewport=0x{:08X} rightProjection=0x{:08X} "
                        "rightDrawAttempt={} rightDraw=0x{:08X} restoreRight={} "
                        "projectionRestore=0x{:08X} node={} epoch={}",
                        n, OutRunVR::GameSemantic::Name(
                            sourceCommand.producer),
                        drawApi, static_cast<unsigned>(fvf),
                        static_cast<unsigned>(projectionSetHr[0]),
                        drawAttempted[0] ? 1 : 0,
                        static_cast<unsigned>(drawHr[0]),
                        static_cast<unsigned>(passTrace.rightTargetHr),
                        static_cast<unsigned>(passTrace.rightDepthHr),
                        static_cast<unsigned>(passTrace.rightViewportHr),
                        static_cast<unsigned>(projectionSetHr[1]),
                        drawAttempted[1] ? 1 : 0,
                        static_cast<unsigned>(drawHr[1]),
                        passTrace.restoreOk ? 1 : 0,
                        static_cast<unsigned>(projectionRestoreHr),
                        sourceCommand.queueNode, sourceCommand.queueEpoch);
            }
            if (exactResult && Settings::VRTelemetry)
            {
                // Ordinary HUD/rank traffic must not consume result samples.
                static std::atomic<std::uint64_t> resultDraws{ 0 };
                const auto n = resultDraws.fetch_add(1,
                    std::memory_order_relaxed) + 1;
                if (n <= 16 || (n & (n - 1)) == 0)
                {
                    // Source identity is the pre-draw snapshot. A recapture
                    // here is a comparison only, not a new ownership proof.
                    const auto afterCommand =
                        OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
                    const bool identityStable =
                        sourceCommand.producer == afterCommand.producer &&
                        sourceCommand.queued == afterCommand.queued &&
                        sourceCommand.queueNode == afterCommand.queueNode &&
                        sourceCommand.queueEpoch == afterCommand.queueEpoch;
                    spdlog::info(
                        "VR R26 RESULT_HUD_EYES: route=FiniteHud api={} producer={} queued={} node={} epoch={} pose={} viewport={},{},{},{} fvf=0x{:X} VS=0 left=0x{:08X} right=0x{:08X} projectionRestored={} frameIncomplete={} hits={}",
                        drawApi, OutRunVR::GameSemantic::Name(sourceCommand.producer),
                        sourceCommand.queued, sourceCommand.queueNode,
                        sourceCommand.queueEpoch, state.stereo.poseSequence,
                        state.viewport.X, state.viewport.Y,
                        state.viewport.Width, state.viewport.Height,
                        static_cast<unsigned>(fvf),
                        static_cast<unsigned>(eyeHr[0]),
                        static_cast<unsigned>(eyeHr[1]), restored,
                        FrameStereoIncomplete, n);
                    // Backbuffer/viewport values are evidence, not proof of
                    // the producer's original sprite/source pixel extent.
                    spdlog::info(
                        "VR R26 RESULT_HUD_STAGE_HR: producer={} queued={} node={} epoch={} pose={} backbuffer={}x{} viewport={},{},{},{} projectionL=0x{:08X} drawAttemptL={} drawL=0x{:08X} projectionR=0x{:08X} drawAttemptR={} drawR=0x{:08X} rightTarget=0x{:08X} rightDepth=0x{:08X} rightViewport=0x{:08X} restoreRight={} projectionRestore=0x{:08X} identityStable={} frameIncomplete={}",
                        OutRunVR::GameSemantic::Name(sourceCommand.producer),
                        sourceCommand.queued, sourceCommand.queueNode,
                        sourceCommand.queueEpoch, state.stereo.poseSequence,
                        BackBufferDesc.Width, BackBufferDesc.Height,
                        state.viewport.X, state.viewport.Y,
                        state.viewport.Width, state.viewport.Height,
                        static_cast<unsigned>(projectionSetHr[0]),
                        drawAttempted[0], static_cast<unsigned>(drawHr[0]),
                        static_cast<unsigned>(projectionSetHr[1]),
                        drawAttempted[1], static_cast<unsigned>(drawHr[1]),
                        static_cast<unsigned>(passTrace.rightTargetHr),
                        static_cast<unsigned>(passTrace.rightDepthHr),
                        static_cast<unsigned>(passTrace.rightViewportHr),
                        passTrace.restoreOk,
                        static_cast<unsigned>(projectionRestoreHr),
                        identityStable, FrameStereoIncomplete);
                }
            }
            if (detailedTimeGoalTrace)
            {
                static std::atomic<std::uint64_t> detailedTimeGoalEyes{0};
                const auto n = detailedTimeGoalEyes.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if (n <= 64 || (n & (n - 1)) == 0)
                    spdlog::info(
                        "VR TRACE RESULT PHYSICAL EYES: sample={} family={} api={} "
                        "producer={} queued={} node={} epoch={} pose={} "
                        "projectionL=0x{:08X} drawAttemptL={} drawL=0x{:08X} "
                        "projectionR=0x{:08X} drawAttemptR={} drawR=0x{:08X} "
                        "rightTarget=0x{:08X} rightDepth=0x{:08X} "
                        "rightViewport=0x{:08X} restoreRight={} "
                        "projectionRestore=0x{:08X} frameIncomplete={} "
                        "sourceRt=0x{:X} rightRt=0x{:X} tex0=0x{:X} "
                        "vb0=0x{:X} ib=0x{:X} colorWrite=0x{:X} "
                        "projHashRaw=0x{:016X} projHashL=0x{:016X} projHashR=0x{:016X}",
                        n, detailedTimeGoalFamily, drawApi,
                        OutRunVR::GameSemantic::Name(sourceCommand.producer),
                        sourceCommand.queued ? 1 : 0,
                        sourceCommand.queueNode, sourceCommand.queueEpoch,
                        state.stereo.poseSequence,
                        static_cast<unsigned>(projectionSetHr[0]),
                        drawAttempted[0] ? 1 : 0,
                        static_cast<unsigned>(drawHr[0]),
                        static_cast<unsigned>(projectionSetHr[1]),
                        drawAttempted[1] ? 1 : 0,
                        static_cast<unsigned>(drawHr[1]),
                        static_cast<unsigned>(passTrace.rightTargetHr),
                        static_cast<unsigned>(passTrace.rightDepthHr),
                        static_cast<unsigned>(passTrace.rightViewportHr),
                        passTrace.restoreOk ? 1 : 0,
                        static_cast<unsigned>(projectionRestoreHr),
                        FrameStereoIncomplete ? 1 : 0,
                        resultRt0Ptr,
                        reinterpret_cast<std::uintptr_t>(RightEyeSurface),
                        resultTex0Ptr, resultVb0Ptr, resultIbPtr,
                        static_cast<unsigned>(resultColorWrite),
                        static_cast<unsigned long long>(resultProjectionHash[0]),
                        static_cast<unsigned long long>(resultProjectionHash[1]),
                        static_cast<unsigned long long>(resultProjectionHash[2]));
            }
            if (detailedTimeGoalTrace)
                spdlog::info(
                    "VR TRACE RESULT PHYSICAL EYES FULL: serial={} family={} api={} "
                    "producer={} queued={} node=0x{:X} epoch={} pose={} "
                    "projectionL=0x{:08X} drawAttemptL={} drawL=0x{:08X} "
                    "projectionR=0x{:08X} drawAttemptR={} drawR=0x{:08X} "
                    "rightTarget=0x{:08X} rightDepth=0x{:08X} rightViewport=0x{:08X} "
                    "restoreRight={} projectionRestore=0x{:08X} frameIncomplete={} "
                    "sourceRt=0x{:X} rightRt=0x{:X} sameRt={}",
                    TopLevelDrawSerial(),detailedTimeGoalFamily,drawApi,
                    OutRunVR::GameSemantic::Name(sourceCommand.producer),
                    sourceCommand.queued ? 1 : 0,
                    reinterpret_cast<std::uintptr_t>(sourceCommand.queueNode),
                    sourceCommand.queueEpoch,state.stereo.poseSequence,
                    static_cast<unsigned>(projectionSetHr[0]),drawAttempted[0] ? 1 : 0,
                    static_cast<unsigned>(drawHr[0]),static_cast<unsigned>(projectionSetHr[1]),
                    drawAttempted[1] ? 1 : 0,static_cast<unsigned>(drawHr[1]),
                    static_cast<unsigned>(passTrace.rightTargetHr),
                    static_cast<unsigned>(passTrace.rightDepthHr),
                    static_cast<unsigned>(passTrace.rightViewportHr),
                    passTrace.restoreOk ? 1 : 0,static_cast<unsigned>(projectionRestoreHr),
                    FrameStereoIncomplete ? 1 : 0,resultRt0Ptr,
                    reinterpret_cast<std::uintptr_t>(RightEyeSurface),
                    resultRt0Ptr != 0 &&
                        resultRt0Ptr == reinterpret_cast<std::uintptr_t>(RightEyeSurface) ? 1 : 0);

            // A failed LEFT projection setter submitted no GPU primitive.
            // Once the original projection is restored, return E_NOTIMPL so
            // the upper dispatcher can execute the untouched native command
            // exactly once instead of poisoning the frame with a fake LEFT
            // draw failure. Any restore failure remains caller-visible.
            if (!drawAttempted[0] && FAILED(projectionSetHr[0]))
                return restored ? E_NOTIMPL : E_FAIL;
            return exactResult && !restored && SUCCEEDED(hr) ? E_FAIL : hr;
        }

        HRESULT R62TryFixedFunctionSpriteIndexed(
            IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
            INT baseVertexIndex, UINT minVertexIndex, UINT numVertices,
            UINT startIndex, UINT primitiveCount)
        {
            return R62TryFixedFunctionSpriteStereo(device, type, primitiveCount,
                [&]() {
                    return R30SafeCandidateRaw(device,[&](){return DrawIndexedPrimitiveHook.stdcall<HRESULT>(
                        device, type, baseVertexIndex, minVertexIndex,
                        numVertices, startIndex, primitiveCount);},
                    {OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::Indexed,{static_cast<unsigned>(type),static_cast<unsigned>(baseVertexIndex),minVertexIndex,numVertices,startIndex,primitiveCount}});
                }, "DIP");
        }

        template <typename RawDraw>
        HRESULT R62TryStageExtensionFixedFunction(
            IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
            UINT primitiveCount, RawDraw&& rawDraw, const char* drawApi)
        {
            using namespace OutRunVR::GameSemantic;
            const auto command = CapturePhysicalDrawCommand();
            // A native animation/direct-UP source is not necessarily the
            // indexed D3DXSprite path. Only the proven +TIME sprite/numeral
            // owner may use the additional APIs. Do not widen GOAL, ordinary
            // HUD, F11, rank, mode=2, world or lens rendering.
            if (!device || !IsGameDevice(device) || InternalStereoPass ||
                ExternalOverlaySemanticDepth != 0 ||
                command.scope != RenderScope::ScreenHud ||
                command.producer != ProducerToken::StageExtensionTime ||
                (command.queued &&
                 (!command.queueNode || command.queueEpoch == 0)) ||
                primitiveCount == 0)
                return E_NOTIMPL;
            // The shared transaction still requires live-null VS, FVF 0x142,
            // a main target, matching head/eye pose and valid projection.
            // Original vertices/UV/color, topology and UP post-state survive.
            return R62TryFixedFunctionSpriteStereo(
                device, type, primitiveCount, rawDraw, drawApi);
        }

        HRESULT __stdcall DrawPrimitiveDestR30(IDirect3DDevice9* device,
            D3DPRIMITIVETYPE type, UINT startVertex, UINT primitiveCount)
        {
            const auto drawSemanticValue =
                (device && IsGameDevice(device) && !InternalStereoPass)
                ? OutRunVR::GameSemantic::ConsumeForDraw()
                : OutRunVR::GameSemantic::EffectiveScope();
            OutRunVR::GameSemantic::ScopedRenderSemantic drawSemantic(
                drawSemanticValue);
            R30TracePreRestartHudEligibility(device, 0u);
            R30BeforeScreenDrawForSkyGlow(device, drawSemanticValue);
            const HRESULT stageFixedFn = R62TryStageExtensionFixedFunction(
                device, type, primitiveCount, [&]() {
                    return R30SafeCandidateRaw(device,[&](){return DrawPrimitiveHook.stdcall<HRESULT>(
                        device, type, startVertex, primitiveCount);},
                    {OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::Primitive,{static_cast<unsigned>(type),startVertex,primitiveCount}});
                }, "DP");
            if (stageFixedFn != E_NOTIMPL)
                return stageFixedFn;
            const HRESULT xyzrhw = R30TryXyzrhwPrimitiveVB(
                device, type, startVertex, primitiveCount);
            if (xyzrhw != E_NOTIMPL)
                return xyzrhw;

            auto actual = [&]() {
                return R30SafeCandidateRaw(device,[&](){return DrawPrimitiveHook.stdcall<HRESULT>(
                    device, type, startVertex, primitiveCount);},
                    {OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::Primitive,{static_cast<unsigned>(type),startVertex,primitiveCount}});
            };
            auto r29 = [&]() {
                return R30DrawPrimitiveR29Hook.stdcall<HRESULT>(
                    device, type, startVertex, primitiveCount);
            };
            const auto lensDrawScopeDP =
                OutRunVR::GameSemantic::EffectiveScope();
            if (Settings::VRTelemetry &&
                (lensDrawScopeDP == OutRunVR::GameSemantic::RenderScope::ProjectedScreenEffect2D ||
                 lensDrawScopeDP == OutRunVR::GameSemantic::RenderScope::SceneEffect))
                spdlog::info(
                    "VR TRACE LENS DRAW CALL FULL: serial={} api=DP type={} "
                    "startVertex={} primitiveCount={} scope={}",
                    TopLevelDrawSerial(), static_cast<unsigned>(type),
                    startVertex, primitiveCount,
                    OutRunVR::GameSemantic::Name(lensDrawScopeDP));
            return R30GuardScreenSpace(
                device, actual, r29, "R30/DrawPrimitive");
        }

        HRESULT __stdcall DrawIndexedPrimitiveDestR30(
            IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
            INT baseVertexIndex, UINT minVertexIndex, UINT numVertices,
            UINT startIndex, UINT primitiveCount)
        {
            const auto drawSemanticValue =
                (device && IsGameDevice(device) && !InternalStereoPass)
                ? OutRunVR::GameSemantic::ConsumeForDraw()
                : OutRunVR::GameSemantic::EffectiveScope();
            OutRunVR::GameSemantic::ScopedRenderSemantic drawSemantic(
                drawSemanticValue);
            R30TracePreRestartHudEligibility(device, 1u);
            R30BeforeScreenDrawForSkyGlow(device, drawSemanticValue);
            // F11 external ImGui uses fixed-function XYZ+orthographic
            // DrawIndexedPrimitive, never XYZRHW or a vertex shader.
            const HRESULT externalImGui = R30TryExternalImGuiIndexed(
                device, [&]() {
                    return R30SafeCandidateRaw(device,[&](){return DrawIndexedPrimitiveHook.stdcall<HRESULT>(
                        device, type, baseVertexIndex, minVertexIndex,
                        numVertices, startIndex, primitiveCount);},
                    {OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::Indexed,{static_cast<unsigned>(type),static_cast<unsigned>(baseVertexIndex),minVertexIndex,numVertices,startIndex,primitiveCount}});
                });
            if (externalImGui != E_NOTIMPL)
                return externalImGui;

            // HMD-confirmed R62 path for ordinal 4th/5th and exact ScreenHud
            // D3DXSprite fixed-function indexed quads. The external ImGui
            // path above remains exclusive and independent.
            const HRESULT fixedFnSprite =
                R62TryFixedFunctionSpriteIndexed(
                    device, type, baseVertexIndex, minVertexIndex,
                    numVertices, startIndex, primitiveCount);
            // This reports only R62's fixed-function candidate rejection:
            // the same physical DIP can still be handled by XYZRHW, shader
            // HUD or the original R29 fallback below. It is not a final
            // result-HUD draw/Present rejection.
            if (device && IsGameDevice(device) && !InternalStereoPass &&
                Settings::VRTelemetry && R30IsExactResultHudDraw() &&
                fixedFnSprite == E_NOTIMPL)
            {
                static std::atomic<std::uint64_t> rejectedResults{ 0 };
                const auto n = rejectedResults.fetch_add(1,
                    std::memory_order_relaxed) + 1;
                if (n <= 16 || (n & (n - 1)) == 0)
                {
                    const auto command =
                        OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
                    DWORD liveFvf = 0;
                    IDirect3DVertexShader9* liveVs = nullptr;
                    const HRESULT fvfHr = device->GetFVF(&liveFvf);
                    const HRESULT vsHr = device->GetVertexShader(&liveVs);
                    spdlog::info(
                        "VR R26 RESULT_HUD_REJECT: stage=R62_ONLY finalRoute=UNDETERMINED api=DIP producer={} node={} epoch={} cachedVS={} liveVS={} vsHr=0x{:08X} fvf=0x{:X} fvfHr=0x{:08X} seeded={} incomplete={} hits={}",
                        OutRunVR::GameSemantic::Name(command.producer),
                        command.queueNode, command.queueEpoch,
                        CurrentVertexShaderIdentity.load(std::memory_order_acquire),
                        static_cast<const void*>(liveVs),
                        static_cast<unsigned>(vsHr),
                        static_cast<unsigned>(liveFvf),
                        static_cast<unsigned>(fvfHr), R9StereoSeeded,
                        FrameStereoIncomplete, n);
                    if (liveVs)
                        liveVs->Release();
                }
            }
            if (fixedFnSprite != E_NOTIMPL)
                return fixedFnSprite;

            const HRESULT xyzrhw = R30TryXyzrhwIndexedPrimitiveVB(
                device, type, baseVertexIndex, minVertexIndex, numVertices,
                startIndex, primitiveCount);
            if (xyzrhw != E_NOTIMPL)
                return xyzrhw;

            auto actual = [&]() {
                return R30SafeCandidateRaw(device,[&](){return DrawIndexedPrimitiveHook.stdcall<HRESULT>(device, type,
                    baseVertexIndex, minVertexIndex, numVertices, startIndex,
                    primitiveCount);},
                    {OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::Indexed,{static_cast<unsigned>(type),static_cast<unsigned>(baseVertexIndex),minVertexIndex,numVertices,startIndex,primitiveCount}});
            };
            auto r29 = [&]() {
                return R30DrawIndexedPrimitiveR29Hook.stdcall<HRESULT>(device, type,
                    baseVertexIndex, minVertexIndex, numVertices, startIndex,
                    primitiveCount);
            };
            const auto lensDrawScopeDIP =
                OutRunVR::GameSemantic::EffectiveScope();
            if (Settings::VRTelemetry &&
                (lensDrawScopeDIP == OutRunVR::GameSemantic::RenderScope::ProjectedScreenEffect2D ||
                 lensDrawScopeDIP == OutRunVR::GameSemantic::RenderScope::SceneEffect))
                spdlog::info(
                    "VR TRACE LENS DRAW CALL FULL: serial={} api=DIP type={} "
                    "baseVertex={} minVertex={} numVertices={} startIndex={} "
                    "primitiveCount={} scope={}",
                    TopLevelDrawSerial(), static_cast<unsigned>(type),
                    baseVertexIndex, minVertexIndex, numVertices, startIndex,
                    primitiveCount,
                    OutRunVR::GameSemantic::Name(lensDrawScopeDIP));
            return R30GuardScreenSpace(
                device, actual, r29, "R30/DrawIndexedPrimitive");
        }


        HRESULT __stdcall DrawPrimitiveUPDestR30(
            IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
            UINT primitiveCount, const void* data, UINT stride)
        {
            const auto drawSemanticValue =
                (device && IsGameDevice(device) && !InternalStereoPass)
                ? OutRunVR::GameSemantic::ConsumeForDraw()
                : OutRunVR::GameSemantic::EffectiveScope();
            OutRunVR::GameSemantic::ScopedRenderSemantic drawSemantic(
                drawSemanticValue);
            R30TracePreRestartHudEligibility(device, 2u);
            R30BeforeScreenDrawForSkyGlow(device, drawSemanticValue);
            // FVF142 is XYZ(12) + diffuse(4) + UV(8). Native D3D9 owns
            // validation of the caller's memory; never reinterpret XYZRHW.
            if (data && stride >= 24u)
            {
                const HRESULT stageFixedFn = R62TryStageExtensionFixedFunction(
                    device, type, primitiveCount, [&]() {
                        return R30SafeCandidateRaw(device,[&](){return DrawPrimitiveUPHook.stdcall<HRESULT>(
                            device, type, primitiveCount, data, stride);},
                    {OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::PrimitiveUP,{static_cast<unsigned>(type),primitiveCount,stride}},true);
                    }, "DPUP");
                if (stageFixedFn != E_NOTIMPL)
                    return stageFixedFn;
            }
            const HRESULT xyzrhw = R30TryXyzrhwPrimitiveUP(
                device, type, primitiveCount, data, stride);
            if (xyzrhw != E_NOTIMPL)
                return xyzrhw;

            auto actual = [&]() {
                return R30SafeCandidateRaw(device,[&](){return DrawPrimitiveUPHook.stdcall<HRESULT>(
                    device, type, primitiveCount, data, stride);},
                    {OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::PrimitiveUP,{static_cast<unsigned>(type),primitiveCount,stride}},true);
            };
            auto r29 = [&]() {
                return R30DrawPrimitiveUPR29Hook.stdcall<HRESULT>(
                    device, type, primitiveCount, data, stride);
            };
            const auto lensDrawScopeDPUP =
                OutRunVR::GameSemantic::EffectiveScope();
            if (Settings::VRTelemetry &&
                (lensDrawScopeDPUP == OutRunVR::GameSemantic::RenderScope::ProjectedScreenEffect2D ||
                 lensDrawScopeDPUP == OutRunVR::GameSemantic::RenderScope::SceneEffect))
                spdlog::info(
                    "VR TRACE LENS DRAW CALL FULL: serial={} api=DPUP type={} "
                    "primitiveCount={} vertexData=0x{:X} stride={} scope={}",
                    TopLevelDrawSerial(), static_cast<unsigned>(type),
                    primitiveCount, reinterpret_cast<std::uintptr_t>(data),
                    stride, OutRunVR::GameSemantic::Name(lensDrawScopeDPUP));
            return R30GuardScreenSpace(
                device, actual, r29, "R30/DrawPrimitiveUP");
        }

        HRESULT __stdcall DrawIndexedPrimitiveUPDestR30(
            IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
            UINT minVertexIndex, UINT numVertices, UINT primitiveCount,
            const void* indexData, D3DFORMAT indexFormat,
            const void* vertexData, UINT stride)
        {
            const auto drawSemanticValue =
                (device && IsGameDevice(device) && !InternalStereoPass)
                ? OutRunVR::GameSemantic::ConsumeForDraw()
                : OutRunVR::GameSemantic::EffectiveScope();
            OutRunVR::GameSemantic::ScopedRenderSemantic drawSemantic(
                drawSemanticValue);
            R30TracePreRestartHudEligibility(device, 3u);
            R30BeforeScreenDrawForSkyGlow(device, drawSemanticValue);
            if (indexData && vertexData && stride >= 24u && numVertices != 0 &&
                (indexFormat == D3DFMT_INDEX16 || indexFormat == D3DFMT_INDEX32))
            {
                const HRESULT stageFixedFn = R62TryStageExtensionFixedFunction(
                    device, type, primitiveCount, [&]() {
                        return R30SafeCandidateRaw(device,[&](){return DrawIndexedPrimitiveUPHook.stdcall<HRESULT>(
                            device, type, minVertexIndex, numVertices, primitiveCount,
                            indexData, indexFormat, vertexData, stride);},
                    {OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::IndexedUP,{static_cast<unsigned>(type),minVertexIndex,numVertices,primitiveCount,static_cast<unsigned>(indexFormat),stride}},true,true);
                    }, "DIPUP");
                if (stageFixedFn != E_NOTIMPL)
                    return stageFixedFn;
            }
            const HRESULT xyzrhw = R30TryXyzrhwIndexedPrimitiveUP(
                device, type, minVertexIndex, numVertices, primitiveCount,
                indexData, indexFormat, vertexData, stride);
            if (xyzrhw != E_NOTIMPL)
                return xyzrhw;

            auto actual = [&]() {
                return R30SafeCandidateRaw(device,[&](){return DrawIndexedPrimitiveUPHook.stdcall<HRESULT>(device, type,
                    minVertexIndex, numVertices, primitiveCount, indexData,
                    indexFormat, vertexData, stride);},
                    {OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::IndexedUP,{static_cast<unsigned>(type),minVertexIndex,numVertices,primitiveCount,static_cast<unsigned>(indexFormat),stride}},true,true);
            };
            auto r29 = [&]() {
                return R30DrawIndexedPrimitiveUPR29Hook.stdcall<HRESULT>(device,
                    type, minVertexIndex, numVertices, primitiveCount,
                    indexData, indexFormat, vertexData, stride);
            };
            const auto lensDrawScopeDIPUP =
                OutRunVR::GameSemantic::EffectiveScope();
            if (Settings::VRTelemetry &&
                (lensDrawScopeDIPUP == OutRunVR::GameSemantic::RenderScope::ProjectedScreenEffect2D ||
                 lensDrawScopeDIPUP == OutRunVR::GameSemantic::RenderScope::SceneEffect))
                spdlog::info(
                    "VR TRACE LENS DRAW CALL FULL: serial={} api=DIPUP type={} "
                    "minVertex={} numVertices={} primitiveCount={} indexData=0x{:X} "
                    "indexFormat={} vertexData=0x{:X} stride={} scope={}",
                    TopLevelDrawSerial(), static_cast<unsigned>(type),
                    minVertexIndex, numVertices, primitiveCount,
                    reinterpret_cast<std::uintptr_t>(indexData),
                    static_cast<unsigned>(indexFormat),
                    reinterpret_cast<std::uintptr_t>(vertexData), stride,
                    OutRunVR::GameSemantic::Name(lensDrawScopeDIPUP));
            return R30GuardScreenSpace(
                device, actual, r29, "R30/DrawIndexedPrimitiveUP");
        }

        void R30RollbackHooks() noexcept
        {
            R30ResetR29Hook = {};
            R30PresentR29Hook = {};
            R30DrawIndexedPrimitiveUPR29Hook = {};
            R30DrawPrimitiveUPR29Hook = {};
            R30DrawIndexedPrimitiveR29Hook = {};
            R30DrawPrimitiveR29Hook = {};
        }

        bool R30EnableHooks() noexcept
        {
            SafetyHookInline* hooks[]{
                &R30PresentR29Hook,
                &R30ResetR29Hook,
                &R30DrawPrimitiveR29Hook,
                &R30DrawIndexedPrimitiveR29Hook,
                &R30DrawPrimitiveUPR29Hook,
                &R30DrawIndexedPrimitiveUPR29Hook
            };
            for (auto* hook : hooks)
            {
                if (!*hook || !hook->enable().has_value())
                    return false;
            }
            return true;
        }

        DWORD WINAPI R30InstallThread(void*)
        {
            using State = OutRunVR::RuntimeEligibility::InstallState;
            R30InstallState.store(State::Pending, std::memory_order_release);

            for (int attempt = 0; attempt < 4800; ++attempt)
            {
                if (Game::D3DDevice_ptr && *Game::D3DDevice_ptr)
                    R30InstallBufferCreationHooks(*Game::D3DDevice_ptr);

                const auto r29 = R26InstallState.load(
                    std::memory_order_acquire);
                if (r29 == State::Failed)
                {
                    R30RollbackBufferShadowHooks();
                    R30InstallState.store(State::Failed,
                        std::memory_order_release);
                    HookManager::ReportAsyncResult("OpenXRVRStereoR30HUD", false);
                    spdlog::error(
                        "VR R30 HUD: R29 prerequisite failed; R29 remains active without screen-space FOV correction");
                    return 0;
                }

                if (r29 == State::Ready)
                {
                    const auto disabled = safetyhook::InlineHook::StartDisabled;
                    R30PresentR29Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&PresentDestR27),
                        PresentDestR30, disabled);
                    R30ResetR29Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&ResetDestR22),
                        ResetDestR30, disabled);
                    R30DrawPrimitiveR29Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawPrimitiveDestR26),
                        DrawPrimitiveDestR30, disabled);
                    R30DrawIndexedPrimitiveR29Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawIndexedPrimitiveDestR26),
                        DrawIndexedPrimitiveDestR30, disabled);
                    R30DrawPrimitiveUPR29Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawPrimitiveUPDestR26),
                        DrawPrimitiveUPDestR30, disabled);
                    R30DrawIndexedPrimitiveUPR29Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawIndexedPrimitiveUPDestR26),
                        DrawIndexedPrimitiveUPDestR30, disabled);

                    if (!R30EnableHooks())
                    {
                        R30RollbackHooks();
                        R30RollbackBufferShadowHooks();
                        R30InstallState.store(State::Failed,
                            std::memory_order_release);
                        HookManager::ReportAsyncResult(
                            "OpenXRVRStereoR30HUD", false);
                        spdlog::error(
                            "VR R30 HUD: disabled-first hook transaction failed; R29 remains active");
                        return 0;
                    }

                    R30InstallState.store(State::Ready,
                        std::memory_order_release);
                    HookManager::ReportAsyncResult(
                        "OpenXRVRStereoR30HUD", true);
                    spdlog::info(
                        "VR R47 HUD: canonical EXE sprite-queue semantics own HUD transforms; unknown draw heuristics are disabled; HudScale={:.2f}; exact original-mod world-billboard tags override queue HUD ownership",
                        R30HudScaleValue());
                    return 0;
                }
                Sleep(25);
            }

            R30RollbackBufferShadowHooks();
            R30InstallState.store(State::Failed, std::memory_order_release);
            HookManager::ReportAsyncResult("OpenXRVRStereoR30HUD", false);
            spdlog::error(
                "VR R30 HUD: timed out waiting for R29; R29 remains active");
            return 0;
        }

        class VRStereoR30HudHook final : public Hook
        {
        public:
            std::string_view description() override
            {
                return "OpenXRVRStereoR30HUD";
            }
            bool validate() override { return true; }
            bool apply() override
            {
                using State = OutRunVR::RuntimeEligibility::InstallState;
                R30InstallState.store(State::Pending,
                    std::memory_order_release);
                HANDLE thread = CreateThread(nullptr, 0,
                    R30InstallThread, nullptr, 0, nullptr);
                if (!thread)
                {
                    R30InstallState.store(State::Failed,
                        std::memory_order_release);
                    return false;
                }
                CloseHandle(thread);
                return true;
            }
            static VRStereoR30HudHook instance;
        };

        VRStereoR30HudHook VRStereoR30HudHook::instance;
    }
}


namespace OutRunVRStereo
{
    namespace
    {
        class VRR26HudSafeCompareMarkerHook final : public Hook
        {
        public:
            std::string_view description() override
            {
                return "OpenXVRR26HudSafeCompare";
            }
            bool validate() override { return true; }
            bool apply() override
            {
                spdlog::warn(
                    "VR R26+HUD SAFE TEST: R26/R23 world path + R30 HUD/XYZRHW/SkyGlow overlay ACTIVE");
                return true;
            }
            static VRR26HudSafeCompareMarkerHook instance;
        };
        VRR26HudSafeCompareMarkerHook
            VRR26HudSafeCompareMarkerHook::instance;
    }
}