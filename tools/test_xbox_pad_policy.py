#!/usr/bin/env python3
"""Regression gate for the exact 2D / VR source inputs.
Portable, not Windows or game hardware validation.
"""
import pathlib,sys,subprocess,tempfile
root=pathlib.Path(sys.argv[1])
read=lambda path:(root/path).read_text(encoding="utf-8-sig")
h=read('src/input_manager.hpp')
c=read('src/input_manager.cpp')
ui=read('src/overlay/input_bindings_ui.cpp')
tex=read('src/hooks_textures.cpp')
ini=read('OutRun2006Tweaks.ini')
plugin=read('src/plugin.hpp')
cases=[
("new FFB classification", "DI8DEVTYPE_GAMEPAD" in c and "PadInputPolicy::requiresDInput" in c),
("explicit backend preserved", "if (configuredBackend == 0)" in c and "PadInputPolicy::selectBackend" in c),
("Xbox-only physical-stick steering shaping, standard and calibrated raw", h.count("PadInputPolicy::shapeSteering(")==2 and "bool steering = false" in h and "isXboxPad(gamepad) && mappedAxisIsPhysicalStick(gamepad, axis)" in h and "isXboxPad(mappedPad) && mappedStickAxisForRaw(mappedPad, controlIndex)" in h),
("wheel calibration intact", all(k in h for k in ["axisMaximum - axisRest","axisRest - axisMinimum","std::clamp(float(raw - axisRest) / float(span), 0.0f, 1.0f)"])),
("scope steering only", "update(gamepad, resolveJoystick, false, i == size_t(ADChannel::Steering))" in h),
("default 20% independent of wheel, registered and declared", "PadSteeringDeadZone = 0.2" in ini and "SteeringDeadZone = 0.0" in ini and '"PadSteeringDeadZone", 0.2f' in c and "extern Setting<float> PadSteeringDeadZone" in plugin),
("standard Xbox capture before raw", 0<=ui.find("capture_mapped(primary, true)")<ui.find("SDL_GetNumJoystickButtons(device.joystick);",ui.find("// Controller"))),
("binding fill uses complete format and explicit empty", all(k in h for k in ("[BindingsFormat]","PadInputPolicy::shouldRecoverMissing","explicitUnbound"))),
("profile load not auto merged", "bool readBindingIni(const std::filesystem::path& iniPath, bool recoverPartial = false)" in h and "readBindingIni(Module::BindingsIniPath, true)" in c),
("recognized active controller identity shared safely with texture selection", "Game::MappedPromptPadType" in h and "Game::MappedPromptPadType.load()" in tex and "std::atomic<GamepadType> MappedPromptPadType" in plugin),
("known-atlas-only exact regular-file resolution, existing unrelated cache path", "const bool padAtlas = isUITexture" in tex and "if (!padAtlas) return FileSystem.exists(path);" in tex and "std::filesystem::is_regular_file(path, ec)" in tex),
# This repository's historical generic template stays 0. The integrated Korean
# release packager separately verifies the approved packaged default is 1/7,
# impulse 0, wheel FFB off; do not change or test the generic source as if it
# were the integrated user delivery.
("existing rumble path and source template retained", "setVibration(" in h and "VibrationMode = 0" in ini and "ImpulseVibrationMode = 0" in ini),
("first effective family retained for texture lifetime", ("if (!padFamilyLocked)" in tex and "padFamilyLocked = true;" in tex) or ("padFamily.Observe" in tex and "Game::CurrentPadType.load()" in tex)),
("native game sensitivity path retained; Xbox output rounds symmetrically", "Sumo_CalcSteerSensitivity_wrapper(cur, prev)" in h and "std::lround(volumes[i].currentValue * 127.0f)" in h),
]
n=0
for name,ok in cases:
 print(('PASS' if ok else 'FAIL')+' '+name); n+=not ok
# Actual shared maths and policies tested via portable compiler against production header.
if (root/'src/pad_input_policy.hpp').is_file():
 cpp=r"""
#include "pad_input_policy.hpp"
#include <cassert>
#include <limits>
using namespace PadInputPolicy;
int main(){
 assert(!requiresDInput(true, true)); // known gamepad FFB
 assert(requiresDInput(true, false)); // driving / unknown FFB
 assert(!requiresDInput(false,false)); // non-FFB
 assert(!shouldRecoverMissing(false,false,true,false));
 assert(!shouldRecoverMissing(true,true,true,false));
 assert(!shouldRecoverMissing(true,false,false,false));
 assert(!shouldRecoverMissing(true,false,true,true));
 assert(shouldRecoverMissing(true,false,true,false));
 assert(selectBackend(1,2,true)==1 && selectBackend(2,0,false)==2 && selectBackend(3,0,true)==3);
 assert(selectBackend(0,0,true)==0 && selectBackend(0,2,false)==2);
 assert(selectBackend(0,-1,true)==2 && selectBackend(0,-1,false)==0);
 assert(shapeSteering(0.0488296f,.2f)==0);
 assert(shapeSteering(.2f,.2f)==0);
 assert(shapeSteering(.2001f,.2f)<.001);
 assert(shapeSteering(-.2001f,.2f)>-.001);
 assert(shapeSteering(.5f,.2f)<.3f);
 assert(shapeSteering(1,.2)==1 && shapeSteering(-1,.2)==-1);
 assert(shapeSteering(.5f,.2f)==-shapeSteering(-.5f,.2f));
 assert(shapeSteering(std::numeric_limits<float>::infinity(),.2f)==0);
 assert(shapeSteering(.3f,std::numeric_limits<float>::quiet_NaN())>0);
 float prev=0;
 for(int i=0;i<=1000;i++){float v=shapeSteering(i/1000.f,.2f);assert(v>=prev);prev=v;}
}
"""
 with tempfile.TemporaryDirectory() as d:
  exe=pathlib.Path(d)/'test'
  x=subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-I',str(root/'src'),'-x','c++','-','-o',str(exe)],input=cpp,text=True)
  if x.returncode==0: x=subprocess.run([str(exe)])
  print(('PASS' if x.returncode==0 else 'FAIL')+' compiled portable C++ policy cases')
  n+=x.returncode!=0
else:
 # Baseline functions in InputBinding::read: exact threshold and normalization.
 # Demonstrate failure of two target outcomes independently of header absence.
 assert "if (abs(raw) < deadzone)" in h and "value = raw / StickRange;" in h
 assert "std::clamp(float(raw - axisRest) / float(span)" in h
 raw_steer=1600/32767
 edge=6553/32768
 assert raw_steer>0.04 and edge>0.19
 print("FAIL raw Xbox center drift 1600/32767:",raw_steer,"expected 0")
 print("FAIL stock pad threshold jump 6553/32768:", edge,"expected continuous near 0")
 n+=2
# The actual production texture selection block is compiled separately with
# synthetic files; the previous private diagnostic log/helper identifier is
# not a correctness requirement and is intentionally not imported.
atlas_fixture=root/'tools/test_xbox_pad_atlas_compatibility.py'
if atlas_fixture.is_file():
 x=subprocess.run([sys.executable,str(atlas_fixture),str(root)])
 print(('PASS' if x.returncode==0 else 'FAIL')+' extracted actual atlas path and session family cases');n+=x.returncode!=0
else:
 print('FAIL missing actual atlas compatibility fixture');n+=1
f11_fixture=root/'tools/test_xbox_pad_f11_capture.py'
if f11_fixture.is_file():
 x=subprocess.run([sys.executable,str(f11_fixture),str(root)])
 print(('PASS' if x.returncode==0 else 'FAIL')+' extracted actual F11 capture and physical release cases');n+=x.returncode!=0
else:
 print('FAIL missing actual F11 capture fixture');n+=1
glyph_fixture=root/'tools/test_ko_f11_glyph_coverage.py'
if glyph_fixture.is_file():
 x=subprocess.run([sys.executable,str(glyph_fixture),str(root)])
 print(('PASS' if x.returncode==0 else 'FAIL')+' exact visible F11 glyph guard coverage');n+=x.returncode!=0
else:
 print('FAIL missing actual F11 glyph coverage fixture');n+=1
print(f"REGRESSION FAILURES={n}")
sys.exit(1 if n else 0)

