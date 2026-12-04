#!/usr/bin/env python3
from pathlib import Path
import re
import json
from verify_vr_hud_exact_callsite_contract import check as verify_hud_callsite_contract
from verify_vr_hud_dds_loader import verify as verify_dds_loader_contract
from verify_vr_texture_scene_contract import verify as verify_scene_texture_contract
from verify_vr_texture_cache_lifetime import verify as verify_texture_cache_lifetime

ROOT = Path(__file__).resolve().parents[1]

def read(path):
    return (ROOT / path).read_text(encoding='utf-8')

def require(token, source, meaning):
    if token not in source:
        raise SystemExit(f'P0 visual composition drift: {meaning}: missing {token!r}')

def function_body(source, marker):
    start = source.find(marker)
    if start < 0:
        raise SystemExit(f'P0 visual composition drift: missing function {marker!r}')
    brace = source.find('{', start)
    # A forward declaration is not the function body. Skip it rather than
    # accidentally examining the next unrelated helper's braces.
    while brace >= 0 and 0 <= source.find(';', start, brace) < brace:
        start = source.find(marker, start + len(marker))
        if start < 0:
            raise SystemExit(f'P0 visual composition drift: no definition for {marker!r}')
        brace = source.find('{', start)
    if brace < 0:
        raise SystemExit(f'P0 visual composition drift: missing body for {marker!r}')
    depth = 0
    for i in range(brace, len(source)):
        if source[i] == '{':
            depth += 1
        elif source[i] == '}':
            depth -= 1
            if depth == 0:
                return source[brace + 1:i]
    raise SystemExit(f'P0 visual composition drift: unterminated body for {marker!r}')

def require_order(source, meaning, *tokens):
    positions = [source.find(token) for token in tokens]
    if min(positions) < 0 or positions != sorted(positions):
        raise SystemExit(
            f'P0 visual composition drift: {meaning}: ordering {tokens} -> {positions}'
        )

ui = read('src/hooks_uiscaling.cpp')
framerate = read('src/hooks_framerate.cpp')
textures = read('src/hooks_textures.cpp')
bugfixes = read('src/hooks_bugfixes.cpp')
verify_dds_loader_contract(textures)
verify_scene_texture_contract(textures)
verify_texture_cache_lifetime(textures)
hud = read('src/vr/hud_semantics.hpp')
sem = read('src/vr/game/render_semantics.hpp')
projected_lens = read('src/vr/game/projected_lens_inline_source.hpp')
r30 = read('src/vr/d3d9/stereo_renderer_r30_r26_safe.cpp')
r7 = read('src/vr/d3d9/stereo_renderer_r7.inc')
r26 = read('src/vr/d3d9/stereo_renderer_r26.cpp')
r29 = read('src/vr/d3d9/stereo_renderer_r29.cpp')
graphics = read('src/hooks_graphics.cpp')
overlay = read('src/overlay/hooks_overlay.cpp')
game_addrs = read('src/game_addrs.hpp')
renderer = read('src/vr/game/outrun_renderer.cpp')
r14 = read('src/vr/d3d9/ex_device_upgrade_r14.cpp')
runner = read('tools/Run-OutRunVRTest.ps1')
pcfast = read('tools/Build-OutRunPCFast.ps1')
binary_contract = read('docs/VR_BINARY_CONTRACT.json')
verify_hud_callsite_contract(ui, json.loads(binary_contract))
hud_inspector_workflow = read('.github/workflows/outrun-exe-hud-inspector.yml')
dx9ex_active_workflow = read('.github/workflows/vr-dx9ex-active.yml')

# P0 exact-SHA validation graph: every source/contract input consumed by this
# verifier must also schedule the HUD Inspector on push/PR, and the Inspector
# must run this verifier itself. CI wiring changes are in turn watched by the
# canonical DX9Ex Active gate so a green visual contract cannot hide behind a
# workflow path-filter gap.
for path in (
    'src/hooks_uiscaling.cpp',
    'src/hooks_framerate.cpp',
    'tools/verify_vr_sumo_replay_semantics.py',
    'src/hooks_textures.cpp',
    'src/hooks_bugfixes.cpp',
    'src/vr/hud_semantics.hpp',
    'src/vr/game/render_semantics.hpp',
    'src/vr/game/projected_lens_inline_source.hpp',
    'src/vr/d3d9/stereo_renderer_r26.cpp',
    'src/vr/d3d9/stereo_renderer_r29.cpp',
    'src/vr/d3d9/stereo_renderer_r30_r26_safe.cpp',
    'src/vr/d3d9/stereo_renderer_r7.inc',
    'src/hooks_graphics.cpp',
    'src/overlay/hooks_overlay.cpp',
    'src/game_addrs.hpp',
    'src/vr/game/outrun_renderer.cpp',
    'src/vr/d3d9/ex_device_upgrade_r14.cpp',
    'tools/Run-OutRunVRTest.ps1',
    'tools/Build-OutRunPCFast.ps1',
    'docs/VR_BINARY_CONTRACT.json',
    'tools/analyze_outrun_exe.py',
    'tools/verify_vr_visual_composition_p0.py',
    'tools/verify_vr_hud_exact_callsite_contract.py',
    'tools/verify_vr_projected_marker_anchor.py',
):
    if hud_inspector_workflow.count(path) < 2:
        raise SystemExit(
            f'P0 visual composition drift: HUD Inspector must watch {path!r} on push and PR'
        )
require("'tools/verify_vr_projected_marker_anchor.py'",
        dx9ex_active_workflow, 'DX9Ex Active watches projected marker verifier')
require('python tools/verify_vr_sumo_replay_semantics.py',
        hud_inspector_workflow,
        'HUD Inspector executes bounded Sumo no-tick mask replay contract')
require('src/hooks_framerate.cpp', hud_inspector_workflow,
        'HUD Inspector watches Sumo mask replay material')
require('python tools/verify_vr_visual_composition_p0.py',
        hud_inspector_workflow, 'HUD Inspector executes the P0 contract')
require("'.github/workflows/outrun-exe-hud-inspector.yml'",
        dx9ex_active_workflow, 'DX9Ex Active watches HUD Inspector CI wiring')

# R59 actual-user ordinal 4th+ rank experiment proved helper scopes can
# replace a correctly tagged queue-node world marker at draw time. The direct
# node owner, not a temporary helper or producer token, must win for exactly
# ScreenHud, WorldBillboard, ProjectedWorldMarker2D. Unknown sprites remain
# generic and F11 remains externally scoped.
def check_exact_queue_owner(source):
    effective = function_body(source, 'inline RenderScope EffectiveScope() noexcept')
    for marker in (
        'ExternalOverlaySemanticDepth != 0',
        'CurrentQueueExactScope == RenderScope::ScreenHud',
        'CurrentQueueExactScope == RenderScope::WorldBillboard',
        'CurrentQueueExactScope == RenderScope::ProjectedWorldMarker2D',
        'return CurrentQueueExactScope;',
        'return CurrentScope;',
    ):
        require(marker, effective, 'exact SpriteNode priority over transient helper scope')
    consume = function_body(source, 'inline RenderScope ConsumeSpriteNodeScope(')
    require('*exactTag = false;', consume, 'untagged node cannot inherit prior exact ownership')
    require('*exactTag = true;', consume, 'only an actual matched node grants exact ownership')
    select = function_body(source, 'inline void SelectSpriteQueueNode(')
    require('CurrentQueueExactScope = RenderScope::None;', select,
            'new queue node must clear stale exact ownership')
    require('&CurrentSpriteQueueProducer, &exactTag', select, 'matched node handoff')
    require('if (exactTag &&', select, 'explicit tag is required for exact owner')
    require('CurrentQueueExactScope = CurrentScope;', select, 'exact owner published for draw')
    end = function_body(source, 'inline void EndSpriteQueueRender() noexcept')
    require('CurrentQueueExactScope = RenderScope::None;', end,
            'queue end must clear exact owner')
    draw = function_body(source, 'inline RenderScope ConsumeForDraw() noexcept')
    require('return EffectiveScope();', draw,
            'D3D draw must not regress to helper-overridden CurrentScope')

check_exact_queue_owner(sem)
for label, mutated in (
    ('transient helper steals exact tag',
     sem.replace('return CurrentQueueExactScope;', 'return CurrentScope;', 1)),
    ('unmatched queue node accepted as exact',
     sem.replace('*exactTag = true;', '/* invalid tag accepted */', 1)),
    ('queue node exact owner never published',
     sem.replace('CurrentQueueExactScope = CurrentScope;',
                 'CurrentQueueExactScope = RenderScope::None;', 1)),
):
    try:
        check_exact_queue_owner(mutated)
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 exact queue owner mutation survived: ' + label)
def verify_r29_exact_draw_scope(r29_source, semantic_source):
    # R29 now samples the canonical GPU command identity once instead of
    # re-reading EffectiveScope + producer + queue depth individually.
    # The immutable snapshot MUST still derive from the exact queue owner.
    capture = function_body(
        semantic_source, 'inline PhysicalDrawCommand CapturePhysicalDrawCommand() noexcept')
    for token in ('EffectiveScope()', 'CurrentRenderProducerToken()',
                  'CurrentQueueNode()', 'CurrentQueueNodeEpoch()',
                  'QueueRenderActive()', 'CurrentLensCentreCallEpoch',
                  'ExactLensCentreDrawOwnsSemantic()'):
        require(token, capture, 'R29 immutable draw snapshot exact queued provenance')
    require('OutRunVR::GameSemantic::CapturePhysicalDrawCommand()', r29_source,
            'R29 must sample canonical physical Draw')
    require('const auto semanticScope = drawCommand.scope;', r29_source,
            'R29 must use captured exact queue scope')
    require('drawCommand.IsDirectCarBaseShadow()', r29_source,
            'player car shadow must remain original nonqueued world draw')

for name, source in (('R26 early world-rebind', r26),
                     ('R30 HUD/XYZRHW draw', r30)):
    require('OutRunVR::GameSemantic::EffectiveScope()', source,
            name + ' must use exact queued scope')
verify_r29_exact_draw_scope(r29, sem)
for label, altered_r29, altered_sem in (
    ('R29 reads generic scope', r29.replace(
        'const auto semanticScope = drawCommand.scope;',
        'const auto semanticScope = RenderScope::ScreenHud;', 1), sem),
    ('R29 bypasses physical draw snapshot', r29.replace(
        'OutRunVR::GameSemantic::CapturePhysicalDrawCommand()',
        'OutRunVR::GameSemantic::PhysicalDrawCommand{}', 1), sem),
    ('R29 confuses direct vs queued shadow', r29.replace(
        'drawCommand.IsDirectCarBaseShadow()', 'true', 1), sem),
    ('capture overwrites original scope', r29, sem.replace(
        'return { EffectiveScope(), producer,',
        'return { RenderScope::ScreenHud, producer,', 1)),
):
    if altered_r29 == r29 and altered_sem == sem:
        raise SystemExit('P0 R29 exact scope mutation target missing: ' + label)
    try:
        verify_r29_exact_draw_scope(altered_r29, altered_sem)
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 R29 exact scope mutation escaped: ' + label)

# The two E8-sourced GOAL time helpers share a ScreenHud render policy
# but must be distinguishable in source->queue->c64->draw telemetry. The
# driver's original E8 edges target two different no-arg originals.
def verify_goal_helper_source_variants(ui_source, sem_source, r30_source):
    goal = function_body(ui_source, 'static void GoalTime_TagHelper(')
    for token in ('helperRva == 0xBE020', 'helperRva == 0xBE150',
                  'ProducerToken::GoalTime020',
                  'ProducerToken::GoalTime150',
                  'ProducerToken::GoalTimeHelper'):
        require(token, goal, 'GOAL helper A/B provenance')
    for variant in ('GoalTime020', 'GoalTime150'):
        require('        ' + variant + ',', sem_source,
                'GOAL helper token enum missing')
        require('case ProducerToken::' + variant + ':', sem_source,
                'GOAL helper token diagnostics missing')
    if 'ProducerToken::GoalTime150);' in r30_source and (
            'constexpr unsigned last' not in r30_source):
        raise SystemExit('GOAL source range logger missing')
    require('ProducerToken::GoalTime150', r30_source,
            'GOAL second helper excluded from bounded GPU sink log')

verify_goal_helper_source_variants(ui, sem, r30)
for name, corrupt in (
    # Mutate the actual GOAL helper's ternary, not a preceding exact
    # producer whitelist. The latter may legitimately name both tokens.
    ('BEA5A helper source lost', ui.replace(
        '? OutRunVR::GameSemantic::ProducerToken::GoalTime020\n            :',
        '? OutRunVR::GameSemantic::ProducerToken::GoalTimeHelper\n            :', 1)),
    ('BEA5F wrongly aliased to first helper', ui.replace(
        '? OutRunVR::GameSemantic::ProducerToken::GoalTime150\n                :',
        '? OutRunVR::GameSemantic::ProducerToken::GoalTime020\n                :', 1)),
):
    if corrupt == ui:
        raise SystemExit('GOAL source fault not injected: ' + name)
    try:
        verify_goal_helper_source_variants(corrupt, sem, r30)
    except SystemExit:
        pass
    else:
        raise SystemExit('GOAL source alias regression escaped: ' + name)

# GOAL can reach an outer D3D9 draw with an exact producer yet fail
# R23 baseline/eye-stereo admission before ALL shader/fixedfn candidate
# loggers. Attribute source and admission flags at the four *outer* hooks.
def verify_goal_pre_candidate_gate(source):
    helper = function_body(
        source, 'void R30TracePreRestartHudEligibility(')
    for key in (
        'Settings::VRTelemetry', 'QueueRenderActive()',
        'GameState::STATE_GOAL', 'GameState::STATE_TIMEUP',
        'GameState::STATE_LINK_TIMEUP',
        'CurrentQueueProducerToken()', 'R9StereoSeeded',
        'RuntimeEligibility::MayInjectStereo()', 'GameplayActive()',
        'HostRenderEligible()',
        'FrameStereoIncomplete', 'TargetIsBackBuffer()',
        'R9DeferredDepth', 'AnyAuxRenderTargetActive()',
        'VR P0 GOAL EARLY_GATE', 'R30GoalTraceEarlyMask[index].fetch_or(',
    ):
        require(key, helper, 'GOAL early admission source proof')
    if ('SetRenderState(' in helper or
            'RegisterSpriteNodeScope(' in helper or
            'StereoWanted() ?' in helper):
        raise SystemExit('GOAL early-gate telemetry has side effects')
    for fn, method in (
        ('HRESULT __stdcall DrawPrimitiveDestR30(', '0u'),
        ('HRESULT __stdcall DrawIndexedPrimitiveDestR30(', '1u'),
        ('HRESULT __stdcall DrawPrimitiveUPDestR30(', '2u'),
        ('HRESULT __stdcall DrawIndexedPrimitiveUPDestR30(', '3u'),
    ):
        b = function_body(source, fn)
        require_order(b, 'GOAL early gate before render route ' + method,
                      'ScopedRenderSemantic drawSemantic(',
                      'R30TracePreRestartHudEligibility(device, ' + method + ')',
                      'R30BeforeScreenDrawForSkyGlow(')

verify_goal_pre_candidate_gate(r30)
for fn, corrupt in (
    ('missing primitive pre-candidate',
     r30.replace('R30TracePreRestartHudEligibility(device, 0u);', '', 1)),
    ('missing indexed primitive pre-candidate',
     r30.replace('R30TracePreRestartHudEligibility(device, 1u);', '', 1)),
    ('missing primitive UP pre-candidate',
     r30.replace('R30TracePreRestartHudEligibility(device, 2u);', '', 1)),
    ('missing indexed UP pre-candidate',
     r30.replace('R30TracePreRestartHudEligibility(device, 3u);', '', 1)),
):
    if corrupt == r30:
        raise SystemExit('failed to mutate early GOAL source trace: ' + fn)
    try:
        verify_goal_pre_candidate_gate(corrupt)
    except SystemExit:
        pass
    else:
        raise SystemExit('GOAL pre-candidate source disappeared unguarded: ' + fn)

# R64 used live original-or-injected c64 as a late fallback. Current R51
# must never restore that unsafe behaviour even when a GOAL/6th glyph misses
# its original WVP; emit bounded per-parent missing/recovered evidence instead.
def verify_goal_c64_fallback_evidence(source):
    fn = function_body(source,
                       'void R30TraceGoalOriginalC64Status(')
    for token in (
        'Settings::VRTelemetry',
        'QueueRenderActive()',
        'CurrentQueueProducerToken()',
        'GameState::STATE_GOAL',
        'GameState::STATE_TIMEUP',
        'GameState::STATE_LINK_TIMEUP',
        'fetch_or(',
        'MISSING_FALLBACK_TO_R29',
        'RECOVERED',
        'VR P0 GOAL RAW_C64_OWNER',
    ):
        require(token, fn, 'exact GOAL shader c64 failure telemetry')
    shader = function_body(source, 'bool R30BuildScreenSpaceEyeConstants(')
    require('R30TraceGoalOriginalC64Status(false);', shader,
            'missing GOAL c64 must be attributed before fail-closed')
    require('R30TraceGoalOriginalC64Status(true);', shader,
            'recovered GOAL c64 must be recorded per original producer')
    # Both perspective and orthographic shader HUD owners must attribute
    # independent fail-closed / recovered source events. A negative mutation
    # deleting only one branch must not be masked by the other branch.
    if (shader.count('R30TraceGoalOriginalC64Status(false);') != 2 or
            shader.count('R30TraceGoalOriginalC64Status(true);') != 2):
        raise SystemExit('GOAL c64 evidence must cover both HUD shader forms')
    c64_miss_branch = shader[shader.index(
        '++R30ExactHudRawWvpMiss;'):]
    require_order(c64_miss_branch,
                  'GOAL c64 fail-closed and source fingerprint',
                  '++R30ExactHudRawWvpMiss;',
                  'R30TraceGoalOriginalC64Status(false);',
                  'return false;')
    if ('SetVertexShaderConstantF(' in fn or
            'GetVertexShaderConstantF(' in fn):
        raise SystemExit('GOAL c64 evidence mutated live GPU constants')

verify_goal_c64_fallback_evidence(r30)
for name, corrupt in (
    ('missing fail-closed source attribution',
     r30.replace('R30TraceGoalOriginalC64Status(false);', '', 1)),
    ('missing original WVP recovery attribution',
     r30.replace('R30TraceGoalOriginalC64Status(true);', '', 1)),
):
    if corrupt == r30:
        raise SystemExit('failed GOAL original-c64 injection: ' + name)
    try:
        verify_goal_c64_fallback_evidence(corrupt)
    except SystemExit:
        pass
    else:
        raise SystemExit('GOAL original-c64 defect escaped: ' + name)

# Exactly one presentation policy must authorize both game SBS generation
# and host projection. R45 narrowed the host Theater states, but the old R9
# Game::is_in_game() still accepts TRYAGAIN/OUTRUNMILES; without the early
# common predicate the Theater quad can display a raw SBS result image.
def verify_result_theater_guard(source):
    body = function_body(source, 'bool GameplayActive()')
    require_order(
        body, 'host and game result/theater stereo eligibility parity',
        'if (!Game::is_vr_gameplay_presentation())',
        'if (Game::is_in_game())',
        'switch (*Game::current_mode)')
    require('case GameState::STATE_WARP:', body,
            'retain original WARP gameplay stereo')
    require('case GameState::STATE_RESTART:', body,
            'retain original RESTART gameplay stereo')
    # The host already chooses projection during these last-frame states.
    # Old R7 failed to produce stereo because Game::is_in_game() excluded
    # GIVEUP/LINK_TIMEUP; GOAL/TIMEUP are in the earlier broad predicate.
    for transition in ('STATE_GIVEUP', 'STATE_LINK_TIMEUP'):
        require('case GameState::' + transition + ':', body,
                'host expects gameplay but source never produces SBS: ' +
                transition)
    for theater in ('STATE_TRYAGAIN', 'STATE_OUTRUNMILES'):
        if 'case GameState::' + theater + ':' in body:
            raise SystemExit('mono restart incorrectly produces stereo: ' +
                             theater)
    require('game_start_progress_code == 65', game_addrs,
            'START must retain original progress-65 gate')
    require('case STATE_GOAL:', game_addrs,
            'GOAL remains host gameplay')
    require('case STATE_TIMEUP:', game_addrs,
            'TIMEUP remains host gameplay')
    require('case STATE_LINK_TIMEUP:', game_addrs,
            'LINK_TIMEUP remains host gameplay')
    predicate = function_body(
        game_addrs, 'inline bool is_vr_gameplay_presentation() noexcept')
    for theater in ('STATE_TRYAGAIN', 'STATE_OUTRUNMILES'):
        if theater in predicate:
            raise SystemExit('result Theater state promoted to host gameplay: ' +
                             theater)

verify_result_theater_guard(r7)
for label, corrupt in (
    ('theater gate removed', r7.replace(
        'if (!Game::is_vr_gameplay_presentation())',
        'if (false)', 1)),
    ('theater gate moved after broad in_game',
     r7.replace(
         'if (!Game::is_vr_gameplay_presentation())\n\t\t\t\treturn false;\n\t\t\tif (Game::is_in_game())',
         'if (Game::is_in_game())\n\t\t\t\treturn true;\n\t\t\tif (!Game::is_vr_gameplay_presentation())', 1)),
    ('GOAL preceding LINK_TIMEUP producer never becomes stereo',
     r7.replace('case GameState::STATE_LINK_TIMEUP:', '', 1)),
    ('GIVEUP producer never becomes stereo',
     r7.replace('case GameState::STATE_GIVEUP:', '', 1)),
    ('restart Theater accidentally classified true stereo',
     r7.replace('case GameState::STATE_LINK_TIMEUP:',
                'case GameState::STATE_LINK_TIMEUP:\n\t\t\tcase GameState::STATE_TRYAGAIN:', 1)),
):
    if corrupt == r7:
        raise SystemExit('Theater SBS mutation did not modify source: ' +
                         label)
    try:
        verify_result_theater_guard(corrupt)
    except SystemExit:
        pass
    else:
        raise SystemExit('Theater SBS regression mutation escaped: ' + label)

# The user's doubled timer occurs in GOAL/TIMEUP *before* the mono restart
# screen. White/translucent material is not proof of a normal shader HUD.
# Require bounded, read-only evidence from shader/c64, XYZRHW and R62 FVF142.
def verify_pre_restart_hud_routes(source):
    reporter = function_body(
        source, 'void R30TracePreRestartHudDrawForm(')
    for token in (
        'Settings::VRTelemetry',
        'Game::current_mode',
        'GameState::STATE_GOAL',
        'GameState::STATE_TIMEUP',
        'GameState::STATE_LINK_TIMEUP',
        'QueueRenderActive()',
        'CurrentQueueProducerToken()',
        'fetch_or(',
        'D3DRS_ALPHABLENDENABLE',
        'D3DRS_SRCBLEND',
        'D3DRS_DESTBLEND',
        'SHADER_C64_CANDIDATE',
        'XYZRHW_CANDIDATE',
        'D3DX_XYZ_FVF142_CANDIDATE',
        'VR P0 PRE_RESTART_HUD_FORM',
    ):
        require(token, reporter, 'pre-restart time HUD route evidence')
    for function_name, route in (
        ('R30ScreenSpaceKind R30ClassifyScreenSpacePass(', '0u'),
        ('bool R30ConfigureXyzrhwWorldEffect(', '1u'),
        ('HRESULT R62TryFixedFunctionSpriteStereo(', '2u'),
    ):
        # R30ConfigureXyzrhwWorldEffect is forward-declared before
        # R30PrepareXyzrhwState; the first `{...` after that prototype
        # belongs to another function. Select its actual definition so
        # every existing 0/1/2 route trace remains independently checked.
        source_for_route = source
        if route == '1u':
            assert source.count(function_name) == 2, 'expected prototype and definition'
            source_for_route = source[source.rfind(function_name):]
        body = function_body(source_for_route, function_name)
        require('R30TracePreRestartHudDrawForm(device, ' + route + ')',
                body, 'pre-restart HUD three-draw-route provenance')
    # A trace cannot change ScreenHud classification or the user's GPU
    # blending state. Read alpha without ever calling SetRenderState here.
    if 'SetRenderState(' in reporter or 'RegisterSpriteNodeScope(' in reporter:
        raise SystemExit('pre-restart HUD diagnosis changes game pixels')

verify_pre_restart_hud_routes(r30)
for name, corrupt in (
    ('no shader c64 trace', r30.replace(
        'R30TracePreRestartHudDrawForm(device, 0u);', '', 1)),
    ('no XYZRHW trace', r30.replace(
        'R30TracePreRestartHudDrawForm(device, 1u);', '', 1)),
    ('no R62 fixedfn trace', r30.replace(
        'R30TracePreRestartHudDrawForm(device, 2u);', '', 1)),
):
    if corrupt == r30:
        raise SystemExit('pre-restart injection missing: ' + name)
    try:
        verify_pre_restart_hud_routes(corrupt)
    except SystemExit:
        pass
    else:
        raise SystemExit('pre-restart route loss undetected: ' + name)

# HUD night: per-process one-shot GOAL bitmasks never traced a second
# race-end in the same EXE. Require new-state-only rearming, including early
# gate (before R30SafeStereoBase) and three render forms.
def verify_goal_night_trace_epoch(source):
    rearm = function_body(source, 'void R30RearmGoalTraceOnStateChange(')
    form = function_body(source, 'void R30TracePreRestartHudDrawForm(')
    early = function_body(source, 'void R30TracePreRestartHudEligibility(')
    for marker in ('R30GoalTraceObservedState.exchange(',
                   'state != static_cast<int>(GameState::STATE_GOAL)',
                   'state != static_cast<int>(GameState::STATE_TIMEUP)',
                   'state != static_cast<int>(GameState::STATE_LINK_TIMEUP)',
                   'if (old == state ||',
                   'R30GoalTraceFormMask',
                   'R30GoalTraceEarlyMask',
                   'slot.store(0u, std::memory_order_relaxed);'):
        require(marker, rearm if marker not in ('R30GoalTraceFormMask', 'R30GoalTraceEarlyMask') else source,
                'per GOAL state-transition diagnostic reset')
    for body in (form, early):
        require('R30RearmGoalTraceOnStateChange();', body,
                'all GOAL diagnostic paths must see fresh race-end state')
    require('R30GoalTraceFormMask[slot].fetch_or(', form,
            'GOAL route per-producer bounded bitmask')
    require('R30GoalTraceEarlyMask[index].fetch_or(', early,
            'GOAL early-gate per-producer bounded bitmask')
    if 'SetRenderState(' in rearm or 'SetTexture(' in rearm:
        raise SystemExit('GOAL trace rearming changed GPU render state')

verify_goal_night_trace_epoch(r30)
for label, mutant in (
    ('GOAL entry reset disabled', r30.replace(
        'state != static_cast<int>(GameState::STATE_GOAL)',
        'state == static_cast<int>(GameState::STATE_GOAL)', 1)),
    ('render-route rearm missing', r30.replace(
        'R30RearmGoalTraceOnStateChange();', '(void)0;', 1)),
    ('early-gate rearm missing', r30.replace(
        'R30RearmGoalTraceOnStateChange();', '(void)0;', 1).replace(
        'R30RearmGoalTraceOnStateChange();', '(void)0;', 1)),
    ('early-gate dedup removed', r30.replace(
        'R30GoalTraceEarlyMask[index].fetch_or(',
        'R30GoalTraceFormMask[index].fetch_or(', 1)),
):
    if mutant == r30:
        raise SystemExit('night GOAL negative mutation not applied: ' + label)
    try:
        verify_goal_night_trace_epoch(mutant)
    except SystemExit:
        pass
    else:
        raise SystemExit('night GOAL negative mutation escaped: ' + label)

# P0 result/+TIME/GOAL provenance regression: identify the canonical
# parent's actual queued glyph/clip node (not merely the 2C808 glyph helper).
# All five distinct producer families must survive R84 refactor and no-tick
# replay, or the first HMD session cannot isolate late shader WVP misses.
def check_result_parent_provenance(ui_source, semantics_source):
    expected_tokens = (
        "OutRunStagePrintf", "ResultProgress",
        "GoalTimeHelper", "OutRunHudText", "DispRankFirst")
    for token in expected_tokens:
        require("        " + token + ",", semantics_source,
                "missing result/GOAL semantic enum " + token)
        require("case ProducerToken::" + token + ":", semantics_source,
                "missing result/GOAL token diagnostic label " + token)
        require("ProducerToken::" + token, ui_source,
                "result/GOAL producer has no exact registered node token")
    functions = (
        ("static void OutRunStagePrintfLeave(", "OutRunStagePrintf"),
        ("static void ResultProgressLeave(", "ResultProgress"),
        ("static void GoalTime_TagHelper(", "GoalTimeHelper"),
        ("static int __cdecl OutRunHudText_clip(", "OutRunHudText"),
        ("static int __cdecl OutRunHudText_sprani(", "OutRunHudText"),
        ("static int __cdecl DispRankFirst_sprani(", "DispRankFirst"),
    )
    for start, token in functions:
        body = function_body(ui_source, start)
        require("ProducerToken::" + token, body,
                "exact producer missing tag: " + token)
        require("TagAppendedNodes(", body,
                "exact producer missing sibling group tag: " + token)
    if "vrProducer" not in framerate or (
            "entry.vrProducer" not in framerate):
        raise SystemExit("Sumo no-tick replay loses exact result producer")

check_result_parent_provenance(ui, sem)
# Original-game 93% GOAL source x86 disassembly proves the 19 historical
# 0x97xxx E8 calls to sub_4B9200. Current exact parent provenance additionally
# carries two separately recovered canonical callers (0x98D37/0xBE009).
# Keep the binary-fingerprinted 19 and portable 21-return contract distinct.
def verify_goal_b9200_source(ui_source, semantic_source, disasm_source):
    historical_x97 = (
        0x973AF, 0x97422, 0x974D0, 0x97544,
        0x97664, 0x97675, 0x9769E, 0x976B2, 0x976F4,
        0x9784F, 0x9787D, 0x9788E, 0x978B4, 0x978C8, 0x978EC,
        0x97C31, 0x97C57, 0x97E47, 0x97E6D,
    )
    canonical_extra = (0x98D37, 0xBE009)
    if len(historical_x97) != 19 or len(historical_x97 + canonical_extra) != 21:
        raise SystemExit('wrong canonical B9200 source CALL count')
    allow_start = ui_source.index('static constexpr int ResultTextB9200Calls[]')
    allow_end = ui_source.index('};', allow_start)
    allow = ui_source[allow_start:allow_end]
    for callsite in historical_x97 + canonical_extra:
        require(f'0x{callsite:X}', allow, 'missing canonical B9200 CALL allowlist')
    for callsite in historical_x97:
        require(f'0x{callsite:08X}: 0x000B9200', disasm_source,
                'missing historical EXE 4B9200 direct E8 target fingerprint')
    provenance = read('src/vr/game/goal_result_parent_provenance.hpp')
    require('std::array<std::uintptr_t, 21>', provenance,
            'portable B9200 provenance must retain 21 exact returns')
    for callsite in canonical_extra:
        require(f'0x{callsite:X}u + 5u', provenance,
                'recovered canonical B9200 caller missing from provenance')
    for marker in (
        'ResultTextB9200,', 'OUTRUN_RESULT_TEXT_B9200',
    ):
        require(marker, semantic_source, 'B9200 exact producer identity')
    enter = function_body(ui_source, 'static void ResultTextEnter(')
    leave = function_body(ui_source, 'static void ResultTextLeave(')
    # B9200 formerly crashed when a +5 midhook overwrote a legal branch
    # target. Its exact E8-parent source is now recovered INSIDE the existing
    # 2C808/2C9DB glyph call wrapper, without patching the nineteen CALLs.
    # One exact original-call stack discriminator serves both glyph emission
    # and native D3DX Draw. All layers share GOAL/TIMEUP/RESULT lifetime.
    state_guard = function_body(ui_source, 'static bool GoalResultPresentationState() noexcept')
    trace = function_body(ui_source, 'static bool OriginalB9200GoalStackActive(')
    glyph_trace = function_body(ui_source, 'static bool IsOriginalB9200GoalGlyph(')
    draw = function_body(ui_source, 'static HRESULT __stdcall DrawDest(')
    glyph = function_body(ui_source, 'static int __cdecl TextGlyph_putSprite(')
    for part in ('STATE_GOAL', 'STATE_TIMEUP', 'STATE_RESULT'):
        require(part, state_guard, 'complete GOAL result presentation-state proof')
    require('GoalResultPresentationState()', trace,
            'B9200 stack proof must use complete result presentation lifetime')
    for part in ('RtlCaptureStackBackTrace(',
                 'GoalResult::IsOriginalB9200ParentReturn('):
        require(part, trace, 'safe original GOAL result text stack proof')
    require('GoalResultPresentationState()', draw,
            'direct B9200 D3DX path must use complete result presentation lifetime')
    if '*Game::current_mode == GameState::STATE_GOAL' in trace or (
            '*Game::current_mode == GameState::STATE_GOAL' in draw):
        raise SystemExit('B9200 GPU ownership regressed to GOAL-only state')
    for part in ('GoalResultPresentationState()',
                 '!OutRunVR::GameSemantic::QueueRenderActive()',
                 'RenderScope::ScreenHud',
                 'ProducerToken::ResultTextB9200',
                 'if (exactDirectOwner)'):
        require(part, glyph_trace,
                'B9200 glyph must prefer authenticated direct owner')
    require('return OriginalB9200GoalStackActive();', glyph_trace,
            'B9200 glyph must retain stack fallback proof')
    require_order(glyph_trace,
                  'B9200 direct owner must precede stack fallback',
                  'const bool exactDirectOwner =',
                  'if (exactDirectOwner)',
                  'return true;',
                  'return OriginalB9200GoalStackActive();')
    for part in ('CurrentRenderProducerToken() == ProducerToken::None',
                 '!QueueRenderActive()', 'OriginalB9200GoalStackActive()',
                 'FlushD3DXBeforeDirectGoalSource();',
                 'directB9200Owner.emplace(',
                 'ProducerToken::ResultTextB9200'):
        require(part, draw, 'direct B9200 D3DX GPU owner must stay exact')
    for part in ('const bool exactGoalResult = IsOriginalB9200GoalGlyph();',
                 'ScopedExactProducerSemantic', 'ResultTextB9200',
                 'if (exactGoalResult)', 'ProducerToken::TextGlyphPutSprite'):
        require(part, glyph, 'B9200 exact glyph source vs unchanged fallback')
    require('vr/game/goal_result_parent_provenance.hpp',
            ui_source, 'portable B9200 source provenance linked')
    require('ResultTextBefore[p] = root ? root->tail_4 : nullptr;',
            enter, 'exact parent must snapshot full sprite queue')
    require_order(leave, 'result text must tag ALL actual queued siblings',
                  'TagAppendedNodes(ResultTextBefore,',
                  'RenderScope::ScreenHud',
                  'ProducerToken::ResultTextB9200',
                  'ResultTextBefore = {};')
    apply = function_body(ui_source, 'bool apply() override')
    # 2026-10-11 third minidump: EIP 0x97E75 sits in E9 rel32
    # inserted at EXE+0x97E72, exactly as earlier 0x97C5F did
    # in E9 rel32 inserted at EXE+0x97C5C. Excluding one callsite
    # left 18 equivalent control-flow-corrupting midhooks active.
    # Preserve canonical original E8 identities and reject ALL rva+5 detours.
    require('VR P0 RESULT CRASH GUARD 20261011:', apply,
            'all canonical B9200 calls must remain original')
    require('0x97C5F and 0x97E75', apply,
            'both real result minidump fault locations')
    for unsafe in ('ResultTextEnterHooks[i] = safetyhook::create_mid(',
                   'ResultTextLeaveHooks[i] = safetyhook::create_mid(',
                   'Module::exe_ptr(rva + 5), ResultTextLeave'):
        if unsafe in apply:
            raise SystemExit('result EXE+0x97E75 crash: unsafe detour reinstalled')
    # Still check the standalone original GOAL helpers are preserved.
    for helper in ('GoalTime_Help020, Memory::HookType::Call',
                   'GoalTime_Help150, Memory::HookType::Call'):
        require(helper, apply, 'independent GOAL original helpers')

    if any(bad in leave for bad in (
        'SetRenderState(', 'SetTransform(', 'SuppressSprite',
    )):
        raise SystemExit('result text HUD parent may not change game draw/state')

verify_goal_b9200_source(ui, sem, read('tools/analyze_outrun_exe.py'))
goal_only_state = ui.replace(
    'if (!Settings::VREnabled || !GoalResultPresentationState())',
    'if (!Settings::VREnabled || !Game::current_mode || '
    '*Game::current_mode != GameState::STATE_GOAL)', 1)
try:
    verify_goal_b9200_source(
        goal_only_state, sem, read('tools/analyze_outrun_exe.py'))
except SystemExit:
    pass
else:
    raise SystemExit('GOAL-only B9200 stack state escaped verifier')
# Deliberately reintroducing *either* dangerous midhook must FAIL.
# The new 0x97E75 dump proves that a single-address exception is not safe.
for mutation in (
    'ResultTextEnterHooks[i] = safetyhook::create_mid(',
    'ResultTextLeaveHooks[i] = safetyhook::create_mid(',
):
    corrupt = ui.replace(
        'VR P0 RESULT CRASH GUARD 20261011:',
        mutation + ' VR P0 RESULT CRASH GUARD 20261011:', 1)
    if corrupt == ui:
        raise SystemExit('result crash test injection not applied')
    try:
        verify_goal_b9200_source(
            corrupt, sem, read('tools/analyze_outrun_exe.py'))
    except SystemExit:
        pass
    else:
        raise SystemExit('unsafe canonical-parent result detour escaped verifier')

# The in-game course-extension transient lives in the distinct 0x989xx
# original sprani animation, not the GOAL 0x97xxx record/percentage.
# Exactly TWO B4/B5 +TIME animation parents may tag their queued children; mode2 is separate.
def verify_exact_time_extension_parent(ui_source, sem_source, analyzer):
    begin = ui_source.index('static constexpr int StageExtensionSpraniCalls[]')
    end = ui_source.index('};', begin)
    allowed = ui_source[begin:end]
    for rva in (0x9898E, 0x98A36):
        require(f'0x{rva:X}', allowed, 'lost exact stage-extension E8')
        require(f'0x{rva:08X}: 0x00029530', analyzer,
                'stage extension E8 original EXE target not proven')
    # REA mode switch at 0x498670: 0x498AC6 -> 0x429530 is
    # 0x2C006C in mode=2, not a +TIME sprite. Never give it HUD ownership.
    if '0x98AC6' in allowed:
        raise SystemExit('mode2 0x2C006C erroneously inherits +TIME ScreenHud')
    require('0x00098AC6: 0x00029530', analyzer,
            'separate mode2 original sprani callsite evidence changed')
    print_start = ui_source.index('static constexpr int StageExtensionPrintCalls[]')
    print_end = ui_source.index('};', print_start)
    print_allow = ui_source[print_start:print_end]
    for rva, target in ((0x989AD, 0x973C0),
                        (0x98A10, 0x974E0),
                        (0x98A89, 0x973C0)):
        require(f'0x{rva:X}', print_allow,
                'lost extension numeric-text exact original E8')
        require(f'0x{rva:08X}: 0x{target:08X}', analyzer,
                'missing original numeric-text target in EXE contract')
    for word in ('StageExtensionTime,', 'OUTRUN_STAGE_EXTENSION_TIME'):
        require(word, sem_source, 'extension sprite owner not independent')
    enter = function_body(ui_source, 'static void StageExtensionEnter(')
    leave = function_body(ui_source, 'static void StageExtensionLeave(')
    require('StageExtensionBefore[p] = root ? root->tail_4 : nullptr;',
            enter, 'extension queue origin snapshot')
    require_order(leave, 'extension original sprites must remain intact',
                  'TagAppendedNodes(StageExtensionBefore,',
                  'RenderScope::ScreenHud',
                  'ProducerToken::StageExtensionTime',
                  'StageExtensionBefore = {};')
    apply = function_body(ui_source, 'bool apply() override')
    require_order(apply, 'extension 2 E8 enter/leave are atomic',
                  'StageExtensionEnterHooks[i] = safetyhook::create_mid(',
                  'Module::exe_ptr(rva), StageExtensionEnter',
                  'StageExtensionLeaveHooks[i] = safetyhook::create_mid(',
                  'Module::exe_ptr(StageExtensionLeaveHookRva(rva)), StageExtensionLeave',
                  'StageExtensionPrintEnterHooks[i] = safetyhook::create_mid(',
                  'StageExtensionPrintLeaveHooks[i] = safetyhook::create_mid(',
                  'if (!stageExtensionOk)')
    # REA/Ghidra original branch 0x498958 -> 0x498A18. A 5-byte
    # post-CALL hook at 0x98A15 would corrupt that live target.
    require('callRva == 0x98A10 ? 0x98A18 : callRva + 5',
            ui_source, 'REA safe post-CALL branch destination 0x98A18')
    require('static_assert(StageExtensionLeaveHookRva(0x98A10) == 0x98A18);',
            ui_source, 'REA branch-safe hook compile-time contract')
    if 'Module::exe_ptr(rva + 5), StageExtensionLeave' in ui_source:
        raise SystemExit('unsafe +TIME post-CALL hook overlaps a live original jump')
    if any(x in leave for x in ('SetRenderState(', 'Game::fn43FA10(',
                               'SetTransform(')):
        raise SystemExit('no gameplay time or GPU state manipulation allowed')

verify_exact_time_extension_parent(
    ui, sem, read('tools/analyze_outrun_exe.py'))
for label, bad in (
    ('lost source parent', ui.replace(
        '0x9898E, 0x98A36',
        '0x9898E, 0x98A37', 1)),
    ('mode2 incorrectly relabeled', ui.replace(
        '0x9898E, 0x98A36',
        '0x9898E, 0x98A36, 0x98AC6', 1)),
    ('missing numeric helper E8', ui.replace(
        '0x989AD, 0x98A10, 0x98A89',
        '0x989AD, 0x98A10, 0x98A8A', 1)),
    ('missing exact child owner', ui.replace(
        'TagAppendedNodes(StageExtensionBefore,',
        'TagAppendedNodes(StageExtensionIncorrectBefore,', 1)),
):
    if bad == ui:
        raise SystemExit('source mutation not applied: '+label)
    try:
        verify_exact_time_extension_parent(
            bad, sem, read('tools/analyze_outrun_exe.py'))
    except SystemExit:
        pass
    else:
        raise SystemExit('stage +TIME fault injection escaped: '+label)

for label, mutant in (
    ('missing one result E8', ui.replace(
        '0x97E47, 0x97E6D', '0x97E47, 0x97E6E', 1)),
    ('missing result child provenance', ui.replace(
        'TagAppendedNodes(ResultTextBefore,',
        'TagAppendedNodes(UnsupportedResultBefore,', 1)),
    ('unknown HUD parent token', sem.replace(
        'OUTRUN_RESULT_TEXT_B9200', 'UNVERIFIED_GENERIC_TEXT', 1)),
):
    try:
        verify_goal_b9200_source(
            mutant if 'token' not in label else ui,
            mutant if 'token' in label else sem,
            read('tools/analyze_outrun_exe.py'))
    except SystemExit:
        pass
    else:
        raise SystemExit('unprotected GOAL text original source: ' + label)
# The original exact E8 calls can emit immediate drawing while they run,
# which a post-call SpriteNode-only tag cannot possibly cover. Limit the
# transient CurrentScope to the original source call, and restore it
# before returning, even when VR enablement toggles mid-call.
def verify_exact_call_window_hud_scope(source):
    for kind in ('StageExtension', 'ResultText'):
        enter = function_body(source, f'static void {kind}Enter(')
        leave = function_body(source, f'static void {kind}Leave(')
        saved = f'{kind}SavedScope'
        require(f'{saved} = OutRunVR::GameSemantic::CurrentScope;',
                enter, kind+' saves original render semantic')
        if kind == 'StageExtension':
            # +TIME's immediate source is a scoped producer; the old direct
            # CurrentScope assignment stole an active SpriteQueue's owner.
            require('if (Settings::VREnabled &&', enter,
                    kind+' scope only overrides in VR')
            require('GameSemantic::SpriteQueueDepth == 0', enter,
                    kind+' must not override a live queued sprite')
            require('StageExtensionDirectDrawOwner.emplace(', enter,
                    kind+' immediate glyph RAII owner')
            require('ProducerToken::StageExtensionTime', enter,
                    kind+' immediate numeric glyph token')
            if 'OutRunVR::GameSemantic::CurrentScope =' in enter:
                raise SystemExit(kind+' reassigned a live queue scope')
        else:
            require('if (Settings::VREnabled)', enter,
                    kind+' scope only overrides in VR')
            require('OutRunVR::GameSemantic::RenderScope::ScreenHud;',
                    enter, kind+' synchronous draw owner')
        require(f'OutRunVR::GameSemantic::CurrentScope = {saved};',
                leave, kind+' must restore former owner')
        require(f'{saved} =', leave, kind+' resets saved scope')
        if kind == 'StageExtension':
            # Current VR is a valid condition for acquiring eye ownership;
            # the scoped direct HUD owner and original RenderScope must be
            # restored unconditionally, even when the E8 source toggles VR.
            if re.search(
                r'(?m)^\s*OutRunVR::GameSemantic::CurrentScope\s*=\s*'
                r'StageExtensionSavedScope;\s*$', leave
            ) is None:
                raise SystemExit(kind+' restoration became conditional')
            if 'StageExtensionAdmission.mayPublish(' not in leave:
                raise SystemExit(kind+' +TIME GPU/queue owner guard lost')
            # The later diagnostic formatter legitimately prints VR state.
            # Inspect only the actual native RAII/queue restoration segment,
            # never the telemetry that follows the completed cleanup.
            cleanup = leave[leave.find('StageExtensionDirectDrawOwner.reset();'):
                            leave.find('const auto hit = ++StageExtensionCompleted;')]
            if 'Settings::VREnabled' in cleanup:
                raise SystemExit(kind+' restoration now VR gated')
        elif 'Settings::VREnabled' in leave:
            raise SystemExit(kind+' leaked source-time scope on mid-call VR change')
verify_exact_call_window_hud_scope(ui)

# The source-time +TIME ScreenHud scope alone is not enough when a previous
# SpriteNode still has CurrentQueueExactScope/CurrentQueueProjectedMarker.
# The five original +TIME 0x989xx producers must override that stale cursor for
# synchronous glyph draws WITHOUT stealing a currently drawn SpriteNode.
def verify_stage_extension_direct_draw_owner(source, semantics):
    begin = function_body(source, 'static void StageExtensionEnter(')
    end = function_body(source, 'static void StageExtensionLeave(')
    require('std::optional<', source,
            '+TIME direct semantic lifetime must be stack-style, not sticky')
    require('ScopedExactProducerSemantic>', source,
            '+TIME source must reuse queue-safe direct producer owner')
    require_order(begin, '+TIME exact parent must scope direct glyphs in VR',
                  'if (Settings::VREnabled &&',
                  'GameSemantic::SpriteQueueDepth == 0',
                  'StageExtensionDirectDrawOwner.emplace(',
                  'RenderScope::ScreenHud,',
                  'nullptr, true,',
                  'ProducerToken::StageExtensionTime')
    require_order(end, '+TIME releases direct scope even on mid-call VR toggle',
                  'TagAppendedNodes(StageExtensionBefore,',
                  'StageExtensionDirectDrawOwner.reset();',
                  'CurrentScope = StageExtensionSavedScope;')
    if 'StageExtensionAdmission.mayPublish(' not in end:
        raise SystemExit('+TIME queue/numeric exit guard missing')
    if re.search(
        r'(?m)^\s*OutRunVR::GameSemantic::CurrentScope\s*=\s*'
        r'StageExtensionSavedScope;\s*$', end
    ) is None:
        raise SystemExit('+TIME saved RenderScope restoration became conditional')
    helper = function_body(semantics, 'class ScopedExactProducerSemantic final')
    for guard in ('SpriteQueueDepth == 0',
                  'CurrentQueueExactScope = RenderScope::None;',
                  'CurrentQueueProjectedMarker =',
                  'CurrentQueueExactScope = savedQueueScope_;',
                  'CurrentQueueProjectedMarker = savedProjectedMarker_;'):
        require(guard, helper, '+TIME direct glyph may not steal a queue node')

verify_stage_extension_direct_draw_owner(ui, sem)
for label, mutant in (
    ('missing exact glyph semantic', ui.replace(
        'StageExtensionDirectDrawOwner.emplace(',
        'StageExtensionUnscopedDrawOwner.emplace(', 1)),
    ('stale scope survives end', ui.replace(
        'StageExtensionDirectDrawOwner.reset();',
        'StageExtensionDirectDrawOwnerLeak();', 1)),
    ('direct scope not guarded by queue', sem.replace(
        'SpriteQueueDepth == 0 && scope != RenderScope::None',
        'scope != RenderScope::None', 1)),
    ('queue projected marker not restored', sem.replace(
        'CurrentQueueProjectedMarker = savedProjectedMarker_;',
        'CurrentQueueProjectedMarker = {};', 1)),
):
    if mutant == (sem if label.startswith('direct scope not') or label.startswith('queue projected') else ui):
        raise SystemExit('+TIME direct draw mutation did not apply: '+label)
    try:
        verify_stage_extension_direct_draw_owner(
            mutant if label.startswith('missing') or label.startswith('stale') else ui,
            mutant if label.startswith('direct scope not') or label.startswith('queue projected') else sem)
    except SystemExit:
        pass
    else:
        raise SystemExit('+TIME direct draw negative mutation survived: '+label)

for name, mutant in (
    ('stage lost scope restoration', ui.replace(
        'OutRunVR::GameSemantic::CurrentScope = StageExtensionSavedScope;',
        'OutRunVR::GameSemantic::CurrentScope = OutRunVR::GameSemantic::RenderScope::None;', 1)),
    ('result immediate draw owner removed', ui.replace(
        'ResultTextSavedScope = OutRunVR::GameSemantic::CurrentScope;',
        'ResultTextSavedScope = OutRunVR::GameSemantic::RenderScope::None;', 1)),
    ('stage VR-toggle leaks scope', ui.replace(
        'OutRunVR::GameSemantic::CurrentScope = StageExtensionSavedScope;',
        'if (Settings::VREnabled) OutRunVR::GameSemantic::CurrentScope = StageExtensionSavedScope;', 1)),
):
    try:
        verify_exact_call_window_hud_scope(mutant)
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 E8 transient semantic negative mutation survived: ' + name)

# The 93%-progress screenshot is a separate GOAL visual phase, not proof that
# the final completed-result HUD is also broken. Preserve exact progress E8
# node registration and add bounded *read-only* source evidence: never turn
# this diagnostic into blanket ScreenOverlay2D=>ScreenHud remapping.
def verify_result_progress_source_trace(source):
    body = function_body(source, 'static void ResultProgressLeave(')
    for needle in (
        'Settings::VRTelemetry', 'changedPriorities',
        'after != ResultProgressTailsBefore[prio]',
        'TagAppendedNodes(ResultProgressTailsBefore,',
        'RenderScope::ScreenHud',
        'ProducerToken::ResultProgress',
        'const std::uint64_t hits = ++ResultProgressCompletedCalls',
        '(hits & (hits - 1u)) == 0',
        'VR TRACE GOAL_PERCENT SOURCE EXIT:',
        'entryEpoch={} exitEpoch={}',
        'producerAtExit={} reason={}',
    ):
        require(needle, body, 'bounded GOAL progress origin telemetry')
    require_order(body, 'result E8 ownership must precede bounded trace',
                  'TagAppendedNodes(ResultProgressTailsBefore,',
                  'const std::uint64_t hits = ++ResultProgressCompletedCalls',
                  'VR TRACE GOAL_PERCENT SOURCE EXIT:',
                  'ResultProgressTailsBefore = {};')
    for forbidden in ('SetRenderState(', 'SetTransform(',
                      'SetVertexShaderConstantF(', 'Game::put_clip_sprite(',
                      'Game::sprani_play_ae_auth_alpha('):
        if forbidden in body:
            raise SystemExit('result progress diagnostic must not alter pixels')

verify_result_progress_source_trace(ui)
for label, corrupted in (
    ('remove bounded exact progress source trace', ui.replace(
        'VR TRACE GOAL_PERCENT SOURCE EXIT:',
        'VR TRACE GOAL_PERCENT SOURCE NOT_RECORDED:', 1)),
    ('drop original progress sibling classification', ui.replace(
        'TagAppendedNodes(ResultProgressTailsBefore,',
        'TagAppendedNodes(ResultProgressWrongBefore,', 1)),
):
    if corrupted == ui:
        raise SystemExit('result progress P0 fault injection failed: ' + label)
    try:
        verify_result_progress_source_trace(corrupted)
    except SystemExit:
        pass
    else:
        raise SystemExit('result progress P0 fault survived: ' + label)


# Separate verified GOAL boundaries can submit pixels *during* their original
# E8 call as well as queue SpriteNodes afterward. The 21 unsafe B9200 E8
# return midhooks remain disabled (real 0x97C5F/0x97E75 user minidumps).
def verify_goal_transient_direct_hud_scope(ui_source, semantics_source):
    require('active_(SpriteQueueDepth == 0 && scope != RenderScope::None)',
            semantics_source, 'direct owner must not overwrite active queue')
    require('CurrentQueueExactScope = RenderScope::None;',
            semantics_source, 'clear stale queue cursor for immediate glyph')
    require('CurrentQueueProjectedMarker = savedProjectedMarker_;',
            semantics_source, 'direct owner must restore queue marker')
    for name, begin, end, owner in (
        ('stage Sumo_Printf', 'static void OutRunStagePrintfEnter(',
         'static void OutRunStagePrintfLeave(', 'OutRunStagePrintfDirectDrawOwner'),
        ('GOAL 0-99 progress', 'static void ResultProgressEnter(',
         'static void ResultProgressLeave(', 'ResultProgressDirectDrawOwner'),
    ):
        enter = function_body(ui_source, begin)
        leave = function_body(ui_source, end)
        if name == 'GOAL 0-99 progress':
            # Direct 0-99 owns a stricter entry/exit lease than the sibling
            # Sumo_Printf. The native pre-source D3DX Flush can reenter the
            # queue, so only a stable original GOAL epoch may promote HUD.
            require('ResultProgressAdmission.mayBeginDirect()', enter,
                    name + ' exact source entry admission')
            require('ResultProgressAdmittedAfterDrain = ResultProgressAdmission.mayPublish(',
                    enter, name + ' post-drain admission')
            require('if (ResultProgressAdmittedAfterDrain)', enter,
                    name + ' direct owner guard')
            require('const bool admitted = ResultProgressAdmittedAfterDrain &&',
                    leave, name + ' exit epoch admission')
            require('if (admitted)', leave,
                    name + ' queued child scope guard')
            require_order(leave, name + ' condition before tagged siblings',
                          'if (admitted)', 'TagAppendedNodes(',
                          owner + '.reset();')
        else:
            require('if (Settings::VREnabled)', enter, name + ' desktop fallback')
        require(owner + '.emplace(', enter, name + ' direct draw activation')
        require('RenderScope::ScreenHud', enter, name + ' exact HUD scope')
        require('TagAppendedNodes(', leave, name + ' queued siblings')
        require(owner + '.reset();', leave, name + ' toggle/exit restore')
        require_order(leave, name + ' tag before semantic release',
                      'TagAppendedNodes(', owner + '.reset();')
    helper = function_body(ui_source, 'static void GoalTime_TagHelper(')
    for needle in (
        'const OutRunVR::GoalProgress::SourceAdmission admission{',
        'if (!admission.mayBeginDirect())',
        'FlushD3DXBeforeDirectGoalSource();',
        'const bool admittedAfterDrain = admission.mayPublish(',
        'if (!admittedAfterDrain)',
        'ScopedExactProducerSemantic owner(',
        'RenderScope::ScreenHud',
        'original(); // exact original helper once',
        'admittedAtExit = admission.mayPublish(',
        'if (admittedAtExit)',
        'TagAppendedNodes(before,',
        'FlushD3DXAtDirectGoalSourceExit();',
    ):
        require(needle, helper, 'GOAL time/title helper direct-and-queued path')
    require_order(helper, 'drain/revalidate, exact owner, original once, exit lease then queued tag',
                  'FlushD3DXBeforeDirectGoalSource();',
                  'const bool admittedAfterDrain = admission.mayPublish(',
                  'ScopedExactProducerSemantic owner(',
                  'original(); // exact original helper once',
                  'admittedAtExit = admission.mayPublish(',
                  'if (admittedAtExit)',
                  'TagAppendedNodes(before,')
    for forbidden in ('ResultTextEnterHooks[i] = safetyhook::create_mid(',
                      'ResultTextLeaveHooks[i] = safetyhook::create_mid('):
        if forbidden in function_body(ui_source, 'bool apply() override'):
            raise SystemExit('GOAL direct ownership cannot revive unsafe B9200 hooks')

verify_goal_transient_direct_hud_scope(ui, sem)
for label, original in (
    ('GOAL percentage direct owner lost',
     'ResultProgressDirectDrawOwner.emplace('),
    ('GOAL percentage exit restore lost',
     'ResultProgressDirectDrawOwner.reset();'),
    ('stage time text direct owner lost',
     'OutRunStagePrintfDirectDrawOwner.emplace('),
):
    if original not in ui:
        raise SystemExit('GOAL direct owner mutation fixture missing: ' + label)
    damaged = ui.replace(original, '/* fault injected */', 1)
    try:
        verify_goal_transient_direct_hud_scope(damaged, sem)
    except SystemExit:
        pass
    else:
        raise SystemExit('GOAL direct owner mutation escaped: ' + label)

# GoalTime_TagHelper has tokens shared by other direct HUD owners. Mutate the
# exact helper body so an unrelated earlier ScopedExactProducerSemantic / exit
# guard cannot make the negative control a false pass.
goal_helper_start = ui.index('static void GoalTime_TagHelper(')
goal_helper_end = ui.index('static void __cdecl GoalTime_Help020', goal_helper_start)
goal_helper_region = ui[goal_helper_start:goal_helper_end]
for label, original in (
    ('GOAL time helper direct owner lost',
     'ScopedExactProducerSemantic owner('),
    ('GOAL time helper exit admission lost',
     'if (admittedAtExit)'),
    ('GOAL time helper queued sibling tagging lost',
     'TagAppendedNodes(before,'),
):
    if original not in goal_helper_region:
        raise SystemExit('GOAL helper mutation fixture missing: ' + label)
    damaged_region = goal_helper_region.replace(original, '/* fault injected */', 1)
    damaged = ui[:goal_helper_start] + damaged_region + ui[goal_helper_end:]
    try:
        verify_goal_transient_direct_hud_scope(damaged, sem)
    except SystemExit:
        pass
    else:
        raise SystemExit('GOAL helper mutation escaped: ' + label)

# Shader and R62 fixed-function both need the exact originating family in
# telemetry; without this, +TIME vs final-result ambiguity returns.
for marker in (
    '"VR P0 RESULT DRAW ROUTE: producer={} scope={} gameState={} mode={} queueEpoch={} shaderPresent={}"',
    'OutRunVR::GameSemantic::CurrentQueueProducerToken()',
    'ProducerToken::OutRunStagePrintf',
    'ProducerToken::GoalTime150',
    '"VR R62 FIXEDFN KIND0: owner={} producer={} fvf=0x{:08X} prim={} marker={} hits={}"',
):
    require(marker, r30, 'result sink provenance / R62 fixedfn telemetry')

def mutate_exact_result_parent(source, signature, old_token):
    """Mutate a matched deferred GOAL parent, not an earlier direct owner."""
    body = function_body(source, signature)
    if old_token not in body:
        raise SystemExit("GOAL result parent fault injection missing: " + old_token)
    # Preserve the original call punctuation: the GOAL root/serial API now
    # has additional arguments and the ResultProgress token ends in a comma.
    replacement = re.sub(r'ProducerToken::[A-Za-z0-9_]+',
                         'ProducerToken::None', old_token, count=1)
    if replacement == old_token:
        raise SystemExit('GOAL result mutation lacks semantic producer token')
    return source.replace(body, body.replace(
        old_token, replacement, 1), 1)


for label, corrupt in (
    ("result parent no provenance",
     mutate_exact_result_parent(
         ui, "static void ResultProgressLeave(",
         "ProducerToken::ResultProgress,")),
    ("GOAL parent no provenance",
     mutate_exact_result_parent(
         ui, "static void GoalTime_TagHelper(",
         "ProducerToken::GoalTimeHelper);")),
    ("result parent token dropped at enum",
     sem.replace("        ResultProgress,\n", "", 1)),
):
    if corrupt == (sem if "enum" in label else ui):
        raise SystemExit("failed to mutate result provenance: " + label)
    try:
        check_result_parent_provenance(
            ui if "enum" in label else corrupt,
            corrupt if "enum" in label else sem)
    except SystemExit:
        pass
    else:
        raise SystemExit("result provenance defect was not rejected: " + label)

# R64 USER_RUNTIME_VERIFIED: 6th/6 fused and HudScale respected in
# OutRun2_VR_R64_TEXT_DISPRANK_20260927.zip, while result time/arrows failed.
# A post-D3DXSprite::Draw Flush on *exact* projected car rank and DispRank
# source was physically removed by R84 despite R62 GPU draw restoration.
# Never flush generic ScreenHud, option arrows, GOAL, +TIME or F11.
def verify_r64_exact_sprite_isolation(ui_source, sem_source):
    for rva in ('0xB9F3A', '0xB9F5E', '0xB9F81', '0xB9FD0',
                '0xB9FFC', '0xBA01E', '0xBA035', '0xBA052'):
        right = function_body(ui_source,
                              'static bool IsExactDispRankRightClipRva(')
        require('case ' + rva + ':', right,
                'R64 exact DispRank kind0 caller omitted')
    wrapper = function_body(
        ui_source, 'static int __cdecl DispRankRight_putClipSprite(')
    for token in ('AddSpriteSpacing(&x, false);',
                  'Game::put_clip_sprite(',
                  'TagAppendedNodes(before,',
                  'ProducerToken::DispRankClipSprite'):
        require(token, wrapper,
                'R64 DispRank kind0 source lost original dimensions/scope')
    install = function_body(ui_source, 'bool apply() override')
    # UIScaling is the first Hook subclass; keep exact 8 E8 routing,
    # original unrelated time/right sprites use the old common wrapper.
    for token in ('IsExactDispRankRightClipRva(addr)',
                  '? DispRankRight_putClipSprite',
                  ': ExactScreenHudRight_putClipSprite'):
        require(token, install, 'R64 exact callsite selection')
    draw = function_body(ui_source, 'static HRESULT __stdcall DrawDest(')
    # DrawDest now contains earlier exact GOAL/+TIME batching and diagnostics.
    # The R64 negative scope applies only to the final rank/DispRank isolation
    # tail, not to those independently owned sections.
    r64_marker = '// Preserve HMD-verified R64 rank isolation unchanged in scope.'
    require(r64_marker, draw, 'R64 isolation section marker')
    r64 = draw[draw.index(r64_marker):]
    for token in ('QueueRenderActive()',
                  'CurrentProjectedMarker()',
                  'CorroboratesProjectedWorldMarker(',
                  'CorroboratesHud(scope)',
                  'ProducerToken::DispRankFirst',
                  'ProducerToken::DispRankClipSprite',
                  'vtable[10]',
                  'reinterpret_cast<FlushFn>(vtable[10])(self)',
                  'VR R64 D3DX ISOLATE RESTORED:'):
        require(token, r64, 'HMD proven R64 D3DXSprite isolation')
    require_order(r64, 'R64 rank gates before bounded Flush',
                  'const bool projectedRank',
                  'const bool dispRankHud',
                  'if (!projectedRank && !dispRankHud)',
                  'reinterpret_cast<FlushFn>(vtable[10])(self)')
    if 'ProducerToken::TextGlyphPutSprite' in r64 or (
            'ProducerToken::ResultProgress' in r64) or (
            'ProducerToken::GoalTime020' in r64):
        raise SystemExit('R64 flush accidentally widened to result/font')
    for token in ('        DispRankClipSprite,',
                  'case ProducerToken::DispRankClipSprite:'):
        require(token, sem_source,
                'R64 DispRank kind0 category not preserved across queue')
    starter = function_body(ui_source, 'static DWORD WINAPI InstallThread(')
    for token in ('0x55B218', 'vtable[9]', 'vtable[10]',
                  'safetyhook::create_inline(',
                  'vtable[9], reinterpret_cast<void*>(&DrawDest)'):
        require(token, starter, 'R64 hooked original D3DXSprite vtable/ABI')

verify_r64_exact_sprite_isolation(ui, sem)
for label, bad in (
    ('D3DX Draw hook removed', ui.replace(
        'vtable[9], reinterpret_cast<void*>(&DrawDest)',
        'vtable[8], reinterpret_cast<void*>(&DrawDest)', 1)),
    ('D3DX Flush missing', ui.replace(
        'const HRESULT flushHr = reinterpret_cast<FlushFn>(vtable[10])(self);',
        'const HRESULT flushHr = D3D_OK;', 1)),
    ('6th kind0 exact call omitted', ui.replace(
        'case 0xB9F3A:', 'case 0xBADDD:', 1)),
    ('DispRank right glyph aliases arbitrary text', ui.replace(
        'ProducerToken::DispRankClipSprite);',
        'ProducerToken::ExactScreenHudClipSprite);', 1)),
    ('generic menu text incorrectly flushed', ui.replace(
        'ProducerToken::DispRankClipSprite);',
        'ProducerToken::TextGlyphPutSprite);', 1)),
):
    if bad == ui:
        raise SystemExit('R64 negative control failed to mutate: ' + label)
    try:
        verify_r64_exact_sprite_isolation(bad, sem)
    except SystemExit:
        pass
    else:
        raise SystemExit('R64 6th/6 Flush regression escaped: ' + label)

# R62 USER_RUNTIME_VERIFIED: ordinal 4th/5th were single and tracked
# vehicles through head motion only when the exact D3DXSprite FVF 0x142
# DrawIndexedPrimitive owner existed. The R84 refactor silently removed
# this path and retained only external F11 ImGui XYZ handling; that is
# not an equivalent renderer. Pin the historical function and dispatch.
def check_r62_hmd_fixed_function_owner(source):
    owner = function_body(source,
                          'HRESULT R62TryFixedFunctionSpriteStereo(')
    for marker in (
        'type != D3DPT_TRIANGLELIST',
        'CorroboratesProjectedWorldMarker(',
        'CorroboratesHud(',
        'if (!projected && !hud)',
        'CurrentVertexShaderIdentity.load(',
        'device->GetVertexShader(&shader)',
        'const HRESULT fvfHr = device->GetFVF(&fvf);',
        'FAILED(fvfHr) || fvf != 0x00000142u',
        'R30ConfigureXyzrhwWorldEffect(',
        'state.projectedDeltaX[eye]',
        'state.hudWorldLockValid',
        'R30ExecuteXyzrhwStereo(',
        'SetTransform(\n                    D3DTS_PROJECTION, &originalProjection)',
        'R30ArmSafeFallback();',
    ):
        require(marker, owner, 'R62 HMD-confirmed exact FVF 0x142 owner')
    draw = function_body(source, 'HRESULT __stdcall DrawIndexedPrimitiveDestR30(')
    require_order(draw, 'F11 before exact R62 before XYZRHW indexed fallback',
                  'R30TryExternalImGuiIndexed(',
                  'R62TryFixedFunctionSpriteIndexed(',
                  'R30TryXyzrhwIndexedPrimitiveVB(')
    require('if (fixedFnSprite != E_NOTIMPL)', draw,
            'R62 stereo result must stop fallback duplicate draw')

check_r62_hmd_fixed_function_owner(r30)
for label, bad in (
    ('lost R62 dispatch',
     r30.replace('R62TryFixedFunctionSpriteIndexed(\n                    device',
                 'R62FixedFunctionRemoved(\n                    device', 1)),
    ('lost exact FVF gate',
     r30.replace('fvf != 0x00000142u', 'fvf != 0u', 1)),
    ('lost original projection restore',
     r30.replace('SetTransform(\n                    D3DTS_PROJECTION, &originalProjection)',
                 'SetTransform(\n                    D3DTS_PROJECTION, nullptr)', 1)),
):
    if bad == r30:
        raise SystemExit('R62 mutation did not change source: ' + label)
    try:
        check_r62_hmd_fixed_function_owner(bad)
    except SystemExit:
        pass
    else:
        raise SystemExit('R62 HMD regression mutation survived: ' + label)

# XMT loader: a corrupt/late XPR0 pointer must not read outside the XMT
# system-memory block or overflow on pointer addition. This is a source
# bounds fix; it cannot prove missing car/selector DDS pixels are resolved.
def check_xmt_loader_guard(source):
    body = function_body(source, 'static void LoadTextures_dest(')
    require_order(body, 'overflow-safe XPR0 entry validation',
                  'const auto blockAddr = reinterpret_cast<std::uintptr_t>(block);',
                  'const auto entryAddr = reinterpret_cast<std::uintptr_t>(entry);',
                  'block && entry && blockSize >= XPR0EntrySize',
                  'entryAddr >= blockAddr',
                  'entryAddr - blockAddr <= blockSize - XPR0EntrySize',
                  'textureIdx = *reinterpret_cast<uint32_t*>(head + 8)')
    if 'entry + XPR0EntrySize <= block + blockSize' in body:
        raise SystemExit('P0 XMT guard regressed to undefined raw pointer range comparison')
    require('skipping its remaining textures', body,
            'corrupt/late XMT remains crash-safe instead of dereferenced')

def check_xmt_loader_atomic_install(source):
    scope = source[source.index('class FixFileLoadRace'):
                   source.index('class FileLoadSliceEndsEarly')]
    # Hook declarations contain = {} before apply(); check only after the
    # actual installed-hook conjunction, not the class-wide declarations.
    install = scope[scope.index('const bool ok = ServiceRequest_hook &&'):]
    require_order(install, 'XMT race hook rollback on partial install',
                  'const bool ok = ServiceRequest_hook && ServiceRequestMoveDone_hook &&',
                  'if (!ok)', 'ServiceRequest_hook = {};',
                  'ServiceRequestMoveDone_hook = {};', 'sumo_fread_hook = {};',
                  'sumo_fread_finished_hook = {};', 'LoadTextures_hook = {};',
                  'return ok;')

check_xmt_loader_atomic_install(bugfixes)
for label, old, changed in (
    ('loader missing matching unlock rollback', 'ServiceRequestMoveDone_hook = {};',
     'ServiceRequestMoveDone_hook = ServiceRequestMoveDone_hook;'),
    ('loader partial XMT hook retained', 'LoadTextures_hook = {};',
     'LoadTextures_hook = LoadTextures_hook;'),
):
    try:
        check_xmt_loader_atomic_install(bugfixes.replace('\t\t\t' + old, '\t\t\t' + changed, 1))
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 XMT loader hook rollback mutation survived: ' + label)

check_xmt_loader_guard(bugfixes)
for label, old, changed in (
    ('missing minimum block length', 'blockSize >= XPR0EntrySize', 'blockSize != 0'),
    ('overrun allowed', 'entryAddr - blockAddr <= blockSize - XPR0EntrySize',
     'entryAddr - blockAddr <= blockSize'),
    ('missing fallback skip', 'textureIdx = *reinterpret_cast<uint32_t*>(head + 8)',
     'textureIdx = textureIdx'),
):
    try:
        check_xmt_loader_guard(bugfixes.replace(old, changed, 1))
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 XMT overflow guard mutation survived: ' + label)

# P0 F11 fork integration: upstream Dear ImGui DX9 is XYZ+orthographic and
# cannot enter R30's XYZRHW/VS owners directly. Preserve the current guarded
# finite plane, bilateral FOV fallback, scissor and full state restoration.
def check_f11_xyz_owner(source):
    prepare = ' '.join(function_body(source, 'bool R30PrepareExternalImGuiProjection(').split())
    draw = function_body(source, 'HRESULT R30TryExternalImGuiIndexed(')
    indexed = function_body(source, 'HRESULT __stdcall DrawIndexedPrimitiveDestR30(')
    world = function_body(source[source.rindex('bool R30ConfigureXyzrhwWorldEffect('):],
                          'bool R30ConfigureXyzrhwWorldEffect(')
    execute = function_body(source, 'HRESULT R30ExecuteXyzrhwStereo(')
    for token in (
        'ExternalOverlaySemanticDepth == 0',
        'RenderScope::ScreenOverlay2D',
        'D3DFVF_XYZ',
        'D3DFVF_DIFFUSE',
        'D3DFVF_TEX1',
        'GetTransform(D3DTS_PROJECTION',
        'stockProjection._34',
        'stockProjection._44',
        'const bool finiteWorldLock = R30ConfigureXyzrhwWorldEffect( device, nullptr, 0, 0, state, nullptr) && state.hudWorldLockValid;',
        'if (!finiteWorldLock)',
        'if (finiteWorldLock)',
        'projected = MultiplyMatrix(stockProjection, clipMap);',
        'clipMap._14 = state.hudClipW[eye][0];',
        'clipMap._24 = state.hudClipW[eye][1];',
        'clipMap._44 = state.hudClipW[eye][2];',
        'OutRunVRF11Screen2D::Build(bounds, f11Affine)',
        'stockProjection.m[row][0] * f11Affine[eye].scaleX',
        'stockProjection.m[row][1] * f11Affine[eye].scaleY',
        'w * f11Affine[eye].offsetX',
        'w * f11Affine[eye].offsetY',
        'projected.m[row][3]',
        'eyeScissors[eye]',
        'FrameHadWorldStereo',
    ):
        require(token, prepare, 'F11 scoped finite projection and bilateral FOV fallback')
    if 'GetLatchedHeadInverse(' in prepare or 'R30BuildHudPlaneCoefficients(state, false)' in prepare:
        raise SystemExit('P0 F11 regression: bypassed shared projection owner')
    for token in (
        'R30CaptureSkyGlowSceneBeforeHud(device)',
        'device->SetTransform(',
        'D3DTS_PROJECTION, &eyeProjection[eye]',
        'device->SetScissorRect(&eyeScissors[eye])',
        'RestoreRightPassState(device,',
        'restoreRaster()',
        'R30ArmSafeFallback()',
        'OutRunVR::StereoFailureRightDrawFailed',
    ):
        require(token, draw, 'F11 eye-specific draw and complete state restoration')
    require_order(draw, 'F11 left/right render ordering',
                  'if (!setEye(0))', 'const HRESULT leftHr = draw();',
                  'rightHr = draw();', 'RestoreRightPassState(device,')
    require('R30TryExternalImGuiIndexed(', indexed,
            'F11 owner must be reached from actual indexed draw')
    require('if (externalImGui != E_NOTIMPL)', indexed,
            'F11 owner result must bypass stock R26')
    require('R30BuildHudPlaneCoefficients(state, !externalF11)', world,
            'regular game sprites must retain the configured HudScale')
    require('const bool externalF11 =', world, 'finite plane isolates external overlay scale')
    require('semanticOverlay2D;', world, 'finite plane external scale requires overlay semantics')
    require('R30XyzrhwLooksLikeHudPlane(', world,
            'untagged flat RHW=1 world evidence must be checked')
    require('state.worldEvidenceAuthoritative', world,
            'unknown flat world draws must lack authoritative host evidence')
    require('if (state.worldEvidenceAuthoritative)', execute,
            'only authoritative world draws may mark host stereo readiness')
    for token in (
        'R30TotalShadowBudgetBytes',
        'R30ShadowReservedBytes',
        'ExternalOverlaySemanticDepth == 0',
    ):
        require(token, source, 'CPU shadows bounded and external ImGui excluded')

check_f11_xyz_owner(r30)
for path in ("'external/imgui'", "'.gitmodules'"):
    if hud_inspector_workflow.count(path) < 2:
        raise SystemExit(
            f'P0 F11 drift: pinned ImGui dependency missing from Inspector push/PR: {path}')
    require(path, dx9ex_active_workflow, 'DX9Ex Active watches ImGui gitlink')
    require(path, read('.github/workflows/dx9ex-fullsource-impact-review.yml'),
            'fullsource CI watches ImGui gitlink')
require('external/imgui/backends/imgui_impl_dx9.cpp',
        read('cmake.toml'), 'pinned upstream Dear ImGui actually compiles into game')

# Fault injection is six *different* single-step source regressions, not the
# obsolete 1000/5000 unchanged-source static repetitions.
for label, needle in (
    ('broad external scope', 'ExternalOverlaySemanticDepth == 0'),
    ('XYZ vertex gate', 'D3DFVF_XYZ'),
    ('per-eye scissor', 'device->SetScissorRect(&eyeScissors[eye])'),
    ('F11 finite projection', 'projected = MultiplyMatrix(stockProjection, clipMap);'),
    ('F11 eye affine', 'OutRunVRF11Screen2D::Build(bounds, f11Affine)'),
    ('game sprite scale isolation', 'R30BuildHudPlaneCoefficients(state, !externalF11)'),
    ('host world authority', 'if (state.worldEvidenceAuthoritative)'),
    ('global shadow budget', 'R30TotalShadowBudgetBytes'),
):
    if needle not in r30:
        raise SystemExit(f'P0 F11 negative setup missing {label}')
    broken = r30.replace(needle, '/* injected ' + label + ' regression */')
    try:
        check_f11_xyz_owner(broken)
    except SystemExit:
        pass
    else:
        raise SystemExit(f'P0 F11 fault injection was not caught: {label}')

# Exact historical producer inventory recovered from upstream + R65-R74/R73-era work.
for token in [
    '0xBB0FB','0xBB133','0xBB16C','0xBB1A5',
    '0xBB21F','0xBB241','0xBB271','0xBB2BC','0xBB2D0',
    '0xE358B','0xE35A3','0xE35CC','0xE35F7',
    '0xE481B','0xE4833','0xE485C','0xE4887',
    '0xEC24C','0xEC277','0xED4D4','0xED7A3',
    '0x460F1','0x463D6','0x46410','0x97BB7','0x97DA7',
    '0xBB796','0x2C808','0x2C9DB',
]:
    require(token, ui, 'historical exact HUD producer inventory')

for token in [
    'HUD_RANK','HUD_GEAR_REV','HUD_TIME_ATTACK','HUD_GOAL_TIME',
    'HUD_RIVAL','HUD_GHOST','WORLD_RIVAL_MARKER','WORLD_HEART',
]:
    require(token, hud, 'semantic baseline family')

# Canonical EXE closure for rank/rival marker producers.
# The source already routes these exact call sites through projected/world
# marker ownership, but the binary contract must also prove each CALL target.
# This prevents a matching source literal from masking canonical-EXE drift.
for contract_id, rva in (
    ('VR-EXE-RANK-MARKER-SPRANI-BB0FB', '0x000BB0FB'),
    ('VR-EXE-RANK-MARKER-SPRANI-BB133', '0x000BB133'),
    ('VR-EXE-RANK-MARKER-SPRANI-BB16C', '0x000BB16C'),
    ('VR-EXE-RANK-MARKER-SPRANI-BB1A5', '0x000BB1A5'),
    ('VR-EXE-RANK-MARKER-CLIP-BB21F', '0x000BB21F'),
    ('VR-EXE-RANK-MARKER-CLIP-BB241', '0x000BB241'),
    ('VR-EXE-RANK-MARKER-CLIP-BB271', '0x000BB271'),
    ('VR-EXE-RANK-MARKER-CLIP-BB2BC', '0x000BB2BC'),
    ('VR-EXE-RANK-MARKER-CLIP-BB2D0', '0x000BB2D0'),
    ('VR-EXE-RIVAL-MARKER-SPRANI-BB796', '0x000BB796'),
    ('VR-EXE-RANK-SUB-SCREEN-HUD-BEB98', '0x000BEB98'),
    ('VR-EXE-RANK-SUB-SCREEN-HUD-BED83', '0x000BED83'),
    ('VR-EXE-RANK-SUB-SCREEN-HUD-BED9E', '0x000BED9E'),
    ('VR-EXE-RANK-SUB-SCREEN-HUD-BEDAE', '0x000BEDAE'),
):
    require(contract_id, binary_contract, 'canonical rank/rival direct-CALL contract')
    require(rva, binary_contract, 'canonical rank/rival direct-CALL RVA')
require('RankMarker_SpraniCalls', ui, 'exact 1st-3rd rank marker sprani producer set')
require('RankMarker_ClipSpriteCalls', ui, 'exact 4th+ rank marker clip producer set')
require('RivalMarker_SpraniCall', ui, 'exact rival marker sprani producer')
require('RankMarkerSubScreenHudCalls', ui, 'exact screen-HUD sub_4BAD20 caller set')

# Canonical EXE closure for option/menu arrow clip producers.
# These exact historical calls were already routed to SCREEN_HUD, but until
# now only their source literals were guarded. Pin the original executable
# CALL bytes too so menu-arrow ownership cannot silently drift to another
# producer while still satisfying the source-only inventory.
for contract_id, rva in (
    ('VR-EXE-OPTION-ARROW-CLIP-E358B', '0x000E358B'),
    ('VR-EXE-OPTION-ARROW-CLIP-E35A3', '0x000E35A3'),
    ('VR-EXE-OPTION-ARROW-CLIP-E35CC', '0x000E35CC'),
    ('VR-EXE-OPTION-ARROW-CLIP-E35F7', '0x000E35F7'),
    ('VR-EXE-OPTION-ARROW-CLIP-E481B', '0x000E481B'),
    ('VR-EXE-OPTION-ARROW-CLIP-E4833', '0x000E4833'),
    ('VR-EXE-OPTION-ARROW-CLIP-E485C', '0x000E485C'),
    ('VR-EXE-OPTION-ARROW-CLIP-E4887', '0x000E4887'),
    ('VR-EXE-OPTION-ARROW-CLIP-EC24C', '0x000EC24C'),
    ('VR-EXE-OPTION-ARROW-CLIP-EC277', '0x000EC277'),
    ('VR-EXE-OPTION-ARROW-CLIP-ED4D4', '0x000ED4D4'),
    ('VR-EXE-OPTION-ARROW-CLIP-ED7A3', '0x000ED7A3'),
):
    require(contract_id, binary_contract, 'canonical option/menu arrow direct-CALL contract')
    require(rva, binary_contract, 'canonical option/menu arrow direct-CALL RVA')
require('OptionArrow_ClipSpriteCalls', ui, 'exact option/menu arrow producer set')
require('ExactScreenHud_putClipSprite', ui, 'option/menu arrow SCREEN_HUD route')

# Canonical executable closure for the DispRank/POSITION HUD family.
# These eight right-side put_clip_sprite producers cover the on-screen rank
# digits/position family that regressed to doubled/head-following in 00519.
# Pin the actual CALL bytes before relying on the ScreenHud wrapper list.
for contract_id, rva in (
    ('VR-EXE-DISPRANK-CLIP-B9F3A', '0x000B9F3A'),
    ('VR-EXE-DISPRANK-CLIP-B9F5E', '0x000B9F5E'),
    ('VR-EXE-DISPRANK-CLIP-B9F81', '0x000B9F81'),
    ('VR-EXE-DISPRANK-CLIP-B9FD0', '0x000B9FD0'),
    ('VR-EXE-DISPRANK-CLIP-B9FFC', '0x000B9FFC'),
    ('VR-EXE-DISPRANK-CLIP-BA01E', '0x000BA01E'),
    ('VR-EXE-DISPRANK-CLIP-BA035', '0x000BA035'),
    ('VR-EXE-DISPRANK-CLIP-BA052', '0x000BA052'),
):
    require(contract_id, binary_contract,
            'canonical DispRank direct-CALL contract')
    require(rva, binary_contract,
            'canonical DispRank direct-CALL RVA')
require('ExactScreenHudRight_ClipSpriteCalls', ui,
        'DispRank right-side ScreenHud producer set')
require('ExactScreenHudRight_putClipSprite', ui,
        'DispRank right-side ScreenHud wrapper')

# Canonical executable closure for the three legacy R65-R74/R73-era
# ScreenHud clip bridges that were restored during the refactor-divergence
# recovery. These source literals previously had no pinned EXE byte contract.
for contract_id, rva in (
    ('VR-EXE-LEGACY-SCREENHUD-CLIP-460F1', '0x000460F1'),
    ('VR-EXE-LEGACY-SCREENHUD-CLIP-463D6', '0x000463D6'),
    ('VR-EXE-LEGACY-SCREENHUD-CLIP-46410', '0x00046410'),
):
    require(contract_id, binary_contract,
            'canonical legacy ScreenHud direct-CALL contract')
    require(rva, binary_contract,
            'canonical legacy ScreenHud direct-CALL RVA')
require('ExactScreenHud_ClipSpriteCalls', ui,
        'legacy ScreenHud clip producer set')
require('ExactScreenHud_putClipSprite', ui,
        'legacy ScreenHud exact producer wrapper')

# Canonical executable closure for the remaining direct SCREEN_HUD clip producers.
# This closes the source-only gap for REV/gear, C2C warning/slipstream,
# Ghost/You/Diff and the pre-result TimeAttack calls. All are exact canonical
# put_clip_sprite CALLs already routed through the dedicated ScreenHud wrappers.
for contract_id, rva in (
    ('VR-EXE-GEAR-REV-CLIP-B9096', '0x000B9096'),
    ('VR-EXE-GEAR-REV-CLIP-B90B3', '0x000B90B3'),
    ('VR-EXE-SLIPSTREAM-CLIP-BD32E', '0x000BD32E'),
    ('VR-EXE-GF-WARNING-CLIP-BD397', '0x000BD397'),
    ('VR-EXE-GF-WARNING-CLIP-BD414', '0x000BD414'),
    ('VR-EXE-GF-WARNING-CLIP-BD472', '0x000BD472'),
    ('VR-EXE-GHOST-CLIP-BDB0E', '0x000BDB0E'),
    ('VR-EXE-GHOST-CLIP-BDB2D', '0x000BDB2D'),
    ('VR-EXE-GHOST-CLIP-BDB4C', '0x000BDB4C'),
    ('VR-EXE-GHOST-CLIP-BDB8E', '0x000BDB8E'),
    ('VR-EXE-TIMEATTACK-CLIP-BE311', '0x000BE311'),
    ('VR-EXE-TIMEATTACK-CLIP-BE343', '0x000BE343'),
    ('VR-EXE-TIMEATTACK-CLIP-BE3E3', '0x000BE3E3'),
    ('VR-EXE-TIMEATTACK-CLIP-BE424', '0x000BE424'),
    ('VR-EXE-TIMEATTACK-CLIP-BE45D', '0x000BE45D'),
):
    require(contract_id, binary_contract,
            'canonical remaining ScreenHud direct-CALL contract')
    require(rva, binary_contract,
            'canonical remaining ScreenHud direct-CALL RVA')
require('ExactScreenHud_ClipSpriteCalls', ui,
        'Ghost/TimeAttack generic ScreenHud producer set')
require('ExactScreenHudRight_ClipSpriteCalls', ui,
        'C2C warning/slipstream right-side ScreenHud producer set')
require('ExactScreenHudLeft_ClipSpriteCalls', ui,
        'REV/gear left-side ScreenHud producer set')
require('ExactScreenHud_putClipSprite', ui,
        'generic exact ScreenHud wrapper')
require('ExactScreenHudRight_putClipSprite', ui,
        'right-side exact ScreenHud wrapper')
require('ExactScreenHudLeft_putClipSprite', ui,
        'left-side exact ScreenHud wrapper')

# Canonical executable closure for TimeAttack/checkpoint/goal/result HUD.
# These 15 right-side put_clip_sprite producers are the historical UIScaling
# handoff restored after the doubled/head-following +TIME/result regression.
# Pin their actual EXE CALL bytes so source-only call lists cannot mask drift.
for contract_id, rva in (
    ('VR-EXE-TIMEATTACK-RESULT-CLIP-BE5CD', '0x000BE5CD'),
    ('VR-EXE-TIMEATTACK-RESULT-CLIP-BE603', '0x000BE603'),
    ('VR-EXE-TIMEATTACK-RESULT-CLIP-BE633', '0x000BE633'),
    ('VR-EXE-TIMEATTACK-RESULT-CLIP-BE66D', '0x000BE66D'),
    ('VR-EXE-TIMEATTACK-RESULT-CLIP-BE690', '0x000BE690'),
    ('VR-EXE-TIMEATTACK-RESULT-CLIP-BE6B5', '0x000BE6B5'),
    ('VR-EXE-TIMEATTACK-RESULT-CLIP-BE6D5', '0x000BE6D5'),
    ('VR-EXE-TIMEATTACK-RESULT-CLIP-BE7E8', '0x000BE7E8'),
    ('VR-EXE-TIMEATTACK-RESULT-CLIP-BE802', '0x000BE802'),
    ('VR-EXE-TIMEATTACK-RESULT-CLIP-BE81C', '0x000BE81C'),
    ('VR-EXE-TIMEATTACK-RESULT-CLIP-BE8D8', '0x000BE8D8'),
    ('VR-EXE-TIMEATTACK-RESULT-CLIP-BE915', '0x000BE915'),
    ('VR-EXE-TIMEATTACK-RESULT-CLIP-BE94A', '0x000BE94A'),
    ('VR-EXE-TIMEATTACK-RESULT-CLIP-BE97A', '0x000BE97A'),
    ('VR-EXE-TIMEATTACK-RESULT-CLIP-BE9A3', '0x000BE9A3'),
):
    require(contract_id, binary_contract,
            'canonical TimeAttack/result direct-CALL contract')
    require(rva, binary_contract,
            'canonical TimeAttack/result direct-CALL RVA')
require('ExactScreenHudRight_ClipSpriteCalls', ui,
        'TimeAttack/result right-side ScreenHud producer set')
require('ExactScreenHudRight_putClipSprite', ui,
        'TimeAttack/result right-side ScreenHud wrapper')

# Canonical disassembly proves 38 direct put_clip_sprite SCREEN_HUD calls.
# Keep those call sites exact and avoid a hot-path runtime stack walk.
for token in [
    '0xB9096','0xB90B3',
    '0xB9F3A','0xB9F5E','0xB9F81','0xB9FD0',
    '0xB9FFC','0xBA01E','0xBA035','0xBA052',
    '0xBD32E','0xBD397','0xBD414','0xBD472',
    '0xBDB0E','0xBDB2D','0xBDB4C','0xBDB8E',
    '0xBE311','0xBE343','0xBE3E3','0xBE424','0xBE45D',
    '0xBE5CD','0xBE603','0xBE633','0xBE66D','0xBE690',
    '0xBE6B5','0xBE6D5','0xBE7E8','0xBE802','0xBE81C',
    '0xBE8D8','0xBE915','0xBE94A','0xBE97A','0xBE9A3',
]:
    require(token, ui, 'canonical SCREEN_HUD put_clip_sprite call site')
require('ExactScreenHudRight_ClipSpriteCalls', ui, 'right-side SCREEN_HUD producer set')
require('ExactScreenHudLeft_ClipSpriteCalls', ui, 'left-side SCREEN_HUD producer set')
require('ExactScreenHudRight_putClipSprite', ui, 'right-side exact producer wrapper')
require('ExactScreenHudLeft_putClipSprite', ui, 'left-side exact producer wrapper')
for token in ['0xBEB98','0xBED83','0xBED9E','0xBEDAE']:
    require(token, ui, 'canonical NaviPub -> sub_4BAD20 SCREEN_HUD call site')
require('RankMarkerSubScreenHudCall', ui, 'NaviPub exact sub_4BAD20 screen ownership predicate')
require('RankMarkerSubSemanticDest', ui, 'sub_4BAD20 caller semantic wrapper')
# A positively captured original car Calc3D2D anchor is more specific
# than a broad NaviPub wrapper. The 2026-10-21 rank repair explicitly
# preserved the world route for valid car-depth evidence, and only uses the
# original screen HUD when that evidence is absent. The old guard inverted
# this precedence and rejected the intentionally repaired active renderer.
rank_sprani = function_body(ui, 'static int __cdecl RankMarker_sprani(')
require_order(
    rank_sprani, 'valid per-car anchor must survive NaviPub; missing anchor stays ScreenHud',
    'const auto projectedAnchor = RankMarkerProjectedInfo;',
    'if (RankMarkerSubScreenHudDepth != 0 &&',
    '!projectedAnchor.valid)',
    'RenderScope::ScreenHud',
    'const bool projected = projectedAnchor.valid;'
)
rank_clip = function_body(ui, 'static int __cdecl RankMarker_putClipSprite(')
require_order(
    rank_clip, 'valid per-car rank digits must survive NaviPub screen scope',
    'const auto projectedAnchor = RankMarkerProjectedInfo;',
    'const bool projected = projectedAnchor.valid;',
    'const bool screenHud =',
    'RankMarkerSubScreenHudDepth != 0 && !projected;',
    'RenderScope::ScreenHud',
    'RenderScope::ProjectedWorldMarker2D',
    'RenderScope::WorldBillboard',
    'TagAppendedNodes(tailsBefore, scope,'
)
for navipub in (False, True):
    for anchored in (False, True):
        screen_hud = navipub and not anchored
        assert not (screen_hud and anchored), '3D car depth must not become screen HUD'
        assert not screen_hud if anchored else (screen_hud == navipub)
for label, body in (
    ('4th+ multi-digit car mark', rank_clip),
    ('menu/result clip', function_body(ui, 'static int ExactScreenHud_putClipSpriteOwned(')),
):
    require('TagAppendedNodes(tailsBefore,', body,
            label + ' must tag every emitted sprite sibling')
    require('Game::SpritePriorityCount', body,
            label + ' must trace every priority queue')
rank_group = function_body(ui, 'static int __cdecl RankMarkerSub_dest(')
require_order(
    rank_group, 'old car anchor cannot survive across separate sub_4BAD20 invocations',
    'RankMarkerProjectedInfo = {};',
    '++RankMarkerSubActiveDepth;',
    'RankMarkerSub_hk.call<int>(arg)',
    '--RankMarkerSubActiveDepth;',
    'RankMarkerProjectedInfo = saved;'
)
require('RankMarkerSub_hk = safetyhook::create_inline(',
        ui, 'full original rank function entry now scopes each car')
rival_producer = function_body(ui, 'static int __cdecl RivalMarker_sprani(')
require_order(
    rival_producer, 'rival anchor captured from BB6F5 must be consumed once at BB796',
    'const auto projectedAnchor = RivalMarkerProjectedInfo;',
    'RivalMarkerProjectedInfo = {};',
    'TagAppendedNodes('
)
calc_producer = function_body(ui, 'static void Calc3D2D_dest(')
require('RankMarkerSubScreenHudDepth == 0', calc_producer,
        'NaviPub screen-HUD Calc3D2D must not overwrite world car anchor')

# The source-tested R57_06 and R62 car marker recovered its anchor at the
# original ordinal Calc3D2D E8 0xBAEE2. B HUD traces from b913ef69
# saw actual rank draw and 0 projected anchors. Demand an exact call-edge
# wrapper; no reliance on incidental _ReturnAddress() from inline trampoline.
def verify_rank_exact_calc_edge(source):
    body = function_body(source, 'static void __cdecl Calc3D2D_OrdinalExactCall(')
    for needle in ('RankMarkerExactCalcEdge = true;',
                   'Calc3D2D_dest(a1, a2, in, out);',
                   'RankMarkerExactCalcEdge = previous;'):
        require(needle, body, 'R57/R62 ordinal exact CALL wrapper')
    calc = function_body(source, 'static void Calc3D2D_dest(')
    require('RankMarkerExactCalcEdge) &&', calc,
            'ordinal exact edge must grant rank projection')
    apply = function_body(source, 'bool apply() override')
    require('Module::exe_ptr(0xBAEE2), Calc3D2D_OrdinalExactCall',
            apply, 'original rank Calc3D2D E8 hook installed')
verify_rank_exact_calc_edge(ui)
for drop in ('RankMarkerExactCalcEdge = true;',
             'Module::exe_ptr(0xBAEE2), Calc3D2D_OrdinalExactCall'):
    corruption = ui.replace(drop, '/* missing R57 direct call */', 1)
    try:
        verify_rank_exact_calc_edge(corruption)
    except SystemExit:
        pass
    else:
        raise SystemExit('rank R57 exact edge regression survived')

# Four distinct deterministic regressions: do not repeat the same source
# contract 1,000/5,000 times.
def verify_marker_owner(source):
    rank_body = function_body(source, 'static int __cdecl RankMarkerSub_dest(')
    digit_body = function_body(source, 'static int __cdecl RankMarker_putClipSprite(')
    menu_body = function_body(source, 'static int ExactScreenHud_putClipSpriteOwned(')
    rival_body = function_body(source, 'static int __cdecl RivalMarker_sprani(')
    calc_body = function_body(source, 'static void Calc3D2D_dest(')
    require('RankMarkerProjectedInfo = {};', rank_body,
            'stale vehicle rank anchor at sub entry')
    require('TagAppendedNodes(tailsBefore, scope,', digit_body,
            'missing 4th+ all-node stereo semantic')
    require('TagAppendedNodes(tailsBefore,', menu_body,
            'missing menu all-node stereo semantic')
    require('RivalMarkerProjectedInfo = {};', rival_body,
            'stale rival anchor must be consumed')
    require('RankMarkerSubScreenHudDepth == 0', calc_body,
            'screen HUD overwrote world Calc3D2D')
verify_marker_owner(ui)
for label, token in (
    ('stale rank car', 'RankMarkerProjectedInfo = {};'),
    ('missing 4th+ digit children', 'TagAppendedNodes(tailsBefore, scope,'),
    ('missing menu arrow children', 'TagAppendedNodes(tailsBefore,'),
    ('stale rival car', 'RivalMarkerProjectedInfo = {};'),
):
    # Target each exact function, so mutation of another identical token cannot
    # accidentally make an invalid fixture look valid.
    targets = {
        'stale rank car': 'static int __cdecl RankMarkerSub_dest(',
        'missing 4th+ digit children': 'static int __cdecl RankMarker_putClipSprite(',
        'missing menu arrow children': 'static int ExactScreenHud_putClipSpriteOwned(',
        'stale rival car': 'static int __cdecl RivalMarker_sprani(',
    }
    target = targets[label]
    start = ui.index(target)
    brace = ui.index('{', start)
    depth = 0
    stop = None
    for j in range(brace, len(ui)):
        if ui[j] == '{':
            depth += 1
        elif ui[j] == '}':
            depth -= 1
            if depth == 0:
                stop = j
                break
    source_body = ui[brace:stop]
    if token not in source_body:
        raise SystemExit('P0 marker negative setup missing ' + label)
    altered = ui[:brace] + source_body.replace(
        token, '/* injected regression */', 1) + ui[stop:]
    try:
        verify_marker_owner(altered)
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 marker injection not caught: ' + label)

# Direct put_sprite_ex/put_sprite_ex2 producers cover the remaining exact semantic families
# (WORLD_HEART, C2C speech/hearts, etc.) without hot-path stack walking.
require('ClassifyDirectVrSpriteCaller', textures, 'direct sprite caller semantic classifier')
require('TagDirectVrSpriteNodes', textures, 'direct sprite node semantic publication')
require('OutRunVRHudSemantics::ClassifyCaller', textures, 'shared canonical semantic map')
require('RenderScope::ScreenHud', textures, 'direct screen-HUD scope')
require('RenderScope::WorldBillboard', textures, 'direct world-billboard scope')
if 'RtlCaptureStackBackTrace' in textures:
    raise SystemExit('P0 visual composition drift: runtime stack-walk HUD classification is forbidden')
direct_put = function_body(textures, 'static int __cdecl put_sprite_ex_dest(')
direct_put2 = function_body(textures, 'static int __cdecl put_sprite_ex2_dest(')
# A native put_sprite callback can toggle VR or reenter a queued/overlay
# producer. The entry mode and parent source must be captured before the
# original call and supplied to the post-call admission fence in both ABIs.
for hook, native in ((direct_put, 'put_sprite_ex'),
                     (direct_put2, 'put_sprite_ex2')):
    require_order(
        hook, native+' VR entry/exit semantic publication',
        'const bool vrEnabledAtEntry = Settings::VREnabled;',
        'const auto vrTailsBefore = SnapshotVrSpriteTails();',
        'const auto vrSourceBefore = OutRunVR::DirectSpriteSource::Capture();',
        'const int result = '+native+'.call<int>(a1, a2);',
        'TagDirectVrSpriteNodes(vrTailsBefore, returnAddress,',
        'vrSourceBefore, vrEnabledAtEntry);',
        'return result;'
    )

# Original exact HUD parent provenance must be snapshotted BEFORE the native
# producer and rechecked AFTER it. A broad return-RVA range alone cannot
# label the SpriteNode with an exact source token. The node still requires the
# bounded stable-priority-root reachability proof.
def check_direct_native_producer_bridge(source):
    first = function_body(source, 'static int __cdecl put_sprite_ex_dest(')
    second = function_body(source, 'static int __cdecl put_sprite_ex2_dest(')
    for function, native_name in ((first, 'put_sprite_ex.call<int>'),
                                  (second, 'put_sprite_ex2.call<int>')):
        require_order(function, 'exact native producer before/after fence',
                      'const bool vrEnabledAtEntry = Settings::VREnabled;',
                      'const auto vrSourceBefore = OutRunVR::DirectSpriteSource::Capture();',
                      'const int result = ' + native_name,
                      'TagDirectVrSpriteNodes(vrTailsBefore, returnAddress,',
                      'vrSourceBefore, vrEnabledAtEntry);')
    tag = function_body(source, 'static void TagDirectVrSpriteNodes(')
    require_order(tag, 'bounded exact tag publication',
                  'const auto sourceAfter = OutRunVR::DirectSpriteSource::Capture();',
                  'CanAdmitNativeDirectNodeTags(',
                  'ProvenScreenHudProducer(',
                  'FirstVerifiedAppendedNodeOnStableRoot(',
                  'RegisterSpriteNodeScope(')
    # Verify the *particular* native admission transaction rather than a
    # global substring: the new nested BA9D0 text bridge may separately
    # contain sourceBefore/sourceAfter. That independent match must never
    # let mutation of the primary entry/return fence escape.
    native_admission = tag.split('CanAdmitNativeDirectNodeTags(', 1)[1].split(';', 1)[0]
    for expected in ('vrEnabledAtEntry, Settings::VREnabled,',
                     'sourceBefore, sourceAfter))'):
        require(expected, native_admission, 'native entry/return admission')
    for expected in ('scope, sourceBefore, sourceAfter)',
                     'ProvenProjectedVehicleMarkerProducer(',
                     'projectedMarker = &sourceBefore.projectedMarker;',
                     'node, scope, producer, projectedMarker,',
                     'sourceBefore.registrationSerial);'):
        require(expected, tag, 'proven source token/marker must reach native SpriteNode')
    # Unclassified inner BA9D0 put_sprite may only inherit an E8-verified
    # text parent. Unknown indirect calls, +TIME, GOAL, rank and lens retain
    # native fallback and cannot borrow a generic HUD classifier.
    for expected in ('CanCarryExactHudTextAtUnknownCallsite(',
                     'ProvenScreenHudProducer(',
                     'scope = OutRunVR::GameSemantic::RenderScope::ScreenHud;'):
        require(expected, tag, 'bounded direct BA9D0 bridge')
    require('#include "vr/game/direct_sprite_source_provenance.hpp"',
            source, 'native exact HUD producer source header')

check_direct_native_producer_bridge(textures)
for case, altered in (
    ('lost entry snapshot', textures.replace(
        'const auto vrSourceBefore = OutRunVR::DirectSpriteSource::Capture();',
        'const auto vrSourceBefore = OutRunVR::DirectSpriteSource::Snapshot{};', 1)),
    ('lost producer token publication', textures.replace(
        'node, scope, producer, projectedMarker,',
        'node, scope, ProducerToken::None, projectedMarker,', 1)),
    ('lost projected marker publication', textures.replace(
        'node, scope, producer, projectedMarker,',
        'node, scope, producer, nullptr,', 1)),
    ('lost nested producer generation fence', textures.replace(
        'sourceBefore.registrationSerial);', '0);', 1)),
    ('lost native exit source proof', textures.replace(
        'scope, sourceBefore, sourceAfter)',
        'scope, sourceBefore, sourceBefore)', 1)),
    ('lost VR-entry admission proof', textures.replace(
        'vrEnabledAtEntry, Settings::VREnabled,',
        'Settings::VREnabled, Settings::VREnabled,', 1)),
    ('lost native VR-mode/source fence', textures.replace(
        'CanAdmitNativeDirectNodeTags(',
        'CanAlwaysAdmitNativeDirectNodeTags(', 1)),
    ('lost native return snapshot proof', textures.replace(
        'sourceBefore, sourceAfter))',
        'sourceBefore, sourceBefore))', 1)),
    ('lost exact text parent whitelist', textures.replace(
        'CanCarryExactHudTextAtUnknownCallsite(',
        'CanCarryEveryUnknownCaller(', 1)),
):
    if altered == textures:
        raise SystemExit('P0 native direct sprite regression target missing: ' + case)
    try:
        check_direct_native_producer_bridge(altered)
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 native direct sprite regression escaped: ' + case)

# 00519 observed projected semantic ownership but zero build attempts: XYZRHW needs an exact route.
require('projectedWorldMarker', r30, 'fixed-function projected marker state')
require('semanticProjectedWorld', r30, 'fixed-function projected marker classifier')
require('R57BuildProjectedMarkerDelta', r30, 'projected marker per-eye delta builder')
require('projectedDeltaX', r30, 'projected marker XYZRHW eye delta')
xy_body = function_body(r30, 'bool R30ConfigureXyzrhwWorldEffect(')
require_order(
    xy_body, 'projected marker must resolve exact payload before generic world classification',
    'if (semanticProjectedWorld)',
    'R57BuildProjectedMarkerDelta(',
    'state.projectedWorldMarker = true;',
    'if (semanticWorld)'
)
xy_transform = function_body(r30, 'bool R30TransformXyzrhwVertices(')
require_order(
    xy_transform, 'projected fixed-function transform must outrank generic world transform',
    'if (state.projectedWorldMarker)',
    'else if (state.worldEffect)'
)

# R71 had three exact synchronous Sumo_Printf parents, already byte-pinned.
# Their newly queued siblings must be tagged together, even if the two
# inner put_sprite_ex sites miss animations/masks. This is disjoint from R74.
def check_outrun_stage_printf_owner(src, contract):
    required = ((0x975EE, 'e8dd57f9ff'),
                (0x97727, 'e8a456f9ff'),
                (0x977FB, 'e8d055f9ff'))
    for rva, expected in required:
        matches = [x for x in contract if int(x['rva'], 16) == rva]
        if len(matches) != 1 or matches[0].get('expectedBytes') != expected:
            raise SystemExit('P0 missing original R71 Sumo call 0x%X' % rva)
        op = bytes.fromhex(expected)
        target = (rva + 5 + int.from_bytes(op[1:], 'little', signed=True)) & 0xffffffff
        if target != 0x2CDD0:
            raise SystemExit('P0 original R71 Sumo target drift at 0x%X' % rva)
        needle = '0x%X' % rva
        if not any(b.get('path') == 'src/hooks_uiscaling.cpp' and
                   b.get('needle') == needle for b in matches[0].get('sourceBindings', [])):
            raise SystemExit('P0 original R71 source binding missing at 0x%X' % rva)
        require(needle, src, 'original R71 exact Sumo call')

    enter = function_body(src, 'static void OutRunStagePrintfEnter(')
    leave = function_body(src, 'static void OutRunStagePrintfLeave(')
    require_order(enter, 'R71 call before queue snapshot',
                  'OutRunStagePrintfDepth++',
                  'OutRunStagePrintfBefore[p] = root ? root->tail_4 : nullptr;')
    require_order(leave, 'R71 CALL after all-child ScreenHud tag',
                  '--OutRunStagePrintfDepth != 0',
                  'TagAppendedNodes(OutRunStagePrintfBefore,',
                  'RenderScope::ScreenHud',
                  'OutRunStagePrintfBefore = {};')
    for marker in (
        'Settings::VRTelemetry',
        'after != OutRunStagePrintfBefore[p]',
        'TagAppendedNodes(OutRunStagePrintfBefore,',
        '++OutRunStagePrintfCompleted',
        '(hit & (hit - 1u)) == 0',
        'VR P0 STAGE PRINT SOURCE:',
    ):
        require(marker, leave, 'bounded +TIME exact parent evidence')
    if any(k in leave for k in ('SetTransform(', 'SetRenderState(',
                                    'Game::put_sprite_ex(')):
        raise SystemExit('P0 +TIME logging may not modify game rendering')
    apply = function_body(src, 'bool apply() override')
    require_order(apply, 'R71 exact installed parent CALL plus 5 cleanup',
                  'OutRunStagePrintfEnterHooks[i] = safetyhook::create_mid(',
                  'Module::exe_ptr(OutRunStagePrintfCalls[i])',
                  'OutRunStagePrintfLeaveHooks[i] = safetyhook::create_mid(',
                  'Module::exe_ptr(OutRunStagePrintfCalls[i] + 5)',
                  'if (!stageHookOk)',
                  'OutRunStagePrintfEnterHooks[i] = {};',
                  'OutRunStagePrintfLeaveHooks[i] = {};')

check_outrun_stage_printf_owner(ui, json.loads(binary_contract)['contracts'])
for label, old, bad in (
    ('R71 exact stage evidence lost', 'VR P0 STAGE PRINT SOURCE:',
     'VR P0 STAGE PRINT UNVERIFIED:'),
    ('R71 result children lost', 'TagAppendedNodes(OutRunStagePrintfBefore,',
     'TagAppendedNodes(OutRunStageIncorrectBefore,'),
    ('R71 midhook wrong return', 'Module::exe_ptr(OutRunStagePrintfCalls[i] + 5)',
     'Module::exe_ptr(OutRunStagePrintfCalls[i] + 4)'),
    ('R71 partial install rollback lost', 'OutRunStagePrintfLeaveHooks[i] = {};',
     'OutRunStagePrintfLeaveHooks[i] = OutRunStagePrintfLeaveHooks[i];'),
):
    try:
        check_outrun_stage_printf_owner(ui.replace(old, bad, 1),
                                        json.loads(binary_contract)['contracts'])
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 R71 Sumo negative mutation survived: ' + label)

# The 5868 Quest 3 hudtrace exposes 0xBAAEA (255 rows). The original R70
# and canonical EXE Inspector confirm this is the BA9D0 text producer's
# sprani child, alongside the 0xBAAA0 clip child. Exact-parent scope only.
def check_outrun_text_owner(source, contracts):
    for rva, expected, target, needle in (
        (0xBAAA0, 'e8db27f7ff', 0x2D280, 'OutRunHudTextClipCallRva = 0xBAAA0'),
        (0xBAAEA, 'e891eaf6ff', 0x29580, 'OutRunHudTextSpraniCallRva = 0xBAAEA'),
    ):
        found = [x for x in contracts if int(x['rva'], 16) == rva]
        if len(found) != 1:
            raise SystemExit('P0 missing/duplicate BA9D0 original EXE CALL %X' % rva)
        e = found[0]
        raw = e.get('expectedBytes', '')
        if e.get('signatureLength') != 5 or raw != expected:
            raise SystemExit('P0 original BA9D0 CALL bytes mismatch %X' % rva)
        op = bytes.fromhex(raw)
        if op[0] != 0xe8 or ((rva + 5 + int.from_bytes(op[1:], 'little', signed=True)) & 0xffffffff) != target:
            raise SystemExit('P0 original BA9D0 CALL target mismatch %X' % rva)
        if not any(b.get('path') == 'src/hooks_uiscaling.cpp' and b.get('needle') == needle
                   for b in e.get('sourceBindings', [])):
            raise SystemExit('P0 original BA9D0 child source binding missing %X' % rva)
        require(needle, source, 'exact BA9D0 child RVA source')

    parent = function_body(source, 'static void __cdecl OutRunHudTextProducer_dest(')
    require_order(parent, 'scope only E8-proven ScreenHud parents of BA9D0',
                  'const void* returnAddress = _ReturnAddress();',
                  'OutRunHudTextCallerRva(returnAddress)',
                  'OutRunVRHudSemantics::ClassifyDirectCallsite(caller,',
                  '*(reinterpret_cast<const std::uint8_t*>(returnAddress) - 5))',
                  'OutRunVRHudSemantics::UnknownInfo();',
                  'const bool previous = OutRunHudTextScreenHud;',
                  'const bool pauseFrameParent =',
                  'GameState::STATE_SMPAUSEMENU',
                  'CurrentRenderProducerToken() ==',
                  'ProducerToken::PauseFrameShell;',
                  'OutRunHudTextScreenHud = previous ||',
                  '(!pauseFrameParent &&',
                  'semantic.space == OutRunVRHudSemantics::SpacePolicy::ScreenHud);',
                  'if (Settings::VREnabled && !pauseFrameParent &&',
                  'OutRunHudTextProducerHook.call(',
                  'OutRunHudTextScreenHud = previous;')
    require('if (Settings::VREnabled && !pauseFrameParent &&\n'
            '                semantic.space == '
            'OutRunVRHudSemantics::SpacePolicy::ScreenHud)',
            parent, 'BA9D0 direct owner must retain exact pause-parent exclusion')
    for sig, original in (
        ('static int __cdecl OutRunHudText_clip(', 'Game::put_clip_sprite('),
        ('static int __cdecl OutRunHudText_sprani(', 'Game::sprani_play_ae_auth_alpha('),
    ):
        body = function_body(source, sig)
        require_order(body, sig + ' all-node ScreenHud ownership',
                      'if (!OutRunHudTextScreenHud)',
                      'std::array<SpriteNode*, Game::SpritePriorityCount> before{}, rootsBefore{};',
                      'rootsBefore[p] = root;',
                      'const int result = ' + original,
                      'TagAppendedNodes(before,',
                      'RenderScope::ScreenHud',
                      'nullptr, &rootsBefore);',
                      'return result;')
    install = function_body(source, 'bool apply() override')
    require_order(install, 'BA9D0 source-to-E8-child install',
                  'OutRunHudTextProducerHook = safetyhook::create_inline(',
                  'Module::exe_ptr(OutRunHudTextProducerRva)',
                  'if (OutRunHudTextProducerHook)',
                  'Module::exe_ptr(OutRunHudTextClipCallRva)',
                  'Module::exe_ptr(OutRunHudTextSpraniCallRva)')
    if 'ScopedProducerSemantic' in parent:
        raise SystemExit('P0 retired R70 API reintroduced')

check_outrun_text_owner(ui, json.loads(binary_contract)['contracts'])
for label, marker0, mutant in (
    ('parent classification bypass',
     'semantic.space == OutRunVRHudSemantics::SpacePolicy::ScreenHud);',
     'semantic.space != OutRunVRHudSemantics::SpacePolicy::ScreenHud);'),
    ('pause frame parent bypass',
     '(!pauseFrameParent &&',
     '(true &&'),
    ('pause frame token lost',
     'ProducerToken::PauseFrameShell;',
     'ProducerToken::None;'),
    ('direct pause guard bypass',
     'if (Settings::VREnabled && !pauseFrameParent &&\n'
     '                semantic.space == '
     'OutRunVRHudSemantics::SpacePolicy::ScreenHud)',
     'if (Settings::VREnabled && true &&\n'
     '                semantic.space == '
     'OutRunVRHudSemantics::SpacePolicy::ScreenHud)'),
    ('parent lost E8 gate',
     'OutRunVRHudSemantics::ClassifyDirectCallsite(caller,',
     'OutRunVRHudSemantics::ClassifyCaller(caller /* E8 check removed */,'),
    ('parent lost unknown fallback',
     'OutRunVRHudSemantics::UnknownInfo();',
     'OutRunVRHudSemantics::ClassifyCaller(caller);'),
    ('clip child no tag',
     'OutRunHudText_clip(', 'OutRunHudText_clip_untagged('),
    ('sprani child no tag',
     'OutRunHudText_sprani(', 'OutRunHudText_sprani_untagged('),
):
    if marker0 not in ui:
        raise SystemExit('P0 BA9D0 mutation fixture missing ' + label)
    try:
        check_outrun_text_owner(ui.replace(marker0, mutant, 1),
                               json.loads(binary_contract)['contracts'])
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 BA9D0 negative mutation survived: ' + label)

# Uploaded 5868 HMD evidence: a large queue-owned UI fraction was rendered
# and several rank producers ran, but the headset still shows duplicated
# and head-following HUD. Never build an eye HUD from GPU c64 already
# modified by world head/eye injection. Preserve verified rival pipeline.
def check_original_queue_wvp(source):
    func = function_body(source, 'bool R30GetRecentRawWvpForQueueSprite(')
    require_order(func, 'queued original game WVP identity',
                  'QueueRenderActive()',
                  'const auto scope =',
                  'CorroboratesScreenOverlay2D(scope)',
                  'CorroboratesProjectedWorldMarker(scope)',
                  'CurrentProjectedMarker() != nullptr',
                  'if (!screenOverlay && !projectedMarker)',
                  'GetLastRawGameWvpWrite(',
                  'GetCurrentShaderEpoch(',
                  'writeShader != currentShader',
                  'writeShaderSerial != currentShaderSerial',
                  'TopLevelDrawSerial() + 1u',
                  'R30ExactHudRawWvpDrawWindow')
    if 'ProducerToken::' in func or 'CurrentQueueProducerToken' in func:
        raise SystemExit('P0 queue WVP must never infer render classification from diagnostic tokens')
    build = function_body(source, 'bool R30BuildScreenSpaceEyeConstants(')
    require_order(build, 'queue screen overlay original WVP before eye transform',
                  'screenKind == R30ScreenSpaceKind::ScreenOverlay2D)',
                  'R44GetOwnedRawOverlayWvp(original)',
                  'R30GetRecentRawWvpForQueueSprite(original)',
                  'GetVertexShaderConstantF(',
                  'R30BuildEyeAffine(stereo, eyeScale, eyeOffset)')
    if not re.search(r'else if\s*\(screenKind ==\s*'
                     r'R30ScreenSpaceKind::ProjectedWorldMarker2D\)\s*\{'
                     r'[^{}]*if\s*\(!R30GetRecentRawWvpForQueueSprite\(original\)\)'
                     r'\s*return false;', build, re.S):
        raise SystemExit('P0 projected rank must reject head-injected live c64 after raw WVP expiry')
    if not re.search(r'else if\s*\(screenKind == R30ScreenSpaceKind::ScreenOverlay2D\s*\)', build):
        raise SystemExit('P0 screen overlay lacks original WVP recovery')
    if not re.search(r'!R30GetRecentRawWvpForQueueSprite\(original\)\)\s*return false;', build):
        raise SystemExit('P0 queue overlay must reject unproven original WVP')

check_original_queue_wvp(r30)
for label, old, bad in (
    ('queue scope disabled', 'QueueRenderActive()', 'false'),
    ('queue overlay scope unproven', 'CorroboratesScreenOverlay2D(scope)', 'CorroboratesWorld(scope)'),
    ('projected anchor unproven', 'CurrentProjectedMarker() != nullptr', 'true'),
    ('shader serial drift accepted', 'writeShaderSerial != currentShaderSerial',
     'writeShaderSerial == currentShaderSerial'),
    ('original WVP age unbounded', 'currentDraw - writeDrawSerial <= R30ExactHudRawWvpDrawWindow',
     'currentDraw - writeDrawSerial <= UINT64_MAX'),
):
    start = r30.index('bool R30GetRecentRawWvpForQueueSprite(')
    stop = r30.index('bool R30ExactSceneEffectScope()', start)
    scoped = r30[start:stop]
    if old not in scoped:
        raise SystemExit('P0 queue WVP negative setup missing ' + label)
    mutated = r30[:start] + scoped.replace(old, bad, 1) + r30[stop:]
    try:
        check_original_queue_wvp(mutated)
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 queue original WVP regression survived: ' + label)

# Runtime 5868 Quest3: generic queued 2D sprites and projected rank digits
# may not read already head-injected c64 and apply R30 head correction twice.
# The original 12-draw ownership is preserved where it succeeds; extending
# it to 128 draws still requires exact queue scope plus same shader epoch.
def verify_raw_queue_wvp_owner(source):
    raw = function_body(source, 'bool R30GetRecentRawWvpForQueueSprite(')
    require_order(raw, 'original raw queue c64 bounded to actual game shader',
                  'QueueRenderActive()', 'CorroboratesScreenOverlay2D(scope)',
                  'CorroboratesProjectedWorldMarker(scope)',
                  'GetLastRawGameWvpWrite(', 'GetCurrentShaderEpoch(')
    require('currentDraw - writeDrawSerial <= R30ExactHudRawWvpDrawWindow', raw,
            'prevent cross-frame unbounded queue c64 reuse')
    require('writeShader != currentShader ||', raw,
            'raw source shader must match active GPU shader')
    builder = function_body(source, 'bool R30BuildScreenSpaceEyeConstants(')
    # Ignore initial kind enumeration: only test actual fallback branch order.
    branch = builder[builder.index('if (!R44GetOwnedRawOverlayWvp(original)'):]
    if not re.search(r'else if\s*\(screenKind == R30ScreenSpaceKind::ScreenOverlay2D\)'
                     r'\s*\{[^{}]*R30GetRecentRawWvpForQueueSprite\(original\)', branch, re.S):
        raise SystemExit('P0 queued 2D HUD must consume original game c64')
    if not re.search(r'else if\s*\(screenKind ==\s*'
                     r'R30ScreenSpaceKind::ProjectedWorldMarker2D\)'
                     r'\s*\{[^{}]*if\s*\(!R30GetRecentRawWvpForQueueSprite\(original\)\)'
                     r'\s*return false;', branch, re.S):
        raise SystemExit('P0 vehicle rank must reject unowned live head c64')
    require('return false;', builder, 'reject unowned rank c64 retransform')
verify_raw_queue_wvp_owner(r30)
for label, before, after in (
    ('unproven projected rank c64',
     'else if (screenKind ==\n                        R30ScreenSpaceKind::ProjectedWorldMarker2D)\n                    {',
     'else if (screenKind ==\n                        R30ScreenSpaceKind::WorldBillboard)\n                    {'),
    ('missing queue same-shader gate',
     'writeShader != currentShader ||',
     'writeShader == currentShader ||'),
):
    if before not in r30:
        raise SystemExit('P0 RUNTIME_5868 owner negative input missing: ' + label)
    if label == 'missing queue same-shader gate':
        start = r30.index('bool R30GetRecentRawWvpForQueueSprite(')
        end = r30.index('bool R30ExactSceneEffectScope()', start)
        owned = r30[start:end]
        if before not in owned:
            raise SystemExit('P0 expected raw helper shader proof missing')
        modified = r30[:start] + owned.replace(before, after, 1) + r30[end:]
    else:
        modified = r30.replace(before, after, 1)
    try:
        verify_raw_queue_wvp_owner(modified)
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 RUNTIME_5868 rank/HUD raw WVP mutation survived: ' + label)

# Lens flare / SceneEffect is exact original-mod ownership, never a broad alpha heuristic.
require('RenderScope::SceneEffect', graphics, 'original Clr_SceneEffect semantic scope')
require('semanticSceneEffect', r30, 'exact SceneEffect classifier input')
require('R44GetOwnedRawOverlayWvp', r30, 'SceneEffect owned WVP evidence')
require('R44ClassifyOwnedOverlayMatrix', r30, 'SceneEffect spatial-vs-flat matrix proof')

# Restored base shadows are exact world geometry at three original-mod call sites.
for token in ['0x69EB4','0x6AC76','0x6B766']:
    require(token, graphics, 'original car-base-shadow call site')
require('ScopedRenderSemantic semantic(', graphics, 'car shadow exact world semantic scope')
require('RenderScope::WorldParticle', graphics, 'car shadow world ownership')

# The three upstream call sites converge on this exact world-space producer.
# Prevent a head-following/duplicated shadow caused by an expired semantic
# scope even when both text tokens still exist elsewhere in the source file.
def verify_contact_shadow_alpha(game_source, helper_source):
    body = function_body(game_source, 'static void __cdecl CalcPeraShadow(')
    helper = function_body(helper_source, 'inline bool ValidScaledAlpha(')
    # Keep the three original game producer sites, and prove that the
    # multiplication is checked BEFORE matrix push and GPU submission.
    guard = re.search(
        r'float\s+shadowAlpha\s*=\s*0\.f;\s*'
        r'if\s*\(\s*!OutRunVR::CarShadowStereo::ValidScaledAlpha\(\s*'
        r'a4\s*,\s*Settings::CarBaseShadowOpacity\.get\(\)\s*,\s*'
        r'shadowAlpha\s*\)\s*\)\s*return\s*;', body, re.S)
    if not guard:
        raise SystemExit('P0 car shadow: finite scaled-alpha check must reject before GPU draw')
    for term in ('std::isfinite(raw)', 'std::isfinite(opacity)',
                 'opacity <= 0.f', 'raw * opacity',
                 'std::isfinite(candidate)', 'out = candidate;'):
        require(term, helper, 'contact-shadow finite GPU alpha source')
    if not (guard.end() < body.index('Game::mxPushLoadMatrix(')
            < body.index('ScopedRenderSemantic semantic(')
            < body.index('Game::DrawObjectAlpha_Internal(')):
        raise SystemExit('P0 car shadow: finite alpha and world ownership order drift')
    if not re.search(
        r'OutRunVR::GameSemantic::ScopedRenderSemantic\s+semantic\(\s*'
        r'OutRunVR::GameSemantic::RenderScope::WorldParticle\s*\);\s*'
        r'Game::DrawObjectAlpha_Internal\(\s*a1\s*,\s*shadowAlpha\s*,'
        r'\s*0\s*,\s*-1\s*\);',body,re.S):
        raise SystemExit('P0 car shadow: drawing under source-proven world RAII scope failed')
    return body, helper

shadow_alpha_source = read('src/vr/game/car_base_shadow_stereo.hpp')
shadow_draw, shadow_alpha_impl = verify_contact_shadow_alpha(
    graphics, shadow_alpha_source)
# Preserve the negative contracts: unsafe bypass, old raw multiplier and
# a missing finite test must each fail the SAME checker.
mutations = (
    ('no original game alpha check',
     graphics.replace('!OutRunVR::CarShadowStereo::ValidScaledAlpha(',
                      '!OutRunVR::CarShadowStereo::InvalidScaledAlpha(',1),
     shadow_alpha_source),
    ('unscoped shadow GPU draw',
     graphics.replace('a1, shadowAlpha, 0, -1);',
                      'a1, a4, 0, -1);',1),
     shadow_alpha_source),
    ('shadow invalid output accepted',
     graphics,
     shadow_alpha_source.replace('if (!std::isfinite(candidate))',
                                 'if (false)',1)),
)
for tag, mutated_game, mutated_helper in mutations:
    if mutated_game == graphics and mutated_helper == shadow_alpha_source:
        raise SystemExit('P0 car-shadow mutation fixture missing: ' + tag)
    try:
        verify_contact_shadow_alpha(mutated_game, mutated_helper)
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 car-shadow mutation escaped: ' + tag)

for contract_id, rva in (
    ('VR-EXE-CAR-BASE-SHADOW-DISPCAR-CALL', '0x00069EB4'),
    ('VR-EXE-CAR-BASE-SHADOW-O2SP-SELECT-CALL', '0x0006AC76'),
    ('VR-EXE-CAR-BASE-SHADOW-C2C-SELECT-CALL', '0x0006B766'),
):
    require(contract_id, binary_contract, 'canonical car-base-shadow direct-CALL contract')
    require(rva, binary_contract, 'canonical car-base-shadow direct-CALL RVA')

# F11/ImGui is external UI. It must render without consuming pending game semantic tokens.
require('ScopedExternalOverlaySemantic semantic(', overlay, 'F11 external semantic guard')
require('RenderScope::ScreenOverlay2D', overlay, 'F11 external overlay scope')
require('ImGui_ImplDX9_RenderDrawData', overlay, 'F11 guarded draw call')

# A token-only check permits an unguarded gameplay draw or a scope that has
# already destructed before ImGui submits. Pin both gameplay and menu branches
# in the original D3DEndScene owner, with the semantic RAII scope inside the
# gameplay branch and immediately enclosing the draw call.
endscene = function_body(overlay, 'static void D3DEndScene(')
if endscene.count('const bool vrGameplay = Game::is_vr_gameplay_presentation();') != 1:
    raise SystemExit('P0 visual composition drift: F11 gameplay cache must own exact state')
if not re.search(
    r'if\s*\(\s*overlayActive\s*&&\s*vrGameplay\s*\)\s*'
    r'\{\s*OutRunVR::GameSemantic::ScopedExternalOverlaySemantic\s+semantic\(\s*'
    r'OutRunVR::GameSemantic::RenderScope::ScreenOverlay2D\s*\);\s*'
    r'ImGui_ImplDX9_RenderDrawData\(ImGui::GetDrawData\(\)\);\s*\}\s*'
    r'else\s*\{\s*ImGui_ImplDX9_RenderDrawData\(ImGui::GetDrawData\(\)\);\s*\}',
    endscene, re.S,
):
    raise SystemExit(
        'P0 visual composition drift: F11 gameplay draw must remain RAII-guarded; menu draw stays unguarded'
    )

# F11 external ImGui must share exactly the race/theater GameState predicate
# with the R45 host game-mode owner. Game::is_in_game intentionally includes
# TRYAGAIN / OUTRUNMILES, which are theater, and excludes WARP/RESTART.
def check_f11_shared_presentation(game_header, game_source, overlay_source):
    body = function_body(game_header, 'inline bool is_vr_gameplay_presentation() noexcept')
    required = ('STATE_START', 'STATE_WARP', 'STATE_RESTART',
                'STATE_GAME', 'STATE_GIVEUP', 'STATE_SMPAUSEMENU',
                'STATE_GOAL', 'STATE_TIMEUP', 'STATE_LINK_TIMEUP')
    actual = re.findall(r'case\s+(STATE_[A-Z0-9_]+)\s*:', body)
    if actual != list(required):
        raise SystemExit('P0 F11 VR presentation state set changed: ' + repr(actual))
    require('if (!Game::current_mode)', body, 'null game state must never be VR gameplay')
    require('return false;', body, 'unknown menu state must remain theater')
    presenter = function_body(game_source, 'ClientPresentationMode CurrentPresentationMode()')
    require('return Game::is_vr_gameplay_presentation()', presenter,
            'renderer and F11 gameplay classification must be one source of truth')
    if 'switch (state)' in presenter:
        raise SystemExit('P0 renderer duplicated the F11 state switch')
    endscene = function_body(overlay_source, 'static void D3DEndScene(')
    shared_guard = 'const bool vrGameplay = Game::is_vr_gameplay_presentation();'
    if endscene.count(shared_guard) != 1:
        raise SystemExit('P0 F11 gameplay predicate no longer has a single source')
    if 'overlayActive && vrGameplay' not in endscene:
        raise SystemExit('P0 F11 overlay not gated by shared gameplay predicate')
    if endscene.index(shared_guard) > endscene.index('overlayActive && vrGameplay'):
        raise SystemExit('P0 F11 presentation snapshot is not established before drawing')
    if 'overlayActive && Game::is_in_game()' in endscene:
        raise SystemExit('P0 F11 regressed to broader selector-adjacent state predicate')

check_f11_shared_presentation(game_addrs, renderer, overlay)
for name, broken_h, broken_renderer, broken_overlay in (
    ('tryagain incorrectly treated as VR gameplay',
     game_addrs.replace('case STATE_LINK_TIMEUP:',
                        'case STATE_TRYAGAIN:\n\t\tcase STATE_LINK_TIMEUP:', 1), renderer, overlay),
    ('renderer stops sharing F11 source of truth',
     game_addrs, renderer.replace('return Game::is_vr_gameplay_presentation()',
                                'return Game::is_in_game()', 1), overlay),
    ('F11 goes back to broad predicate',
     game_addrs, renderer, overlay.replace('overlayActive && vrGameplay',
                                          'overlayActive && Game::is_in_game()', 1)),
):
    try:
        check_f11_shared_presentation(broken_h, broken_renderer, broken_overlay)
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 F11 shared presentation negative test survived: ' + name)

# Translated DYNAMIC MANAGED textures must not consume the bounded CPU-shadow pool.
require('R14TrackDirectLockable', r14, 'dynamic direct-lockable MANAGED texture path')
require('D3DUSAGE_DYNAMIC', r14, 'dynamic texture distinction')
create_texture = function_body(r14, 'HRESULT __stdcall CreateTextureCompatDestR14(')
require_order(
    create_texture, 'DYNAMIC MANAGED textures must bypass CPU-shadow allocation',
    '(translatedDesc.Usage & D3DUSAGE_DYNAMIC) != 0',
    'R14TrackDirectLockable(device, *texture)',
    'R14CreateCpuShadow('
)

# Runtime evidence must be valid before launch and the analyzer must ship with the package.
require('OUTRUN_VR_EXE_SEMANTICS_VERIFIED', runner, 'pre-launch EXE semantic identity environment')
require('68ceb386829066f8455b9d027320af962584321f3e2e8a79c72841495a6134c3', runner, 'canonical EXE SHA gate')
launch_markers = [
    '& $game @Arguments',
    'Start-Process -FilePath $game -ArgumentList $gameArgs',
]
launch_positions = [runner.find(marker) for marker in launch_markers]
launch_positions = [pos for pos in launch_positions if pos >= 0]
launch_pos = min(launch_positions) if launch_positions else -1
semantic_pos = runner.find("$env:OUTRUN_VR_EXE_SEMANTICS_VERIFIED='1'")
if launch_pos < 0 or semantic_pos < 0 or semantic_pos >= launch_pos:
    raise SystemExit('P0 visual composition drift: EXE semantic identity must be established before game launch')
require('analyze_outrun_assets.py', pcfast, 'asset analyzer packaged with test build')

# Fail-closed invariants.
require('RenderScope::ScreenOverlay2D', sem, 'generic 2D fallback retained')

# R73 HMD evidence proved these heuristic fixes were not sufficient. Keep them
# out of the P0 candidate: ownership must come from exact producer/disassembly
# evidence, not stage windows or scalar flare tuning.
for forbidden in (
    'R73OutRunTransientHudPresents',
    'R73OutRunTransientHudActive',
    'R72OutRunTransientHudPresents',
    'FlareStereoDepth',
):
    if forbidden in r30:
        fail(f'failed R72/R73 heuristic must stay retired: {forbidden}')

# R73 also proved that UI replacement DDS files larger than the VR LRU budget
# can be valid assets. They must be consumed transiently rather than silently
# falling back to the original texture solely because they are not cacheable.
require('transient-load', textures, 'oversized DDS transient-load path')
require('std::shared_ptr<std::vector<uint8_t>> transientTextureData',
        textures, 'D3DX-call-bounded transient DDS owner')
require('FileData.getFileData(', textures, 'replacement file data lookup')
require('&transientOwner', textures, 'transient owner handoff into file lookup')

# Pin the lifetime fix itself, not just the presence of transient-load symbols.
# For the UI fast-loader fallback, keep the transient owner alive through both
# the attempted fast decoder and any legacy Ex-trampoline retry.
# Each wrapper must own the shared buffer in the same function scope that calls
# D3DX, so an oversized replacement cannot dangle between HandleTexture and the
# actual texture creation call.
for marker, d3dx_call in (
    (
        'static HRESULT __stdcall D3DXCreateTextureFromFileInMemory_Custom_dest(',
        'const HRESULT fastResult = D3DXCreateTextureFromFileInMemoryEx_Custom(',
    ),
    (
        'static HRESULT __stdcall D3DXCreateTextureFromFileInMemory_Orig_dest(',
        'const HRESULT nativeResult = D3DXCreateTextureFromFileInMemoryEx.stdcall<HRESULT>(',
    ),
    (
        'static HRESULT __stdcall D3DXCreateTextureFromFileInMemoryEx_Custom_dest(',
        'const HRESULT fastResult = D3DXCreateTextureFromFileInMemoryEx_Custom(',
    ),
    (
        'static HRESULT __stdcall D3DXCreateTextureFromFileInMemoryEx_Orig_dest(',
        'return D3DXCreateTextureFromFileInMemoryEx.stdcall<HRESULT>(',
    ),
    (
        'static HRESULT __stdcall D3DXCreateCubeTextureFromFileInMemoryEx_dest(',
        'return D3DXCreateCubeTextureFromFileInMemoryEx.stdcall<HRESULT>(',
    ),
):
    body = function_body(textures, marker)
    require_order(
        body,
        'transient DDS owner must remain function-scoped through D3DX create',
        'std::shared_ptr<std::vector<uint8_t>> transientTextureData;',
        'if (',
        'HandleTexture(&pSrcData, &SrcDataSize',
        'transientTextureData);',
        d3dx_call,
    )

require('CorroboratesProjectedWorldMarker', sem, 'exact projected marker semantic retained')

# Restore the original R57 producer-time vehicle marker semantic in addition
# to queue-node tagging. Without it direct sprani/clip drawing can happen
# before the deferred SpriteNode exists and remain head-locked.
def verify_rank_producer_time_scopes(source):
    for name in ('RankMarker_sprani(', 'RankMarker_putClipSprite('):
        body = function_body(source, 'static int __cdecl ' + name)
        require('ScopedExactProducerSemantic producerScope(', body,
                'rank semantic while game producer actually executes')
        require('RankMarkerSubScreenHudDepth != 0', body,
                'NaviPub ScreenHud must not become a vehicle billboard')
        require('const auto projectedAnchor = RankMarkerProjectedInfo;', body,
                'per-car Calc3D2D anchor snapshot remains necessary')
        require('projectedAnchor.valid', body,
                'rank source-time projection needs a valid frozen Calc3D2D anchor')
        require('TagAppendedNodes(', body,
                'delayed queue sprites still individually tagged')
verify_rank_producer_time_scopes(ui)
for fn in ('RankMarker_sprani(', 'RankMarker_putClipSprite('):
    start = ui.index('static int __cdecl ' + fn)
    pos = ui.index('ScopedExactProducerSemantic producerScope(', start)
    corrupted = ui[:pos] + ui[pos:].replace(
        'ScopedExactProducerSemantic producerScope(', 'ScopedExactProducerSemanticLost producerScope(', 1)
    try:
        verify_rank_producer_time_scopes(corrupted)
    except SystemExit:
        pass
    else:
        raise SystemExit('rank producer-time scope regression escaped: ' + fn)

# Immediate, original-game-only raster draws must override stale queued
# scope AND projected payload, while a currently rendering SpriteNode retains
# full authority. Negative mutations guard this exact state ownership split.
def verify_direct_producer_restore(source):
    k = function_body(source, 'class ScopedExactProducerSemantic final')
    for required in ('SpriteQueueDepth == 0',
                     'CurrentQueueExactScope = RenderScope::None;',
                     'CurrentQueueProjectedMarker =',
                     'marker && marker->valid',
                     'CurrentQueueExactScope = savedQueueScope_;',
                     'CurrentQueueProjectedMarker = savedProjectedMarker_;'):
        require(required, k, 'direct-source node/scope/anchor restoration')
verify_direct_producer_restore(sem)
for bad in ('CurrentQueueExactScope = savedQueueScope_;',
            'CurrentQueueProjectedMarker = savedProjectedMarker_;',
            'SpriteQueueDepth == 0'):
    # Mutate the selected original direct-producer RAII owner. C993 now has
    # another independent queue guard earlier in the same header; replacing
    # the first global match would silently test the wrong function.
    direct = function_body(sem, 'class ScopedExactProducerSemantic final')
    if direct.count(bad) != 1:
        raise SystemExit('direct-producer mutation source ambiguous: ' + bad)
    corrupt = sem.replace(direct,
        direct.replace(bad, '/* removed immediate semantic guard */', 1), 1)
    try:
        verify_direct_producer_restore(corrupt)
    except SystemExit:
        pass
    else:
        raise SystemExit('direct producer semantic regression survived: ' + bad)

# Lens P0: R73 HMD proved scalar disparity tuning was not a fix.
# The canonical CALL at 0xCABE is in the PRE-0xCAE0 region; Calc3D2D
# 0xCF4E is in the separate 0xCAE0..0xD100 region. Do NOT treat their
# two RVAs as proof they share one original producer function.
require('ProjectedScreenEffect2D', sem, 'exact projected lens semantic')
require('CorroboratesProjectedScreenEffect', sem, 'projected lens semantic predicate')
require('VRLensFlareProjected2D', graphics, 'canonical lens producer hook')
require('Module::exe_ptr(0xCABE)', graphics, 'canonical EXE+0xCABE lens callsite')
require('RenderScope::ProjectedScreenEffect2D', graphics, 'exact lens producer scope')

# Canonical EXE+0xCABE must call the exact projection-scoped producer; merely
# mentioning the scope and CALL-site elsewhere would not protect the effect.
lens_owner = graphics.split('class VRLensFlareProjected2D : public Hook', 1)
if len(lens_owner) != 2:
    raise SystemExit('P0 visual composition drift: exact lens hook owner missing')
lens_owner = lens_owner[1].split('VRLensFlareProjected2D::instance;', 1)[0]
if not re.search(
    r'Memory::VP::InjectHook\(\s*Module::exe_ptr\(0xCABE\),\s*'
    r'DrawObjectAlphaProjected,\s*Memory::HookType::Call\);',
    lens_owner, re.S,
):
    raise SystemExit('P0 visual composition drift: EXE+0xCABE no longer hooks exact lens producer')
lens_draw = function_body(graphics, 'static void __cdecl DrawObjectAlphaProjected(')
if not re.search(
    r'OutRunVR::GameSemantic::ScopedRenderSemantic\s+semantic\(\s*'
    r'OutRunVR::GameSemantic::RenderScope::ProjectedScreenEffect2D\s*\);\s*'
    r'OutRunVR::GameSemantic::ScopedLensOriginalCall\s+inlineSource\(.*?\);\s*'
    r'Game::DrawObjectAlpha_Internal\(objectId,\s*alpha,\s*work,\s*flags\);',
    lens_draw, re.S,
):
    raise SystemExit('P0 visual composition drift: lens draw escaped projection-scoped RAII owner')
# Central flare is one of 4-5 original draw objects, not permission to
# change all of them. Preserve actual DrawObjectAlpha invocation once and
# a telemetry-only, bounded source-object ID observation.
def verify_lens_child_producer_trace(graphics_source):
    lens_body = function_body(
        graphics_source, 'static void __cdecl DrawObjectAlphaProjected(')
    for marker in (
        'Settings::VRTelemetry', 'flareCalls.fetch_add(',
        'hit <= 24 || (hit & (hit - 1)) == 0',
        'VR P0 FLARE OBJECT:', 'objectId, alpha,',
        'ScopedRenderSemantic semantic(',
        'ScopedLensOriginalCall inlineSource(',
        'Game::DrawObjectAlpha_Internal(objectId, alpha, work, flags);',
    ):
        require(marker, lens_body, 'exact flare child source tracing')
    if lens_body.count('Game::DrawObjectAlpha_Internal(') != 1:
        raise SystemExit('P0 centre lens trace duplicated original draws')
    require_order(lens_body, 'lens object source/provenance before unchanged original',
                  'VR P0 FLARE OBJECT:', 'ScopedRenderSemantic semantic(',
                  'ScopedLensOriginalCall inlineSource(',
                  'Game::DrawObjectAlpha_Internal(')
verify_lens_child_producer_trace(graphics)
for label, altered in (
    ('lost flare-object ID source', graphics.replace(
        'VR P0 FLARE OBJECT:', 'VR P0 FLARE UNSOURCED:', 1)),
    ('flare telemetry no longer bounded', graphics.replace(
        'hit <= 24 || (hit & (hit - 1)) == 0',
        'hit > 0', 1)),
):
    if altered == graphics:
        raise SystemExit('P0 flare negative mutation was not applied: ' + label)
    try:
        verify_lens_child_producer_trace(altered)
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 flare negative mutation escaped: ' + label)
# Canonical 0xD3A0 mov eax,0x570002 then 0xD3A5 -> sub_40C980
# is a separate central sun from the outer 0xD5F5..0xD796 ->
# sub_40C9A0 discs. Never remap the entire 0xCAE0 effect to World.
def verify_centre_only_lens_owner(source, analyzer):
    body = function_body(source, 'static void LensCentreEnter(')
    leave = function_body(source, 'static void LensCentreLeave(')
    for needle in (
        'Settings::VREnabled', 'LensCentreSavedScope',
        'RenderScope::WorldBillboard',
        'OutRunVR::GameSemantic::QueueRenderActive() ||',
        '++LensCentreDepth;', 'LensCentreDepth != 1',
        'LensCentreOwnerDepth = LensCentreDepth;',
    ):
        require(needle, body, 'central sun balanced owner')
    for needle in (
        'LensCentreDepth', 'CurrentScope = LensCentreSavedScope',
        'const bool restoringOwner = LensCentreOwnerDepth == LensCentreDepth;',
        'if (LensCentreOwnerDepth == LensCentreDepth)',
        'LensCentreOwnerDepth = 0;', '--LensCentreDepth;',
    ):
        require(needle, leave, 'central sun balanced scope restore')
    if 'Settings::VREnabled' in leave:
        raise SystemExit('central lens exit must restore active scope even after VR toggle')
    owner = source.split('class VRLensFlareProjected2D : public Hook', 1)[1]
    for needle in (
        'Module::exe_ptr(0xD3A5), LensCentreEnter',
        'Module::exe_ptr(0xD3AA), LensCentreLeave',
        'if (!LensCentreEnterHook || !LensCentreLeaveHook)',
        'LensCentreEnterHook = {};',
        'LensCentreLeaveHook = {};',
        'Module::exe_ptr(0xCABE), DrawObjectAlphaProjected',
    ):
        require(needle, owner, 'exact central sun hook or rollback')
    for needle in (
        'LensPrimaryCentre_vs_OuterChildren_0xD300',
        '0x0000D3A5: 0x0000C980',
        '0x0000D5F5: 0x0000C9A0',
    ):
        require(needle, analyzer, 'original central-vs-outer x86 call targets')
verify_centre_only_lens_owner(graphics, read('tools/analyze_outrun_exe.py'))
# The 2026-10-10 optical report still saw ONLY the sun's centre doubled
# despite the D3A5 parent scope. It has a separate original E8 at C993
# into the same DrawObjectAlpha_Internal ABI as the outer CABE producer.
def verify_centre_actual_draw_owner(source):
    section = source.split('class VRLensFlareProjected2D : public Hook', 1)[1]
    section = section.split('VRLensFlareProjected2D::instance;', 1)[0]
    for required in ('static void __cdecl DrawObjectAlphaCentre(',
                     'Module::exe_ptr(0xC993), DrawObjectAlphaCentre',
                     'Module::exe_ptr(0xCABE), DrawObjectAlphaProjected'):
        require(required, section, 'exact C993 source separate from outer CABE')
    family = function_body(section, 'static constexpr bool IsProjectedSunScreenObject(')
    for object_id in ('0x570002', '0x570006', '0x57000F', '0x570010'):
        require('case ' + object_id + ':', family, 'exact projected sun family')
    require('default:', family, 'unknown sun object rejected')
    require('return false;', family, 'unknown sun object rejected')
    draw = ' '.join(function_body(section, 'static void __cdecl DrawObjectAlphaCentre(').split())
    require('const bool projectedSun = Settings::VREnabled && !OutRunVR::GameSemantic::QueueRenderActive() && IsProjectedSunScreenObject(objectId);',
            draw, 'VR/direct/known-object projected sun admission')
    fallback = function_body(draw, 'if (!projectedSun)')
    require('Game::DrawObjectAlpha_Internal(objectId, alpha, work, flags);',
            fallback, 'desktop/queued/unrelated original draw')
    require('return;', fallback, 'fallback must not submit twice')
    require('No VR flare/sun child may be hidden', draw,
            'central original C993 draw must not be masked by A/B opt-out')
    if '!Settings::VRLensFlareCentreEnabled.get()' in draw:
        raise AssertionError('Original 0x570002 C993 sun must remain visible')
    exact = draw[draw.index('ScopedExactProducerSemantic semantic('):]
    require_order(exact, 'C993 projected scope and token before actual original draw',
                  'ScopedExactProducerSemantic semantic(',
                  'RenderScope::ProjectedScreenEffect2D, nullptr, true,',
                  'ProducerToken::None);',
                  'ScopedRenderSemantic sunDrawScope(',
                  'RenderScope::ProjectedScreenEffect2D);',
                  'Game::DrawObjectAlpha_Internal(objectId, alpha, work, flags);')
    if draw.count('Game::DrawObjectAlpha_Internal(') != 2:
        raise SystemExit('C993 requires one original call in each exclusive branch')
verify_centre_actual_draw_owner(graphics)
# Mutate actual C993 admission/ownership/fallback, not superseded WorldBillboard math.
for label, before, after in (
    ('VR disabled gate', 'Settings::VREnabled &&\n            !OutRunVR::GameSemantic::QueueRenderActive()',
     '!OutRunVR::GameSemantic::QueueRenderActive()'),
    ('exact family', 'IsProjectedSunScreenObject(objectId);', 'true;'),
    ('no sun/flare source suppression',
     'No VR flare/sun child may be hidden',
     'if (!Settings::VRLensFlareCentreEnabled.get()) return;'),
    ('pending token isolation', 'nullptr, true,', 'nullptr, false,'),
    ('queued semantic hijack', '!OutRunVR::GameSemantic::QueueRenderActive() &&', ''),
    ('C993 spatial ray reintroduced', 'ProducerToken::None', 'ProducerToken::LensFlareCentre'),
    ('C993 token aliased', 'ProducerToken::None', 'ProducerToken::RivalMarkerSprani'),
    ('projected family split', 'RenderScope::ProjectedScreenEffect2D,', 'RenderScope::WorldBillboard,'),
    ('fallback double draw', 'Game::DrawObjectAlpha_Internal(objectId, alpha, work, flags);\n            return;',
     'Game::DrawObjectAlpha_Internal(objectId, alpha, work, flags);'),
    ('drop original fallback', 'Game::DrawObjectAlpha_Internal(objectId, alpha, work, flags);', '(void)objectId;'),
):
    start = graphics.index('static void __cdecl DrawObjectAlphaCentre(')
    end = graphics.index('\npublic:', start)
    part = graphics[start:end]
    if before not in part:
        raise SystemExit('centre mutation setup missing: ' + label)
    mutant = graphics[:start] + part.replace(before, after, 1) + graphics[end:]
    try:
        verify_centre_actual_draw_owner(mutant)
    except SystemExit:
        pass
    else:
        raise SystemExit('C993 negative mutation survived: ' + label)
try:
    verify_centre_actual_draw_owner(graphics.replace(
        'Module::exe_ptr(0xC993), DrawObjectAlphaCentre',
        'Module::exe_ptr(0xCABE), DrawObjectAlphaCentre', 1))
except SystemExit:
    pass
else:
    raise SystemExit('central actual-draw source collision escaped')
lens_enter_start = graphics.index('static void LensCentreEnter(')
lens_enter_end = graphics.index('static void LensCentreLeave(', lens_enter_start)
lens_leave_start = lens_enter_end
lens_leave_end = graphics.index('static constexpr bool IsProjectedSunScreenObject(', lens_leave_start)
lens_enter_region = graphics[lens_enter_start:lens_enter_end]
lens_leave_region = graphics[lens_leave_start:lens_leave_end]

def mutate_lens_region(region_start, region_end, region, before, after, label):
    if before not in region:
        raise SystemExit('centre-only lens mutation fixture missing: ' + label)
    damaged_region = region.replace(before, after, 1)
    return graphics[:region_start] + damaged_region + graphics[region_end:]

for label, mutant in (
    ('central hook widen 0xD3A5 to outer D5F5', graphics.replace(
        'Module::exe_ptr(0xD3A5), LensCentreEnter',
        'Module::exe_ptr(0xD5F5), LensCentreEnter', 1)),
    ('central producer queue bypass', mutate_lens_region(
        lens_enter_start, lens_enter_end, lens_enter_region,
        'OutRunVR::GameSemantic::QueueRenderActive() ||\n            LensCentreDepth != 1',
        'LensCentreDepth != 1', 'central producer queue bypass')),
    ('skipped nested enter unbalanced', mutate_lens_region(
        lens_enter_start, lens_enter_end, lens_enter_region,
        '++LensCentreDepth;', '/* unbalanced enter */',
        'skipped nested enter unbalanced')),
    ('nested scope popped early', mutate_lens_region(
        lens_leave_start, lens_leave_end, lens_leave_region,
        'if (LensCentreOwnerDepth == LensCentreDepth)',
        'if (LensCentreDepth > 0)', 'nested scope popped early')),
    ('skipped nested leave unbalanced', mutate_lens_region(
        lens_leave_start, lens_leave_end, lens_leave_region,
        '--LensCentreDepth;', '/* unbalanced leave */',
        'skipped nested leave unbalanced')),
    ('central leave hook lost', graphics.replace(
        'Module::exe_ptr(0xD3AA), LensCentreLeave',
        'Module::exe_ptr(0xD3A9), LensCentreLeave', 1)),
    ('VR toggled off before central leave', mutate_lens_region(
        lens_leave_start, lens_leave_end, lens_leave_region,
        'if (!LensCentreDepth)',
        'if (!Settings::VREnabled || !LensCentreDepth)',
        'VR toggled off before central leave')),
    ('world scope lost', mutate_lens_region(
        lens_enter_start, lens_enter_end, lens_enter_region,
        'RenderScope::WorldBillboard;', 'RenderScope::ScreenHud;',
        'world scope lost')),
):
    if mutant == graphics:
        raise SystemExit('centre-only lens negative mutation not applied')
    try:
        verify_centre_only_lens_owner(
            mutant, read('tools/analyze_outrun_exe.py'))
    except SystemExit:
        pass
    else:
        raise SystemExit('centre-only lens negative mutation escaped: ' + label)
require('semanticProjectedScreen', r30, 'exact lens scope classifier')
require('CorroboratesProjectedScreenEffect', r30, 'exact lens WVP ownership guard')
require('exactSceneEffect', r30, 'SceneEffect/lens ownership admission')
require_order(
    r30,
    'lens ownership must be semantic before dedicated fusion / scene WVP classification',
    'const bool semanticProjectedScreen',
    'if (semanticProjectedScreen)',
    'return R30ScreenSpaceKind::ProjectedScreenEffect2D;',
    'if (!semanticHud && !semanticWorld && !semanticSceneEffect',
    'if (semanticSceneEffect)',
    'R44GetOwnedRawOverlayWvp(rawWvp)',
    'R44ClassifyOwnedOverlayMatrix(rawWvp)',
)
analyzer = read('tools/analyze_outrun_exe.py')
require('SceneEffectDrawObjectAlpha_pre_40CAE0', analyzer,
        'pre-0xCAE0 exact DrawObjectAlpha producer window')
require('SceneEffectLensProjection_40CAE0', analyzer,
        'separate Calc3D2D lens projection window')
require('"start_rva": 0x0000CAB0', analyzer, 'lens direct CALL region starts before 0xCABE')
require('"end_rva": 0x0000CAE0', analyzer, 'lens direct CALL region ends at separate block')
require('"start_rva": 0x0000CAE0', analyzer, 'separate lens projection block')
require('"end_rva": 0x0000D100', analyzer, 'lens projection window bound')
require('"anchors": (0x0000CABE,)', analyzer, 'exact DrawObjectAlpha direct CALL anchor')
require('"anchors": (0x0000CF4E,)', analyzer, 'separate Calc3D2D producer anchor')
require('"expected_direct_targets": {0x0000CABE: 0x0056D0}', analyzer,
        '0xCABE must resolve canonical DrawObjectAlpha_Internal 0x56D0')
require('"expected_direct_targets": {0x0000CF4E: 0x049940}', analyzer,
        '0xCF4E must resolve canonical Calc3D2D 0x49940')
require('if not declared_start <= rva < declared_end:', analyzer,
        'producer anchor must lie inside named disassembly window')
require('if actual != target:', analyzer,
        'producer CALL target must match original executable')
# Canonical byte closure for the NaviPub ScreenHud scaling-state hooks.
# Bytes are taken from HUD Inspector artifact 11501098116 for canonical
# OR2006C2C.EXE SHA-256 68ceb386... and must remain bound to the exact current
# UIScaling mid-hook addresses.
for contract_id, rva in (
    ('VR-EXE-NAVIPUB-GOAL-SCALING-BEA64', '0x000BEA64'),
    ('VR-EXE-NAVIPUB-RIVAL-DISABLE-BEB8E', '0x000BEB8E'),
    ('VR-EXE-NAVIPUB-RIVAL-ENABLE-BEBAF', '0x000BEBAF'),
    ('VR-EXE-NAVIPUB-HEART-DISABLE-BEBE1', '0x000BEBE1'),
    ('VR-EXE-NAVIPUB-HEART-ENABLE-BEBE6', '0x000BEBE6'),
    ('VR-EXE-NAVIPUB-RIVAL-ONLINE-DISABLE-BEC83', '0x000BEC83'),
    ('VR-EXE-NAVIPUB-RIVAL-ONLINE-ENABLE-BEC88', '0x000BEC88'),
    ('VR-EXE-NAVIPUB-C2C-HEART-ENABLE-BECBA', '0x000BECBA'),
    ('VR-EXE-NAVIPUB-C2C-HEART-ENABLE2-BECE0', '0x000BECE0'),
):
    require(contract_id, binary_contract,
            'canonical NaviPub ScreenHud scaling-state contract')
    require(rva, binary_contract,
            'canonical NaviPub ScreenHud scaling-state RVA')

# Canonical byte closure for the ten active Ghost/TimeAttack ScreenHud
# spacing-state hooks. The original four anchors plus the remaining six are
# recovered from the pinned GhostTimeAttackHud window in HUD Inspector evidence.
for contract_id, rva in (
    ('VR-EXE-GHOST-SUB-ADJUST-BDAE8', '0x000BDAE8'),
    ('VR-EXE-GHOST-ADJUST-BDE3A', '0x000BDE3A'),
    ('VR-EXE-GHOST-FORCE-LEFT-BE045', '0x000BE045'),
    ('VR-EXE-GHOST-FORCE-RIGHT2-BE067', '0x000BE067'),
    ('VR-EXE-GHOST-FORCE-LEFT2-BE083', '0x000BE083'),
    ('VR-EXE-GHOST-FORCE-RIGHT-BE0A5', '0x000BE0A5'),
    ('VR-EXE-TIMEATTACK-FORCE-RIGHT-BE4BC', '0x000BE4BC'),
    ('VR-EXE-TIMEATTACK-DISABLE-BE4C1', '0x000BE4C1'),
    ('VR-EXE-TIMEATTACK-FORCE-LEFT-BE4E7', '0x000BE4E7'),
    ('VR-EXE-TIMEATTACK-FORCE-ENABLE-BE575', '0x000BE575'),
):
    require(contract_id, binary_contract,
            'canonical Ghost/TimeAttack ScreenHud spacing contract')
    require(rva, binary_contract,
            'canonical Ghost/TimeAttack ScreenHud spacing RVA')

# Ghost/You/Diff + TimeAttack ScreenHud producer window. These four
# source-level UIScaling spacing hooks are high-value P0 anchors but previously
# lacked a durable canonical disassembly window for exact byte recovery.
require('GhostTimeAttackHud_0xBD900', analyzer,
        'Ghost/TimeAttack canonical producer window')
require('0x000BD900', analyzer, 'Ghost/TimeAttack producer start RVA')
require('0x000BEA40', analyzer, 'Ghost/TimeAttack producer end RVA')
for token in (
    '0x000BDAE8', '0x000BDE3A',
    '0x000BE045', '0x000BE067', '0x000BE083', '0x000BE0A5',
    '0x000BE4BC', '0x000BE4C1', '0x000BE4E7', '0x000BE575',
):
    require(token, analyzer, 'Ghost/TimeAttack canonical anchor RVA')

# NaviPub goal/rival/heart/nav HUD producer window. These screen-HUD
# state-transition anchors are part of the original UIScaling map but did not
# previously have a durable canonical disassembly window in the HUD Inspector.
require('NaviPubHud_0xBEA40', analyzer,
        'NaviPub goal/rival/heart canonical producer window')
require('0x000BEA40', analyzer, 'NaviPub HUD producer start RVA')
require('0x000BEE80', analyzer, 'NaviPub HUD producer end RVA')
for token in (
    '0x000BEA64',
    '0x000BEB8E', '0x000BEBAF',
    '0x000BEBE1', '0x000BEBE6',
    '0x000BEC83', '0x000BEC88',
    '0x000BECBA', '0x000BECE0',
    '0x000BED83', '0x000BED9E', '0x000BEDAE',
):
    require(token, analyzer, 'NaviPub HUD canonical anchor RVA')

require('OutRunStageResultHud_0x97000', analyzer,
        'OutRun stage/result HUD producer window')
for token in (
    '0x000975EE', '0x00097727', '0x000977FB',
    '0x00097BB7', '0x00097DA7',
):
    require(token, analyzer, 'OutRun stage/result canonical producer anchor')

# Canonical executable closure for the common Sumo text-glyph producers.
# Stage/result/YES-NO and other exact ScreenHud text ultimately reaches these
# two put_sprite_ex CALLs. Pin the actual EXE bytes so a source-only wrapper
# list cannot mask a changed call target or displaced producer.
for contract_id, rva in (
    ('VR-EXE-TEXT-GLYPH-PUT-SPRITE-2C808', '0x0002C808'),
    ('VR-EXE-TEXT-GLYPH-PUT-SPRITE-2C9DB', '0x0002C9DB'),
):
    require(contract_id, binary_contract,
            'canonical text glyph direct-CALL contract')
    require(rva, binary_contract,
            'canonical text glyph direct-CALL RVA')
require('TextGlyph_PutSpriteCalls[] = { 0x2C808, 0x2C9DB }', ui,
        'exact text glyph producer set')
require('TextGlyph_putSprite', ui,
        'exact text glyph ScreenHud wrapper')
require('Module::exe_ptr(0x2CFE0)', ui,
        'text glyph wrapper original put_sprite_ex target')

# Canonical executable closure for the OutRun stage/result HUD.
# The three text calls resolve to Sumo_Printf; its exact glyph producers are
# already redirected through TextGlyph_putSprite and registered as ScreenHud.
for contract_id, rva in (
    ('VR-EXE-STAGE-RESULT-TEXT-975EE', '0x000975EE'),
    ('VR-EXE-STAGE-RESULT-TEXT-97727', '0x00097727'),
    ('VR-EXE-STAGE-RESULT-TEXT-977FB', '0x000977FB'),
    ('VR-EXE-STAGE-RESULT-CLIP-97BB7', '0x00097BB7'),
    ('VR-EXE-STAGE-RESULT-CLIP-97DA7', '0x00097DA7'),
):
    require(contract_id, binary_contract,
            'canonical stage/result HUD direct-CALL contract')
    require(rva, binary_contract,
            'canonical stage/result HUD direct-CALL RVA')
require('TextGlyph_PutSpriteCalls[] = { 0x2C808, 0x2C9DB }', ui,
        'stage/result Sumo_Printf glyph route')
require('TextGlyph_putSprite', ui,
        'stage/result text ScreenHud wrapper')
require('ProducerToken::TextGlyphPutSprite', ui,
        'stage/result text producer token')
require('RenderScope::ScreenHud', ui,
        'stage/result text ScreenHud ownership')
for token in ('0x97BB7', '0x97DA7'):
    require(token, ui, 'stage/result clip exact ScreenHud route')
require('ExactScreenHud_putClipSprite', ui,
        'stage/result clip ScreenHud wrapper')


# Exact original producer -> original Sumo_Printf text -> glyph queue ->
# R30 mono/stereo head-lock path. Previously the label's exact ScreenHud
# provenance could still be vetoed by a stale verified-world shader/c64 state,
# and masked sibling sprites from the same glyph call stayed untagged.
# The pinned PE32 manifest already confirms all three stage/result text
# producers target Sumo_Printf (0x2CDD0), and 0x2C808/0x2C9DB target
# put_sprite_ex (0x2CFE0). Do not add broad 0x97000 range heuristics.
def check_time_goal_lens_owner(source_r30, source_ui):
    shader = function_body(source_r30, 'R30ScreenSpaceKind R30ClassifyScreenSpacePass(')
    fixed = function_body(source_r30, 'bool R30ConfigureXyzrhwWorldEffect(')
    glyph = function_body(source_ui, 'static int __cdecl TextGlyph_putSprite(')
    for token in (
        'const bool exactSceneEffect =',
        'RenderScope::SceneEffect',
        'CorroboratesProjectedScreenEffect(',
        'else if (exactSceneEffect)',
        'state.rhwDepthEvidence &&',
        '!R30XyzrhwLooksLikeHudPlane(',
        '!exactSceneEffect)',
    ):
        require(token, fixed, 'EXE-owned lens/scene fixed XYZRHW exact classification')
    require('state.worldEffect = state.rhwDepthEvidence &&\n'
            '                    !R30XyzrhwLooksLikeHudPlane(',
            fixed, 'lens world stereo requires actual exact-reference depth evidence')
    if fixed.index('else if (exactSceneEffect)') > fixed.index('if (!state.worldEffect &&'):
        raise SystemExit('P0 lens XYZRHW exact semantic accepted too late')
    for token in (
        'const bool semanticHud =',
        'if (semanticWorld)',
        'if (semanticHud)',
        'return R30ScreenSpaceKind::PerspectiveHud;',
    ):
        require(token, shader, 'shader HUD/world owner boundary')
    precise_hud = shader[shader.index('if (semanticHud)'):]
    for forbidden in (
        'if (CurrentDrawMatchesVerifiedWorld(device))',
        'if (R28CanRebindVerifiedWorld(',
    ):
        if forbidden in precise_hud:
            raise SystemExit(
                'P0 +TIME/goal semantic ScreenHud wrongly vetoed by world state: ' +
                forbidden)
    # World still has both strict authority gates before the exact HUD branch.
    world_before_hud = shader[shader.index('if (semanticWorld)'):
                               shader.index('if (semanticHud)')]
    for token in (
        'CurrentDrawMatchesVerifiedWorld(device)',
        'R28CanRebindVerifiedWorld(',
    ):
        require(token, world_before_hud, 'world effects must retain verified-world gate')
    # Both mutually exclusive paths must append glyph/mask siblings AFTER
    # the original put_sprite_ex; the first occurrence of TagAppendedNodes
    # is now the source-proven B9200 branch, not the legacy default.
    require_order(glyph, 'all GOAL glyphs must originate after put_sprite_ex',
                  'tailsBefore', 'Module::exe_ptr(0x2CFE0)',
                  'const int result = original(args, priority);')
    # Mutation tests intentionally delete glyph tags and/or source branches.
    # A damaged branch is a negative test failure (SystemExit), never a
    # spurious Python ValueError masking that the guard detected the defect.
    exact_begin = glyph.find('if (exactGoalResult)\n        {\n            TagAppendedNodes')
    # Find the native C++ else block, never an arbitrary changing comment.
    # The source-specific GOAL and fallback scopes are verified below.
    default_begin = glyph.find('\n        else\n        {\n', exact_begin)
    if exact_begin < 0 or default_begin <= exact_begin:
        raise SystemExit('GOAL source-specific glyph branch missing or reordered')
    b9200_glyph = glyph[exact_begin:default_begin]
    require_order(b9200_glyph, 'original B9200 stack-owned GOAL glyphs',
                  'TagAppendedNodes(tailsBefore,', 'RenderScope::ScreenHud',
                  'ProducerToken::ResultTextB9200')
    default_glyph = glyph[default_begin:]
    require_order(default_glyph, 'all non-B9200 glyphs retain default ScreenHud',
                  'TagAppendedNodes(tailsBefore,', 'RenderScope::ScreenHud',
                  'ProducerToken::TextGlyphPutSprite')
    for token in ('Game::SpritePriorityCount', 'TagAppendedNodes(tailsBefore,'):
        require(token, glyph, 'all stage/result +TIME glyph/mask children same HUD')
    for token in (
        '0x000975EE', '0x00097727', '0x000977FB',
        '0x00097BB7', '0x00097DA7',
        '0x0002C808', '0x0002C9DB',
    ):
        require(token, binary_contract, 'original EXE Sumo text/glyph/clip identity')

# One original masked Sumo sprite can outlive its ring allocation across
# a zero-tick render replay. Enforce bounded deep-copy child_B4 ownership,
# independent of the old 71 exact CALL and fixed-function lens assertions.
sumo_capture = function_body(framerate, 'static void capture()')
sumo_replay = function_body(framerate, 'static void replay()')
require_order(
    sumo_capture, 'masked Sumo child copies must precede VR semantic peek',
    'entry.maskCount = 0;', 'if (entry.kind == 1)',
    'entry.args2.child_B4 = nullptr;', 'entry.maskChildren[idx] = *child;',
    'entry.maskChildren[idx].child_B4 = nullptr;',
    'entry.args2.child_B4 = &entry.maskChildren[0];',
    'entry.vrScope ='
)
require_order(
    sumo_replay, 'unsafe mask replay must be filtered before original game queue',
    'if (!entry.replayable)', 'Game::put_sprite_ex(&scratch, entry.priority);',
    'node->kind_C = entry.kind;', 'node->args2_58 = entry.args2;',
    'OutRunVR::GameSemantic::RegisterSpriteNodeScope('
)
require('maskSourceAddresses[idx] == child', sumo_capture,
        'original Sumo mask chain cycle detection')
require('if (entry.maskCount == Entry::MaxMaskChildren)', sumo_capture,
        'original Sumo mask chain bounded memory')
check_time_goal_lens_owner(r30, ui)

# Four *distinct*, exactly-once fault injections. These do not repeat an
# unchanged-source static audit 1000/5000 times.
def inject_one_function_token(source, signature, token, replacement):
    begin = source.index(signature)
    brace = source.index('{', begin)
    while 0 <= source.find(';', begin, brace) < brace:
        begin = source.index(signature, begin + len(signature))
        brace = source.index('{', begin)
    depth = 0
    end = None
    for i in range(brace, len(source)):
        if source[i] == '{':
            depth += 1
        elif source[i] == '}':
            depth -= 1
            if depth == 0:
                end = i + 1
                break
    if end is None:
        raise SystemExit('P0 lens/HUD injection: malformed function')
    part = source[begin:end]
    if token not in part:
        raise SystemExit('P0 lens/HUD injection setup missing ' + token)
    return source[:begin] + part.replace(token, replacement, 1) + source[end:]

for label, broken_r30, broken_ui in (
    ('missing exact lens fixed semantic',
     inject_one_function_token(
         r30, 'bool R30ConfigureXyzrhwWorldEffect(',
         'else if (exactSceneEffect)', 'else if (false)'), ui),
    ('lens depth evidence bypass',
     inject_one_function_token(
         r30, 'bool R30ConfigureXyzrhwWorldEffect(',
         'state.rhwDepthEvidence &&',
         'true ||'), ui),
    ('time-goal HUD world veto resurrected',
     inject_one_function_token(
         r30, 'R30ScreenSpaceKind R30ClassifyScreenSpacePass(',
         'if (semanticHud)',
         'if (semanticHud && !CurrentDrawMatchesVerifiedWorld(device))'), ui),
    ('stage text glyph siblings untagged',
     r30, inject_one_function_token(
         ui, 'static int __cdecl TextGlyph_putSprite(',
         'TagAppendedNodes(tailsBefore,', '/* injected missing glyph siblings */')),
):
    try:
        check_time_goal_lens_owner(broken_r30, broken_ui)
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 source fault injection unexpectedly passed: ' + label)


# A recognizably exact ScreenHud/ScreenOverlay2D node can be delegated to R29
# after R30 fails a prepare gate. The pre-HUD SkyGlow snapshot must happen
# before *every* such dispatch, not just after the optional stereo owner wins.
# Reject the unsafe Present fallback that resamples an already drawn glyph.
def check_skyglow_clean_screen_source(source):
    observe = function_body(source, 'void R30BeforeScreenDrawForSkyGlow(')
    for token in (
        'Settings::SkyGlowFactor <= 0',
        '!IsGameDevice(device)',
        'InternalStereoPass',
        '!TargetIsBackBuffer()',
        '!OutRunVR::GameSemantic::IsSkyGlowPreHudBoundary(scope)',
        'R30SkyGlowScreenDrawEpoch == PresentEpoch',
    ):
        require(token, observe, 'exact game screen owner-only bloom guard')
    require_order(
        observe, 'first exact HUD draw captures before any lower owner',
        'R30SkyGlowScreenDrawEpoch = PresentEpoch;',
        'R30CaptureSkyGlowSceneBeforeHud(device);'
    )

    for draw_name in (
        'DrawPrimitiveDestR30',
        'DrawIndexedPrimitiveDestR30',
        'DrawPrimitiveUPDestR30',
        'DrawIndexedPrimitiveUPDestR30',
    ):
        body = function_body(source, 'HRESULT __stdcall ' + draw_name + '(')
        require_order(
            body, draw_name + ' must capture before R30/R29 fallback',
            'ScopedRenderSemantic drawSemantic(',
            'R30BeforeScreenDrawForSkyGlow(device, drawSemanticValue);',
            'const HRESULT'
        )

    apply = function_body(source, 'bool R30ApplyStereoSkyGlow(')
    require_order(
        apply, 'no pre-HUD scene means no UI-contaminated additive bloom',
        'if (R30SkyGlowSceneCaptureEpoch != PresentEpoch &&',
        'R30SkyGlowScreenDrawEpoch == PresentEpoch)',
        '++R30SkyGlowUiCaptureSkips;',
        'return true;\n            }\n\n            if (!R30EnsureSkyGlowResources(device))',
        'if (R30SkyGlowSceneCaptureEpoch != PresentEpoch)\n                {'
    )
    require('std::uint64_t R30SkyGlowSceneCaptureEpoch = R30NoSkyGlowEpoch;',
            source, 'zero PresentEpoch must not look already captured')
    reset = function_body(source, 'HRESULT __stdcall ResetDestR30(')
    require_order(
        reset, 'device reset invalidates both bloom epochs',
        'R30ReleaseSkyGlowResources();',
        'R30SkyGlowSceneCaptureEpoch = R30NoSkyGlowEpoch;',
        'R30SkyGlowScreenDrawEpoch = R30NoSkyGlowEpoch;'
    )

def check_skyglow_final_blur_source(source):
    apply = function_body(source, 'bool R30ApplyStereoSkyGlow(')
    # Eye image flow: reduced(scene) -> temp(bright) -> reduced(horizontal)
    # -> temp(vertical if enabled). The additive composite must never read
    # an intermediate from a preceding pass as the final blur texture.
    flow = apply[apply.index('const float horizontal[4]'):
                 apply.index('const float composite[4]')]
    require_order(flow, 'per-eye SkyGlow final blur texture ownership',
                  'R30SkyGlow.temp[eye],',
                  'R30SkyGlow.blur, horizontal, false);',
                  'const bool effectiveTwoStep =',
                  'IDirect3DTexture9* compositeSource =',
                  'R30SkyGlow.reduced[eye];',
                  'if (effectiveTwoStep)',
                  'R30SkyGlow.reduced[eye],',
                  'R30SkyGlow.blur, vertical, false);',
                  'compositeSource = R30SkyGlow.temp[eye];')
    if not re.search(r'IDirect3DTexture9\* compositeSource\s*=\s*'
                     r'R30SkyGlow\.reduced\[eye\]\s*;', flow):
        raise SystemExit('P0 one-pass SkyGlow composite bypassed final horizontal blur')
    if not re.search(r'if\s*\(ok\)\s*(?://[^\n]*\n\s*)*'
                     r'compositeSource\s*=\s*R30SkyGlow\.temp\[eye\]\s*;', flow, re.S):
        raise SystemExit('P0 two-pass SkyGlow composite bypassed final vertical blur')

check_skyglow_final_blur_source(r30)
for label, before, bad in (
    ('single pass uses unblurred bright texture',
     'IDirect3DTexture9* compositeSource =\n                    R30SkyGlow.reduced[eye];',
     'IDirect3DTexture9* compositeSource =\n                    R30SkyGlow.temp[eye];'),
    ('two-pass ignores vertical blur output',
     'compositeSource = R30SkyGlow.temp[eye];',
     'compositeSource = R30SkyGlow.reduced[eye];'),
):
    if before not in r30:
        raise SystemExit('P0 SkyGlow mutation input missing: ' + label)
    try:
        check_skyglow_final_blur_source(r30.replace(before, bad, 1))
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 SkyGlow final-stage mutation survived: ' + label)

check_skyglow_clean_screen_source(r30)
for label, damaged in (
    ('HUD accepted by fallback without scene snapshot',
     inject_one_function_token(
         r30, 'HRESULT __stdcall DrawPrimitiveUPDestR30(',
         'R30BeforeScreenDrawForSkyGlow(device, drawSemanticValue);',
         '/* injected missing pre-HUD snapshot */')),
    ('additive bloom condition reversed',
     inject_one_function_token(
         r30, 'bool R30ApplyStereoSkyGlow(',
         'R30SkyGlowScreenDrawEpoch == PresentEpoch)',
         'R30SkyGlowScreenDrawEpoch != PresentEpoch)')),
    ('world draw promoted to pre-HUD snapshot',
     inject_one_function_token(
         r30, 'void R30BeforeScreenDrawForSkyGlow(',
         '!OutRunVR::GameSemantic::IsSkyGlowPreHudBoundary(scope)',
         'false /* invalid blanket pre-HUD capture */')),
    ('capture taken before frame screen draw flag',
     inject_one_function_token(
         r30, 'void R30BeforeScreenDrawForSkyGlow(',
         'R30SkyGlowScreenDrawEpoch = PresentEpoch;',
         '/* injected missing screen epoch */')),
    ('Reset leaks contaminated screen epoch',
     inject_one_function_token(
         r30, 'HRESULT __stdcall ResetDestR30(',
         'R30SkyGlowScreenDrawEpoch = R30NoSkyGlowEpoch;',
         '/* injected reset epoch omission */')),
):
    try:
        check_skyglow_clean_screen_source(damaged)
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 SkyGlow negative case incorrectly passed: ' + label)


# A canonical stage/+TIME/goal text queue node can outlive R44's 12-draw
# source ownership window. The previous fallback read live c64, which may
# already contain head injection. For exact ScreenHud only, require the
# original pre-injection game upload with current shader epoch/bounded age.
# Rival/world and projected car marker routes must not change.
def check_exact_hud_raw_wvp(source):
    raw = function_body(source, 'bool R30GetExtendedRawWvpForExactHud(')
    for token in (
        'CorroboratesHud(',
        'GameSemantic::EffectiveScope()',
        'GetLastRawGameWvpWrite(',
        'GetCurrentShaderEpoch(',
        'writeShader != currentShader',
        'writeShaderSerial != currentShaderSerial',
        'currentDraw <= writeDrawSerial',
        'currentDraw - writeDrawSerial > R30ExactHudRawWvpDrawWindow',
    ):
        require(token, raw, 'exact HUD only raw game c64 bounded provenance')

    require('constexpr std::uint64_t R30ExactHudRawWvpDrawWindow = 128u;',
            source, 'bounded max HUD raw WVP draw reuse')
    eye = function_body(source, 'bool R30BuildScreenSpaceEyeConstants(')
    # Restrict sequence assertions to the raw-WVP fallback block; unrelated
    # early guards elsewhere in this function legitimately return false first.
    raw_fallback = eye[eye.index('if (!R44GetOwnedRawOverlayWvp(original))'):]
    require_order(
        raw_fallback, 'exact ScreenHud fallback must not feed live already-injected c64',
        'if (!R44GetOwnedRawOverlayWvp(original))',
        'if (screenKind == R30ScreenSpaceKind::PerspectiveHud)',
        'if (!R30GetExtendedRawWvpForExactHud(original) &&',
        '++R30ExactHudRawWvpMiss;',
        'return false;',
        '++R30ExactHudExtendedRawWvp;',
        'else',
        'GetVertexShaderConstantF('
    )
    require('screenKind == R30ScreenSpaceKind::Hud2D ||', eye,
            'orthographic shader HUD must use raw c64 owner')
    if 'else if (screenKind == R30ScreenSpaceKind::Hud2D)' not in eye:
        raise SystemExit('P0 orthographic shader HUD raw WVP branch missing')
    hud2d = eye.split('else if (screenKind == R30ScreenSpaceKind::Hud2D)', 1)[1]
    hud2d = hud2d.split('else if (R30ExactSceneEffectScope())', 1)[0]
    require_order(hud2d, 'Hud2D original game c64 fail-closed',
                  'if (!R30GetExtendedRawWvpForExactHud(original))',
                  '++R30ExactHudRawWvpMiss;',
                  'return false;',
                  '++R30ExactHudExtendedRawWvp;')
    if eye.count('R30GetExtendedRawWvpForExactHud(original)') != 2:
        raise SystemExit('P0 original c64 required for perspective and orthographic HUD')
    for token in (
        'R30ScreenSpaceKind::WorldBillboard',
        'R30ScreenSpaceKind::ProjectedWorldMarker2D',
    ):
        require(token, eye, 'original rival marker source route unchanged')

check_exact_hud_raw_wvp(r30)
for label, mutant in (
    ('Hud2D raw guard removed', r30.replace(
        'if (!R30GetExtendedRawWvpForExactHud(original))',
        'if (false && !R30GetExtendedRawWvpForExactHud(original))', 1)),
    ('Hud2D shader owner removed', r30.replace(
        'else if (screenKind == R30ScreenSpaceKind::Hud2D)',
        'else if (screenKind == R30ScreenSpaceKind::WorldBillboard)', 1)),
):
    try:
        check_exact_hud_raw_wvp(mutant)
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 orthographic original c64 mutation survived: ' + label)
for label, corrupt in (
    ('exact HUD tag authority lost',
     inject_one_function_token(
         r30, 'bool R30GetExtendedRawWvpForExactHud(',
         '!OutRunVR::GameSemantic::CorroboratesHud(',
         '/* no exact HUD */ false &&')),
    ('stale original c64 age no longer bounded',
     inject_one_function_token(
         r30, 'bool R30GetExtendedRawWvpForExactHud(',
         'currentDraw - writeDrawSerial > R30ExactHudRawWvpDrawWindow',
         'currentDraw - writeDrawSerial > 1000000u')),
    ('HUD once again reads potentially injected live c64',
     inject_one_function_token(
         r30, 'bool R30BuildScreenSpaceEyeConstants(',
         'if (!R30GetExtendedRawWvpForExactHud(original) &&',
         'if (FAILED(device->GetVertexShaderConstantF(')),
):
    try:
        check_exact_hud_raw_wvp(corrupt)
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 original HUD c64 mutation survived: ' + label)


# Exact lens PMTs are centre-eye projected screen effects. R85 keeps one
# original source ray. Quest 2026-11-01 01:23 HMD proof shows that an exact
# 405890 PMT c64 recorded while the game camera is synchronized already owns
# the common head rotation; applying head inverse again produces the observed
# opposite-head counter-lock. A tiny bounded eye translation may remain.
# Other Clr_SceneEffect variants retain flat/spatial WVP classification.
def check_exact_scene_effect_raw_wvp(source):
    scope = function_body(source, 'bool R30ExactSceneEffectScope(')
    require('RenderScope::SceneEffect', scope,
            'original Clr_SceneEffect exact shader producer')
    require('CorroboratesProjectedScreenEffect(scope)', scope,
            'EXE+0xCABE exact projected-lens producer')
    recover = function_body(source,
                            'bool R30GetExtendedRawWvpForExactSceneEffect(')
    for token in (
        'if (!outConstants || !R30ExactSceneEffectScope())',
        'GetLastRawGameWvpWrite(',
        'GetCurrentShaderEpoch(',
        'writeShader != currentShader',
        'writeShaderSerial != currentShaderSerial',
        'currentDraw > writeDrawSerial',
        'currentDraw - writeDrawSerial <= R30ExactHudRawWvpDrawWindow',
    ):
        require(token, recover, 'bounded original-lens raw c64 provenance')
    classifier = function_body(source,
                                'R30ScreenSpaceKind R30ClassifyScreenSpacePass(')
    require_order(
        classifier, 'CABE fusion precedes generic SceneEffect WVP classification',
        'if (semanticProjectedScreen)',
        'return R30ScreenSpaceKind::ProjectedScreenEffect2D;',
        'if (semanticSceneEffect)',
        'if (!R44GetOwnedRawOverlayWvp(rawWvp) &&',
        '!R30GetExtendedRawWvpForExactSceneEffect(rawWvp))',
        'R44ClassifyOwnedOverlayMatrix(rawWvp)'
    )
    eye = function_body(source, 'bool R30BuildScreenSpaceEyeConstants(')
    projected = eye[eye.index(
        'R30ScreenSpaceKind::ProjectedScreenEffect2D)'):]
    require_order(
        projected, 'exact C993 first, then CABE bounded raw WVP, before asymmetric eye-ray projection',
        'R30GetExactInlineProjectedLensRawWvp(',
        'if (!exactProjectedLensRaw &&',
        '!R44GetOwnedRawOverlayWvp(original) &&',
        '!R30GetExtendedRawWvpForExactSceneEffect(original))',
        'if (screenKind == R30ScreenSpaceKind::ProjectedScreenEffect2D)',
        'GetLatchedHeadInverse(',
        'R85UseRecordedCameraSync(',
        'for (int eye = 0; eye < 2; ++eye)',
        'ProjectionFromFov(',
        'stereo.eyeFov[eye]',
        'BuildProjectedSunRay(',
        'std::memcpy(eyeConstants[eye], &projectedT'
    )
    for token in (
        'exactProjectedLensPmtRaw',
        'recordedCameraSynced',
        'R85UseRecordedCameraSync(',
        'lensEyeInverse = IdentityMatrix()',
        'R85LensStereoTranslationScale = 0.025f',
        'outerFlareObject={}',
        'innerHeadInverse={}',
        'projectedObjectId, outerFlareObject,',
        'projectedObj=0x{:06X}',
    ):
        require(token, projected,
                'sun PMTs keep synchronized rotation while outer flare PMTs receive head inverse')
    exact_projected = function_body(
        source, 'bool R30GetExactInlineProjectedLensRawWvp(')
    for token in (
        'CurrentInlinePmt',
        'GetLastProjectedLensRawWvp(out, raw)',
        'OutRunVR::ProjectedLens::OwnsRawWvp(',
        'sourceCameraSynced = raw.cameraSynced;',
        'SAME_SOURCE_INLINE_PMT_NATIVE_C64',
    ):
        require(token, exact_projected,
                'exact inline C993 must use source-owned raw WVP receipt')
    if 'GetVertexShaderConstantF(' in exact_projected:
        raise SystemExit(
            'P0 exact inline C993 must not recover live possibly eye-mutated c64')
    for token in (
        '0x570002u',
        '0x570006u',
        '!IsExactInlineC993Object(0x57000Fu)',
        '!IsExactInlineC993Object(0x570010u)',
        'currentSourceSerial == raw.sourceSerial',
        'currentObject == pmt.objectId',
        'currentPoseEpoch == raw.poseEpoch',
        'currentShader == raw.shader',
        'currentShaderEpoch == raw.shaderEpoch',
    ):
        require(token, projected_lens,
                'exact projected C993 source contract')
    for forbidden in (
        'std::memcpy(eyeConstants[0], &stockT',
        'std::memcpy(eyeConstants[1], &stockT',
        'VR R69 FLARE FUSION',
    ):
        if forbidden in projected:
            raise SystemExit('P0 exact SceneEffect/CABE reverted to same-WVP fusion: ' + forbidden)
    fallback = eye[eye.index('if (!R44GetOwnedRawOverlayWvp(original))'):]
    require_order(
        fallback, 'flat/spatial SceneEffect retains original game WVP fallback',
        'if (!R30GetExtendedRawWvpForExactHud(original) &&',
        '!R30GetExtendedRawWvpForExactSceneEffect(original))',
        'else if (R30ExactSceneEffectScope())',
        'if (!R30GetExtendedRawWvpForExactSceneEffect(original))',
        'GetVertexShaderConstantF('
    )
    # Projected CABE now owns an earlier exclusive branch; two generic
    # fallbacks remain below, with three checked callsites across the owner.
    if (fallback.count('R30GetExtendedRawWvpForExactSceneEffect(original)') != 2 or
            eye.count('R30GetExtendedRawWvpForExactSceneEffect(original)') != 3):
        raise SystemExit('P0 exact SceneEffect/CABE raw-WVP coverage mismatch')

check_exact_scene_effect_raw_wvp(r30)
for label, mutant in (
    ('flat scene effect loses owned raw fallback',
     inject_one_function_token(
         r30, 'bool R30BuildScreenSpaceEyeConstants(',
         '!R30GetExtendedRawWvpForExactSceneEffect(original))',
         '!false)')),
    ('spatial lens raw WVP no longer checked',
     inject_one_function_token(
         r30, 'bool R30BuildScreenSpaceEyeConstants(',
         'else if (R30ExactSceneEffectScope())',
         'else if (false)')),
    ('generic alpha promoted as exact lens',
     inject_one_function_token(
         r30, 'bool R30GetExtendedRawWvpForExactSceneEffect(',
         'if (!outConstants || !R30ExactSceneEffectScope())',
         'if (!outConstants)')),
):
    try:
        check_exact_scene_effect_raw_wvp(mutant)
    except SystemExit:
        pass
    else:
        raise SystemExit('P0 SceneEffect WVP mutation survived: ' + label)



# R84 DX9Ex physical draw admission: pre-draw vetoes must not poison
# the tracked mono-backup gap, depth generation or draw statistics.
# This is the shipping R30 owner, not the separately compiled R26_SAFE.
r30_r84_admission = read('src/vr/d3d9/stereo_renderer_r30.cpp')

def check_r30_pre_draw_accounting(xyz, shader):
    for label, body, start, draw in (
        ('R30 XYZRHW/FVF142', xyz,
         '!OutRunVR::HudNativeSource::IsExactFixedFnRankHud(',
         'const HRESULT leftHr = leftDraw();'),
        ('R30 shader ScreenHud/SceneEffect', shader,
         'if (!leftWvpOk)', 'const HRESULT leftHr = actualDraw();'),
    ):
        if 'R29OwnerUndoStereoDrawCount(' in body:
            raise SystemExit(f'{label}: retired pre-GPU rollback returned')
        expected_accounting = 2 if label == 'R30 XYZRHW/FVF142' else 1
        for token in ('R29OwnerNoteStereoDrawWithoutMonoBackup();',
                      'R29OwnerNoteMainDepthContentWrite();'):
            if body.count(token) != expected_accounting:
                raise SystemExit(f'{label}: missing/duplicated physical accounting {token}')
        if label == 'R30 XYZRHW/FVF142':
            # DynamicVB may fail SetStreamSource before a physical LEFT Draw.
            # R30 therefore has two mutually exclusive accounting sites:
            # immediate for ordinary sources, deferred until the attempt bit
            # proves LEFT actually reached the driver.
            for token in (
                'const bool deferLeftAccounting =',
                'if (!deferLeftAccounting)',
                'const bool leftWasPhysicallyAttempted =',
                'if (deferLeftAccounting && leftWasPhysicallyAttempted)',
                'if (!leftWasPhysicallyAttempted)',
            ):
                require(token, body, label + ' deferred physical accounting')
            if body.index('R29OwnerNoteStereoDrawWithoutMonoBackup();') < body.index(start):
                raise SystemExit(label + ': accounting moved before exact source proof')
            require_order(body, label + ' source/proof before ordinary LEFT accounting',
                          start, 'if (!deferLeftAccounting)',
                          'R29OwnerNoteStereoDrawWithoutMonoBackup();', draw)
            require_order(body, label + ' attempted LEFT before deferred accounting',
                          draw, 'const bool leftWasPhysicallyAttempted =',
                          'if (deferLeftAccounting && leftWasPhysicallyAttempted)')
        else:
            require_order(body, label + ' source/WVP before GPU accounting',
                          start,
                          'R29OwnerNoteStereoDrawWithoutMonoBackup();',
                          'R29OwnerNoteMainDepthContentWrite();', draw)
    if 'R29OwnerUndoStereoDrawCount();' in shader:
        raise SystemExit('R30 shader: pre-GPU rollback must not undo a non-existent Draw')
    failed_upload = shader[shader.index('if (!leftWvpOk)'):]
    dirty_rollback = failed_upload[failed_upload.index('if (!restored)'):]
    require_order(dirty_rollback, 'R30 failed physical rollback cannot decline',
                  'if (!restored)', 'R29OwnerMarkRightDrawFailed();',
                  'R29OwnerArmMonoSafety();', 'return R30ScreenDrawAttempt::Handled(E_FAIL);')
    require_order(failed_upload, 'R30 left c64 upload failure returns without draw accounting',
                  'if (!leftWvpOk)',
                  'restored=restored&&outer.VerifyStockGraph(',
                  'if(!outer.Current())return R30ScreenDrawAttempt::Handled(E_FAIL);',
                  'if (!restored)',
                  '// A failed rollback owns this result even without a DIP.',
                  'return R30ScreenDrawAttempt::Declined();',
                  'R29OwnerNoteStereoDrawWithoutMonoBackup();',
                  'const HRESULT leftHr = actualDraw();')
    require_order(dirty_rollback, 'R30 restored setup must retain original source',
                  'return R30ScreenDrawAttempt::Handled(E_FAIL);',
                  'if(!sourceMatches())return abandonLeftSetup();',
                  'return R30ScreenDrawAttempt::Declined();')
    require_order(xyz, 'R30 physical rank and result proofs precede accounting',
                  'if (exactStage && !R30CaptureStagePhysicalSource(stageBefore))',
                  'if (exactGoal && !R30CaptureGoalPhysicalSource(goalBefore))',
                  '!OutRunVR::HudNativeSource::IsExactFixedFnRankHud(',
                  'R29OwnerNoteStereoDrawWithoutMonoBackup();')

xyz_body = function_body(r30_r84_admission, 'HRESULT R30ExecuteXyzrhwStereo(')
screen_body = function_body(r30_r84_admission, 'R30ScreenDrawAttempt R30TryScreenSpaceFovDraw(')
check_r30_pre_draw_accounting(xyz_body, screen_body)

def check_r30_bootstrap_veto(shader):
    bootstrap = shader[shader.index('R29OwnerTryBootstrapRightDepth(device, &bootstrapRestoreFailed);'):]
    require_order(bootstrap, 'R30 dirty bootstrap must veto before resampling',
                  'R29OwnerTryBootstrapRightDepth(device, &bootstrapRestoreFailed);',
                  'if (bootstrapRestoreFailed)',
                  'return R30ScreenDrawAttempt::Handled(E_FAIL);',
                  'frame = R29OwnerCaptureFrameSnapshot();')
    # Check the actual failure branch, not the later c64 rollback return.
    branch = shader[shader.index('if (bootstrapRestoreFailed)'):]
    if not branch.lstrip().startswith('if (bootstrapRestoreFailed)\n                    return R30ScreenDrawAttempt::Handled(E_FAIL);'):
        raise SystemExit('R30 dirty bootstrap can decline or continue drawing')

check_r30_bootstrap_veto(screen_body)
try:
    check_r30_bootstrap_veto(screen_body.replace(
        'return R30ScreenDrawAttempt::Handled(E_FAIL);',
        'return R30ScreenDrawAttempt::Declined();', 1))
except SystemExit:
    pass
else:
    raise SystemExit('R30 dirty bootstrap mutation survived')
for desc, mutant_xyz, mutant_shader in (
    ('premature XYZRHW accounting',
     xyz_body.replace('R29OwnerNoteStereoDrawWithoutMonoBackup();', '', 1)
             .replace('const bool exactRank = state.projectedWorldMarker;',
                      'R29OwnerNoteStereoDrawWithoutMonoBackup();\n'
                      'const bool exactRank = state.projectedWorldMarker;', 1),
     screen_body),
    ('premature shader accounting',
     xyz_body,
     screen_body.replace('R29OwnerNoteStereoDrawWithoutMonoBackup();', '', 1)
                .replace('if (!leftWvpOk)',
                         'R29OwnerNoteStereoDrawWithoutMonoBackup();\n'
                         'if (!leftWvpOk)', 1)),
    ('missing shader depth generation', xyz_body,
     screen_body.replace('R29OwnerNoteMainDepthContentWrite();', '', 1)),
    ('dirty shader rollback incorrectly permits lower draw', xyz_body,
     screen_body[:screen_body.index('if (!restored)', screen_body.index('if (!leftWvpOk)'))] +
     screen_body[screen_body.index('if (!restored)', screen_body.index('if (!leftWvpOk)')):].replace(
         'return R30ScreenDrawAttempt::Handled(E_FAIL);',
         'return R30ScreenDrawAttempt::Declined();', 1)),
    ('clean rollback loses source ownership proof', xyz_body,
     screen_body.replace('if(!sourceMatches())return abandonLeftSetup();\n                return R30ScreenDrawAttempt::Declined();',
                         'return R30ScreenDrawAttempt::Declined();', 1)),
    ('spurious native pre-draw undo', xyz_body,
     screen_body.replace('const HRESULT leftHr = actualDraw();',
                         'R29OwnerUndoStereoDrawCount();\n'
                         'const HRESULT leftHr = actualDraw();', 1)),
):
    try:
        check_r30_pre_draw_accounting(mutant_xyz, mutant_shader)
    except SystemExit:
        pass
    else:
        raise SystemExit('R84 pre-GPU draw accounting regression not detected: ' + desc)


print('P0 visual composition static contract: PASS')