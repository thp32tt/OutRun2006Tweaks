#include "hook_mgr.hpp"
#include "plugin.hpp"
#include "game_addrs.hpp"
#include "vr/game/render_semantics.hpp"
#include "ko_dnf_call.hpp"
#include "vr/game/hud_command_batch.hpp"
#include "vr/game/goal_result_parent_provenance.hpp"
#include "vr/game/sprite_queue_tail_proof.hpp"
#include "vr/d3d9/pause_menu_eye_affine.hpp"
#include "vr/game/stage_extension_source_admission.hpp"
#include "vr/game/goal_progress_source_admission.hpp"
#include "vr/game/rank_marker_fraction.hpp"
#include "vr/hud_semantics.hpp"
#include "vr/ui/ui_side_spacing.hpp"
#include "vr/ui/menu_quad_transform.hpp"
#include "vr/ui/vr_logical_coordinate_space.hpp"
#include "vr/ui/menu_matrix_provenance.hpp"
#include "vr/ui/multi_sprite_contain_scale.hpp"
#include "vr/ui/frontend_affine_contain.hpp"
#include "vr/d3d9/reset_trace.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <optional>

namespace OutRunVRD3D9ExUpgrade
{
    bool GetPhysicalTargetExtent(
        std::uint32_t& width, std::uint32_t& height) noexcept;
}

namespace Settings
{
	extern Setting<bool> VREnabled;
    extern Setting<bool> VRTelemetry;
    extern Setting<bool> VRRankDx11ProducerReference;
    extern Setting<bool> VRRivalDx11NativeRoute;
    extern Setting<bool> VRRankDesktopLift;
    extern Setting<bool> VRHud1080pReference;
	Setting<int> UIScalingMode{ "Graphics", "UIScalingMode", 1,
		"Adjusts the UI scaling applied by the game.",
		{ "Vanilla, stretches to screen ratio", "Scaled UI, no stretching (Outrun Online Arcade)",
		  "Centered 4:3 UI" } };
	Setting<int> UILetterboxing{ "Graphics", "UILetterboxing", 1,
		"Adds 4:3 letterboxing to game menus, to address graphical issues outside of the menus 4:3 display. "
		"Only used when UIScalingMode isn't set to Vanilla.",
		{ "Disable all letterboxing", "Letterbox menus only, disabled when in-game",
		  "Always letterbox (only use with Centered 4:3 UI)" } };
}

enum class ScalingMode
{
	Vanilla,
	OnlineArcade,
	KeepCentered,
	Other
};

#define SCREEN_ONE_THIRD 213
#define SCREEN_TWO_THIRD 426

namespace
{
    bool VrFrontEndPhysicalCanvasState() noexcept
    {
        if (!Game::current_mode)
            return false;
        switch (*Game::current_mode)
        {
        case GameState::STATE_TITLE:
        case GameState::STATE_MENU:
        case GameState::STATE_SELECTOR:
        case GameState::STATE_SELEXIT:
        case GameState::STATE_SELRESET:
        // Quest 2026-11-01 23:17 runtime: STATE_START keeps the authored
        // 1920x1080 loading raster while the physical D3D9Ex target is
        // 2496x2688. Map the 2D loading owner once to the physical target so
        // the later aspect-preserving 2560x1440 PC mirror cancels that
        // anisotropic target map and preserves square UI pixels.
        case GameState::STATE_START:
        case GameState::STATE_RESTART:
        case GameState::STATE_CONTINUE:
        case GameState::STATE_GAMEOVER:
        case GameState::STATE_GAMEEXIT:
        case GameState::STATE_GAMERESET:
        case GameState::STATE_SUMOGAMERESET:
        // Quest runtime 2026-11-01: the real Sumo front-end keeps
        // current_mode at 0x20 while drawing the title/main menu/selector.
        // Without this owner the finished 1920x1080 UI matrix remains in the
        // upper-left of the 2496x2688 XR target.
        case GameState::STATE_SUMO_FE:
        case GameState::STATE_OUTRUNMILES:
        case GameState::STATE_TRYAGAIN:
            return true;
        default:
            return false;
        }
    }

    static_assert(static_cast<int>(GameState::STATE_START) == 0x0D,
        "Quest loading owner must remain STATE_START");
    static_assert(static_cast<int>(GameState::STATE_SUMO_FE) == 0x20,
        "Quest runtime front-end owner must remain the Sumo FE state");
    static_assert(static_cast<int>(GameState::STATE_GAME) == 0x10,
        "Gameplay state must remain distinct from the front-end physical canvas");

    // The game owns 2D source coordinates while the OpenXR D3D9Ex target owns
    // the physical raster.  Quest 2026-11-02 runtime proved that keeping
    // STATE_SUMO_FE out of this map leaves its 1920x1080 selector UI in the
    // upper-left of the 2496x2688 target while the 3D Ferrari is already
    // physical.  The host no longer crops SUMO to the logical corner; it keeps
    // the complete mixed 2D+3D mirror.  Therefore every proven front-end owner,
    // including SUMO, must receive this final logical->physical map exactly
    // once. D3DX/custom-quad duplicate application remains blocked by the
    // exact ContainedMatrices provenance ledger.
    bool VrFrontEndNeedsPhysicalTargetMap() noexcept
    {
        if (!Game::current_mode)
            return false;
        return VrFrontEndPhysicalCanvasState();
    }

    bool ResolveVrFrontEndVirtualCanvasScale(
        bool exactFrontEnd, bool containedMode,
        float& scaleX, float& scaleY,
        std::uint32_t* physicalWidth = nullptr,
        std::uint32_t* physicalHeight = nullptr) noexcept
    {
        scaleX = 1.0f;
        scaleY = 1.0f;
        if (!exactFrontEnd || !containedMode ||
            !Settings::VREnabled || !Settings::VRHud1080pReference ||
            !Game::screen_resolution)
            return false;

        const float logicalWidth = Game::screen_resolution->x;
        const float logicalHeight = Game::screen_resolution->y;
        if (!std::isfinite(logicalWidth) ||
            !std::isfinite(logicalHeight) ||
            logicalWidth < 640.0f || logicalHeight < 480.0f)
            return false;

        std::uint32_t width = 0, height = 0;
        if (!OutRunVRD3D9ExUpgrade::GetPhysicalTargetExtent(
                width, height))
            return false;

        scaleX = static_cast<float>(width) / logicalWidth;
        scaleY = static_cast<float>(height) / logicalHeight;
        if (!std::isfinite(scaleX) || !std::isfinite(scaleY) ||
            scaleX <= 0.0f || scaleY <= 0.0f ||
            scaleX > 8.0f || scaleY > 8.0f)
        {
            scaleX = scaleY = 1.0f;
            return false;
        }
        if (physicalWidth) *physicalWidth = width;
        if (physicalHeight) *physicalHeight = height;
        return true;
    }

    bool MapVrFrontEndMatrixToPhysical(
        D3DMATRIX* matrix, bool exactFrontEnd,
        bool containedMode) noexcept
    {
        if (!matrix)
            return false;
        float scaleX = 1.0f, scaleY = 1.0f;
        std::uint32_t physicalWidth = 0, physicalHeight = 0;
        if (!ResolveVrFrontEndVirtualCanvasScale(
                exactFrontEnd, containedMode, scaleX, scaleY,
                &physicalWidth, &physicalHeight))
            return false;

        D3DMATRIX mapped = *matrix;
        // D3DXVec4Transform is row-vector style: output X is column 1 and
        // output Y is column 2. Scale those two output columns only; Z/W and
        // the 3D render target remain untouched.
        mapped._11 *= scaleX; mapped._21 *= scaleX;
        mapped._31 *= scaleX; mapped._41 *= scaleX;
        mapped._12 *= scaleY; mapped._22 *= scaleY;
        mapped._32 *= scaleY; mapped._42 *= scaleY;

        const float* values =
            reinterpret_cast<const float*>(&mapped);
        for (std::size_t i = 0; i < 16; ++i)
            if (!std::isfinite(values[i]))
                return false;
        *matrix = mapped;

        if (Settings::VRTelemetry)
        {
            static std::atomic<std::uint64_t> hits{0};
            const auto hit = hits.fetch_add(
                1, std::memory_order_relaxed) + 1;
            if (hit <= 64 || (hit & (hit - 1)) == 0)
                spdlog::info(
                    "VR TRACE FRONTEND VIRTUAL CANVAS: hit={} "
                    "logical={:.9g}x{:.9g} physical={}x{} scale={:.9g},{:.9g} "
                    "matrixTx={:.9g} matrixTy={:.9g}",
                    hit, Game::screen_resolution->x,
                    Game::screen_resolution->y,
                    physicalWidth, physicalHeight,
                    scaleX, scaleY, matrix->_41, matrix->_42);
        }
        return true;
    }

    // REA original EXE: 0x498958 JNZ -> 0x498A18. An E9 midhook at
    // 0x498A15 (immediate post-CALL) overwrites 0x498A18, reproducing
    // the same branch-into-detour failure as the retired GOAL text hooks.
    // After 0x498A15 ADD ESP, 0x40, both fallthrough and original jump
    // meet at the instruction boundary 0x498A18. A jump that skipped the
    // E8 did not enter the producer, so StageExtensionLeave is a no-op.
    constexpr int StageExtensionLeaveHookRva(int callRva) noexcept
    {
        return callRva == 0x98A10 ? 0x98A18 : callRva + 5;
    }
    static_assert(StageExtensionLeaveHookRva(0x98A10) == 0x98A18);
    static_assert(StageExtensionLeaveHookRva(0x9898E) == 0x98993);
    static_assert(StageExtensionLeaveHookRva(0x98A36) == 0x98A3B);
    // Original E8 at 0x98AC6 belongs to mode=2's 0x2C006C animation,
    // not the mode=1/9 +TIME or mode=0/7/8 +TIME banners.

    constexpr float CenterMultiSpriteAxis(
    	float pixel, float axisScale, float containScale,
    	float screenExtent, float originalExtent) noexcept
    {
    	return (pixel / axisScale) * containScale +
    		(screenExtent - originalExtent * containScale) * 0.5f;
    }

    // Deterministic Win32 compile-time coordinate regressions: native 4:3,
    // 16:9, 21:9 and portrait XR (including top/bottom Y letterbox).
    static_assert(CenterMultiSpriteAxis(640.0f, 2.0f, 2.0f, 1280.0f, 640.0f) == 640.0f);
    static_assert(CenterMultiSpriteAxis(960.0f, 3.0f, 2.25f, 1920.0f, 640.0f) == 960.0f);
    static_assert(CenterMultiSpriteAxis(1280.0f, 4.0f, 2.25f, 2560.0f, 640.0f) == 1280.0f);
    static_assert(CenterMultiSpriteAxis(0.0f, 2.5f, 1.25f, 1200.0f, 480.0f) == 300.0f);
    static_assert(CenterMultiSpriteAxis(1200.0f, 2.5f, 1.25f, 1200.0f, 480.0f) == 900.0f);


    // A rotation-only D3DXMatrixTransformation2D call can legitimately omit
    // both optional scale/translation vectors. The old (scale || translate)
    // prerequisite skipped whole-matrix containment for such menu/car-select
    // sprites and left the already rotated art anisotropically stretched.
    // Keep identity/unsupported states, gameplay HUD and F11 unchanged.
    constexpr bool NeedsFrontEndAffineContain(
        bool exactFrontEnd, bool containedMode,
        bool hasScale, bool hasTranslation, bool hasScaleCenter,
        bool hasRotationCenter, float scaleRotation, float rotation) noexcept
    {
        return exactFrontEnd && containedMode &&
            (hasScale || hasTranslation || rotation != 0.0f) &&
            (hasScaleCenter || hasRotationCenter ||
             scaleRotation != 0.0f || rotation != 0.0f);
    }

    static_assert(NeedsFrontEndAffineContain(
        true, true, false, false, false, false, 0, 1.5707963f),
        "Rotation-only title sprites must use full affine containment");
    static_assert(NeedsFrontEndAffineContain(
        true, true, false, false, false, true, 0, 0.35f),
        "Pivoted rotation-only vehicle sprites must retain source aspect");
    static_assert(NeedsFrontEndAffineContain(
        true, true, true, false, true, false, 0, 0),
        "Pivoted scale-only sprites must retain source aspect");
    static_assert(NeedsFrontEndAffineContain(
        true, true, false, true, false, true, 0, 0),
        "Translation with an authored pivot retains the old transform path");
    static_assert(!NeedsFrontEndAffineContain(
        true, true, false, false, true, true, 0, 0),
        "Unused centres alone cannot justify rewriting an identity matrix");
    static_assert(!NeedsFrontEndAffineContain(
        true, true, false, false, true, false, 0.75f, 0),
        "Scale rotation without a scale vector is not an authored transform");
    static_assert(!NeedsFrontEndAffineContain(
        false, true, false, false, false, false, 0, 1),
        "Never transform gameplay HUD/GOAL/+TIME through the front end");
    static_assert(!NeedsFrontEndAffineContain(
        true, false, false, false, false, false, 0, 1),
        "Vanilla must preserve the original menu matrix");

    // A full scale+translation pair is still a MENU-owned D3DX sprite
    // transform, not permission to contain HUD, stage timers or GOAL.
    // The exact menu/pivot/partial paths share their game-state snapshot.
    constexpr bool CanContainOriginalFullFrontEndVector(
        bool exactFrontEnd, bool containedMode,
        bool hasScale, bool hasTranslation) noexcept
    {
        return exactFrontEnd && containedMode &&
            hasScale && hasTranslation;
    }
    static_assert(CanContainOriginalFullFrontEndVector(true, true, true, true),
        "Complete original title/menu transforms remain contained");
    static_assert(!CanContainOriginalFullFrontEndVector(false, true, true, true),
        "Race HUD, GOAL and +TIME must never borrow menu containment");
    static_assert(!CanContainOriginalFullFrontEndVector(true, false, true, true),
        "Vanilla/rollback original D3DX transforms are not intercepted");
    static_assert(!CanContainOriginalFullFrontEndVector(true, true, false, true));
    static_assert(!CanContainOriginalFullFrontEndVector(true, true, true, false));

    // The six +TIME caller tails are snapshots, not owned queue pointers.
    // Validate both boundaries against the live chain before dereferencing
    // any old tail (which may have been freed by a nested queue rebuild).
    template<class Node>
    constexpr Node* StageFirstAppendedNode(
        Node* root, Node* oldTail, Node* newTail, unsigned bound) noexcept
    {
        // All exact GOAL/rank/+TIME owners share the SAME production queue
        // reachability proof, including the stack-proven B9200 glyph family.
        return OutRunVR::SpriteQueue::FirstVerifiedAppendedNode(
            root, oldTail, newTail, bound);
    }

    struct StageTailFixture { StageTailFixture* next_0 = nullptr; };
    constexpr bool TestStageFirstAppendedNode() noexcept
    {
        StageTailFixture root{}, first{}, old{}, newest{}, stale{};
        root.next_0 = &first;
        first.next_0 = &old;
        old.next_0 = &newest;
        return StageFirstAppendedNode(&root, &old, &newest, 4) == &newest &&
            StageFirstAppendedNode<StageTailFixture>(
                &root, &root, &newest, 4) == &first &&
            StageFirstAppendedNode<StageTailFixture>(
                &root, nullptr, &newest, 4) == nullptr &&
            StageFirstAppendedNode(&root, &stale, &newest, 4) == nullptr &&
            StageFirstAppendedNode(&root, &old, &old, 4) == nullptr &&
            StageFirstAppendedNode(&root, &old, &newest, 2) == nullptr &&
            StageFirstAppendedNode(&root, &old, &newest, 3) == &newest;
    }
    static_assert(TestStageFirstAppendedNode(),
        "+TIME must not read or relabel a stale source queue tail");

    // Queue-root identity is not implied by a reachable old tail: a producer
    // may rebuild the priority list and reattach that very same tail.
    constexpr bool TestStageExtensionStableRoot() noexcept
    {
        using OutRunVR::SpriteQueue::FirstVerifiedAppendedNodeOnStableRoot;
        StageTailFixture original{}, replacement{}, old{}, first{}, last{};
        original.next_0 = &old;
        old.next_0 = &first;
        first.next_0 = &last;
        if (FirstVerifiedAppendedNodeOnStableRoot(
                &original, &original, &old, &last, 4) != &first)
            return false;
        replacement.next_0 = &old; // reattached old pointer, new root
        if (StageFirstAppendedNode(&replacement, &old, &last, 4) != &first ||
            FirstVerifiedAppendedNodeOnStableRoot(
                &original, &replacement, &old, &last, 4))
            return false;
        return FirstVerifiedAppendedNodeOnStableRoot(
                   &original, &original, &original, &last, 4) == &old &&
               !FirstVerifiedAppendedNodeOnStableRoot(
                   static_cast<StageTailFixture*>(nullptr), &original,
                   static_cast<StageTailFixture*>(nullptr), &last, 4);
    }
    static_assert(TestStageExtensionStableRoot(),
        "+TIME must reject a rebuilt foreign priority root even on tail reuse");

    // Multi-child rank and GOAL producers can append several queue nodes.
    // Retain both live siblings without consulting a detached old tail.
    constexpr bool TestExactRankGoalSiblingTailProof() noexcept
    {
        StageTailFixture root{}, old{}, first{}, second{}, stale{};
        root.next_0 = &old;
        old.next_0 = &first;
        first.next_0 = &second;
        if (StageFirstAppendedNode(&root, &old, &second, 4) != &first ||
            StageFirstAppendedNode(&root, &stale, &second, 4))
            return false;
        // A nested producer replaced the original priority-list chain.
        root.next_0 = &first;
        return StageFirstAppendedNode(&root, &old, &second, 3) == nullptr &&
            StageFirstAppendedNode<StageTailFixture>(
                &root, &root, &second, 3) == &first &&
            StageFirstAppendedNode<StageTailFixture>(
                &root, nullptr, &second, 3) == nullptr;
    }
    static_assert(TestExactRankGoalSiblingTailProof(),
        "Exact GOAL/rank producers must not tag a rebuilt foreign queue");

    // Compose the matrix AFTER D3DX applies scaling/rotation pivots.
    // Changing only pScaling/pTranslation uses a different pivot basis and
    // distorts rotated menu art at portrait and ultrawide aspect ratios.
    struct UiMatrix2DRows { float m11, m12, m21, m22, tx, ty; };
    constexpr UiMatrix2DRows ContainUiMatrixRows(
        UiMatrix2DRows m, float sx, float sy,
        float shiftX, float shiftY) noexcept
    {
        return {m.m11 * sx, m.m12 * sy,
            m.m21 * sx, m.m22 * sy,
            m.tx * sx + shiftX, m.ty * sy + shiftY};
    }
    // Rotation, translation and native 4:3 identity: actual source-header
    // compile-time regressions, not telemetry or a string-only verifier.
    static_assert(ContainUiMatrixRows(
        {0, 4, -4, 0, 48, 80}, 1, 0.5f, 0, 120).m12 == 2);
    static_assert(ContainUiMatrixRows(
        {0, 4, -4, 0, 48, 80}, 1, 0.5f, 0, 120).m21 == -4);
    static_assert(ContainUiMatrixRows(
        {0, 4, -4, 0, 48, 80}, 1, 0.5f, 0, 120).ty == 160);
    static_assert(ContainUiMatrixRows(
        {2, 0, 0, 2, 16, 20}, 1, 1, 0, 0).tx == 16);

}

// The exact D3DX sprite hook is declared below the original +TIME source.
// Split any proven previous batch BEFORE the original direct glyph obtains
// ScreenHud ownership, not after its Draw may have submitted old triangles.
static void FlushD3DXBeforeDirectStageSource() noexcept;
static void FlushD3DXAtDirectStageSourceExit() noexcept;
static void RevokeD3DXDirectStageTicket(std::uint64_t ticket) noexcept;
static thread_local std::uint64_t StageTimeTicketSerial = 0;
static thread_local std::uint64_t StageTimeLiveTicket = 0;
// Shared source-entry cursor used by both UIScaling producer bracketing and
// the later native D3DX Draw receipt. It must live at translation-unit scope:
// the D3DX isolation hook is a separate class from UIScaling.
static thread_local std::uint64_t StageExtensionEntrySerial = 0;
// Diagnostic source-family cursors are shared with the separate D3DX isolation
// hook class. They never grant render ownership.
static thread_local bool StageExtensionLiveNaviSource = false;
static thread_local std::uintptr_t ResultProgressFullParentCallRva = 0;
static thread_local OutRunVR::StageExtension::SourceAdmission StageTimeLiveAdmission{};
static void FlushD3DXBeforeDirectGoalSource() noexcept;
static void FlushD3DXAtDirectGoalSourceExit() noexcept;

static bool GoalResultPresentationState() noexcept
{
    if (!Game::current_mode)
        return false;
    const auto state = *Game::current_mode;
    // Real Quest traces proved the result animation can still draw through
    // STATE_TIMEUP before the final RESULT state. Every B9200 ownership layer
    // must use the same lifetime as the 0-99/full-result and GOAL-time owners.
    return state == GameState::STATE_GOAL ||
        state == GameState::STATE_TIMEUP ||
        state == GameState::STATE_RESULT;
}

// Preserve the 21 canonical B9200 E8 CALLs: prior +5 return-site
// trampolines corrupted legal branch targets. The glyph producer and direct
// D3DX GPU sink share stack-only exact parent proof instead.
static bool OriginalB9200GoalStackActive() noexcept
{
    if (!Settings::VREnabled || !GoalResultPresentationState())
        return false;
    void* frames[24]{};
    const USHORT count = RtlCaptureStackBackTrace(
        0, static_cast<ULONG>(std::size(frames)), frames, nullptr);
    const auto base = reinterpret_cast<std::uintptr_t>(Module::exe_ptr(0));
    for (USHORT i = 0; i < count; ++i)
        if (OutRunVR::GoalResult::IsOriginalB9200ParentReturn(
                base, reinterpret_cast<std::uintptr_t>(frames[i])))
            return true;
    return false;
}

class UIScaling : public Hook
{
	const static int D3DXMatrixTransformation2D_Addr = 0x39400;
	const static int draw_sprite_custom_matrix_mid_Addr = 0x2A556;
	const static int Calc3D2D_Addr = 0x49940;

	const static int NaviPub_Disp_SpriteScaleEnable_Addr = 0xBEB31;
	const static int NaviPub_Disp_SpriteScaleEnable2_Addr = 0xBEDBE;
	const static int NaviPub_Disp_SpriteScaleDisable_Addr = 0xBEDE0;
	const static int NaviPub_Disp_SpriteScaleDisable2_Addr = 0xBEE21;
	const static int drawFootage_caller_Addr = 0x293F3;
	const static int draw_sprite_custom_matrix_multi__case2_Addr = 0x2B1E2;
	const static int draw_sprite_custom_matrix_multi__case3_Addr = 0x2B53E;
	const static int draw_sprite_custom_matrix_multi__case4_Addr = 0x2BB2F;

	// sub_4BAD20 draws the 1st/2nd/3rd position markers above rival cars. It
	// projects the car position to screen, then rounds it down to a whole pixel
	// of the game's 640x480 coordinate space. That space is stretched to fill
	// the display, so a single pixel of it spans several real ones and the
	// marker visibly steps as it moves.
	//
	// RankMarker_Truncate is the address just past both cvttss2si, where the
	// values from before the rounding are still on the stack at these offsets.
	const static int RankMarker_Truncate = 0xBB046;
	const static int RankMarker_StackX = 0x40;
	const static int RankMarker_StackY = 0x44;

	// Addresses of the draw calls sub_4BAD20 makes. sprani_play_ae_auth_alpha
	// and put_clip_sprite are both used throughout the game, so each call site
	// is redirected on its own rather than hooking either function.
	static constexpr int RankMarker_SpraniCalls[] = { 0xBB0FB, 0xBB133, 0xBB16C, 0xBB1A5 };
	static constexpr int RankMarker_ClipSpriteCalls[] = { 0xBB21F, 0xBB241, 0xBB271, 0xBB2BC, 0xBB2D0 };
	static constexpr int OptionArrow_ClipSpriteCalls[] = {
		0xE358B, 0xE35A3, 0xE35CC, 0xE35F7,
		0xE481B, 0xE4833, 0xE485C, 0xE4887,
		0xEC24C, 0xEC277, 0xED4D4, 0xED7A3
	};
	static constexpr int ExactScreenHud_ClipSpriteCalls[] = {
		// Existing R65-R74/R73-era menu/result/control bridges.
		0x460F1, 0x463D6, 0x46410, 0x97BB7, 0x97DA7,
		// Canonical EXE direct calls proven SCREEN_HUD by the static HUD map.
		0xBDB0E, 0xBDB2D, 0xBDB4C, 0xBDB8E,
		0xBE311, 0xBE343, 0xBE3E3, 0xBE424, 0xBE45D
	};
	static constexpr int ExactScreenHudRight_ClipSpriteCalls[] = {
		// DispRank.
		0xB9F3A, 0xB9F5E, 0xB9F81, 0xB9FD0,
		0xB9FFC, 0xBA01E, 0xBA035, 0xBA052,
		// C2C warnings / slipstream.
		0xBD32E, 0xBD397, 0xBD414, 0xBD472,
		// TimeAttack/result records: preserve the original right-side spacing.
		0xBE5CD, 0xBE603, 0xBE633, 0xBE66D, 0xBE690,
		0xBE6B5, 0xBE6D5, 0xBE7E8, 0xBE802, 0xBE81C,
		0xBE8D8, 0xBE915, 0xBE94A, 0xBE97A, 0xBE9A3
	};
	static constexpr int ExactScreenHudLeft_ClipSpriteCalls[] = {
		// REV/gear calls proven by the canonical EXE HUD map.
		0xB9096, 0xB90B3
	};
	// Canonical NaviPub calls into sub_4BAD20 are screen HUD, even though the
	// same subroutine is also used for vehicle-attached world rank markers.
	static constexpr int RankMarkerSubScreenHudCalls[] = {
		0xBEB98, 0xBED83, 0xBED9E, 0xBEDAE
	};
	inline static thread_local unsigned RankMarkerSubScreenHudDepth = 0;
	// Restored R70 exact producer bridge. The historic BA9D0 text function
	// queues both a direct clip and sprani child at canonical E8 sites. User
	// 5868 runtime hudtrace saw 255 unknown BA... sprani rows. Only explicitly
	// ScreenHud-classified parents may tag these child sprites as ScreenHud.
	static inline SafetyHookInline OutRunHudTextProducerHook{};
	inline static thread_local bool OutRunHudTextScreenHud = false;
	// Only exact driving peripheral producers may opt in to VR edge layout.
	// Keep GOAL/+TIME, C2C controls, speech, and unknown text on old HUD paths.
	inline static thread_local bool OutRunHudPeripheralText = false;
	static constexpr int OutRunHudTextProducerRva = 0xBA9D0;
	static constexpr int OutRunHudTextClipCallRva = 0xBAAA0;
	static constexpr int OutRunHudTextSpraniCallRva = 0xBAAEA;
	static constexpr int RivalMarker_SpraniCall = 0xBB796;
	static constexpr int TextGlyph_PutSpriteCalls[] = { 0x2C808, 0x2C9DB };
	// Canonical EXE Inspector verified first DispRank kind-1 CALL E8->0x29530.
	// This producer is separate from the eight following kind-0 clip sprites.
	static constexpr int DispRankFirstSpraniCall = 0xB9DA6;
	// The original result screen emits a progress/percentage sprite through
	// two separate calls to 0x2D200. Both had their own exact ownership in
	// the historically validated R74 producer map (canonical EXE SHA pinned).
	// Original R71 3 E8 edges all CALL Sumo_Printf 0x2CDD0; glyph/mask
	// siblings may be queued across priorities without lower glyph tags.
	static constexpr int OutRunStagePrintfCalls[] = {
		0x975EE, 0x97727, 0x977FB
	};
	// Canonical EXE original 0x97xxx source disassembly identified
    // 21 distinct E8 direct calls to sub_4B9200. The 93% GOAL screenshot
    // displays oversized result digits while the separate progress-bar E8
    // calls remain 0x97BE4/0x97DEC -> 0x2D200. Restore the MISSING exact
    // sibling HUD owner at source, never by promoting all generic 2D draws.
    // This group is wholly inside the original 0x97000..0x98000 result
    // presentation code, not world decals or the final static GOAL helpers.
    // 2026-10-29 correction: the 0x989xx group below belongs to the
    // 0x498670 GOAL result time/score panel.  It remains temporarily wired
    // to the historical owner to avoid a GOAL regression before HMD retest.
    // True live checkpoint +TIME is separately bracketed at BD217/BD221.
    static constexpr int StageExtensionSpraniCalls[] = {
        0x9898E, 0x98A36
    };
    static_assert(std::size(StageExtensionSpraniCalls) == 2);
    // Full original 0x98000 disassembly (SHA-pinned), beyond the sprani:
    // the FIRST original time-extension path calls 0x4973C0 twice and
    // 0x4974E0 once at these precise E8 parents. These are reused text/
    // number print helpers, not the sprani animation itself. If unowned,
    // they can render +TIME as generic head-locked overlay even while
    // the two +TIME sprite decorations above are correct.
    static constexpr int StageExtensionPrintCalls[] = {
        0x989AD, 0x98A10, 0x98A89
    };
    // Canonical 2026-10-29 EXE proof: 4BD0A0 first checks 8446E8 > 0.
    // Its variant 0/1 live checkpoint popup then executes the exact
    // E8 at EXE+0xBD217 -> 0x4B9320.  EXE+0xBD21C is a shared branch
    // target, so never place a CALL+5 leave hook there.  The common
    // function exit is the isolated RET at EXE+0xBD221.
    static constexpr int LiveStageExtensionCallRva = 0xBD217;
    static constexpr int LiveStageExtensionLeaveRva = 0xBD221;
    static constexpr int ResultTextB9200Calls[] = {
        0x973AF, 0x97422, 0x974D0, 0x97544,
        0x97664, 0x97675, 0x9769E, 0x976B2, 0x976F4,
        0x9784F, 0x9787D, 0x9788E, 0x978B4, 0x978C8, 0x978EC,
        0x97C31, 0x97C57, 0x97E47, 0x97E6D,
        0x98D37, 0xBE009
    };
    // Two user minidumps (23:33:04 and 23:35:50 KST, exact test SHA
    // 9e393cfd) both faulted with 0xC0000096 at EXE+0x97C5F.
    // The installed SafetyHookMid at 0x97C57 + 5 = 0x97C5C overwrote
    // bytes 0x97C5C..0x97C60 with E9 rel32, and 0x97C5F lies INSIDE
    // that jump displacement. The original result branch can arrive at
    // 0x97C5F, so this is not a safe midhook placement. Keep the
    // original 0x97C57 E8 CALL completely unmodified until a verified
    // CALL-ABI wrapper can replace this parent without a post-CALL detour.
    // All twenty-one result text E8 parents must remain untouched until a
    // verified ABI-safe wrapper exists: minidumps EIP 0x97C5F / 0x97E75.
    static constexpr int ResultTextUnsafeReturnRva = 0x97C57;

    // 2026-10-23: r4dius/outrun2-decomp independently reconstructs
    // sub_4B9200 as text_4b9200(text, x, y, step): it emits the result
    // string one glyph at a time.  The old parent CALL+5 midhooks crashed
    // because legal branches can land inside those five-byte detours.
    // Hook the FUNCTION ENTRY instead.  SafetyHook's inline trampoline
    // preserves the original E8 return address, so only the 21 canonical
    // GOAL callers are promoted to ScreenHud; +TIME's 4973C0/4974E0
    // callers and every unrelated text user pass through unchanged.
    static inline SafetyHookInline ResultTextB9200InlineHook{};
    static void __cdecl ResultTextB9200_dest(
        const char* text, std::uint32_t x,
        std::uint32_t y, std::uint32_t step)
    {
        const auto base =
            reinterpret_cast<std::uintptr_t>(Module::exe_ptr(0));
        const auto caller =
            reinterpret_cast<std::uintptr_t>(_ReturnAddress());
        const auto resetTrace = OutRunVR::D3D9ResetTrace::Read();
        const bool exactGoalParent =
            Settings::VREnabled &&
            ResultPresentationState() &&
            !OutRunVR::GameSemantic::QueueRenderActive() &&
            OutRunVR::GoalResult::IsOriginalB9200ParentReturn(
                base, caller);

        if (exactGoalParent && Settings::VRTelemetry)
        {
            LARGE_INTEGER qpc{};
            QueryPerformanceCounter(&qpc);
            spdlog::info(
                "VR TRACE GOAL TEXT FULL: qpc={} callerRva=0x{:X} x={} y={} "
                "step={} text={}",
                qpc.QuadPart, caller - base, x, y, step,
                text ? text : "<null>");
        }

        if (!exactGoalParent)
        {
            ResultTextB9200InlineHook.call<void>(text, x, y, step);
            return;
        }

        const OutRunVR::GoalProgress::SourceAdmission admission{
            true, true, true,
            OutRunVR::GameSemantic::CurrentQueueNodeEpoch()
        };

        // The previous D3DX batch belongs to the previous producer. Flush it,
        // then prove this exact parent is still outside a queue and remains in
        // the GOAL/TIMEUP/RESULT presentation lifetime before assigning
        // ScreenHud ownership to the race-end result text.
        FlushD3DXBeforeDirectGoalSource();
        const bool admittedAfterDrain = admission.mayPublish(
            Settings::VREnabled,
            ResultPresentationState(),
            !OutRunVR::GameSemantic::QueueRenderActive(),
            OutRunVR::GameSemantic::CurrentQueueNodeEpoch());
        if (!admittedAfterDrain)
        {
            if (Settings::VRTelemetry)
                spdlog::info(
                    "VR TRACE GOAL TEXT ADMISSION: callerRva=0x{:X} "
                    "admittedAfterDrain=0 entryEpoch={} liveEpoch={} queueActive={} "
                    "resetEpoch={} resetFlags=0x{:X} resetSnapshotStable={} action=NATIVE_ORIGINAL_ONCE",
                    caller - base, admission.queueEpochAtEntry,
                    OutRunVR::GameSemantic::CurrentQueueNodeEpoch(),
                    OutRunVR::GameSemantic::QueueRenderActive() ? 1 : 0,
                    resetTrace.resetSerial, resetTrace.flags,
                    resetTrace.readStable ? 1 : 0);
            ResultTextB9200InlineHook.call<void>(text, x, y, step);
            return;
        }

        bool admittedAtExit = false;
        {
            OutRunVR::GameSemantic::ScopedExactProducerSemantic owner(
                OutRunVR::GameSemantic::RenderScope::ScreenHud,
                nullptr, true,
                OutRunVR::GameSemantic::ProducerToken::ResultTextB9200);
            ResultTextB9200InlineHook.call<void>(text, x, y, step);
            admittedAtExit = admission.mayPublish(
                Settings::VREnabled,
                ResultPresentationState(),
                !OutRunVR::GameSemantic::QueueRenderActive(),
                OutRunVR::GameSemantic::CurrentQueueNodeEpoch());
            if (admittedAtExit)
                FlushD3DXAtDirectGoalSourceExit();
        }

        if (Settings::VRTelemetry)
        {
            static thread_local std::uint64_t hits = 0;
            const auto n = ++hits;
            if (n <= 8 || (n & (n - 1)) == 0)
                spdlog::info(
                    "VR P0 GOAL B9200 ENTRY: exactParent=1 calls={} "
                    "callerRva=0x{:X} scope={} admittedAfterDrain=1 "
                    "admittedAtExit={} entryEpoch={} exitEpoch={} "
                    "resetEpoch={} resetQpc={} resetFlags=0x{:X} resetSnapshotStable={} "
                    "contract=GOAL_DRAIN_REVALIDATE_V1",
                    n, caller - base,
                    admittedAtExit ? "SCREEN_HUD" : "NATIVE_FALLBACK",
                    admittedAtExit ? 1 : 0,
                    admission.queueEpochAtEntry,
                    OutRunVR::GameSemantic::CurrentQueueNodeEpoch(),
                    resetTrace.resetSerial, resetTrace.qpc, resetTrace.flags,
                    resetTrace.readStable ? 1 : 0);
        }
    }

    // REA-proven original graph parents: background + progress fill + glyphs.
    // The existing inner 0x2D200 hooks cover only the two fill calls.
    static constexpr int ResultProgressFullParentCallA = 0x98924;
    static constexpr int ResultProgressFullParentCallB = 0x992AC;
    static constexpr int ResultProgressFullParentTarget = 0x979E0;
    static constexpr int ResultProgressCallA = 0x97BE4;
	static constexpr int ResultProgressCallB = 0x97DEC;
	// The GOAL time panel also calls two sprite-producing helpers directly.
	static constexpr int GoalTimeHelperCallA = 0xBEA5A;
	static constexpr int GoalTimeHelperCallB = 0xBEA5F;

	inline static thread_local
		OutRunVR::GameSemantic::ProjectedMarkerInfo RankMarkerProjectedInfo{};
	inline static thread_local
		OutRunVR::GameSemantic::ProjectedMarkerInfo RivalMarkerProjectedInfo{};
	// Calc3D2D is a producer-local datum, not a sticky "last car" cache.
	// Rank state belongs to exactly one sub_4BAD20 invocation; rival state
	// belongs to the next exact 0xBB796 producer and is consumed once.
	inline static thread_local unsigned RankMarkerSubActiveDepth = 0;
    // R57/R62 Quest3 known-good calls the original Calc3D2D from
    // EXE+0xBAEE2. Source 9e393cfd/b913ef69 logged rank glyphs but no
    // exact Calc3D2D event, causing world-marker projection to remain zero.
    // Bind this exact CALL edge, rather than relying on _ReturnAddress()
    // from the shared 0x49940 inline trampoline alone.
    inline static thread_local bool RankMarkerExactCalcEdge = false;
    // Exact 0xBB6F0 source CALL: preserve rival projector identity across
    // the inline trampoline (whose local return address is not 0xBB6F5).
    inline static thread_local bool RivalMarkerExactCalcEdge = false;

	// D3DXMatrixTransformation2D hook allows us to change draw_sprite_custom
	static inline SafetyHookInline D3DXMatrixTransformation2D = {};
	static int __stdcall D3DXMatrixTransformation2D_dest(D3DMATRIX* pOut, D3DXVECTOR2* pScalingCenter, float pScalingRotation,
		D3DXVECTOR2* pScaling, D3DXVECTOR2* pRotationCenter, float Rotation, D3DXVECTOR2* pTranslation)
	{
		ScalingMode mode = ScalingMode(Settings::UIScalingMode.get());
        const bool vrFrontEndProducer = VrFrontEndPhysicalCanvasState();
        const bool vrContainedMode =
            mode == ScalingMode::KeepCentered ||
            mode == ScalingMode::OnlineArcade;
        const bool vrFrontEndPartial = vrFrontEndProducer &&
            ((pScaling == nullptr) != (pTranslation == nullptr));
        const bool vrFrontEndPivot = NeedsFrontEndAffineContain(
            vrFrontEndProducer, vrContainedMode,
            pScaling != nullptr, pTranslation != nullptr,
            pScalingCenter != nullptr, pRotationCenter != nullptr,
            pScalingRotation, Rotation);
        const bool vrFrontEndNeedsModernAffine =
            vrFrontEndPartial || vrFrontEndPivot;
        // Quest3 optical regression 2026-10-19: The shared R84/R26_SAFE
        // front-end rewrite promoted title/mode ownership into permission to
        // remap partial and pivoted D3DX matrices. The original letterbox
        // background and separately queued text no longer share a coordinate
        // space. Restore the known-good 2026-10-09 full-vector-only mapping
        // while VR is enabled; do not rewrite the game's input pointers.
        // This is a bounded compatibility rollback, NOT proof of HMD PASS.
        if (Settings::VREnabled && vrContainedMode &&
            !vrFrontEndNeedsModernAffine)
        {
            D3DXVECTOR2 legacyScale{}, legacyTranslation{};
            D3DXVECTOR2* inputScale = pScaling;
            D3DXVECTOR2* inputTranslation = pTranslation;
            if (pScaling && pTranslation &&
                Game::screen_scale && Game::screen_resolution)
            {
                const float sx = Game::screen_scale->x;
                const float sy = Game::screen_scale->y;
                const float sw = Game::screen_resolution->x;
                const float ow = Game::original_resolution.x;
                if (std::isfinite(sx) && std::isfinite(sy) &&
                    sx > 1.0e-6f && sy > 1.0e-6f &&
                    std::isfinite(sw) && std::isfinite(ow) &&
                    std::isfinite(pScaling->x) &&
                    std::isfinite(pScaling->y) &&
                    std::isfinite(pTranslation->x) &&
                    std::isfinite(pTranslation->y))
                {
                    // Logical 640x480 UI -> physical source backbuffer:
                    // prefer the game's own scaling, but bound it by the
                    // selected render-target dimensions. This stays separate
                    // from the OpenXR eye projection / head pose.
                    const auto logicalViewport =
                        OutRunVR::LogicalUI::Contain(
                            sw, Game::screen_resolution->y,
                            ow, Game::original_resolution.y);
                    const float gameFactor = (std::min)(sx, sy);
                    const float factor = logicalViewport.valid
                        ? (std::min)(gameFactor, logicalViewport.scale)
                        : gameFactor;
                    legacyScale.x = (pScaling->x / sx) * factor;
                    legacyScale.y = (pScaling->y / sy) * factor;
                    legacyTranslation.x =
                        (pTranslation->x / sx) * factor +
                        (sw - ow * factor) * 0.5f;
                    legacyTranslation.y =
                        (pTranslation->y / sy) * factor;
                    // The stable 16:9 menu has no vertical offset. XR eye
                    // portrait surfaces DO: centre the same 640x480 menu
                    // without changing the game's original logical pixels.
                    if (logicalViewport.valid)
                        legacyTranslation.y += logicalViewport.y;
                    if (std::isfinite(legacyScale.x) &&
                        std::isfinite(legacyScale.y) &&
                        std::isfinite(legacyTranslation.x) &&
                        std::isfinite(legacyTranslation.y))
                    {
                        inputScale = &legacyScale;
                        inputTranslation = &legacyTranslation;
                    }
                }
            }
            // The old owned D3DX path never promoted nullable/rotation-only
            // matrices and never applied a second 4:3 optical affine.
            const int legacyResult =
                D3DXMatrixTransformation2D.stdcall<int>(
                    pOut, pScalingCenter, pScalingRotation,
                    inputScale, pRotationCenter, Rotation, inputTranslation);
            const bool physicalized =
                legacyResult && pOut &&
                MapVrFrontEndMatrixToPhysical(
                    pOut, vrFrontEndProducer &&
                        VrFrontEndNeedsPhysicalTargetMap(),
                    vrContainedMode);
            if (physicalized && Game::screen_scale &&
                Game::screen_resolution)
            {
                std::array<float, 16> fingerprint{};
                static_assert(sizeof(fingerprint) == sizeof(D3DMATRIX));
                std::memcpy(fingerprint.data(), pOut, sizeof(D3DMATRIX));
                OutRunVrMenuQuad::ContainedMatrices.Remember(
                    fingerprint, static_cast<int>(mode),
                    Game::screen_scale->x, Game::screen_scale->y,
                    Game::screen_resolution->x,
                    Game::screen_resolution->y);
            }
            return legacyResult;
        }
		// D3DX treats these input vectors as read-only. The game may reuse
		// the same source sprite matrix across menu/car-selection draws;
		// do not accumulate our aspect correction in the caller's storage.
		D3DXVECTOR2 localScaling{};
		D3DXVECTOR2 localTranslation{};
		D3DXVECTOR2* forwardedScaling = pScaling;
		D3DXVECTOR2* forwardedTranslation = pTranslation;
        bool publishedPrecontainedMenuMatrix = false;
        // Capture the original producer's game mode ONCE. The complete
        // D3DX scale+translation branch used to apply menu 4:3 containment
        // even to race HUD/GOAL/+TIME matrices; unlike its pivot/partial
        // siblings it had no title/menu/selector ownership check.
        const bool originalFrontEndProducer = VrFrontEndPhysicalCanvasState();
        const bool centredPhysicalMenuFill =
            mode == ScalingMode::KeepCentered && originalFrontEndProducer;

        // Complete 2D composition is required when the game supplies a
        // non-origin scale/rotation pivot. Only title/menu/car-selection
        // producers take this path; other visual owners remain unchanged.
        const bool frontEndPivot = NeedsFrontEndAffineContain(
            originalFrontEndProducer,
            mode == ScalingMode::KeepCentered ||
                mode == ScalingMode::OnlineArcade,
            pScaling != nullptr, pTranslation != nullptr,
            pScalingCenter != nullptr, pRotationCenter != nullptr,
            pScalingRotation, Rotation);
		// D3DX allows optional 2D scaling/translation inputs. During resolution
		// or device reset the game scale may also be invalid. Preserve input
		// values and forward the original call when reprojection is unsafe.
        if (!frontEndPivot && CanContainOriginalFullFrontEndVector(
                originalFrontEndProducer,
                mode == ScalingMode::KeepCentered ||
                    mode == ScalingMode::OnlineArcade,
                pScaling != nullptr, pTranslation != nullptr) &&
		    Game::screen_scale && Game::screen_resolution)
		{
			const float sx = Game::screen_scale->x;
			const float sy = Game::screen_scale->y;
			if (std::isfinite(sx) && std::isfinite(sy) &&
			    sx > 1.0e-6f && sy > 1.0e-6f &&
			    std::isfinite(pScaling->x) &&
			    std::isfinite(pScaling->y) &&
			    std::isfinite(pTranslation->x) &&
			    std::isfinite(pTranslation->y) &&
			    std::isfinite(Game::screen_resolution->x) &&
                std::isfinite(Game::screen_resolution->y) &&
                std::isfinite(Game::original_resolution.x) &&
                std::isfinite(Game::original_resolution.y))
			{
				const auto affine = OutRunVrUiAspect::BuildFrontEndAffineContain(
                    sx, sy, Game::screen_resolution->x,
                    Game::screen_resolution->y, Game::original_resolution.x,
                    Game::original_resolution.y, centredPhysicalMenuFill);
				const float xScale = affine.ScaleX(pScaling->x);
				const float yScale = affine.ScaleY(pScaling->y);
				const float centeredX = affine.MapX(pTranslation->x);
                const float centeredY = affine.MapY(pTranslation->y);
                // Complete the finite check before mutating any in/out argument.
				if (affine.valid && std::isfinite(xScale) && std::isfinite(yScale) &&
				    std::isfinite(centeredX) && std::isfinite(centeredY))
				{
					// Publish both derived vectors only after every component is
					// finite. The game's original vectors remain byte-for-byte stable.
					localScaling.x = xScale;
					localScaling.y = yScale;
					localTranslation.x = centeredX;
					localTranslation.y = centeredY;
					forwardedScaling = &localScaling;
					forwardedTranslation = &localTranslation;
                    publishedPrecontainedMenuMatrix = true;
				}
			}
		}


        // D3DX accepts independent nullable scale/translation vectors.
        // The full-vector path above is deliberately unchanged. In title/menu
        // and car selection, one absent vector used to bypass 4:3 containment
        // entirely: preserve the supplied input, treat the missing one as the
        // documented identity (scale=1, translation=0), then stage BOTH output
        // vectors so only these partial front-end draws gain containment.
        // Never widen this path into gameplay HUD, GOAL/+TIME, F11 or pause.
        const bool partialFrontEndMenu = originalFrontEndProducer;
        if (!frontEndPivot && partialFrontEndMenu &&
            (mode == ScalingMode::KeepCentered ||
             mode == ScalingMode::OnlineArcade) &&
            ((pScaling == nullptr) != (pTranslation == nullptr)) &&
            Game::screen_scale && Game::screen_resolution)
        {
            const float sourceSx = Game::screen_scale->x;
            const float sourceSy = Game::screen_scale->y;
            const float srcWidth = Game::original_resolution.x;
            const float srcHeight = Game::original_resolution.y;
            const float dstWidth = Game::screen_resolution->x;
            const float dstHeight = Game::screen_resolution->y;
            const float inputSx = pScaling ? pScaling->x : 1.0f;
            const float inputSy = pScaling ? pScaling->y : 1.0f;
            const float inputTx = pTranslation ? pTranslation->x : 0.0f;
            const float inputTy = pTranslation ? pTranslation->y : 0.0f;
            if (std::isfinite(sourceSx) && std::isfinite(sourceSy) &&
                sourceSx > 1.0e-6f && sourceSy > 1.0e-6f &&
                std::isfinite(srcWidth) && std::isfinite(srcHeight) &&
                srcWidth > 0.0f && srcHeight > 0.0f &&
                std::isfinite(dstWidth) && std::isfinite(dstHeight) &&
                dstWidth > 0.0f && dstHeight > 0.0f &&
                std::isfinite(inputSx) && std::isfinite(inputSy) &&
                std::isfinite(inputTx) && std::isfinite(inputTy))
            {
                const auto affine = OutRunVrUiAspect::BuildFrontEndAffineContain(
                    sourceSx, sourceSy, dstWidth, dstHeight,
                    srcWidth, srcHeight, centredPhysicalMenuFill);
                const float nextSx = affine.ScaleX(inputSx);
                const float nextSy = affine.ScaleY(inputSy);
                const float nextTx = affine.MapX(inputTx);
                const float nextTy = affine.MapY(inputTy);
                if (affine.valid && std::isfinite(nextSx) && std::isfinite(nextSy) &&
                    std::isfinite(nextTx) && std::isfinite(nextTy))
                {
                    localScaling.x = nextSx;
                    localScaling.y = nextSy;
                    localTranslation.x = nextTx;
                    localTranslation.y = nextTy;
                    forwardedScaling = (&localScaling);
                    forwardedTranslation = (&localTranslation);
                    publishedPrecontainedMenuMatrix = true;
                }
            }
        }

        const int result = D3DXMatrixTransformation2D.stdcall<int>(
            pOut, pScalingCenter, pScalingRotation,
            forwardedScaling, pRotationCenter, Rotation, forwardedTranslation);
        if (frontEndPivot && result && pOut &&
            Game::screen_scale && Game::screen_resolution)
        {
            const float sx = Game::screen_scale->x;
            const float sy = Game::screen_scale->y;
            const float width = Game::screen_resolution->x;
            const float height = Game::screen_resolution->y;
            const float sourceWidth = Game::original_resolution.x;
            const float sourceHeight = Game::original_resolution.y;
            if (std::isfinite(sx) && std::isfinite(sy) &&
                std::isfinite(width) && std::isfinite(height) &&
                std::isfinite(sourceWidth) && std::isfinite(sourceHeight) &&
                sx > 1.0e-6f && sy > 1.0e-6f &&
                width > 0.0f && height > 0.0f &&
                sourceWidth > 0.0f && sourceHeight > 0.0f)
            {
                const auto affine = OutRunVrUiAspect::BuildFrontEndAffineContain(
                    sx, sy, width, height, sourceWidth, sourceHeight,
                    centredPhysicalMenuFill);
                const float ratioX = affine.ratioX;
                const float ratioY = affine.ratioY;
                const float offsetX = affine.offsetX;
                const float offsetY = affine.offsetY;
                const UiMatrix2DRows raw{pOut->_11, pOut->_12,
                    pOut->_21, pOut->_22, pOut->_41, pOut->_42};
                const auto mapped = ContainUiMatrixRows(
                    raw, ratioX, ratioY, offsetX, offsetY);
                // Publish the entire corrected sprite matrix atomically;
                // unknown/projective or non-finite states retain the original.
                if (affine.valid && std::isfinite(mapped.m11) && std::isfinite(mapped.m12) &&
                    std::isfinite(mapped.m21) && std::isfinite(mapped.m22) &&
                    std::isfinite(mapped.tx) && std::isfinite(mapped.ty) &&
                    pOut->_44 == 1.0f && pOut->_14 == 0.0f &&
                    pOut->_24 == 0.0f)
                {
                    pOut->_11 = mapped.m11;
                    pOut->_12 = mapped.m12;
                    pOut->_21 = mapped.m21;
                    pOut->_22 = mapped.m22;
                    pOut->_41 = mapped.tx;
                    pOut->_42 = mapped.ty;
                    publishedPrecontainedMenuMatrix = true;
                }
            }
        }
        // The menu is authored in the logical game/UI canvas. Only after all
        // original 4:3/front-end containment is complete, map that finished
        // 2D matrix to the XR-sized physical D3D9Ex target. This does not
        // change world/selector-car geometry or the XR render resolution.
        if (result && pOut &&
            MapVrFrontEndMatrixToPhysical(
                pOut, originalFrontEndProducer &&
                    VrFrontEndNeedsPhysicalTargetMap(),
                mode == ScalingMode::KeepCentered ||
                    mode == ScalingMode::OnlineArcade))
            publishedPrecontainedMenuMatrix = true;

        // D3DX may have already contained this ORIGINAL front-end matrix.
        // Mark only a successful game producer result, never a generic HUD
        // quad, device-reset fallback or unproven/partial transform.
        if (result && pOut && publishedPrecontainedMenuMatrix &&
            partialFrontEndMenu && Game::screen_scale &&
            Game::screen_resolution)
        {
            std::array<float, 16> fingerprint{};
            static_assert(sizeof(fingerprint) == sizeof(D3DMATRIX));
            std::memcpy(fingerprint.data(), pOut, sizeof(D3DMATRIX));
            OutRunVrMenuQuad::ContainedMatrices.Remember(
                fingerprint, static_cast<int>(mode),
                Game::screen_scale->x, Game::screen_scale->y,
                Game::screen_resolution->x, Game::screen_resolution->y);
        }
        if (Settings::VREnabled && Settings::VRTelemetry &&
            vrFrontEndProducer && result && pOut)
        {
            static std::atomic<std::uint64_t> frontEndMatrixReceipts{0};
            const auto hit = frontEndMatrixReceipts.fetch_add(
                1, std::memory_order_relaxed) + 1;
            if (hit <= 64 || (hit & (hit - 1)) == 0)
                spdlog::info(
                    "VR TRACE MENU MATRIX FINAL: hit={} state={} mode={} "
                    "partial={} pivot={} precontained={} fill={} "
                    "screenScale={:.9g},{:.9g} screenRes={:.9g},{:.9g} "
                    "m11={:.9g} m12={:.9g} m21={:.9g} m22={:.9g} tx={:.9g} ty={:.9g} "
                    "originalGameMode={} selectorBgmKind={}",
                    hit, Game::current_mode ? static_cast<int>(*Game::current_mode) : -1,
                    static_cast<int>(mode), vrFrontEndPartial ? 1 : 0,
                    vrFrontEndPivot ? 1 : 0,
                    publishedPrecontainedMenuMatrix ? 1 : 0,
                    centredPhysicalMenuFill ? 1 : 0,
                    Game::screen_scale ? Game::screen_scale->x : 0.0f,
                    Game::screen_scale ? Game::screen_scale->y : 0.0f,
                    Game::screen_resolution ? Game::screen_resolution->x : 0.0f,
                    Game::screen_resolution ? Game::screen_resolution->y : 0.0f,
                    pOut->_11, pOut->_12, pOut->_21, pOut->_22,
                    pOut->_41, pOut->_42,
                    Game::game_mode ? *Game::game_mode : -1,
                    Game::sel_bgm_kind_buf ? *Game::sel_bgm_kind_buf : -1);
        }
        return result;
	}

	static inline SafetyHookMid draw_sprite_custom_matrix_hk = {};
	static void __cdecl draw_sprite_custom_matrix_mid(safetyhook::Context& ctx)
	{
		ScalingMode mode = ScalingMode(Settings::UIScalingMode.get());

		float* g_spriteVertexStream = Module::exe_ptr<float>(0x58B868);
		SPRARGS2* a1 = (SPRARGS2*)ctx.ebx;

		// This midhook owns only the custom sprite draw. During texture
		// teardown/reset, keep the game's original continuation intact but
		// never dereference an absent texture or compute UVs from an invalid
		// mip descriptor. No screen-vertex buffer must be touched on failure.
		if (!g_spriteVertexStream || !a1 || !a1->d3dtexture_ptr_C ||
			!Game::screen_scale)
			return;
		const float screenScaleX = Game::screen_scale->x;
		const float screenScaleY = Game::screen_scale->y;
		if (!std::isfinite(screenScaleX) ||
			!std::isfinite(screenScaleY) ||
			screenScaleX <= 0.0f || screenScaleY <= 0.0f)
			return;
		if ((mode == ScalingMode::KeepCentered ||
			 mode == ScalingMode::OnlineArcade) &&
			(!Game::screen_resolution ||
			 !std::isfinite(Game::screen_resolution->x) ||
             !std::isfinite(Game::screen_resolution->y) ||
             !std::isfinite(Game::original_resolution.x) ||
             !std::isfinite(Game::original_resolution.y)))
			return;

		D3DSURFACE_DESC v25{};
		const HRESULT descHr =
			a1->d3dtexture_ptr_C->GetLevelDesc(0, &v25);
		if (FAILED(descHr) || v25.Width == 0 || v25.Height == 0)
			return;
		// Validate and stage the entire original game menu/car-selection quad.
		// A failed eye/reset transform must not publish half of a quad into
		// the shared game vertex stream or submit non-finite screen vertices.
		auto* device = Game::D3DDevice();
		if (!device)
			return;
		std::array<float, 28> quad{};

		float v21 = 0.50999999 / (double)v25.Width;
		float v22 = 0.50999999 / (double)v25.Height;

		D3DMATRIX pM;
		memcpy(&pM, &a1->mtx_14, sizeof(pM));

		D3DXVECTOR4 vec;

		D3DXVECTOR4 topLeft{ 0 };
		D3DXVECTOR4 bottomLeft{ 0 };
		D3DXVECTOR4 topRight{ 0 };
		D3DXVECTOR4 bottomRight{ 0 };

        // Apply one aspect map to all four source-transformed corners.
        // Vanilla front-end X has its own scale; preserve the historical
        // gameplay/GOAL fallback and existing 4:3 contained menu modes.
        const bool contained =
            mode == ScalingMode::KeepCentered ||
            mode == ScalingMode::OnlineArcade;
        const bool vanillaFrontEnd =
            mode == ScalingMode::Vanilla && VrFrontEndPhysicalCanvasState();
        // A copied matrix with exact positive D3DX producer provenance is
        // ALREADY in physical menu pixels. Applying the quad contain again
        // creates a smaller inset title/selector image in the VR theatre.
        // Foreign, stale and untransformed custom quads retain R84 mapping.
        std::array<float, 16> sourceMatrix{};
        static_assert(sizeof(sourceMatrix) == sizeof(pM));
        std::memcpy(sourceMatrix.data(), &pM, sizeof(pM));
        const bool frontEnd = VrFrontEndPhysicalCanvasState();
        const bool precontained = contained && frontEnd &&
            OutRunVrMenuQuad::ContainedMatrices.Contains(
                sourceMatrix, static_cast<int>(mode),
                screenScaleX, screenScaleY,
                Game::screen_resolution->x, Game::screen_resolution->y);
        const auto quadMap = precontained
            ? OutRunVrMenuQuad::PixelMap{1.f, 1.f, 0.f, 0.f, true}
            : OutRunVrMenuQuad::BuildPixelMap(
                contained, vanillaFrontEnd, screenScaleX, screenScaleY,
            Game::screen_resolution ? Game::screen_resolution->x : 0.0f,
            Game::screen_resolution ? Game::screen_resolution->y : 0.0f,
            Game::original_resolution.x, Game::original_resolution.y,
                frontEnd && mode == ScalingMode::KeepCentered);
        if (!quadMap.valid)
            return;

        // X and Y must use the SAME viewport-bounded map for the entire
        // authored quad. The previous independent Y formula could still
        // use stale screen_scale and clip bottom-right on Reset/resize.
        // Non-contained/Vanilla mode retains its original screenScaleY.

		// TopLeft
		vec.x = a1->TopLeft_54.x;
		vec.y = a1->TopLeft_54.y;
		vec.z = a1->TopLeft_54.z;
		vec.w = 1.0;
		Game::D3DXVec4Transform(&topLeft, &vec, &pM);

		quad[1] = OutRunVrMenuQuad::ProjectY(quadMap, topLeft.y);
		quad[2] = topLeft.z;
		quad[3] = 1.0;
		quad[4] = a1->color_4;
		quad[5] = v21 + a1->top_9C;
		quad[6] = -v22 + a1->left_A0;

		// BottomLeft
		vec.x = a1->BottomLeft_60.x;
		vec.y = a1->BottomLeft_60.y;
		vec.z = a1->BottomLeft_60.z;
		vec.w = 1.0;
		Game::D3DXVec4Transform(&bottomLeft, &vec, &pM);

		quad[8] = OutRunVrMenuQuad::ProjectY(quadMap, bottomLeft.y);
		quad[9] = bottomLeft.z;
		quad[0xA] = 1.0;
		quad[0xB] = a1->color_4;
		quad[0xC] = v21 + a1->top_94;
		quad[0xD] = v22 + a1->right_98;

		// TopRight
		vec.x = a1->TopRight_6C.x;
		vec.y = a1->TopRight_6C.y;
		vec.z = a1->TopRight_6C.z;
		vec.w = 1.0;
		Game::D3DXVec4Transform(&topRight, &vec, &pM);

		quad[0xF] = OutRunVrMenuQuad::ProjectY(quadMap, topRight.y);
		quad[0x10] = topRight.z;
		quad[0x11] = 1.0;
		quad[0x12] = a1->color_4;
		quad[0x13] = -v21 + a1->bottom_84;
		quad[0x14] = -v22 + a1->left_88;

		// BottomRight
		vec.x = a1->BottomRight_78.x;
		vec.y = a1->BottomRight_78.y;
		vec.z = a1->BottomRight_78.z;
		vec.w = 1.0;
		Game::D3DXVec4Transform(&bottomRight, &vec, &pM);

		quad[0x16] = OutRunVrMenuQuad::ProjectY(quadMap, bottomRight.y);
		quad[0x17] = bottomRight.z;
		quad[0x18] = 1.0;
		quad[0x19] = a1->color_4;
		quad[0x1A] = -v21 + a1->bottom_8C;
		quad[0x1B] = v22 + a1->right_90;

        quad[0] = OutRunVrMenuQuad::ProjectX(quadMap, topLeft.x);
        quad[7] = OutRunVrMenuQuad::ProjectX(quadMap, bottomLeft.x);
        quad[0xE] = OutRunVrMenuQuad::ProjectX(quadMap, topRight.x);
        quad[0x15] = OutRunVrMenuQuad::ProjectX(quadMap, bottomRight.x);

        // If this custom quad did not inherit a matrix already physicalized
        // by D3DXMatrixTransformation2D, its PixelMap result is still in the
        // logical 1920x1080 canvas. Apply the same final virtual->XR mapping
        // here so background/text/custom sprites share one coordinate space.
        if (!precontained && frontEnd && contained &&
            VrFrontEndNeedsPhysicalTargetMap())
        {
            float physicalScaleX = 1.0f, physicalScaleY = 1.0f;
            if (ResolveVrFrontEndVirtualCanvasScale(
                    true, true, physicalScaleX, physicalScaleY))
            {
                constexpr std::size_t xIndex[4]{0, 7, 0xE, 0x15};
                constexpr std::size_t yIndex[4]{1, 8, 0xF, 0x16};
                for (std::size_t i = 0; i < 4; ++i)
                {
                    quad[xIndex[i]] *= physicalScaleX;
                    quad[yIndex[i]] *= physicalScaleY;
                }
            }
        }

		// Validate every transformed vertex/UV before publishing anything.
		// Keep packed diffuse color bits as-is: its float representation may
		// legally look like NaN, but it is a D3DCOLOR, not a coordinate.
		for (std::size_t i = 0; i < 4; ++i)
		{
			const std::size_t base = i * 7;
			if (!std::isfinite(quad[base]) ||
				!std::isfinite(quad[base + 1]) ||
				!std::isfinite(quad[base + 2]) ||
				!std::isfinite(quad[base + 5]) ||
				!std::isfinite(quad[base + 6]))
				return;
		}
		std::copy(quad.begin(), quad.end(), g_spriteVertexStream);
		device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2u, g_spriteVertexStream, 0x1Cu);
	}

	// Adjust positions of sprites in 3d space (eg 1st/2nd/etc markers)
	static inline SafetyHookInline Calc3D2D_hk = {};
	static void Calc3D2D_dest(float a1, float a2, D3DVECTOR* in, D3DVECTOR* out)
	{
		// Capture the game's actual pre-projection view-space input before
		// Calc3D2D can alias/overwrite its output. The inverse-screen recovery
		// below is a fallback, not the sole source of ordinal rank depth.
		const D3DVECTOR originalInput = in ? *in : D3DVECTOR{};
		const bool finiteInput = in &&
			std::isfinite(originalInput.x) &&
			std::isfinite(originalInput.y) &&
			std::isfinite(originalInput.z);
		Calc3D2D_hk.call(a1, a2, in, out);

		// Exact rank/rival producers flatten a real game-view point into the
		// 640x480 sprite space before queueing. Recover that view-space point at
		// only the two proven Calc3D2D callsites so R30 can reproject it per eye.
		const void* returnAddress = _ReturnAddress();
		auto recoverViewPoint =
			[&](OutRunVR::GameSemantic::ProjectedMarkerInfo& info,
				bool exactOrdinalRank)
		{
			info = {};
			// For ordinal rank only, accept the raw input if it reprojections
			// to the original game's resulting 2D point. This checks the
			// coordinate space rather than guessing it from the function name.
			// The user's correctly attached OutRun rival stays on its old path.
			if (exactOrdinalRank && finiteInput && out &&
				std::isfinite(out->x) && std::isfinite(out->y) &&
				std::isfinite(a1) && std::isfinite(a2) &&
				originalInput.z < -1.0e-6f)
			{
				const float projectedX =
					originalInput.x * a1 / (-originalInput.z);
				const float projectedY =
					originalInput.y * a2 / (-originalInput.z);
				if (std::isfinite(projectedX) &&
					std::isfinite(projectedY) &&
					std::fabs(projectedX - out->x) <=
						std::fmax(0.25f, std::fabs(out->x) * 0.002f) &&
					std::fabs(projectedY - out->y) <=
						std::fmax(0.25f, std::fabs(out->y) * 0.002f))
				{
					info.viewX = originalInput.x;
					info.viewY = originalInput.y;
					info.viewZ = originalInput.z;
					info.valid = true;
					return;
				}
			}
			if (!out || !std::isfinite(out->x) ||
				!std::isfinite(out->y) || !std::isfinite(out->z) ||
				!std::isfinite(a1) || !std::isfinite(a2) ||
				std::fabs(a1) <= 1.0e-6f ||
				std::fabs(a2) <= 1.0e-6f ||
				std::fabs(out->z) <= 1.0e-6f)
				return;
			info.viewZ = out->z;
			info.viewX = out->x * (-out->z) / a1;
			info.viewY = out->y * (-out->z) / a2;
			// Finite game outputs can overflow while unprojecting. Never
			// publish a poisoned per-eye rank/rival marker anchor.
			if (!std::isfinite(info.viewX) ||
				!std::isfinite(info.viewY))
			{
				info = {};
				return;
			}
			info.valid = true;
		};

        // The game's callsite 0xBAEE7 is definitive; the exact hooked
        // sub_4BAD20 lifetime is a second, independently verified authority.
        // Some x86 inline-hook return-address paths differ even though the
        // call occurs inside this sole vehicle-rank producer. Previously a
        // return-site miss silently sent all rank sprites down the detached
        // WorldBillboard fallback. Never use the parent lifetime for NaviPub
        // ScreenHud children and never alter the working rival 0xBB6F5 path.
        const bool ordinalReturnSite =
            returnAddress == Module::exe_ptr(0xBAEE7);
        const bool ordinalProducerScope = RankMarkerSubActiveDepth != 0;
        // DX11 reference captures the original 0xBAEE7 rank projection
        // without the later R26 raw-input round-trip/parent admission.
        // RankMarkerExactCalcEdge preserves that original source identity
        // through the inline x86 Calc3D2D trampoline.
        const bool dx11RankSource = Settings::VRRankDx11ProducerReference.get();
        const bool acceptRankSource = dx11RankSource
            ? (ordinalReturnSite || RankMarkerExactCalcEdge)
            : ((ordinalReturnSite || ordinalProducerScope ||
                RankMarkerExactCalcEdge) &&
               (RankMarkerSubScreenHudDepth == 0 ||
                RankMarkerExactCalcEdge));
        if (acceptRankSource)
        {
            recoverViewPoint(RankMarkerProjectedInfo, !dx11RankSource);
            // An exact active original rank Calc3D2D call owns this payload.
            // The R26 renderer only changes eye cant after the existing
            // ProjectedWorldMarker2D ownership and valid-anchor checks pass.
            RankMarkerProjectedInfo.exactOrdinalEyeCant =
                RankMarkerProjectedInfo.valid;
            OutRunVR::GameSemantic::NoteProjectedMarkerProbe(
                OutRunVR::GameSemantic::ProducerToken::RankMarkerSprani,
                OutRunVR::GameSemantic::ProjectedMarkerProbeStage::CalcCapture,
                RankMarkerProjectedInfo.valid);
            static thread_local bool loggedOrdinalCalc = false;
            if (!loggedOrdinalCalc)
            {
                loggedOrdinalCalc = true;
                spdlog::info(
                    "VR R57 rank Calc3D2D: ordinal capture valid={} inputFinite={} "
                    "screenZ={} sourceZ={} originalSite={} parentScope={}",
                    RankMarkerProjectedInfo.valid, finiteInput,
                    out ? out->z : 0.0f, originalInput.z,
                    ordinalReturnSite ? 1 : 0,
                    ordinalProducerScope ? 1 : 0);
                spdlog::info(
                    "VR R57 EXACT CALC EDGE: originalE8=0xBAEE2 hooked={} "
                    "markerValid={} NaviPubDepth={}",
                    RankMarkerExactCalcEdge ? 1 : 0,
                    RankMarkerProjectedInfo.valid ? 1 : 0,
                    RankMarkerSubScreenHudDepth);
            }
        }
		else if (RivalMarkerExactCalcEdge ||
                 returnAddress == Module::exe_ptr(0xBB6F5))
		{
			recoverViewPoint(RivalMarkerProjectedInfo, false);
            OutRunVR::GameSemantic::NoteProjectedMarkerProbe(
                OutRunVR::GameSemantic::ProducerToken::RivalMarkerSprani,
                OutRunVR::GameSemantic::ProjectedMarkerProbeStage::CalcCapture,
                RivalMarkerProjectedInfo.valid);
		}

		// TODO: OnlineArcade mode needs to add position here

		ScalingMode mode = ScalingMode(Settings::UIScalingMode.get());

		if (mode == ScalingMode::KeepCentered || mode == ScalingMode::OnlineArcade)
			out->x = (out->x / Game::screen_scale->y) * Game::screen_scale->x;
	};

    // Exact source CALL wrapper for canonical original E8 0xBAEE2->0x49940.
    // Input/output ABI mirrors original Calc3D2D (void __cdecl, two floats,
    // two D3DVECTOR pointers). All graphics and UI scaling continue through
    // the same shared Calc3D2D_dest; the flag binds ONLY this rank parent.
    static void __cdecl Calc3D2D_OrdinalExactCall(
        float a1, float a2, D3DVECTOR* in, D3DVECTOR* out)
    {
        const bool previous = RankMarkerExactCalcEdge;
        RankMarkerExactCalcEdge = true;
        Calc3D2D_dest(a1, a2, in, out);
        RankMarkerExactCalcEdge = previous;
        // A source-only probe: distinguish an unexecuted exact ordinal E8
        // from an executed but unprojectable raw view-space input.
        // No HUD/world/rival state or GPU submission changes here.
        if (Settings::VREnabled && Settings::VRTelemetry)
        {
            static thread_local std::uint64_t exactEdgeCalls = 0;
            const auto n = ++exactEdgeCalls;
            if (n <= 8 || (n & (n - 1)) == 0)
                spdlog::info(
                    "VR R57 ORDINAL EDGE PROBE: e8=0xBAEE2 calls={} rawFinite={} "
                    "projectionValid={} sourceZ={} screenZ={} navipubDepth={}",
                    n,
                    in && std::isfinite(in->x) &&
                    std::isfinite(in->y) && std::isfinite(in->z),
                    RankMarkerProjectedInfo.valid ? 1 : 0,
                    in ? in->z : 0.f, out ? out->z : 0.f,
                    RankMarkerSubScreenHudDepth);
        }
    }

    // Original rival view-space project E8 0xBB6F0 -> Calc3D2D 0x49940.
    // No game/physics or base UI coordinate transformations are changed.
    static void __cdecl Calc3D2D_RivalExactCall(
        float a1, float a2, D3DVECTOR* in, D3DVECTOR* out)
    {
        const bool previous = RivalMarkerExactCalcEdge;
        RivalMarkerExactCalcEdge = true;
        Calc3D2D_dest(a1, a2, in, out);
        RivalMarkerExactCalcEdge = previous;
        if (Settings::VREnabled && Settings::VRTelemetry)
        {
            static thread_local std::uint64_t hits = 0;
            const auto n = ++hits;
            if (n <= 8 || (n & (n - 1)) == 0)
                spdlog::info(
                    "VR RIVAL EXACT CALC EDGE: e8=0xBB6F0 hits={} "
                    "anchorValid={} sourceZ={} outputZ={}",
                    n, RivalMarkerProjectedInfo.valid ? 1 : 0,
                    in ? in->z : 0.f, out ? out->z : 0.f);
        }
    }

	// The fraction of a pixel sub_4BAD20 discarded when it rounded the marker
	// position down, for the draws below to add back.
	inline static thread_local float RankMarkerFracX = 0.0f;
	inline static thread_local float RankMarkerFracY = 0.0f;

	static inline SafetyHookMid RankMarker_Truncate_hk{};
	static void RankMarker_Truncate_dest(safetyhook::Context& ctx)
	{
		const float x = *reinterpret_cast<const float*>(ctx.esp + RankMarker_StackX);
		const float y = *reinterpret_cast<const float*>(ctx.esp + RankMarker_StackY);

		// esi and ebp hold the rounded position. Keeping the difference instead
		// of the exact position lets every draw apply it, whatever offset from
		// the marker that draw sits at.
		// A broken/transitioning Calc3D2D producer can expose non-finite
		// stack coordinates at this exact rank-marker truncate hook. Do not
		// forward a NaN/Inf fractional offset to every queued sibling glyph.
		// Valid original subpixel correction is intentionally unchanged.
		if (!std::isfinite(x) || !std::isfinite(y))
		{
			RankMarkerFracX = RankMarkerFracY = 0.0f;
			return;
		}
		const float fracX = (x + 320.0f) - float(int(ctx.esi));
		const float fracY = ((240.0f - y) - 32.0f) - float(int(ctx.ebp));
		if (!std::isfinite(fracX) || !std::isfinite(fracY))
		{
			RankMarkerFracX = RankMarkerFracY = 0.0f;
			return;
		}
		RankMarkerFracX = fracX;
		RankMarkerFracY = fracY;
	}

	// The original sub_4BAD20 owns exactly one rank producer group, including
	// all 1st-3rd sprites and 4th+ clip digits. Scope its captured projection
	// to the whole invocation instead of reusing the preceding vehicle's anchor.
	static inline SafetyHookInline RankMarkerSub_hk{};
	static int __cdecl RankMarkerSub_dest(std::uint32_t arg)
	{
		const auto saved = RankMarkerProjectedInfo;
		const float savedFractionX = RankMarkerFracX;
		const float savedFractionY = RankMarkerFracY;
		RankMarkerProjectedInfo = {};
		RankMarkerFracX = RankMarkerFracY = 0.0f;
		++RankMarkerSubActiveDepth;
		const int result = RankMarkerSub_hk.call<int>(arg);
		--RankMarkerSubActiveDepth;
        // A separate bounded parent counter proves the 0x4BAD20 producer
        // ran even when there was NO matching 0xBAEE2 Calc3D2D edge.
        // Preserve the exact working rival 0xBB6F5 path and full draw.
        if (Settings::VREnabled && Settings::VRTelemetry)
        {
            static thread_local std::uint64_t rankOwnerCalls = 0;
            const auto n = ++rankOwnerCalls;
            if (n <= 8 || (n & (n - 1)) == 0)
                spdlog::info(
                    "VR R57 RANK OWNER PROBE: sub=0x4BAD20 calls={} "
                    "projectedValid={} navipubDepth={} parentActive={}",
                    n, RankMarkerProjectedInfo.valid ? 1 : 0,
                    RankMarkerSubScreenHudDepth, RankMarkerSubActiveDepth);
        }
		RankMarkerProjectedInfo = saved;
		RankMarkerFracX = savedFractionX;
		RankMarkerFracY = savedFractionY;
		return result;
	}

	using RankMarkerSubFn = int(__cdecl*)(std::uint32_t);
	static int __cdecl RankMarkerSubSemanticDest(std::uint32_t arg)
	{
		struct ScreenHudScope
		{
			ScreenHudScope() noexcept { ++RankMarkerSubScreenHudDepth; }
			~ScreenHudScope() { --RankMarkerSubScreenHudDepth; }
		} scope;
		auto original = reinterpret_cast<RankMarkerSubFn>(Module::exe_ptr(0xBAD20));
		return original(arg);
	}

    // GOAL 0-99%, completed title/time helpers and verified B9200 glyphs
    // must not stamp a fresh queue from a recycled native priority root.
    // Compile-time negative cases: detached/reused tail, new root, bounded
    // traversal, newly nested GOAL/rank token, stale serial and unknown.
    struct GoalQueueFixture { GoalQueueFixture* next_0 = nullptr; };
    static constexpr bool TestGoalProgressQueueOwners() noexcept
    {
        using OutRunVR::SpriteQueue::FirstVerifiedAppendedNodeOnStableRoot;
        using namespace OutRunVR::GameSemantic;
        GoalQueueFixture root{}, previous{}, newGlyph{}, tail{}, otherRoot{};
        root.next_0 = &previous;
        previous.next_0 = &newGlyph;
        newGlyph.next_0 = &tail;
        if (FirstVerifiedAppendedNodeOnStableRoot(
                &root, &root, &previous, &tail, 3) != &newGlyph ||
            FirstVerifiedAppendedNodeOnStableRoot(
                &root, &otherRoot, &previous, &tail, 3) != nullptr ||
            FirstVerifiedAppendedNodeOnStableRoot(
                &root, &root, &previous, &tail, 2) != nullptr)
            return false;
        root.next_0 = &newGlyph; // old tail has been unlinked/reused.
        if (FirstVerifiedAppendedNodeOnStableRoot(
                &root, &root, &previous, &tail, 3) != nullptr)
            return false;
        return PreserveNestedExactSpriteOwner(
                   ProducerToken::RankMarkerSprani,
                   ProducerToken::ResultProgress, 9, 8) &&
               PreserveNestedExactSpriteOwner(
                   ProducerToken::StageExtensionTime,
                   ProducerToken::ResultTextB9200, 9, 8) &&
               !PreserveNestedExactSpriteOwner(
                   ProducerToken::None,
                   ProducerToken::ResultProgress, 9, 8) &&
               !PreserveNestedExactSpriteOwner(
                   ProducerToken::ResultProgress,
                   ProducerToken::ResultProgress, 9, 8) &&
               !PreserveNestedExactSpriteOwner(
                   ProducerToken::RankMarkerSprani,
                   ProducerToken::ResultProgress, 7, 8) &&
               !PreserveNestedExactSpriteOwner(
                   ProducerToken::RankMarkerSprani,
                   ProducerToken::ResultProgress, 9, 0);
    }
	// 1st, 2nd and 3rd are each a single sprite, and this call takes its
	// position as floats, so the discarded fraction goes straight back on.
	static void TagAppendedNodes(
		const std::array<SpriteNode*, Game::SpritePriorityCount>& before,
		OutRunVR::GameSemantic::RenderScope scope,
		OutRunVR::GameSemantic::ProducerToken producer =
			OutRunVR::GameSemantic::ProducerToken::None,
		const OutRunVR::GameSemantic::ProjectedMarkerInfo* projectedMarker =
			nullptr,
        const std::array<SpriteNode*, Game::SpritePriorityCount>* sourceRoots =
            nullptr,
        std::uint64_t preserveNewerExactSince = 0,
        bool allowCurrentRootRebuild = false)
	{
		for (int prio = 0; prio < Game::SpritePriorityCount; ++prio)
		{
			SpriteNode* root = Game::sprite_prio_root[prio];
			SpriteNode* tailAfter = root ? root->tail_4 : nullptr;
            const bool exactResultTraceProducer =
                sourceRoots &&
                (producer == OutRunVR::GameSemantic::ProducerToken::StageExtensionTime ||
                 producer == OutRunVR::GameSemantic::ProducerToken::ResultProgress ||
                 producer == OutRunVR::GameSemantic::ProducerToken::ResultTextB9200 ||
                 producer == OutRunVR::GameSemantic::ProducerToken::GoalTimeHelper ||
                 producer == OutRunVR::GameSemantic::ProducerToken::GoalTime020 ||
                 producer == OutRunVR::GameSemantic::ProducerToken::GoalTime150 ||
                 producer == OutRunVR::GameSemantic::ProducerToken::OutRunStagePrintf);
            if (!root || !tailAfter || tailAfter == before[prio])
            {
                // The old fast continue hid one important fail-closed case:
                // a native producer can replace the priority root while
                // reusing the exact old tail pointer. Record addresses/reason
                // only; never dereference a detached old tail or grant scope.
                if (Settings::VREnabled && Settings::VRTelemetry &&
                    exactResultTraceProducer)
                {
                    SpriteNode* const entryRoot = (*sourceRoots)[prio];
                    const bool rootChanged = entryRoot != root;
                    const char* reason = !root
                        ? "NO_LIVE_ROOT"
                        : (!tailAfter
                            ? "NO_LIVE_TAIL"
                            : (rootChanged
                                ? "ROOT_CHANGED_TAIL_REUSED"
                                : nullptr));
                    if (reason)
                    {
                        static std::atomic<std::uint64_t>
                            exactEarlyRejects{0};
                        const auto hit = exactEarlyRejects.fetch_add(
                            1, std::memory_order_relaxed) + 1;
                        if (hit <= 64 || (hit & (hit - 1)) == 0)
                            spdlog::info(
                                "VR TRACE GOAL TAG REJECT EARLY: hits={} "
                                "producer={} priority={} reason={} "
                                "entryRoot=0x{:X} currentRoot=0x{:X} "
                                "entryTail=0x{:X} currentTail=0x{:X} "
                                "preserveSince={} queueEpoch={} "
                                "action=KEEP_NATIVE_UNOWNED",
                                hit,
                                OutRunVR::GameSemantic::Name(producer),
                                prio, reason,
                                reinterpret_cast<std::uintptr_t>(entryRoot),
                                reinterpret_cast<std::uintptr_t>(root),
                                reinterpret_cast<std::uintptr_t>(before[prio]),
                                reinterpret_cast<std::uintptr_t>(tailAfter),
                                preserveNewerExactSince,
                                OutRunVR::GameSemantic::CurrentQueueNodeEpoch());
                    }
                }
				continue;
            }

			// Preserve ordinary HUD fast tagging; exact rank/GOAL/+TIME
            // producers can rebuild the queue, so prove old/new tail
            // reachability before dereferencing the old tail.
            SpriteNode* node = nullptr;
            if (sourceRoots ||
                 producer == OutRunVR::GameSemantic::ProducerToken::StageExtensionTime ||
                producer == OutRunVR::GameSemantic::ProducerToken::OutRunStagePrintf ||
                producer == OutRunVR::GameSemantic::ProducerToken::ResultProgress ||
                // Original B9200 GOAL text can rebuild a priority list:
                // oldTail->next_0 is not safe unless oldTail is still linked.
                producer == OutRunVR::GameSemantic::ProducerToken::ResultTextB9200 ||
                // The common x86 glyph wrappers (0x2C808/0x2C9DB) can
                // enqueue more than one character and run while GOAL/other
                // HUD queues are recycled. Their old tail is not a safe
                // pointer until the live root proves it is still linked.
                producer == OutRunVR::GameSemantic::ProducerToken::TextGlyphPutSprite ||
                // Known original clip producers, including pause arrows,
                // can create sibling nodes after rebuilding a priority list.
                // Never infer ScreenHud from a detached native old tail.
                producer == OutRunVR::GameSemantic::ProducerToken::ExactScreenHudClipSprite ||
                producer == OutRunVR::GameSemantic::ProducerToken::PauseOptionArrow ||
                producer == OutRunVR::GameSemantic::ProducerToken::GoalTimeHelper ||
                producer == OutRunVR::GameSemantic::ProducerToken::GoalTime020 ||
                producer == OutRunVR::GameSemantic::ProducerToken::GoalTime150 ||
                // Both original 6th/6 paths (first animated sprite and
                // right-side clip digits) can enqueue several siblings.
                // A reused native tail is not a safe source boundary.
                producer == OutRunVR::GameSemantic::ProducerToken::DispRankFirst ||
                producer == OutRunVR::GameSemantic::ProducerToken::DispRankClipSprite ||
                producer == OutRunVR::GameSemantic::ProducerToken::RankMarkerSprani ||
                producer == OutRunVR::GameSemantic::ProducerToken::RankMarkerClipSprite ||
                producer == OutRunVR::GameSemantic::ProducerToken::RivalMarkerSprani)
            {
                // Exact +TIME E8 snapshots both root and tail before native
                // execution. The old tail may be valid under a DIFFERENT
                // root after rebuild/reuse: such nodes belong to that new
                // queue and must not inherit StageExtensionTime ownership.
                // Fresh Quest trace proves BB6F0/BB796 has a valid rival
                // anchor but zero projected queue draws. The rival producer
                // can replace the priority-list root while retaining its
                // own old tail. For this ONE exact producer, prove the old
                // tail and terminal new tail on the CURRENT live chain.
                // All other HUD/GOAL/+TIME/rank producers keep strict
                // pre/post root identity.
                const bool exactCurrentChainOwner =
                    sourceRoots &&
                    (producer == OutRunVR::GameSemantic::ProducerToken::RivalMarkerSprani ||
                     allowCurrentRootRebuild);
                const bool rivalCreatedFreshRoot =
                    sourceRoots &&
                    producer == OutRunVR::GameSemantic::ProducerToken::RivalMarkerSprani &&
                    (*sourceRoots)[prio] == nullptr &&
                    before[prio] == nullptr;
                node = rivalCreatedFreshRoot
                    ? OutRunVR::SpriteQueue::FirstVerifiedNewRootAppendedChain(
                        (*sourceRoots)[prio], before[prio], root, tailAfter,
                        Game::SpriteNodeMax)
                    : exactCurrentChainOwner
                        ? OutRunVR::SpriteQueue::FirstVerifiedAppendedNode(
                            root, before[prio], tailAfter, Game::SpriteNodeMax)
                        : sourceRoots
                        ? OutRunVR::SpriteQueue::FirstVerifiedAppendedNodeOnStableRoot(
                            (*sourceRoots)[prio], root, before[prio],
                            tailAfter, Game::SpriteNodeMax)
                        : StageFirstAppendedNode(
                            root, before[prio], tailAfter, Game::SpriteNodeMax);
                if (rivalCreatedFreshRoot && node &&
                    Settings::VREnabled && Settings::VRTelemetry)
                {
                    static std::atomic<std::uint64_t> freshRootHits{0};
                    const auto n = freshRootHits.fetch_add(
                        1, std::memory_order_relaxed) + 1;
                    if (n <= 8 || (n & (n - 1)) == 0)
                        spdlog::info(
                            "VR RIVAL FRESH ROOT RECOVERED: hits={} prio={} kind={} entrySerial={}",
                            n, prio, node->kind_C, preserveNewerExactSince);
                }
            }
            else
            {
                // O(1) path only for the non-rebuilding ordinary HUD.
                node = before[prio]
                    ? before[prio]->next_0 : root->next_0;
            }

            // Accepted nodes already emit full per-node receipts below. The
            // missing evidence was the opposite case: an exact GOAL/+TIME
            // producer ran, but queue-root/tail proof failed and therefore no
            // node entered ScreenHud ownership. Record that fail-closed edge
            // without adopting any node or changing native rendering.
            const bool exactResultRejectTrace =
                Settings::VREnabled && Settings::VRTelemetry &&
                exactResultTraceProducer && !node;
            if (exactResultRejectTrace)
            {
                SpriteNode* const entryRoot = (*sourceRoots)[prio];
                const bool rootChanged = entryRoot != root;
                const bool emptyAtEntry =
                    entryRoot != nullptr && before[prio] == entryRoot;
                const unsigned verifiedRebuiltChildren =
                    rootChanged && emptyAtEntry
                        ? OutRunVR::SpriteQueue::
                            CountVerifiedRebuiltEmptyChildren(
                                entryRoot, before[prio], true, root, tailAfter,
                                Game::SpriteNodeMax)
                        : 0;
                const char* reason = rootChanged
                    ? (verifiedRebuiltChildren > 1
                        ? "ROOT_REBUILT_MULTI_CHILD"
                        : "ROOT_REBUILT_UNPROVEN")
                    : "TAIL_UNREACHABLE_OR_NONTERMINAL";
                static std::atomic<std::uint64_t> exactRejects{0};
                const auto hit = exactRejects.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if (hit <= 64 || (hit & (hit - 1)) == 0)
                    spdlog::info(
                        "VR TRACE GOAL TAG REJECT: hits={} producer={} "
                        "priority={} reason={} entryEmpty={} "
                        "entryRoot=0x{:X} currentRoot=0x{:X} "
                        "entryTail=0x{:X} currentTail=0x{:X} "
                        "verifiedRebuiltChildren={} preserveSince={} "
                        "allowCurrentRootRebuild={} queueEpoch={} "
                        "action=KEEP_NATIVE_UNOWNED",
                        hit, OutRunVR::GameSemantic::Name(producer), prio,
                        reason, emptyAtEntry ? 1 : 0,
                        reinterpret_cast<std::uintptr_t>(entryRoot),
                        reinterpret_cast<std::uintptr_t>(root),
                        reinterpret_cast<std::uintptr_t>(before[prio]),
                        reinterpret_cast<std::uintptr_t>(tailAfter),
                        verifiedRebuiltChildren, preserveNewerExactSince,
                        allowCurrentRootRebuild ? 1 : 0,
                        OutRunVR::GameSemantic::CurrentQueueNodeEpoch());
            }
			for (unsigned guard = 0; node && guard < Game::SpriteNodeMax; ++guard)
			{
                const bool fullVisualNodeTrace =
                    Settings::VRTelemetry &&
                    (producer == OutRunVR::GameSemantic::ProducerToken::StageExtensionTime ||
                     producer == OutRunVR::GameSemantic::ProducerToken::ResultProgress ||
                     producer == OutRunVR::GameSemantic::ProducerToken::ResultTextB9200 ||
                     producer == OutRunVR::GameSemantic::ProducerToken::GoalTimeHelper ||
                     producer == OutRunVR::GameSemantic::ProducerToken::GoalTime020 ||
                     producer == OutRunVR::GameSemantic::ProducerToken::GoalTime150 ||
                     producer == OutRunVR::GameSemantic::ProducerToken::OutRunStagePrintf);
                if (fullVisualNodeTrace)
                {
                    const char* diagnosticSourceFamily =
                        producer == OutRunVR::GameSemantic::ProducerToken::StageExtensionTime
                            ? (StageExtensionLiveNaviSource
                                ? "LIVE_NAVI" : "GOAL_RESULT_PANEL_LEGACY")
                            : producer == OutRunVR::GameSemantic::ProducerToken::ResultProgress
                                ? (ResultProgressFullParentCallRva == 0x98924u
                                    ? "GOAL_FULL_CALL_98924"
                                    : (ResultProgressFullParentCallRva == 0x992ACu
                                        ? "GOAL_FULL_CALL_992AC"
                                        : "GOAL_PROGRESS_INNER"))
                                : "OTHER_VISUAL_SOURCE";
                    LARGE_INTEGER qpc{};
                    QueryPerformanceCounter(&qpc);
                    const auto* raw =
                        reinterpret_cast<const unsigned char*>(node);
                    std::uint64_t rawHash=1469598103934665603ull;
                    for(std::size_t i=0;i<sizeof(SpriteNode);++i)
                    {
                        rawHash^=raw[i]; rawHash*=1099511628211ull;
                    }
                    spdlog::info(
                        "VR TRACE HUD NODE FULL: qpc={} producer={} sourceFamily={} "
                        "scope={} prio={} node=0x{:X} next=0x{:X} owner=0x{:X} kind={} "
                        "queueEpoch={} preserveSince={} rawHash=0x{:016X}",
                        qpc.QuadPart,
                        OutRunVR::GameSemantic::Name(producer),
                        diagnosticSourceFamily,
                        OutRunVR::GameSemantic::Name(scope), prio,
                        reinterpret_cast<std::uintptr_t>(node),
                        reinterpret_cast<std::uintptr_t>(node->next_0),
                        reinterpret_cast<std::uintptr_t>(node->owner_8),
                        node->kind_C,
                        OutRunVR::GameSemantic::CurrentQueueNodeEpoch(),
                        preserveNewerExactSince,
                        static_cast<unsigned long long>(rawHash));
                    if(node->kind_C==0)
                    {
                        const auto& a=node->args_10;
                        spdlog::info(
                            "VR TRACE HUD NODE0 FULL: qpc={} producer={} sourceFamily={} "
                            "prio={} xst={} top={} left={} bottom={} right={} "
                            "scale={:.9g},{:.9g} f1C={:.9g} f20={:.9g} "
                            "f24={:.9g} f28={:.9g} d2C=0x{:08X} f30={:.9g} "
                            "d34=0x{:08X} p38=0x{:X}",
                            qpc.QuadPart,
                            OutRunVR::GameSemantic::Name(producer),
                            diagnosticSourceFamily,prio,
                            a.xstnum_0,a.top_4,a.left_8,a.bottom_C,a.right_10,
                            a.scaleX,a.scaleY,a.float1C,a.float20,a.float24,
                            a.float28,a.dword2C,a.float30,a.dword34,
                            reinterpret_cast<std::uintptr_t>(a.pdword38));
                    }
                    else if(node->kind_C==1)
                    {
                        const auto& a=node->args2_58;
                        std::uint32_t colorBits=0;
                        std::memcpy(&colorBits,&a.color_4,sizeof(colorBits));
                        spdlog::info(
                            "VR TRACE HUD NODE1 FULL: qpc={} producer={} sourceFamily={} "
                            "prio={} xst={} colorFloat={:.9g} colorBits=0x{:08X} tex=0x{:X} "
                            "unk10=0x{:08X} "
                            "mtx=[{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},"
                            "{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g}] "
                            "tl={:.9g},{:.9g},{:.9g} bl={:.9g},{:.9g},{:.9g} "
                            "tr={:.9g},{:.9g},{:.9g} br={:.9g},{:.9g},{:.9g} "
                            "uv={:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g},{:.9g} "
                            "a4={:.9g} a8={:.9g} ac=0x{:08X} b0=0x{:08X} child=0x{:X}",
                            qpc.QuadPart,
                            OutRunVR::GameSemantic::Name(producer),
                            diagnosticSourceFamily,prio,
                            a.xstnum_0,a.color_4,colorBits,
                            reinterpret_cast<std::uintptr_t>(a.d3dtexture_ptr_C),
                            a.unk_10,
                            a.mtx_14._11,a.mtx_14._12,a.mtx_14._13,a.mtx_14._14,
                            a.mtx_14._21,a.mtx_14._22,a.mtx_14._23,a.mtx_14._24,
                            a.mtx_14._31,a.mtx_14._32,a.mtx_14._33,a.mtx_14._34,
                            a.mtx_14._41,a.mtx_14._42,a.mtx_14._43,a.mtx_14._44,
                            a.TopLeft_54.x,a.TopLeft_54.y,a.TopLeft_54.z,
                            a.BottomLeft_60.x,a.BottomLeft_60.y,a.BottomLeft_60.z,
                            a.TopRight_6C.x,a.TopRight_6C.y,a.TopRight_6C.z,
                            a.BottomRight_78.x,a.BottomRight_78.y,a.BottomRight_78.z,
                            a.bottom_84,a.left_88,a.bottom_8C,a.right_90,
                            a.top_94,a.right_98,a.top_9C,a.left_A0,
                            a.unk_A4,a.unk_A8,a.unk_AC,a.unk_B0,
                            reinterpret_cast<std::uintptr_t>(a.child_B4));
                    }
                }
				OutRunVR::GameSemantic::RegisterSpriteNodeScope(
					node, scope, producer, projectedMarker,
                    preserveNewerExactSince);
				if (node == tailAfter)
					break;
				node = node->next_0;
			}
		}
	}


// Exact FUN_004BA9D0 caller identity is lost after the child E8 CALLs.
	// Restore the historical source-map bridge, but persist semantics on the
	// actual newly queued sprite nodes, not in retired ScopedProducerSemantic.
	static std::uint32_t OutRunHudTextCallerRva(const void* address) noexcept
	{
		const auto base = reinterpret_cast<std::uintptr_t>(Module::ExeHandle);
		const auto value = reinterpret_cast<std::uintptr_t>(address);
		if (!base || value < base + 5 || value - base > 0xFFFFFFFFu)
			return 0;
		return static_cast<std::uint32_t>(value - base - 5);
	}
	static void __cdecl OutRunHudTextProducer_dest(
		int glyphSet, int x, int y, const char* text, int a4, float alpha)
	{
		const void* returnAddress = _ReturnAddress();
		const auto caller = OutRunHudTextCallerRva(returnAddress);
		// Keep direct native HUD ownership on a verified original E8 edge.
		// A function-range match alone cannot identify an indirect CALL's
		// producer; leave those glyphs on the unclassified native path.
		const auto semantic = caller
			? OutRunVRHudSemantics::ClassifyDirectCallsite(caller,
				*(reinterpret_cast<const std::uint8_t*>(returnAddress) - 5))
			: OutRunVRHudSemantics::UnknownInfo();
		const bool previous = OutRunHudTextScreenHud;
		const bool previousPeripheral = OutRunHudPeripheralText;
		const bool pauseFrameParent =
			Settings::VREnabled && Game::current_mode &&
			*Game::current_mode == GameState::STATE_SMPAUSEMENU &&
			!OutRunVR::GameSemantic::QueueRenderActive() &&
			OutRunVR::GameSemantic::CurrentRenderProducerToken() ==
				OutRunVR::GameSemantic::ProducerToken::PauseFrameShell;
		// PauseFrameDisp is a stronger original producer than BA9D0's generic
		// call-site map. Its child text belongs to the same ESC optical shell,
		// not the gameplay HUD plane.
		OutRunHudTextScreenHud = previous ||
			(!pauseFrameParent &&
			 semantic.space == OutRunVRHudSemantics::SpacePolicy::ScreenHud);
		// Producer-callsite whitelist, not position-only inference: the
		// generic OutRunHudText token also includes protected GOAL and other
		// screen HUD. Preserve those sibling glyphs and their queue scopes.
		// BA9D0 can reenter through an unclassified helper while an
		// exact driving-HUD parent owns the glyph group. Keep that parent's
		// peripheral identity for the nested call, then restore it at exit.
		// A classified non-peripheral HUD (including GOAL), or world marker,
		// must NEVER borrow a parent's edge-anchor entitlement.
		OutRunHudPeripheralText = pauseFrameParent ? previousPeripheral :
			(semantic.space == OutRunVRHudSemantics::SpacePolicy::ScreenHud &&
			 (OutRunVRHudSemantics::InRange(caller, 0x0B9000, 0x0B9200) || // gear/REV
			  OutRunVRHudSemantics::InRange(caller, 0x0B9E00, 0x0BA100) || // rank
			  OutRunVRHudSemantics::InRange(caller, 0x0BE300, 0x0BEA40))) || // time attack
			(previousPeripheral &&
			 semantic.space == OutRunVRHudSemantics::SpacePolicy::Unknown);
        // BA9D0 may rasterize immediately before its exact clip/sprani
        // children enter the SpriteNode queue. Unify ownership without
        // widening GOAL/+TIME/unknown callers or changing desktop fallback.
        {
            std::optional<OutRunVR::GameSemantic::ScopedExactProducerSemantic>
                directHudOwner;
            if (Settings::VREnabled && !pauseFrameParent &&
                semantic.space == OutRunVRHudSemantics::SpacePolicy::ScreenHud)
            {
                const auto token = OutRunHudPeripheralText
                    ? OutRunVR::GameSemantic::ProducerToken::OutRunHudPeripheralText
                    : OutRunVR::GameSemantic::ProducerToken::OutRunHudText;
                // This original exact HUD call may emit a synchronous
                // glyph Draw before any SpriteNode is queued. A pending
                // world/marker Draw from the preceding producer must not
                // steal its scope. The RAII owner preserves and restores
                // that token; a live SpriteNode queue still takes priority.
                directHudOwner.emplace(
                    OutRunVR::GameSemantic::RenderScope::ScreenHud,
                    nullptr, true, token);
            }
            OutRunHudTextProducerHook.call(
                glyphSet, x, y, text, a4, alpha);
        }
		OutRunHudPeripheralText = previousPeripheral;
		OutRunHudTextScreenHud = previous;
	}
	static int __cdecl OutRunHudText_clip(
		int sprite, int x, int y, std::uint32_t flags,
		float priority, std::uint32_t color)
	{
		if (!OutRunHudTextScreenHud)
			return Game::put_clip_sprite(
				sprite, x, y, flags, priority, color);
		std::array<SpriteNode*, Game::SpritePriorityCount> before{}, rootsBefore{};
		for (int p = 0; p < Game::SpritePriorityCount; ++p)
		{
			SpriteNode* root = Game::sprite_prio_root[p];
			rootsBefore[p] = root;
			before[p] = root ? root->tail_4 : nullptr;
		}
		const int result = Game::put_clip_sprite(
			sprite, x, y, flags, priority, color);
		TagAppendedNodes(before,
			OutRunVR::GameSemantic::RenderScope::ScreenHud,
			OutRunHudPeripheralText
				? OutRunVR::GameSemantic::ProducerToken::OutRunHudPeripheralText
				: OutRunVR::GameSemantic::ProducerToken::OutRunHudText,
			 nullptr, &rootsBefore);
		return result;
	}
	static int __cdecl OutRunHudText_sprani(
		std::uint32_t spriteId, float x, float y, int a4, int a5, float alpha)
	{
		if (!OutRunHudTextScreenHud)
			return Game::sprani_play_ae_auth_alpha(
				spriteId, x, y, a4, a5, alpha);
		std::array<SpriteNode*, Game::SpritePriorityCount> before{}, rootsBefore{};
		for (int p = 0; p < Game::SpritePriorityCount; ++p)
		{
			SpriteNode* root = Game::sprite_prio_root[p];
			rootsBefore[p] = root;
			before[p] = root ? root->tail_4 : nullptr;
		}
		const int result = Game::sprani_play_ae_auth_alpha(
			spriteId, x, y, a4, a5, alpha);
		TagAppendedNodes(before,
			OutRunVR::GameSemantic::RenderScope::ScreenHud,
			OutRunHudPeripheralText
				? OutRunVR::GameSemantic::ProducerToken::OutRunHudPeripheralText
				: OutRunVR::GameSemantic::ProducerToken::OutRunHudText,
			 nullptr, &rootsBefore);
		return result;
	}

	// R71 synchronous stage/checkpoint/result Sumo_Printf CALL producer.
	// Keep exact parent lifetime, then tag every appended SpriteNode.
	inline static SafetyHookMid OutRunStagePrintfEnterHooks[3]{};
	inline static SafetyHookMid OutRunStagePrintfLeaveHooks[3]{};
	inline static thread_local unsigned OutRunStagePrintfDepth = 0;
	inline static thread_local std::optional<
		OutRunVR::GameSemantic::ScopedExactProducerSemantic>
		OutRunStagePrintfDirectDrawOwner;
	inline static thread_local
		std::array<SpriteNode*, Game::SpritePriorityCount> OutRunStagePrintfBefore{};
	inline static thread_local
		std::array<SpriteNode*, Game::SpritePriorityCount> OutRunStagePrintfRootsBefore{};
	inline static thread_local std::uint64_t OutRunStagePrintfEntrySerial = 0;
	static void OutRunStagePrintfEnter(safetyhook::Context&)
	{
		if (OutRunStagePrintfDepth++ != 0)
			return;
		OutRunStagePrintfEntrySerial =
			OutRunVR::GameSemantic::SpriteNodeSemanticNextSerial.load(
				std::memory_order_acquire);
		for (int p = 0; p < Game::SpritePriorityCount; ++p)
		{
			SpriteNode* root = Game::sprite_prio_root[p];
			OutRunStagePrintfRootsBefore[p] = root;
			OutRunStagePrintfBefore[p] = root ? root->tail_4 : nullptr;
		}
        // Each of the three exact 0x97xxx Sumo_Printf result producers can
        // rasterize before its SpriteNodes exist. A prior world/rank
        // NextDrawScope wins over CurrentScope unless we isolate it here.
        // Record the SAME provenance as the subsequently tagged children so
        // the raw game c64 / ScreenHud GPU route cannot borrow a prior owner.
        // An active queue node remains authoritative, and RAII restores the
        // pending token, projection anchor and source on exit / VR toggle.
        if (Settings::VREnabled)
        {
            // The three proven Sumo_Printf GOAL result parents may emit
            // D3DXSprite::Draw work as well as queue SpriteNodes. Submit
            // any homogeneous outgoing batch under its OLD producer before
            // accepting the result text's ScreenHud owner.
            if (!OutRunVR::GameSemantic::QueueRenderActive())
                FlushD3DXBeforeDirectGoalSource();
            OutRunStagePrintfDirectDrawOwner.emplace(
                OutRunVR::GameSemantic::RenderScope::ScreenHud,
                nullptr, true,
                OutRunVR::GameSemantic::ProducerToken::OutRunStagePrintf);
        }
	}
    inline static thread_local std::uint64_t OutRunStagePrintfCompleted = 0;
	static void OutRunStagePrintfLeave(safetyhook::Context&)
	{
		if (!OutRunStagePrintfDepth || --OutRunStagePrintfDepth != 0)
			return;
        unsigned changedPriorities = 0;
        if (Settings::VRTelemetry)
        {
            for (int p = 0; p < Game::SpritePriorityCount; ++p)
            {
                SpriteNode* root = Game::sprite_prio_root[p];
                SpriteNode* after = root ? root->tail_4 : nullptr;
                if (after && after != OutRunStagePrintfBefore[p])
                    ++changedPriorities;
            }
        }
		TagAppendedNodes(OutRunStagePrintfBefore,
			OutRunVR::GameSemantic::RenderScope::ScreenHud,
			OutRunVR::GameSemantic::ProducerToken::OutRunStagePrintf,
			nullptr, &OutRunStagePrintfRootsBefore,
			OutRunStagePrintfEntrySerial);
        // D3DX can defer the record/stage glyph draw beyond its original
        // Sumo_Printf E8. Drain only this exact homogeneous live source
        // before RAII restores the previous world/queue identity. Mixed or
        // foreign batches keep the game's original End/Flush behavior.
        FlushD3DXAtDirectGoalSourceExit();
        // Unwind on exit even if VR mode toggles during the parent E8 call.
        OutRunStagePrintfDirectDrawOwner.reset();
        const auto hit = ++OutRunStagePrintfCompleted;
        if (Settings::VRTelemetry && (hit & (hit - 1u)) == 0)
        {
            spdlog::info(
                "VR P0 STAGE PRINT SOURCE: calls={} priorities={} gameState={} mode={} exactScope=SCREEN_HUD",
                hit, changedPriorities,
                Game::current_mode ? static_cast<int>(*Game::current_mode) : -1,
                Game::game_mode ? *Game::game_mode : -1);
        }
		OutRunStagePrintfBefore = {};
		OutRunStagePrintfRootsBefore = {};
		OutRunStagePrintfEntrySerial = 0;
	}

    // Exact middle result call; disassembly shows push eax after lookup #1080.
    // ESP is the address of the pushed format argument BEFORE the E8.
    static_assert(OutRunStagePrintfCalls[1] == 0x97727);
    static void DnfPrintfEnter(safetyhook::Context& c) {
        OutRunStagePrintfEnter(c);
        if(OutRunStagePrintfDepth==1) KoDesktop::Dnf::pending.enter(c.esp);
    }
    static void DnfPrintfLeave(safetyhook::Context& c) {
        KoDesktop::Dnf::pending.leave();
        OutRunStagePrintfLeave(c);
    }

	// R74 exact result-progress CALL boundaries: the parent 0x2D200 creates
	// queued SpriteNodes, so lower glyph/put_clip hooks do not capture every
	// sibling or animated percentage component. Snapshot the parent CALL,
	// then tag only its newly appended nodes, never a global result queue.
	inline static SafetyHookMid ResultProgressEnterA{};
	inline static SafetyHookMid ResultProgressLeaveA{};
	inline static SafetyHookMid ResultProgressEnterB{};
	inline static SafetyHookMid ResultProgressLeaveB{};
	inline static thread_local unsigned ResultProgressDepth = 0;
    inline static thread_local std::optional<
        OutRunVR::GameSemantic::ScopedExactProducerSemantic>
        ResultProgressDirectDrawOwner;
    // These are diagnostic counters only. The original E8->0x2D200
    // result-progress producer remains fully original and every child stays
    // on its existing exact-node ScreenHud route.
    inline static thread_local std::uint64_t ResultProgressCompletedCalls = 0;
	inline static thread_local
		std::array<SpriteNode*, Game::SpritePriorityCount> ResultProgressTailsBefore{};
    inline static thread_local
        std::array<SpriteNode*, Game::SpritePriorityCount> ResultProgressRootsBefore{};
    inline static thread_local std::uint64_t ResultProgressEntrySerial = 0;
    inline static thread_local OutRunVR::GoalProgress::SourceAdmission
        ResultProgressAdmission{};
    inline static thread_local bool ResultProgressAdmittedAfterDrain = false;
	static bool ResultPresentationState() noexcept
    {
        return GoalResultPresentationState();
    }
    static void ResultProgressEnter(safetyhook::Context&)
	{
        // MSVC evaluates member constexpr only in a complete-class context.
        // Keep the positive/negative ownership checks compile-time and
        // never let a malformed GOAL priority root reach the runtime hook.
        static_assert(TestGoalProgressQueueOwners(),
            "GOAL SpriteNodes require stable priority root and nested owner proof");
		if (ResultProgressDepth++ != 0)
			return;
        ResultProgressAdmission = {
            Settings::VREnabled,
            ResultPresentationState(),
            !OutRunVR::GameSemantic::QueueRenderActive(),
            OutRunVR::GameSemantic::CurrentQueueNodeEpoch()
        };
        ResultProgressAdmittedAfterDrain = false;
        // Queue ownership belongs to this exact 0-99% parent ONLY if the
        // priority root is still the same after the native E8 returns.
        // Any old-owner Flush callback runs BEFORE we capture GOAL children;
        // otherwise a foreign queue append during that Flush could be
        // misattributed to the following original 0x2D200 producer.
        ResultProgressEntrySerial = 0;
        ResultProgressRootsBefore = {};
        ResultProgressTailsBefore = {};
        // 0x97BE4/0x97DEC submit synchronous animated digits plus queued
        // siblings. Shield stale world Draws; reentrant live queues retain
        // their semantic authority, and old pending state is restored.
        if (ResultProgressAdmission.mayBeginDirect())
        {
            // Native old-owner D3DX Flush can reenter a queue pass or toggle
            // VR. Admit this exact GOAL E8 only after it returns and the
            // original queue epoch is still unchanged.
            FlushD3DXBeforeDirectGoalSource();
            ResultProgressAdmittedAfterDrain = ResultProgressAdmission.mayPublish(
                Settings::VREnabled,
                ResultPresentationState(),
                !OutRunVR::GameSemantic::QueueRenderActive(),
                OutRunVR::GameSemantic::CurrentQueueNodeEpoch());
            if (ResultProgressAdmittedAfterDrain)
            {
                // Freeze the live priority boundary AFTER the old D3DX batch
                // has drained and admission survived. Only native children
                // enqueued by this original E8 may inherit ResultProgress.
            ResultProgressEntrySerial =
                OutRunVR::GameSemantic::SpriteNodeSemanticNextSerial.load(
                    std::memory_order_acquire);
    		for (int prio = 0; prio < Game::SpritePriorityCount; ++prio)
    		{
    			SpriteNode* root = Game::sprite_prio_root[prio];
                ResultProgressRootsBefore[prio] = root;
    			ResultProgressTailsBefore[prio] = root ? root->tail_4 : nullptr;
    		}
                ResultProgressDirectDrawOwner.emplace(
                    OutRunVR::GameSemantic::RenderScope::ScreenHud,
                    nullptr, true,
                    OutRunVR::GameSemantic::ProducerToken::ResultProgress);
            }
        }
        if (Settings::VRTelemetry)
        {
            unsigned snapshotPriorities = 0;
            for (int p = 0; p < Game::SpritePriorityCount; ++p)
                if (ResultProgressRootsBefore[p])
                    ++snapshotPriorities;
            static std::atomic<std::uint64_t> progressSourceEntries{0};
            const auto n = progressSourceEntries.fetch_add(
                1, std::memory_order_relaxed) + 1;
            if (n <= 64 || (n & (n - 1)) == 0)
                spdlog::info(
                    "VR TRACE GOAL_PERCENT SOURCE ENTRY: sourceFamily={} sample={} "
                    "state={} mode={} vr={} queueActive={} mayBegin={} "
                    "admittedAfterDrain={} entrySerial={} entryEpoch={} liveEpoch={} "
                    "snapshotPriorities={} scope={} producer={}",
                    ResultProgressFullParentCallRva == 0x98924u
                        ? "GOAL_FULL_CALL_98924"
                        : (ResultProgressFullParentCallRva == 0x992ACu
                            ? "GOAL_FULL_CALL_992AC"
                            : "GOAL_PROGRESS_INNER"),
                    n,
                    Game::current_mode ? static_cast<int>(*Game::current_mode) : -1,
                    Game::game_mode ? *Game::game_mode : -1,
                    Settings::VREnabled ? 1 : 0,
                    OutRunVR::GameSemantic::QueueRenderActive() ? 1 : 0,
                    ResultProgressAdmission.mayBeginDirect() ? 1 : 0,
                    ResultProgressAdmittedAfterDrain ? 1 : 0,
                    ResultProgressEntrySerial,
                    ResultProgressAdmission.queueEpochAtEntry,
                    OutRunVR::GameSemantic::CurrentQueueNodeEpoch(),
                    snapshotPriorities,
                    OutRunVR::GameSemantic::Name(
                        OutRunVR::GameSemantic::EffectiveScope()),
                    OutRunVR::GameSemantic::Name(
                        OutRunVR::GameSemantic::CurrentRenderProducerToken()));
        }
        if (Settings::VRTelemetry)
        {
            for (int p = 0; p < Game::SpritePriorityCount; ++p)
                spdlog::info(
                    "VR TRACE GOAL_PERCENT QUEUE ENTRY FULL: priority={} root=0x{:X} "
                    "tail=0x{:X} entrySerial={} entryEpoch={} admittedAfterDrain={}",
                    p,
                    reinterpret_cast<std::uintptr_t>(ResultProgressRootsBefore[p]),
                    reinterpret_cast<std::uintptr_t>(ResultProgressTailsBefore[p]),
                    ResultProgressEntrySerial,
                    ResultProgressAdmission.queueEpochAtEntry,
                    ResultProgressAdmittedAfterDrain ? 1 : 0);
        }
	}
	static void ResultProgressLeave(safetyhook::Context&)
	{
		if (!ResultProgressDepth || --ResultProgressDepth != 0)
			return;
        // Preserve original producer-before/new-child boundaries, counting
        // only priorities where the exact call appended at least one node.
        // The screenshot at result 93% identifies the unfinished animation;
        // it cannot by itself reveal which E8 made the large record glyph.
        // This bounded trace distinguishes a live progress producer from an
        // early generic-screen-overlay fallback without altering pixels.
        unsigned changedPriorities = 0;
        if (Settings::VRTelemetry && ResultProgressAdmittedAfterDrain)
        {
            for (int prio = 0; prio < Game::SpritePriorityCount; ++prio)
            {
                SpriteNode* root = Game::sprite_prio_root[prio];
                SpriteNode* after = root ? root->tail_4 : nullptr;
                if (after && after != ResultProgressTailsBefore[prio])
                    ++changedPriorities;
            }
        }
        const std::uint64_t exitQueueEpoch =
            OutRunVR::GameSemantic::CurrentQueueNodeEpoch();
        const bool goalAtExit = ResultPresentationState();
        const bool outsideQueueAtExit =
            !OutRunVR::GameSemantic::QueueRenderActive();
        const bool admitted = ResultProgressAdmittedAfterDrain &&
            ResultProgressAdmission.mayPublish(
                Settings::VREnabled, goalAtExit, outsideQueueAtExit,
                exitQueueEpoch);
        if (admitted)
        {
            // Only this original E8's proven stable-root children get
            // ResultProgress. Never grant ScreenHud to a VR-disabled,
            // wrong-state or reentered queue source.
            TagAppendedNodes(ResultProgressTailsBefore,
                OutRunVR::GameSemantic::RenderScope::ScreenHud,
                OutRunVR::GameSemantic::ProducerToken::ResultProgress,
                nullptr, &ResultProgressRootsBefore, ResultProgressEntrySerial);
            // Native D3DX still owns the actual draw and its HRESULT.
            FlushD3DXAtDirectGoalSourceExit();
        }
        const auto progressScopeAtExit =
            OutRunVR::GameSemantic::EffectiveScope();
        const auto progressProducerAtExit =
            OutRunVR::GameSemantic::CurrentRenderProducerToken();
        ResultProgressDirectDrawOwner.reset();
        const std::uint64_t hits = ++ResultProgressCompletedCalls;
        if (Settings::VRTelemetry && (hits & (hits - 1u)) == 0)
        {
            spdlog::info(
                "VR TRACE GOAL_PERCENT SOURCE EXIT: sourceFamily={} completedCalls={} "
                "changedPriorities={} state={} mode={} exactScope={} admitted={} entrySerial={} "
                "entryEpoch={} exitEpoch={} queueActive={} scopeAtExit={} "
                "producerAtExit={} reason={}",
                ResultProgressFullParentCallRva == 0x98924u
                    ? "GOAL_FULL_CALL_98924"
                    : (ResultProgressFullParentCallRva == 0x992ACu
                        ? "GOAL_FULL_CALL_992AC"
                        : "GOAL_PROGRESS_INNER"),
                hits, changedPriorities,
                Game::current_mode ? static_cast<int>(*Game::current_mode) : -1,
                Game::game_mode ? *Game::game_mode : -1,
                admitted ? "SCREEN_HUD" : "NONE", admitted,
                ResultProgressEntrySerial,
                ResultProgressAdmission.queueEpochAtEntry, exitQueueEpoch,
                OutRunVR::GameSemantic::QueueRenderActive() ? 1 : 0,
                OutRunVR::GameSemantic::Name(progressScopeAtExit),
                OutRunVR::GameSemantic::Name(progressProducerAtExit),
                admitted ? "ok" :
                    !ResultProgressAdmission.vrAtEntry ? "vr-disabled-at-entry" :
                    !ResultProgressAdmission.goalAtEntry ? "not-goal-at-entry" :
                    !ResultProgressAdmission.outsideQueueAtEntry ? "queue-at-entry" :
                    !Settings::VREnabled ? "vr-disabled-at-exit" :
                    !goalAtExit ? "not-goal-at-exit" :
                    !outsideQueueAtExit ? "queue-at-exit" :
                    exitQueueEpoch != ResultProgressAdmission.queueEpochAtEntry ?
                        "queue-epoch-changed" : "pre-drain-rejected");
        }
        if (Settings::VRTelemetry)
        {
            for (int p = 0; p < Game::SpritePriorityCount; ++p)
            {
                SpriteNode* root = Game::sprite_prio_root[p];
                SpriteNode* after = root ? root->tail_4 : nullptr;
                spdlog::info(
                    "VR TRACE GOAL_PERCENT QUEUE EXIT FULL: priority={} "
                    "entryRoot=0x{:X} entryTail=0x{:X} exitRoot=0x{:X} exitTail=0x{:X} "
                    "changed={} entrySerial={} entryEpoch={} exitEpoch={} admitted={}",
                    p,
                    reinterpret_cast<std::uintptr_t>(ResultProgressRootsBefore[p]),
                    reinterpret_cast<std::uintptr_t>(ResultProgressTailsBefore[p]),
                    reinterpret_cast<std::uintptr_t>(root),
                    reinterpret_cast<std::uintptr_t>(after),
                    after && after != ResultProgressTailsBefore[p] ? 1 : 0,
                    ResultProgressEntrySerial,
                    ResultProgressAdmission.queueEpochAtEntry,
                    exitQueueEpoch, admitted ? 1 : 0);
            }
        }
		ResultProgressTailsBefore = {};
        ResultProgressRootsBefore = {};
        ResultProgressEntrySerial = 0;
        ResultProgressAdmission = {};
        ResultProgressAdmittedAfterDrain = false;
	}

    // Canonical FUN_004979E0: no arguments, boolean in AL, plain RET.
    // Wrap ONLY its two verified E8 calls; never hook function return bytes.
    using ResultProgressFullParentFn = bool(__cdecl*)();
    static bool __cdecl ResultProgressFullParent()
    {
        const auto original = reinterpret_cast<ResultProgressFullParentFn>(
            Module::exe_ptr(ResultProgressFullParentTarget));
        if (!Settings::VREnabled || !ResultPresentationState() ||
            OutRunVR::GameSemantic::QueueRenderActive())
            return original();

        // The original full-result E8 owns one queue epoch. A native
        // pre-source drain may itself reenter the queue before the game's
        // graph builder begins; the source must not acquire stale ownership.
        const OutRunVR::GoalProgress::SourceAdmission parentAdmission{
            Settings::VREnabled, true, true,
            OutRunVR::GameSemantic::CurrentQueueNodeEpoch()
        };
        FlushD3DXBeforeDirectGoalSource();
        if (!parentAdmission.mayPublish(
                Settings::VREnabled,
                ResultPresentationState(),
                !OutRunVR::GameSemantic::QueueRenderActive(),
                OutRunVR::GameSemantic::CurrentQueueNodeEpoch()))
            return original();

        const auto moduleBase =
            reinterpret_cast<std::uintptr_t>(Module::exe_ptr(0));
        const auto callerReturn =
            reinterpret_cast<std::uintptr_t>(_ReturnAddress());
        const std::uintptr_t callerRva =
            callerReturn >= moduleBase + 5 ? callerReturn - moduleBase - 5 : 0;
        const auto savedFullParentCallRva = ResultProgressFullParentCallRva;
        ResultProgressFullParentCallRva = callerRva;

        std::array<SpriteNode*, Game::SpritePriorityCount> before{};
        std::array<SpriteNode*, Game::SpritePriorityCount> rootsBefore{};
        std::array<bool, Game::SpritePriorityCount> emptyBefore{};
        const auto entrySerial =
            OutRunVR::GameSemantic::SpriteNodeSemanticNextSerial.load(
                std::memory_order_acquire);
        for (int p = 0; p < Game::SpritePriorityCount; ++p)
        {
            SpriteNode* root = Game::sprite_prio_root[p];
            rootsBefore[p] = root;
            before[p] = root ? root->tail_4 : nullptr;
            emptyBefore[p] = root && before[p] == root &&
                root->next_0 == nullptr;
        }

        if (Settings::VRTelemetry)
        {
            LARGE_INTEGER qpc{};
            QueryPerformanceCounter(&qpc);
            spdlog::info(
                "VR TRACE GOAL FULL PARENT: phase=ENTRY qpc={} callerRva=0x{:X} "
                "site={} entrySerial={} entryEpoch={} state={} mode={} "
                "queueActive={} authority=EXACT_ORIGINAL_E8_TO_4979E0",
                qpc.QuadPart, callerRva,
                callerRva == 0x98924u ? "CALL_98924" :
                    (callerRva == 0x992ACu ? "CALL_992AC" : "UNEXPECTED_CALLER"),
                entrySerial, parentAdmission.queueEpochAtEntry,
                Game::current_mode ? static_cast<int>(*Game::current_mode) : -1,
                Game::game_mode ? *Game::game_mode : -1,
                OutRunVR::GameSemantic::QueueRenderActive() ? 1 : 0);
        }

        OutRunVR::GameSemantic::ScopedExactProducerSemantic parentOwner(
            OutRunVR::GameSemantic::RenderScope::ScreenHud, nullptr, true,
            OutRunVR::GameSemantic::ProducerToken::ResultProgress);
        const bool result = original(); // original stage animation once
        const bool parentAdmittedAtExit = parentAdmission.mayPublish(
            Settings::VREnabled,
            ResultPresentationState(),
            !OutRunVR::GameSemantic::QueueRenderActive(),
            OutRunVR::GameSemantic::CurrentQueueNodeEpoch());
        if (parentAdmittedAtExit)
        {
            // Bound only to the two REA-proven original full-result graph
            // calls 0x98924/0x992AC -> 0x979E0. HUD Inspector validates that
            // ordinary GOAL helpers remain stable-root while only this parent
            // receives the bounded current-chain exception. This parent can rebuild the
            // priority-list root while retaining its old tail, so accept only
            // nodes proven between that old tail and the CURRENT terminal
            // tail. Newer nested exact owners remain protected by entrySerial.
            TagAppendedNodes(before,
                OutRunVR::GameSemantic::RenderScope::ScreenHud,
                OutRunVR::GameSemantic::ProducerToken::ResultProgress,
                nullptr, &rootsBefore, entrySerial, true);
            // ABC-C ONLY: the old empty root sentinel can be detached when
            // native FUN_004979E0 replaces the priority root. Standard
            // current-chain proof then cannot find its old tail, losing
            // the single full-result graph node. Do NOT expand to general
            // rebuilt queues, +TIME or rival sources. Parent epoch admission
            // above guarantees no intervening physical queue selection.
            unsigned recoveredSingleChildren = 0;
            for (int p = 0; p < Game::SpritePriorityCount; ++p)
            {
                SpriteNode* currentRoot = Game::sprite_prio_root[p];
                SpriteNode* currentTail =
                    currentRoot ? currentRoot->tail_4 : nullptr;
                SpriteNode* onlyChild =
                    OutRunVR::SpriteQueue::FirstVerifiedRebuiltEmptySingleChild(
                        rootsBefore[p], before[p], emptyBefore[p],
                        currentRoot, currentTail, Game::SpriteNodeMax);
                if (onlyChild)
                {
                    OutRunVR::GameSemantic::RegisterSpriteNodeScope(
                        onlyChild, OutRunVR::GameSemantic::RenderScope::ScreenHud,
                        OutRunVR::GameSemantic::ProducerToken::ResultProgress,
                        nullptr, entrySerial);
                    ++recoveredSingleChildren;
                }
                else if (Settings::VRTelemetry && emptyBefore[p] &&
                         rootsBefore[p] && currentRoot &&
                         currentRoot != rootsBefore[p] && currentTail &&
                         currentTail != currentRoot)
                {
                    // Do not broaden ABC-C ownership here. A rebuilt empty
                    // priority with multiple children can contain nested or
                    // foreign producers. Count only a bounded CURRENT chain
                    // and record the ambiguity so the next Quest run can prove
                    // whether the bad GOAL frame is exactly this fail-closed
                    // path. Pixels and native queue ownership stay unchanged.
                    const unsigned verifiedChildren =
                        OutRunVR::SpriteQueue::
                            CountVerifiedRebuiltEmptyChildren(
                                rootsBefore[p], before[p], emptyBefore[p],
                                currentRoot, currentTail,
                                Game::SpriteNodeMax);
                    static std::atomic<std::uint64_t>
                        rejectedRebuiltEmptyRoots{0};
                    const auto hit = rejectedRebuiltEmptyRoots.fetch_add(
                        1, std::memory_order_relaxed) + 1;
                    if (hit <= 32 || (hit & (hit - 1)) == 0)
                    {
                        // CountVerifiedRebuiltEmptyChildren() is the only
                        // reachability proof here. On zero, both child/tail
                        // kind fields stay UNVERIFIED and no detached native
                        // pointer is dereferenced by telemetry.
                        const bool liveChainProven = verifiedChildren != 0;
                        const SpriteNode* first = liveChainProven
                            ? currentRoot->next_0 : nullptr;
                        const int firstKind =
                            liveChainProven && first ? first->kind_C : -1;
                        const int tailKind =
                            liveChainProven ? currentTail->kind_C : -1;
                        spdlog::info(
                            "VR ABC C GOAL REBUILT EMPTY ROOT REJECTED: "
                            "hits={} priority={} verifiedChildren={} "
                            "first=0x{:X} firstKind={} tail=0x{:X} tailKind={} "
                            "kindsVerified={} entryEpoch={} liveEpoch={} "
                            "entrySerial={} action=KEEP_NATIVE_UNOWNED",
                            hit, p, verifiedChildren,
                            reinterpret_cast<std::uintptr_t>(first),
                            firstKind,
                            reinterpret_cast<std::uintptr_t>(currentTail),
                            tailKind, liveChainProven ? 1 : 0,
                            parentAdmission.queueEpochAtEntry,
                            OutRunVR::GameSemantic::CurrentQueueNodeEpoch(),
                            entrySerial);
                    }
                }
            }
            if (Settings::VRTelemetry && recoveredSingleChildren)
                spdlog::info(
                    "VR ABC C GOAL REBUILT EMPTY ROOT: recoveredSingleChildren={} "
                    "queueEpoch={} exactParent=0x979E0",
                    recoveredSingleChildren,
                    OutRunVR::GameSemantic::CurrentQueueNodeEpoch());
            FlushD3DXAtDirectGoalSourceExit();
        }
        if (Settings::VRTelemetry)
        {
            LARGE_INTEGER qpc{};
            QueryPerformanceCounter(&qpc);
            spdlog::info(
                "VR TRACE GOAL FULL PARENT: phase=EXIT qpc={} callerRva=0x{:X} "
                "site={} entrySerial={} entryEpoch={} exitEpoch={} admitted={} "
                "result={} authority=EXACT_ORIGINAL_E8_TO_4979E0",
                qpc.QuadPart, callerRva,
                callerRva == 0x98924u ? "CALL_98924" :
                    (callerRva == 0x992ACu ? "CALL_992AC" : "UNEXPECTED_CALLER"),
                entrySerial, parentAdmission.queueEpochAtEntry,
                OutRunVR::GameSemantic::CurrentQueueNodeEpoch(),
                parentAdmittedAtExit ? 1 : 0, result ? 1 : 0);
        }
        ResultProgressFullParentCallRva = savedFullParentCallRva;
        return result;
    }

    inline static SafetyHookMid StageExtensionEnterHooks[
        std::size(StageExtensionSpraniCalls)]{};
    inline static SafetyHookMid StageExtensionLeaveHooks[
        std::size(StageExtensionSpraniCalls)]{};
    inline static SafetyHookMid StageExtensionPrintEnterHooks[
        std::size(StageExtensionPrintCalls)]{};
    inline static SafetyHookMid StageExtensionPrintLeaveHooks[
        std::size(StageExtensionPrintCalls)]{};
    inline static SafetyHookMid LiveStageExtensionEnterHook{};
    inline static SafetyHookMid LiveStageExtensionLeaveHook{};
    inline static thread_local unsigned StageExtensionDepth = 0;
    inline static thread_local OutRunVR::GameSemantic::RenderScope
        StageExtensionSavedScope = OutRunVR::GameSemantic::RenderScope::None;
    inline static thread_local std::array<SpriteNode*, Game::SpritePriorityCount>
        StageExtensionBefore{};
    inline static thread_local std::array<SpriteNode*, Game::SpritePriorityCount>
        StageExtensionRootsBefore{};
    inline static thread_local std::uint64_t StageExtensionCompleted = 0;
    // Keep the original +TIME source's entry admission across all five E8
    // parents. A desktop-to-VR toggle or a queued reentrant call must never
    // publish that earlier source as an OpenXR HUD owner on return.
    inline static thread_local OutRunVR::StageExtension::SourceAdmission
        StageExtensionAdmission{};
    // Bracket both immediate numeric glyph draws and the original sprite
    // producer. A previous queue node's ScreenHud/World scope must not
    // override the current exact +TIME source when it rasterizes directly.
    inline static thread_local std::optional<
        OutRunVR::GameSemantic::ScopedExactProducerSemantic>
        StageExtensionDirectDrawOwner;

    static void StageExtensionEnter(safetyhook::Context&)
    {
        if (StageExtensionDepth++ != 0)
            return;
        StageTimeLiveTicket = 0;
        // QueueRenderActive() is the original node dispatcher predicate
        // (SpriteQueueDepth != 0). Snapshot that admission at source
        // entry; the live depth guard remains at direct GPU ownership.
        StageExtensionAdmission = {
            Settings::VREnabled,
            !OutRunVR::GameSemantic::QueueRenderActive(),
            OutRunVR::GameSemantic::CurrentQueueNodeEpoch()
        };
        StageTimeLiveAdmission = StageExtensionAdmission;
        // The original E8 may execute while VR is disabled. In that case,
        // do not snapshot or later label desktop glyphs as ScreenHud if the
        // user enables VR before the CALL returns. Reentrant queue draws
        // also retain their existing authoritative per-node owner.
        if (StageExtensionAdmission.mayBeginDirect())
        {
            StageExtensionEntrySerial =
                OutRunVR::GameSemantic::SpriteNodeSemanticNextSerial.load(
                    std::memory_order_acquire);
            for (int p = 0; p < Game::SpritePriorityCount; ++p)
            {
                SpriteNode* root = Game::sprite_prio_root[p];
                StageExtensionRootsBefore[p] = root;
                StageExtensionBefore[p] = root ? root->tail_4 : nullptr;
            }
        }
        else
        {
            StageExtensionEntrySerial = 0;
            StageExtensionRootsBefore = {};
            StageExtensionBefore = {};
        }
        // These five exact +TIME source E8 CALLs can synchronously draw text as
        // well as enqueue sprites. Post-call node tags only cover the latter.
        // Scope only this exact source call, never the shared text renderer.
        StageExtensionSavedScope = OutRunVR::GameSemantic::CurrentScope;
        // Keep the original live VR/queue admission at the direct GPU
        // entrance as well as the earlier source ticket. The second test
        // closes a reentrant toggle between snapshot and owner creation.
        bool stageAdmittedAfterFlush = false;
        if (Settings::VREnabled &&
            OutRunVR::GameSemantic::SpriteQueueDepth == 0 &&
            StageExtensionAdmission.mayBeginDirect())
        {
            // Immediate +TIME numerals must not consume a prior queued
            // world's pending Draw token. Shield it until this original
            // E8 caller returns, and carry the exact same source identity
            // as the separately tagged deferred sprani/number siblings.
            // ScopedExactProducerSemantic restores the previous scope,
            // pending Draw and direct producer on every return path.
            // Unlike a queued node, the original numeric +TIME E8 can
            // submit D3DX work synchronously. Any *proven* preexisting
            // homogeneous batch belongs to the outgoing producer; flush it
            // before the new ScreenHud scope can relabel its GPU submission.
            // Previous native Flush may reenter the queue: re-check the
            // original admission immediately after the drain callback.
            stageAdmittedAfterFlush = StageExtensionAdmission.admitAfterDrain(
                [] { FlushD3DXBeforeDirectStageSource(); },
                [] {
                    return OutRunVR::StageExtension::LiveSource{
                        Settings::VREnabled,
                        OutRunVR::GameSemantic::SpriteQueueDepth == 0,
                        OutRunVR::GameSemantic::CurrentQueueNodeEpoch()
                    };
                });
            if (stageAdmittedAfterFlush)
            {
                if (++StageTimeTicketSerial == 0)
                    ++StageTimeTicketSerial;
                StageTimeLiveTicket = StageTimeTicketSerial;
                StageExtensionDirectDrawOwner.emplace(
                    OutRunVR::GameSemantic::RenderScope::ScreenHud,
                    nullptr, true,
                    OutRunVR::GameSemantic::ProducerToken::StageExtensionTime);
            }
        }
        if (Settings::VRTelemetry)
        {
            unsigned snapshotPriorities = 0;
            for (int p = 0; p < Game::SpritePriorityCount; ++p)
                if (StageExtensionRootsBefore[p])
                    ++snapshotPriorities;
            static std::atomic<std::uint64_t> stageSourceEntries{0};
            const auto n = stageSourceEntries.fetch_add(
                1, std::memory_order_relaxed) + 1;
            spdlog::info(
                    "VR TRACE PLUS_TIME SOURCE ENTRY: family={} sample={} state={} mode={} "
                    "vr={} queueActive={} mayBegin={} admittedAfterDrain={} "
                    "ticket={} entrySerial={} entryEpoch={} liveEpoch={} "
                    "snapshotPriorities={} scope={} producer={}",
                    StageExtensionLiveNaviSource ? "LIVE_NAVI" : "GOAL_RESULT_PANEL_LEGACY",
                    n,
                    Game::current_mode ? static_cast<int>(*Game::current_mode) : -1,
                    Game::game_mode ? *Game::game_mode : -1,
                    Settings::VREnabled ? 1 : 0,
                    OutRunVR::GameSemantic::QueueRenderActive() ? 1 : 0,
                    StageExtensionAdmission.mayBeginDirect() ? 1 : 0,
                    stageAdmittedAfterFlush ? 1 : 0,
                    StageTimeLiveTicket, StageExtensionEntrySerial,
                    StageExtensionAdmission.queueEpochAtEntry,
                    OutRunVR::GameSemantic::CurrentQueueNodeEpoch(),
                    snapshotPriorities,
                    OutRunVR::GameSemantic::Name(
                        OutRunVR::GameSemantic::EffectiveScope()),
                    OutRunVR::GameSemantic::Name(
                        OutRunVR::GameSemantic::CurrentRenderProducerToken()));
        }
        if (Settings::VRTelemetry)
        {
            for (int p = 0; p < Game::SpritePriorityCount; ++p)
                spdlog::info(
                    "VR TRACE PLUS_TIME QUEUE ENTRY FULL: priority={} root=0x{:X} "
                    "tail=0x{:X} entrySerial={} entryEpoch={} ticket={} admittedAfterDrain={}",
                    p,
                    reinterpret_cast<std::uintptr_t>(StageExtensionRootsBefore[p]),
                    reinterpret_cast<std::uintptr_t>(StageExtensionBefore[p]),
                    StageExtensionEntrySerial,
                    StageExtensionAdmission.queueEpochAtEntry,
                    StageTimeLiveTicket, stageAdmittedAfterFlush ? 1 : 0);
        }
    }

    static void StageExtensionLeave(safetyhook::Context&)
    {
        if (!StageExtensionDepth || --StageExtensionDepth != 0)
            return;
        // Guard BOTH queued +TIME sprani and direct numeral batch ownership.
        // The source may toggle VR or reenter the renderer during the E8:
        // only an unchanged, direct VR source is eligible for eye semantics.
        // Unknown or mixed native D3DX buffers still use their original End.
        const std::uint64_t sourceTicket = StageTimeLiveTicket;
        const std::uint64_t currentEpoch =
            OutRunVR::GameSemantic::CurrentQueueNodeEpoch();
        const bool outsideQueue =
            OutRunVR::GameSemantic::SpriteQueueDepth == 0;
        const bool admitted = sourceTicket != 0 &&
            StageExtensionAdmission.mayPublish(
                Settings::VREnabled, outsideQueue, currentEpoch);
        unsigned changedPriorities = 0;
        if (Settings::VRTelemetry && admitted)
        {
            for (int p = 0; p < Game::SpritePriorityCount; ++p)
            {
                SpriteNode* root = Game::sprite_prio_root[p];
                SpriteNode* after = root ? root->tail_4 : nullptr;
                if (after && after != StageExtensionBefore[p])
                    ++changedPriorities;
            }
        }
        if (admitted)
        {
            // AUTO 01504: a rebuilt current root can interpose an untagged
            // foreign node between the old +TIME tail and current terminal
            // tail. Do not grant StageExtensionTime from reachability alone.
            // +TIME queued ownership therefore requires the original root to
            // remain stable; direct D3DX ownership and PR151's four physical
            // API coverage remain unchanged.
            TagAppendedNodes(StageExtensionBefore,
                OutRunVR::GameSemantic::RenderScope::ScreenHud,
                OutRunVR::GameSemantic::ProducerToken::StageExtensionTime,
                nullptr, &StageExtensionRootsBefore, StageExtensionEntrySerial);
            FlushD3DXAtDirectStageSourceExit();
        }
        else
        {
            RevokeD3DXDirectStageTicket(sourceTicket);
        }
        const auto stageScopeAtExit =
            OutRunVR::GameSemantic::EffectiveScope();
        const auto stageProducerAtExit =
            OutRunVR::GameSemantic::CurrentRenderProducerToken();
        // Always restore the exact direct-draw queue cursor/anchor even if
        // VR enablement changes inside the original +TIME E8 call.
        StageExtensionDirectDrawOwner.reset();
        StageTimeLiveTicket = 0;
        StageTimeLiveAdmission = {};
        OutRunVR::GameSemantic::CurrentScope = StageExtensionSavedScope;
        StageExtensionSavedScope =
            OutRunVR::GameSemantic::RenderScope::None;
        const auto hit = ++StageExtensionCompleted;
        const auto resetTrace = OutRunVR::D3D9ResetTrace::Read();
        if (Settings::VRTelemetry)
            spdlog::info(
                "VR TRACE PLUS_TIME SOURCE EXIT: family={} calls={} gameState={} mode={} "
                "exactScope={} admitted={} reason={} ticket={} entrySerial={} "
                "entryEpoch={} currentEpoch={} changedPriorities={} "
                "queueActive={} scopeAtExit={} producerAtExit={} "
                "resetEpoch={} resetQpc={} resetFlags=0x{:X} resetSnapshotStable={}",
                StageExtensionLiveNaviSource ? "LIVE_NAVI" : "GOAL_RESULT_PANEL_LEGACY",
                hit,
                Game::current_mode ? static_cast<int>(*Game::current_mode) : -1,
                Game::game_mode ? *Game::game_mode : -1,
                admitted ? "SCREEN_HUD" : "NONE", admitted,
                admitted ? "ok" :
                    !StageExtensionAdmission.vrAtEntry ? "vr-disabled-at-entry" :
                    !StageExtensionAdmission.outsideQueueAtEntry ? "queue-at-entry" :
                    !Settings::VREnabled ? "vr-disabled-at-leave" :
                    !outsideQueue ? "queue-at-leave" :
                    currentEpoch != StageExtensionAdmission.queueEpochAtEntry ?
                        "queue-epoch-changed" : "pre-flush-rejected",
                sourceTicket, StageExtensionEntrySerial,
                StageExtensionAdmission.queueEpochAtEntry,
                currentEpoch, changedPriorities,
                OutRunVR::GameSemantic::QueueRenderActive() ? 1 : 0,
                OutRunVR::GameSemantic::Name(stageScopeAtExit),
                OutRunVR::GameSemantic::Name(stageProducerAtExit),
                resetTrace.resetSerial, resetTrace.qpc, resetTrace.flags,
                resetTrace.readStable ? 1 : 0);
        if (Settings::VRTelemetry)
        {
            for (int p = 0; p < Game::SpritePriorityCount; ++p)
            {
                SpriteNode* root = Game::sprite_prio_root[p];
                SpriteNode* after = root ? root->tail_4 : nullptr;
                spdlog::info(
                    "VR TRACE PLUS_TIME QUEUE EXIT FULL: priority={} "
                    "entryRoot=0x{:X} entryTail=0x{:X} exitRoot=0x{:X} exitTail=0x{:X} "
                    "changed={} entrySerial={} entryEpoch={} exitEpoch={} ticket={} admitted={}",
                    p,
                    reinterpret_cast<std::uintptr_t>(StageExtensionRootsBefore[p]),
                    reinterpret_cast<std::uintptr_t>(StageExtensionBefore[p]),
                    reinterpret_cast<std::uintptr_t>(root),
                    reinterpret_cast<std::uintptr_t>(after),
                    after && after != StageExtensionBefore[p] ? 1 : 0,
                    StageExtensionEntrySerial,
                    StageExtensionAdmission.queueEpochAtEntry,
                    currentEpoch, sourceTicket, admitted ? 1 : 0);
            }
        }
        StageExtensionBefore = {};
        StageExtensionRootsBefore = {};
        StageExtensionEntrySerial = 0;
        StageExtensionAdmission = {};
    }

    static void LiveStageExtensionEnter(safetyhook::Context& ctx)
    {
        StageExtensionLiveNaviSource = true;
        if (Settings::VRTelemetry)
            spdlog::info(
                "VR TRACE PLUS_TIME LIVE NAVI ENTRY: callRva=0xBD217 target=0xB9320 leaveRva=0xBD221 gameState={} mode={}",
                Game::current_mode ? static_cast<int>(*Game::current_mode) : -1,
                Game::game_mode ? *Game::game_mode : -1);
        StageExtensionEnter(ctx);
    }

    static void LiveStageExtensionLeave(safetyhook::Context& ctx)
    {
        StageExtensionLeave(ctx);
        if (Settings::VRTelemetry)
            spdlog::info(
                "VR TRACE PLUS_TIME LIVE NAVI EXIT: leaveRva=0xBD221");
        StageExtensionLiveNaviSource = false;
    }

    // The original GOAL animations print the large white record and
    // intermediate stage text through *21* exact EXE E8 calls into
    // sub_4B9200, not just the two 0x2D200 progress percentage calls.
    // No shared-function detour: bracket ONLY the exact original E8
    // parents, so a completed GOAL or another screen cannot inherit tags.
    inline static SafetyHookMid ResultTextEnterHooks[
        std::size(ResultTextB9200Calls)]{};
    inline static SafetyHookMid ResultTextLeaveHooks[
        std::size(ResultTextB9200Calls)]{};
    inline static thread_local unsigned ResultTextDepth = 0;
    inline static thread_local OutRunVR::GameSemantic::RenderScope
        ResultTextSavedScope = OutRunVR::GameSemantic::RenderScope::None;
    inline static thread_local std::array<SpriteNode*, Game::SpritePriorityCount>
        ResultTextBefore{};
    inline static thread_local std::array<SpriteNode*, Game::SpritePriorityCount>
        ResultTextRootsBefore{};
    inline static thread_local std::uint64_t ResultTextEntrySerial = 0;
    inline static thread_local std::uint64_t ResultTextCompleted = 0;

    static void ResultTextEnter(safetyhook::Context&)
    {
        if (ResultTextDepth++ != 0)
            return;
        ResultTextEntrySerial =
            OutRunVR::GameSemantic::SpriteNodeSemanticNextSerial.load(
                std::memory_order_acquire);
        for (int p = 0; p < Game::SpritePriorityCount; ++p)
        {
            SpriteNode* root = Game::sprite_prio_root[p];
            ResultTextRootsBefore[p] = root;
            ResultTextBefore[p] = root ? root->tail_4 : nullptr;
        }
        // Exact 21 B9200 parent calls also need source-time ownership for
        // immediate graphics, independent of later queued-node provenance.
        ResultTextSavedScope = OutRunVR::GameSemantic::CurrentScope;
        if (Settings::VREnabled)
            OutRunVR::GameSemantic::CurrentScope =
                OutRunVR::GameSemantic::RenderScope::ScreenHud;
    }

    static void ResultTextLeave(safetyhook::Context&)
    {
        if (!ResultTextDepth || --ResultTextDepth != 0)
            return;
        TagAppendedNodes(ResultTextBefore,
            OutRunVR::GameSemantic::RenderScope::ScreenHud,
            OutRunVR::GameSemantic::ProducerToken::ResultTextB9200,
            nullptr, &ResultTextRootsBefore, ResultTextEntrySerial);
        // Restore the exact previous scope without relying on a live VR flag.
        OutRunVR::GameSemantic::CurrentScope = ResultTextSavedScope;
        ResultTextSavedScope =
            OutRunVR::GameSemantic::RenderScope::None;
        const auto hit = ++ResultTextCompleted;
        if (Settings::VRTelemetry && (hit & (hit - 1u)) == 0)
            spdlog::info(
                "VR P0 RESULT TEXT B9200: calls={} state={} mode={} exactScope=SCREEN_HUD",
                hit,
                Game::current_mode ? static_cast<int>(*Game::current_mode) : -1,
                Game::game_mode ? *Game::game_mode : -1);
        ResultTextBefore = {};
        ResultTextRootsBefore = {};
        ResultTextEntrySerial = 0;
    }

	// R74 original GOAL helpers have the verified zero-argument void ABI.
	// Preserve the original call, then tag all its newly queued siblings.
	using GoalTimeHelperFn = void(__cdecl*)();
	static void GoalTime_TagHelper(int helperRva)
	{
        auto original = reinterpret_cast<GoalTimeHelperFn>(
            Module::exe_ptr(helperRva));
        const auto producer = helperRva == 0xBE020
            ? OutRunVR::GameSemantic::ProducerToken::GoalTime020
            : (helperRva == 0xBE150
                ? OutRunVR::GameSemantic::ProducerToken::GoalTime150
                : OutRunVR::GameSemantic::ProducerToken::GoalTimeHelper);

        const auto resetTrace = OutRunVR::D3D9ResetTrace::Read();

        // The exact GOAL time/title helper is a direct source only when it
        // enters outside the native SpriteNode queue. A preceding D3DX Flush
        // can reenter the queue or advance its selection epoch, so admission
        // must survive that drain before this helper can own GPU/queued output.
        const OutRunVR::GoalProgress::SourceAdmission admission{
            Settings::VREnabled,
            ResultPresentationState(),
            !OutRunVR::GameSemantic::QueueRenderActive(),
            OutRunVR::GameSemantic::CurrentQueueNodeEpoch()
        };
        if (!admission.mayBeginDirect())
        {
            original();
            return;
        }

        FlushD3DXBeforeDirectGoalSource();
        const bool admittedAfterDrain = admission.mayPublish(
            Settings::VREnabled,
            ResultPresentationState(),
            !OutRunVR::GameSemantic::QueueRenderActive(),
            OutRunVR::GameSemantic::CurrentQueueNodeEpoch());
        if (!admittedAfterDrain)
        {
            if (Settings::VRTelemetry)
                spdlog::info(
                    "VR TRACE GOAL_TIME SOURCE: helperRva=0x{:X} producer={} "
                    "admittedAfterDrain=0 entryEpoch={} liveEpoch={} queueActive={} "
                    "resetEpoch={} resetFlags=0x{:X} resetSnapshotStable={} action=NATIVE_ORIGINAL_ONCE",
                    helperRva,
                    OutRunVR::GameSemantic::Name(producer),
                    admission.queueEpochAtEntry,
                    OutRunVR::GameSemantic::CurrentQueueNodeEpoch(),
                    OutRunVR::GameSemantic::QueueRenderActive() ? 1 : 0,
                    resetTrace.resetSerial, resetTrace.flags,
                    resetTrace.readStable ? 1 : 0);
            original();
            return;
        }

        // Freeze the queue boundary AFTER the outgoing batch drain. Nodes
        // created by a reentrant Flush can no longer be tagged as GOAL time.
		std::array<SpriteNode*, Game::SpritePriorityCount> before{};
        std::array<SpriteNode*, Game::SpritePriorityCount> rootsBefore{};
        const auto entrySerial =
            OutRunVR::GameSemantic::SpriteNodeSemanticNextSerial.load(
                std::memory_order_acquire);
		for (int prio = 0; prio < Game::SpritePriorityCount; ++prio)
		{
			SpriteNode* root = Game::sprite_prio_root[prio];
            rootsBefore[prio] = root;
			before[prio] = root ? root->tail_4 : nullptr;
		}

        if (Settings::VRTelemetry)
        {
            LARGE_INTEGER qpc{};
            QueryPerformanceCounter(&qpc);
            for (int p = 0; p < Game::SpritePriorityCount; ++p)
                spdlog::info(
                    "VR TRACE GOAL_TIME QUEUE ENTRY FULL: qpc={} helperRva=0x{:X} "
                    "producer={} priority={} root=0x{:X} tail=0x{:X} "
                    "entrySerial={} entryEpoch={} resetEpoch={}",
                    qpc.QuadPart, helperRva,
                    OutRunVR::GameSemantic::Name(producer), p,
                    reinterpret_cast<std::uintptr_t>(rootsBefore[p]),
                    reinterpret_cast<std::uintptr_t>(before[p]),
                    entrySerial, admission.queueEpochAtEntry,
                    resetTrace.resetSerial);
        }

        bool admittedAtExit = false;
        {
            OutRunVR::GameSemantic::ScopedExactProducerSemantic owner(
                OutRunVR::GameSemantic::RenderScope::ScreenHud,
                nullptr, true, producer);
            original(); // exact original helper once

            admittedAtExit = admission.mayPublish(
                Settings::VREnabled,
                ResultPresentationState(),
                !OutRunVR::GameSemantic::QueueRenderActive(),
                OutRunVR::GameSemantic::CurrentQueueNodeEpoch());
            if (admittedAtExit)
            {
                TagAppendedNodes(before,
                    OutRunVR::GameSemantic::RenderScope::ScreenHud, producer,
                    nullptr, &rootsBefore, entrySerial);
                FlushD3DXAtDirectGoalSourceExit();
            }
        }

        if (Settings::VRTelemetry)
            spdlog::info(
                "VR TRACE GOAL_TIME SOURCE: helperRva=0x{:X} producer={} "
                "admittedAfterDrain=1 admittedAtExit={} entrySerial={} "
                "entryEpoch={} exitEpoch={} queueActive={} "
                "resetEpoch={} resetQpc={} resetFlags=0x{:X} resetSnapshotStable={} "
                "contract=GOAL_DRAIN_REVALIDATE_V1 verifier=FALLBACK_SPLIT",
                helperRva,
                OutRunVR::GameSemantic::Name(producer),
                admittedAtExit ? 1 : 0, entrySerial,
                admission.queueEpochAtEntry,
                OutRunVR::GameSemantic::CurrentQueueNodeEpoch(),
                OutRunVR::GameSemantic::QueueRenderActive() ? 1 : 0,
                resetTrace.resetSerial, resetTrace.qpc, resetTrace.flags,
                resetTrace.readStable ? 1 : 0);
        if (Settings::VRTelemetry)
        {
            LARGE_INTEGER qpc{};
            QueryPerformanceCounter(&qpc);
            const auto exitEpoch =
                OutRunVR::GameSemantic::CurrentQueueNodeEpoch();
            for (int p = 0; p < Game::SpritePriorityCount; ++p)
            {
                SpriteNode* root = Game::sprite_prio_root[p];
                SpriteNode* tail = root ? root->tail_4 : nullptr;
                spdlog::info(
                    "VR TRACE GOAL_TIME QUEUE EXIT FULL: qpc={} helperRva=0x{:X} "
                    "producer={} priority={} entryRoot=0x{:X} entryTail=0x{:X} "
                    "exitRoot=0x{:X} exitTail=0x{:X} changed={} "
                    "entrySerial={} entryEpoch={} exitEpoch={} admitted={}",
                    qpc.QuadPart, helperRva,
                    OutRunVR::GameSemantic::Name(producer), p,
                    reinterpret_cast<std::uintptr_t>(rootsBefore[p]),
                    reinterpret_cast<std::uintptr_t>(before[p]),
                    reinterpret_cast<std::uintptr_t>(root),
                    reinterpret_cast<std::uintptr_t>(tail),
                    tail && tail != before[p] ? 1 : 0,
                    entrySerial, admission.queueEpochAtEntry,
                    exitEpoch, admittedAtExit ? 1 : 0);
            }
        }
	}
	static void __cdecl GoalTime_Help020() { GoalTime_TagHelper(0xBE020); }
	static void __cdecl GoalTime_Help150() { GoalTime_TagHelper(0xBE150); }

    // Original vehicle Calc3D2D rank, clipped digits and rival markers:
    // a rebuilt queue or nested source must not inherit a foreign anchor.
    struct VehicleRankQueueFixture { VehicleRankQueueFixture* next_0 = nullptr; };
    static constexpr bool TestVehicleRankNestedQueueOwnership() noexcept
    {
        using OutRunVR::SpriteQueue::FirstVerifiedAppendedNodeOnStableRoot;
        using OutRunVR::GameSemantic::PreserveNestedExactSpriteOwner;
        using OutRunVR::GameSemantic::ProducerToken;
        VehicleRankQueueFixture root{}, oldTail{}, sprite{}, digit{},
            replacementRoot{};
        root.next_0 = &oldTail;
        oldTail.next_0 = &sprite;
        sprite.next_0 = &digit;
        if (FirstVerifiedAppendedNodeOnStableRoot(
                &root, &root, &oldTail, &digit, 4) != &sprite)
            return false; // sprite and digit siblings belong to same car
        replacementRoot.next_0 = &oldTail;
        if (FirstVerifiedAppendedNodeOnStableRoot(
                &root, &replacementRoot, &oldTail, &digit, 4))
            return false; // reused tail, replacement priority root
        root.next_0 = &sprite;
        if (FirstVerifiedAppendedNodeOnStableRoot(
                &root, &root, &oldTail, &digit, 4))
            return false; // detached old tail
        return PreserveNestedExactSpriteOwner(
                   ProducerToken::ResultProgress,
                   ProducerToken::RankMarkerSprani, 12, 11) &&
               PreserveNestedExactSpriteOwner(
                   ProducerToken::StageExtensionTime,
                   ProducerToken::RankMarkerClipSprite, 12, 12) &&
               PreserveNestedExactSpriteOwner(
                   ProducerToken::RankMarkerClipSprite,
                   ProducerToken::RivalMarkerSprani, 14, 12) &&
               !PreserveNestedExactSpriteOwner(
                   ProducerToken::RankMarkerSprani,
                   ProducerToken::RankMarkerSprani, 14, 12) &&
               !PreserveNestedExactSpriteOwner(
                   ProducerToken::ResultProgress,
                   ProducerToken::RivalMarkerSprani, 10, 12) &&
               !PreserveNestedExactSpriteOwner(
                   ProducerToken::ResultProgress,
                   ProducerToken::RivalMarkerSprani, 14, 0);
    }
	static int __cdecl RankMarker_sprani(uint32_t spriteId, float x, float y, int a4, int a5, float alpha)
	{
        // Evaluate the constexpr fixture inside the complete class member.
        static_assert(TestVehicleRankNestedQueueOwnership(),
            "Rank marker source/queue lifetime must reject foreign nested owners");
        // Preserve this native source's registration boundary: a nested
        // exact producer must retain its newer SpriteNode stereo owner.
        const auto entrySerial =
            OutRunVR::GameSemantic::SpriteNodeSemanticNextSerial.load(
                std::memory_order_acquire);
		std::array<SpriteNode*, Game::SpritePriorityCount> tailsBefore{};
        std::array<SpriteNode*, Game::SpritePriorityCount> rootsBefore{};
		for (int prio = 0; prio < Game::SpritePriorityCount; ++prio)
		{
			SpriteNode* root = Game::sprite_prio_root[prio];
            rootsBefore[prio] = root;
			tailsBefore[prio] = root ? root->tail_4 : nullptr;
		}

		// Freeze this vehicle's exact Calc3D2D anchor before the original
		// sprani call can nest another producer or mutate thread-local state.
		// Both the synchronous draw and every queued sibling use this snapshot.
		const auto projectedAnchor = RankMarkerProjectedInfo;
		OutRunVR::GameSemantic::RenderScope scope{};
		const OutRunVR::GameSemantic::ProjectedMarkerInfo* marker = nullptr;
		if (RankMarkerSubScreenHudDepth != 0 &&
            !projectedAnchor.valid)
		{
			scope = OutRunVR::GameSemantic::RenderScope::ScreenHud;
		}
		else
		{
			const bool projected = projectedAnchor.valid;
			scope = projected
				? OutRunVR::GameSemantic::RenderScope::ProjectedWorldMarker2D
				: OutRunVR::GameSemantic::RenderScope::WorldBillboard;
			marker = projected ? &projectedAnchor : nullptr;
		}
        const bool projectedVehicleRank =
            scope == OutRunVR::GameSemantic::RenderScope::ProjectedWorldMarker2D;
        // 2026-10-20 HMD report: rank digits still appear detached and the
        // sampled Calc3D2D edge had navipubDepth=1/projectedValid=0.
        // That is a valid HUD suppression, not proof that ALL vehicle
        // markers lost their anchor. Attribute each actual rank sprite
        // before deciding whether to alter the 3D projection route.
        if (Settings::VREnabled && Settings::VRTelemetry)
        {
            static thread_local std::uint64_t rankSpriteCalls = 0;
            const auto n = ++rankSpriteCalls;
            if (n <= 8 || (n & (n - 1)) == 0)
                spdlog::info(
                    "VR RANK PHYSICAL PRODUCER: hits={} navipub={} "
                    "anchorValid={} ordinalCant={} projected={} "
                    "sourceViewZ={} spriteId={}",
                    n, RankMarkerSubScreenHudDepth,
                    projectedAnchor.valid ? 1 : 0,
                    projectedAnchor.exactOrdinalEyeCant ? 1 : 0,
                    projectedVehicleRank ? 1 : 0,
                    projectedAnchor.viewZ, spriteId);
        }
        if (RankMarkerSubScreenHudDepth == 0)
            OutRunVR::GameSemantic::NoteProjectedMarkerProbe(
                OutRunVR::GameSemantic::ProducerToken::RankMarkerSprani,
                OutRunVR::GameSemantic::ProjectedMarkerProbeStage::Producer,
                projectedAnchor.valid);
        const int anchorLiftY = Settings::VRRankDesktopLift.get()
            ? OutRunVR::RankMarker::VehicleAnchorDesktopLiftPixels(
                Settings::VREnabled, projectedVehicleRank)
            : 0;

        // Scope the actual original draw AFTER determining NaviPub vs
        // vehicle owner; this preserves the historical precedence contract.
        // Post-call SpriteNode tagging remains necessary for queued siblings.
        int result = 0;
        {
            OutRunVR::GameSemantic::ScopedExactProducerSemantic producerScope(
                scope, marker, Settings::VREnabled,
                OutRunVR::GameSemantic::ProducerToken::RankMarkerSprani);
            result = Game::sprani_play_ae_auth_alpha(
                spriteId, x + RankMarkerFracX,
                y + RankMarkerFracY + float(anchorLiftY),
                a4, a5, alpha);
        }

		// These four exact producer callsites own the vehicle-relative rank
		// markers. Prefer the recovered Calc3D2D anchor; retain the current
		// strict WorldBillboard path as a fail-soft fallback if capture is absent.
		// A sprani producer normally emits one sprite, but can queue an
		// animated or masked sibling. Every node appended by this exact CALL
		// belongs to the same rank marker, not just the final priority tail.
		// A rebuilt priority root can reattach the old tail at the same
        // address: never stamp a foreign vehicle's projected sprite.
		TagAppendedNodes(tailsBefore, scope,
			OutRunVR::GameSemantic::ProducerToken::RankMarkerSprani,
            marker, &rootsBefore, entrySerial);
		return result;
	}

	// 4th place onward is spelled out from digit sprites drawn by
	// put_clip_sprite, which takes its position as int. It converts that to
	// float when filling in the sprite it queues, so the fraction goes back on
	// there instead.
	static int __cdecl RankMarker_putClipSprite(
		int xstnum, int x, int y, uint32_t flags, float priority, uint32_t color)
	{
        // Preserve this native source's registration boundary: a nested
        // exact producer must retain its newer SpriteNode stereo owner.
        const auto entrySerial =
            OutRunVR::GameSemantic::SpriteNodeSemanticNextSerial.load(
                std::memory_order_acquire);
		std::array<SpriteNode*, Game::SpritePriorityCount> tailsBefore{};
        std::array<SpriteNode*, Game::SpritePriorityCount> rootsBefore{};
		for (int prio = 0; prio < Game::SpritePriorityCount; ++prio)
		{
			SpriteNode* root = Game::sprite_prio_root[prio];
            rootsBefore[prio] = root;
			tailsBefore[prio] = root ? root->tail_4 : nullptr;
		}
		// Preserve the same per-car anchor through direct draw and post-call
		// queue tagging, even if a nested producer updates the live TLS state.
		const auto projectedAnchor = RankMarkerProjectedInfo;
        // Snapshot this vehicle's fractional screen position before the
        // original producer can reenter and change its thread-local owner.
        const float frozenFractionX = RankMarkerFracX;
        const float frozenFractionY = RankMarkerFracY;
        const bool projected = projectedAnchor.valid;
        // Exact car-depth evidence wins over a broad NaviPub UI wrapper;
        // invalid/absent world input continues on native ScreenHud.
        const bool screenHud =
            RankMarkerSubScreenHudDepth != 0 && !projected;
        const int anchorLiftY = Settings::VRRankDesktopLift.get()
            ? OutRunVR::RankMarker::VehicleAnchorDesktopLiftPixels(
                Settings::VREnabled, projected)
            : 0;
        if (!screenHud)
            OutRunVR::GameSemantic::NoteProjectedMarkerProbe(
                OutRunVR::GameSemantic::ProducerToken::RankMarkerClipSprite,
                OutRunVR::GameSemantic::ProjectedMarkerProbeStage::Producer,
                projectedAnchor.valid);
		const auto scope = screenHud
			? OutRunVR::GameSemantic::RenderScope::ScreenHud
			: (projected
				? OutRunVR::GameSemantic::RenderScope::ProjectedWorldMarker2D
				: OutRunVR::GameSemantic::RenderScope::WorldBillboard);
        int result = 0;
        {
            OutRunVR::GameSemantic::ScopedExactProducerSemantic producerScope(
                scope, projected ? &projectedAnchor : nullptr, Settings::VREnabled,
                OutRunVR::GameSemantic::ProducerToken::RankMarkerClipSprite);
            result = Game::put_clip_sprite(
                xstnum, x, y + anchorLiftY, flags, priority, color);
        }

		// put_clip_sprite normally queues one glyph. If an animation/mask
		// expands it to sibling nodes (even at another priority), every child
		// needs the original fractional offset and the same spatial owner.
		for (int prio = 0; prio < Game::SpritePriorityCount; ++prio)
		{
			SpriteNode* root = Game::sprite_prio_root[prio];
			SpriteNode* tailAfter = root ? root->tail_4 : nullptr;
			if (!root || !tailAfter || tailAfter == tailsBefore[prio])
				continue;
			// The original clip producer can rebuild this priority list.
			// The old tail is a snapshot, NOT owned memory: prove it is
			// still reachable from the live root before touching siblings.
			// Restore every proven kind-0/1 child's original Calc3D2D
			// fraction, then register the SAME live children below.
			OutRunVR::RankMarker::RestoreAppendedRankFractions(
                rootsBefore[prio], root, tailsBefore[prio],
                tailAfter, Game::SpriteNodeMax,
                frozenFractionX, frozenFractionY);
		}
		TagAppendedNodes(tailsBefore, scope,
			OutRunVR::GameSemantic::ProducerToken::RankMarkerClipSprite,
            projected ? &projectedAnchor : nullptr,
            &rootsBefore, entrySerial);
		return result;
	}

	using DispRankFirstSpraniFn = int(__cdecl*)(uint32_t, float, float, int, int);
	static int __cdecl DispRankFirst_sprani(
		uint32_t spriteId, float x, float y, int a4, int a5)
	{
		std::array<SpriteNode*, Game::SpritePriorityCount> before{};
		std::array<SpriteNode*, Game::SpritePriorityCount> rootsBefore{};
		for (int prio = 0; prio < Game::SpritePriorityCount; ++prio)
		{
			SpriteNode* root = Game::sprite_prio_root[prio];
			rootsBefore[prio] = root;
			before[prio] = root ? root->tail_4 : nullptr;
		}
		auto original = reinterpret_cast<DispRankFirstSpraniFn>(
			Module::exe_ptr(0x29530));
		const int result = original(spriteId, x, y, a4, a5);
		// Keep the original first position (kind_C=1) and any animated
		// siblings on the same finite ScreenHud plane as eight kind-0 clips.
		TagAppendedNodes(before,
			OutRunVR::GameSemantic::RenderScope::ScreenHud,
			OutRunVR::GameSemantic::ProducerToken::DispRankFirst,
			nullptr, &rootsBefore);
		return result;
	}

	static int ExactScreenHud_putClipSpriteOwned(
		int xstnum, int x, int y, uint32_t flags,
		float priority, uint32_t color,
		OutRunVR::GameSemantic::ProducerToken producer)
	{
		std::array<SpriteNode*, Game::SpritePriorityCount> tailsBefore{};
        std::array<SpriteNode*, Game::SpritePriorityCount> rootsBefore{};
		for (int prio = 0; prio < Game::SpritePriorityCount; ++prio)
		{
			SpriteNode* root = Game::sprite_prio_root[prio];
            rootsBefore[prio] = root;
			tailsBefore[prio] = root ? root->tail_4 : nullptr;
		}
		// The exact ESC producer can reenter the game and switch out of VR
		// or leave the pause state before its native queued siblings appear.
		// Capture BOTH entry conditions: exit-only classification would hand
		// an unrelated menu/gameplay node the previous pause eye transform.
		const bool pauseArrow = producer ==
			OutRunVR::GameSemantic::ProducerToken::PauseOptionArrow;
		const bool vrAtEntry = Settings::VREnabled;
		const bool pauseAtEntry = Game::current_mode &&
			*Game::current_mode == GameState::STATE_SMPAUSEMENU;
		const int result = Game::put_clip_sprite(
			xstnum, x, y, flags, priority, color);
        if (Settings::VREnabled && Settings::VRHud1080pReference &&
            Settings::VRTelemetry)
        {
            static std::atomic<std::uint64_t> hudFinalSourceReceipts{0};
            const auto hit = hudFinalSourceReceipts.fetch_add(
                1, std::memory_order_relaxed) + 1;
            if (hit <= 64 || (hit & (hit - 1)) == 0)
                spdlog::info(
                    "VR TRACE HUD1080 FINAL SOURCE: hit={} producer={} xstnum={} "
                    "x={} y={} flags=0x{:08X} priority={:.9g} color=0x{:08X} "
                    "nativeResult={} screenScale={:.9g},{:.9g} "
                    "screenRes={:.9g},{:.9g} logicalReference=1920x1080",
                    hit, OutRunVR::GameSemantic::Name(producer), xstnum,
                    x, y, static_cast<unsigned>(flags), priority,
                    static_cast<unsigned>(color), result,
                    Game::screen_scale ? Game::screen_scale->x : 0.0f,
                    Game::screen_scale ? Game::screen_scale->y : 0.0f,
                    Game::screen_resolution ? Game::screen_resolution->x : 0.0f,
                    Game::screen_resolution ? Game::screen_resolution->y : 0.0f);
        }
		if (pauseArrow && !OutRunVrPauseEye::CanTagNativePauseArrow(
			vrAtEntry, Settings::VREnabled, pauseAtEntry,
			Game::current_mode &&
				*Game::current_mode == GameState::STATE_SMPAUSEMENU))
			return result; // original native result/Draw remains authoritative
		// Exact original menu/position/ESC producers can queue siblings.
        // Verify the SAME root and both tails after the native CALL before
        // attaching their ScreenHud owner; detached/rebuilt queues keep the
        // original untagged drawing path and cannot borrow a HUD parent.
		TagAppendedNodes(tailsBefore,
			OutRunVR::GameSemantic::RenderScope::ScreenHud, producer,
            nullptr, &rootsBefore);
		return result;
	}

	static int __cdecl ExactScreenHud_putClipSprite(
		int xstnum, int x, int y, uint32_t flags,
		float priority, uint32_t color)
	{
		return ExactScreenHud_putClipSpriteOwned(xstnum, x, y, flags,
			priority, color,
			OutRunVR::GameSemantic::ProducerToken::ExactScreenHudClipSprite);
	}

	// Exact original ESC arrow E8 sources may synchronously submit D3DX
	// triangles before SpriteNodes are appended/tagged. Isolate only these
	// pause-state calls: deferred nodes keep the existing exact queue owner,
	// while direct Draw observes the same producer and R84 eye transform.
	static int __cdecl PauseOptionArrow_putClipSprite(
		int xstnum, int x, int y, uint32_t flags,
		float priority, uint32_t color)
	{
		if (!Settings::VREnabled || !Game::current_mode ||
			*Game::current_mode != GameState::STATE_SMPAUSEMENU)
			return ExactScreenHud_putClipSprite(
				xstnum, x, y, flags, priority, color);
        // Exact pause arrows may defer their physical D3DX GPU draw beyond
        // this original E8. Never relabel other ScreenHud/menu clips.
        if (!OutRunVR::GameSemantic::QueueRenderActive())
            FlushD3DXBeforeDirectGoalSource();
        OutRunVR::GameSemantic::ScopedExactProducerSemantic directArrowOwner(
            OutRunVR::GameSemantic::RenderScope::ScreenHud, nullptr, true,
            OutRunVR::GameSemantic::ProducerToken::PauseOptionArrow);
        const int result = ExactScreenHud_putClipSpriteOwned(
            xstnum, x, y, flags, priority, color,
            OutRunVR::GameSemantic::ProducerToken::PauseOptionArrow);
        FlushD3DXAtDirectGoalSourceExit();
        return result;
	}

	static int __cdecl RivalMarker_sprani(
		uint32_t spriteId, float x, float y, int a4, int a5, float alpha)
	{
        const auto entrySerial =
            OutRunVR::GameSemantic::SpriteNodeSemanticNextSerial.load(
                std::memory_order_acquire);
		std::array<SpriteNode*, Game::SpritePriorityCount> before{};
        std::array<SpriteNode*, Game::SpritePriorityCount> rootsBefore{};
		for (int prio = 0; prio < Game::SpritePriorityCount; ++prio)
		{
			SpriteNode* root = Game::sprite_prio_root[prio];
            rootsBefore[prio] = root;
			before[prio] = root ? root->tail_4 : nullptr;
		}

		const int result = Game::sprani_play_ae_auth_alpha(
			spriteId, x, y, a4, a5, alpha);
		// R71 HMD evidence binds this exact 0xBB796 producer to the
		// vehicle-relative rival marker. Reuse its proven Calc3D2D anchor when
		// available; fail softly to the current strict WorldBillboard route.
		const auto projectedAnchor = RivalMarkerProjectedInfo;
		// Only the first marker from the matching 0xBB6F5 Calc3D2D producer
		// can consume this anchor. No subsequent vehicle or frame may inherit it.
		RivalMarkerProjectedInfo = {};
		const bool projected = projectedAnchor.valid;
        OutRunVR::GameSemantic::NoteProjectedMarkerProbe(
            OutRunVR::GameSemantic::ProducerToken::RivalMarkerSprani,
            OutRunVR::GameSemantic::ProjectedMarkerProbeStage::Producer,
            projected);
        // Keep the 2026 current-chain safety proof: unlike the historical
        // oldTail->next dereference this tolerates a rebuilt live priority root
        // without reading a detached/recycled node.
		TagAppendedNodes(
			before,
			projected
				? OutRunVR::GameSemantic::RenderScope::ProjectedWorldMarker2D
				: OutRunVR::GameSemantic::RenderScope::WorldBillboard,
			OutRunVR::GameSemantic::ProducerToken::RivalMarkerSprani,
			projected ? &projectedAnchor : nullptr,
            &rootsBefore, entrySerial);
        if (Settings::VREnabled && Settings::VRTelemetry)
        {
            static thread_local std::uint64_t restoredHits = 0;
            const auto n = ++restoredHits;
            if (n <= 8 || (n & (n - 1)) == 0)
                spdlog::info(
                    "VR RIVAL KNOWN-GOOD ORDER RESTORED: hits={} anchorValid={} viewZ={} nativeFirst=1 directGoalFlush=0",
                    n, projected ? 1 : 0, projectedAnchor.viewZ);
        }
		return result;
	}
    // 2026-10-11 Quest3 dumps proved that hooking any canonical
    // original GOAL B9200 E8 return sites can corrupt a legal branch target.
    // Recover the source from its exact return address on the call stack of
    // the ALREADY installed 0x2C808/0x2C9DB glyph wrapper instead.
    // Unknown/FPO-unwind-failed frames use the original glyph path.
    static bool IsOriginalB9200GoalGlyph() noexcept
    {
        // The function-entry wrapper has already authenticated one of the
        // 21 canonical B9200 callers and published an exact direct owner.
        // Prefer that in-process proof so a single unwind failure cannot
        // downgrade queued result glyphs to generic TextGlyphPutSprite.
        const bool exactDirectOwner =
            Settings::VREnabled &&
            GoalResultPresentationState() &&
            !OutRunVR::GameSemantic::QueueRenderActive() &&
            OutRunVR::GameSemantic::EffectiveScope() ==
                OutRunVR::GameSemantic::RenderScope::ScreenHud &&
            OutRunVR::GameSemantic::CurrentRenderProducerToken() ==
                OutRunVR::GameSemantic::ProducerToken::ResultTextB9200;
        if (exactDirectOwner)
            return true;

        // Legacy/source-only fallback: retain canonical return-address stack
        // proof for paths that reach the glyph wrapper without the entry owner.
        return OriginalB9200GoalStackActive();
    }

	using TextGlyphPutSpriteFn = int(__cdecl*)(SPRARGS*, float);
	static int __cdecl TextGlyph_putSprite(SPRARGS* args, float priority)
	{
		// The canonical original EXE's 0x2C808 / 0x2C9DB
		// glyph-generation CALLs both reach put_sprite_ex at 0x2CFE0.
		// Sumo_Printf (including stage/result 0x975EE / 0x97727 /
		// 0x977FB) can emit a group, not just the final priority tail.
        // Capture exact B9200 parent provenance before it can reenter the
        // native glyph routine. Generic text keeps its original fast path.
        const bool exactGoalResult = IsOriginalB9200GoalGlyph();
        const bool pauseFrameGlyph = !exactGoalResult &&
            Settings::VREnabled && Game::current_mode &&
            *Game::current_mode == GameState::STATE_SMPAUSEMENU &&
            !OutRunVR::GameSemantic::QueueRenderActive() &&
            OutRunVR::GameSemantic::CurrentRenderProducerToken() ==
                OutRunVR::GameSemantic::ProducerToken::PauseFrameShell;
        const auto entrySerial = (exactGoalResult || pauseFrameGlyph)
            ? OutRunVR::GameSemantic::SpriteNodeSemanticNextSerial.load(
                std::memory_order_acquire) : 0;
		std::array<SpriteNode*, Game::SpritePriorityCount> tailsBefore{};
        std::array<SpriteNode*, Game::SpritePriorityCount> rootsBefore{};
		for (int prio = 0; prio < Game::SpritePriorityCount; ++prio)
		{
			SpriteNode* root = Game::sprite_prio_root[prio];
            // Every glyph, not only stack-proven GOAL B9200, needs the
            // pre-call root to reject a rebuilt/foreign priority list.
            // The bounded helper never dereferences a detached old tail.
            rootsBefore[prio] = root;
			tailsBefore[prio] = root ? root->tail_4 : nullptr;
		}
        // Only verified original B9200 callers carry the stable-root and
        // nested-serial proof; unverified glyphs retain native fallback.
        const bool directGoalResult = exactGoalResult &&
            !OutRunVR::GameSemantic::QueueRenderActive();
        std::optional<OutRunVR::GameSemantic::ScopedExactProducerSemantic>
            directResultOwner;
        if (directGoalResult)
        {
            // Preserve the PREVIOUS proven D3DX owner before the exact
            // original B9200 GOAL text glyph enters its own GPU batch.
            // Neither unverified callers nor the unsafe +5 E8 midhooks
            // gain ownership of world/GOAL sprites from this handoff.
            FlushD3DXBeforeDirectGoalSource();
            directResultOwner.emplace(
                OutRunVR::GameSemantic::RenderScope::ScreenHud,
                nullptr, true,
                OutRunVR::GameSemantic::ProducerToken::ResultTextB9200);
        }
		auto original = reinterpret_cast<TextGlyphPutSpriteFn>(
			Module::exe_ptr(0x2CFE0));
		const int result = original(args, priority);
        // D3DX Draw may defer its physical draw beyond this caller; only
        // the live, homogeneous original B9200 source may flush here.
        if (directGoalResult)
            FlushD3DXAtDirectGoalSourceExit();
        if (exactGoalResult)
        {
            TagAppendedNodes(tailsBefore,
                OutRunVR::GameSemantic::RenderScope::ScreenHud,
                OutRunVR::GameSemantic::ProducerToken::ResultTextB9200,
                nullptr, &rootsBefore, entrySerial);
        }
        else if (pauseFrameGlyph)
        {
            // A glyph produced inside exact PauseFrameDisp is part of the
            // native ESC shell. Keep it on the same ScreenOverlay2D scale and
            // vertical affine as the kind-1 0x30040-0x3004F frame pieces.
            TagAppendedNodes(tailsBefore,
                OutRunVR::GameSemantic::RenderScope::ScreenOverlay2D,
                OutRunVR::GameSemantic::ProducerToken::PauseFrameShell,
                nullptr, &rootsBefore, entrySerial);
        }
        else
        {
            // Keep the original ScreenHud classification for ordinary
            // glyphs, but do not read a stale tail or tag a replaced root.
            // Verified bounded traversal is needed even when a glyph
            // caller has no stronger exact original-parent identity.
		    TagAppendedNodes(tailsBefore,
			    OutRunVR::GameSemantic::RenderScope::ScreenHud,
			    OutRunVR::GameSemantic::ProducerToken::TextGlyphPutSprite,
                nullptr, &rootsBefore);
        }
		return result;
	}

	enum SpriteScaleType
	{
		Disabled = 0,
		DetectEdges = 1,
		ForceLeft = 2,
		ForceRight = 3
	};

	static inline SpriteScaleType ScalingType = SpriteScaleType::Disabled;

	static inline SafetyHookMid drawFootage{};
	static void drawFootage_dest(safetyhook::Context& ctx)
	{
		ScalingMode mode = ScalingMode(Settings::UIScalingMode.get());
		if (mode == ScalingMode::OnlineArcade && ScalingType != SpriteScaleType::Disabled)
		{
			// In portrait XR the original height-based padding goes negative:
			// sy*640 can exceed the eye width (e.g. 2944 > 2064). Use
			// the SAME min-axis containment as the sprite renderer so only
			// a genuine free horizontal side rail can move OnlineArcade HUD.
			if (!Game::screen_scale || !Game::screen_resolution ||
				!std::isfinite(Game::screen_resolution->x) ||
				!std::isfinite(Game::screen_scale->x) ||
				!std::isfinite(Game::screen_scale->y) ||
				Game::screen_scale->x <= 1.0e-6f ||
				Game::screen_scale->y <= 1.0e-6f)
				return;
			float spacing = OutRunVrUiAspect::ContainedSidePaddingPixels(
				Game::screen_resolution->x, Game::original_resolution.x,
				Game::screen_scale->x, Game::screen_scale->y);
			if (Settings::VREnabled && Settings::VRHud1080pReference)
			{
				// 1920x1080 OnlineArcade reference:
				// sx=3.0, sy=2.25, side pad=240 physical px -> 80
				// original logical X units. This is independent of the
				// portrait XR render target and of a 1080p/1440p desktop.
				spacing = 80.0f * Game::screen_scale->x;
			}
			if (!std::isfinite(spacing))
				return;

			// Space out the UI elements if they're on the sides of the screen
			float* m = *Module::exe_ptr<float*>(0x49B564);
			float x = m[12];

			float add = 0;
			if (ScalingType == SpriteScaleType::ForceLeft || ScalingType == SpriteScaleType::DetectEdges && x < SCREEN_ONE_THIRD)
				add = -(spacing / Game::screen_scale->x);
			if (ScalingType == SpriteScaleType::ForceRight || ScalingType == SpriteScaleType::DetectEdges && x >= SCREEN_TWO_THIRD)
				add = (spacing / Game::screen_scale->x);

			m[12] = x + add;
		}
	}
	// The original custom-matrix multi-sprite producers submit four vertices
	// already scaled in screen pixels. Old centre hooks adjusted only X: on a
	// portrait XR eye, screen_scale.y > screen_scale.x, so Y retained the
	// stretched scale and the menu quad lost its native 4:3 proportions.
	// Use the same contain scale/centering for BOTH axes, exclusively for
	// KeepCentered/OnlineArcade UI sprites (never world, Vanilla or F11).
	static void CenterMultiSpriteQuad(float* vertices, int stride) noexcept
	{
		if (!vertices || !Game::screen_scale || !Game::screen_resolution)
			return;
		const float sx = Game::screen_scale->x;
		const float sy = Game::screen_scale->y;
		const float width = Game::screen_resolution->x;
		const float height = Game::screen_resolution->y;
		const float originalWidth = Game::original_resolution.x;
		const float originalHeight = Game::original_resolution.y;
		if (!std::isfinite(sx) || !std::isfinite(sy) ||
			!std::isfinite(width) || !std::isfinite(height) ||
			!std::isfinite(originalWidth) || !std::isfinite(originalHeight) ||
			sx <= 1.0e-6f || sy <= 1.0e-6f ||
			width <= 0.0f || height <= 0.0f ||
			originalWidth <= 0.0f || originalHeight <= 0.0f)
			return;

		// A uniformly scaled native quad is already centered and aspect-
		// correct. Preserve its original vertex bits rather than dividing and
		// multiplying every corner on desktop 4:3 and unchanged Reset sizes.
		// Rounded or nonuniform target sizes must still use the contain path.
		if (sx == sy && originalWidth * sx == width &&
			originalHeight * sy == height)
			return;

		// Original menu screen_scale can remain stale after a live Reset.
		// The three 9/11/13-stride paths must all fit the live backbuffer.
		const float contain = OutRunVrUiAspect::BoundedMultiSpriteContainScale(
			sx, sy, width, height, originalWidth, originalHeight);
		if (!(contain > 0.0f))
			return;
		float transformedX[4]{};
		float transformedY[4]{};
		// All-or-nothing: reject a nonfinite vertex or overflow before
		// modifying the original stream; device-loss continuations remain safe.
		for (int i = 0; i < 4; ++i)
		{
			const float x = vertices[i * stride];
			const float y = vertices[i * stride + 1];
			if (!std::isfinite(x) || !std::isfinite(y))
				return;
			transformedX[i] = CenterMultiSpriteAxis(
				x, sx, contain, width, originalWidth);
			transformedY[i] = CenterMultiSpriteAxis(
				y, sy, contain, height, originalHeight);
			if (!std::isfinite(transformedX[i]) ||
				!std::isfinite(transformedY[i]))
				return;
		}
        bool physicalized = false;
        float physicalScaleX = 1.0f, physicalScaleY = 1.0f;
        std::uint32_t physicalWidth = 0, physicalHeight = 0;
        if (Settings::VREnabled && VrFrontEndNeedsPhysicalTargetMap() &&
            ResolveVrFrontEndVirtualCanvasScale(
                true, true, physicalScaleX, physicalScaleY,
                &physicalWidth, &physicalHeight))
        {
            for (int i = 0; i < 4; ++i)
            {
                transformedX[i] *= physicalScaleX;
                transformedY[i] *= physicalScaleY;
            }
            physicalized = true;
        }

		for (int i = 0; i < 4; ++i)
		{
			vertices[i * stride] = transformedX[i];
			vertices[i * stride + 1] = transformedY[i];
		}
        if (physicalized && Settings::VRTelemetry)
        {
            static std::atomic<std::uint64_t> multiPhysicalHits{0};
            const auto hit = multiPhysicalHits.fetch_add(
                1, std::memory_order_relaxed) + 1;
            if (hit <= 32 || (hit & (hit - 1)) == 0)
                spdlog::info(
                    "VR TRACE FRONTEND MULTI VIRTUAL CANVAS: hit={} state={} "
                    "stride={} logical={:.9g}x{:.9g} physical={}x{} "
                    "scale={:.9g},{:.9g} firstXY={:.9g},{:.9g}",
                    hit,
                    Game::current_mode
                        ? static_cast<int>(*Game::current_mode) : -1,
                    stride, width, height, physicalWidth, physicalHeight,
                    physicalScaleX, physicalScaleY,
                    transformedX[0], transformedY[0]);
        }
	}

	static inline SafetyHookMid draw_sprite_custom_matrix_multi_CenterSprite_hk{};
	static void draw_sprite_custom_matrix_multi_CenterSprite(safetyhook::Context& ctx)
	{
		const ScalingMode mode = ScalingMode(Settings::UIScalingMode.get());
		if (mode == ScalingMode::KeepCentered || mode == ScalingMode::OnlineArcade)
			CenterMultiSpriteQuad(reinterpret_cast<float*>(ctx.ecx), 9);
	}

	static inline SafetyHookMid draw_sprite_custom_matrix_multi_CenterSprite2_hk{};
	static void draw_sprite_custom_matrix_multi_CenterSprite2(safetyhook::Context& ctx)
	{
		const ScalingMode mode = ScalingMode(Settings::UIScalingMode.get());
		if (mode == ScalingMode::KeepCentered || mode == ScalingMode::OnlineArcade)
			CenterMultiSpriteQuad(reinterpret_cast<float*>(ctx.esp + 0x80), 11);
	}

	static inline SafetyHookMid draw_sprite_custom_matrix_multi_CenterSprite3_hk{};
	static void draw_sprite_custom_matrix_multi_CenterSprite3(safetyhook::Context& ctx)
	{
		const ScalingMode mode = ScalingMode(Settings::UIScalingMode.get());
		if (mode == ScalingMode::KeepCentered || mode == ScalingMode::OnlineArcade)
			CenterMultiSpriteQuad(reinterpret_cast<float*>(ctx.edx), 13);
	}

	static void SpriteSpacingEnable(safetyhook::Context& ctx)
	{
		ScalingType = SpriteScaleType::DetectEdges;
	}
	static void SpriteSpacingDisable(safetyhook::Context& ctx)
	{
		ScalingType = SpriteScaleType::Disabled;
	}
	static void SpriteSpacingForceLeft(safetyhook::Context& ctx)
	{
		ScalingType = SpriteScaleType::ForceLeft;
	}
	static void SpriteSpacingForceRight(safetyhook::Context& ctx)
	{
		ScalingType = SpriteScaleType::ForceRight;
	}

	// NaviPub_Disp
	static inline SafetyHookMid NaviPub_Disp_SpriteSpacingEnable_hk{};
	static inline SafetyHookMid NaviPub_Disp_SpriteSpacingEnable2_hk{};

	static inline SafetyHookMid NaviPub_Disp_SpriteSpacingDisable_hk{};
	static inline SafetyHookMid NaviPub_Disp_SpriteSpacingDisable2_hk{};

	// dispMarkerCheck
	static inline SafetyHookMid dispMarkerCheck_SpriteScalingDisable_hk{};

	// DispTimeAttack2D
	static inline SafetyHookMid DispTimeAttack2D_SpriteScalingForceRight_hk{};
	static inline SafetyHookMid DispTimeAttack2D_SpriteScalingForceLeft_hk{};
	static inline SafetyHookMid DispTimeAttack2D_SpriteScalingDisable_hk{};
	static inline SafetyHookMid DispTimeAttack2D_SpriteScalingForceEnable_hk{};

	static inline SafetyHookMid DispTimeAttack2D_put_scroll_AdjustPosition_hk{};
	static inline SafetyHookMid DispTimeAttack2D_put_scroll_AdjustPosition_hk2{};
	static inline SafetyHookMid DispTimeAttack2D_put_scroll_AdjustPosition_hk3{};
	static inline SafetyHookMid DispTimeAttack2D_put_scroll_AdjustPosition_hk4{};
	static inline SafetyHookMid DispTimeAttack2D_put_scroll_AdjustPosition_hk5{};
	static inline SafetyHookMid DispTimeAttack2D_put_scroll_AdjustPosition_hk6{};
	static inline SafetyHookMid DispTimeAttack2D_put_scroll_AdjustPosition_hk7{};
	static inline SafetyHookMid DispTimeAttack2D_put_scroll_AdjustPosition_hk8{};
	static inline SafetyHookMid DispTimeAttack2D_put_scroll_AdjustPosition_hk9{};
	static inline SafetyHookMid DispTimeAttack2D_put_scroll_AdjustPosition_hk10{};
	static inline SafetyHookMid DispTimeAttack2D_put_scroll_AdjustPosition_hk11{};
	static inline SafetyHookMid DispTimeAttack2D_put_scroll_AdjustPosition_hk12{};
	static inline SafetyHookMid DispTimeAttack2D_put_scroll_AdjustPosition_hk13{};
	static inline SafetyHookMid DispTimeAttack2D_put_scroll_AdjustPosition_hk14{};
	static inline SafetyHookMid DispTimeAttack2D_put_scroll_AdjustPosition_hk15{};

	static inline SafetyHookMid DispRank_put_scroll_AdjustPosition_hk1{};
	static inline SafetyHookMid DispRank_put_scroll_AdjustPosition_hk2{};
	static inline SafetyHookMid DispRank_put_scroll_AdjustPosition_hk3{};
	static inline SafetyHookMid DispRank_put_scroll_AdjustPosition_hk4{};
	static inline SafetyHookMid DispRank_put_scroll_AdjustPosition_hk5{};
	static inline SafetyHookMid DispRank_put_scroll_AdjustPosition_hk6{};
	static inline SafetyHookMid DispRank_put_scroll_AdjustPosition_hk7{};
	static inline SafetyHookMid DispRank_put_scroll_AdjustPosition_hk8{};
	static inline SafetyHookMid DispRank_put_scroll_AdjustPosition_hk9{};

	static inline SafetyHookMid DispGearPosition_put_scroll_AdjustPosition_hk1{};
	static inline SafetyHookMid DispGearPosition_put_scroll_AdjustPosition_hk2{};
	static inline SafetyHookMid DispGearPosition_put_scroll_AdjustPosition_hk3{};

	template <typename T>
	static void AddSpriteSpacing(T* value, bool left)
	{
		ScalingMode mode = ScalingMode(Settings::UIScalingMode.get());
		if (mode != ScalingMode::OnlineArcade)
			return;

		// The producer's integer/float X is in original UI coordinates.
		// Never apply a negative "widescreen" rail on a portrait XR eye:
		// it otherwise pushes the right speed/gear/goal groups inward and
		// defeats the exact R30 peripheral visibility/scale gates.
		if (!value || !Game::screen_scale || !Game::screen_resolution ||
			!std::isfinite(Game::screen_resolution->x) ||
			!std::isfinite(Game::screen_scale->x) ||
			!std::isfinite(Game::screen_scale->y) ||
			Game::screen_scale->x <= 1.0e-6f ||
			Game::screen_scale->y <= 1.0e-6f)
			return;
		float spacing = OutRunVrUiAspect::ContainedSidePaddingPixels(
			Game::screen_resolution->x, Game::original_resolution.x,
			Game::screen_scale->x, Game::screen_scale->y);
		spacing = (Settings::VREnabled && Settings::VRHud1080pReference)
			? 80.0f
			: spacing / Game::screen_scale->x;
		if (!std::isfinite(spacing))
			return;

		// round our spacing value to nearest if this is integer, fixes REV indicator light being slightly offset
		if constexpr (std::is_integral_v<T>)
			spacing = std::round(spacing);

		const float before = float(*value);
		if(left)
			*value = T(before - spacing);
		else
			*value = T(before + spacing);

        if (Settings::VREnabled && Settings::VRHud1080pReference &&
            Settings::VRTelemetry)
        {
            static std::uint64_t hud1080SpacingTrace = 0;
            const auto hit = ++hud1080SpacingTrace;
            if (hit <= 16 || (hit & (hit - 1u)) == 0)
                spdlog::info(
                    "VR TRACE HUD1080 SPACING: hit={} side={} before={:.9g} after={:.9g} logicalSpacing={:.9g} screenScale={:.9g},{:.9g} screenRes={:.9g},{:.9g} mode={}",
                    hit, left ? "LEFT" : "RIGHT", before, float(*value),
                    spacing, Game::screen_scale->x, Game::screen_scale->y,
                    Game::screen_resolution->x, Game::screen_resolution->y,
                    static_cast<int>(mode));
        }
	}

	static void put_scroll_AdjustPositionRight(safetyhook::Context& ctx)
	{
		AddSpriteSpacing((int*)(ctx.esp + 4), false);
	}
	static void TimeRecord_AdjustPositionAndHud(safetyhook::Context& ctx)
	{
		AddSpriteSpacing((int*)(ctx.esp + 4), false);
		OutRunVR::GameSemantic::ArmNextDraw(
			OutRunVR::GameSemantic::RenderScope::ScreenHud);
	}
	static void put_scroll_AdjustPositionLeft(safetyhook::Context& ctx)
	{
		AddSpriteSpacing((int*)(ctx.esp + 4), true);
	}

	static int __cdecl ExactScreenHudRight_putClipSprite(
		int xstnum, int x, int y, uint32_t flags,
		float priority, uint32_t color)
	{
		AddSpriteSpacing(&x, false);
		return ExactScreenHud_putClipSprite(
			xstnum, x, y, flags, priority, color);
	}
	// R64 exact 6th/6 kind-0 source. Unlike generic C2C/time/right
	// clips, these eight canonical DispRank E8 edges are the only source
	// eligible for the HMD-proven post-ID3DXSprite::Draw Flush isolate.
	static bool IsExactDispRankRightClipRva(int rva) noexcept
	{
		switch (rva)
		{
		case 0xB9F3A: case 0xB9F5E: case 0xB9F81:
		case 0xB9FD0: case 0xB9FFC: case 0xBA01E:
		case 0xBA035: case 0xBA052:
			return true;
		default:
			return false;
		}
	}

	static int __cdecl DispRankRight_putClipSprite(
		int xstnum, int x, int y, uint32_t flags,
		float priority, uint32_t color)
	{
		// Preserve the same upstream right-side aspect/online spacing
		// and exact all-sibling queued HUD tagging as the retired generic
		// right wrapper; only its source identity differs.
		AddSpriteSpacing(&x, false);
		std::array<SpriteNode*, Game::SpritePriorityCount> before{};
		std::array<SpriteNode*, Game::SpritePriorityCount> rootsBefore{};
		for (int p = 0; p < Game::SpritePriorityCount; ++p)
		{
			SpriteNode* root = Game::sprite_prio_root[p];
			rootsBefore[p] = root;
			before[p] = root ? root->tail_4 : nullptr;
		}
		const int result = Game::put_clip_sprite(
			xstnum, x, y, flags, priority, color);
		TagAppendedNodes(before,
			OutRunVR::GameSemantic::RenderScope::ScreenHud,
			OutRunVR::GameSemantic::ProducerToken::DispRankClipSprite,
			nullptr, &rootsBefore);
		return result;
	}

	static int __cdecl ExactScreenHudLeft_putClipSprite(
		int xstnum, int x, int y, uint32_t flags,
		float priority, uint32_t color)
	{
		AddSpriteSpacing(&x, true);
		return ExactScreenHud_putClipSprite(
			xstnum, x, y, flags, priority, color);
	}

	// PutGhostGapInfo
	static inline SafetyHookMid PutGhostGapInfo_AdjustPosition_hk{};
	static void PutGhostGapInfo_AdjustPosition(safetyhook::Context& ctx)
	{
		bool left = false;
		int* val = (int*)&ctx.ebp;
		if (*val == 102)
			left = true;

		AddSpriteSpacing(val, left);
	};

	// Fix position of the "Ghost/You/Diff" sprites shown with ghost car info
	// Online arcade doesn't seem to adjust this, maybe was left broken in that? (it's needed for 21:9 at least...)
	static inline SafetyHookMid PutGhostGapInfo_sub_AdjustPosition_hk{};
	static void PutGhostGapInfo_sub_AdjustPosition(safetyhook::Context& ctx)
	{
		bool left = false;
		float* val = &ctx.xmm0.f32[0];
		if (*val == 4.0f)
			left = true;

		AddSpriteSpacing(val, left);
	}

	// DispGhostGap
	static inline SafetyHookMid DispGhostGap_ForceLeft_hk{};
	static inline SafetyHookMid DispGhostGap_ForceLeft2_hk{};
	static inline SafetyHookMid DispGhostGap_ForceRight_hk{};
	static inline SafetyHookMid DispGhostGap_ForceRight2_hk{};

	// NaviPub_DispTimeAttackGoal
	static inline SafetyHookMid NaviPub_DispTimeAttackGoal_DisableScaling_hk{};

	// Heart totals
	static inline SafetyHookMid NaviPub_Disp_HeartDisableScaling_hk{};
	static inline SafetyHookMid NaviPub_Disp_HeartEnableScaling_hk{};
	static inline SafetyHookMid NaviPub_Disp_C2CHeartDisableScaling_hk{};
	static inline SafetyHookMid NaviPub_Disp_C2CHeartEnableScaling_hk{};
	static inline SafetyHookMid NaviPub_Disp_C2CHeartEnableScaling2_hk{};

	static inline SafetyHookMid NaviPub_Disp_C2CFruitDisableScaling_hk{};
	static inline SafetyHookMid NaviPub_Disp_C2CFruitEnableScaling_hk{};

	static inline SafetyHookMid NaviPub_Disp_RivalDisableScaling_hk{};
	static inline SafetyHookMid NaviPub_Disp_RivalEnableScaling_hk{};
	static inline SafetyHookMid NaviPub_Disp_RivalOnlineDisableScaling_hk{};
	static inline SafetyHookMid NaviPub_Disp_RivalOnlineEnableScaling_hk{};

	static inline SafetyHookMid ctrl_icon_work_AdjustPosition_hk{};
	static void ctrl_icon_work_AdjustPosition(safetyhook::Context& ctx)
	{
		AddSpriteSpacing(&ctx.xmm0.f32[0], false);
	}

	static inline SafetyHookMid ctrl_icon_work_AdjustPosition2_hk{};
	static inline SafetyHookMid set_icon_work_AdjustPosition_hk{};
	static void ctrl_icon_work_AdjustPosition2(safetyhook::Context& ctx)
	{
		AddSpriteSpacing(&ctx.xmm0.f32[0], false);

		*(float*)(ctx.esp) = ctx.xmm0.f32[0];
	}

	static inline SafetyHookMid DispTempHeartNum_AdjustPosition_hk{};
	static void DispTempHeartNum_AdjustPosition(safetyhook::Context& ctx)
	{
		AddSpriteSpacing((int*)(ctx.esp), false);
	}

	static inline SafetyHookMid C2CSpeechBubble_AdjustPositionESP0_hk1{};
	static inline SafetyHookMid C2CSpeechBubble_AdjustPositionESP0_hk2{};
	static inline SafetyHookMid C2CSpeechBubble_AdjustPositionESP0_hk3{};
	static inline SafetyHookMid C2CSpeechBubble_AdjustPositionESP0_hk4{};
	static inline SafetyHookMid C2CSpeechBubble_AdjustPositionESP0_hk5{};
	static inline SafetyHookMid C2CSpeechBubble_AdjustPositionESP0_hk6{};
	static inline SafetyHookMid C2CSpeechBubble_AdjustPositionESP0_hk7{};

	static inline SafetyHookMid C2CSpeechBubbleGF_AdjustPositionESP0_hk1{};
	static inline SafetyHookMid C2CSpeechBubbleGF_AdjustPositionESP0_hk2{};
	static inline SafetyHookMid C2CSpeechBubbleGF_AdjustPositionESP0_hk3{};
	static inline SafetyHookMid C2CSpeechBubbleGF_AdjustPositionESP0_hk4{};
	static inline SafetyHookMid C2CSpeechBubbleGF_AdjustPositionESP0_hk5{};
	static inline SafetyHookMid C2CSpeechBubbleGF_AdjustPositionESP0_hk6{};
	static inline SafetyHookMid C2CSpeechBubbleGF_AdjustPositionESP0_hk7{};
	static inline SafetyHookMid C2CSpeechBubbleGFHeart_AdjustPositionESP0_hk1{};
	static inline SafetyHookMid C2CSpeechBubbleGFHeart_AdjustPositionESP0_hk2{};
	static inline SafetyHookMid C2CSpeechBubbleGFHeart_AdjustPositionESP0_hk3{};
	static inline SafetyHookMid C2CSpeechBubbleGFHeart_AdjustPositionESP0_hk4{};

	static inline SafetyHookMid C2CSpeechBubbleGF_AdjustPositionESP0_hk8{};
	static inline SafetyHookMid C2CSpeechBubbleGF_AdjustPositionESP0_hk9{};
	static inline SafetyHookMid C2CSpeechBubbleGF_AdjustPositionESP0_hk10{};

	static inline SafetyHookMid C2CSpeechBubbleGF_AdjustPositionESP0_hk11{};
	static inline SafetyHookMid C2CSpeechBubbleGF_AdjustPositionESP0_hk12{};
	static inline SafetyHookMid C2CSpeechBubbleGF_AdjustPositionESP0_hk13{};
	static inline SafetyHookMid C2CSpeechBubbleGF_AdjustPositionESP0_hk14{};

	static inline SafetyHookMid C2CDontLoseGF_AdjustPosition_hk1{};
	static inline SafetyHookMid C2CDontLoseGF_AdjustPosition_hk2{};
	static inline SafetyHookMid C2CDontLoseGF_AdjustPosition_hk3{};
	static inline SafetyHookMid C2CTestSlipstream_AdjustPosition_hk{};

	static void C2CSpeechBubble_AdjustPositionESP0(safetyhook::Context& ctx)
	{
		AddSpriteSpacing((float*)(ctx.esp), false);
	}

	static void C2CSpeechBubble_AdjustPositionESP4(safetyhook::Context& ctx)
	{
		AddSpriteSpacing((float*)(ctx.esp + 4), false);
	}

public:
	std::string_view description() override
	{
		return "UIScaling";
	}

	bool validate() override
	{
		return Settings::UIScalingMode > 0;
	}

	void declare_settings() override
	{
		Settings::UIScalingMode.needs_restart([] {
			// apply() nops 0x293 bytes of the original sprite path, so mode 0 can't
			// be returned to. 1 and 2 only change what the hooks read.
			return (Settings::UIScalingMode.startup_value() == 0) != (Settings::UIScalingMode.get() == 0);
		});
	}

	bool apply() override
	{
		Memory::VP::Nop(Module::exe_ptr(draw_sprite_custom_matrix_mid_Addr), 0x293);

		draw_sprite_custom_matrix_hk = safetyhook::create_mid(Module::exe_ptr(draw_sprite_custom_matrix_mid_Addr), draw_sprite_custom_matrix_mid);

		// D3DXMatrixTransformation2D hook allows us to change draw_sprite_custom
		D3DXMatrixTransformation2D = safetyhook::create_inline(Module::exe_ptr(D3DXMatrixTransformation2D_Addr), D3DXMatrixTransformation2D_dest);

		Calc3D2D_hk = safetyhook::create_inline(Module::exe_ptr(Calc3D2D_Addr), Calc3D2D_dest);
        if (Calc3D2D_hk)
        {
            Memory::VP::InjectHook(
                Module::exe_ptr(0xBAEE2), Calc3D2D_OrdinalExactCall,
                Memory::HookType::Call);
            spdlog::info(
                "VR R57 KNOWN-GOOD SOURCE: exact 0xBAEE2 original rank "
                "Calc3D2D E8 edge installed (R57_06/R62)");
        }
        else
            spdlog::error(
                "VR R57 exact rank E8 left stock: original Calc3D2D "
                "trampoline unavailable");
		// 5868 runtime/old R70 evidence: FUN_004BA9D0's two proven E8
		// children lost their parent HUD identity. Do not install a broad
		// sprani/clip hook; intercept only these two canonical CALL sites.
		OutRunHudTextProducerHook = safetyhook::create_inline(
			Module::exe_ptr(OutRunHudTextProducerRva),
			OutRunHudTextProducer_dest);
		if (OutRunHudTextProducerHook)
		{
			Memory::VP::InjectHook(Module::exe_ptr(OutRunHudTextClipCallRva),
				OutRunHudText_clip, Memory::HookType::Call);
			Memory::VP::InjectHook(Module::exe_ptr(OutRunHudTextSpraniCallRva),
				OutRunHudText_sprani, Memory::HookType::Call);
			spdlog::info(
				"VR P0: original BA9D0 HUD text producer and its two exact child CALLs restored");
		}
		else
			spdlog::error(
				"VR P0: BA9D0 producer hook unavailable; child CALLs left original");
		RankMarkerSub_hk = safetyhook::create_inline(
			Module::exe_ptr(0xBAD20), RankMarkerSub_dest);

		RankMarker_Truncate_hk = safetyhook::create_mid(Module::exe_ptr(RankMarker_Truncate), RankMarker_Truncate_dest);
        // RivalDx11NativeRoute controls only the exact BB6F0 CALL-edge
        // wrapper. False is the correctness route: the wrapper carries exact
        // rival projector identity through the SafetyHook trampoline. True is
        // a stock-call-edge A/B only and must not be treated as equivalent
        // anchor provenance on current SafetyHook builds.
        //
        // BB796 ownership is NOT optional: known-good a22be86a also hooks the
        // native sprani producer so that recovered ProjectedWorldMarker2D
        // anchor/producer identity reaches the SpriteNode queue. Disabling
        // BB796 turns "native route" into an unowned stock draw and bypasses
        // every fresh-root/R30/R33 rival repair downstream.
        const bool rivalExactEdgeRequested =
            !Settings::VRRivalDx11NativeRoute.get();
        bool rivalExactEdgeInstalled = false;
        if (rivalExactEdgeRequested && Calc3D2D_hk)
        {
            Memory::VP::InjectHook(Module::exe_ptr(0xBB6F0),
                Calc3D2D_RivalExactCall, Memory::HookType::Call);
            rivalExactEdgeInstalled = true;
            spdlog::info(
                "VR RIVAL BB6F0 EXACT EDGE: installed=1");
        }
        else if (rivalExactEdgeRequested)
        {
            spdlog::error(
                "VR RIVAL BB6F0 EXACT EDGE: installed=0 reason=CALC3D2D_TRAMPOLINE_UNAVAILABLE; stock call preserved");
        }
        else
            spdlog::info(
                "VR RIVAL NATIVE A/B: stock BB6F0 call edge retained; "
                "BB796 ownership remains active but exact-edge anchor provenance is not forced");
		for (int addr : RankMarkerSubScreenHudCalls)
			Memory::VP::InjectHook(
				Module::exe_ptr(addr), RankMarkerSubSemanticDest,
				Memory::HookType::Call);
		for (int addr : RankMarker_SpraniCalls)
			Memory::VP::InjectHook(Module::exe_ptr(addr), RankMarker_sprani, Memory::HookType::Call);
		for (int addr : RankMarker_ClipSpriteCalls)
			Memory::VP::InjectHook(Module::exe_ptr(addr), RankMarker_putClipSprite, Memory::HookType::Call);
		for (int addr : OptionArrow_ClipSpriteCalls)
			Memory::VP::InjectHook(
				Module::exe_ptr(addr), PauseOptionArrow_putClipSprite,
				Memory::HookType::Call);
		for (int addr : ExactScreenHud_ClipSpriteCalls)
			Memory::VP::InjectHook(
				Module::exe_ptr(addr), ExactScreenHud_putClipSprite,
				Memory::HookType::Call);
		Memory::VP::InjectHook(Module::exe_ptr(DispRankFirstSpraniCall),
			DispRankFirst_sprani, Memory::HookType::Call);
		for (int addr : ExactScreenHudRight_ClipSpriteCalls)
			Memory::VP::InjectHook(
				Module::exe_ptr(addr),
				IsExactDispRankRightClipRva(addr)
					? DispRankRight_putClipSprite
					: ExactScreenHudRight_putClipSprite,
				Memory::HookType::Call);
		for (int addr : ExactScreenHudLeft_ClipSpriteCalls)
			Memory::VP::InjectHook(
				Module::exe_ptr(addr), ExactScreenHudLeft_putClipSprite,
				Memory::HookType::Call);
        // Always preserve the known-good BB796 producer ownership. The
        // stock-vs-exact BB6F0 A/B above changes only how the same anchor
        // reaches Calc3D2D_dest, never whether the queued rival is tagged.
        Memory::VP::InjectHook(
            Module::exe_ptr(RivalMarker_SpraniCall),
            RivalMarker_sprani, Memory::HookType::Call);
        spdlog::info(
            "VR RIVAL BB796 OWNERSHIP: installed=1 exactEdgeRequested={} exactEdgeInstalled={} stockProjectorAB={}",
            rivalExactEdgeRequested ? 1 : 0,
            rivalExactEdgeInstalled ? 1 : 0,
            Settings::VRRivalDx11NativeRoute.get() ? 1 : 0);
		for (int addr : TextGlyph_PutSpriteCalls)
			Memory::VP::InjectHook(
				Module::exe_ptr(addr), TextGlyph_putSprite,
				Memory::HookType::Call);
		// Exact canonical original x86 CALLs: 0x975EE/0x97727/0x977FB
		// -> 0x2CDD0. Scope only the producer CALL duration, never
		// globally hook Sumo_Printf or classify unproven game sprites.
		bool stageHookOk = true;
		for (int i = 0; i < 3; ++i)
		{
			OutRunStagePrintfEnterHooks[i] = safetyhook::create_mid(
				Module::exe_ptr(OutRunStagePrintfCalls[i]),
				i == 1 ? DnfPrintfEnter : OutRunStagePrintfEnter);
			OutRunStagePrintfLeaveHooks[i] = safetyhook::create_mid(
				Module::exe_ptr(OutRunStagePrintfCalls[i] + 5),
				i == 1 ? DnfPrintfLeave : OutRunStagePrintfLeave);
			stageHookOk = stageHookOk &&
				OutRunStagePrintfEnterHooks[i] && OutRunStagePrintfLeaveHooks[i];
		}
		if (!stageHookOk)
		{
			for (int i = 0; i < 3; ++i)
			{
				OutRunStagePrintfEnterHooks[i] = {};
				OutRunStagePrintfLeaveHooks[i] = {};
			}
			spdlog::error("VR P0: stage Sumo_Printf producer partial install rolled back");
		}
		// Original R74 exact CALL window has already been byte-fingerprinted:
		// result 0x97BE4/0x97DEC E8 -> 0x2D200, and GOAL helpers
		// 0xBEA5A -> 0xBE020 / 0xBEA5F -> 0xBE150.
		// Bracket the two result calls without hooking the shared 0x2D200.
		ResultProgressEnterA = safetyhook::create_mid(
			Module::exe_ptr(ResultProgressCallA), ResultProgressEnter);
		ResultProgressLeaveA = safetyhook::create_mid(
			Module::exe_ptr(ResultProgressCallA + 5), ResultProgressLeave);
		ResultProgressEnterB = safetyhook::create_mid(
			Module::exe_ptr(ResultProgressCallB), ResultProgressEnter);
		ResultProgressLeaveB = safetyhook::create_mid(
			Module::exe_ptr(ResultProgressCallB + 5), ResultProgressLeave);
		if (!ResultProgressEnterA || !ResultProgressLeaveA ||
			!ResultProgressEnterB || !ResultProgressLeaveB)
		{
			// A half-installed producer boundary can leave the following
			// result's SpriteNode semantic attached to the wrong call.
			// Keep original game CALLs intact and disable this repair atomically.
			ResultProgressEnterA = {};
			ResultProgressLeaveA = {};
			ResultProgressEnterB = {};
			ResultProgressLeaveB = {};
			spdlog::error(
				"VR P0 RESULT: exact R74 producer midhooks incomplete; all rolled back");
		}
        // Two exact original CALLs enter the same graph builder; never install
        // another unsafe post-CALL midhook in its function body.
        Memory::VP::InjectHook(
            Module::exe_ptr(ResultProgressFullParentCallA),
            ResultProgressFullParent, Memory::HookType::Call);
        Memory::VP::InjectHook(
            Module::exe_ptr(ResultProgressFullParentCallB),
            ResultProgressFullParent, Memory::HookType::Call);
        // The original +TIME transition emits BOTH decorated sprani AND
        // its 0x973C0/0x974E0 number/text helpers, each from a distinct
        // canonical 0x989xx E8. Atomic install/rollback across ALL FIVE
        // original source parents; tag only the newly queued siblings.
        bool stageExtensionOk = true;
        for (unsigned i = 0; i < std::size(StageExtensionSpraniCalls); ++i)
        {
            const int rva = StageExtensionSpraniCalls[i];
            StageExtensionEnterHooks[i] = safetyhook::create_mid(
                Module::exe_ptr(rva), StageExtensionEnter);
            StageExtensionLeaveHooks[i] = safetyhook::create_mid(
                Module::exe_ptr(StageExtensionLeaveHookRva(rva)), StageExtensionLeave);
            stageExtensionOk = stageExtensionOk &&
                StageExtensionEnterHooks[i] && StageExtensionLeaveHooks[i];
        }
        for (unsigned i = 0; i < std::size(StageExtensionPrintCalls); ++i)
        {
            const int rva = StageExtensionPrintCalls[i];
            StageExtensionPrintEnterHooks[i] = safetyhook::create_mid(
                Module::exe_ptr(rva), StageExtensionEnter);
            StageExtensionPrintLeaveHooks[i] = safetyhook::create_mid(
                Module::exe_ptr(StageExtensionLeaveHookRva(rva)), StageExtensionLeave);
            stageExtensionOk = stageExtensionOk &&
                StageExtensionPrintEnterHooks[i] &&
                StageExtensionPrintLeaveHooks[i];
        }
        if (!stageExtensionOk)
        {
            for (unsigned i = 0; i < std::size(StageExtensionSpraniCalls); ++i)
            {
                StageExtensionEnterHooks[i] = {};
                StageExtensionLeaveHooks[i] = {};
            }
            for (unsigned i = 0; i < std::size(StageExtensionPrintCalls); ++i)
            {
                StageExtensionPrintEnterHooks[i] = {};
                StageExtensionPrintLeaveHooks[i] = {};
            }
            spdlog::warn(
                "VR P0 +TIME: incomplete 0x989xx sprani/print parent hook; rolled back all five");
        }
        else
            spdlog::info(
                "VR P0 +TIME: 2 extension sprani + 3 print E8 parents -> SCREEN_HUD; mode2 0x2C006C untouched");

        // True live checkpoint +TIME source.  The old 0x989xx group above
        // is retained only as existing GOAL result-panel compatibility until
        // HMD retest; it is not the source proof for this Navi popup.
        LiveStageExtensionEnterHook = safetyhook::create_mid(
            Module::exe_ptr(LiveStageExtensionCallRva),
            LiveStageExtensionEnter);
        LiveStageExtensionLeaveHook = safetyhook::create_mid(
            Module::exe_ptr(LiveStageExtensionLeaveRva),
            LiveStageExtensionLeave);
        if (!LiveStageExtensionEnterHook || !LiveStageExtensionLeaveHook)
        {
            LiveStageExtensionEnterHook = {};
            LiveStageExtensionLeaveHook = {};
            spdlog::error(
                "VR P0 +TIME LIVE: exact BD217->4B9320 / BD221 RET boundary incomplete; native path retained");
        }
        else
            spdlog::info(
                "VR P0 +TIME LIVE: exact EXE+0xBD217 -> 0x4B9320 bracketed through safe EXE+0xBD221 RET");

        // Exact source RVA comparison against 2026-10-11 user minidump:
        // first result crash EIP 0x97C5F = inside old E9 displacement from
        // EXE+0x97C5C (post-CALL after original E8 at 0x97C57).
        // second crash EIP 0x97E75 = inside another E9 displacement from
        // EXE+0x97E72 (post-CALL after original E8 at 0x97E6D).
        // The fault moved only because we disabled 0x97C57; the 18
        // remaining rva+5 detours have the SAME unsafe overlap condition.
        // An original branch can land inside a five-byte hook displacement.
        // Do not reinstall ANY of the 19 B9200 parent enter/leave midhooks.
        // Preserve all stock E8 calls and their result graph/digit content.
        // The dedicated result-progress / two GOAL helper sources below
        // are separate, still covered; safe B9200 caller wrappers require
        // confirmed original call ABI before another optical attempt.
        spdlog::warn(
            "VR P0 RESULT CRASH GUARD 20261011: 21 B9200 original E8 "
            "calls unmodified, all rva+5 midhooks disabled "
            "(minidump EIPs 0x97C5F and 0x97E75); "
            "unsafe return-site hooks remain disabled; safe function-entry wrapper status follows; HMD validation pending");

        // Safe replacement for the retired CALL+5 hooks: the original
        // sub_4B9200 entry is intercepted once, then the unmodified return
        // address identifies only the canonical result callers.
        ResultTextB9200InlineHook = safetyhook::create_inline(
            Module::exe_ptr(0xB9200), ResultTextB9200_dest);
        if (ResultTextB9200InlineHook)
            spdlog::info(
                "VR P0 GOAL B9200: function-entry exact-parent ScreenHud wrapper installed");
        else
            spdlog::error(
                "VR P0 GOAL B9200: function-entry wrapper unavailable; stock result text retained");

		// The two GOAL CALLs are adjacent, so preserve the original function
		// signatures and redirect only their individually proven E8 edges.
		Memory::VP::InjectHook(Module::exe_ptr(GoalTimeHelperCallA),
			GoalTime_Help020, Memory::HookType::Call);
		Memory::VP::InjectHook(Module::exe_ptr(GoalTimeHelperCallB),
			GoalTime_Help150, Memory::HookType::Call);
		spdlog::info(
			"VR P0 GOAL/RESULT: exact result-progress and two GOAL helper producer owners restored (HMD validation pending)");

		spdlog::info(
			"VR HUD RESTORE: exact option arrows/result clips/text glyphs -> SCREEN_HUD; rank/rival markers -> PROJECTED_WORLD_MARKER_2D when Calc3D2D anchor is valid, WORLD_BILLBOARD fallback otherwise");

		NaviPub_Disp_SpriteSpacingEnable_hk = safetyhook::create_mid(Module::exe_ptr(NaviPub_Disp_SpriteScaleEnable_Addr), SpriteSpacingEnable);
		NaviPub_Disp_SpriteSpacingEnable2_hk = safetyhook::create_mid(Module::exe_ptr(NaviPub_Disp_SpriteScaleEnable2_Addr), SpriteSpacingEnable);
		NaviPub_Disp_SpriteSpacingDisable_hk = safetyhook::create_mid(Module::exe_ptr(NaviPub_Disp_SpriteScaleDisable_Addr), SpriteSpacingDisable);
		NaviPub_Disp_SpriteSpacingDisable2_hk = safetyhook::create_mid(Module::exe_ptr(NaviPub_Disp_SpriteScaleDisable2_Addr), SpriteSpacingDisable);
		NaviPub_Disp_HeartDisableScaling_hk = safetyhook::create_mid((void*)0x4BEBE1, SpriteSpacingDisable);
		NaviPub_Disp_HeartEnableScaling_hk = safetyhook::create_mid((void*)0x4BEBE6, SpriteSpacingEnable);

		NaviPub_Disp_C2CHeartDisableScaling_hk = safetyhook::create_mid((void*)0x481B76, SpriteSpacingDisable);
		NaviPub_Disp_C2CHeartEnableScaling_hk = safetyhook::create_mid((void*)0x4BECBA, SpriteSpacingEnable);
		NaviPub_Disp_C2CHeartEnableScaling2_hk = safetyhook::create_mid((void*)0x4BECE0, SpriteSpacingEnable);

		NaviPub_Disp_C2CFruitDisableScaling_hk = safetyhook::create_mid((void*)0x481A86, SpriteSpacingDisable);
		NaviPub_Disp_C2CFruitEnableScaling_hk = safetyhook::create_mid((void*)0x481A8B, SpriteSpacingEnable);

		NaviPub_Disp_RivalDisableScaling_hk = safetyhook::create_mid((void*)0x4BEB8E, SpriteSpacingDisable);
		NaviPub_Disp_RivalEnableScaling_hk = safetyhook::create_mid((void*)0x4BEBAF, SpriteSpacingEnable);
		NaviPub_Disp_RivalOnlineDisableScaling_hk = safetyhook::create_mid((void*)0x4BEC83, SpriteSpacingDisable);
		NaviPub_Disp_RivalOnlineEnableScaling_hk = safetyhook::create_mid((void*)0x4BEC88, SpriteSpacingEnable);

		// dispMarkerCheck is called by all three rival-marker functions, hopefully can fix them all
		dispMarkerCheck_SpriteScalingDisable_hk = safetyhook::create_mid((void*)0x4BA0E0, SpriteSpacingDisable);

		drawFootage = safetyhook::create_mid(Module::exe_ptr(drawFootage_caller_Addr), drawFootage_dest);

		// Hook the DrawPrimitiveUP call inside the three custom_matrix_multi cases so we can fix up X position
		// (except case3 doesn't point to the scaled-position-array for some reason, so we have to hook slightly earlier)
		draw_sprite_custom_matrix_multi_CenterSprite_hk = safetyhook::create_mid(Module::exe_ptr(draw_sprite_custom_matrix_multi__case2_Addr), draw_sprite_custom_matrix_multi_CenterSprite);
		draw_sprite_custom_matrix_multi_CenterSprite2_hk = safetyhook::create_mid(Module::exe_ptr(draw_sprite_custom_matrix_multi__case3_Addr), draw_sprite_custom_matrix_multi_CenterSprite2);
		draw_sprite_custom_matrix_multi_CenterSprite3_hk = safetyhook::create_mid(Module::exe_ptr(draw_sprite_custom_matrix_multi__case4_Addr), draw_sprite_custom_matrix_multi_CenterSprite3);

		// Fixes for the time displays in time attack mode
		DispTimeAttack2D_SpriteScalingForceRight_hk = safetyhook::create_mid((void*)0x4BE4BC, SpriteSpacingForceRight);
		DispTimeAttack2D_SpriteScalingDisable_hk = safetyhook::create_mid((void*)0x4BE4C1, SpriteSpacingDisable);
		DispTimeAttack2D_SpriteScalingForceLeft_hk = safetyhook::create_mid((void*)0x4BE4E7, SpriteSpacingForceLeft);
		DispTimeAttack2D_SpriteScalingForceEnable_hk = safetyhook::create_mid((void*)0x4BE575, SpriteSpacingEnable);


























		// REV indicator


		DispGearPosition_put_scroll_AdjustPosition_hk3 = safetyhook::create_mid((void*)0x4B90F6, put_scroll_AdjustPositionLeft);

		// Fix ghost car info text positions
		PutGhostGapInfo_AdjustPosition_hk = safetyhook::create_mid((void*)0x4BDE3A, PutGhostGapInfo_AdjustPosition);
		DispGhostGap_ForceLeft_hk = safetyhook::create_mid((void*)0x4BE045, SpriteSpacingForceLeft);
		DispGhostGap_ForceLeft2_hk = safetyhook::create_mid((void*)0x4BE083, SpriteSpacingForceLeft);
		DispGhostGap_ForceRight_hk = safetyhook::create_mid((void*)0x4BE0A5, SpriteSpacingForceRight);
		DispGhostGap_ForceRight2_hk = safetyhook::create_mid((void*)0x4BE067, SpriteSpacingForceRight);

		PutGhostGapInfo_sub_AdjustPosition_hk = safetyhook::create_mid((void*)0x4BDAE8, PutGhostGapInfo_sub_AdjustPosition);

		NaviPub_DispTimeAttackGoal_DisableScaling_hk = safetyhook::create_mid((void*)0x4BEA64, SpriteSpacingDisable);

		// adjusts the girlfriend request speech bubble
		ctrl_icon_work_AdjustPosition_hk = safetyhook::create_mid((void*)0x460D40, ctrl_icon_work_AdjustPosition);
		ctrl_icon_work_AdjustPosition2_hk = safetyhook::create_mid((void*)0x460FBC, ctrl_icon_work_AdjustPosition2);
		set_icon_work_AdjustPosition_hk = safetyhook::create_mid((void*)0x460A21, ctrl_icon_work_AdjustPosition2); // set_icon_work can use same logic as ctrl_icon_work_AdjustPosition2

		// "-" text when negative heart score
		DispTempHeartNum_AdjustPosition_hk = safetyhook::create_mid((void*)0x4BBA89, DispTempHeartNum_AdjustPosition);

		// C2C-specific speech bubbles
		C2CSpeechBubble_AdjustPositionESP0_hk1 = safetyhook::create_mid((void*)0x496AC7, C2CSpeechBubble_AdjustPositionESP0);
		C2CSpeechBubble_AdjustPositionESP0_hk2 = safetyhook::create_mid((void*)0x496B14, C2CSpeechBubble_AdjustPositionESP0);
		C2CSpeechBubble_AdjustPositionESP0_hk3 = safetyhook::create_mid((void*)0x496B39, C2CSpeechBubble_AdjustPositionESP0);
		C2CSpeechBubble_AdjustPositionESP0_hk4 = safetyhook::create_mid((void*)0x496B94, C2CSpeechBubble_AdjustPositionESP0);
		C2CSpeechBubble_AdjustPositionESP0_hk5 = safetyhook::create_mid((void*)0x496BE1, C2CSpeechBubble_AdjustPositionESP0);
		C2CSpeechBubble_AdjustPositionESP0_hk6 = safetyhook::create_mid((void*)0x496C10, C2CSpeechBubble_AdjustPositionESP0);
		C2CSpeechBubble_AdjustPositionESP0_hk7 = safetyhook::create_mid((void*)0x496C6A, C2CSpeechBubble_AdjustPositionESP0);

		C2CSpeechBubbleGF_AdjustPositionESP0_hk1 = safetyhook::create_mid((void*)0x4FCDC1, C2CSpeechBubble_AdjustPositionESP0);
		C2CSpeechBubbleGF_AdjustPositionESP0_hk2 = safetyhook::create_mid((void*)0x4FCDEA, C2CSpeechBubble_AdjustPositionESP0);
		C2CSpeechBubbleGF_AdjustPositionESP0_hk3 = safetyhook::create_mid((void*)0x4FCEB0, C2CSpeechBubble_AdjustPositionESP0);
		C2CSpeechBubbleGF_AdjustPositionESP0_hk4 = safetyhook::create_mid((void*)0x4FCED9, C2CSpeechBubble_AdjustPositionESP0);
		C2CSpeechBubbleGF_AdjustPositionESP0_hk5 = safetyhook::create_mid((void*)0x4FCF22, C2CSpeechBubble_AdjustPositionESP0);
		C2CSpeechBubbleGF_AdjustPositionESP0_hk6 = safetyhook::create_mid((void*)0x4FCF4F, C2CSpeechBubble_AdjustPositionESP0);

		// unsure if this has any effect...
		C2CSpeechBubbleGF_AdjustPositionESP0_hk7 = safetyhook::create_mid((void*)0x4FE8B1, C2CSpeechBubble_AdjustPositionESP0);

		// 4FD1A9 seemed related but no effect?
		C2CSpeechBubbleGFHeart_AdjustPositionESP0_hk1 = safetyhook::create_mid((void*)0x4FD60C, C2CSpeechBubble_AdjustPositionESP0);
		C2CSpeechBubbleGFHeart_AdjustPositionESP0_hk2 = safetyhook::create_mid((void*)0x4FD591, C2CSpeechBubble_AdjustPositionESP0);
		C2CSpeechBubbleGFHeart_AdjustPositionESP0_hk3 = safetyhook::create_mid((void*)0x4FD5CD, C2CSpeechBubble_AdjustPositionESP0);
		C2CSpeechBubbleGFHeart_AdjustPositionESP0_hk4 = safetyhook::create_mid((void*)0x4FD652, C2CSpeechBubble_AdjustPositionESP0);

		// ranking emoji position
		C2CSpeechBubbleGF_AdjustPositionESP0_hk8 = safetyhook::create_mid((void*)0x4FC84E, C2CSpeechBubble_AdjustPositionESP0);
		C2CSpeechBubbleGF_AdjustPositionESP0_hk9 = safetyhook::create_mid((void*)0x4FC882, C2CSpeechBubble_AdjustPositionESP0);

		// "rank: aaa" position
		C2CSpeechBubbleGF_AdjustPositionESP0_hk10 = safetyhook::create_mid((void*)0x4FC8B4, C2CSpeechBubble_AdjustPositionESP0);

		// speech bubble initial position
		C2CSpeechBubbleGF_AdjustPositionESP0_hk11 = safetyhook::create_mid((void*)0x4FC9EB, C2CSpeechBubble_AdjustPositionESP0);
		C2CSpeechBubbleGF_AdjustPositionESP0_hk12 = safetyhook::create_mid((void*)0x4FCA1E, C2CSpeechBubble_AdjustPositionESP0);
		C2CSpeechBubbleGF_AdjustPositionESP0_hk13 = safetyhook::create_mid((void*)0x4FCA51, C2CSpeechBubble_AdjustPositionESP0);
		C2CSpeechBubbleGF_AdjustPositionESP0_hk14 = safetyhook::create_mid((void*)0x4FCB20, C2CSpeechBubble_AdjustPositionESP4);

		// "don't lose your girlfriend" UI sprites




		// "test your slipstream" rival text


		return true;
	}
	static UIScaling instance;
};

UIScaling UIScaling::instance;

// R64 source restoration. The original user's HMD R64 test showed 6th/6
// single and HudScale effective only after the exact D3DXSprite Draw/Flush
// isolation existed. R62 already restores the FVF0x142 *GPU* draw owner;
// that alone does not force distinct queued D3DXSprite items to become
// distinct DrawIndexedPrimitive calls. Keep batch isolation strictly on
// screen-projected rank markers or the DispRank-specific kind0/kind1
// original callsites; never flush unrelated menu, GOAL, +TIME or HUD sprites.

namespace DX9ExD3DXSpriteLifetime
{
    // ID3DXSprite can outlive the game's global pointer during device loss.
    // Do not dereference a retained vtable unless the actual live game
    // sprite is still exactly the object whose Begin/Draws we observed.
    constexpr bool CanFlush(const void* candidate, const void* tracked,
        const void* live) noexcept
    {
        return candidate != nullptr && candidate == tracked &&
            candidate == live;
    }

    // OnLostDevice/OnResetDevice may be invoked on the OLD sprite after
    // 0x55B218 has already been cleared/replaced. The old tracked object
    // must still revoke its deferred +TIME/GOAL ownership.
    constexpr bool OwnsLifecycle(const void* callback, const void* tracked,
        const void* live) noexcept
    {
        return callback != nullptr &&
            (callback == tracked || callback == live);
    }

    // D3DXSprite::Draw is a CPU-side registration: a later game Flush/End
    // can rasterize it after its original +TIME caller or SpriteNode queue
    // has returned. Rebind ONLY an exclusively observed exact-owner batch
    // on the unchanged live sprite, and never while another queue is active.
    constexpr bool CanRestoreDeferredResultOwner(
        bool batchActive, bool queueActive, bool homogeneous,
        unsigned pendingDraws, bool exactLiveSprite,
        OutRunVR::GameSemantic::RenderScope scope,
        OutRunVR::GameSemantic::ProducerToken producer,
        bool exactDirectB9200Batch = false) noexcept
    {
        // Source-proven B9200 glyphs may use R84's finite eye plane only
        // DURING their actual direct/queued GPU owner. Their independent
        // D3DXSprite deferred-batch/Flush lifetime was never proven; do not
        // restore that owner after the original glyph call exits. Keep the
        // existing negative C++ static_assert for this exact source.
        return batchActive && !queueActive && homogeneous &&
            pendingDraws != 0u && exactLiveSprite &&
            (producer != OutRunVR::GameSemantic::ProducerToken::ResultTextB9200 ||
             exactDirectB9200Batch) &&
            (OutRunVR::GameSemantic::CanReprojectFiniteResultHudPlane(
                 scope, producer) ||
             (scope == OutRunVR::GameSemantic::RenderScope::ScreenHud &&
              producer == OutRunVR::GameSemantic::ProducerToken::PauseOptionArrow));
    }

    using OutRunVR::GameSemantic::RenderScope;
    using OutRunVR::GameSemantic::ProducerToken;

    // D3DXSprite may implicitly submit the PREVIOUS texture batch as soon
    // as the next unrelated Draw arrives. Drain only a proven outgoing exact
    // +TIME/GOAL batch *before* the new Draw can trigger that submission.
    // This is one flush per exact owner transition, never one per sprite.
    constexpr bool CanDrainDeferredResultBeforeForeignDraw(
        bool batchActive, bool queueActive, bool homogeneous,
        unsigned pendingDraws, bool exactLiveSprite,
        RenderScope pendingScope, ProducerToken pendingProducer,
        RenderScope incomingScope, ProducerToken incomingProducer,
        bool exactDirectB9200Batch = false) noexcept
    {
        return CanRestoreDeferredResultOwner(
            batchActive, queueActive, homogeneous, pendingDraws,
            exactLiveSprite, pendingScope, pendingProducer,
            exactDirectB9200Batch) &&
            (pendingScope != incomingScope ||
             pendingProducer != incomingProducer);
    }
    static_assert(CanDrainDeferredResultBeforeForeignDraw(
        true,false,true,2,true,RenderScope::ScreenHud,
        ProducerToken::StageExtensionTime,
        RenderScope::None,ProducerToken::None));
    static_assert(CanDrainDeferredResultBeforeForeignDraw(
        true,false,true,1,true,RenderScope::ScreenHud,
        ProducerToken::GoalTime150,
        RenderScope::ScreenHud,ProducerToken::GoalTime020));
    static_assert(!CanDrainDeferredResultBeforeForeignDraw(
        true,false,true,2,true,RenderScope::ScreenHud,
        ProducerToken::StageExtensionTime,
        RenderScope::ScreenHud,ProducerToken::StageExtensionTime));
    static_assert(!CanDrainDeferredResultBeforeForeignDraw(
        true,true,true,2,true,RenderScope::ScreenHud,
        ProducerToken::StageExtensionTime,
        RenderScope::None,ProducerToken::None));
    static_assert(!CanDrainDeferredResultBeforeForeignDraw(
        true,false,false,2,true,RenderScope::ScreenHud,
        ProducerToken::StageExtensionTime,
        RenderScope::None,ProducerToken::None));
    static_assert(!CanDrainDeferredResultBeforeForeignDraw(
        true,false,true,2,false,RenderScope::ScreenHud,
        ProducerToken::StageExtensionTime,
        RenderScope::None,ProducerToken::None));
    static_assert(CanRestoreDeferredResultOwner(
        true,false,true,3,true,RenderScope::ScreenHud,
        ProducerToken::StageExtensionTime));
    static_assert(CanRestoreDeferredResultOwner(
        true,false,true,1,true,RenderScope::ScreenHud,
        ProducerToken::GoalTime020));
    static_assert(!CanRestoreDeferredResultOwner(
        true,true,true,1,true,RenderScope::ScreenHud,
        ProducerToken::StageExtensionTime)); // live queue owns its own token
    static_assert(!CanRestoreDeferredResultOwner(
        true,false,false,2,true,RenderScope::ScreenHud,
        ProducerToken::StageExtensionTime)); // unrelated triangles mixed
    static_assert(!CanRestoreDeferredResultOwner(
        true,false,true,0,true,RenderScope::ScreenHud,
        ProducerToken::StageExtensionTime)); // no queued Draw
    static_assert(!CanRestoreDeferredResultOwner(
        true,false,true,2,false,RenderScope::ScreenHud,
        ProducerToken::StageExtensionTime)); // replaced/lost sprite
    static_assert(!CanRestoreDeferredResultOwner(
        true,false,true,2,true,RenderScope::ScreenHud,
        ProducerToken::ResultTextB9200)); // unverified result parent
    static_assert(CanRestoreDeferredResultOwner(
        true,false,true,2,true,RenderScope::ScreenHud,
        ProducerToken::ResultTextB9200, true)); // original stack proof
    static_assert(!CanRestoreDeferredResultOwner(
        true,true,true,2,true,RenderScope::ScreenHud,
        ProducerToken::ResultTextB9200, true)); // queue is independent
    static_assert(!CanDrainDeferredResultBeforeForeignDraw(
        true,false,true,2,true,RenderScope::ScreenHud,
        ProducerToken::ResultTextB9200,RenderScope::None,
        ProducerToken::None)); // unproven remains native fallback
    static_assert(CanDrainDeferredResultBeforeForeignDraw(
        true,false,true,2,true,RenderScope::ScreenHud,
        ProducerToken::ResultTextB9200,RenderScope::None,
        ProducerToken::None,true)); // proven outgoing batch
    static_assert(CanRestoreDeferredResultOwner(
        true,false,true,2,true,RenderScope::ScreenHud,
        ProducerToken::PauseOptionArrow));
    static_assert(!CanRestoreDeferredResultOwner(
        true,false,true,2,true,RenderScope::ScreenHud,
        ProducerToken::ExactScreenHudClipSprite));
    static_assert(!CanRestoreDeferredResultOwner(
        true,false,true,2,true,RenderScope::WorldBillboard,
        ProducerToken::StageExtensionTime)); // world must remain spatial

    // Compile-time positive and negative tests for real pointer identity,
    // including global replacement/null during a pending GPU batch.
    inline constexpr unsigned char OldSprite = 1;
    inline constexpr unsigned char NewSprite = 2;
    inline constexpr unsigned char ForeignSprite = 3;
    static_assert(CanFlush(&OldSprite, &OldSprite, &OldSprite));
    static_assert(!CanFlush(&OldSprite, &OldSprite, &NewSprite));
    static_assert(!CanFlush(&NewSprite, &OldSprite, &NewSprite));
    static_assert(!CanFlush(&ForeignSprite, &OldSprite, &NewSprite));
    static_assert(!CanFlush(nullptr, &OldSprite, &OldSprite));
    static_assert(!CanFlush(&OldSprite, nullptr, &OldSprite));
    static_assert(OwnsLifecycle(&OldSprite, &OldSprite, nullptr));
    static_assert(OwnsLifecycle(&OldSprite, &OldSprite, &NewSprite));
    static_assert(OwnsLifecycle(&NewSprite, &OldSprite, &NewSprite));
    static_assert(!OwnsLifecycle(&ForeignSprite, &OldSprite, &NewSprite));
    static_assert(!OwnsLifecycle(nullptr, &OldSprite, &NewSprite));
}

class VRProjectedD3DXSpriteIsolationR64 : public Hook
{
    inline static SafetyHookInline Begin_hk{};
    inline static SafetyHookInline Draw_hk{};
    inline static SafetyHookInline Flush_hk{};
    inline static SafetyHookInline End_hk{};
    inline static SafetyHookInline LostDevice_hk{};
    inline static SafetyHookInline ResetDevice_hk{};
    inline static std::atomic<std::uint64_t> Flushes{ 0 };
    inline static std::atomic<std::uint64_t> Failures{ 0 };
    inline static std::atomic<std::uint64_t> StageFlushes{ 0 };
    inline static std::atomic<std::uint64_t> StageFallbacks{ 0 };
    inline static std::atomic<std::uint64_t> GoalFlushes{ 0 };
    inline static std::atomic<std::uint64_t> GoalFallbacks{ 0 };
    inline static std::atomic<std::uint64_t> VehicleMarkerBoundaryFlushes{ 0 };
    inline static std::atomic<std::uint64_t> VehicleMarkerBoundaryFailures{ 0 };

    // A D3DXSprite::Draw may queue triangles until Flush/End. A source-call
    // scope is NOT sufficient ownership for a deferred GPU Draw. We only
    // isolate +TIME on a known, single-owner active Begin/Draw batch, never
    // reassign an unknown pre-hook/mixed buffer to ScreenHud.
    // Single coherent Quest-style HUD command ledger. The live original
    // ID3DXSprite is still authoritative for physical draw/Flush/End.
    inline static thread_local OutRunVR::HudCommandBatch::Ledger HudBatch{};

    static bool IsExactSprite(void* self) noexcept
    {
        return self && self == *Module::exe_ptr<void*>(0x55B218);
    }

    static bool StageOwner(
        OutRunVR::GameSemantic::RenderScope scope,
        OutRunVR::GameSemantic::ProducerToken source) noexcept
    {
        return scope == OutRunVR::GameSemantic::RenderScope::ScreenHud &&
            source == OutRunVR::GameSemantic::ProducerToken::StageExtensionTime;
    }

    // GOAL helpers, progress, Sumo_Printf and exact B9200 glyph-wrapper
    // sources enqueue D3DX triangles beyond their original caller. Only
    // stack-proven B9200 glyph tags gain queued GPU ownership; the unsafe
    // nineteen original +5 midhooks stay disabled. Untagged/foreign/mixed
    // batches retain the native renderer submission path.
    static bool GoalOwner(
        OutRunVR::GameSemantic::RenderScope scope,
        OutRunVR::GameSemantic::ProducerToken source) noexcept
    {
        using namespace OutRunVR::GameSemantic;
        return scope == RenderScope::ScreenHud &&
            (source == ProducerToken::GoalTime020 ||
             source == ProducerToken::GoalTime150 ||
             source == ProducerToken::ResultProgress ||
             source == ProducerToken::OutRunStagePrintf ||
             source == ProducerToken::ResultTextB9200 ||
             source == ProducerToken::PauseOptionArrow);
    }

    static bool ProjectedVehicleMarkerOwner(
        OutRunVR::GameSemantic::RenderScope scope,
        OutRunVR::GameSemantic::ProducerToken source) noexcept
    {
        using namespace OutRunVR::GameSemantic;
        return scope == RenderScope::ProjectedWorldMarker2D &&
            (source == ProducerToken::RivalMarkerSprani ||
             source == ProducerToken::RankMarkerSprani ||
             source == ProducerToken::RankMarkerClipSprite);
    }

    // Rank 1/2/3 animated markers, rank 4/5 clip digits and the rival marker
    // all originate from a recovered vehicle Calc3D2D anchor. D3DXSprite can
    // defer their physical triangles beyond the source callback, so submit at
    // the exact queue-node boundary while node/epoch/anchor provenance is
    // still current. Never flush an untagged or invalid projected marker.
    static bool FlushExactVehicleMarkerAtQueueBoundary(
        const char* boundary) noexcept
    {
        using namespace OutRunVR::GameSemantic;
        if (!QueueRenderActive() || !HudBatch.active ||
            !HudBatch.homogeneous || HudBatch.drawCount == 0 ||
            !ProjectedVehicleMarkerOwner(
                HudBatch.scope, HudBatch.producer) ||
            !HudBatch.matchesGpuOwner(
                true, CurrentQueueNode(), CurrentQueueNodeEpoch()) ||
            !ProjectedVehicleMarkerOwner(
                EffectiveScope(), CurrentRenderProducerToken()))
            return false;

        const auto* marker = CurrentProjectedMarker();
        if (!marker || !marker->valid)
            return false;

        void* sprite = *Module::exe_ptr<void*>(0x55B218);
        if (!sprite || sprite != HudBatch.sprite)
            return false;

        const bool flushed = FlushTracked(sprite);
        auto& counter = flushed
            ? VehicleMarkerBoundaryFlushes
            : VehicleMarkerBoundaryFailures;
        const auto n = counter.fetch_add(1, std::memory_order_relaxed) + 1;
        if (Settings::VRTelemetry &&
            (n <= 8 || (n & (n - 1)) == 0))
        {
            spdlog::info(
                "VR VEHICLE MARKER D3DX QUEUE BOUNDARY FLUSH: boundary={} "
                "success={} hits={} producer={} node={} epoch={} markerValid=1",
                boundary ? boundary : "unknown", flushed ? 1 : 0, n,
                Name(CurrentRenderProducerToken()),
                CurrentQueueNode(), CurrentQueueNodeEpoch());
        }
        return flushed;
    }

    static void ForgetBatch() noexcept { HudBatch.forget(); }

    static bool StageTicketAllowsSubmission() noexcept
    {
        using namespace OutRunVR::GameSemantic;
        if (HudBatch.producer != ProducerToken::StageExtensionTime ||
            HudBatch.queued)
            return true;
        return OutRunVR::StageExtension::AllowDirectBatchTicket(
            HudBatch.stageSourceTicket, StageTimeLiveTicket,
            StageTimeLiveAdmission.mayPublish(
                Settings::VREnabled, SpriteQueueDepth == 0,
                CurrentQueueNodeEpoch()));
    }

    static HRESULT __stdcall BeginDest(void* self, DWORD flags)
    {
        const auto beforeBegin = HudBatch.snapshot();
        // A nested Begin returning INVALIDCALL cannot close the prior native
        // batch; its +TIME/GOAL owner must survive to the original Flush/End.
        // Any OTHER Begin failure may mean device loss or a driver error:
        // keeping that owner's deferred GPU provenance across Reset is unsafe.
        const HRESULT hr = Begin_hk.stdcall<HRESULT>(self, flags);
        if (IsExactSprite(self))
        {
            // A reentrant successful Begin has already published a NEW
            // batch. The outer native Begin must not overwrite its source.
            if (HudBatch.generation == beforeBegin.generation)
                HudBatch.onBeginResult(
                    self, SUCCEEDED(hr), hr == D3DERR_INVALIDCALL);
        }
        else if (self && self == HudBatch.sprite)
        {
            // The global game sprite changed while original Begin executed.
            // A previously tracked object is no longer proof of a live batch.
            HudBatch.invalidate();
        }
        return hr;
    }

    static HRESULT __stdcall FlushDest(void* self)
    {
        using namespace OutRunVR::GameSemantic;
        const auto submission = HudBatch.snapshot();
        const auto submissionProducer = HudBatch.producer;
        // The game's normal Flush is allowed to occur after the original
        // +TIME/GOAL source leaves. Recover the proven producer for the
        // physical GPU draw, not merely the earlier CPU Draw registration.
        // Unknown, mixed, foreign, Reset, and live-queue batches remain
        // untouched. ScopedExactProducerSemantic restores every prior scope
        // (including a pending marker) even when the game Flush fails.
        const bool restore = StageTicketAllowsSubmission() &&
            HudBatch.matchesGpuOwner(false, nullptr, 0) &&
            DX9ExD3DXSpriteLifetime::CanRestoreDeferredResultOwner(
            HudBatch.active, QueueRenderActive(), HudBatch.homogeneous,
            HudBatch.drawCount,
            DX9ExD3DXSpriteLifetime::CanFlush(
                self, HudBatch.sprite, *Module::exe_ptr<void*>(0x55B218)),
            HudBatch.scope, HudBatch.producer,
            HudBatch.provenDirectB9200 && !HudBatch.queued);
        // Rival-specific forensic sink: a deferred 0xBB796 D3DX Draw can
        // remain in this ledger after the native source-call scope ended.
        // The +TIME/GOAL restore whitelist intentionally excludes that
        // projected-world rival; prove a REAL physical Flush occurred
        // before considering any isolated rival owner restoration.
        if (Settings::VREnabled && Settings::VRTelemetry &&
            HudBatch.producer == ProducerToken::RivalMarkerSprani)
        {
            static std::atomic<std::uint64_t> rivalSinkProbes{0};
            const auto n = rivalSinkProbes.fetch_add(
                1, std::memory_order_relaxed) + 1;
            if (n <= 8 || (n & (n - 1)) == 0)
                spdlog::info(
                    "VR RIVAL NATIVE GPU FLUSH SINK: hits={} pendingDraws={} batchActive={} homogeneous={} scope={} queueActive={} restore={} exactLiveSprite={}",
                    n, HudBatch.drawCount, HudBatch.active ? 1 : 0,
                    HudBatch.homogeneous ? 1 : 0,
                    Name(HudBatch.scope), QueueRenderActive() ? 1 : 0,
                    restore ? 1 : 0,
                    DX9ExD3DXSpriteLifetime::CanFlush(
                        self, HudBatch.sprite,
                        *Module::exe_ptr<void*>(0x55B218)) ? 1 : 0);
        }
        // A mixed/unknown older native batch must not borrow a currently
        // active +TIME or GOAL direct source at PHYSICAL Flush/End. Verified
        // homogeneous owner batches still restore their exact producer;
        // queued node GPU ownership and native HRESULT remain unchanged.
        const bool unprovenResult =
            CanSuppressUnprovenDirectResultD3DXSubmission(
                restore, QueueRenderActive(), EffectiveScope(),
                CurrentRenderProducerToken());
        const bool traceExactPhysicalFlush = Settings::VRTelemetry &&
            HudBatch.active &&
            OutRunVR::GameSemantic::CanReprojectFiniteResultHudPlane(
                HudBatch.scope, HudBatch.producer);
        if (traceExactPhysicalFlush)
        {
            LARGE_INTEGER qpc{};
            QueryPerformanceCounter(&qpc);
            spdlog::info(
                "VR TRACE D3DX PHYSICAL FULL: phase=FLUSH_PRE qpc={} producer={} "
                "scope={} restore={} unproven={} active={} draws={} homogeneous={} "
                "queued={} node=0x{:X} epoch={} generation={} sprite=0x{:X} self=0x{:X}",
                qpc.QuadPart, Name(HudBatch.producer), Name(HudBatch.scope),
                restore ? 1 : 0, unprovenResult ? 1 : 0,
                HudBatch.active ? 1 : 0, HudBatch.drawCount,
                HudBatch.homogeneous ? 1 : 0, HudBatch.queued ? 1 : 0,
                reinterpret_cast<std::uintptr_t>(HudBatch.queueNode),
                HudBatch.queueEpoch, HudBatch.generation,
                reinterpret_cast<std::uintptr_t>(HudBatch.sprite),
                reinterpret_cast<std::uintptr_t>(self));
        }
        HRESULT hr;
        {
            ScopedUnprovenDirectResultD3DXSubmission unproven(unprovenResult);
            ScopedExactProducerSemantic owned(
                restore ? HudBatch.scope : RenderScope::None, nullptr, restore,
                restore ? HudBatch.producer : ProducerToken::None);
            hr = Flush_hk.stdcall<HRESULT>(self);
        }
        if (traceExactPhysicalFlush)
        {
            LARGE_INTEGER qpc{};
            QueryPerformanceCounter(&qpc);
            spdlog::info(
                "VR TRACE D3DX PHYSICAL FULL: phase=FLUSH_POST qpc={} producer={} "
                "hr=0x{:08X} submissionGeneration={} liveGeneration={} "
                "liveActive={} liveDraws={} liveHomogeneous={}",
                qpc.QuadPart, Name(submissionProducer),
                static_cast<unsigned>(hr), submission.generation,
                HudBatch.generation, HudBatch.active ? 1 : 0,
                HudBatch.drawCount, HudBatch.homogeneous ? 1 : 0);
        }
        // The inline vtable hook can receive a foreign ID3DXSprite sharing
        // this method address. Preserve its native Flush/HRESULT, but never
        // let it complete the tracked game-sprite +TIME/GOAL ledger.
        if (self && self == submission.sprite)
            HudBatch.completeNativeFlush(submission, SUCCEEDED(hr));
        return hr;
    }

    static HRESULT __stdcall EndDest(void* self)
    {
        using namespace OutRunVR::GameSemantic;
        const auto submission = HudBatch.snapshot();
        const auto submissionProducer = HudBatch.producer;
        // ID3DXSprite::End may be the first physical submission when neither
        // a source-exit nor a queue boundary was able to flush safely.
        // Preserve the exact homogeneous producer only until End returns;
        // the native HRESULT and normal batch teardown are unchanged.
        const bool restore = StageTicketAllowsSubmission() &&
            HudBatch.matchesGpuOwner(false, nullptr, 0) &&
            DX9ExD3DXSpriteLifetime::CanRestoreDeferredResultOwner(
            HudBatch.active, QueueRenderActive(), HudBatch.homogeneous,
            HudBatch.drawCount,
            DX9ExD3DXSpriteLifetime::CanFlush(
                self, HudBatch.sprite, *Module::exe_ptr<void*>(0x55B218)),
            HudBatch.scope, HudBatch.producer,
            HudBatch.provenDirectB9200 && !HudBatch.queued);
        // Rival-specific forensic sink: a deferred 0xBB796 D3DX Draw can
        // remain in this ledger after the native source-call scope ended.
        // The +TIME/GOAL restore whitelist intentionally excludes that
        // projected-world rival; prove a REAL physical End occurred
        // before considering any isolated rival owner restoration.
        if (Settings::VREnabled && Settings::VRTelemetry &&
            HudBatch.producer == ProducerToken::RivalMarkerSprani)
        {
            static std::atomic<std::uint64_t> rivalSinkProbes{0};
            const auto n = rivalSinkProbes.fetch_add(
                1, std::memory_order_relaxed) + 1;
            if (n <= 8 || (n & (n - 1)) == 0)
                spdlog::info(
                    "VR RIVAL NATIVE GPU END SINK: hits={} pendingDraws={} batchActive={} homogeneous={} scope={} queueActive={} restore={} exactLiveSprite={}",
                    n, HudBatch.drawCount, HudBatch.active ? 1 : 0,
                    HudBatch.homogeneous ? 1 : 0,
                    Name(HudBatch.scope), QueueRenderActive() ? 1 : 0,
                    restore ? 1 : 0,
                    DX9ExD3DXSpriteLifetime::CanFlush(
                        self, HudBatch.sprite,
                        *Module::exe_ptr<void*>(0x55B218)) ? 1 : 0);
        }
        // A mixed/unknown older native batch must not borrow a currently
        // active +TIME or GOAL direct source at PHYSICAL Flush/End. Verified
        // homogeneous owner batches still restore their exact producer;
        // queued node GPU ownership and native HRESULT remain unchanged.
        const bool unprovenResult =
            CanSuppressUnprovenDirectResultD3DXSubmission(
                restore, QueueRenderActive(), EffectiveScope(),
                CurrentRenderProducerToken());
        const bool traceExactPhysicalEnd = Settings::VRTelemetry &&
            HudBatch.active &&
            OutRunVR::GameSemantic::CanReprojectFiniteResultHudPlane(
                HudBatch.scope, HudBatch.producer);
        if (traceExactPhysicalEnd)
        {
            LARGE_INTEGER qpc{};
            QueryPerformanceCounter(&qpc);
            spdlog::info(
                "VR TRACE D3DX PHYSICAL FULL: phase=END_PRE qpc={} producer={} "
                "scope={} restore={} unproven={} active={} draws={} homogeneous={} "
                "queued={} node=0x{:X} epoch={} generation={} sprite=0x{:X} self=0x{:X}",
                qpc.QuadPart, Name(HudBatch.producer), Name(HudBatch.scope),
                restore ? 1 : 0, unprovenResult ? 1 : 0,
                HudBatch.active ? 1 : 0, HudBatch.drawCount,
                HudBatch.homogeneous ? 1 : 0, HudBatch.queued ? 1 : 0,
                reinterpret_cast<std::uintptr_t>(HudBatch.queueNode),
                HudBatch.queueEpoch, HudBatch.generation,
                reinterpret_cast<std::uintptr_t>(HudBatch.sprite),
                reinterpret_cast<std::uintptr_t>(self));
        }
        HRESULT hr;
        {
            ScopedUnprovenDirectResultD3DXSubmission unproven(unprovenResult);
            ScopedExactProducerSemantic owned(
                restore ? HudBatch.scope : RenderScope::None, nullptr, restore,
                restore ? HudBatch.producer : ProducerToken::None);
            hr = End_hk.stdcall<HRESULT>(self);
        }
        if (traceExactPhysicalEnd)
        {
            LARGE_INTEGER qpc{};
            QueryPerformanceCounter(&qpc);
            spdlog::info(
                "VR TRACE D3DX PHYSICAL FULL: phase=END_POST qpc={} producer={} "
                "hr=0x{:08X} submissionGeneration={} liveGeneration={} "
                "liveActive={} liveDraws={} liveHomogeneous={}",
                qpc.QuadPart, Name(submissionProducer),
                static_cast<unsigned>(hr), submission.generation,
                HudBatch.generation, HudBatch.active ? 1 : 0,
                HudBatch.drawCount, HudBatch.homogeneous ? 1 : 0);
        }
        // A foreign ID3DXSprite End must not tear down the tracked game
        // sprite ledger. Exact-object generation/reentrancy handling remains
        // inside completeNativeEnd.
        if (self && self == submission.sprite)
            HudBatch.completeNativeEnd(submission);
        return hr;
    }

    // ID3DXSprite slots 12/13 invalidate its internal GPU batch across a
    // D3D9 Reset. OnLostDevice can fail or arrive without a successful End;
    // neither event proves the prior Draws were submitted. Never let stale
    // +TIME/GOAL ownership trigger a Flush after the device changes.
    static void InvalidateForDeviceLifecycle(
        bool wasTrackedOrExactGameSprite,
        const OutRunVR::HudCommandBatch::Ledger::NativeSnapshot& entry) noexcept
    {
        // The original OnLost/OnReset may replace the global sprite pointer
        // or synchronously reenter a successful Begin. Retire only the batch
        // generation that owned the lifecycle callback at entry; a newer
        // generation is independent and must survive the stale outer return.
        if (!wasTrackedOrExactGameSprite ||
            !HudBatch.sameGeneration(entry))
            return;
        HudBatch.invalidate();
    }

    static void LogDeviceLifecycle(
        const char* phase,
        const OutRunVR::HudCommandBatch::Ledger::NativeSnapshot& entry,
        bool ownsBatch, bool invalidated,
        bool entryActive, unsigned entryDrawCount, bool entryHomogeneous,
        OutRunVR::GameSemantic::RenderScope entryScope,
        OutRunVR::GameSemantic::ProducerToken entryProducer,
        HRESULT hr) noexcept
    {
        if (!Settings::VRTelemetry)
            return;
        const auto resetTrace = OutRunVR::D3D9ResetTrace::Read();
        spdlog::info(
            "VR HUD D3DX LIFECYCLE: phase={} hr=0x{:08X} "
            "ownsBatch={} invalidated={} entrySprite=0x{:X} "
            "entryGeneration={} entryMutation={} entryActive={} "
            "entryDrawCount={} entryHomogeneous={} entryScope={} "
            "entryProducer={} postGeneration={} postMutation={} "
            "postActive={} postDrawCount={} resetEpoch={} resetQpc={} "
            "resetFlags=0x{:X} resetSnapshotStable={}",
            phase, static_cast<unsigned>(hr),
            ownsBatch ? 1 : 0, invalidated ? 1 : 0,
            reinterpret_cast<std::uintptr_t>(entry.sprite),
            entry.generation, entry.mutationSerial,
            entryActive ? 1 : 0, entryDrawCount,
            entryHomogeneous ? 1 : 0,
            OutRunVR::GameSemantic::Name(entryScope),
            OutRunVR::GameSemantic::Name(entryProducer),
            HudBatch.generation, HudBatch.mutationSerial,
            HudBatch.active ? 1 : 0, HudBatch.drawCount,
            resetTrace.resetSerial, resetTrace.qpc, resetTrace.flags,
            resetTrace.readStable ? 1 : 0);
    }

    static HRESULT __stdcall LostDeviceDest(void* self)
    {
        const auto entry = HudBatch.snapshot();
        const bool entryActive = HudBatch.active;
        const unsigned entryDrawCount = HudBatch.drawCount;
        const bool entryHomogeneous = HudBatch.homogeneous;
        const auto entryScope = HudBatch.scope;
        const auto entryProducer = HudBatch.producer;
        const bool ownsBatch = DX9ExD3DXSpriteLifetime::OwnsLifecycle(
            self, entry.sprite, *Module::exe_ptr<void*>(0x55B218));
        const HRESULT hr = LostDevice_hk.stdcall<HRESULT>(self);
        const bool invalidated =
            ownsBatch && HudBatch.sameGeneration(entry);
        InvalidateForDeviceLifecycle(ownsBatch, entry);
        LogDeviceLifecycle(
            "LOST_DEVICE", entry, ownsBatch, invalidated,
            entryActive, entryDrawCount, entryHomogeneous,
            entryScope, entryProducer, hr);
        return hr;
    }

    static HRESULT __stdcall ResetDeviceDest(void* self)
    {
        const auto entry = HudBatch.snapshot();
        const bool entryActive = HudBatch.active;
        const unsigned entryDrawCount = HudBatch.drawCount;
        const bool entryHomogeneous = HudBatch.homogeneous;
        const auto entryScope = HudBatch.scope;
        const auto entryProducer = HudBatch.producer;
        const bool ownsBatch = DX9ExD3DXSpriteLifetime::OwnsLifecycle(
            self, entry.sprite, *Module::exe_ptr<void*>(0x55B218));
        const HRESULT hr = ResetDevice_hk.stdcall<HRESULT>(self);
        const bool invalidated =
            ownsBatch && HudBatch.sameGeneration(entry);
        InvalidateForDeviceLifecycle(ownsBatch, entry);
        LogDeviceLifecycle(
            "RESET_DEVICE", entry, ownsBatch, invalidated,
            entryActive, entryDrawCount, entryHomogeneous,
            entryScope, entryProducer, hr);
        return hr;
    }

    static bool FlushTracked(void* self) noexcept
    {
        // Queue-end used to call this with HudBatch.sprite directly. A silent
        // sprite replacement (or global cleared before OnLostDevice) made
        // that old pointer potentially freed: never read its vtable.
        void* liveSprite = *Module::exe_ptr<void*>(0x55B218);
        if (!HudBatch.active ||
            !DX9ExD3DXSpriteLifetime::CanFlush(
                self, HudBatch.sprite, liveSprite))
        {
            if (self && self == HudBatch.sprite && self != liveSprite)
            {
                const auto staleEntry = HudBatch.snapshot();
                InvalidateForDeviceLifecycle(true, staleEntry);
            }
            return false;
        }
        void** vtable = *reinterpret_cast<void***>(self);
        if (!vtable || !vtable[10])
            return false;
        using FlushFn = HRESULT(__stdcall*)(void*);
        return SUCCEEDED(reinterpret_cast<FlushFn>(vtable[10])(self));
    }

public:
    static void RevokeDirectStageTicket(std::uint64_t ticket) noexcept
    {
        HudBatch.revokeDirectStageTicket(ticket);
    }

    // Direct +TIME numeric glyphs do not pass through QueueNode. D3DX may
    // submit the previous Draw batch while the first new glyph is queued.
    // Split only a complete, homogeneous, already-tracked batch with the
    // currently live outgoing scope+producer. Never flush an unknown batch
    // or broaden HUD ownership; the existing fail-closed path remains.
    static void BeforeDirectStageSource() noexcept
    {
        using namespace OutRunVR::GameSemantic;
        if (QueueRenderActive())
            return;
        HudBatch.boundaryReady = false;
        void* sprite = *Module::exe_ptr<void*>(0x55B218);
        if (!HudBatch.active || sprite != HudBatch.sprite || HudBatch.drawCount == 0)
            return;
        if (!StageTicketAllowsSubmission() ||
            !HudBatch.matchesGpuOwner(false, nullptr, 0) ||
            !CanFlushD3DXPreQueueStageBatch(
                false, true, HudBatch.homogeneous,
                HudBatch.scope, HudBatch.producer,
                EffectiveScope(), CurrentRenderProducerToken()) ||
            !FlushTracked(sprite))
        {
            StageFallbacks.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        StageFlushes.fetch_add(1, std::memory_order_relaxed);
    }

    // The E8 parent can return without an intervening D3DX Draw flush
    // (including reentrant draw and internal texture batching). Keep the
    // exact semantic alive through the final GPU submission. This is not a
    // global Flush: an unknown, mixed, foreign or queued batch is untouched.
    static void AfterDirectStageSource() noexcept
    {
        using namespace OutRunVR::GameSemantic;
        void* sprite = *Module::exe_ptr<void*>(0x55B218);
        if (!StageTicketAllowsSubmission() ||
            !HudBatch.matchesGpuOwner(false, nullptr, 0) ||
            !CanFlushD3DXDirectStageAtExit(
                QueueRenderActive(), HudBatch.active,
                sprite != nullptr && sprite == HudBatch.sprite,
                HudBatch.drawCount, HudBatch.homogeneous, HudBatch.scope, HudBatch.producer,
                EffectiveScope(), CurrentRenderProducerToken()))
            return;
        if (FlushTracked(sprite))
            StageFlushes.fetch_add(1, std::memory_order_relaxed);
        else
        {
            HudBatch.boundaryReady = false;
            StageFallbacks.fetch_add(1, std::memory_order_relaxed);
        }
    }

    // GOAL print helpers 0xBE020 and 0xBE150 can submit direct D3DX
    // triangles outside SpriteNode dispatch. Never relabel an existing
    // unknown, mixed or unrelated buffer with the incoming GOAL token.
    static void BeforeDirectGoalSource() noexcept
    {
        using namespace OutRunVR::GameSemantic;
        if (QueueRenderActive())
            return;
        HudBatch.boundaryReady = false;
        void* sprite = *Module::exe_ptr<void*>(0x55B218);
        if (!HudBatch.active || sprite != HudBatch.sprite || HudBatch.drawCount == 0)
            return;
        if (!StageTicketAllowsSubmission() ||
            !HudBatch.matchesGpuOwner(false, nullptr, 0) ||
            !CanFlushD3DXPreQueueStageBatch(
                false, true, HudBatch.homogeneous, HudBatch.scope, HudBatch.producer,
                EffectiveScope(), CurrentRenderProducerToken()) ||
            !FlushTracked(sprite))
        {
            GoalFallbacks.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        GoalFlushes.fetch_add(1, std::memory_order_relaxed);
    }

    static void AfterDirectGoalSource() noexcept
    {
        using namespace OutRunVR::GameSemantic;
        // The a22be86a HMD-correct rival had no GOAL D3DX exit flush.
        // The newer E rival wrapper calls this GOAL-only gate, but its
        // ScreenHud/GOAL producer whitelist EXCLUDES RivalMarkerSprani.
        // Observe whether a real rival D3DX batch exists; do NOT force
        // a new physical Flush or accidentally promote generic 2D sprites.
        if (Settings::VREnabled && Settings::VRTelemetry &&
            CurrentRenderProducerToken() == ProducerToken::RivalMarkerSprani)
        {
            static std::atomic<std::uint64_t> probes{0};
            const auto n = probes.fetch_add(1, std::memory_order_relaxed) + 1;
            if (n <= 8 || (n & (n - 1)) == 0)
                spdlog::info(
                    "VR RIVAL DIRECT D3DX GOAL-GATE PROBE: hits={} batchActive={} pendingDraws={} homogeneous={} batchScope={} batchProducer={} queueActive={} stageTicketAllows={} physicalSprite={}",
                    n, HudBatch.active ? 1 : 0, HudBatch.drawCount,
                    HudBatch.homogeneous ? 1 : 0,
                    Name(HudBatch.scope), Name(HudBatch.producer),
                    QueueRenderActive() ? 1 : 0,
                    StageTicketAllowsSubmission() ? 1 : 0,
                    HudBatch.sprite == *Module::exe_ptr<void*>(0x55B218) ? 1 : 0);
        }
        void* sprite = *Module::exe_ptr<void*>(0x55B218);
        if (!StageTicketAllowsSubmission() ||
            !HudBatch.matchesGpuOwner(false, nullptr, 0) ||
            !CanFlushD3DXDirectGoalAtExit(
                QueueRenderActive(), HudBatch.active,
                sprite != nullptr && sprite == HudBatch.sprite,
                HudBatch.drawCount, HudBatch.homogeneous, HudBatch.scope,
                HudBatch.producer, EffectiveScope(),
                CurrentRenderProducerToken()))
            return;
        if (FlushTracked(sprite))
            GoalFlushes.fetch_add(1, std::memory_order_relaxed);
        else
        {
            HudBatch.boundaryReady = false;
            GoalFallbacks.fetch_add(1, std::memory_order_relaxed);
        }
    }

    // Called BEFORE SelectSpriteQueueNode replaces the outgoing producer.
    // Any prior homogeneous batch flushes under its ORIGINAL queue owner;
    // only then may the incoming +TIME owner start a separate batch.
    static void BeforeQueueNode(const void* nextNode) noexcept
    {
        using namespace OutRunVR::GameSemantic;
        ProducerToken nextProducer = ProducerToken::None;
        const auto nextScope =
            PeekSpriteNodeScope(nextNode, RenderScope::None, &nextProducer);

        // A direct numeric +TIME/GOAL D3DX Draw may still be outstanding
        // when the very first unrelated queued SpriteNode is selected.
        // Here QueueRenderActive() is false, so the existing outgoing queue
        // transition check cannot see the earlier source. Submit that
        // *proven* batch with its saved owner before changing queue context.
        // Native End remains authoritative for unknown/mixed/failed batches.
        void* firstQueueSprite = *Module::exe_ptr<void*>(0x55B218);
        // Preserve a proven B9200 direct batch before the first native
        // queued node replaces its GPU scope. Unproven B9200 is excluded.
        const bool provenDirectResultText = !QueueRenderActive() &&
            HudBatch.producer == ProducerToken::ResultTextB9200 &&
            HudBatch.matchesGpuOwner(false, nullptr, 0) &&
            DX9ExD3DXSpriteLifetime::CanRestoreDeferredResultOwner(
                HudBatch.active, false, HudBatch.homogeneous,
                HudBatch.drawCount,
                DX9ExD3DXSpriteLifetime::CanFlush(
                    firstQueueSprite, HudBatch.sprite, firstQueueSprite),
                HudBatch.scope, HudBatch.producer,
                HudBatch.provenDirectB9200);
        if (StageTicketAllowsSubmission() &&
            (provenDirectResultText ||
            CanDrainDirectResultBeforeFirstQueueNode(
                QueueRenderActive(), HudBatch.active,
                DX9ExD3DXSpriteLifetime::CanFlush(
                    firstQueueSprite, HudBatch.sprite, firstQueueSprite),
                HudBatch.drawCount, HudBatch.homogeneous,
                HudBatch.scope, HudBatch.producer, nextScope, nextProducer,
                !HudBatch.queued && HudBatch.queueNode == nullptr &&
                    HudBatch.queueEpoch == 0)))
        {
            const auto outgoingScope = HudBatch.scope;
            const auto outgoingProducer = HudBatch.producer;
            const bool wasStage = StageOwner(outgoingScope, outgoingProducer);
            bool flushed = false;
            {
                ScopedExactProducerSemantic outgoingBatch(
                    outgoingScope, nullptr, true, outgoingProducer);
                flushed = FlushTracked(firstQueueSprite);
            }
            if (flushed)
            {
                (wasStage ? StageFlushes : GoalFlushes).fetch_add(
                    1, std::memory_order_relaxed);
            }
            else
            {
                // Failed Flush and any lost vtable/live-object proof cannot
                // authorize a later optical owner. Preserve original End
                // but withdraw our batch identity until the next Begin.
                HudBatch.active = false;
                ForgetBatch();
                HudBatch.boundaryReady = false;
                (wasStage ? StageFallbacks : GoalFallbacks).fetch_add(
                    1, std::memory_order_relaxed);
            }
        }
        // Vehicle rank/rival D3DX Draws can remain buffered after their exact
        // producer callbacks. Flush BEFORE SelectSpriteQueueNode switches the
        // queue owner so 1/2/3/4/5 and rival all retain the same recovered
        // vehicle anchor/node/epoch through the physical GPU submission.
        if (QueueRenderActive() && CurrentQueueNode() != nextNode)
            FlushExactVehicleMarkerAtQueueBoundary("NEXT_NODE");

        const bool enteringStage = StageOwner(nextScope, nextProducer);
        const bool leavingStage = QueueRenderActive() &&
            StageOwner(EffectiveScope(), CurrentRenderProducerToken());
        const bool enteringGoal = GoalOwner(nextScope, nextProducer);
        const bool leavingGoal = QueueRenderActive() &&
            GoalOwner(EffectiveScope(), CurrentRenderProducerToken());
        // A pair of GOAL E8 helpers have different source tokens even
        // though both are ScreenHud. The outgoing GPU batch must be
        // submitted before the queue selects the new helper.
        const bool goalBoundary =
            (enteringGoal != leavingGoal) ||
            (enteringGoal && leavingGoal &&
             nextProducer != CurrentRenderProducerToken());
        // The outgoing and incoming +TIME sprites can carry the SAME
        // ScreenHud/StageExtensionTime token while belonging to distinct
        // queue nodes. R33 validates queueNode and queueEpoch for each GPU
        // submission, so flushing only on producer changes can submit the
        // earlier node with the next one's identity (lost stereo/headlock).
        // Drain the old homogeneous batch under its old queue node first.
        // The normal owner/mixed/live-sprite checks below still fail closed.
        const bool stageNodeBoundary =
            CanIsolateD3DXStageQueueNodeTransition(
                QueueRenderActive(), CurrentQueueNode(), nextNode,
                EffectiveScope(), CurrentRenderProducerToken(),
                nextScope, nextProducer);
        // A GOAL/result batch can cross two different queued SpriteNodes
        // bearing the same original producer (progress %, elapsed glyphs).
        // The old goalBoundary tested only token changes, so an outgoing
        // physical node could be submitted with the incoming R33 queue epoch.
        // Submit under the old node before SelectSpriteQueueNode changes it.
        const bool goalNodeBoundary =
            CanIsolateD3DXGoalQueueNodeTransition(
                QueueRenderActive(), CurrentQueueNode(), nextNode,
                EffectiveScope(), CurrentRenderProducerToken(),
                nextScope, nextProducer);
        if (enteringStage == leavingStage && !goalBoundary &&
            !stageNodeBoundary && !goalNodeBoundary)
            return;

        void* sprite = *Module::exe_ptr<void*>(0x55B218);
        if (!HudBatch.active || sprite != HudBatch.sprite)
        {
            HudBatch.boundaryReady = false;
            return;
        }
        if (HudBatch.drawCount != 0)
        {
            // Telemetry must follow the outgoing physical batch owner.
            // Queue-boundary rendering behavior is unchanged; this only keeps
            // +TIME and GOAL success/fallback counters from contaminating each
            // other during the common D3DX submission path.
            const bool outgoingStage =
                StageOwner(HudBatch.scope, HudBatch.producer);

            // Before SelectSpriteQueueNode, a homogeneous PRE-QUEUE
            // direct buffer can still be submitted with its OLD scope.
            // The old unconditional !QueueRenderActive() guard missed this
            // first +TIME edge and let later End outlive ScreenHud source.
            // Mixed, unknown prehook and mismatched buffers still fail closed;
            // ordinary first-queue GOAL/unrelated entries keep the old rule.
            if (!HudBatch.matchesGpuOwner(
                    QueueRenderActive(), CurrentQueueNode(),
                    CurrentQueueNodeEpoch()) ||
                !CanFlushD3DXPreQueueStageBatch(
                    // A first GOAL SpriteNode is also a valid queue transition:
                    // drain a proven prior direct batch under its OLD owner
                    // before selecting the GOAL source, exactly as for +TIME.
                    QueueRenderActive(), enteringStage || enteringGoal,
                    HudBatch.homogeneous,
                    HudBatch.scope, HudBatch.producer,
                    EffectiveScope(), CurrentRenderProducerToken()) ||
                !FlushTracked(sprite))
            {
                HudBatch.boundaryReady = false;
                (outgoingStage ? StageFallbacks : GoalFallbacks).fetch_add(
                    1, std::memory_order_relaxed);
                return;
            }
            (outgoingStage ? StageFlushes : GoalFlushes).fetch_add(
                1, std::memory_order_relaxed);
        }
        HudBatch.boundaryReady = enteringStage || enteringGoal;
    }

    static void BeforeQueueEnd() noexcept
    {
        using namespace OutRunVR::GameSemantic;
        // The final vehicle marker node has no following QueueNode callback.
        // Submit exact deferred rank/rival commands before queue teardown while
        // the current node/epoch/Calc3D2D marker are still authoritative.
        FlushExactVehicleMarkerAtQueueBoundary("QUEUE_END");
        if (HudBatch.boundaryReady && QueueRenderActive() &&
            HudBatch.matchesGpuOwner(
                true, CurrentQueueNode(), CurrentQueueNodeEpoch()) &&
            (StageOwner(EffectiveScope(), CurrentRenderProducerToken()) ||
             GoalOwner(EffectiveScope(), CurrentRenderProducerToken())) &&
            HudBatch.drawCount != 0 && HudBatch.homogeneous &&
            HudBatch.scope == EffectiveScope() &&
            HudBatch.producer == CurrentRenderProducerToken())
        {
            const bool outgoingStage =
                StageOwner(HudBatch.scope, HudBatch.producer);
            if (FlushTracked(HudBatch.sprite))
                (outgoingStage ? StageFlushes : GoalFlushes).fetch_add(
                    1, std::memory_order_relaxed);
            else
                (outgoingStage ? StageFallbacks : GoalFallbacks).fetch_add(
                    1, std::memory_order_relaxed);
        }
        HudBatch.boundaryReady = false;
    }

private:
    static HRESULT __stdcall DrawDest(
        void* self, IDirect3DTexture9* texture, const RECT* rect,
        const D3DVECTOR* center, const D3DVECTOR* pos, D3DCOLOR color)
    {
        // On a texture/provenance change the native Draw may internally
        // flush the earlier exact +TIME/GOAL batch BEFORE we can tag this
        // incoming Draw. Separate it under its original GPU owner now.
        // Queued, mixed and foreign buffers remain untouched/fail-closed.
        if (StageTicketAllowsSubmission() &&
            HudBatch.matchesGpuOwner(false, nullptr, 0) &&
            DX9ExD3DXSpriteLifetime::CanDrainDeferredResultBeforeForeignDraw(
                HudBatch.active, OutRunVR::GameSemantic::QueueRenderActive(),
                HudBatch.homogeneous,
                HudBatch.drawCount,
                DX9ExD3DXSpriteLifetime::CanFlush(
                    self, HudBatch.sprite, *Module::exe_ptr<void*>(0x55B218)),
                HudBatch.scope, HudBatch.producer,
                OutRunVR::GameSemantic::EffectiveScope(),
                OutRunVR::GameSemantic::CurrentRenderProducerToken(),
                HudBatch.provenDirectB9200 && !HudBatch.queued))
        {
            const bool wasStage = StageOwner(HudBatch.scope, HudBatch.producer);
            // The incoming foreign producer is already the current scope,
            // but FlushTracked physically submits the PREVIOUS +TIME/GOAL
            // triangles. Restore that proven homogeneous GPU-batch owner
            // across the native Flush, including a reentrant FlushDest.
            // The RAII guard restores the incoming producer and pending
            // one-shot token before the new Draw enters D3DX.
            const auto outgoingScope = HudBatch.scope;
            const auto outgoingProducer = HudBatch.producer;
            bool flushed = false;
            {
                OutRunVR::GameSemantic::ScopedExactProducerSemantic outgoingBatch(
                    outgoingScope, nullptr, true, outgoingProducer);
                flushed = FlushTracked(self);
            }
            if (flushed)
            {
                (wasStage ? StageFlushes : GoalFlushes).fetch_add(
                    1, std::memory_order_relaxed);
            }
            else
            {
                HudBatch.boundaryReady = false;
                (wasStage ? StageFallbacks : GoalFallbacks).fetch_add(
                    1, std::memory_order_relaxed);
            }
        }
        // Capture the source BEFORE native D3DX::Draw. The D3DX driver can
        // implicitly Flush a texture batch or reenter a hooked Begin/Draw;
        // sampling TLS only after return may attach the wrong producer to
        // an earlier GPU batch. A changed same-generation native session is
        // revoked, while a newer Begin is left untouched.
        using namespace OutRunVR::GameSemantic;
        // Some original B9200 result triangles enter native D3DX Draw
        // directly, bypassing the already source-tagged put_sprite_ex glyph
        // path. Bind ONLY a stack-proven GOAL result with no queue or owner.
        const bool unownedDirectGoal = Settings::VREnabled &&
            GoalResultPresentationState() &&
            !QueueRenderActive() &&
            CurrentRenderProducerToken() == ProducerToken::None;
        const bool exactB9200Direct = unownedDirectGoal &&
            OutRunVR::GoalResult::CanBindDirectB9200D3DXDraw(
                true, true, false, true, OriginalB9200GoalStackActive());
        std::optional<ScopedExactProducerSemantic> directB9200Owner;
        if (exactB9200Direct)
        {
            // Drain a proven previous-owner batch BEFORE switching scope;
            // the existing native Draw/Flush ledger owns the new batch.
            FlushD3DXBeforeDirectGoalSource();
            directB9200Owner.emplace(
                RenderScope::ScreenHud, nullptr, true,
                ProducerToken::ResultTextB9200);
        }
        const auto command = CapturePhysicalDrawCommand();
        const auto scope = command.scope;
        const auto source = command.producer;
        const bool fullVisualD3dx =
            Settings::VRTelemetry &&
            (source == ProducerToken::StageExtensionTime ||
             source == ProducerToken::ResultProgress ||
             source == ProducerToken::ResultTextB9200 ||
             source == ProducerToken::GoalTimeHelper ||
             source == ProducerToken::GoalTime020 ||
             source == ProducerToken::GoalTime150 ||
             source == ProducerToken::OutRunStagePrintf);
        static std::atomic<std::uint64_t> fullVisualD3dxSerial{0};
        const std::uint64_t fullVisualDrawSerial =
            fullVisualD3dx
                ? fullVisualD3dxSerial.fetch_add(
                    1,std::memory_order_relaxed)+1 : 0;
        if(fullVisualD3dx)
        {
            LARGE_INTEGER qpc{};
            QueryPerformanceCounter(&qpc);
            spdlog::info(
                "VR TRACE D3DX DRAW FULL: phase=PRE serial={} qpc={} producer={} "
                "sourceFamily={} scope={} stageTicket={} stageEntrySerial={} "
                "queued={} node=0x{:X} epoch={} self=0x{:X} tex=0x{:X} "
                "rectValid={} rect={},{},{},{} centerValid={} center={:.9g},{:.9g},{:.9g} "
                "posValid={} pos={:.9g},{:.9g},{:.9g} color=0x{:08X}",
                fullVisualDrawSerial,qpc.QuadPart,Name(source),
                source == ProducerToken::StageExtensionTime
                    ? (command.queued
                        ? "QUEUED_JOIN_NODE_RECEIPT"
                        : (StageExtensionLiveNaviSource
                            ? "LIVE_NAVI" : "GOAL_RESULT_PANEL_LEGACY"))
                    : (source == ProducerToken::ResultProgress
                        ? (command.queued
                            ? "QUEUED_JOIN_NODE_RECEIPT"
                            : (ResultProgressFullParentCallRva == 0x98924u
                                ? "GOAL_FULL_CALL_98924"
                                : (ResultProgressFullParentCallRva == 0x992ACu
                                    ? "GOAL_FULL_CALL_992AC"
                                    : "GOAL_PROGRESS_INNER")))
                        : "OTHER_VISUAL_SOURCE"),
                Name(scope),StageTimeLiveTicket,StageExtensionEntrySerial,
                command.queued ? 1 : 0,
                reinterpret_cast<std::uintptr_t>(command.queueNode),
                command.queueEpoch,reinterpret_cast<std::uintptr_t>(self),
                reinterpret_cast<std::uintptr_t>(texture),rect ? 1 : 0,
                rect ? rect->left : 0,rect ? rect->top : 0,
                rect ? rect->right : 0,rect ? rect->bottom : 0,
                center ? 1 : 0,center ? center->x : 0.0f,
                center ? center->y : 0.0f,center ? center->z : 0.0f,
                pos ? 1 : 0,pos ? pos->x : 0.0f,
                pos ? pos->y : 0.0f,pos ? pos->z : 0.0f,
                static_cast<unsigned>(color));
        }
        // Stronger than the BB796 wrapper counter: this is an actual
        // native ID3DXSprite::Draw call. A valid original rival projector
        // without this row may enqueue ordinary SpriteNodes or use another
        // renderer; never infer a D3DX submission from the parent E8.
        const bool exactRivalNativeDraw = Settings::VREnabled &&
            Settings::VRTelemetry &&
            source == ProducerToken::RivalMarkerSprani;
        if (exactRivalNativeDraw)
        {
            static std::atomic<std::uint64_t> actualRivalD3dxDraws{0};
            const auto n = actualRivalD3dxDraws.fetch_add(
                1, std::memory_order_relaxed) + 1;
            if (n <= 8 || (n & (n - 1)) == 0)
                spdlog::info(
                    "VR RIVAL ACTUAL D3DX DRAW: hits={} scope={} queued={} projectedValid={} isGameSprite={} sameTrackedSprite={}",
                    n, Name(scope), command.queued ? 1 : 0,
                    CurrentProjectedMarker() &&
                        CurrentProjectedMarker()->valid ? 1 : 0,
                    self == *Module::exe_ptr<void*>(0x55B218) ? 1 : 0,
                    self == HudBatch.sprite ? 1 : 0);
        }
        // Prove the original 19 E8 parent stack at CPU Draw, before D3DX
        // defers its GPU submission. Never inherit a queued node identity.
        // An unowned original caller already passed the expensive stack
        // check above; reuse that exact proof rather than unwinding twice
        // per numeric glyph. Owned callers still require a fresh stack check.
        const bool provenDirectB9200 = Settings::VREnabled &&
            !command.queued && command.scope == RenderScope::ScreenHud &&
            source == ProducerToken::ResultTextB9200 &&
            (exactB9200Direct || OriginalB9200GoalStackActive());
        const auto submission = HudBatch.snapshot();
        const HRESULT hr = Draw_hk.stdcall<HRESULT>(
            self, texture, rect, center, pos, color);
        if(fullVisualD3dx)
        {
            LARGE_INTEGER qpc{};
            QueryPerformanceCounter(&qpc);
            const auto afterTrace=CapturePhysicalDrawCommand();
            spdlog::info(
                "VR TRACE D3DX DRAW FULL: phase=POST serial={} qpc={} hr=0x{:08X} "
                "sourceFamily={} preProducer={} postProducer={} preQueued={} postQueued={} "
                "preNode=0x{:X} postNode=0x{:X} preEpoch={} postEpoch={} "
                "batchActive={} batchDrawCount={} batchHomogeneous={} "
                "batchScope={} batchProducer={}",
                fullVisualDrawSerial,qpc.QuadPart,static_cast<unsigned>(hr),
                source == ProducerToken::StageExtensionTime
                    ? (command.queued
                        ? "QUEUED_JOIN_NODE_RECEIPT"
                        : (StageExtensionLiveNaviSource
                            ? "LIVE_NAVI" : "GOAL_RESULT_PANEL_LEGACY"))
                    : (source == ProducerToken::ResultProgress
                        ? (command.queued
                            ? "QUEUED_JOIN_NODE_RECEIPT"
                            : (ResultProgressFullParentCallRva == 0x98924u
                                ? "GOAL_FULL_CALL_98924"
                                : (ResultProgressFullParentCallRva == 0x992ACu
                                    ? "GOAL_FULL_CALL_992AC"
                                    : "GOAL_PROGRESS_INNER")))
                        : "OTHER_VISUAL_SOURCE"),
                Name(source),Name(afterTrace.producer),
                command.queued ? 1 : 0,afterTrace.queued ? 1 : 0,
                reinterpret_cast<std::uintptr_t>(command.queueNode),
                reinterpret_cast<std::uintptr_t>(afterTrace.queueNode),
                command.queueEpoch,afterTrace.queueEpoch,
                HudBatch.active ? 1 : 0,HudBatch.drawCount,
                HudBatch.homogeneous ? 1 : 0,
                Name(HudBatch.scope),Name(HudBatch.producer));
        }
        if (exactRivalNativeDraw)
        {
            static std::atomic<std::uint64_t> returns{0};
            const auto n = returns.fetch_add(
                1, std::memory_order_relaxed) + 1;
            if (n <= 8 || (n & (n - 1)) == 0)
                spdlog::info(
                    "VR RIVAL D3DX DRAW RETURN: hits={} hr=0x{:08X} batchActive={} pendingDraws={} homogeneous={} batchScope={} batchProducer={}",
                    n, static_cast<unsigned>(hr),
                    HudBatch.active ? 1 : 0, HudBatch.drawCount,
                    HudBatch.homogeneous ? 1 : 0,
                    Name(HudBatch.scope), Name(HudBatch.producer));
        }
        // D3DXSprite::Draw can call its own hooked Flush before returning.
        // If that native Flush completed successfully, the newly queued
        // Draw is the FIRST command of the next texture batch, not a failed
        // reentrant batch. The ledger checks the exact Flush mutation and
        // original scope, while changed/foreign callbacks remain fail closed.
        const auto afterNative = CapturePhysicalDrawCommand();
        const bool stageStillAdmitted =
            source != ProducerToken::StageExtensionTime || command.queued ||
            (StageTimeLiveTicket != 0 &&
             StageTimeLiveAdmission.mayPublish(
                 Settings::VREnabled, SpriteQueueDepth == 0,
                 CurrentQueueNodeEpoch()));
        const bool sameSourceAfterNative = stageStillAdmitted &&
            afterNative.scope == command.scope &&
            afterNative.producer == command.producer &&
            afterNative.queued == command.queued &&
            afterNative.queueNode == command.queueNode &&
            afterNative.queueEpoch == command.queueEpoch;
        if (self && self == submission.sprite &&
            !HudBatch.completeNativeDraw(
                submission, SUCCEEDED(hr), scope, source,
                sameSourceAfterNative, command.queued,
                command.queueNode, command.queueEpoch,
                provenDirectB9200,
                source == ProducerToken::StageExtensionTime && !command.queued
                    ? StageTimeLiveTicket : 0))
            return hr;
        if (FAILED(hr) || !self)
            return hr;

        // +TIME is a complete producer batch, not one GPU submission per
        // sprite. The first node/source entry splits the previous producer;
        // BeforeQueueNode and BeforeQueueEnd submit queued +TIME under its
        // exact ScreenHud owner. StageExtensionLeave submits direct numeric
        // glyphs before restoring that caller's owner. Do NOT flush every
        // D3DX Draw: it both defeats native D3DX texture batching and inserts
        // avoidable driver submissions during the stage transition.
        // A mixed/unknown batch remains on the game's normal End path.
        const bool exactStage = StageOwner(scope, source) && HudBatch.homogeneous;
        // A new D3DX Begin after SelectSpriteQueueNode resets the previous
        // stage boundary. Only the first successful, clean, exact-owner Draw
        // may re-arm the queue-exit GPU submission (never every Draw Flush).
        if (exactStage && CanArmD3DXQueueStageAfterDraw(
                QueueRenderActive(), HudBatch.active, self == HudBatch.sprite,
                HudBatch.drawCount, HudBatch.homogeneous, HudBatch.scope, HudBatch.producer,
                scope, source))
            HudBatch.boundaryReady = true;
        if (exactStage)
            return hr;

        // GOAL direct sources retain the proven eager/parent-exit behavior.
        // Queued exact GOAL sources are submitted once on owner transition
        // or queue end; uncertain/mixed buffers keep the old fallback.
        const bool queuedStageIsolated =
            QueueRenderActive() && HudBatch.boundaryReady;
        const bool directStageIsolated =
            !QueueRenderActive() && HudBatch.drawCount == 1u;
        const bool exactGoal = GoalOwner(scope, source) && HudBatch.homogeneous;
        // D3DX Begin may occur after SelectSpriteQueueNode and clear the
        // earlier queue boundary. The first clean GOAL Draw must rearm it
        // before the existing eager, source-owned GPU Flush. Without this,
        // the 0-99% progress and both GOAL glyph helpers can survive until
        // an unrelated End/batch with no original producer scope.
        if (exactGoal && CanArmD3DXQueueGoalAfterDraw(
                QueueRenderActive(), HudBatch.active, self == HudBatch.sprite,
                HudBatch.drawCount, HudBatch.homogeneous, HudBatch.scope, HudBatch.producer,
                scope, source))
            HudBatch.boundaryReady = true;
        // The queued original GOAL progress, both finish-time helpers and
        // three verified Sumo_Printf parents share the same exact GPU owner
        // until the NEXT queue node or queue end. Keep their D3DX Draw batch
        // intact: the two existing queue boundaries submit under the outgoing
        // owner before SelectSpriteQueueNode / EndSpriteQueueRender.
        // Direct GOAL continues using the proven per-Draw/parent-exit path;
        // mixed/unarmed batches retain the existing fail-closed fallback.
        if (CanDeferD3DXQueueGoalBatch(
                QueueRenderActive(), HudBatch.active,
                self == HudBatch.sprite, HudBatch.boundaryReady,
                HudBatch.drawCount, HudBatch.homogeneous, HudBatch.scope,
                HudBatch.producer, scope, source))
            return hr;
        if ((queuedStageIsolated || directStageIsolated ||
                (QueueRenderActive() && HudBatch.boundaryReady)) &&
            HudBatch.active && self == HudBatch.sprite &&
            exactGoal &&
            HudBatch.scope == scope && HudBatch.producer == source)
        {
            if (FlushTracked(self))
            {
                const auto n = GoalFlushes.fetch_add(
                    1, std::memory_order_relaxed) + 1;
                if ((n & (n - 1)) == 0)
                    spdlog::info(
                        "VR P0 GOAL D3DX batch: exact {} submission; flushes={} fallback={}",
                        queuedStageIsolated ? "queued" : "direct",
                        n, GoalFallbacks.load(std::memory_order_relaxed));
            }
            else
            {
                HudBatch.boundaryReady = false;
                GoalFallbacks.fetch_add(1, std::memory_order_relaxed);
            }
            return hr;
        }

        // Preserve HMD-verified R64 rank isolation unchanged in scope.
        if (!QueueRenderActive())
            return hr;
        const auto* marker = CurrentProjectedMarker();
        const auto queuedSource = CurrentQueueProducerToken();
        const bool projectedRank =
            CorroboratesProjectedWorldMarker(scope) && marker && marker->valid &&
            (queuedSource == ProducerToken::RankMarkerSprani ||
             queuedSource == ProducerToken::RankMarkerClipSprite);
        const bool dispRankHud =
            CorroboratesHud(scope) &&
            (queuedSource == ProducerToken::DispRankFirst ||
             queuedSource == ProducerToken::DispRankClipSprite);
        if (!projectedRank && !dispRankHud)
            return hr;

        void** vtable = *reinterpret_cast<void***>(self);
        if (!vtable || !vtable[10])
            return hr;
        using FlushFn = HRESULT(__stdcall*)(void*);
        const HRESULT flushHr = reinterpret_cast<FlushFn>(vtable[10])(self);
        const auto count = Flushes.fetch_add(
            1, std::memory_order_relaxed) + 1;
        if (FAILED(flushHr))
            Failures.fetch_add(1, std::memory_order_relaxed);
        if ((count & (count - 1)) == 0)
            spdlog::info(
                "VR R64 D3DX ISOLATE RESTORED: owner={} producer={} flushes={} failures={} markerValid={}",
                projectedRank ? "projected-rank" : "disprank-hud",
                Name(queuedSource), count,
                Failures.load(std::memory_order_relaxed),
                marker && marker->valid ? 1 : 0);
        return hr;
    }

    static DWORD WINAPI InstallThread(void*)
    {
        for (int attempt = 0; attempt < 7200; ++attempt)
        {
            void* sprite = *Module::exe_ptr<void*>(0x55B218);
            if (sprite)
            {
                void** vtable = *reinterpret_cast<void***>(sprite);
                if (vtable && vtable[8] && vtable[9] &&
                    vtable[10] && vtable[11] &&
                    vtable[12] && vtable[13])
                {
                    const auto disabled =
                        safetyhook::InlineHook::StartDisabled;
                    Begin_hk = safetyhook::create_inline(
                        vtable[8], reinterpret_cast<void*>(&BeginDest), disabled);
                    Draw_hk = safetyhook::create_inline(
                        vtable[9], reinterpret_cast<void*>(&DrawDest), disabled);
                    Flush_hk = safetyhook::create_inline(
                        vtable[10], reinterpret_cast<void*>(&FlushDest), disabled);
                    End_hk = safetyhook::create_inline(
                        vtable[11], reinterpret_cast<void*>(&EndDest), disabled);
                    LostDevice_hk = safetyhook::create_inline(
                        vtable[12], reinterpret_cast<void*>(&LostDeviceDest), disabled);
                    ResetDevice_hk = safetyhook::create_inline(
                        vtable[13], reinterpret_cast<void*>(&ResetDeviceDest), disabled);
                    if (Begin_hk && Draw_hk && Flush_hk && End_hk &&
                        LostDevice_hk && ResetDevice_hk &&
                        Begin_hk.enable().has_value() &&
                        Flush_hk.enable().has_value() &&
                        End_hk.enable().has_value() &&
                        Draw_hk.enable().has_value() &&
                        LostDevice_hk.enable().has_value() &&
                        ResetDevice_hk.enable().has_value())
                    {
                        spdlog::info(
                            "VR R64 D3DX: +TIME/GOAL batch ownership plus device-loss/reset invalidation and original rank isolate; unknown/mixed batches fail closed");
                        return 0;
                    }
                    // Tear down all trampolines on a partial hook install;
                    // lifecycle invalidation must never run in isolation.
                    ResetDevice_hk = {};
                    LostDevice_hk = {};
                    Draw_hk = {};
                    End_hk = {};
                    Flush_hk = {};
                    Begin_hk = {};
                }
            }
            Sleep(25);
        }
        spdlog::warn(
            "VR R64 D3DX: exact sprite batch/lifecycle hook set unavailable; original no-flush behavior retained");
        return 0;
    }

public:
    std::string_view description() override
    {
        return "VRProjectedD3DXSpriteIsolationR64";
    }
    bool validate() override
    {
        return Settings::VREnabled.get();
    }
    bool apply() override
    {
        HANDLE thread = CreateThread(
            nullptr, 0, InstallThread, nullptr, 0, nullptr);
        if (!thread)
            return false;
        CloseHandle(thread);
        return true;
    }
    static VRProjectedD3DXSpriteIsolationR64 instance;
};
VRProjectedD3DXSpriteIsolationR64
    VRProjectedD3DXSpriteIsolationR64::instance;

static void FlushD3DXBeforeDirectStageSource() noexcept
{
    VRProjectedD3DXSpriteIsolationR64::BeforeDirectStageSource();
}

static void FlushD3DXAtDirectStageSourceExit() noexcept
{
    VRProjectedD3DXSpriteIsolationR64::AfterDirectStageSource();
}

static void RevokeD3DXDirectStageTicket(std::uint64_t ticket) noexcept
{
    VRProjectedD3DXSpriteIsolationR64::RevokeDirectStageTicket(ticket);
}

static void FlushD3DXBeforeDirectGoalSource() noexcept
{
    VRProjectedD3DXSpriteIsolationR64::BeforeDirectGoalSource();
}

static void FlushD3DXAtDirectGoalSourceExit() noexcept
{
    VRProjectedD3DXSpriteIsolationR64::AfterDirectGoalSource();
}

// VR semantic bridge for the game's canonical queued 2D renderer.
// Canonical replacement EXE SHA256:
// 68ceb386829066f8455b9d027320af962584321f3e2e8a79c72841495a6134c3
// Static reverse analysis proves:
//   RVA 0x2D734 = queue-entry context only; DO NOT hook this address,
//   RVA 0x2D762 = per-node iteration with EDI = SpriteNode*,
//   RVA 0x2DCB4 = common epilogue.
// Runtime crash signatures at EXE+0x2D738 and EXE+0x2D73E proved that a
// SafetyHookMid at 0x2D734 can resume inside the relocated prologue.
// Queue scope therefore starts lazily at the first real node (0x2D762).
// This is deliberately semantic, not a draw-state heuristic. The queue hook
// selects an explicit tag when present. Untagged nodes use SCREEN_OVERLAY_2D:
    // asymmetric-FOV alignment only, never finite HUD-plane/world-lock. Exact
    // producer/call-site evidence may register SCREEN_HUD or WORLD_BILLBOARD.
class VRHudQueueSemanticBridge : public Hook
{
	inline static SafetyHookMid QueueNode_hk{};
	inline static SafetyHookMid QueueEnd_hk{};

	static void QueueNode(SafetyHookContext& ctx)
	{
        const void* node = reinterpret_cast<const void*>(ctx.edi);
        VRProjectedD3DXSpriteIsolationR64::BeforeQueueNode(node);
		OutRunVR::GameSemantic::SelectSpriteQueueNode(node);
        // 2026-10-29: the historical 0x989xx StageExtension group is a
        // GOAL result panel, not proof of the live checkpoint +TIME popup.
        // Record unique unowned GAME and GOAL/TIMEUP/RESULT nodes without
        // changing ownership; this is telemetry only.
        if (Settings::VREnabled && Settings::VRTelemetry && node &&
            Game::current_mode &&
            (*Game::current_mode == GameState::STATE_GAME ||
             GoalResultPresentationState()) &&
            OutRunVR::GameSemantic::CurrentQueueProducerToken() ==
                OutRunVR::GameSemantic::ProducerToken::None)
        {
            const auto* live = reinterpret_cast<const SpriteNode*>(node);
            const auto rawAnimationFlags =
                live->kind_C != 0
                ? *reinterpret_cast<const std::uint32_t*>(
                    reinterpret_cast<const std::uint8_t*>(live) + 0x60)
                : 0u;
            std::uint32_t xst = 0;
            std::uintptr_t texture = 0;
            if (live->kind_C == 0)
                xst = static_cast<std::uint32_t>(live->args_10.xstnum_0);
            else if (live->kind_C == 1)
            {
                xst = static_cast<std::uint32_t>(live->args2_58.xstnum_0);
                texture = reinterpret_cast<std::uintptr_t>(
                    live->args2_58.d3dtexture_ptr_C);
            }
            std::uint64_t signature = 1469598103934665603ull;
            const std::uint64_t fields[] {
                static_cast<std::uint64_t>(*Game::current_mode),
                static_cast<std::uint64_t>(live->kind_C),
                static_cast<std::uint64_t>(xst),
                static_cast<std::uint64_t>(rawAnimationFlags),
                static_cast<std::uint64_t>(texture)
            };
            for (const auto value : fields)
            {
                signature ^= value;
                signature *= 1099511628211ull;
            }
            static thread_local std::array<std::uint64_t, 192>
                unownedSignatures{};
            static thread_local unsigned unownedSignatureCount = 0;
            bool seen = false;
            for (unsigned i = 0; i < unownedSignatureCount; ++i)
                seen = seen || unownedSignatures[i] == signature;
            if (!seen && unownedSignatureCount < unownedSignatures.size())
            {
                unownedSignatures[unownedSignatureCount++] = signature;
                spdlog::info(
                    "VR TRACE UNOWNED QUEUE SIGNATURE: state={} mode={} "
                    "node=0x{:X} kind={} xst=0x{:X} texture=0x{:X} "
                    "animFlags=0x{:08X} queueEpoch={} scope={} signature=0x{:016X}",
                    static_cast<int>(*Game::current_mode),
                    Game::game_mode ? *Game::game_mode : -1,
                    reinterpret_cast<std::uintptr_t>(node),
                    live->kind_C, xst, texture, rawAnimationFlags,
                    OutRunVR::GameSemantic::CurrentQueueNodeEpoch(),
                    OutRunVR::GameSemantic::Name(
                        OutRunVR::GameSemantic::EffectiveScope()),
                    static_cast<unsigned long long>(signature));
            }
        }
        // The original 0x42D710 selects the live SpriteNode before
        // dispatching one of four physical paths. For the exact rival
        // tag only, capture its native kind_C (0 D3DX/UP; !=0 animation).
        // Unlike speculative post-source tail dereferences, ctx.edi is
        // the original game's CURRENT queue-consumer node.
        if (Settings::VREnabled && Settings::VRTelemetry && node &&
            OutRunVR::GameSemantic::CurrentQueueProducerToken() ==
                OutRunVR::GameSemantic::ProducerToken::RivalMarkerSprani)
        {
            OutRunVR::GameSemantic::NoteProjectedMarkerProbe(
                OutRunVR::GameSemantic::ProducerToken::RivalMarkerSprani,
                OutRunVR::GameSemantic::ProjectedMarkerProbeStage::NativeSprite,
                OutRunVR::GameSemantic::CurrentProjectedMarker() != nullptr);
            static thread_local std::uint64_t rivalSelections = 0;
            const auto n = ++rivalSelections;
            if (n <= 8 || (n & (n - 1)) == 0)
            {
                const auto* live = reinterpret_cast<const SpriteNode*>(node);
                const auto rawAnimationFlags =
                    live->kind_C != 0
                    ? *reinterpret_cast<const std::uint32_t*>(
                        reinterpret_cast<const std::uint8_t*>(live) + 0x60)
                    : 0u;
                spdlog::info(
                    "VR RIVAL NATIVE QUEUE CONSUMER: hits={} node={} kind={} class={} animFlags=0x{:08X} masked={} stateSave={} alternateState={} projected={} epoch={}",
                    n, node, live->kind_C,
                    live->kind_C == 0 ? "SPRITE_D3DX_OR_UP" :
                        ((rawAnimationFlags & 0x40000u) ? "ANIMATION_MASKED_42A800" :
                                                        "ANIMATION_QUAD_42A3A0"),
                    rawAnimationFlags,
                    (rawAnimationFlags & 0x40000u) ? 1 : 0,
                    (rawAnimationFlags & 0x100000u) ? 1 : 0,
                    (rawAnimationFlags & 0x200000u) ? 1 : 0,
                    OutRunVR::GameSemantic::CurrentProjectedMarker() ? 1 : 0,
                    OutRunVR::GameSemantic::CurrentQueueNodeEpoch());
            }
        }
	}

	static void QueueEnd(SafetyHookContext&)
	{
        VRProjectedD3DXSpriteIsolationR64::BeforeQueueEnd();
		OutRunVR::GameSemantic::EndSpriteQueueRender();
	}

public:
	std::string_view description() override
	{
		return "VRHudQueueSemanticBridge";
	}

	bool validate() override
	{
		return Settings::VREnabled.get();
	}

	bool apply() override
	{
		QueueNode_hk = safetyhook::create_mid(
			Module::exe_ptr(0x2D762), QueueNode);
		QueueEnd_hk = safetyhook::create_mid(
			Module::exe_ptr(0x2DCB4), QueueEnd);

		const bool ok = QueueNode_hk && QueueEnd_hk;
		if (!ok)
		{
			// The semantic bridge is all-or-nothing. Never leave a partial
			// queue hook alive after a failed install.
			QueueNode_hk = {};
			QueueEnd_hk = {};
		}
		if (ok)
		{
			spdlog::info(
				"VR HUD SEMANTIC R50: sprite queue node 0x2D762 selects explicit tags; untagged nodes use SCREEN_OVERLAY_2D FOV-only alignment; unsafe 0x2D734 entry hook is forbidden; original-mod tagged rival nodes remain WORLD_BILLBOARD");
		}
		else
		{
			spdlog::error(
				"VR HUD SEMANTIC: failed to install canonical sprite-queue ownership hooks; semantic HUD promotion disabled");
		}
		return ok;
	}

	static VRHudQueueSemanticBridge instance;
};
VRHudQueueSemanticBridge VRHudQueueSemanticBridge::instance;