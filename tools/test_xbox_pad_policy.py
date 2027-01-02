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
cases=[
("new FFB classification", "DI8DEVTYPE_GAMEPAD" in c and "PadInputPolicy::requiresDInput" in c),
("explicit backend preserved", "if (activeBackend == 0 && has_attached_ffb_wheel())" in c),
("Xbox-only shaping read both branches", h.count("PadInputPolicy::shapeSteering(")==2 and "bool steering = false" in h and "isXboxPad(" in h),
("wheel calibration intact", all(k in h for k in ["axisMaximum - axisRest","axisRest - axisMinimum","std::clamp(float(raw - axisRest) / float(span), 0.0f, 1.0f)"])),
("scope steering only", "update(gamepad, resolveJoystick, false, i == size_t(ADChannel::Steering))" in h),
("default 20% independent of wheel", "PadSteeringDeadZone = 0.2" in ini and "SteeringDeadZone = 0.0" in ini),
("standard Xbox capture before raw", 0<=ui.find("InputBinding mapped;")<ui.find("SDL_GetNumJoystickButtons(device.joystick);",ui.find("// Controller"))),
("binding fill uses complete format and explicit empty", all(k in h for k in ("[BindingsFormat]","PadInputPolicy::shouldFillMissing","explicitUnbound"))),
("profile load not auto merged", "bool readBindingIni(const std::filesystem::path& iniPath, bool recoverPartial = false)" in h and "readBindingIni(Module::BindingsIniPath, true)" in c),
("recognized active controller identity available to texture selection", "Game::MappedPromptPadType" in h and "Game::MappedPromptPadType" in tex),
("texture fallback logs and exact regular-file resolution", "Pad prompt atlas" in tex and "padFileExists" in tex),
("existing rumble path present", "setVibration(" in h and "VibrationMode = 1" in ini),
("existing no runtime atlas switching", ("if (padType == nullptr" in tex or "padFamily.Observe" in tex)),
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
 assert(!shouldFillMissing(true,false,false,false,false));
 assert(!shouldFillMissing(true,true,true,false,false));
 assert(!shouldFillMissing(true,true,false,true,false));
 assert(!shouldFillMissing(true,true,false,false,true));
 assert(!shouldFillMissing(false,true,false,false,false));
 assert(shouldFillMissing(true,true,false,false,false));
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
print(f"REGRESSION FAILURES={n}")
sys.exit(1 if n else 0)

