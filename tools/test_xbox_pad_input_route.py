#!/usr/bin/env python3
"""Compile verbatim InputBinding/InputAction from a candidate using a narrow SDL shim.
All normalization, source selection and controller identity are production code."""
from pathlib import Path
import tempfile,subprocess,sys
root=Path(sys.argv[1]).resolve()
s=(root/'src/input_manager.hpp').read_text()
pre=r'''
#include <algorithm>
#include <cmath>
#include <string>
#include <cstdint>
#include <utility>
#include <functional>
#include <vector>
#include <array>
#include <atomic>
#include <filesystem>
#include <cctype>
#include <cassert>
#include <iostream>
#include "pad_input_policy.hpp"
using Uint8=uint8_t; using Uint16=uint16_t; using Sint16=int16_t; using SDL_JoystickID=uint32_t;
enum SDL_GamepadButton{SDL_GAMEPAD_BUTTON_INVALID=-1, SDL_GAMEPAD_BUTTON_SOUTH,SDL_GAMEPAD_BUTTON_EAST};
enum SDL_GamepadAxis{SDL_GAMEPAD_AXIS_LEFTX,SDL_GAMEPAD_AXIS_LEFTY,SDL_GAMEPAD_AXIS_RIGHTX,SDL_GAMEPAD_AXIS_RIGHTY,SDL_GAMEPAD_AXIS_LEFT_TRIGGER,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER};
enum SDL_Scancode{SDL_SCANCODE_ESCAPE};
enum SDL_GamepadType{SDL_GAMEPAD_TYPE_UNKNOWN,SDL_GAMEPAD_TYPE_XBOX360,SDL_GAMEPAD_TYPE_XBOXONE,SDL_GAMEPAD_TYPE_PS3,SDL_GAMEPAD_TYPE_PS4,SDL_GAMEPAD_TYPE_PS5,SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT,SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT,SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR,SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO};
enum SDL_JoystickType{SDL_JOYSTICK_TYPE_UNKNOWN,SDL_JOYSTICK_TYPE_GAMEPAD,SDL_JOYSTICK_TYPE_WHEEL};
constexpr Uint8 SDL_HAT_CENTERED=0;
constexpr int XINPUT_GAMEPAD_TRIGGER_THRESHOLD=30;
struct SDL_Joystick{int id;SDL_JoystickType type;Sint16 axis=0;bool button=false;Uint8 hat=0;};
enum SDL_GamepadBindingType{SDL_GAMEPAD_BINDTYPE_NONE,SDL_GAMEPAD_BINDTYPE_BUTTON,SDL_GAMEPAD_BINDTYPE_AXIS,SDL_GAMEPAD_BINDTYPE_HAT};
struct SDL_GamepadBinding{SDL_GamepadBindingType input_type; union{int button;struct{int axis,axis_min,axis_max;}axis;}input;SDL_GamepadBindingType output_type;union{int button;struct{SDL_GamepadAxis axis;int axis_min,axis_max;}axis;}output;};
struct SDL_Gamepad{SDL_Joystick* joystick;SDL_GamepadType type;Sint16 axis=0;bool button=false;std::vector<SDL_GamepadBinding> mappings{};};
SDL_Gamepad* pads[8]{};
bool keyboard[2]{};
SDL_Gamepad* SDL_GetGamepadFromID(int id){return pads[id];}
SDL_GamepadType SDL_GetGamepadType(SDL_Gamepad* p){return p->type;}
SDL_GamepadType SDL_GetRealGamepadType(SDL_Gamepad* p){return p->type;}
SDL_GamepadBinding **SDL_GetGamepadBindings(SDL_Gamepad *p,int *n){*n=int(p->mappings.size());auto **r=(SDL_GamepadBinding**)malloc(sizeof(void*)*(*n+1));for(int i=0;i<*n;i++)r[i]=&p->mappings[i];r[*n]=nullptr;return r;}
void SDL_free(void* p){free(p);}
SDL_Joystick* SDL_GetGamepadJoystick(SDL_Gamepad* p){return p->joystick;}
SDL_JoystickType SDL_GetJoystickType(SDL_Joystick* j){return j->type;}
int SDL_GetJoystickID(SDL_Joystick* j){return j->id;}
Sint16 SDL_GetGamepadAxis(SDL_Gamepad* p,SDL_GamepadAxis){return p->axis;}
bool SDL_GetGamepadButton(SDL_Gamepad* p,SDL_GamepadButton){return p->button;}
Sint16 SDL_GetJoystickAxis(SDL_Joystick* j,int){return j->axis;}
bool SDL_GetJoystickButton(SDL_Joystick* j,int){return j->button;}
Uint8 SDL_GetJoystickHat(SDL_Joystick* j,int){return j->hat;}
const bool* SDL_GetKeyboardState(void*){return keyboard;}
namespace Settings{float PadSteeringDeadZone=.2f;float SteeringDeadZone=0.f;}
namespace Game {
 enum class GamepadType{None,PC,Xbox,PS,Switch};
 std::atomic<GamepadType> MappedPromptPadType{GamepadType::None};
}
'''
# Exact copied production fragments, omit only display/serialization helpers.
body=s[s.index('enum class InputSourceType'):s.index('\n\tstd::string displayName(',s.index('struct InputBinding'))]+'\n};\n'
a=s[s.index('class InputAction\n'):s.index('// ReadSwitch translates',s.index('class InputAction\n'))]
main=r'''
int main(){
 SDL_Joystick jx{1,SDL_JOYSTICK_TYPE_GAMEPAD,1600,true};
 SDL_Joystick jw{2,SDL_JOYSTICK_TYPE_WHEEL,1600,true};
 SDL_Joystick ju{3,SDL_JOYSTICK_TYPE_UNKNOWN,1600,true};
 SDL_Joystick jp{4,SDL_JOYSTICK_TYPE_GAMEPAD,1600,true};
 SDL_Gamepad x{&jx,SDL_GAMEPAD_TYPE_XBOXONE,1600,true};
 SDL_Gamepad spoof{&jw,SDL_GAMEPAD_TYPE_XBOXONE,1600,true};
 SDL_Gamepad u{&ju,SDL_GAMEPAD_TYPE_UNKNOWN,1600,true};
 SDL_Gamepad ps{&jp,SDL_GAMEPAD_TYPE_PS5,1600,true};
 pads[1]=&x;pads[2]=&spoof;pads[3]=&u;pads[4]=&ps;
  SDL_GamepadBinding stick{};stick.input_type=SDL_GAMEPAD_BINDTYPE_AXIS;stick.input.axis={0,-32768,32767};stick.output_type=SDL_GAMEPAD_BINDTYPE_AXIS;stick.output.axis={SDL_GAMEPAD_AXIS_LEFTX,-32768,32767};x.mappings={stick};
 const auto resolve=[&](const InputBinding& b)->SDL_Joystick* {
   if(b.deviceGuid=="x")return &jx;if(b.deviceGuid=="w")return &jw;
   if(b.deviceGuid=="u")return &ju;if(b.deviceGuid=="p")return &jp;return nullptr;};
 InputBinding standard(SDL_GAMEPAD_AXIS_LEFTX);
 InputBinding oldRaw=InputBinding::joystickAxis("x",0,0);
 const auto wheel=InputBinding::joystickAxis("w",0,0);
 const auto unknown=InputBinding::joystickAxis("u",0,0);
 const auto playstation=InputBinding::joystickAxis("p",0,0);
 const auto pedal=InputBinding::joystickAxis("x",0,0,false,InputBinding::AxisMode::FromRest);
 bool xbox=false;
 assert(standard.read(&x,resolve,true,&xbox)==0&&xbox);
 assert(oldRaw.read(&x,resolve,true,&xbox)==0&&xbox);
 assert(standard.read(&spoof,resolve,true,&xbox)>0.04f&&!xbox);
 assert(wheel.read(&x,resolve,true,&xbox)>0.04f&&!xbox);
 assert(unknown.read(&x,resolve,true,&xbox)>0.04f&&!xbox);
 assert(playstation.read(&x,resolve,true,&xbox)>0.04f&&!xbox);
 assert(pedal.read(&x,resolve,false,&xbox)>0.04f&&!xbox);
 assert(standard.read(&x,resolve,false,&xbox)>0.04f&&!xbox);
 // Separate Xbox per-pad steering from the original general/wheel setting.
 // The actual production read functions must bypass the general threshold for
 // authenticated signed Xbox stick only, never a raw wheel or ordinary axis.
 unsigned sweep=0;
 for(float dz:{0.f,.2f,.5f}) {
   Settings::PadSteeringDeadZone=dz;
   float previous=-2.f;
   for(int raw=-32768;raw<=32767;++raw) {
     x.axis=jx.axis=static_cast<Sint16>(raw);
     Settings::SteeringDeadZone=0.f;const auto a=standard.read(&x,resolve,true,&xbox);assert(xbox);
     const auto r=oldRaw.read(&x,resolve,true,&xbox);assert(xbox&&std::fabs(a-r)<.00002f);
     Settings::SteeringDeadZone=.49f;const auto b=standard.read(&x,resolve,true,&xbox);assert(xbox&&a==b);
     assert(std::isfinite(a)&&a>=-1.f&&a<=1.f&&a>=previous);previous=a;
     if(std::abs(raw/(raw>=0?32767.f:32768.f))<=dz)assert(a==0.f);
     ++sweep;
   }
 }
 Settings::PadSteeringDeadZone=.2f;Settings::SteeringDeadZone=.49f;x.axis=jx.axis=13107;
 assert(standard.read(&x,resolve,true,&xbox)>0.f&&xbox);
 assert(standard.read(&x,resolve,false,&xbox)==0.f&&!xbox);
 assert(wheel.read(&x,resolve,true,&xbox)>0.04f&&!xbox);
 for(int k=-127;k<=127;++k)assert(int(std::ceil((float(k)/127.f)*127.f))==k);
 Settings::SteeringDeadZone=0.f;
 std::cout<<"actual production Xbox signed stick raw sweep="<<sweep<<"; separate generic deadzone, normalized endpoints and quantization PASS\n";
 x.axis=6554; assert(standard.read(&x,resolve,true,&xbox)<.0001f);
 x.axis=32767;assert(standard.read(&x,resolve,true)==1.f);
 x.axis=-32768;assert(standard.read(&x,resolve,true)==-1.f);
 jx.axis=-32768;assert(oldRaw.read(&x,resolve,true)==-1.f);
 oldRaw.negate=true;assert(oldRaw.read(&x,resolve,true)==1.f);
 Settings::PadSteeringDeadZone=.5f;x.axis=13107;
 assert(standard.read(&x,resolve,true)==0.f);
 assert(wheel.read(&x,resolve,true)>0.04f);
 Settings::PadSteeringDeadZone=.2f;
 InputAction a;a.add(wheel);a.add(standard);
 x.axis=2000;
 assert(a.update(&x,resolve,false,true).currentValue>0.04f);
 assert(!a.getState().xboxSteering);
 x.axis=16384;
 assert(a.update(&x,resolve,false,true).xboxSteering);
 InputAction sw;sw.add(InputBinding::joystickButton("x",0,0));
 Game::MappedPromptPadType.store(Game::GamepadType::None);
 sw.update(&spoof,resolve,true);
 assert(Game::MappedPromptPadType.load()==Game::GamepadType::Xbox);
 InputAction keys;keys.add(InputBinding(SDL_SCANCODE_ESCAPE));keyboard[0]=true;
 keys.update(&x,resolve,true);
 assert(Game::MappedPromptPadType.load()==Game::GamepadType::Xbox);
 Game::MappedPromptPadType.store(Game::GamepadType::None);
 InputAction rawWheel;rawWheel.add(InputBinding::joystickButton("w",0,0));rawWheel.update(&x,resolve,true);
 assert(Game::MappedPromptPadType.load()==Game::GamepadType::None);
 InputAction rawPS;rawPS.add(InputBinding::joystickButton("p",0,0));rawPS.update(&x,resolve,true);
 assert(Game::MappedPromptPadType.load()==Game::GamepadType::PS);

 // Exercise production atlas search using Windows-like case-insensitive disk
 // lookup. The existing cache string would miss mismatched path case.
 auto base=std::filesystem::path("textures/load"), pack=std::filesystem::path("SPR_SPRANI_SUMO_FE_CVT_EXST");
 auto indexed=std::filesystem::path("7_31C58963_512x256.dds"), plain=std::filesystem::path("31C58963_512x256.dds");
 const auto lower=[](std::string v){for(char& c:v)c=char(std::tolower((unsigned char)c));return v;};
 const auto exactPad=base/"Xbox"/"spr_sprani_sumo_fe_cvt_Exst"/plain;
 const auto found=PadInputPolicy::choosePadAtlas(base,pack,std::filesystem::path("Xbox"),indexed,plain,[&](auto p){return lower(p.generic_string())==lower(exactPad.generic_string());});
 assert(!found.empty()&&lower(found.generic_string())==lower(exactPad.generic_string()));
 auto noPS=PadInputPolicy::choosePadAtlas(base,pack,std::filesystem::path("PlayStation"),indexed,plain,[&](auto p){return lower(p.generic_string())==lower(exactPad.generic_string());});
 assert(noPS.empty()); // never grab Xbox on PS
 auto noKeyboard=PadInputPolicy::choosePadAtlas(base,pack,std::filesystem::path("Keyboard"),indexed,plain,[&](auto p){return lower(p.generic_string())==lower(exactPad.generic_string());});
 assert(noKeyboard.empty());
 std::cout<<"production InputBinding/InputAction, matched raw identity, scope, wheel, PS/unknown, mixed and atlas route fixture PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
 exe=Path(d)/'test'
 subprocess.run(['g++','-std=c++17','-Wall','-I',str(root/'src'),'-x','c++','-','-o',str(exe)],input=pre+body+a+main,text=True,check=True)
 subprocess.run([str(exe)],check=True)

