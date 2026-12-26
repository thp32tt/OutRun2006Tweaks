#!/usr/bin/env python3
from pathlib import Path
root=Path(__file__).resolve().parents[1]
runtime=(root/'src/ko_desktop_runtime.cpp').read_text(encoding='utf-8')
overlay=(root/'src/overlay/hooks_overlay.cpp').read_text(encoding='utf-8')
backend=(root/'src/vr/d3d9/stereo_renderer_r30_r26_safe.cpp').read_text(encoding='utf-8')
r7=(root/'src/vr/d3d9/stereo_renderer_r7.inc').read_text(encoding='utf-8')
# Separate opt-ins, preserve previous AC 2D admission + no broad state expansion.
for marker in ('enable-ko-ac2d-menu.flag','enable-ko-ac2d-hud.flag','enable-ko-acvr-theater.flag','enable-ko-acvr-hud.flag'):
    assert marker in runtime
assert 'enable-ko-v003-field' not in runtime
assert 'AcMenu::accepts(false,state,gameplay)' in runtime
assert 'Settings::UILetterboxing>0&&VrTheater::accepts(state,gameplay)' in runtime
assert 'vrHudOptIn&&HudPolicy::admitsVrRace(state,gameplay)' in runtime
assert 'armedDesktopState==0x10' in runtime
assert 'hudGate.maySuppress()' in runtime and 'hudGate.reset()' in runtime
split=overlay[overlay.index('if(KoDesktop::splitHudDrawData'):overlay.index('// In gameplay the VR draw hooks')]
assert split.index('beginHudStereoPass')<split.index('RenderScope::ScreenHud')<split.index('RenderDrawData(&koHudData)')<split.index('endHudStereoPass')
assert 'RenderScope::ScreenOverlay2D' in split and 'return;' in split
assert 'AcDesktopResetCovered.load' in overlay and 'KoDesktop::deviceLost();' in overlay
start=backend.index('bool R30PrepareExternalImGuiProjection(')
fn=backend[start:backend.index('bool R30IsExactResultHudDraw()',start)]
assert 'if(koHud&&!finiteWorldLock)return false;' in fn
assert 'R30HudPlaneViewZ(koHud)' in fn
assert 'OutRunVR::DinoSidecar::ActiveExternalStereoMesh' in fn
assert 'OutRunVR::GameSemantic::ExternalVehicleSemanticDepth!=0' in fn
assert 'OutRunVR::GameSemantic::QueueRenderActive()' in fn
assert '!R7NativeOrderedMainScreenAllowed()' in fn
assert '~KoAcDrawReceipt(){if(active)KoDesktop::hudStereoResult(success);}' in fn
assert 'return koHud?D3D_OK:E_NOTIMPL;' in fn and 'restoredFirstEye ? (koHud?D3D_OK:E_NOTIMPL)' in fn
assert 'R7NativeOuterRasterScope nativeOuter;' in fn and 'rightGeneration,rightFrame' in fn
assert fn.index('nativeOuter.Complete(SUCCEEDED(rightHr)&&nativeRasterRestored')<fn.index('koReceipt.success =')
assert 'rightCurrent() && !FrameStereoIncomplete && !FrameRightDrawFailed' in fn
assert '(!koHadReplay || ExternalAtomicReplayEpoch==PresentEpoch)' in fn
assert 'if(!koHud)++R30ExternalImGuiStereoDraws;' in fn
assert 'R30SafeCandidateRaw(device' in backend[backend.index('const HRESULT externalImGui = R30TryExternalImGuiIndexed('):]
assert 'R7NativeNonBodyCommand(command,passenger)' in r7
assert 'if(!ok&&FrameCurrent())ExternalAtomicReplayEpoch=0;' in r7
print('AC KO VR theater + HUD owner/AC private replay fences PASS; RUNTIME UNTESTED')
