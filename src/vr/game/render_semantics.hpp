#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>

namespace OutRunVR::GameSemantic
{
    // Game-level render ownership recovered from the original mod's reverse
    // engineering. This complements D3D-state heuristics; it never replaces
    // the fail-closed target/depth/WVP gates by itself.
    enum class RenderScope : std::uint8_t
    {
        None = 0,
        SceneEffect,
        SkyGlow,
        WorldParticle,
        WorldBillboard,
        // Exact vehicle-relative world anchor that the game already projected
        // into its 640x480 sprite coordinate system before queueing.
        ProjectedWorldMarker2D,
        // Canonical lens/SceneEffect producer at EXE+0xCABE: the game has
        // already projected the light/effect into screen-oriented geometry,
        // but the draw still needs an exact VR owner rather than generic alpha.
        ProjectedScreenEffect2D,
        ReflectionCube,
        // Generic canonical 2D queue content is NOT evidence of game
        // world geometry or an exact named HUD producer. The current
        // R51 R26+HUD renderer nevertheless uses the same finite,
        // recentered HUD-plane eye transform when it can prove a safe
        // original c64 (VS) or source geometry (XYZRHW). Never describe
        // the *current* accepted ScreenOverlay2D GPU route as FOV-only.
        ScreenOverlay2D,
        ScreenHud,
        // Append-only: preserve all existing RenderScope numeric identities.
        // Exact original PC race sky display owner at 0x4521C0. This is the
        // two-layer world sky sphere, NOT the mono SkyGlow post-process.
        WorldSky,
    };

    struct ProjectedMarkerInfo
    {
        bool valid = false;
        float viewX = 0.0f;
        float viewY = 0.0f;
        float viewZ = 0.0f;
        // Proven original ordinal Calc3D2D parent only. This is source
        // provenance for eye-pose mathematics, NOT render-route permission.
        // Rival and all unknown producers retain the original R26 eye path.
        bool exactOrdinalEyeCant = false;
    };

    // Bounded diagnostic identity for exact producer families recovered from
    // original-mod callsites. This token never grants render ownership by
    // itself; it only follows already-explicit semantic tags so queue -> c64 ->
    // draw lifetime can be correlated without broadening HUD/world heuristics.
    enum class ProducerToken : std::uint8_t
    {
        None = 0,
        RankMarkerSprani,
        RankMarkerClipSprite,
        ExactScreenHudClipSprite,
        RivalMarkerSprani,
        TextGlyphPutSprite,
        OutRunStagePrintf,
        ResultProgress,
        // Original GOAL stage/result print parent at 19 exact
        // EXE 0x97xxx CALLs -> sub_4B9200; unlike the progress bar
        // calls, these print elapsed record/stage text.
        ResultTextB9200,
        // Three exact 0x989xx sprani producers in original gameplay
        // extension-time transition (NOT 0x97xxx final GOAL result).
        StageExtensionTime,
        GoalTimeHelper,
        OutRunHudText,
        DispRankFirst,
        // Two independent original GOAL E8 helper parents. Keep the
        // generic token for historic records, but distinguish the actual
        // 0xBEA5A vs 0xBEA5F result glyph source in HMD evidence.
        GoalTime020,
        GoalTime150,
        // R64 HMD-confirmed 6th/6 isolate: kind-0 exact DispRank
        // children are not generic result/time/right-aligned clip HUD.
        // Keep their source distinct so D3DXSprite::Flush never widens
        // to menu, result, +TIME, DDS or all ScreenHud.
        DispRankClipSprite,
        // Append-only: retain existing numeric producer tokens in IPC/debug logs.
        OutRunHudPeripheralText,
        LensFlareCentre, // Exact D3A5 -> C993 central sun, never CABE discs.
        CarBaseShadow, // Direct original player-car contact shadow.
        PauseOptionArrow, // Exact SMPAUSEMENU arrows, never generic clips.
        // Exact original ESC PauseMenuDisp parent (EXE RVA 0xE4060) subtree.
        // Its shared Window::Disp child is RVA 0x8C5F0: background/frame is
        // kind-1 XYZRHW while nested text can be kind-0. One token keeps both
        // on the same pause-only optical transform without claiming other windows.
        PauseFrameShell,
    };

    // The rival marker was already HMD-correct with per-eye XY reprojection
    // while preserving the game's original sprite Z/RHW/clip depth. Route
    // the 1st-5th vehicle rank markers through that same proven stereo policy.
    // Their recovered Calc3D2D vehicle anchors still drive binocular XY; do
    // not promote any projected vehicle marker to a separate physical-depth
    // transaction, which previously regressed the protected rival marker.
    inline constexpr bool ProjectedMarkerOwnsVehicleDepth(
        ProducerToken producer) noexcept
    {
        (void)producer;
        return false;
    }

    static_assert(!ProjectedMarkerOwnsVehicleDepth(
        ProducerToken::RankMarkerSprani));
    static_assert(!ProjectedMarkerOwnsVehicleDepth(
        ProducerToken::RankMarkerClipSprite));
    static_assert(!ProjectedMarkerOwnsVehicleDepth(
        ProducerToken::RivalMarkerSprani));

    // Diagnostic-only route matrix for one HMD run. Every stage is observed
    // independently while the actual renderer keeps the proven rival-style
    // XY-only binocular policy. No probe counter grants render ownership.
    enum class ProjectedMarkerProbeStage : std::uint8_t
    {
        CalcCapture = 0,
        Producer,
        NativeSprite,
        Queue,
        Xyzrhw,
        FixedFn142,
        ShaderC64,
        Count
    };
    inline constexpr std::size_t ProjectedMarkerProbeStageCount =
        static_cast<std::size_t>(ProjectedMarkerProbeStage::Count);
    inline std::array<std::atomic<std::uint64_t>,
        ProjectedMarkerProbeStageCount> ProjectedMarkerProbeRankEvents{};
    inline std::array<std::atomic<std::uint64_t>,
        ProjectedMarkerProbeStageCount> ProjectedMarkerProbeRankValid{};
    inline std::array<std::atomic<std::uint64_t>,
        ProjectedMarkerProbeStageCount> ProjectedMarkerProbeRivalEvents{};
    inline std::array<std::atomic<std::uint64_t>,
        ProjectedMarkerProbeStageCount> ProjectedMarkerProbeRivalValid{};

    inline constexpr bool IsRankMarkerProbeProducer(
        ProducerToken producer) noexcept
    {
        return producer == ProducerToken::RankMarkerSprani ||
            producer == ProducerToken::RankMarkerClipSprite;
    }
    inline constexpr bool IsRivalMarkerProbeProducer(
        ProducerToken producer) noexcept
    {
        return producer == ProducerToken::RivalMarkerSprani;
    }

    inline void NoteProjectedMarkerProbe(
        ProducerToken producer, ProjectedMarkerProbeStage stage,
        bool valid) noexcept
    {
        const auto i = static_cast<std::size_t>(stage);
        if (i >= ProjectedMarkerProbeStageCount)
            return;
        auto* events = IsRankMarkerProbeProducer(producer)
            ? &ProjectedMarkerProbeRankEvents
            : (IsRivalMarkerProbeProducer(producer)
                ? &ProjectedMarkerProbeRivalEvents : nullptr);
        auto* valids = IsRankMarkerProbeProducer(producer)
            ? &ProjectedMarkerProbeRankValid
            : (IsRivalMarkerProbeProducer(producer)
                ? &ProjectedMarkerProbeRivalValid : nullptr);
        if (!events || !valids)
            return;
        (*events)[i].fetch_add(1, std::memory_order_relaxed);
        if (valid)
            (*valids)[i].fetch_add(1, std::memory_order_relaxed);
    }

    struct ProjectedMarkerProbeSnapshot final
    {
        std::array<std::uint64_t, ProjectedMarkerProbeStageCount> rankEvents{};
        std::array<std::uint64_t, ProjectedMarkerProbeStageCount> rankValid{};
        std::array<std::uint64_t, ProjectedMarkerProbeStageCount> rivalEvents{};
        std::array<std::uint64_t, ProjectedMarkerProbeStageCount> rivalValid{};
    };

    inline ProjectedMarkerProbeSnapshot
        CaptureProjectedMarkerProbeSnapshot() noexcept
    {
        ProjectedMarkerProbeSnapshot out{};
        for (std::size_t i = 0; i < ProjectedMarkerProbeStageCount; ++i)
        {
            out.rankEvents[i] =
                ProjectedMarkerProbeRankEvents[i].load(std::memory_order_relaxed);
            out.rankValid[i] =
                ProjectedMarkerProbeRankValid[i].load(std::memory_order_relaxed);
            out.rivalEvents[i] =
                ProjectedMarkerProbeRivalEvents[i].load(std::memory_order_relaxed);
            out.rivalValid[i] =
                ProjectedMarkerProbeRivalValid[i].load(std::memory_order_relaxed);
        }
        return out;
    }

    // The GOAL 0-99% progress, its two exact time helpers and the three
    // verified stage-result printf parents have the SAME physical XYZRHW
    // submission risk as +TIME: the source may finish before D3DX Flush.
    // Admit only their exact producer identities to the recentered finite
    // binocular HUD plane. The B9200 glyph family is now admitted ONLY
    // when its original E8 return is proven on the 2C808/2C9DB wrapper
    // stack and propagated onto direct/queued glyph ownership. Unproven
    // deferred D3DX buffers are deliberately NOT added to the GoalOwner
    // batch-flush whitelist (they retain the native End fallback).
    inline constexpr bool CanReprojectFiniteResultHudPlane(
        RenderScope scope, ProducerToken producer) noexcept
    {
        return scope == RenderScope::ScreenHud &&
            (producer == ProducerToken::StageExtensionTime ||
             producer == ProducerToken::GoalTime020 ||
             producer == ProducerToken::GoalTime150 ||
             producer == ProducerToken::ResultProgress ||
             producer == ProducerToken::OutRunStagePrintf ||
             producer == ProducerToken::ResultTextB9200);
    }

    static_assert(CanReprojectFiniteResultHudPlane(
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime));
    static_assert(CanReprojectFiniteResultHudPlane(
        RenderScope::ScreenHud, ProducerToken::GoalTime020));
    static_assert(CanReprojectFiniteResultHudPlane(
        RenderScope::ScreenHud, ProducerToken::GoalTime150));
    static_assert(CanReprojectFiniteResultHudPlane(
        RenderScope::ScreenHud, ProducerToken::ResultProgress));
    static_assert(CanReprojectFiniteResultHudPlane(
        RenderScope::ScreenHud, ProducerToken::OutRunStagePrintf));
    static_assert(CanReprojectFiniteResultHudPlane(
        RenderScope::ScreenHud, ProducerToken::ResultTextB9200));
    static_assert(!CanReprojectFiniteResultHudPlane(
        RenderScope::ScreenOverlay2D, ProducerToken::ResultTextB9200));
    static_assert(!CanReprojectFiniteResultHudPlane(
        RenderScope::ScreenHud, ProducerToken::DispRankClipSprite));
    static_assert(!CanReprojectFiniteResultHudPlane(
        RenderScope::ScreenOverlay2D, ProducerToken::ResultProgress));
    static_assert(!CanReprojectFiniteResultHudPlane(
        RenderScope::WorldBillboard, ProducerToken::GoalTime020));
    static_assert(!CanReprojectFiniteResultHudPlane(
        RenderScope::ScreenHud, ProducerToken::None));

    // A D3DXSprite::Flush/End may physically submit an earlier, untracked
    // batch while the original +TIME numeric E8 is still on the stack.
    // Merely declining to restore HudBatch's owner is insufficient: the
    // live direct source scope would still classify that foreign GPU Draw
    // as StageExtensionTime. Hide unproven ownership for this single
    // physical submission, without touching the native D3DX HRESULT.
    inline constexpr bool CanSuppressUnprovenDirectStageD3DXSubmission(
        bool restoredExactBatch, bool queued, RenderScope scope,
        ProducerToken producer) noexcept
    {
        return !restoredExactBatch && !queued &&
            scope == RenderScope::ScreenHud &&
            producer == ProducerToken::StageExtensionTime;
    }

    static_assert(CanSuppressUnprovenDirectStageD3DXSubmission(
        false, false, RenderScope::ScreenHud,
        ProducerToken::StageExtensionTime));
    static_assert(!CanSuppressUnprovenDirectStageD3DXSubmission(
        true, false, RenderScope::ScreenHud,
        ProducerToken::StageExtensionTime));
    static_assert(!CanSuppressUnprovenDirectStageD3DXSubmission(
        false, true, RenderScope::ScreenHud,
        ProducerToken::StageExtensionTime));
    static_assert(!CanSuppressUnprovenDirectStageD3DXSubmission(
        false, false, RenderScope::ScreenOverlay2D,
        ProducerToken::StageExtensionTime));
    static_assert(!CanSuppressUnprovenDirectStageD3DXSubmission(
        false, false, RenderScope::ScreenHud,
        ProducerToken::GoalTime020));
    static_assert(!CanSuppressUnprovenDirectStageD3DXSubmission(
        false, false, RenderScope::WorldBillboard,
        ProducerToken::StageExtensionTime));

    // Original GOAL progress, its two time helpers, stage printf and the
    // nineteen stack-proven B9200 result-glyph parents have the SAME native
    // Draw -> deferred Flush/End gap as +TIME. A live caller's direct scope
    // does not prove who created the triangles already in D3DX's GPU batch.
    // Only the actual homogeneous batch ledger can restore an eye owner.
    // Do not mask queue nodes, F11, pause arrows or world/lens effects.
    inline constexpr bool CanSuppressUnprovenDirectGoalD3DXSubmission(
        bool restoredExactBatch, bool queued, RenderScope scope,
        ProducerToken producer) noexcept
    {
        return !restoredExactBatch && !queued &&
            scope == RenderScope::ScreenHud &&
            (producer == ProducerToken::GoalTime020 ||
             producer == ProducerToken::GoalTime150 ||
             producer == ProducerToken::ResultProgress ||
             producer == ProducerToken::OutRunStagePrintf ||
             producer == ProducerToken::ResultTextB9200);
    }

    // Only a physical native D3DX Flush/End, not CPU Draw registration,
    // can use this fail-closed classification. Keep the existing +TIME
    // contract intact; unrelated producers remain completely unchanged.
    inline constexpr bool CanSuppressUnprovenDirectResultD3DXSubmission(
        bool restoredExactBatch, bool queued, RenderScope scope,
        ProducerToken producer) noexcept
    {
        return CanSuppressUnprovenDirectStageD3DXSubmission(
                   restoredExactBatch, queued, scope, producer) ||
               CanSuppressUnprovenDirectGoalD3DXSubmission(
                   restoredExactBatch, queued, scope, producer);
    }

    static_assert(CanSuppressUnprovenDirectResultD3DXSubmission(
        false, false, RenderScope::ScreenHud, ProducerToken::ResultProgress));
    static_assert(CanSuppressUnprovenDirectGoalD3DXSubmission(
        false, false, RenderScope::ScreenHud, ProducerToken::GoalTime020));
    static_assert(CanSuppressUnprovenDirectGoalD3DXSubmission(
        false, false, RenderScope::ScreenHud, ProducerToken::GoalTime150));
    static_assert(CanSuppressUnprovenDirectGoalD3DXSubmission(
        false, false, RenderScope::ScreenHud, ProducerToken::OutRunStagePrintf));
    static_assert(CanSuppressUnprovenDirectGoalD3DXSubmission(
        false, false, RenderScope::ScreenHud, ProducerToken::ResultTextB9200));
    static_assert(CanSuppressUnprovenDirectResultD3DXSubmission(
        false, false, RenderScope::ScreenHud, ProducerToken::StageExtensionTime));
    static_assert(!CanSuppressUnprovenDirectResultD3DXSubmission(
        true, false, RenderScope::ScreenHud, ProducerToken::ResultProgress));
    static_assert(!CanSuppressUnprovenDirectResultD3DXSubmission(
        false, true, RenderScope::ScreenHud, ProducerToken::GoalTime020));
    static_assert(!CanSuppressUnprovenDirectResultD3DXSubmission(
        false, false, RenderScope::WorldBillboard, ProducerToken::ResultProgress));
    static_assert(!CanSuppressUnprovenDirectResultD3DXSubmission(
        false, false, RenderScope::ScreenOverlay2D, ProducerToken::GoalTime150));
    static_assert(!CanSuppressUnprovenDirectResultD3DXSubmission(
        false, false, RenderScope::ScreenHud, ProducerToken::PauseOptionArrow));
    static_assert(!CanSuppressUnprovenDirectResultD3DXSubmission(
        false, false, RenderScope::ScreenHud, ProducerToken::DispRankClipSprite));
    static_assert(!CanSuppressUnprovenDirectResultD3DXSubmission(
        false, false, RenderScope::ScreenHud, ProducerToken::None));

    // Previous direct D3DX triangles must be submitted under their OLD
    // owner before the first exact +TIME SpriteNode becomes current.
    // This is never permission to relabel an unknown or mixed batch.
    inline constexpr bool CanFlushD3DXPreQueueStageBatch(
        bool wasQueueActive, bool enteringExactStage, bool homogeneous,
        RenderScope pendingScope, ProducerToken pendingProducer,
        RenderScope outgoingScope, ProducerToken outgoingProducer) noexcept
    {
        return homogeneous && (wasQueueActive || enteringExactStage) &&
            pendingScope != RenderScope::None &&
            pendingProducer != ProducerToken::None &&
            pendingScope == outgoingScope &&
            pendingProducer == outgoingProducer;
    }

    // R33 fences a native +TIME batch by (SpriteNode*, queue epoch).
    // SelectSpriteQueueNode increments that epoch on EVERY selection, even
    // if a native priority-list slot is reused at the same pointer. The old
    // inequality silently skipped the physical boundary for a reselected
    // +TIME node with the same address/source, letting its deferred D3DX
    // triangles submit under the later eye epoch. Drain the previous batch
    // before the new selection, not per D3DX Draw. Foreign/unknown producers
    // remain on the native path with no new stereo authority.
    inline constexpr bool CanIsolateD3DXStageQueueNodeTransition(
        bool queueActive, const void* outgoingNode, const void* incomingNode,
        RenderScope outgoingScope, ProducerToken outgoingProducer,
        RenderScope incomingScope, ProducerToken incomingProducer) noexcept
    {
        return queueActive && outgoingNode != nullptr &&
            incomingNode != nullptr &&
            outgoingScope == RenderScope::ScreenHud &&
            incomingScope == RenderScope::ScreenHud &&
            outgoingProducer == ProducerToken::StageExtensionTime &&
            incomingProducer == ProducerToken::StageExtensionTime;
    }

    namespace StageQueueEpochRegression
    {
        inline constexpr unsigned char OldNode = 0;
        inline constexpr unsigned char NewNode = 0;
        // Distinct nodes and a *reselected identical pointer* both advance
        // the physical queue epoch, regardless of identical source tokens.
        static_assert(CanIsolateD3DXStageQueueNodeTransition(
            true, &OldNode, &NewNode, RenderScope::ScreenHud,
            ProducerToken::StageExtensionTime, RenderScope::ScreenHud,
            ProducerToken::StageExtensionTime));
        static_assert(CanIsolateD3DXStageQueueNodeTransition(
            true, &OldNode, &OldNode, RenderScope::ScreenHud,
            ProducerToken::StageExtensionTime, RenderScope::ScreenHud,
            ProducerToken::StageExtensionTime));
        // No previous queue, invalid native nodes, WorldBillboard, GOAL
        // text and unrelated incoming HUD never acquire +TIME eye ownership.
        static_assert(!CanIsolateD3DXStageQueueNodeTransition(
            false, &OldNode, &OldNode, RenderScope::ScreenHud,
            ProducerToken::StageExtensionTime, RenderScope::ScreenHud,
            ProducerToken::StageExtensionTime));
        static_assert(!CanIsolateD3DXStageQueueNodeTransition(
            true, nullptr, &NewNode, RenderScope::ScreenHud,
            ProducerToken::StageExtensionTime, RenderScope::ScreenHud,
            ProducerToken::StageExtensionTime));
        static_assert(!CanIsolateD3DXStageQueueNodeTransition(
            true, &OldNode, nullptr, RenderScope::ScreenHud,
            ProducerToken::StageExtensionTime, RenderScope::ScreenHud,
            ProducerToken::StageExtensionTime));
        static_assert(!CanIsolateD3DXStageQueueNodeTransition(
            true, &OldNode, &NewNode, RenderScope::WorldBillboard,
            ProducerToken::StageExtensionTime, RenderScope::ScreenHud,
            ProducerToken::StageExtensionTime));
        static_assert(!CanIsolateD3DXStageQueueNodeTransition(
            true, &OldNode, &NewNode, RenderScope::ScreenHud,
            ProducerToken::StageExtensionTime, RenderScope::ScreenHud,
            ProducerToken::GoalTime020));
        static_assert(!CanIsolateD3DXStageQueueNodeTransition(
            true, &OldNode, &NewNode, RenderScope::ScreenHud,
            ProducerToken::ResultProgress, RenderScope::ScreenHud,
            ProducerToken::StageExtensionTime));
    }

    // R33 GOAL stereo fences the physical SpriteNode AND its queue epoch,
    // not just the result/progress producer token. SelectSpriteQueueNode
    // advances the epoch on every selection, including pointer reuse.
    // A recycled GOAL node with the same address/token must drain the old
    // homogeneous D3DX batch before its previous eye ownership is lost.
    // No implicit ownership for +TIME, pause arrows or unknown HUD.
    inline constexpr bool CanIsolateD3DXGoalQueueNodeTransition(
        bool queueActive, const void* outgoingNode, const void* incomingNode,
        RenderScope outgoingScope, ProducerToken outgoingProducer,
        RenderScope incomingScope, ProducerToken incomingProducer) noexcept
    {
        return queueActive && outgoingNode != nullptr &&
            incomingNode != nullptr &&
            outgoingProducer == incomingProducer &&
            outgoingProducer != ProducerToken::StageExtensionTime &&
            CanReprojectFiniteResultHudPlane(outgoingScope, outgoingProducer) &&
            CanReprojectFiniteResultHudPlane(incomingScope, incomingProducer);
    }

    namespace GoalQueueEpochRegression
    {
        inline constexpr unsigned char PreviousNode = 0;
        inline constexpr unsigned char NextNode = 0;
        // Both distinct GOAL nodes and a recycled identical native pointer
        // are new physical selections: the previous batch must be fenced
        // while its original queue epoch is still current.
        static_assert(CanIsolateD3DXGoalQueueNodeTransition(
            true, &PreviousNode, &NextNode, RenderScope::ScreenHud,
            ProducerToken::GoalTime020, RenderScope::ScreenHud,
            ProducerToken::GoalTime020));
        static_assert(CanIsolateD3DXGoalQueueNodeTransition(
            true, &PreviousNode, &PreviousNode, RenderScope::ScreenHud,
            ProducerToken::ResultProgress, RenderScope::ScreenHud,
            ProducerToken::ResultProgress));
        static_assert(CanIsolateD3DXGoalQueueNodeTransition(
            true, &PreviousNode, &PreviousNode, RenderScope::ScreenHud,
            ProducerToken::ResultTextB9200, RenderScope::ScreenHud,
            ProducerToken::ResultTextB9200));
        // No queue, null boundary, mismatched exact GOAL producers,
        // staged +TIME, ordinary overlay, world marker or unknown token
        // may acquire GOAL's physical eye ownership.
        static_assert(!CanIsolateD3DXGoalQueueNodeTransition(
            false, &PreviousNode, &PreviousNode, RenderScope::ScreenHud,
            ProducerToken::GoalTime020, RenderScope::ScreenHud,
            ProducerToken::GoalTime020));
        static_assert(!CanIsolateD3DXGoalQueueNodeTransition(
            true, nullptr, &NextNode, RenderScope::ScreenHud,
            ProducerToken::GoalTime020, RenderScope::ScreenHud,
            ProducerToken::GoalTime020));
        static_assert(!CanIsolateD3DXGoalQueueNodeTransition(
            true, &PreviousNode, nullptr, RenderScope::ScreenHud,
            ProducerToken::GoalTime020, RenderScope::ScreenHud,
            ProducerToken::GoalTime020));
        static_assert(!CanIsolateD3DXGoalQueueNodeTransition(
            true, &PreviousNode, &NextNode, RenderScope::ScreenHud,
            ProducerToken::GoalTime020, RenderScope::ScreenHud,
            ProducerToken::GoalTime150));
        static_assert(!CanIsolateD3DXGoalQueueNodeTransition(
            true, &PreviousNode, &PreviousNode, RenderScope::ScreenHud,
            ProducerToken::StageExtensionTime, RenderScope::ScreenHud,
            ProducerToken::StageExtensionTime));
        static_assert(!CanIsolateD3DXGoalQueueNodeTransition(
            true, &PreviousNode, &PreviousNode, RenderScope::ScreenOverlay2D,
            ProducerToken::ResultProgress, RenderScope::ScreenOverlay2D,
            ProducerToken::ResultProgress));
        static_assert(!CanIsolateD3DXGoalQueueNodeTransition(
            true, &PreviousNode, &PreviousNode, RenderScope::WorldBillboard,
            ProducerToken::GoalTime020, RenderScope::WorldBillboard,
            ProducerToken::GoalTime020));
        static_assert(!CanIsolateD3DXGoalQueueNodeTransition(
            true, &PreviousNode, &PreviousNode, RenderScope::ScreenHud,
            ProducerToken::None, RenderScope::ScreenHud,
            ProducerToken::None));
    }

    // The source E8 can return before its registered D3DX triangles reach
    // the GPU. On the very FIRST SpriteNode, QueueRenderActive is still false
    // and there is no outgoing queue owner to compare. An unrelated incoming
    // node must not implicitly submit that earlier +TIME/GOAL batch under
    // its own producer. Drain only an already tracked homogeneous result
    // batch on the same live ID3DXSprite, before selecting the next node.
    // Do not drain unknown, mixed, reset or B9200-unproved result glyphs.
    inline constexpr bool CanDrainDirectResultBeforeFirstQueueNode(
        bool queueAlreadyActive, bool batchActive, bool exactLiveSprite,
        unsigned pendingDraws, bool homogeneous,
        RenderScope pendingScope, ProducerToken pendingProducer,
        RenderScope incomingScope, ProducerToken incomingProducer,
        bool pendingBatchDirect = true) noexcept
    {
        if (queueAlreadyActive || !batchActive || !exactLiveSprite ||
            !homogeneous || pendingDraws == 0u ||
            pendingScope != RenderScope::ScreenHud)
            return false;
        const bool knownResult =
            pendingProducer == ProducerToken::StageExtensionTime ||
            pendingProducer == ProducerToken::GoalTime020 ||
            pendingProducer == ProducerToken::GoalTime150 ||
            pendingProducer == ProducerToken::ResultProgress ||
            pendingProducer == ProducerToken::OutRunStagePrintf ||
            pendingProducer == ProducerToken::PauseOptionArrow;
        // A direct numeric +TIME batch and the first queued +TIME sprite
        // may have IDENTICAL semantic tokens but different GPU owners.
        // Drain the direct batch before its first queued node is selected,
        // even in the same-producer case. Never relabel a stale queued batch.
        (void)incomingScope;
        (void)incomingProducer;
        return knownResult && pendingBatchDirect;
    }
    static_assert(CanDrainDirectResultBeforeFirstQueueNode(
        false, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenOverlay2D, ProducerToken::None));
    static_assert(CanDrainDirectResultBeforeFirstQueueNode(
        false, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::GoalTime020,
        RenderScope::ScreenHud, ProducerToken::GoalTime150));
    static_assert(CanDrainDirectResultBeforeFirstQueueNode(
        false, true, true, 3, true,
        RenderScope::ScreenHud, ProducerToken::GoalTime150,
        RenderScope::None, ProducerToken::None));
    static_assert(CanDrainDirectResultBeforeFirstQueueNode(
        false, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::ResultProgress,
        RenderScope::ScreenOverlay2D, ProducerToken::None));
    static_assert(CanDrainDirectResultBeforeFirstQueueNode(
        false, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::OutRunStagePrintf,
        RenderScope::None, ProducerToken::None));
    static_assert(CanDrainDirectResultBeforeFirstQueueNode(
        false, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        true)); // direct numeric -> first queued sprite, same +TIME token
    static_assert(!CanDrainDirectResultBeforeFirstQueueNode(
        false, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        false)); // an orphaned old queued batch is not direct
    static_assert(!CanDrainDirectResultBeforeFirstQueueNode(
        true, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenOverlay2D, ProducerToken::None));
    static_assert(!CanDrainDirectResultBeforeFirstQueueNode(
        false, false, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenOverlay2D, ProducerToken::None));
    static_assert(!CanDrainDirectResultBeforeFirstQueueNode(
        false, true, false, 2, true,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenOverlay2D, ProducerToken::None));
    static_assert(!CanDrainDirectResultBeforeFirstQueueNode(
        false, true, true, 0, true,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenOverlay2D, ProducerToken::None));
    static_assert(!CanDrainDirectResultBeforeFirstQueueNode(
        false, true, true, 2, false,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenOverlay2D, ProducerToken::None));
    static_assert(!CanDrainDirectResultBeforeFirstQueueNode(
        false, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::ResultTextB9200,
        RenderScope::None, ProducerToken::None));
    static_assert(!CanDrainDirectResultBeforeFirstQueueNode(
        false, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::None,
        RenderScope::None, ProducerToken::None));
    static_assert(!CanDrainDirectResultBeforeFirstQueueNode(
        false, true, true, 2, true,
        RenderScope::WorldBillboard, ProducerToken::StageExtensionTime,
        RenderScope::None, ProducerToken::None));
    static_assert(!CanFlushD3DXPreQueueStageBatch(
        false, true, true, RenderScope::None, ProducerToken::None,
        RenderScope::None, ProducerToken::None));
    static_assert(!CanFlushD3DXPreQueueStageBatch(
        true, false, true, RenderScope::ScreenOverlay2D, ProducerToken::None,
        RenderScope::ScreenOverlay2D, ProducerToken::None));
    static_assert(CanFlushD3DXPreQueueStageBatch(
        true, false, true, RenderScope::ScreenHud,
        ProducerToken::StageExtensionTime, RenderScope::ScreenHud,
        ProducerToken::StageExtensionTime));

    // A source-scope exit is the last safe GPU submission boundary for
    // deferred numeric +TIME sprites. Reject prior/foreign/mixed batches:
    // End() must keep its original failure and batching behavior otherwise.
    inline constexpr bool CanFlushD3DXDirectStageAtExit(
        bool queueActive, bool batchActive, bool exactSprite,
        unsigned pendingDraws, bool homogeneous,
        RenderScope pendingScope, ProducerToken pendingProducer,
        RenderScope currentScope, ProducerToken currentProducer) noexcept
    {
        return !queueActive && batchActive && exactSprite &&
            pendingDraws != 0 && homogeneous &&
            pendingScope == RenderScope::ScreenHud &&
            pendingProducer == ProducerToken::StageExtensionTime &&
            currentScope == pendingScope &&
            currentProducer == pendingProducer;
    }

    static_assert(CanFlushD3DXDirectStageAtExit(
        false, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime));
    static_assert(!CanFlushD3DXDirectStageAtExit(
        false, true, true, 2, false,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime));
    static_assert(!CanFlushD3DXDirectStageAtExit(
        false, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::GoalTime020,
        RenderScope::ScreenHud, ProducerToken::GoalTime020));
    static_assert(!CanFlushD3DXDirectStageAtExit(
        true, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime));

    // Begin can run after the stage SpriteNode has been selected. Its
    // initial reset of StageBoundaryReady must not lose the queued Draw's
    // eventual Flush, but only a clean first StageExtensionTime batch may
    // rearm that boundary; mixed/foreign state can never become ScreenHud.
    inline constexpr bool CanArmD3DXQueueStageAfterDraw(
        bool queueActive, bool batchActive, bool exactSprite,
        unsigned pendingDraws, bool homogeneous,
        RenderScope pendingScope, ProducerToken pendingProducer,
        RenderScope currentScope, ProducerToken currentProducer) noexcept
    {
        return queueActive && batchActive && exactSprite &&
            pendingDraws == 1u && homogeneous &&
            pendingScope == RenderScope::ScreenHud &&
            pendingProducer == ProducerToken::StageExtensionTime &&
            currentScope == pendingScope &&
            currentProducer == pendingProducer;
    }

    static_assert(CanArmD3DXQueueStageAfterDraw(true, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime));
    static_assert(!CanArmD3DXQueueStageAfterDraw(false, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime));
    static_assert(!CanArmD3DXQueueStageAfterDraw(true, false, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime));
    static_assert(!CanArmD3DXQueueStageAfterDraw(true, true, false, 1, true,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime));
    static_assert(!CanArmD3DXQueueStageAfterDraw(true, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime));
    static_assert(!CanArmD3DXQueueStageAfterDraw(true, true, true, 1, false,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime));
    static_assert(!CanArmD3DXQueueStageAfterDraw(true, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::GoalTime020,
        RenderScope::ScreenHud, ProducerToken::GoalTime020));
    static_assert(!CanArmD3DXQueueStageAfterDraw(true, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::WorldBillboard, ProducerToken::StageExtensionTime));
    static_assert(!CanArmD3DXQueueStageAfterDraw(true, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenHud, ProducerToken::DispRankFirst));

    // A Begin issued AFTER selecting a GOAL queue node resets the pending
    // queue boundary. Permit only the first successful, homogeneous draw of
    // the exact original GOAL progress or glyph producer to restore it.
    // This is never a generic ScreenHud/StageExtension admission.
    inline constexpr bool CanArmD3DXQueueGoalAfterDraw(
        bool queueActive, bool batchActive, bool exactSprite,
        unsigned pendingDraws, bool homogeneous,
        RenderScope pendingScope, ProducerToken pendingProducer,
        RenderScope currentScope, ProducerToken currentProducer) noexcept
    {
        return queueActive && batchActive && exactSprite &&
            pendingDraws == 1u && homogeneous &&
            pendingScope == RenderScope::ScreenHud &&
            (pendingProducer == ProducerToken::GoalTime020 ||
             pendingProducer == ProducerToken::GoalTime150 ||
             pendingProducer == ProducerToken::ResultProgress ||
             pendingProducer == ProducerToken::OutRunStagePrintf ||
             pendingProducer == ProducerToken::ResultTextB9200 ||
             pendingProducer == ProducerToken::PauseOptionArrow) &&
            currentScope == pendingScope &&
            currentProducer == pendingProducer;
    }

    static_assert(CanArmD3DXQueueGoalAfterDraw(true, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::GoalTime020,
        RenderScope::ScreenHud, ProducerToken::GoalTime020));
    static_assert(CanArmD3DXQueueGoalAfterDraw(true, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::GoalTime150,
        RenderScope::ScreenHud, ProducerToken::GoalTime150));
    static_assert(CanArmD3DXQueueGoalAfterDraw(true, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::ResultProgress,
        RenderScope::ScreenHud, ProducerToken::ResultProgress));
    static_assert(CanArmD3DXQueueGoalAfterDraw(true, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::OutRunStagePrintf,
        RenderScope::ScreenHud, ProducerToken::OutRunStagePrintf));
    static_assert(CanArmD3DXQueueGoalAfterDraw(true, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::ResultTextB9200,
        RenderScope::ScreenHud, ProducerToken::ResultTextB9200));
    static_assert(!CanArmD3DXQueueGoalAfterDraw(true, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::OutRunStagePrintf,
        RenderScope::ScreenHud, ProducerToken::ResultProgress));
    static_assert(!CanArmD3DXQueueGoalAfterDraw(true, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::OutRunStagePrintf,
        RenderScope::ScreenHud, ProducerToken::OutRunStagePrintf));
    static_assert(!CanArmD3DXQueueGoalAfterDraw(false, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::ResultProgress,
        RenderScope::ScreenHud, ProducerToken::ResultProgress));
    static_assert(!CanArmD3DXQueueGoalAfterDraw(true, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::GoalTime020,
        RenderScope::ScreenHud, ProducerToken::GoalTime020));
    static_assert(!CanArmD3DXQueueGoalAfterDraw(true, true, true, 1, false,
        RenderScope::ScreenHud, ProducerToken::GoalTime020,
        RenderScope::ScreenHud, ProducerToken::GoalTime020));
    static_assert(!CanArmD3DXQueueGoalAfterDraw(true, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime));
    static_assert(!CanArmD3DXQueueGoalAfterDraw(true, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::GoalTime020,
        RenderScope::ScreenHud, ProducerToken::GoalTime150));
    static_assert(!CanArmD3DXQueueGoalAfterDraw(true, true, false, 1, true,
        RenderScope::ScreenHud, ProducerToken::GoalTime020,
        RenderScope::ScreenHud, ProducerToken::GoalTime020));
    static_assert(!CanArmD3DXQueueGoalAfterDraw(true, false, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::GoalTime020,
        RenderScope::ScreenHud, ProducerToken::GoalTime020));

    // Direct GOAL time helpers and the separate 0-99% progress source
    // are distinct from +TIME and queued SpriteNodes. Only submit owned,
    // homogeneous deferred batches while the original caller is alive.
    // while that exact helper remains active, never a foreign/mixed batch.
    // R84 GOAL can issue multiple D3DXSprite Draw calls for one exact
    // queued progress/glyph producer. The original GPU batch must remain
    // under that producer until BeforeQueueNode/BeforeQueueEnd flush it.
    // Deferring a clean batch avoids a driver submission per glyph; an
    // unarmed, direct, mixed, foreign or untracked batch is NEVER deferred.
    inline constexpr bool CanDeferD3DXQueueGoalBatch(
        bool queueActive, bool batchActive, bool exactSprite,
        bool boundaryReady, unsigned pendingDraws, bool homogeneous,
        RenderScope pendingScope, ProducerToken pendingProducer,
        RenderScope currentScope, ProducerToken currentProducer) noexcept
    {
        return queueActive && batchActive && exactSprite &&
            boundaryReady && pendingDraws != 0 && homogeneous &&
            pendingScope == RenderScope::ScreenHud &&
            (pendingProducer == ProducerToken::GoalTime020 ||
             pendingProducer == ProducerToken::GoalTime150 ||
             pendingProducer == ProducerToken::ResultProgress ||
             pendingProducer == ProducerToken::OutRunStagePrintf ||
             pendingProducer == ProducerToken::ResultTextB9200 ||
             pendingProducer == ProducerToken::PauseOptionArrow) &&
            currentScope == pendingScope &&
            currentProducer == pendingProducer;
    }

    static_assert(CanDeferD3DXQueueGoalBatch(true, true, true, true, 3, true,
        RenderScope::ScreenHud, ProducerToken::ResultProgress,
        RenderScope::ScreenHud, ProducerToken::ResultProgress));
    static_assert(CanDeferD3DXQueueGoalBatch(true, true, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::GoalTime020,
        RenderScope::ScreenHud, ProducerToken::GoalTime020));
    static_assert(CanDeferD3DXQueueGoalBatch(true, true, true, true, 4, true,
        RenderScope::ScreenHud, ProducerToken::GoalTime150,
        RenderScope::ScreenHud, ProducerToken::GoalTime150));
    static_assert(CanDeferD3DXQueueGoalBatch(true, true, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::OutRunStagePrintf,
        RenderScope::ScreenHud, ProducerToken::OutRunStagePrintf));
    static_assert(CanDeferD3DXQueueGoalBatch(true, true, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::ResultTextB9200,
        RenderScope::ScreenHud, ProducerToken::ResultTextB9200));
    static_assert(!CanDeferD3DXQueueGoalBatch(false, true, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::ResultProgress,
        RenderScope::ScreenHud, ProducerToken::ResultProgress));
    static_assert(!CanDeferD3DXQueueGoalBatch(true, true, true, false, 1, true,
        RenderScope::ScreenHud, ProducerToken::ResultProgress,
        RenderScope::ScreenHud, ProducerToken::ResultProgress));
    static_assert(!CanDeferD3DXQueueGoalBatch(true, true, true, true, 2, false,
        RenderScope::ScreenHud, ProducerToken::GoalTime150,
        RenderScope::ScreenHud, ProducerToken::GoalTime150));
    static_assert(!CanDeferD3DXQueueGoalBatch(true, true, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::GoalTime150,
        RenderScope::ScreenHud, ProducerToken::GoalTime020));
    static_assert(!CanDeferD3DXQueueGoalBatch(true, true, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime));
    static_assert(!CanDeferD3DXQueueGoalBatch(true, true, true, true, 2, true,
        RenderScope::WorldBillboard, ProducerToken::GoalTime020,
        RenderScope::WorldBillboard, ProducerToken::GoalTime020));

    inline constexpr bool CanFlushD3DXDirectGoalAtExit(
        bool queueActive, bool batchActive, bool exactSprite,
        unsigned pendingDraws, bool homogeneous,
        RenderScope pendingScope, ProducerToken pendingProducer,
        RenderScope currentScope, ProducerToken currentProducer) noexcept
    {
        return !queueActive && batchActive && exactSprite &&
            pendingDraws != 0 && homogeneous &&
            pendingScope == RenderScope::ScreenHud &&
            (pendingProducer == ProducerToken::GoalTime020 ||
             pendingProducer == ProducerToken::GoalTime150 ||
             pendingProducer == ProducerToken::ResultProgress ||
             pendingProducer == ProducerToken::OutRunStagePrintf ||
             pendingProducer == ProducerToken::ResultTextB9200 ||
             pendingProducer == ProducerToken::PauseOptionArrow) &&
            currentScope == pendingScope &&
            currentProducer == pendingProducer;
    }

    static_assert(CanFlushD3DXDirectGoalAtExit(false, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::GoalTime020,
        RenderScope::ScreenHud, ProducerToken::GoalTime020));
    static_assert(CanFlushD3DXDirectGoalAtExit(false, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::GoalTime150,
        RenderScope::ScreenHud, ProducerToken::GoalTime150));
    static_assert(CanFlushD3DXDirectGoalAtExit(false, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::ResultProgress,
        RenderScope::ScreenHud, ProducerToken::ResultProgress));
    static_assert(CanFlushD3DXDirectGoalAtExit(false, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::OutRunStagePrintf,
        RenderScope::ScreenHud, ProducerToken::OutRunStagePrintf));
    static_assert(CanFlushD3DXDirectGoalAtExit(false, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::ResultTextB9200,
        RenderScope::ScreenHud, ProducerToken::ResultTextB9200));
    static_assert(!CanFlushD3DXDirectGoalAtExit(false, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::ResultTextB9200,
        RenderScope::ScreenHud, ProducerToken::GoalTime150));
    static_assert(!CanFlushD3DXDirectGoalAtExit(false, true, true, 2, false,
        RenderScope::ScreenHud, ProducerToken::OutRunStagePrintf,
        RenderScope::ScreenHud, ProducerToken::OutRunStagePrintf));
    static_assert(!CanFlushD3DXDirectGoalAtExit(false, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::OutRunStagePrintf,
        RenderScope::ScreenHud, ProducerToken::GoalTime150));
    static_assert(!CanFlushD3DXDirectGoalAtExit(false, true, true, 2, false,
        RenderScope::ScreenHud, ProducerToken::ResultProgress,
        RenderScope::ScreenHud, ProducerToken::ResultProgress));
    static_assert(!CanFlushD3DXDirectGoalAtExit(false, true, true, 2, true,
        RenderScope::ScreenHud, ProducerToken::ResultProgress,
        RenderScope::ScreenHud, ProducerToken::GoalTime020));
    static_assert(!CanFlushD3DXDirectGoalAtExit(false, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::GoalTime020,
        RenderScope::ScreenHud, ProducerToken::GoalTime150));
    static_assert(!CanFlushD3DXDirectGoalAtExit(false, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime,
        RenderScope::ScreenHud, ProducerToken::StageExtensionTime));
    static_assert(!CanFlushD3DXDirectGoalAtExit(false, true, true, 1, false,
        RenderScope::ScreenHud, ProducerToken::GoalTime020,
        RenderScope::ScreenHud, ProducerToken::GoalTime020));
    static_assert(!CanFlushD3DXDirectGoalAtExit(true, true, true, 1, true,
        RenderScope::ScreenHud, ProducerToken::GoalTime020,
        RenderScope::ScreenHud, ProducerToken::GoalTime020));
    static_assert(!CanFlushD3DXDirectGoalAtExit(false, true, false, 1, true,
        RenderScope::ScreenHud, ProducerToken::GoalTime020,
        RenderScope::ScreenHud, ProducerToken::GoalTime020));

    // CALL-STACK ONLY: an observed original C993/CABE wrapper, never an
    // opaque 405360 descriptor, physical native Draw, eye RT or flushed object.
    struct LensOriginalCallReceipt
    {
        std::uint64_t sourceSerial = 0;
        std::uint64_t lastC993Sequence = 0;
        std::uint32_t objectId = 0;
        std::uint8_t callsite = 0; // 1=C993, 2=CABE
        std::uint8_t ordinal = 0;  // CABE 570008 source ordinal when known
    };

    // Diagnostic-only time-window anchor for the first original CABE 570008.
    // The original opaque 4052C0 flush contains multiple CABE source objects,
    // so this interval MUST NOT grant render policy, object identity, PMT
    // identity, or projected ownership. It only marks physical Draws that
    // occur after ordinal1 returned and before ordinal2 entered.
    struct LensDeferredPhysicalReceipt
    {
        std::uint64_t sourceSerial = 0;
        std::uint64_t sequence = 0;
        std::uint32_t objectId = 0;
        std::uint8_t ordinal = 0;
    };
    inline thread_local LensDeferredPhysicalReceipt CurrentLensDeferredPhysical{};

    // Diagnostic-only original opaque queue transaction. This is set only
    // while one verified original 4052C0 CALL executes. It grants no render
    // ownership and does not identify one PMT inside a multi-object flush.
    enum class LensOpaqueFlushOrigin : std::uint8_t
    {
        None = 0,
        Inline405360,
        SceneD44B,
        SceneD79B,
    };

    struct LensOpaqueFlushReceipt
    {
        std::uint64_t serial = 0;
        LensOpaqueFlushOrigin origin = LensOpaqueFlushOrigin::None;
        std::uint64_t sourceSerial = 0;
        std::uint64_t sequence = 0;
        std::uint32_t objectId = 0;
        std::uint8_t ordinal = 0;
        std::uint32_t patchCount = 0;
        std::uint64_t patchLedgerHash = 0;
    };

    inline thread_local LensOpaqueFlushReceipt CurrentLensOpaqueFlush{};

    // Diagnostic-only identity for the exact retail 0x405890 -> 0x404700
    // queue-entry call. Canonical EXE proves 0x405360 stores the original
    // object id at +0x38, and 0x405890 writes pass at +0x20 before either
    // 0x404700 call. This receipt never grants render ownership.
    struct LensOpaquePmtEntryReceipt
    {
        std::uint64_t serial = 0;
        std::uint64_t flushSerial = 0;
        LensOpaqueFlushOrigin flushOrigin = LensOpaqueFlushOrigin::None;
        std::uintptr_t entry = 0;
        std::uint32_t depthBits = 0;
        std::uint32_t matrix = 0;
        std::uint32_t paletteCount = 0;
        std::uint32_t idHigh = 0;
        std::uint32_t resource = 0;
        std::uintptr_t object = 0;
        std::uintptr_t node = 0;
        std::uintptr_t mesh = 0;
        std::uint32_t pass = 0;
        std::uint32_t colourList = 0;
        std::uint32_t colour = 0;
        std::uint32_t morphTarget = 0;
        std::uint32_t morphWeightBits = 0;
        std::uint32_t flags = 0;
        std::uint32_t objectId = 0;
    };
    inline thread_local LensOpaquePmtEntryReceipt CurrentLensOpaquePmtEntry{};

    // Original CABE flare-axis children emitted inside the opaque 4052C0
    // flush. The second immediate 0x570008 glow is outside this PMT receipt.
    constexpr bool IsProjectedLensAxisObject(
        std::uint32_t objectId) noexcept
    {
        switch (objectId)
        {
        case 0x57000Eu:
        case 0x570003u:
        case 0x570004u:
        case 0x570005u:
        case 0x570007u:
        case 0x570008u:
        case 0x57000Au:
        case 0x570009u:
        case 0x57000Bu:
        case 0x57000Cu:
        case 0x57000Du:
            return true;
        default:
            return false;
        }
    }
    static_assert(IsProjectedLensAxisObject(0x57000Eu));
    static_assert(IsProjectedLensAxisObject(0x570008u));
    static_assert(IsProjectedLensAxisObject(0x57000Du));
    static_assert(!IsProjectedLensAxisObject(0x570002u));
    static_assert(!IsProjectedLensAxisObject(0x570006u));
    static_assert(!IsProjectedLensAxisObject(0x57000Fu));
    static_assert(!IsProjectedLensAxisObject(0x570010u));

    constexpr bool IsProjectedLensPmtObject(
        std::uint32_t objectId) noexcept
    {
        return IsProjectedLensAxisObject(objectId) ||
            objectId == 0x570002u ||
            objectId == 0x570006u ||
            objectId == 0x57000Fu ||
            objectId == 0x570010u;
    }
    static_assert(IsProjectedLensPmtObject(0x570002u));
    static_assert(IsProjectedLensPmtObject(0x570006u));
    static_assert(IsProjectedLensPmtObject(0x57000Fu));
    static_assert(IsProjectedLensPmtObject(0x570010u));
    static_assert(IsProjectedLensPmtObject(0x57000Eu));
    static_assert(IsProjectedLensPmtObject(0x570008u));
    static_assert(!IsProjectedLensPmtObject(0x570001u));
    static_assert(!IsProjectedLensPmtObject(0x570011u));

    // Render-policy ownership is separate from the diagnostic receipts above.
    // The first 0x570008 source call brackets the one original axis-flare
    // 4052C0 flush; that interval alone grants NO object identity. The exact
    // 405890 entry below must additionally identify one whitelisted child.
    struct LensAxisOpaqueFlushOwner
    {
        std::uint64_t sourceSerial = 0;
        std::uint64_t sequence = 0;
        bool valid = false;
    };
    inline thread_local LensAxisOpaqueFlushOwner CurrentLensAxisOpaqueFlush{};

    class ScopedLensAxisOpaqueFlushOwner final
    {
        LensAxisOpaqueFlushOwner previous_{};
    public:
        explicit ScopedLensAxisOpaqueFlushOwner(
            LensAxisOpaqueFlushOwner owner) noexcept
            : previous_(CurrentLensAxisOpaqueFlush)
        {
            CurrentLensAxisOpaqueFlush = owner;
        }
        ~ScopedLensAxisOpaqueFlushOwner() noexcept
        {
            CurrentLensAxisOpaqueFlush = previous_;
        }
        ScopedLensAxisOpaqueFlushOwner(
            const ScopedLensAxisOpaqueFlushOwner&) = delete;
        ScopedLensAxisOpaqueFlushOwner& operator=(
            const ScopedLensAxisOpaqueFlushOwner&) = delete;
    };

    struct LensAxisOpaquePmtOwner
    {
        std::uint64_t sourceSerial = 0;
        std::uint64_t sequence = 0;
        std::uintptr_t entry = 0;
        std::uint32_t objectId = 0;
        std::uintptr_t object = 0;
        std::uintptr_t node = 0;
        std::uintptr_t mesh = 0;
        std::uint32_t pass = 0;
        bool valid = false;
    };
    inline thread_local LensAxisOpaquePmtOwner CurrentLensAxisOpaquePmt{};

    class ScopedLensAxisOpaquePmtOwner final
    {
        LensAxisOpaquePmtOwner previous_{};
    public:
        explicit ScopedLensAxisOpaquePmtOwner(
            LensAxisOpaquePmtOwner owner) noexcept
            : previous_(CurrentLensAxisOpaquePmt)
        {
            CurrentLensAxisOpaquePmt = owner;
        }
        ~ScopedLensAxisOpaquePmtOwner() noexcept
        {
            CurrentLensAxisOpaquePmt = previous_;
        }
        ScopedLensAxisOpaquePmtOwner(
            const ScopedLensAxisOpaquePmtOwner&) = delete;
        ScopedLensAxisOpaquePmtOwner& operator=(
            const ScopedLensAxisOpaquePmtOwner&) = delete;
    };

    inline bool ExactProjectedLensAxisPmtActive() noexcept
    {
        const auto& pmt = CurrentLensAxisOpaquePmt;
        // Exact 405890 -> 404700 receipt + retail lens-family object/node/mesh
        // is the physical ownership proof. Source-window serials are useful
        // diagnostics for D79B but are not required for the independently
        // proven D44B or inline 405360 flush sites.
        return pmt.valid && pmt.entry != 0 &&
            IsProjectedLensPmtObject(pmt.objectId) &&
            pmt.object != 0 && pmt.node != 0 && pmt.mesh != 0;
    }

    class ScopedLensOpaquePmtEntry final
    {
        LensOpaquePmtEntryReceipt previous_{};
    public:
        explicit ScopedLensOpaquePmtEntry(
            LensOpaquePmtEntryReceipt receipt) noexcept
            : previous_(CurrentLensOpaquePmtEntry)
        {
            CurrentLensOpaquePmtEntry = receipt;
        }
        ~ScopedLensOpaquePmtEntry() noexcept
        {
            CurrentLensOpaquePmtEntry = previous_;
        }
        ScopedLensOpaquePmtEntry(const ScopedLensOpaquePmtEntry&) = delete;
        ScopedLensOpaquePmtEntry& operator=(
            const ScopedLensOpaquePmtEntry&) = delete;
    };

    inline const char* Name(LensOpaqueFlushOrigin origin) noexcept
    {
        switch (origin)
        {
        case LensOpaqueFlushOrigin::Inline405360: return "INLINE_405360_542A";
        case LensOpaqueFlushOrigin::SceneD44B: return "SCENE_D44B";
        case LensOpaqueFlushOrigin::SceneD79B: return "SCENE_D79B";
        default: return "NONE";
        }
    }

    class ScopedLensOpaqueFlush final
    {
        LensOpaqueFlushReceipt previous_{};
    public:
        explicit ScopedLensOpaqueFlush(LensOpaqueFlushReceipt receipt) noexcept
            : previous_(CurrentLensOpaqueFlush)
        {
            CurrentLensOpaqueFlush = receipt;
        }
        ~ScopedLensOpaqueFlush() noexcept
        {
            CurrentLensOpaqueFlush = previous_;
        }
        ScopedLensOpaqueFlush(const ScopedLensOpaqueFlush&) = delete;
        ScopedLensOpaqueFlush& operator=(const ScopedLensOpaqueFlush&) = delete;
    };

    inline void ArmLensDeferredPhysical(
        LensDeferredPhysicalReceipt receipt) noexcept
    {
        CurrentLensDeferredPhysical = receipt;
    }

    inline void ClearLensDeferredPhysical() noexcept
    {
        CurrentLensDeferredPhysical = {};
    }
    inline thread_local LensOriginalCallReceipt CurrentLensOriginalCall{};
    class ScopedLensOriginalCall
    {
        LensOriginalCallReceipt previous_{};
    public:
        explicit ScopedLensOriginalCall(
            LensOriginalCallReceipt receipt) noexcept
            : previous_(CurrentLensOriginalCall)
        {
            CurrentLensOriginalCall = receipt;
        }
        ~ScopedLensOriginalCall() noexcept
        {
            CurrentLensOriginalCall = previous_;
        }
        ScopedLensOriginalCall(const ScopedLensOriginalCall&) = delete;
        ScopedLensOriginalCall& operator=(const ScopedLensOriginalCall&) = delete;
    };

    inline thread_local RenderScope CurrentScope = RenderScope::None;
    // An explicit SpriteNode producer owns its render space through the
    // complete queue draw. Temporary helper scopes must not replace it.
    // Generic untagged ScreenOverlay2D is deliberately excluded.
    inline thread_local RenderScope CurrentQueueExactScope = RenderScope::None;
    // The native queue is read by ConsumeForDraw before its deferred scope
    // selection; declare the thread-local owner before that inline function.
    inline thread_local unsigned SpriteQueueDepth = 0;
    inline thread_local RenderScope NextDrawScope = RenderScope::None;
    inline thread_local unsigned ExternalOverlaySemanticDepth = 0;
    inline thread_local unsigned ExternalVehicleSemanticDepth = 0;
    // Exact C993 draw can nest ordinary SceneEffect helper scopes. Preserve
    // its producer through the actual GPU draw, not merely the parent E8.
    // Queue execution and external F11 overlays retain higher precedence.
    inline thread_local unsigned ExactLensCentreGpuDrawDepth = 0;

    inline constexpr bool DirectLensCentreOwnsGpuDraw(
        bool exactCentreActive, bool queueActive, bool externalOverlay) noexcept
    {
        return exactCentreActive && !queueActive && !externalOverlay;
    }
    static_assert(DirectLensCentreOwnsGpuDraw(true, false, false));
    static_assert(!DirectLensCentreOwnsGpuDraw(true, true, false));
    static_assert(!DirectLensCentreOwnsGpuDraw(true, false, true));
    static_assert(!DirectLensCentreOwnsGpuDraw(false, false, false));

    inline bool ExactLensCentreDrawOwnsSemantic() noexcept;

    inline const char* Name(RenderScope scope) noexcept
    {
        switch (scope)
        {
        case RenderScope::SceneEffect: return "SCENE_EFFECT";
        case RenderScope::SkyGlow: return "SKY_GLOW";
        case RenderScope::WorldSky: return "WORLD_SKY_4521C0";
        case RenderScope::WorldParticle: return "WORLD_PARTICLE";
        case RenderScope::WorldBillboard: return "WORLD_BILLBOARD";
        case RenderScope::ProjectedWorldMarker2D: return "PROJECTED_WORLD_MARKER_2D";
        case RenderScope::ProjectedScreenEffect2D: return "PROJECTED_SCREEN_EFFECT_2D";
        case RenderScope::ReflectionCube: return "REFLECTION_CUBE";
        case RenderScope::ScreenOverlay2D: return "SCREEN_OVERLAY_2D";
        case RenderScope::ScreenHud: return "SCREEN_HUD";
        default: return "NONE";
        }
    }

    inline const char* Name(ProducerToken token) noexcept
    {
        switch (token)
        {
        case ProducerToken::RankMarkerSprani: return "RANK_MARKER_SPRANI";
        case ProducerToken::RankMarkerClipSprite: return "RANK_MARKER_CLIP";
        case ProducerToken::ExactScreenHudClipSprite: return "EXACT_SCREEN_HUD_CLIP";
        case ProducerToken::RivalMarkerSprani: return "RIVAL_MARKER_SPRANI";
        case ProducerToken::TextGlyphPutSprite: return "TEXT_GLYPH_PUTSPRITE";
        case ProducerToken::OutRunStagePrintf: return "OUTRUN_STAGE_PRINT";
        case ProducerToken::ResultProgress: return "OUTRUN_RESULT_PROGRESS";
        case ProducerToken::ResultTextB9200: return "OUTRUN_RESULT_TEXT_B9200";
        case ProducerToken::StageExtensionTime: return "OUTRUN_STAGE_EXTENSION_TIME";
        case ProducerToken::GoalTimeHelper: return "GOAL_TIME_HELPER";
        case ProducerToken::OutRunHudText: return "OUTRUN_HUD_TEXT";
        case ProducerToken::OutRunHudPeripheralText: return "OUTRUN_HUD_PERIPHERAL_TEXT";
        case ProducerToken::DispRankFirst: return "DISPLAY_RANK_FIRST";
        case ProducerToken::GoalTime020: return "GOAL_TIME_HELPER_020";
        case ProducerToken::GoalTime150: return "GOAL_TIME_HELPER_150";
        case ProducerToken::DispRankClipSprite: return "DISPRANK_KIND0_CLIP";
        case ProducerToken::LensFlareCentre: return "LENS_FLARE_CENTRE_C993";
        case ProducerToken::CarBaseShadow: return "CAR_BASE_SHADOW_WORLD";
        case ProducerToken::PauseOptionArrow: return "PAUSE_OPTION_ARROW";
        default: return "NONE";
        }
    }

    class ScopedRenderSemantic
    {
        RenderScope previous_ = RenderScope::None;
    public:
        explicit ScopedRenderSemantic(RenderScope scope) noexcept
            : previous_(CurrentScope)
        {
            CurrentScope = scope;
        }
        ~ScopedRenderSemantic()
        {
            CurrentScope = previous_;
        }
        ScopedRenderSemantic(const ScopedRenderSemantic&) = delete;
        ScopedRenderSemantic& operator=(const ScopedRenderSemantic&) = delete;
    };

    class ScopedExternalOverlaySemantic
    {
        RenderScope previous_ = RenderScope::None;
    public:
        explicit ScopedExternalOverlaySemantic(RenderScope scope) noexcept
            : previous_(CurrentScope)
        {
            ++ExternalOverlaySemanticDepth;
            CurrentScope = scope;
        }
        ~ScopedExternalOverlaySemantic()
        {
            if (ExternalOverlaySemanticDepth != 0)
                --ExternalOverlaySemanticDepth;
            CurrentScope = previous_;
        }
        ScopedExternalOverlaySemantic(const ScopedExternalOverlaySemantic&) = delete;
        ScopedExternalOverlaySemantic& operator=(const ScopedExternalOverlaySemantic&) = delete;
    };

    // External vehicle DIP is not a game SpriteNode: preserve queued one-shot
    // HUD/lens scopes while routing the vehicle as real world geometry.
    class ScopedExternalVehicleSemantic final
    {
        RenderScope previous_;
    public:
        ScopedExternalVehicleSemantic() noexcept : previous_(CurrentScope)
        {
            ++ExternalVehicleSemanticDepth;
            CurrentScope = RenderScope::WorldBillboard;
        }
        ~ScopedExternalVehicleSemantic() noexcept
        {
            if (ExternalVehicleSemanticDepth) --ExternalVehicleSemanticDepth;
            CurrentScope = previous_;
        }
        ScopedExternalVehicleSemantic(const ScopedExternalVehicleSemantic&)=delete;
        ScopedExternalVehicleSemantic& operator=(const ScopedExternalVehicleSemantic&)=delete;
    };

    inline RenderScope EffectiveScope() noexcept
    {
        if (ExternalVehicleSemanticDepth != 0)
            return CurrentScope;
        // F11 is an external overlay, never a game SpriteNode consumer.
        if (ExternalOverlaySemanticDepth != 0)
            return CurrentScope;
        // CurrentLensDeferredPhysical is diagnostic-only. The original
        // 4052C0 queue can contain many CABE objects, so a time window may
        // never override the current object's render semantic.
        if (ExactLensCentreDrawOwnsSemantic())
            return RenderScope::WorldBillboard;
        if (CurrentQueueExactScope == RenderScope::ScreenHud ||
            CurrentQueueExactScope == RenderScope::WorldBillboard ||
            CurrentQueueExactScope == RenderScope::ProjectedWorldMarker2D)
            return CurrentQueueExactScope;
        return CurrentScope;
    }

    inline void ArmNextDraw(RenderScope scope) noexcept
    {
        NextDrawScope = scope;
    }

    inline RenderScope ConsumeForDraw() noexcept
    {
        // External UI such as the F11 ImGui overlay is not a game producer.
        // Never let it consume a pending game semantic token.
        if (ExternalOverlaySemanticDepth != 0 ||
            ExternalVehicleSemanticDepth != 0)
            return CurrentScope;
        // A nested SceneEffect/one-shot helper must not steal the exact C993
        // centre's physical Draw. ScopedExactProducerSemantic restores its
        // pending token after this original draw completes.
        if (ExactLensCentreDrawOwnsSemantic())
            return RenderScope::WorldBillboard;
        // R84 physical DrawPrimitive consumes one-shot scopes here, before
        // R33/R30 classify the selected original SpriteNode. An earlier
        // TIME RECORD/screen-text one-shot must not be consumed by a distinct
        // producer-owned +TIME, GOAL, pause, rank or world queue node. The
        // exact tag already identifies the entire node's native GPU route;
        // preserve the pending token for its own later, non-queued draw.
        // Untagged queue nodes retain the original one-shot fallback.
        if (SpriteQueueDepth != 0 &&
            (CurrentQueueExactScope == RenderScope::ScreenHud ||
             CurrentQueueExactScope == RenderScope::WorldBillboard ||
             CurrentQueueExactScope == RenderScope::ProjectedWorldMarker2D))
            return CurrentQueueExactScope;
        if (NextDrawScope != RenderScope::None)
        {
            const RenderScope scope = NextDrawScope;
            NextDrawScope = RenderScope::None;
            return scope;
        }
        return EffectiveScope();
    }

    inline bool ForceZeroDisparity(RenderScope scope) noexcept
    {
        return scope == RenderScope::SkyGlow ||
            scope == RenderScope::ScreenOverlay2D;
    }

    inline bool CorroboratesWorld(RenderScope scope) noexcept
    {
        return scope == RenderScope::WorldParticle ||
            scope == RenderScope::WorldBillboard;
    }

    inline bool CorroboratesProjectedWorldMarker(RenderScope scope) noexcept
    {
        return scope == RenderScope::ProjectedWorldMarker2D;
    }

    inline bool CorroboratesProjectedScreenEffect(RenderScope scope) noexcept
    {
        return scope == RenderScope::ProjectedScreenEffect2D;
    }

    inline bool CorroboratesScreenOverlay2D(RenderScope scope) noexcept
    {
        return scope == RenderScope::ScreenOverlay2D;
    }

    // The physical D3D9Ex target follows the XR eye extent while all original
    // game 2D producers still author in the game's logical 1920x1080 canvas.
    // Keep this ownership rule centralized so HUD, pause/menu glyphs, generic
    // SpriteNode overlays and vehicle-projected rank/rival markers cannot
    // accidentally normalize against the portrait XR viewport. Projected
    // lens/screen effects are intentionally excluded: they originate from a
    // camera/world projection and have a separate optical owner.
    inline constexpr bool UsesLogicalUiCanvas(RenderScope scope) noexcept
    {
        return scope == RenderScope::ScreenHud ||
            scope == RenderScope::ScreenOverlay2D ||
            scope == RenderScope::ProjectedWorldMarker2D;
    }
    static_assert(UsesLogicalUiCanvas(RenderScope::ScreenHud));
    static_assert(UsesLogicalUiCanvas(RenderScope::ScreenOverlay2D));
    static_assert(UsesLogicalUiCanvas(RenderScope::ProjectedWorldMarker2D));
    static_assert(!UsesLogicalUiCanvas(RenderScope::ProjectedScreenEffect2D));
    static_assert(!UsesLogicalUiCanvas(RenderScope::SceneEffect));
    static_assert(!UsesLogicalUiCanvas(RenderScope::WorldParticle));
    static_assert(!UsesLogicalUiCanvas(RenderScope::WorldBillboard));

    // R26 HMD-proven queue-owned generic HUD uses the recentered finite
    // screen plane, not head-following per-eye FOV-only affine. Neither an
    // unqueued world overlay nor F11's external UI may acquire this owner.
    constexpr bool QueueOverlayNeedsFiniteHudPlane(
        RenderScope scope, bool queued, bool external) noexcept
    {
        return scope == RenderScope::ScreenOverlay2D && queued && !external;
    }
    static_assert(QueueOverlayNeedsFiniteHudPlane(
        RenderScope::ScreenOverlay2D, true, false));
    static_assert(!QueueOverlayNeedsFiniteHudPlane(
        RenderScope::ScreenOverlay2D, false, false));
    static_assert(!QueueOverlayNeedsFiniteHudPlane(
        RenderScope::ScreenOverlay2D, true, true));
    static_assert(!QueueOverlayNeedsFiniteHudPlane(
        RenderScope::WorldParticle, true, false));
    static_assert(!QueueOverlayNeedsFiniteHudPlane(
        RenderScope::ScreenHud, true, false));

    inline bool CorroboratesHud(RenderScope scope) noexcept
    {
        // ScreenOverlay2D is intentionally NOT a finite/world-locked HUD.
        // Only exact producer evidence may enter ScreenHud.
        return scope == RenderScope::ScreenHud;
    }

    // The stereo SkyGlow source must be captured before a real screen/UI
    // producer, NOT before an exact world-space sun, marker, or scene effect.
    // The outer draw hooks and the successful per-eye path must agree on this
    // boundary; otherwise the lens centre can prematurely freeze both bloom
    // source eyes and exclude later genuine world lighting from the snapshot.
    constexpr bool IsSkyGlowPreHudBoundary(RenderScope scope) noexcept
    {
        return scope == RenderScope::ScreenHud ||
            scope == RenderScope::ScreenOverlay2D;
    }
    static_assert(IsSkyGlowPreHudBoundary(RenderScope::ScreenHud));
    static_assert(IsSkyGlowPreHudBoundary(RenderScope::ScreenOverlay2D));
    static_assert(!IsSkyGlowPreHudBoundary(RenderScope::WorldBillboard));
    static_assert(!IsSkyGlowPreHudBoundary(RenderScope::SceneEffect));
    static_assert(!IsSkyGlowPreHudBoundary(RenderScope::ProjectedWorldMarker2D));
    static_assert(!IsSkyGlowPreHudBoundary(RenderScope::ProjectedScreenEffect2D));
    static_assert(!IsSkyGlowPreHudBoundary(RenderScope::SkyGlow));
    static_assert(!IsSkyGlowPreHudBoundary(RenderScope::WorldParticle));
    static_assert(!IsSkyGlowPreHudBoundary(RenderScope::None));

    // Canonical OR2006C2C.EXE queue renderer recovered by static reverse analysis:
    //   0x42D734 enters the per-priority SpriteNode walk,
    //   0x42D762 begins one node, and
    //   0x42DCB4 is the common epilogue.
    // The queue provides a stable per-node execution boundary, but queue
    // membership alone is NOT semantic finite-HUD evidence. Untagged nodes are
    // generic ScreenOverlay2D: correct only the OpenXR asymmetric-FOV mapping,
    // without head inverse, eye translation, depth reset, or world-plane
    // placement. Exact producer evidence may still tag ScreenHud/WorldBillboard.
    struct SpriteNodeSemanticTag
    {
        const void* node = nullptr;
        RenderScope scope = RenderScope::None;
        ProducerToken producer = ProducerToken::None;
        std::uint64_t serial = 0;
        ProjectedMarkerInfo projectedMarker{};
    };

    inline constexpr std::size_t SpriteNodeSemanticCapacity = 0x230;

    // Exact semantic producers and the canonical SpriteNode queue renderer are
    // not guaranteed to execute on the same thread. Keep only the tag registry
    // shared and synchronized; render cursor/scope state below remains local.
    // PublishedCount lets the overwhelmingly common no-tag path avoid taking
    // the mutex at all.
    inline std::array<SpriteNodeSemanticTag,
        SpriteNodeSemanticCapacity> SpriteNodeSemanticTags{};
    inline std::size_t SpriteNodeSemanticCount = 0;
    inline std::atomic<std::size_t> SpriteNodeSemanticPublishedCount{ 0 };
    inline std::mutex SpriteNodeSemanticMutex;
    // Definite-miss filter for dense SpriteNode queues. Positive hints still
    // take the original locked exact-pointer path; hash bits never grant HUD,
    // world or per-eye ownership. Writers update bit counts under the mutex.
    inline constexpr unsigned SpriteNodeSemanticHintBits = 256;
    inline std::array<std::atomic<std::uint64_t>, 4>
        SpriteNodeSemanticHintWords{};
    inline std::array<std::uint16_t, SpriteNodeSemanticHintBits>
        SpriteNodeSemanticHintRefCounts{};

    struct SpriteNodeHintPair { unsigned first; unsigned second; };

    inline SpriteNodeHintPair SpriteNodeSemanticHintFor(
        const void* node) noexcept
    {
        std::uint64_t key = static_cast<std::uint64_t>(
            reinterpret_cast<std::uintptr_t>(node)) >> 3;
        key ^= key >> 32;
        std::uint32_t h = static_cast<std::uint32_t>(key);
        h ^= h >> 16;
        h *= 0x7feb352du;
        h ^= h >> 15;
        h *= 0x846ca68bu;
        h ^= h >> 16;
        return { h & 255u, (h >> 8) & 255u };
    }

    inline bool SpriteNodeSemanticMaybeHasTag(const void* node) noexcept
    {
        const auto bits = SpriteNodeSemanticHintFor(node);
        const auto has = [](unsigned bit) noexcept {
            return (SpriteNodeSemanticHintWords[bit >> 6].load(
                std::memory_order_acquire) & (1ull << (bit & 63u))) != 0;
        };
        return has(bits.first) && has(bits.second);
    }

    inline void SpriteNodeSemanticRememberHint(const void* node) noexcept
    {
        const auto bits = SpriteNodeSemanticHintFor(node);
        const auto add = [](unsigned bit) noexcept {
            if (SpriteNodeSemanticHintRefCounts[bit]++ == 0)
                SpriteNodeSemanticHintWords[bit >> 6].fetch_or(
                    1ull << (bit & 63u), std::memory_order_release);
        };
        add(bits.first);
        if (bits.second != bits.first)
            add(bits.second);
    }

    inline void SpriteNodeSemanticForgetHint(const void* node) noexcept
    {
        const auto bits = SpriteNodeSemanticHintFor(node);
        const auto remove = [](unsigned bit) noexcept {
            auto& count = SpriteNodeSemanticHintRefCounts[bit];
            if (count != 0 && --count == 0)
                SpriteNodeSemanticHintWords[bit >> 6].fetch_and(
                    ~(1ull << (bit & 63u)), std::memory_order_release);
        };
        remove(bits.first);
        if (bits.second != bits.first)
            remove(bits.second);
    }

    inline std::atomic<std::uint64_t> SpriteNodeSemanticNextSerial{ 1 };
    inline std::atomic<std::uint64_t> SpriteNodeSemanticRegistered{ 0 };
    inline std::atomic<std::uint64_t> SpriteNodeSemanticConsumed{ 0 };
    inline std::atomic<std::uint64_t> SpriteNodeSemanticStaleCleared{ 0 };
    inline thread_local std::uint64_t SpriteQueueSemanticCutoff = 0;
    // Guarded by SpriteNodeSemanticMutex: a producer can be on another thread
    // while the renderer drains the previous generation of this SAME address.
    // A 0x2D710 partial queue consume may also precede the full frame consume.
    inline std::uint64_t SpriteNodeSemanticActiveQueueCutoff = 0;
    // The original game may render priorities 0..5/7, then do a later
    // full queue walk in the SAME frame. The first walk's queue-exit is
    // not a frame fence. Keep a serial watermark taken at the FIRST walk
    // and retire only that generation at game Present/Reset.
    // Guarded by SpriteNodeSemanticMutex, shared across producer threads.
    inline std::uint64_t SpriteNodeSemanticFrameExpireCutoff = 0;
    inline std::atomic<std::uint64_t> SpriteNodeSemanticProtectedDrops{ 0 };

    inline thread_local RenderScope SpriteQueuePreviousScope = RenderScope::None;
    // Monotonic per-thread identity for the canonical queue node currently
    // being rendered. This is diagnostic/provenance state only; it does not
    // change semantic classification or draw ownership.
    inline thread_local const void* CurrentSpriteQueueNode = nullptr;
    inline thread_local std::uint64_t SpriteQueueNodeEpoch = 0;
    inline thread_local ProducerToken CurrentSpriteQueueProducer =
        ProducerToken::None;
    // Direct original-game glyph rasterization occurs before SpriteNodes
    // exist. Its token must never overwrite the active queue cursor.
    inline thread_local ProducerToken CurrentDirectExactProducer =
        ProducerToken::None;
    // Source-call identity: raw c64 from a previous identical shader is not
    // owned by this original central sun. Each D3A5 invocation gets an epoch.
    inline thread_local std::uint64_t CurrentLensCentreCallEpoch = 0;
    inline thread_local std::uint64_t NextLensCentreCallEpoch = 0;
    inline thread_local ProjectedMarkerInfo CurrentQueueProjectedMarker{};

    inline const void* CurrentQueueNode() noexcept
    {
        return ExternalVehicleSemanticDepth!=0 ? nullptr : CurrentSpriteQueueNode;
    }

    inline std::uint64_t CurrentQueueNodeEpoch() noexcept
    {
        return ExternalVehicleSemanticDepth!=0 ? 0 : SpriteQueueNodeEpoch;
    }

    inline ProducerToken CurrentQueueProducerToken() noexcept
    {
        return ExternalVehicleSemanticDepth!=0 ? ProducerToken::None : CurrentSpriteQueueProducer;
    }

    inline bool ExactLensCentreDrawOwnsSemantic() noexcept
    {
        return DirectLensCentreOwnsGpuDraw(
            ExactLensCentreGpuDrawDepth != 0, SpriteQueueDepth != 0,
            ExternalOverlaySemanticDepth != 0 || ExternalVehicleSemanticDepth != 0);
    }

    inline ProducerToken CurrentRenderProducerToken() noexcept
    {
        if (ExternalVehicleSemanticDepth!=0) return ProducerToken::None;
        // Queue nodes and external UI never inherit the central sun's
        // provenance. Within this one C993 draw, a nested SceneEffect or
        // temporary direct helper cannot rebrand the source c64 upload.
        if (SpriteQueueDepth != 0)
            return CurrentSpriteQueueProducer;
        if (ExactLensCentreDrawOwnsSemantic())
            return ProducerToken::LensFlareCentre;
        return CurrentDirectExactProducer;
    }

    class ScopedExactLensCentreGpuDraw final
    {
        bool active_ = false;
    public:
        explicit ScopedExactLensCentreGpuDraw(bool exactCentre) noexcept
            : active_(exactCentre && SpriteQueueDepth == 0 &&
                ExternalOverlaySemanticDepth == 0)
        {
            if (active_)
                ++ExactLensCentreGpuDrawDepth;
        }
        ~ScopedExactLensCentreGpuDraw()
        {
            if (active_)
                --ExactLensCentreGpuDrawDepth;
        }
        ScopedExactLensCentreGpuDraw(const ScopedExactLensCentreGpuDraw&) = delete;
        ScopedExactLensCentreGpuDraw& operator=(const ScopedExactLensCentreGpuDraw&) = delete;
    };

    inline const ProjectedMarkerInfo* CurrentProjectedMarker() noexcept
    {
        if (ExternalVehicleSemanticDepth!=0) return nullptr;
        return CurrentQueueProjectedMarker.valid
            ? &CurrentQueueProjectedMarker : nullptr;
    }

    inline bool QueueRenderActive() noexcept
    {
        return SpriteQueueDepth != 0 && ExternalVehicleSemanticDepth == 0;
    }

    // Immutable source-side identity for ONE physical GPU primitive.
    // The R33 raster dispatcher samples the current original-game scope,
    // producer and queue epoch once. No ownership is inferred from alpha,
    // texture, FVF, or primitive size. A deferred D3DX batch can enter this
    // scope only through ScopedExactProducerSemantic at its real Flush/End.
    struct PhysicalDrawCommand final
    {
        RenderScope scope = RenderScope::None;
        ProducerToken producer = ProducerToken::None;
        const void* queueNode = nullptr;
        std::uint64_t queueEpoch = 0;
        bool queued = false;
        // Exact D3A5 parent invocation captured at the same physical GPU
        // primitive boundary as scope/producer.  Never consult mutable TLS
        // later and accidentally correlate C993 with another sun invocation.
        std::uint64_t lensCentreCallEpoch = 0;

        // Value-only physical command identity, checked across callbacks.
        // Never grant a new queue node, producer or lens invocation an old WVP.
        constexpr bool SamePhysicalOwner(const PhysicalDrawCommand& other) const noexcept
        {
            return scope==other.scope&&producer==other.producer&&queued==other.queued&&
                queueNode==other.queueNode&&queueEpoch==other.queueEpoch&&
                lensCentreCallEpoch==other.lensCentreCallEpoch;
        }

        constexpr bool IsDirectWorldLensCentre() const noexcept
        {
            return !queued && scope == RenderScope::WorldBillboard &&
                producer == ProducerToken::LensFlareCentre &&
                lensCentreCallEpoch != 0;
        }

        // Quest's native flare callback is distinct from the HUD/2D flush.
        // Our original C993 source can only enter the dedicated game-WVP
        // world route. In particular, a temporary null VS / POSITIONT state
        // must not bypass C993 provenance through R30's generic XYZRHW path.
        // A missing exact world WVP remains ONE unchanged game draw at R33.
        constexpr bool CanUseGenericXyzrhwStereo() const noexcept
        {
            // This is an original world-space player contact shadow, not an
            // already-projected generic 2D sprite. Never collapse its car
            // transform onto R30's finite HUD plane before source WVP proof.
            return !IsDirectWorldLensCentre() &&
                !IsDirectCarBaseShadow();
        }

        constexpr bool IsDirectCarBaseShadow() const noexcept
        {
            return !queued && scope == RenderScope::WorldParticle &&
                producer == ProducerToken::CarBaseShadow;
        }

        constexpr bool IsSourceProvenHud() const noexcept
        {
            return scope == RenderScope::ScreenHud &&
                producer != ProducerToken::None;
        }

        // R84 physical dispatch must never route *source-identified screen*
        // commands into R29's verified road/vehicle WVP when R30 could not
        // establish binocular HUD/marker ownership. Direct exact HUD and
        // queued projected rank glyphs keep their ONE native original draw.
        // Generic overlays, untagged sprites and actual world draws still
        // use the original R29 decision; a token by itself grants nothing.
        constexpr bool NeedsScreenStereoOrOriginal() const noexcept
        {
            return IsSourceProvenHud() ||
                (queued && producer != ProducerToken::None &&
                 scope == RenderScope::ProjectedWorldMarker2D);
        }

        // A failed/unknown R30 screen pass is not permission for R31/R29 to
        // borrow the previous road/vehicle WVP. Exact HUD, generic original
        // SpriteNode overlay, projected markers, SkyGlow and screen-space
        // flare effects may use their own proven R30 stereo path, otherwise
        // preserve ONE original draw. This veto is independent of alpha/Z
        // state and does not inhibit opaque world, car shadows or particles.
        constexpr bool DeniesGenericWorldFallback() const noexcept
        {
            return scope == RenderScope::ScreenHud ||
                scope == RenderScope::ScreenOverlay2D ||
                scope == RenderScope::ProjectedWorldMarker2D ||
                scope == RenderScope::ProjectedScreenEffect2D ||
                scope == RenderScope::SkyGlow;
        }

        // +TIME and the exact original GOAL producer family own a finite
        // HUD-plane GPU draw, not the last verified perspective road c64.
        // Only the R30/R33 physically proven HUD stereo route may replace
        // their original draw. A missing HUD proof must never fall into
        // R31's cached fast-world WVP, even if shader/pose happen to match.
        constexpr bool IsExactFiniteResultHud() const noexcept
        {
            return CanReprojectFiniteResultHudPlane(scope, producer);
        }
    };

    // An ambiguous screen draw can NEVER inherit R31's cached road WVP.
    static_assert(PhysicalDrawCommand{RenderScope::ScreenHud,
        ProducerToken::None, nullptr, 0, false, 0}
        .DeniesGenericWorldFallback());
    static_assert(PhysicalDrawCommand{RenderScope::ScreenOverlay2D,
        ProducerToken::None, nullptr, 0, true, 1}
        .DeniesGenericWorldFallback());
    static_assert(PhysicalDrawCommand{RenderScope::ProjectedWorldMarker2D,
        ProducerToken::None, nullptr, 0, true, 1}
        .DeniesGenericWorldFallback());
    static_assert(PhysicalDrawCommand{RenderScope::ProjectedScreenEffect2D,
        ProducerToken::None, nullptr, 0, false, 0}
        .DeniesGenericWorldFallback());
    static_assert(PhysicalDrawCommand{RenderScope::SkyGlow,
        ProducerToken::None, nullptr, 0, false, 0}
        .DeniesGenericWorldFallback());
    static_assert(!PhysicalDrawCommand{RenderScope::WorldSky,
        ProducerToken::None, nullptr, 0, false, 0}
        .DeniesGenericWorldFallback());
    static_assert(!PhysicalDrawCommand{RenderScope::WorldParticle,
        ProducerToken::None, nullptr, 0, false, 0}
        .DeniesGenericWorldFallback());
    static_assert(!PhysicalDrawCommand{RenderScope::WorldBillboard,
        ProducerToken::None, nullptr, 0, false, 0}
        .DeniesGenericWorldFallback());
    static_assert(!PhysicalDrawCommand{RenderScope::SceneEffect,
        ProducerToken::None, nullptr, 0, false, 0}
        .DeniesGenericWorldFallback());

    static_assert(!PhysicalDrawCommand{RenderScope::WorldParticle,
        ProducerToken::CarBaseShadow, nullptr, 0, false, 0}
        .CanUseGenericXyzrhwStereo(),
        "direct player shadow must keep original world-space geometry");
    static_assert(PhysicalDrawCommand{RenderScope::ScreenOverlay2D,
        ProducerToken::None, nullptr, 0, false, 0}
        .CanUseGenericXyzrhwStereo(),
        "ordinary original screen sprites remain eligible");

    inline PhysicalDrawCommand CapturePhysicalDrawCommand() noexcept
    {
        const bool isQueued = QueueRenderActive();
        const ProducerToken producer = CurrentRenderProducerToken();
        const bool exactLensCentre = !isQueued &&
            producer == ProducerToken::LensFlareCentre &&
            ExactLensCentreDrawOwnsSemantic();
        return { EffectiveScope(), producer,
            isQueued ? CurrentQueueNode() : nullptr,
            isQueued ? CurrentQueueNodeEpoch() : 0,
            isQueued,
            exactLensCentre ? CurrentLensCentreCallEpoch : 0 };
    }

    // A direct original-game source CALL may rasterize before it appends any
    // SpriteNode. ScopedRenderSemantic alone changes CurrentScope, but the
    // previously selected queue node still wins EffectiveScope() and its old
    // projected anchor still wins CurrentProjectedMarker(). Rebind BOTH only
    // for a non-queue direct producer, then restore them unconditionally.
    // Already selected SpriteNodes remain the authority during queue draws.
    class ScopedExactProducerSemantic final
    {
        RenderScope savedScope_ = RenderScope::None;
        RenderScope savedQueueScope_ = RenderScope::None;
        RenderScope savedPendingDraw_ = RenderScope::None;
        ProjectedMarkerInfo savedProjectedMarker_{};
        ProducerToken savedDirectProducer_ = ProducerToken::None;
        bool active_ = false;
        bool isolatePendingDraw_ = false;

    public:
        explicit ScopedExactProducerSemantic(
            RenderScope scope,
            const ProjectedMarkerInfo* marker = nullptr,
            bool isolatePendingDraw = false,
            ProducerToken directProducer = ProducerToken::None) noexcept
            : active_(SpriteQueueDepth == 0 && scope != RenderScope::None),
              isolatePendingDraw_(active_ && isolatePendingDraw)
        {
            if (!active_)
                return;
            savedScope_ = CurrentScope;
            savedQueueScope_ = CurrentQueueExactScope;
            savedProjectedMarker_ = CurrentQueueProjectedMarker;
            savedDirectProducer_ = CurrentDirectExactProducer;
            // Only the opted-in direct draw shields and restores a previously
            // armed producer token. All other exact producers are unchanged.
            if (isolatePendingDraw_)
            {
                savedPendingDraw_ = NextDrawScope;
                NextDrawScope = RenderScope::None;
            }
            CurrentQueueExactScope = RenderScope::None;
            CurrentDirectExactProducer = directProducer;
            CurrentQueueProjectedMarker =
                scope == RenderScope::ProjectedWorldMarker2D &&
                marker && marker->valid ? *marker : ProjectedMarkerInfo{};
            CurrentScope = scope;
        }

        ~ScopedExactProducerSemantic()
        {
            if (!active_)
                return;
            CurrentScope = savedScope_;
            CurrentQueueExactScope = savedQueueScope_;
            CurrentDirectExactProducer = savedDirectProducer_;
            CurrentQueueProjectedMarker = savedProjectedMarker_;
            if (isolatePendingDraw_)
                NextDrawScope = savedPendingDraw_;
        }

        ScopedExactProducerSemantic(
            const ScopedExactProducerSemantic&) = delete;
        ScopedExactProducerSemantic& operator=(
            const ScopedExactProducerSemantic&) = delete;
    };

    // Fail-closed only for an UNPROVEN native D3DX Flush/End occurring
    // inside an exact direct +TIME producer. Unlike the ScreenOverlay2D
    // plane (which can still enter eye projection), None preserves native
    // single-draw fallback and cannot invent stereo eye ownership. Preserve
    // even a pending unrelated one-shot or projected world marker.
    class ScopedUnprovenDirectStageD3DXSubmission final
    {
        RenderScope scope_ = RenderScope::None;
        RenderScope queueScope_ = RenderScope::None;
        RenderScope nextDraw_ = RenderScope::None;
        ProducerToken producer_ = ProducerToken::None;
        ProjectedMarkerInfo marker_{};
        bool active_ = false;

    public:
        explicit ScopedUnprovenDirectStageD3DXSubmission(bool suppress) noexcept
            : active_(suppress && SpriteQueueDepth == 0 &&
                ExternalOverlaySemanticDepth == 0 &&
                !ExactLensCentreDrawOwnsSemantic())
        {
            if (!active_)
                return;
            scope_ = CurrentScope;
            queueScope_ = CurrentQueueExactScope;
            nextDraw_ = NextDrawScope;
            producer_ = CurrentDirectExactProducer;
            marker_ = CurrentQueueProjectedMarker;
            CurrentScope = RenderScope::None;
            CurrentQueueExactScope = RenderScope::None;
            NextDrawScope = RenderScope::None;
            CurrentDirectExactProducer = ProducerToken::None;
            CurrentQueueProjectedMarker = {};
        }
        ~ScopedUnprovenDirectStageD3DXSubmission()
        {
            if (!active_)
                return;
            CurrentScope = scope_;
            CurrentQueueExactScope = queueScope_;
            NextDrawScope = nextDraw_;
            CurrentDirectExactProducer = producer_;
            CurrentQueueProjectedMarker = marker_;
        }
        ScopedUnprovenDirectStageD3DXSubmission(
            const ScopedUnprovenDirectStageD3DXSubmission&) = delete;
        ScopedUnprovenDirectStageD3DXSubmission& operator=(
            const ScopedUnprovenDirectStageD3DXSubmission&) = delete;
    };

    // Shared fail-closed submission shield for both original +TIME and
    // GOAL: save/restore the direct producer, pending one-shot, projected
    // marker and queue scope around exactly ONE native GPU Flush/End.
    using ScopedUnprovenDirectResultD3DXSubmission =
        ScopedUnprovenDirectStageD3DXSubmission;

    // An outer +TIME producer must not overwrite a different exact producer
    // registered by a nested source while its original E8 call was active.
    // Older node tags (including recycled pointers) remain replaceable.
    constexpr bool PreserveNestedExactSpriteOwner(
        ProducerToken existing, ProducerToken incoming,
        std::uint64_t existingSerial, std::uint64_t entrySerial) noexcept
    {
        return entrySerial != 0 && existingSerial >= entrySerial &&
            existing != ProducerToken::None && existing != incoming;
    }
    static_assert(PreserveNestedExactSpriteOwner(
        ProducerToken::GoalTime020, ProducerToken::StageExtensionTime, 12, 12));
    static_assert(PreserveNestedExactSpriteOwner(
        ProducerToken::RankMarkerSprani, ProducerToken::StageExtensionTime, 13, 12));
    static_assert(!PreserveNestedExactSpriteOwner(
        ProducerToken::None, ProducerToken::StageExtensionTime, 12, 12));
    static_assert(!PreserveNestedExactSpriteOwner(
        ProducerToken::StageExtensionTime, ProducerToken::StageExtensionTime, 12, 12));
    static_assert(!PreserveNestedExactSpriteOwner(
        ProducerToken::GoalTime020, ProducerToken::StageExtensionTime, 11, 12));
    static_assert(!PreserveNestedExactSpriteOwner(
        ProducerToken::GoalTime020, ProducerToken::StageExtensionTime, 12, 0));

    inline void RegisterSpriteNodeScope(
        const void* node, RenderScope scope,
        ProducerToken producer = ProducerToken::None,
        const ProjectedMarkerInfo* projectedMarker = nullptr,
        std::uint64_t preserveNewerExactSince = 0) noexcept
    {
        if (!node || scope == RenderScope::None)
            return;

        // Publish serial and tag atomically with respect to queue cutoff.
        std::lock_guard<std::mutex> lock(SpriteNodeSemanticMutex);
        const std::uint64_t serial =
            SpriteNodeSemanticNextSerial.fetch_add(
                1, std::memory_order_acq_rel);
        for (std::size_t i = 0; i < SpriteNodeSemanticCount; ++i)
        {
            if (SpriteNodeSemanticTags[i].node == node)
            {
                // Do not overwrite a tag visible to the renderer's current
                // serial snapshot. A next-frame registration reusing this
                // original ring-buffer pointer needs a separate entry.
                if (SpriteNodeSemanticActiveQueueCutoff != 0 &&
                    SpriteNodeSemanticTags[i].serial <=
                        SpriteNodeSemanticActiveQueueCutoff)
                    continue;
                if (PreserveNestedExactSpriteOwner(
                        SpriteNodeSemanticTags[i].producer, producer,
                        SpriteNodeSemanticTags[i].serial,
                        preserveNewerExactSince))
                    return;
                SpriteNodeSemanticTags[i].scope = scope;
                SpriteNodeSemanticTags[i].producer = producer;
                SpriteNodeSemanticTags[i].serial = serial;
                SpriteNodeSemanticTags[i].projectedMarker =
                    projectedMarker ? *projectedMarker : ProjectedMarkerInfo{};
                SpriteNodeSemanticPublishedCount.store(
                    SpriteNodeSemanticCount, std::memory_order_release);
                SpriteNodeSemanticRegistered.fetch_add(
                    1, std::memory_order_relaxed);
                return;
            }
        }

        if (SpriteNodeSemanticCount < SpriteNodeSemanticTags.size())
        {
            SpriteNodeSemanticTags[SpriteNodeSemanticCount++] =
                { node, scope, producer, serial,
                  projectedMarker ? *projectedMarker : ProjectedMarkerInfo{} };
            SpriteNodeSemanticRememberHint(node);
            SpriteNodeSemanticPublishedCount.store(
                SpriteNodeSemanticCount, std::memory_order_release);
            SpriteNodeSemanticRegistered.fetch_add(
                1, std::memory_order_relaxed);
            return;
        }

        // Exact producers are sparse. If a broken frame fills the bounded
        // table, replace the oldest tag rather than silently losing semantic
        // ownership for the remainder of the run.
        std::size_t oldest = SpriteNodeSemanticCount;
        for (std::size_t i = 0; i < SpriteNodeSemanticCount; ++i)
        {
            // Under saturation prefer dropping a speculative NEW tag to
            // destroying an already snapshotted +TIME/rank queue producer.
            if (SpriteNodeSemanticActiveQueueCutoff != 0 &&
                SpriteNodeSemanticTags[i].serial <=
                    SpriteNodeSemanticActiveQueueCutoff)
                continue;
            if (oldest == SpriteNodeSemanticCount ||
                SpriteNodeSemanticTags[i].serial <
                    SpriteNodeSemanticTags[oldest].serial)
                oldest = i;
        }
        if (oldest == SpriteNodeSemanticCount)
        {
            SpriteNodeSemanticProtectedDrops.fetch_add(
                1, std::memory_order_relaxed);
            return;
        }
        SpriteNodeSemanticForgetHint(SpriteNodeSemanticTags[oldest].node);
        SpriteNodeSemanticTags[oldest] =
            { node, scope, producer, serial,
              projectedMarker ? *projectedMarker : ProjectedMarkerInfo{} };
        SpriteNodeSemanticRememberHint(node);
        SpriteNodeSemanticRegistered.fetch_add(
            1, std::memory_order_relaxed);
        SpriteNodeSemanticStaleCleared.fetch_add(
            1, std::memory_order_relaxed);
    }

    inline RenderScope PeekSpriteNodeScope(
        const void* node,
        RenderScope fallback = RenderScope::None,
        ProducerToken* producer = nullptr,
        ProjectedMarkerInfo* projectedMarker = nullptr) noexcept
    {
        if (producer)
            *producer = ProducerToken::None;
        if (projectedMarker)
            *projectedMarker = {};
        if (!node ||
            SpriteNodeSemanticPublishedCount.load(
                std::memory_order_acquire) == 0 ||
            !SpriteNodeSemanticMaybeHasTag(node))
            return fallback;

        std::lock_guard<std::mutex> lock(SpriteNodeSemanticMutex);
        for (std::size_t i = 0; i < SpriteNodeSemanticCount; ++i)
        {
            if (SpriteNodeSemanticTags[i].node != node)
                continue;
            // A producer can publish the next frame while the renderer is
            // draining this SpriteNode walk. A newer tag is NOT evidence for
            // the old queue node, even if its allocator reuses the pointer.
            // Keep that tag intact for the next queue walk's cutoff.
            if (SpriteQueueDepth != 0 &&
                SpriteNodeSemanticTags[i].serial > SpriteQueueSemanticCutoff)
                continue;
            if (producer)
                *producer = SpriteNodeSemanticTags[i].producer;
            if (projectedMarker)
                *projectedMarker = SpriteNodeSemanticTags[i].projectedMarker;
            return SpriteNodeSemanticTags[i].scope;
        }
        return fallback;
    }

    inline ProducerToken PeekSpriteNodeProducerToken(
        const void* node) noexcept
    {
        ProducerToken producer = ProducerToken::None;
        (void)PeekSpriteNodeScope(
            node, RenderScope::None, &producer);
        return producer;
    }

    inline RenderScope ConsumeSpriteNodeScope(
        const void* node,
        RenderScope fallback = RenderScope::ScreenOverlay2D,
        ProducerToken* producer = nullptr,
        bool* exactTag = nullptr) noexcept
    {
        if (producer)
            *producer = ProducerToken::None;
        if (exactTag)
            *exactTag = false;
        if (!node ||
            SpriteNodeSemanticPublishedCount.load(
                std::memory_order_acquire) == 0 ||
            !SpriteNodeSemanticMaybeHasTag(node))
            return fallback;

        std::lock_guard<std::mutex> lock(SpriteNodeSemanticMutex);
        CurrentQueueProjectedMarker = {};
        for (std::size_t i = 0; i < SpriteNodeSemanticCount; ++i)
        {
            if (SpriteNodeSemanticTags[i].node != node)
                continue;
            // Peek and physical queue consumption MUST agree on the same
            // frame cutoff. Never consume a next-frame +TIME/HUD/world tag
            // on today's GPU draw or erase its hash hint prematurely.
            if (SpriteQueueDepth != 0 &&
                SpriteNodeSemanticTags[i].serial > SpriteQueueSemanticCutoff)
                continue;
            const RenderScope scope = SpriteNodeSemanticTags[i].scope;
            if (exactTag)
                *exactTag = true;
            if (producer)
                *producer = SpriteNodeSemanticTags[i].producer;
            CurrentQueueProjectedMarker =
                SpriteNodeSemanticTags[i].projectedMarker;
            SpriteNodeSemanticForgetHint(node);
            SpriteNodeSemanticTags[i] =
                SpriteNodeSemanticTags[--SpriteNodeSemanticCount];
            SpriteNodeSemanticTags[SpriteNodeSemanticCount] = {};
            SpriteNodeSemanticPublishedCount.store(
                SpriteNodeSemanticCount, std::memory_order_release);
            SpriteNodeSemanticConsumed.fetch_add(
                1, std::memory_order_relaxed);
            return scope;
        }
        return fallback;
    }

    inline void BeginSpriteQueueRender() noexcept
    {
        if (SpriteQueueDepth++ == 0)
        {
            CurrentQueueExactScope = RenderScope::None;
            SpriteQueuePreviousScope = CurrentScope;
            // Serial publication and queue snapshot must share a mutex.
            {
                std::lock_guard<std::mutex> lock(SpriteNodeSemanticMutex);
                const std::uint64_t next =
                    SpriteNodeSemanticNextSerial.load(std::memory_order_acquire);
                SpriteQueueSemanticCutoff = next > 0 ? next - 1 : 0;
                SpriteNodeSemanticActiveQueueCutoff =
                    SpriteQueueSemanticCutoff;
                // Preserve the earliest frame generation across a partial
                // queue pass followed by the normal full queue pass.
                if (SpriteNodeSemanticFrameExpireCutoff == 0)
                    SpriteNodeSemanticFrameExpireCutoff =
                        SpriteQueueSemanticCutoff;
            }
            // Runtime ea7c322d proved queue->SCREEN_HUD is too strong, while
            // runtime 9554272a proved queue->NONE leaves 2D content duplicated
            // at identical D3D screen coordinates, which does not converge under
            // asymmetric OpenXR eye FOV. Generic queue content therefore owns
            // only the per-eye FOV affine, not the finite world-locked HUD plane.
            CurrentScope = RenderScope::ScreenOverlay2D;
        }
    }

    inline void SelectSpriteQueueNode(const void* node) noexcept
    {
        // Do not hook the canonical queue entry at RVA 0x2D734. Two real
        // crashes (EXE+0x2D738 and EXE+0x2D73E) proved that relocating the
        // tiny entry/prologue block with a mid-hook is not runtime-safe.
        //
        // The first node at RVA 0x2D762 is the earliest point where semantic
        // ownership is actually needed, so lazily open the queue scope here.
        if (!SpriteQueueDepth)
        {
            SpriteQueueDepth = 1;
            SpriteQueuePreviousScope = CurrentScope;
            // Serial publication and queue snapshot must share a mutex.
            {
                std::lock_guard<std::mutex> lock(SpriteNodeSemanticMutex);
                const std::uint64_t next =
                    SpriteNodeSemanticNextSerial.load(std::memory_order_acquire);
                SpriteQueueSemanticCutoff = next > 0 ? next - 1 : 0;
                SpriteNodeSemanticActiveQueueCutoff =
                    SpriteQueueSemanticCutoff;
                // Preserve the earliest frame generation across a partial
                // queue pass followed by the normal full queue pass.
                if (SpriteNodeSemanticFrameExpireCutoff == 0)
                    SpriteNodeSemanticFrameExpireCutoff =
                        SpriteQueueSemanticCutoff;
            }
        }
        CurrentSpriteQueueNode = node;
        CurrentQueueProjectedMarker = {};
        CurrentQueueExactScope = RenderScope::None;
        if (++SpriteQueueNodeEpoch == 0)
            ++SpriteQueueNodeEpoch;
        CurrentSpriteQueueProducer = ProducerToken::None;
        bool exactTag = false;
        CurrentScope = ConsumeSpriteNodeScope(
            node, RenderScope::ScreenOverlay2D,
            &CurrentSpriteQueueProducer, &exactTag);
        if (exactTag && (CurrentScope == RenderScope::ScreenHud ||
                         CurrentScope == RenderScope::WorldBillboard ||
                         CurrentScope == RenderScope::ProjectedWorldMarker2D))
            CurrentQueueExactScope = CurrentScope;
        if (CurrentScope == RenderScope::ProjectedWorldMarker2D &&
            (IsRankMarkerProbeProducer(CurrentSpriteQueueProducer) ||
             IsRivalMarkerProbeProducer(CurrentSpriteQueueProducer)))
            NoteProjectedMarkerProbe(
                CurrentSpriteQueueProducer,
                ProjectedMarkerProbeStage::Queue,
                CurrentQueueProjectedMarker.valid);
    }

    inline void EndSpriteQueueRender() noexcept
    {
        if (!SpriteQueueDepth)
            return;
        if (--SpriteQueueDepth == 0)
        {
            CurrentScope = SpriteQueuePreviousScope;
            SpriteQueuePreviousScope = RenderScope::None;
            CurrentSpriteQueueNode = nullptr;
            CurrentSpriteQueueProducer = ProducerToken::None;
            CurrentQueueProjectedMarker = {};
            CurrentQueueExactScope = RenderScope::None;

            // Do NOT clear unvisited tags here: the original 0x42D710
            // may execute another priority range before this frame's
            // Present. Consumed nodes already remove their own tags.
            // The next queue pass takes a fresh serial cutoff; only the
            // explicit frame fence retires still-unvisited old tags.
            {
                std::lock_guard<std::mutex> lock(SpriteNodeSemanticMutex);
                SpriteNodeSemanticActiveQueueCutoff = 0;
            }
            SpriteQueueSemanticCutoff = 0;
        }
    }


    // Explicit game-frame boundary: Present ends ALL original partial/full
    // queue passes, while Reset/device loss invalidates existing node
    // storage. Never use a prior queue epilogue as this fence.
    // Producers for the next frame may publish concurrently; the first
    // queue walk's serial cutoff protects those newer generations.
    inline void EndSpriteQueueFrame(bool deviceReset = false) noexcept
    {
        if (!deviceReset && SpriteQueueDepth != 0)
            return; // no mid-walk deletion
        std::lock_guard<std::mutex> lock(SpriteNodeSemanticMutex);
        const std::uint64_t cutoff = deviceReset
            ? SpriteNodeSemanticNextSerial.load(std::memory_order_acquire) - 1
            : SpriteNodeSemanticFrameExpireCutoff;
        if (cutoff == 0)
            return;
        std::size_t write = 0;
        for (std::size_t read = 0; read < SpriteNodeSemanticCount; ++read)
        {
            const auto& tag = SpriteNodeSemanticTags[read];
            if (tag.serial != 0 && tag.serial <= cutoff)
            {
                SpriteNodeSemanticForgetHint(tag.node);
                SpriteNodeSemanticStaleCleared.fetch_add(
                    1, std::memory_order_relaxed);
                continue;
            }
            if (write != read)
                SpriteNodeSemanticTags[write] = tag;
            ++write;
        }
        while (SpriteNodeSemanticCount > write)
            SpriteNodeSemanticTags[--SpriteNodeSemanticCount] = {};
        SpriteNodeSemanticPublishedCount.store(
            SpriteNodeSemanticCount, std::memory_order_release);
        SpriteNodeSemanticFrameExpireCutoff = 0;
        // The normal Present is outside the queue walk. On device Reset
        // there may be a stale writer/reader, so clear the shared cutoff.
        if (deviceReset)
            SpriteNodeSemanticActiveQueueCutoff = 0;
    }

}