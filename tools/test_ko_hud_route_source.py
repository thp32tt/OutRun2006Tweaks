#!/usr/bin/env python3
from pathlib import Path
import re
root=Path(__file__).resolve().parents[1]
overlay=(root/'src/overlay/hooks_overlay.cpp').read_text(encoding='utf-8')
runtime=(root/'src/ko_desktop_runtime.cpp').read_text(encoding='utf-8')
backend=(root/'src/vr/d3d9/stereo_renderer_r30_r26_safe.cpp').read_text(encoding='utf-8')
split=overlay[overlay.index('if(KoDesktop::splitHudDrawData'):overlay.index('// In gameplay the VR draw hooks')]
assert 'RenderScope::ScreenHud' in split and 'RenderScope::ScreenOverlay2D' in split
assert split.index('beginHudStereoPass')<split.index('RenderScope::ScreenHud')<split.index('RenderDrawData(&koHudData)')<split.index('endHudStereoPass')
assert re.search(r'if\(ordinaryF11\)\s*\{\s*OutRunVR::GameSemantic::ScopedExternalOverlaySemantic ordinaryScope\(\s*OutRunVR::GameSemantic::RenderScope::ScreenOverlay2D\);\s*ImGui_ImplDX9_RenderDrawData\(&mainData\)',split)
assert 'return;' in split
assert 'hudGate.maySuppress()' in runtime and 'hudGate.record(success)' in runtime and 'hudGate.reset()' in runtime
assert 'if(koHud&&!finiteWorldLock)return false' in backend
assert 'R30HudPlaneViewZ(koHud)' in backend
assert 'const auto expectedScope=koHud?OutRunVR::GameSemantic::RenderScope::ScreenHud:' in backend
assert 'if(koHud){KoDesktop::hudStereoResult(false);return D3D_OK;}' in backend
assert 'if(koHud)KoDesktop::hudStereoResult(f11PairComplete);' in backend
print('KO HUD separate native/F11 owner source fence PASS; runtime UNTESTED')
