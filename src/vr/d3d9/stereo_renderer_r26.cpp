// R26/R28 tracked-occlusion + world classification correction overlay.
//
// R23 remains the recovery/baseline authority. R26 keeps proven write-free
// D3D9 occlusion-query proxy draws single-execution without poisoning the whole
// Present. R27 removes R13's draw-time shader-identity masking for perspective
// effects. R28 additionally recognizes a verified perspective-world WVP that
// legitimately survives a vertex-shader switch: when c64..c67, pose generation,
// and the saved projection still match, the existing R9 per-eye path is reused
// instead of silently demoting the draw to zero-disparity NonWorld.
//
// MRT hazards, query tracking failures, fixed-function draws, projection changes,
// unknown WVPs, and constant mismatches remain fail-closed through R13/R23/R9.

#include <algorithm>
#include <array>
#include <cstdint>
#include "stereo_renderer_r23.cpp"
#include "shader_fingerprint_gpl.hpp"
#include "../game/render_semantics.hpp"

namespace OutRunVRRenderer
{
    bool GetR28VerifiedProjection(float outProjection[16],
        std::uint32_t& generation, std::uint32_t& poseSequence) noexcept;
    bool R28PerspectiveWorldSemantic() noexcept;
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
    unsigned InspectR26SkySource(IDirect3DDevice9* device,
        std::uintptr_t shader, std::uint64_t serial) noexcept;
#endif
}

namespace OutRunVRStereo
{
    namespace
    {
        SafetyHookInline R26DrawPrimitiveR23Hook{};
        SafetyHookInline R26DrawIndexedPrimitiveR23Hook{};
        SafetyHookInline R26DrawPrimitiveUPR23Hook{};
        SafetyHookInline R26DrawIndexedPrimitiveUPR23Hook{};
        SafetyHookInline R27PresentR23Hook{};

        // Lower-layer correction hooks: these intercept R13 only after R23/R22
        // have already performed top-level accounting and safety checks.
        SafetyHookInline R27DrawPrimitiveR13Hook{};
        SafetyHookInline R27DrawIndexedPrimitiveR13Hook{};
        SafetyHookInline R27DrawPrimitiveUPR13Hook{};
        SafetyHookInline R27DrawIndexedPrimitiveUPR13Hook{};

        std::atomic<OutRunVR::RuntimeEligibility::InstallState> R26InstallState{
            OutRunVR::RuntimeEligibility::InstallState::Pending };

        std::uint64_t R26TrackedOcclusionSingleExec = 0;
        std::uint64_t R26OcclusionWriteRejects = 0;
        std::uint64_t R26OcclusionUnreliableStateRejects = 0;
        std::uint64_t R27WorldEffectDraws = 0;
        std::uint64_t R27EffectStateResyncs = 0;
        std::uint64_t R27LastEffectStateSyncDrawSerial = 0;
        std::uint64_t R27EffectStateSyncEpoch = ~std::uint64_t{0};
        std::uint64_t R28ShaderEpochWorldRebinds = 0;
        std::uint64_t R28RebindNoVerified = 0;
        std::uint64_t R28RebindConstantMismatch = 0;
        std::uint64_t R28RebindProjectionMismatch = 0;
        std::uint64_t R28RebindSemanticReject = 0;
        std::uint64_t R28RebindPoseReject = 0;
        bool R26FirstTrackedOcclusionLogged = false;
        bool R26FirstOcclusionWriteRejectLogged = false;
        bool R26FirstOcclusionUnreliableStateLogged = false;
        bool R27FirstWorldEffectLogged = false;
        bool R28FirstShaderEpochWorldLogged = false;

        LARGE_INTEGER R27PerfFrequency{};
        ULONGLONG R27PerfLastLogMs = 0;
        double R27PresentTotalMs = 0.0;
        double R27PresentMaxMs = 0.0;
        std::uint64_t R27PresentSamples = 0;
        std::uint64_t R27PerfLastDrawSerial = 0;
        std::uint64_t R27PerfLastPresentSamples = 0;
        std::uint64_t R46ShaderFingerprintPairs = 0;

        // R28 is the confirmed active Present producer in Quest/VDXR runtime
        // logs even when upper R32 frame-spike hooks did not emit samples.
        // Per-thread bounded fixed-storage data avoids dynamic allocations on
        // the source/game render thread during crowded-stage frame drops.
        struct R28ActivePacingWindow
        {
            std::array<std::uint32_t, 640> sampleUs{};
            std::size_t sampled = 0;
            std::uint64_t frames = 0;
            std::uint64_t sumUs = 0;
            std::uint64_t maxUs = 0;
            std::uint64_t maxPresentUs = 0;
            std::uint64_t over16667 = 0; // <=60 FPS
            std::uint64_t over20000 = 0; // <=50 FPS
            std::uint64_t over25000 = 0;
            std::uint64_t over33333 = 0;
            std::uint64_t peakDraws = 0;
            std::uint64_t peakDrawsAtDip = 0;
            // Wall clock "prep" is work after the preceding Present returned
            // until the next Present begins, including waits and game logic.
            // GetThreadTimes measures render-thread CPU (kernel+user); the
            // residual is non-CPU time, NOT proof of a GPU fence or XR stall.
            std::uint64_t cpuSamples = 0;
            double prepMsTotal = 0.0;
            double maxPrepMs = 0.0;
            double threadCpuMsTotal = 0.0;
            double maxThreadCpuMs = 0.0;
            double nonCpuMsTotal = 0.0;
            double maxNonCpuMs = 0.0;
            std::uint64_t slowCpuDominant = 0;
            std::uint64_t slowNonCpuDominant = 0;
            std::uint64_t slowMixed = 0;
            std::uint64_t slowNoCpuSample = 0;
            // Preserve the exact worst slow source frame for one bounded
            // window report, rather than blocking the Present thread on a
            // synchronous warning at every dip/tier escalation.
            struct WorstDip
            {
                double elapsedMs = 0.0;
                double presentMs = 0.0;
                std::uint64_t draws = 0;
                std::uint64_t serial = 0;
                std::uint8_t tier = 0;
                double prepMs = 0.0;
                double threadCpuMs = 0.0;
                double nonCpuMs = 0.0;
                bool cpuKnown = false;
                DWORD threadId = 0;
            } worstDip{};
            ULONGLONG startedMs = 0;
        };
        thread_local R28ActivePacingWindow R28Pacing{};
        thread_local LONGLONG R28PreviousPresentEndQpc = 0;
        thread_local std::uint64_t R28PreviousDrawSerial = 0;
        thread_local std::uint64_t R28PreviousThreadCpu100ns = 0;
        thread_local bool R28PreviousThreadCpuValid = false;
        thread_local bool R27TelemetryActiveOnThread = false;

        std::uint64_t R28ThreadCpuTime100ns(
            const FILETIME& kernel, const FILETIME& user) noexcept
        {
            const auto toTicks = [](const FILETIME& time) noexcept {
                return (static_cast<std::uint64_t>(time.dwHighDateTime) << 32)
                    | time.dwLowDateTime;
            };
            return toTicks(kernel) + toTicks(user);
        }

        void R28RecordActiveFramePacing(
            const LARGE_INTEGER& begin, const LARGE_INTEGER& end) noexcept
        {
            // Include CORRECTNESS sessions: the user may only test once, and
            // performance-profile-specific flags were disabled in that run.
            if (!Settings::VRTelemetry || R27PerfFrequency.QuadPart <= 0)
                return;
            const std::uint64_t serial = TopLevelDrawSerial();
            const std::uint64_t draws = serial >= R28PreviousDrawSerial
                ? serial - R28PreviousDrawSerial : 0;
            R28PreviousDrawSerial = serial;
            const LONGLONG previous = R28PreviousPresentEndQpc;
            R28PreviousPresentEndQpc = end.QuadPart;

            // One inexpensive OS render-thread CPU sample per Present.
            // Compare successive samples only from this same thread (TLS).
            // The measurement includes gameplay, driver calls and Present.
            FILETIME creation{}, exitTime{}, kernel{}, user{};
            const bool cpuReadOk = GetThreadTimes(GetCurrentThread(),
                &creation, &exitTime, &kernel, &user) != FALSE;
            const auto cpuTotal = cpuReadOk
                ? R28ThreadCpuTime100ns(kernel, user) : 0;
            const bool cpuDeltaOk = cpuReadOk &&
                R28PreviousThreadCpuValid &&
                cpuTotal >= R28PreviousThreadCpu100ns;
            const auto cpuDelta = cpuDeltaOk
                ? cpuTotal - R28PreviousThreadCpu100ns : 0;
            R28PreviousThreadCpu100ns = cpuTotal;
            R28PreviousThreadCpuValid = cpuReadOk;
            if (previous <= 0 || end.QuadPart <= previous)
                return;

            const double hz = static_cast<double>(R27PerfFrequency.QuadPart);
            const double elapsedMs = static_cast<double>(
                end.QuadPart - previous) * 1000.0 / hz;
            const double presentMs = static_cast<double>(
                end.QuadPart - begin.QuadPart) * 1000.0 / hz;
            if (!(elapsedMs > 0.0) || elapsedMs > 30000.0 ||
                !(presentMs >= 0.0))
                return;
            const auto frameUs = static_cast<std::uint64_t>(elapsedMs * 1000.0);
            const auto presentUs = static_cast<std::uint64_t>(presentMs * 1000.0);
            const double prepMs = begin.QuadPart >= previous
                ? static_cast<double>(begin.QuadPart - previous) *
                    1000.0 / hz : 0.0;
            const double rawCpuMs = static_cast<double>(cpuDelta) / 10000.0;
            // GetThreadTimes has OS-dependent sampling granularity. Reject
            // physically impossible deltas instead of misclassifying them.
            const bool cpuKnown = cpuDeltaOk &&
                rawCpuMs <= elapsedMs * 1.15;
            const double threadCpuMs = cpuKnown ? rawCpuMs : 0.0;
            const double nonCpuMs = cpuKnown
                ? (std::max)(0.0, elapsedMs - threadCpuMs) : 0.0;
            auto& w = R28Pacing;
            const ULONGLONG nowMs = GetTickCount64();
            if (!w.startedMs)
                w.startedMs = nowMs;
            ++w.frames;
            w.sumUs += frameUs;
            w.maxUs = (std::max)(w.maxUs, frameUs);
            w.maxPresentUs = (std::max)(w.maxPresentUs, presentUs);
            w.peakDraws = (std::max)(w.peakDraws, draws);
            w.prepMsTotal += prepMs;
            w.maxPrepMs = (std::max)(w.maxPrepMs, prepMs);
            if (cpuKnown)
            {
                ++w.cpuSamples;
                w.threadCpuMsTotal += threadCpuMs;
                w.maxThreadCpuMs = (std::max)(w.maxThreadCpuMs, threadCpuMs);
                w.nonCpuMsTotal += nonCpuMs;
                w.maxNonCpuMs = (std::max)(w.maxNonCpuMs, nonCpuMs);
            }
            if (elapsedMs >= (1000.0 / 50.0))
            {
                if (!cpuKnown) ++w.slowNoCpuSample;
                else if (threadCpuMs >= elapsedMs * 0.70)
                    ++w.slowCpuDominant;
                else if (nonCpuMs >= elapsedMs * 0.50)
                    ++w.slowNonCpuDominant;
                else ++w.slowMixed;
            }
            if (w.sampled < w.sampleUs.size())
                w.sampleUs[w.sampled++] = static_cast<std::uint32_t>(frameUs);
            // Exact 60/50 FPS durations avoid integer microsecond truncation.
            if (elapsedMs >= (1000.0 / 60.0)) ++w.over16667;
            if (elapsedMs >= (1000.0 / 50.0)) ++w.over20000;
            if (frameUs >= 25000)
            {
                ++w.over25000;
                w.peakDrawsAtDip = (std::max)(w.peakDrawsAtDip, draws);
            }
            if (frameUs >= 33333) ++w.over33333;

            // Classify every dip, but defer the expensive logger call.
            // Worst elapsed source-frame duration is the useful p99-tail
            // diagnostic; do not replace it with a milder cooldown sample.
            const std::uint8_t dipTier = frameUs >= 33333 ? 4
                : frameUs >= 25000 ? 3
                : elapsedMs >= (1000.0 / 50.0) ? 2
                : elapsedMs >= (1000.0 / 60.0) ? 1 : 0;
            if (dipTier != 0 && elapsedMs > w.worstDip.elapsedMs)
            {
                auto& peak = w.worstDip;
                peak.elapsedMs = elapsedMs;
                peak.presentMs = presentMs;
                peak.draws = draws;
                peak.serial = serial;
                peak.tier = dipTier;
                peak.prepMs = prepMs;
                peak.threadCpuMs = threadCpuMs;
                peak.nonCpuMs = nonCpuMs;
                peak.cpuKnown = cpuKnown;
                peak.threadId = GetCurrentThreadId();
            }

            if (nowMs - w.startedMs < 5000)
                return;
            // A single machine-parseable dip event preserves frame/CPU/draw
            // attribution for the exact worst source frame in this window.
            // No synchronous warning is issued inside a frame's hot path.
            if (w.worstDip.tier != 0)
            {
                static constexpr const char* DipBands[]{
                    "NONE", "BELOW60", "BELOW50", "BELOW40", "BELOW30"
                };
                const auto& peak = w.worstDip;
                spdlog::warn(
                    "VR R28 FRAME DIP: frameMs={:.3f} presentMs={:.3f} estimateFps={:.1f} draws={} frameSerial={} band={} prepMs={:.3f} threadCpuMs={:.3f} nonCpuMs={:.3f} cpuKnown={} renderTid={} marker=R28_ACTIVE",
                    peak.elapsedMs, peak.presentMs, 1000.0 / peak.elapsedMs,
                    peak.draws, peak.serial, DipBands[peak.tier],
                    peak.prepMs, peak.threadCpuMs, peak.nonCpuMs,
                    peak.cpuKnown ? 1 : 0, peak.threadId);
            }
            // P95/P99 represent source Present-end intervals, NOT HMD
            // compositor/reprojection FPS or GPU-execution duration.
            std::array<std::uint32_t, 640> sorted = w.sampleUs;
            std::sort(sorted.begin(), sorted.begin() + w.sampled);
            const auto percentile = [&](std::size_t pct) noexcept {
                if (!w.sampled) return std::uint32_t{0};
                const std::size_t index =
                    (w.sampled * pct + 99) / 100 - 1;
                return sorted[(std::min)(index, w.sampled - 1)];
            };
            spdlog::info(
                "VR R28 FRAME WINDOW 5s: frames={} sampled={} avgMs={:.3f} p95Ms={:.3f} p99Ms={:.3f} maxMs={:.3f} presentMaxMs={:.3f} over16ms={} over20ms={} over25ms={} over33ms={} drawPeak={} drawPeakAtDip={}",
                w.frames, w.sampled,
                w.frames ? static_cast<double>(w.sumUs) /
                    static_cast<double>(w.frames) / 1000.0 : 0.0,
                percentile(95) / 1000.0,
                percentile(99) / 1000.0,
                w.maxUs / 1000.0,
                w.maxPresentUs / 1000.0,
                w.over16667, w.over20000, w.over25000, w.over33333,
                w.peakDraws, w.peakDrawsAtDip);
            spdlog::info(
                "VR R28 CPU WINDOW 5s: frames={} cpuSamples={} avgPrepMs={:.3f} maxPrepMs={:.3f} avgThreadCpuMs={:.3f} maxThreadCpuMs={:.3f} avgNonCpuMs={:.3f} maxNonCpuMs={:.3f} slowCpuDominant={} slowNonCpuDominant={} slowMixed={} slowNoCpuSample={}",
                w.frames, w.cpuSamples,
                w.frames ? w.prepMsTotal / static_cast<double>(w.frames) : 0.0,
                w.maxPrepMs,
                w.cpuSamples ? w.threadCpuMsTotal /
                    static_cast<double>(w.cpuSamples) : 0.0,
                w.maxThreadCpuMs,
                w.cpuSamples ? w.nonCpuMsTotal /
                    static_cast<double>(w.cpuSamples) : 0.0,
                w.maxNonCpuMs,
                w.slowCpuDominant, w.slowNonCpuDominant,
                w.slowMixed, w.slowNoCpuSample);
            w = {};
        }

        void R46TraceShaderFingerprint(IDirect3DDevice9* device,
            const R13EffectSnapshot& effect) noexcept
        {
            if (!OutRunVR::GplShaderFingerprint::TraceEnabled())
                return;

            const auto pair =
                OutRunVR::GplShaderFingerprint::CaptureCurrent(device);
            if (!OutRunVR::GplShaderFingerprint::RememberPair(pair))
                return;

            ++R46ShaderFingerprintPairs;
            spdlog::info(
                "VR GPL SHADER: pair={} vsHash={:016x} vsBytes={} vsPtr=0x{:x} psHash={:016x} psBytes={} psPtr=0x{:x} effect={} zKnown={} zEnabled={}",
                R46ShaderFingerprintPairs,
                pair.vertex.value, pair.vertex.bytecodeBytes,
                pair.vertexIdentity,
                pair.pixel.value, pair.pixel.bytecodeBytes,
                pair.pixelIdentity,
                static_cast<unsigned>(effect.classification),
                effect.zKnown ? 1 : 0,
                effect.zEnabled ? 1 : 0);
        }


        bool R26TrackedOcclusionNeedsSingleExecution(
            IDirect3DDevice9* device) noexcept
        {
            if (!IsGameDevice(device) || InternalStereoPass ||
                !TargetIsBackBuffer())
                return false;

            if (AnyAuxRenderTargetActive() || R13ForceMonoShadow ||
                OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire))
                return false;

            if (!StereoWanted() || !R9StereoSeeded)
                return false;

            return ActiveOcclusionQueries.load(std::memory_order_acquire) > 0;
        }

        bool R26TrackedOcclusionDrawIsWriteFree(
            IDirect3DDevice9* device) noexcept
        {
            if (!device ||
                (!OutRunVR::State::StateBlockTracker::R22Reliable() ||
                 OutRunVR::State::StateBlockTracker::CoverageLost()))
                return false;

            // Query-only occlusion draws are rare. Cached render-state values
            // are authoritative only while R22 Apply interception is reliable
            // and no StateBlock coverage loss has been observed.
            // If Apply coverage is lost, the caller must fall back to the
            // existing R23/R22/R13/R9 fail-closed path instead of trusting a
            // stale COLORWRITEENABLE=0 cache.
            // Query-only occlusion draws are rare. Reject known writers at
            // the first authoritative state instead of consulting all four
            // R22/D3D9 getters on every active-query geometry draw. This is
            // equivalent to the full write predicate whenever the states are
            // readable, and failed reads still fail closed.
            DWORD colorWrite = 0xFFFFFFFFu;
            if (!ReadTrackedRenderState(device, D3DRS_COLORWRITEENABLE, colorWrite) ||
                colorWrite != 0)
                return false;
            DWORD zWrite = TRUE;
            if (!ReadTrackedRenderState(device, D3DRS_ZWRITEENABLE, zWrite) ||
                zWrite != FALSE)
                return false;
            DWORD stencilEnable = FALSE;
            if (!ReadTrackedRenderState(device, D3DRS_STENCILENABLE, stencilEnable))
                return false;
            // Disabled stencil cannot write regardless of the (possibly
            // unreadable) stencil mask. A live stencil test must still prove
            // the zero write mask before allowing query-only single execution.
            if (stencilEnable == FALSE)
                return true;
            DWORD stencilWriteMask = 0xFFFFFFFFu;
            return ReadTrackedRenderState(
                device, D3DRS_STENCILWRITEMASK, stencilWriteMask) &&
                stencilWriteMask == 0;
        }

        template <typename ActualDraw, typename NormalR23Draw>
        HRESULT R26GuardTrackedOcclusion(IDirect3DDevice9* device,
            ActualDraw&& actualDraw, NormalR23Draw&& normalR23Draw,
            const char* site)
        {
            if (!OutRunVR::RuntimeEligibility::IsReady(R26InstallState))
                return normalR23Draw();

            if (!R26TrackedOcclusionNeedsSingleExecution(device))
                return normalR23Draw();

            // A valid cached COLORWRITEENABLE=0 is not authoritative after
            // StateBlock Apply coverage is lost. Never use the single-exec
            // shortcut in that state; preserve the established lower
            // fail-closed replay/mono policy instead.
            if ((!OutRunVR::State::StateBlockTracker::R22Reliable() ||
                 OutRunVR::State::StateBlockTracker::CoverageLost()))
            {
                ++R26OcclusionUnreliableStateRejects;
                if (!R26FirstOcclusionUnreliableStateLogged)
                {
                    R26FirstOcclusionUnreliableStateLogged = true;
                    spdlog::warn(
                        "VR R28 occlusion: R22 StateBlock tracking/coverage is unreliable; rejecting cached write-free shortcut and delegating to fail-closed lower path");
                }
                return normalR23Draw();
            }

            // Only a proven query-only proxy may bypass replay. A regular scene
            // draw bracketed by an occlusion query can still write visible color
            // or depth and therefore must take the existing fail-closed path.
            if (!R26TrackedOcclusionDrawIsWriteFree(device))
            {
                ++R26OcclusionWriteRejects;
                if (!R26FirstOcclusionWriteRejectLogged)
                {
                    R26FirstOcclusionWriteRejectLogged = true;
                    spdlog::warn(
                        "VR R28 occlusion: active query draw can write color/depth/stencil (or state is unreadable); keeping fail-closed replay policy");
                }
                return normalR23Draw();
            }

            // R23 normally owns this top-level boundary. Because this one draw
            // intentionally bypasses the R23->R22->R13->R9 replay chain, keep
            // its draw serial/live-state accounting explicitly in sync.
            NotifyTopLevelDraw(device);

            ++R26TrackedOcclusionSingleExec;
            ++OcclusionStereoRejects;
            if (!R26FirstTrackedOcclusionLogged)
            {
                R26FirstTrackedOcclusionLogged = true;
                spdlog::info(
                    "VR R28 occlusion: proven write-free active-query proxy executes once on the real game target; stereo Present remains eligible");
            }

            const HRESULT hr = actualDraw();
            if (FAILED(hr))
                R9Poison(OutRunVR::StereoFailureLeftDrawFailed, site, hr);
            return hr;
        }

        // Comparison-only compatibility gate restored from the e20/R28
        // hardware-good path. Current production R46 remains fail-closed on
        // shader-epoch changes; C1/C2/P4 explicitly opt into this stricter
        // historical experiment so we can isolate the regression without
        // changing the production path.
        bool R28CanRebindVerifiedWorld(IDirect3DDevice9* device,
            std::uintptr_t& verifiedShaderIdentity,
            std::uint64_t& verifiedShaderSerial) noexcept
        {
            verifiedShaderIdentity = 0;
            verifiedShaderSerial = 0;
            if (!IsGameDevice(device) || InternalStereoPass ||
                !TargetIsBackBuffer() || !StereoWanted() || !R9StereoSeeded)
                return false;
            if (AnyAuxRenderTargetActive() || R13ForceMonoShadow ||
                OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire) ||
                ActiveOcclusionQueries.load(std::memory_order_acquire) > 0)
                return false;
            if (CurrentVertexShaderIdentity.load(std::memory_order_acquire) == 0)
                return false;
            // R26/R28 is the fallback owner for ordinary world draws, not
            // the C993 sun. A centre with missing raw-c64 provenance must
            // retain the original draw instead of rebinding road/vehicle WVP.
            if (!OutRunVR::GameSemantic::QueueRenderActive() &&
                OutRunVR::GameSemantic::CurrentRenderProducerToken() ==
                    OutRunVR::GameSemantic::ProducerToken::LensFlareCentre)
                return false;
            if (!OutRunVRRenderer::R28PerspectiveWorldSemantic())
            {
                ++R28RebindSemanticReject;
                return false;
            }

            float verified[16]{};
            std::uint32_t generation = 0;
            std::uint32_t poseSequence = 0;
            std::uintptr_t storedShader = 0;
            std::uint64_t storedSerial = 0;
            if (!OutRunVRRenderer::GetLastVerifiedWvp(verified, generation,
                    poseSequence, storedShader, storedSerial))
            {
                ++R28RebindNoVerified;
                return false;
            }

            std::uintptr_t currentShader = 0;
            std::uint64_t currentSerial = 0;
            if (!GetCurrentShaderEpoch(currentShader, currentSerial))
                return false;
            if (currentShader == storedShader && currentSerial == storedSerial)
                return false;

            OutRunVRRenderer::LatchedStereoFrame stereo{};
            if (!OutRunVRRenderer::GetLatchedStereoFrame(stereo) ||
                generation == 0 || poseSequence == 0 ||
                poseSequence != stereo.poseSequence)
            {
                ++R28RebindPoseReject;
                return false;
            }

            float current[16]{};
            if (FAILED(device->GetVertexShaderConstantF(
                    OutRunWvpRegister, current, OutRunWvpRegisterCount)) ||
                !FloatArrayNear(current, verified, 16, VerifiedWvpEpsilon))
            {
                ++R28RebindConstantMismatch;
                return false;
            }

            float verifiedProjection[16]{};
            std::uint32_t projectionGeneration = 0;
            std::uint32_t projectionPoseSequence = 0;
            if (!OutRunVRRenderer::GetR28VerifiedProjection(verifiedProjection,
                    projectionGeneration, projectionPoseSequence) ||
                projectionGeneration != generation ||
                projectionPoseSequence != poseSequence)
            {
                ++R28RebindProjectionMismatch;
                return false;
            }

            D3DMATRIX currentProjection{};
            if (!ReadProjection(currentProjection) ||
                !FloatArrayNear(reinterpret_cast<const float*>(&currentProjection),
                    verifiedProjection, 16, VerifiedWvpEpsilon))
            {
                ++R28RebindProjectionMismatch;
                return false;
            }

#if defined(OUTRUN_VR_R26_HUD_COMPARE)
            // R28 temporarily exposes the upload epoch to R7, hiding the
            // draw's actual binding. For 4521C0, prove the live VS still
            // matches the CURRENT epoch, not necessarily the upload shader.
            // Rejecting only this continuation leaves the R13/R7 fallback.
            if (OutRunVR::GameSemantic::CapturePhysicalDrawCommand().scope ==
                OutRunVR::GameSemantic::RenderScope::WorldSky)
            {
                // A shader rebind must not relax the same-epoch sky route:
                // R7 needs the same Present's rotation basis, and a recording
                // StateBlock must not admit a synthetic shader epoch.
                if (OutRunVR::State::StateBlockTracker::Recording() ||
                    (FrameStereoPoseSequence && FrameStereoPoseSequence != poseSequence) ||
                    !GetQuestHeadInverseForPresent(poseSequence))
                    return false;
                IDirect3DVertexShader9* bound = nullptr;
                const HRESULT hr = device->GetVertexShader(&bound);
                const bool live = !FAILED(hr) && bound &&
                    reinterpret_cast<std::uintptr_t>(bound) == currentShader;
                if (bound) bound->Release();
                std::uintptr_t endShader = 0;
                std::uint64_t endSerial = 0;
                if (!live || !GetCurrentShaderEpoch(endShader, endSerial) ||
                    endShader != currentShader || endSerial != currentSerial)
                    return false;
            }
#endif
            verifiedShaderIdentity = storedShader;
            verifiedShaderSerial = storedSerial;
            return true;
        }

        template <typename R9Draw>
        HRESULT R28RunWithVerifiedWorldEpoch(IDirect3DDevice9* device,
            R9Draw&& r9Draw, bool& submitted)
        {
            submitted = false;
            // R51: restore the runtime-proven R28 shader-epoch world continuation,
            // but never let it steal queue HUD. SCREEN_OVERLAY_2D and SCREEN_HUD
            // stay exclusively owned by R30. An exact WORLD_BILLBOARD is allowed
            // through this gate only when the strict c64..c67 + projection +
            // pose-generation proof succeeds; in that case normal per-eye world
            // stereo is exactly the desired ownership for a car-attached marker.
            const auto semanticScope =
                OutRunVR::GameSemantic::EffectiveScope();
            if (semanticScope ==
                    OutRunVR::GameSemantic::RenderScope::ScreenOverlay2D ||
                semanticScope ==
                    OutRunVR::GameSemantic::RenderScope::ScreenHud)
            {
                ++R28RebindSemanticReject;
                return E_NOTIMPL;
            }

            std::uintptr_t verifiedShaderIdentity = 0;
            std::uint64_t verifiedShaderSerial = 0;
            if (!R28CanRebindVerifiedWorld(device,
                    verifiedShaderIdentity, verifiedShaderSerial))
                return E_NOTIMPL;

            const std::uintptr_t savedIdentity =
                CurrentVertexShaderIdentity.exchange(
                    verifiedShaderIdentity, std::memory_order_acq_rel);
            const std::uint64_t savedSerial =
                VertexShaderSerial.exchange(
                    verifiedShaderSerial, std::memory_order_acq_rel);

            // E_NOTIMPL is also a possible result from a downstream device or
            // wrapper. It is only a decline when this callback was never called.
            submitted = true;
            const HRESULT hr = r9Draw();

            // A D3D draw should not change the bound vertex shader. Restore only
            // if no unexpected nested setter changed the synthetic epoch.
            std::uintptr_t expectedIdentity = verifiedShaderIdentity;
            CurrentVertexShaderIdentity.compare_exchange_strong(
                expectedIdentity, savedIdentity,
                std::memory_order_acq_rel, std::memory_order_acquire);
            std::uint64_t expectedSerial = verifiedShaderSerial;
            VertexShaderSerial.compare_exchange_strong(
                expectedSerial, savedSerial,
                std::memory_order_acq_rel, std::memory_order_acquire);

            ++R28ShaderEpochWorldRebinds;
            if (!R28FirstShaderEpochWorldLogged)
            {
                R28FirstShaderEpochWorldLogged = true;
                spdlog::info(
                    "VR R28 WORLD: perspective draw kept verified per-eye WVP across a vertex-shader epoch change because c64..c67, projection, and pose generation still match");
            }
            return hr;
        }

        bool R27ShouldBypassLegacyZeroDisparity(
            IDirect3DDevice9* device,
            const R13EffectSnapshot& effect) noexcept
        {
            if (!IsGameDevice(device) || InternalStereoPass ||
                !TargetIsBackBuffer() || !StereoWanted() || !R9StereoSeeded)
                return false;
            if (AnyAuxRenderTargetActive() || R13ForceMonoShadow ||
                OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire) ||
                ActiveOcclusionQueries.load(std::memory_order_acquire) > 0)
                return false;
            if (effect.classification != R13EffectClass::Flat ||
                !effect.zKnown || !effect.zEnabled)
                return false;

            // Only a positively classified depth-tested fragile effect can
            // bypass legacy zero-disparity for spatial smoke/skid/decal draws.

            // StateBlock::Apply can bypass tracked setters. Resynchronize live
            // viewport/scissor at least once per Present and periodically during
            // effect-heavy passes, without restoring the old per-draw query cost.
            if (R27EffectStateSyncEpoch != PresentEpoch ||
                TopLevelDrawSerial() - R27LastEffectStateSyncDrawSerial >= 256)
            {
                R22ScissorSnapshot actual{};
                if (!R23CaptureActualGameState(
                        device, actual, "R28EffectDraw", true))
                    return false;
                R27EffectStateSyncEpoch = PresentEpoch;
                R27LastEffectStateSyncDrawSerial = TopLevelDrawSerial();
                ++R27EffectStateResyncs;
            }
            return true;
        }

        // Compatibility entry point for R29/C1/C2 comparison owners. The R26
        // production path passes an already captured snapshot so it still pays
        // only one live render-state read; older comparison code can request a
        // fresh snapshot through this overload.
        bool R27ShouldBypassLegacyZeroDisparity(
            IDirect3DDevice9* device) noexcept
        {
            const R13EffectSnapshot effect =
                R13CaptureDrawTimeEffect(device);
            return R27ShouldBypassLegacyZeroDisparity(device, effect);
        }

        bool R37DepthDisabledFragileOverlay(
            const R13EffectSnapshot& effect) noexcept
        {
            if (effect.classification == R13EffectClass::World)
                return false;
            return !effect.zKnown || !effect.zEnabled;
        }

#if defined(OUTRUN_VR_R26_HUD_COMPARE)
        // R28's shader *change* repair intentionally ignores a matching epoch.
        // For an exact 4521C0 same-epoch draw, prove the current live binding
        // before R13 masks the shader solely because the draw is depth-off.
        // A zero bitset means "let R9/R7 validate and rotate"; never fabricate
        // a shader, synthesize eye transforms, or borrow a previous frame.
        unsigned R26SkyMaskVeto(IDirect3DDevice9* device,
            const R13EffectSnapshot& effect, R7LateSkyClaim* late = nullptr) noexcept
        {
            using namespace OutRunVR::GameSemantic;
            const auto physical = CapturePhysicalDrawCommand();
            if (physical.scope != RenderScope::WorldSky ||
                physical.producer == ProducerToken::LensFlareCentre ||
                effect.classification != R13EffectClass::Flat ||
                !effect.zKnown || effect.zEnabled)
                return 1u;
            if (!device || InternalStereoPass || !IsGameDevice(device) ||
                !TargetIsBackBuffer() || !StereoWanted() || !R9StereoSeeded ||
                R13ForceMonoShadow || AnyAuxRenderTargetActive() ||
                OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire) ||
                ActiveOcclusionQueries.load(std::memory_order_acquire) ||
                OutRunVR::State::StateBlockTracker::Recording() ||
                !OutRunVRRenderer::R28PerspectiveWorldSemantic())
                return 2u;

            std::uintptr_t shader = 0, verifiedShader = 0;
            std::uint64_t serial = 0, verifiedSerial = 0;
            if (!GetCurrentShaderEpoch(shader, serial) || !shader || !serial)
                return 4u;
            IDirect3DVertexShader9* bound = nullptr;
            const HRESULT hr = device->GetVertexShader(&bound);
            const bool same = !FAILED(hr) && bound &&
                reinterpret_cast<std::uintptr_t>(bound) == shader;
            if (bound) bound->Release();
            if (!same) return 8u;

            float verified[16]{}, live[16]{}, savedProjection[16]{};
            std::uint32_t generation = 0, pose = 0, projGeneration = 0, projPose = 0;
            bool haveWvp = OutRunVRRenderer::GetLastVerifiedWvp(
                verified, generation, pose, verifiedShader, verifiedSerial);
            // VS may first be bound after a verified physical sky upload.
            // The shadow alone never qualifies. Re-read the independent
            // native-success receipt at R7, for THIS top-level draw only.
            if (!haveWvp && (!late || R7LateSkyClaim::active) &&
                OutRunVR::FieldSky::Enabled() && OutRunVR::FieldSky::StartTrace.Active())
                OutRunVR::FieldSky::StartTrace.LateGate(0,OutRunVRStereo::GetTopLevelDrawSerial(),12u,0u,0u,
                    (!late?1u:0u)|(R7LateSkyClaim::active?2u:0u));
            if (!haveWvp && late && !R7LateSkyClaim::active &&
                OutRunVRRenderer::GetR26LateSky(device, serial, verified, savedProjection,
                    generation, pose))
            {
                late->ticket = projGeneration = generation;
                late->shader = verifiedShader = shader;
                late->serial = verifiedSerial = serial;
                projPose = pose;
                haveWvp = true;
            }
            if (!haveWvp || !generation || !pose ||
                shader != verifiedShader || serial != verifiedSerial)
            {
                // Preserve the original veto, R13 mask and R7 fallback. Keep
                // the first failing source distinct from a frame-wide OR.
                if (OutRunVR::FieldSky::Enabled() &&
                    OutRunVR::FieldSky::StartTrace.WantsWvp())
                {
                    const unsigned why = !haveWvp ? 1u :
                        ((shader != verifiedShader ? 2u : 0u) |
                         (serial != verifiedSerial ? 4u : 0u) |
                         (!generation || !pose ? 8u : 0u));
                    OutRunVR::FieldSky::StartTrace.NoteWvp(why |
                        OutRunVRRenderer::InspectR26SkySource(device, shader, serial));
                }
                return 16u;
            }
            OutRunVRRenderer::LatchedStereoFrame stereo{};
            if (!OutRunVRRenderer::GetLatchedStereoFrame(stereo) ||
                stereo.poseSequence != pose ||
                (FrameStereoPoseSequence && FrameStereoPoseSequence != pose))
                return 32u;
            if (FAILED(device->GetVertexShaderConstantF(OutRunWvpRegister, live,
                    OutRunWvpRegisterCount)) ||
                !FloatArrayNear(live, verified, 16, VerifiedWvpEpsilon))
                return 64u;
            D3DMATRIX projection{};
            if ((!projGeneration && !OutRunVRRenderer::GetR28VerifiedProjection(savedProjection,
                    projGeneration, projPose)) || projGeneration != generation ||
                projPose != pose || !ReadProjection(projection) ||
                !FloatArrayNear(reinterpret_cast<const float*>(&projection),
                    savedProjection, 16, VerifiedWvpEpsilon))
                return 128u;
            if (!GetQuestHeadInverseForPresent(pose)) return 256u;
            std::uintptr_t endShader = 0;
            std::uint64_t endSerial = 0;
            return GetCurrentShaderEpoch(endShader, endSerial) &&
                endShader == shader && endSerial == serial ? 0u : 512u;
        }
#endif

        template <typename R9Draw, typename LegacyR13Draw>
        HRESULT R27GuardWorldEffect(IDirect3DDevice9* device,
            R9Draw&& r9Draw, LegacyR13Draw&& legacyR13Draw)
        {
            if (!OutRunVR::RuntimeEligibility::IsReady(R26InstallState))
                return legacyR13Draw();

            // Avoid live R13 effect-state reads on the verified-world path:
            // R28's WVP/projection/pose proof is independent of those reads.
            // Preserve original pre-draw capture when GPL shader tracing is on.
            const bool traceShaderFingerprint =
                OutRunVR::GplShaderFingerprint::TraceEnabled();
            if (!traceShaderFingerprint &&
                (!IsGameDevice(device) || InternalStereoPass ||
                 !TargetIsBackBuffer() || !StereoWanted() || !R9StereoSeeded))
                return legacyR13Draw();

            // R28's verified-world continuation AND R27's perspective-effect
            // override both veto forced-mono shadows, auxiliary attachments
            // and active/untrusted occlusion. These draws previously still
            // fetched a WVP/pose candidate and captured up to five render
            // states before falling back to the same conservative R13 chain.
            // Keep GPL fingerprint tracing on the original full snapshot path.
            // The lower hook owns its own effect snapshot and fail-closed
            // mono/occlusion policy; no game draw or eye replay is skipped.
            if (!traceShaderFingerprint &&
                (R13ForceMonoShadow || AnyAuxRenderTargetActive() ||
                 OcclusionQueryTrackingUnavailable.load(std::memory_order_acquire) ||
                 ActiveOcclusionQueries.load(std::memory_order_acquire) > 0))
                return legacyR13Draw();

            if (!traceShaderFingerprint)
            {
                bool submitted = false;
                const HRESULT rebound = R28RunWithVerifiedWorldEpoch(
                    device, std::forward<R9Draw>(r9Draw), submitted);
                if (submitted)
                    return rebound;
            }

            // A failed R28 proof has not submitted a draw. The conservative
            // R13 fallback still snapshots effect state exactly once.
            const R13EffectSnapshot effect = R13CaptureDrawTimeEffect(device);
            R46TraceShaderFingerprint(device, effect);
            auto legacyWithSnapshot = [&]() {
                R13EffectOverrideScope reuse(effect);
                return legacyR13Draw();
            };

            // Tracing requires its original before-draw effect snapshot.
            // Run R28 here only in that opt-in diagnostic mode.
            if (traceShaderFingerprint)
            {
                bool submitted = false;
                const HRESULT rebound = R28RunWithVerifiedWorldEpoch(
                    device, std::forward<R9Draw>(r9Draw), submitted);
                if (submitted)
                    return rebound;
            }

            // Screen-space veto remains conservative: unknown state fails closed.
            // Only the positively verified-world path above may bypass it.
            if (R37DepthDisabledFragileOverlay(effect))
            {
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
                if (OutRunVR::GameSemantic::CapturePhysicalDrawCommand().scope ==
                    OutRunVR::GameSemantic::RenderScope::WorldSky)
                {
                    R7LateSkyClaim late;
                    const unsigned veto = R26SkyMaskVeto(device, effect, &late);
                    if (OutRunVR::FieldSky::Enabled())
                        OutRunVR::FieldSky::StartTrace.SkyMask(veto);
                    if (!veto)
                    {
                        if (late.ticket) R7LateSkyClaim::active = &late;
                        return r9Draw();
                    }
                }
#endif
                return legacyWithSnapshot();
            }

            if (!R27ShouldBypassLegacyZeroDisparity(device, effect))
                return legacyWithSnapshot();

            ++R27WorldEffectDraws;
            if (!R27FirstWorldEffectLogged)
            {
                R27FirstWorldEffectLogged = true;
                spdlog::info(
                    "VR R28 EFFECT: legacy alpha/billboard/shadow shader-identity mask bypassed; perspective effect draw keeps verified per-eye world WVP");
            }
            return r9Draw();
        }

        HRESULT __stdcall DrawPrimitiveDestR27Effect(IDirect3DDevice9* device,
            D3DPRIMITIVETYPE type, UINT startVertex, UINT primitiveCount)
        {
            auto world = [&]() {
                return R13DrawPrimitiveR9Hook.stdcall<HRESULT>(
                    device, type, startVertex, primitiveCount);
            };
            auto legacy = [&]() {
                return R27DrawPrimitiveR13Hook.stdcall<HRESULT>(
                    device, type, startVertex, primitiveCount);
            };
            return R27GuardWorldEffect(device, world, legacy);
        }

        HRESULT __stdcall DrawIndexedPrimitiveDestR27Effect(
            IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
            INT baseVertexIndex, UINT minVertexIndex, UINT numVertices,
            UINT startIndex, UINT primitiveCount)
        {
            auto world = [&]() {
                return R13DrawIndexedPrimitiveR9Hook.stdcall<HRESULT>(device, type,
                    baseVertexIndex, minVertexIndex, numVertices, startIndex,
                    primitiveCount);
            };
            auto legacy = [&]() {
                return R27DrawIndexedPrimitiveR13Hook.stdcall<HRESULT>(device, type,
                    baseVertexIndex, minVertexIndex, numVertices, startIndex,
                    primitiveCount);
            };
            return R27GuardWorldEffect(device, world, legacy);
        }

        HRESULT __stdcall DrawPrimitiveUPDestR27Effect(
            IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
            UINT primitiveCount, const void* data, UINT stride)
        {
            auto world = [&]() {
                return R13DrawPrimitiveUPR9Hook.stdcall<HRESULT>(
                    device, type, primitiveCount, data, stride);
            };
            auto legacy = [&]() {
                return R27DrawPrimitiveUPR13Hook.stdcall<HRESULT>(
                    device, type, primitiveCount, data, stride);
            };
            return R27GuardWorldEffect(device, world, legacy);
        }

        HRESULT __stdcall DrawIndexedPrimitiveUPDestR27Effect(
            IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
            UINT minVertexIndex, UINT numVertices, UINT primitiveCount,
            const void* indexData, D3DFORMAT indexFormat,
            const void* vertexData, UINT stride)
        {
            auto world = [&]() {
                return R13DrawIndexedPrimitiveUPR9Hook.stdcall<HRESULT>(device, type,
                    minVertexIndex, numVertices, primitiveCount, indexData,
                    indexFormat, vertexData, stride);
            };
            auto legacy = [&]() {
                return R27DrawIndexedPrimitiveUPR13Hook.stdcall<HRESULT>(device, type,
                    minVertexIndex, numVertices, primitiveCount, indexData,
                    indexFormat, vertexData, stride);
            };
            return R27GuardWorldEffect(device, world, legacy);
        }

        HRESULT __stdcall DrawPrimitiveDestR26(IDirect3DDevice9* device,
            D3DPRIMITIVETYPE type, UINT startVertex, UINT primitiveCount)
        {
            auto actual = [&]() {
                return DrawPrimitiveHook.stdcall<HRESULT>(
                    device, type, startVertex, primitiveCount);
            };
            auto normal = [&]() {
                return R26DrawPrimitiveR23Hook.stdcall<HRESULT>(
                    device, type, startVertex, primitiveCount);
            };
            return R26GuardTrackedOcclusion(
                device, actual, normal, "R28/DrawPrimitive");
        }

        HRESULT __stdcall DrawIndexedPrimitiveDestR26(IDirect3DDevice9* device,
            D3DPRIMITIVETYPE type, INT baseVertexIndex, UINT minVertexIndex,
            UINT numVertices, UINT startIndex, UINT primitiveCount)
        {
            auto actual = [&]() {
                return DrawIndexedPrimitiveHook.stdcall<HRESULT>(device, type,
                    baseVertexIndex, minVertexIndex, numVertices, startIndex,
                    primitiveCount);
            };
            auto normal = [&]() {
                return R26DrawIndexedPrimitiveR23Hook.stdcall<HRESULT>(device, type,
                    baseVertexIndex, minVertexIndex, numVertices, startIndex,
                    primitiveCount);
            };
            return R26GuardTrackedOcclusion(
                device, actual, normal, "R28/DrawIndexedPrimitive");
        }

        HRESULT __stdcall DrawPrimitiveUPDestR26(IDirect3DDevice9* device,
            D3DPRIMITIVETYPE type, UINT primitiveCount, const void* data,
            UINT stride)
        {
            auto actual = [&]() {
                return DrawPrimitiveUPHook.stdcall<HRESULT>(
                    device, type, primitiveCount, data, stride);
            };
            auto normal = [&]() {
                return R26DrawPrimitiveUPR23Hook.stdcall<HRESULT>(
                    device, type, primitiveCount, data, stride);
            };
            return R26GuardTrackedOcclusion(
                device, actual, normal, "R28/DrawPrimitiveUP");
        }

        HRESULT __stdcall DrawIndexedPrimitiveUPDestR26(
            IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
            UINT minVertexIndex, UINT numVertices, UINT primitiveCount,
            const void* indexData, D3DFORMAT indexFormat,
            const void* vertexData, UINT stride)
        {
            auto actual = [&]() {
                return DrawIndexedPrimitiveUPHook.stdcall<HRESULT>(device, type,
                    minVertexIndex, numVertices, primitiveCount, indexData,
                    indexFormat, vertexData, stride);
            };
            auto normal = [&]() {
                return R26DrawIndexedPrimitiveUPR23Hook.stdcall<HRESULT>(device, type,
                    minVertexIndex, numVertices, primitiveCount, indexData,
                    indexFormat, vertexData, stride);
            };
            return R26GuardTrackedOcclusion(
                device, actual, normal, "R28/DrawIndexedPrimitiveUP");
        }

        HRESULT __stdcall PresentDestR27(IDirect3DDevice9* device,
            const RECT* sourceRect, const RECT* destRect,
            HWND destWindowOverride, const RGNDATA* dirtyRegion)
        {
            if (!OutRunVR::RuntimeEligibility::IsReady(R26InstallState))
                return R27PresentR23Hook.stdcall<HRESULT>(device, sourceRect, destRect, destWindowOverride, dirtyRegion);

            // Sampling is diagnostic-only. With VRTelemetry off, retain the
            // exact original Present call but avoid two QPC reads, frequency
            // checks and floating-point accumulation every frame. Clear the
            // prior pacing window only on the enabled->disabled transition.
            if (!Settings::VRTelemetry)
            {
                if (R27TelemetryActiveOnThread)
                {
                    R27TelemetryActiveOnThread = false;
                    R28Pacing = {};
                    R28PreviousPresentEndQpc = 0;
                    R28PreviousDrawSerial = 0;
                    R28PreviousThreadCpu100ns = 0;
                    R28PreviousThreadCpuValid = false;
                    R27PerfLastLogMs = 0;
                    R27PerfLastDrawSerial = 0;
                    R27PerfLastPresentSamples = 0;
                    R27PresentTotalMs = 0.0;
                    R27PresentMaxMs = 0.0;
                    R27PresentSamples = 0;
                }
                return R27PresentR23Hook.stdcall<HRESULT>(device,
                    sourceRect, destRect, destWindowOverride, dirtyRegion);
            }
            if (!R27TelemetryActiveOnThread)
            {
                // First enabled sample cannot include draws during an
                // unmeasured interval or bridge the last disabled Present.
                R28PreviousDrawSerial = TopLevelDrawSerial();
                R27PerfLastDrawSerial = R28PreviousDrawSerial;
            }
            R27TelemetryActiveOnThread = true;
            LARGE_INTEGER begin{}, end{};
            QueryPerformanceCounter(&begin);
            const HRESULT hr = R27PresentR23Hook.stdcall<HRESULT>(device,
                sourceRect, destRect, destWindowOverride, dirtyRegion);
            QueryPerformanceCounter(&end);

            if (R27PerfFrequency.QuadPart <= 0)
                QueryPerformanceFrequency(&R27PerfFrequency);
            if (R27PerfFrequency.QuadPart > 0)
            {
                const double ms = static_cast<double>(end.QuadPart - begin.QuadPart) *
                    1000.0 / static_cast<double>(R27PerfFrequency.QuadPart);
                R27PresentTotalMs += ms;
                if (ms > R27PresentMaxMs) R27PresentMaxMs = ms;
                ++R27PresentSamples;
            }

            R28RecordActiveFramePacing(begin, end);

            if (Settings::VRTelemetry)
            {
                const ULONGLONG now = GetTickCount64();
                if (R27PerfLastLogMs == 0 || now - R27PerfLastLogMs >= 5000)
                {
                    const std::uint64_t sampleDelta =
                        R27PresentSamples - R27PerfLastPresentSamples;
                    const std::uint64_t drawDelta =
                        TopLevelDrawSerial() - R27PerfLastDrawSerial;
                    const double avg = R27PresentSamples ?
                        R27PresentTotalMs / static_cast<double>(R27PresentSamples) : 0.0;
                    const double drawsPerPresent = sampleDelta ?
                        static_cast<double>(drawDelta) / static_cast<double>(sampleDelta) : 0.0;
                    spdlog::info(
                        "VR R28 PERF: lower-Present avgMs={:.3f} maxMs={:.3f} drawsPerPresent={:.1f} worldEffectDraws={} worldEpochRebind={} noVerified={} constMismatch={} projMismatch={} semanticReject={} poseReject={} effectStateResync={} occSingle={} occWriteReject={}",
                        avg, R27PresentMaxMs, drawsPerPresent,
                        R27WorldEffectDraws, R28ShaderEpochWorldRebinds,
                        R28RebindNoVerified, R28RebindConstantMismatch,
                        R28RebindProjectionMismatch, R28RebindSemanticReject,
                        R28RebindPoseReject, R27EffectStateResyncs,
                        R26TrackedOcclusionSingleExec, R26OcclusionWriteRejects);
                    R27PerfLastLogMs = now;
                    R27PerfLastDrawSerial = TopLevelDrawSerial();
                    R27PresentTotalMs = 0.0;
                    R27PresentMaxMs = 0.0;
                    R27PresentSamples = 0;
                    R27PerfLastPresentSamples = 0;
                }
            }
            return hr;
        }

        void R26RollbackHooks() noexcept
        {
            R26InstallState.store(OutRunVR::RuntimeEligibility::InstallState::Failed, std::memory_order_release);
            OutRunVR::RetirePublishedHook(R27PresentR23Hook);
            OutRunVR::RetirePublishedHook(R27DrawIndexedPrimitiveUPR13Hook);
            OutRunVR::RetirePublishedHook(R27DrawPrimitiveUPR13Hook);
            OutRunVR::RetirePublishedHook(R27DrawIndexedPrimitiveR13Hook);
            OutRunVR::RetirePublishedHook(R27DrawPrimitiveR13Hook);
            OutRunVR::RetirePublishedHook(R26DrawIndexedPrimitiveUPR23Hook);
            OutRunVR::RetirePublishedHook(R26DrawPrimitiveUPR23Hook);
            OutRunVR::RetirePublishedHook(R26DrawIndexedPrimitiveR23Hook);
            OutRunVR::RetirePublishedHook(R26DrawPrimitiveR23Hook);
        }

        bool R26EnableHooks()
        {
            SafetyHookInline* hooks[]{
                &R27DrawPrimitiveR13Hook,
                &R27DrawIndexedPrimitiveR13Hook,
                &R27DrawPrimitiveUPR13Hook,
                &R27DrawIndexedPrimitiveUPR13Hook,
                &R26DrawPrimitiveR23Hook,
                &R26DrawIndexedPrimitiveR23Hook,
                &R26DrawPrimitiveUPR23Hook,
                &R26DrawIndexedPrimitiveUPR23Hook,
                &R27PresentR23Hook
            };
            for (auto* hook : hooks)
            {
                if (!*hook || !hook->enable().has_value())
                    return false;
            }
            return true;
        }

        DWORD WINAPI R26OcclusionInstallThread(void*) noexcept try
        {
            using State = OutRunVR::RuntimeEligibility::InstallState;
            R26InstallState.store(State::Pending, std::memory_order_release);

            for (int attempt = 0; attempt < 4800; ++attempt)
            {
                const auto r23 = R23InstallState.load(std::memory_order_acquire);
                if (r23 == State::Failed)
                {
                    R26InstallState.store(State::Failed, std::memory_order_release);
                    HookManager::ReportAsyncResult("OpenXRVROcclusionR26", false);
                    spdlog::error(
                        "VR R26/R28: R23 prerequisite failed; correction overlay not installed");
                    return 0;
                }

                if (r23 == State::Ready)
                {
                    const auto disabled = safetyhook::InlineHook::StartDisabled;

                    R27DrawPrimitiveR13Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawPrimitiveDestR13),
                        DrawPrimitiveDestR27Effect, disabled);
                    R27DrawIndexedPrimitiveR13Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawIndexedPrimitiveDestR13),
                        DrawIndexedPrimitiveDestR27Effect, disabled);
                    R27DrawPrimitiveUPR13Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawPrimitiveUPDestR13),
                        DrawPrimitiveUPDestR27Effect, disabled);
                    R27DrawIndexedPrimitiveUPR13Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawIndexedPrimitiveUPDestR13),
                        DrawIndexedPrimitiveUPDestR27Effect, disabled);

                    R26DrawPrimitiveR23Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawPrimitiveDestR23),
                        DrawPrimitiveDestR26, disabled);
                    R26DrawIndexedPrimitiveR23Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawIndexedPrimitiveDestR23),
                        DrawIndexedPrimitiveDestR26, disabled);
                    R26DrawPrimitiveUPR23Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawPrimitiveUPDestR23),
                        DrawPrimitiveUPDestR26, disabled);
                    R26DrawIndexedPrimitiveUPR23Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&DrawIndexedPrimitiveUPDestR23),
                        DrawIndexedPrimitiveUPDestR26, disabled);
                    R27PresentR23Hook = safetyhook::create_inline(
                        reinterpret_cast<void*>(&PresentDestR23),
                        PresentDestR27, disabled);

                    if (!R26EnableHooks())
                    {
                        R26RollbackHooks();
                        R26InstallState.store(State::Failed, std::memory_order_release);
                        HookManager::ReportAsyncResult("OpenXRVROcclusionR26", false);
                        spdlog::error(
                            "VR R26/R28: disabled-first correction transaction failed; R23 remains active");
                        return 0;
                    }

                    R26InstallState.store(State::Ready, std::memory_order_release);
                    HookManager::ReportAsyncResult("OpenXRVROcclusionR26", true);
                    spdlog::info(
                        "VR R26/R28 GAME: verified-world shader-epoch recovery + partial-WVP reconstruction + effect correction + write-free occlusion single-execution ACTIVE");
                    return 0;
                }
                Sleep(25);
            }

            R26InstallState.store(State::Failed, std::memory_order_release);
            HookManager::ReportAsyncResult("OpenXRVROcclusionR26", false);
            spdlog::error(
                "VR R26/R28: timed out waiting for R23; correction overlay not installed");
            return 0;
        }
        catch (...)
        {
            if (!OutRunVR::RuntimeEligibility::IsReady(R26InstallState))
            {
                R26RollbackHooks();
                try { HookManager::ReportAsyncResult("OpenXRVROcclusionR26", false); } catch (...) {}
            }
            return 0;
        }

        class VROcclusionR26Hook final : public Hook
        {
        public:
            std::string_view description() override
            {
                return "OpenXRVROcclusionR26";
            }
            bool validate() override { return true; }
            bool apply() override
            {
                using State = OutRunVR::RuntimeEligibility::InstallState;
                R26InstallState.store(State::Pending, std::memory_order_release);
                HANDLE thread = CreateThread(nullptr, 0,
                    R26OcclusionInstallThread, nullptr, 0, nullptr);
                if (!thread)
                {
                    R26InstallState.store(State::Failed, std::memory_order_release);
                    return false;
                }
                CloseHandle(thread);
                return true;
            }
            static VROcclusionR26Hook instance;
        };

        VROcclusionR26Hook VROcclusionR26Hook::instance;
    }
}
