#!/usr/bin/env python3
"""Read-only exact production-core manager fixture. SDL/Windows/UI stubs only."""
import pathlib, subprocess, tempfile, sys
ROOT=pathlib.Path(sys.argv[1])
h=(ROOT/'src/input_manager.hpp').read_text()
c=(ROOT/'src/input_manager.cpp').read_text()
def section(x,a,b):
 i=x.index(a);return x[i:x.index(b,i)]
pre=r'''
#include <array>
#include <algorithm>
#include <cmath>
#include <mutex>
#include <memory>
#include <atomic>
#include <cassert>
#include <vector>
#include <string>
#include <string_view>
#include <cstring>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <iterator>
#include <optional>
#include <iostream>
#include <functional>
#include "pad_input_policy.hpp"
#define stricmp strcasecmp
using Uint8=uint8_t;using Uint16=uint16_t;using Sint16=int16_t;
using SDL_JoystickID=int;using WORD=uint16_t;
enum SDL_GamepadType{SDL_GAMEPAD_TYPE_UNKNOWN,SDL_GAMEPAD_TYPE_XBOX360,SDL_GAMEPAD_TYPE_XBOXONE,SDL_GAMEPAD_TYPE_PS3,SDL_GAMEPAD_TYPE_PS4,SDL_GAMEPAD_TYPE_PS5,SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT,SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT,SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR,SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO};
enum SDL_JoystickType{SDL_JOYSTICK_TYPE_UNKNOWN,SDL_JOYSTICK_TYPE_GAMEPAD,SDL_JOYSTICK_TYPE_WHEEL};
enum SDL_GamepadButton{SDL_GAMEPAD_BUTTON_INVALID=-1,SDL_GAMEPAD_BUTTON_SOUTH,SDL_GAMEPAD_BUTTON_EAST,SDL_GAMEPAD_BUTTON_WEST,SDL_GAMEPAD_BUTTON_NORTH,SDL_GAMEPAD_BUTTON_BACK,SDL_GAMEPAD_BUTTON_GUIDE,SDL_GAMEPAD_BUTTON_START,SDL_GAMEPAD_BUTTON_LEFT_STICK,SDL_GAMEPAD_BUTTON_RIGHT_STICK,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,SDL_GAMEPAD_BUTTON_DPAD_UP,SDL_GAMEPAD_BUTTON_DPAD_DOWN,SDL_GAMEPAD_BUTTON_DPAD_LEFT,SDL_GAMEPAD_BUTTON_DPAD_RIGHT};
#define SDL_GAMEPAD_BUTTON_A SDL_GAMEPAD_BUTTON_SOUTH
#define SDL_GAMEPAD_BUTTON_B SDL_GAMEPAD_BUTTON_EAST
#define SDL_GAMEPAD_BUTTON_X SDL_GAMEPAD_BUTTON_WEST
#define SDL_GAMEPAD_BUTTON_Y SDL_GAMEPAD_BUTTON_NORTH
enum SDL_GamepadAxis{SDL_GAMEPAD_AXIS_INVALID=-1,SDL_GAMEPAD_AXIS_LEFTX,SDL_GAMEPAD_AXIS_LEFTY,SDL_GAMEPAD_AXIS_RIGHTX,SDL_GAMEPAD_AXIS_RIGHTY,SDL_GAMEPAD_AXIS_LEFT_TRIGGER,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER};
enum SDL_GamepadBindingType{SDL_GAMEPAD_BINDTYPE_NONE,SDL_GAMEPAD_BINDTYPE_BUTTON,SDL_GAMEPAD_BINDTYPE_AXIS,SDL_GAMEPAD_BINDTYPE_HAT};
struct SDL_GamepadBinding{SDL_GamepadBindingType input_type; union{int button;struct{int axis,axis_min,axis_max;}axis;struct{int hat,hat_mask;}hat;}input;SDL_GamepadBindingType output_type;union{int button;struct{SDL_GamepadAxis axis;int axis_min,axis_max;}axis;}output;};
enum SDL_Scancode{SDL_SCANCODE_UNKNOWN,SDL_SCANCODE_LEFT,SDL_SCANCODE_RIGHT,SDL_SCANCODE_UP,SDL_SCANCODE_DOWN,SDL_SCANCODE_W,SDL_SCANCODE_D,SDL_SCANCODE_ESCAPE,SDL_SCANCODE_RETURN,SDL_SCANCODE_E,SDL_SCANCODE_F,SDL_SCANCODE_F1,SDL_SCANCODE_F2,SDL_SCANCODE_F10,SDL_SCANCODE_F11,SDL_SCANCODE_F12,SDL_SCANCODE_Y,SDL_SCANCODE_X,SDL_SCANCODE_Z};
constexpr Uint8 SDL_HAT_CENTERED=0;constexpr int XINPUT_GAMEPAD_TRIGGER_THRESHOLD=30;
struct SDL_Joystick{int id;SDL_JoystickType type;Sint16 axis=0;bool button=false;Uint8 hat=0;};
struct SDL_Gamepad{SDL_Joystick* joystick;SDL_GamepadType type;Sint16 axis=0;bool button=false;std::vector<SDL_GamepadBinding> mappings{};SDL_GamepadType realType=SDL_GAMEPAD_TYPE_UNKNOWN;};
SDL_Gamepad* pads[8]{};bool keyboard[64]{};
const char* SDL_GetJoystickName(SDL_Joystick*){return "fixture";}void SDL_CloseJoystick(SDL_Joystick*){}
SDL_Gamepad* SDL_GetGamepadFromID(int id){return pads[id];} SDL_Gamepad* SDL_OpenGamepad(int id){return pads[id];}void SDL_CloseGamepad(SDL_Gamepad*){}void SDL_RumbleGamepad(SDL_Gamepad*,int,int,int){}
SDL_GamepadType SDL_GetGamepadType(SDL_Gamepad* p){return p->type;}
SDL_GamepadType SDL_GetRealGamepadType(SDL_Gamepad* p){return p->realType==SDL_GAMEPAD_TYPE_UNKNOWN?p->type:p->realType;}
SDL_Joystick* SDL_GetGamepadJoystick(SDL_Gamepad* p){return p?p->joystick:nullptr;}
SDL_JoystickType SDL_GetJoystickType(SDL_Joystick* j){return j->type;}
int SDL_GetJoystickID(SDL_Joystick* j){return j->id;}int SDL_GetGamepadID(SDL_Gamepad* p){return p->joystick->id;}
Sint16 SDL_GetGamepadAxis(SDL_Gamepad* p,SDL_GamepadAxis){return p->axis;} bool SDL_GetGamepadButton(SDL_Gamepad* p,SDL_GamepadButton){return p->button;}
Sint16 SDL_GetJoystickAxis(SDL_Joystick* j,int){return j->axis;}bool SDL_GetJoystickButton(SDL_Joystick* j,int){return j->button;}Uint8 SDL_GetJoystickHat(SDL_Joystick* j,int){return j->hat;}
const bool* SDL_GetKeyboardState(void*){return keyboard;}
SDL_GamepadBinding **SDL_GetGamepadBindings(SDL_Gamepad *p,int *n){*n=int(p->mappings.size());auto **r=(SDL_GamepadBinding**)malloc(sizeof(void*)*(*n+1));for(int i=0;i<*n;i++)r[i]=&p->mappings[i];r[*n]=nullptr;return r;}
void SDL_free(void* p){free(p);}
SDL_Scancode SDL_GetScancodeFromName(const char* n){return !strcmp(n,"Left")?SDL_SCANCODE_LEFT:SDL_SCANCODE_UNKNOWN;}
namespace Settings{float PadSteeringDeadZone=.2f;float SteeringDeadZone=0.f;}
namespace Game{enum class GamepadType{None,PC,Xbox,PS,Switch};std::atomic<GamepadType> MappedPromptPadType{GamepadType::None};GamepadType CurrentPadType=GamepadType::PC;}
namespace spdlog{template<class...T>void error(T&&...){}template<class...T>void warn(T&&...){}template<class...T>void info(T&&...){}template<class...T>void debug(T&&...){}}
namespace Util{std::string trim(std::string l){auto a=l.find_first_not_of(" \r\n\t");return a==std::string::npos?"":l.substr(a,l.find_last_not_of(" \r\n\t")-a+1);}}
enum class ADChannel{Steering,Acceleration,Brake,Count};
enum class SwitchId{Start,Back,A,B,X,Y,GearDown,GearUp,Unknown0x100,Unknown0x200,SelectionUp,SelectionDown,SelectionLeft,SelectionRight,License,SignIn,Unknown0x10000,Unknown0x20000,ChangeView,Count};
'''
# InputNames includes only SDL and Windows libc spellings; stub types above instead.
names=(ROOT/'src/input_names.hpp').read_text().split('namespace InputNames',1)[1]
names='namespace InputNames'+names
body=section(h,'enum class ModAction','\n\tstd::string displayName(')
# Production raw/device parser and writer use std::format/encoding helpers unsupported
# by some Linux compilers; test parser with actual methods, substitute only display/serialization for raw inputs.
body+=r'''
 static std::string encodeIniField(std::string_view v){return std::string(v);}
 static std::string decodeIniField(std::string_view v){return std::string(v);}
 std::string iniName()const{
    if(kind==Kind::PadAxis)return InputNames::iniNameForAxis(axis);
    if(kind==Kind::PadButton)return InputNames::iniNameForButton(button);
    if(kind==Kind::Key)return "Left";
    if(kind==Kind::JoyAxis)return deviceGuid+"|0|axis|"+std::to_string(controlIndex)+"|0";
    return "";
 }
};
'''
body+=section(h,'class InputAction\n','// ReadSwitch translates')
manager=r'''
class Manager{
public:
 using InputManager=Manager;
 enum class ActionKind{Volume,Switch,Mod};
 std::array<InputAction,size_t(ADChannel::Count)> volumeBindings;
 std::array<InputAction,size_t(SwitchId::Count)> switchBindings;
 std::array<InputAction,size_t(ModAction::Count)> modBindings;
 struct InputDevice{SDL_JoystickID instanceId;SDL_Joystick* joystick;};
 std::vector<InputDevice> devices;
 int primaryControllerIndex=-1;int activeAutomaticBackend=-1;bool shuttingDown=false;std::mutex mtx;std::vector<SDL_Gamepad*> controllers;
 SDL_Joystick* joystickForBinding(const InputBinding& b)const {
  if(b.deviceGuid=="x" && pads[1])return pads[1]->joystick;
  if(b.deviceGuid=="w" && pads[2])return pads[2]->joystick;
  return nullptr;
 }
 void addVolumeBinding(ADChannel i,InputBinding b){volumeBindings[size_t(i)].add(b);}
 void addSwitchBinding(SwitchId i,InputBinding b){switchBindings[size_t(i)].add(b);}
 void addModBinding(ModAction i,InputBinding b){modBindings[size_t(i)].add(b);}
 template<class T>void addVolumeBinding(ADChannel i,T t,bool n){addVolumeBinding(i,InputBinding(t,n));}
 template<class T>void addSwitchBinding(SwitchId i,T t,bool n){addSwitchBinding(i,InputBinding(t,n));}
 template<class T>void addModBinding(ModAction i,T t,bool n){addModBinding(i,InputBinding(t,n));}
'''
# Action names/defaults, real parser, reader and save writer.
manager+=section(h,'static inline const std::string volumeNames[]','static int Sumo_CalcSteerSensitivity_wrapper')
# Exclude compilation-only unknown declarations following name static_assert.
marker=manager.index('static_assert',manager.index('static inline const std::string modNames[]'))
manager=manager[:marker]
manager+=section(h,'void setupGamepad(SDL_Gamepad*','void onJoystickAdded(')
manager+=section(h,'void onJoystickRemoved(SDL_JoystickID','void onControllerRemoved(SDL_JoystickID')
manager+=section(h,'void onControllerRemoved(SDL_JoystickID','\npublic:\n\t~InputManager()')
manager+=section(h,'SDL_Gamepad* getPrimaryGamepad()','void init(HWND hwnd)')
manager+=section(h,'void ensureOverlayBindable()','void pumpSdlEvents()')
main=r'''
};
static auto sb(Manager& m,SwitchId id)->std::vector<InputBinding>& {return m.switchBindings[size_t(id)].bindings();}
static auto vb(Manager& m,ADChannel id)->std::vector<InputBinding>& {return m.volumeBindings[size_t(id)].bindings();}
static bool padButton(const std::vector<InputBinding>& b,SDL_GamepadButton k){return std::any_of(b.begin(),b.end(),[&](auto &v){return v.kind==InputBinding::Kind::PadButton&&v.button==k;});}
static bool padAxis(const std::vector<InputBinding>& b,SDL_GamepadAxis k){return std::any_of(b.begin(),b.end(),[&](auto &v){return v.kind==InputBinding::Kind::PadAxis&&v.axis==k;});}
static int errors=0;static void check(bool value,const char* description){std::cout<<(value?"PASS ":"FAIL ")<<description<<"\n";errors+=!value;}
int main(int argc,char**argv){
 assert(argc==2); auto path=std::filesystem::path(argv[1]);auto second=path;second+=".saved";
 SDL_Joystick jx{1,SDL_JOYSTICK_TYPE_GAMEPAD,1600,true},jw{2,SDL_JOYSTICK_TYPE_WHEEL,1600,true},jp{3,SDL_JOYSTICK_TYPE_GAMEPAD,1600,true},ju{4,SDL_JOYSTICK_TYPE_GAMEPAD,1600,true};
 SDL_Gamepad x{&jx,SDL_GAMEPAD_TYPE_XBOXONE,1600,true},w{&jw,SDL_GAMEPAD_TYPE_XBOXONE,1600,true},ps{&jp,SDL_GAMEPAD_TYPE_PS5,1600,true},u{&ju,SDL_GAMEPAD_TYPE_UNKNOWN,1600,true};pads[1]=&x;pads[2]=&w;pads[3]=&ps;pads[4]=&u;
 auto write=[&](std::string s){std::ofstream f(path);f<<s;};
 auto resolve=[&](const InputBinding& b)->SDL_Joystick*{return b.deviceGuid=="x"?&jx:b.deviceGuid=="w"?&jw:b.deviceGuid=="p"?&jp:nullptr;};
 auto refresh=[](Manager& m) {
 #if HAS_RAW_CONFLICT_GUARD
 m.refreshRecoveredPadConflicts(m.getPrimaryGamepad());
 #endif
 };
 write("[Gamepad]\nA=A\n");
 {Manager m;assert(m.readBindingIni(path,true));m.onControllerAdded(1);check(padAxis(vb(m,ADChannel::Steering),SDL_GAMEPAD_AXIS_LEFTX),"late Xbox connection has mapped steering");check(padButton(sb(m,SwitchId::GearUp),SDL_GAMEPAD_BUTTON_A),"A confirm coexists with canonical gear up");}
 {Manager m;m.onControllerAdded(1);assert(m.readBindingIni(path,true));m.onControllerAdded(4);m.onControllerRemoved(1);check(m.switchBindings[size_t(SwitchId::B)].update(m.getPrimaryGamepad(),resolve,true).currentValue==0,"recovered map not active on unknown pad after unplug");}
 {Manager m;m.onControllerAdded(4);assert(m.readBindingIni(path,true));m.onControllerAdded(1);m.onControllerRemoved(4);check(padAxis(vb(m,ADChannel::Steering),SDL_GAMEPAD_AXIS_LEFTX),"unknown then Xbox recovery");}
 {Manager m;m.onControllerAdded(3);assert(m.readBindingIni(path,true));check(padAxis(vb(m,ADChannel::Steering),SDL_GAMEPAD_AXIS_LEFTX),"DualSense supported partial map");}
 {Manager m;m.onControllerAdded(2);m.onControllerAdded(1);check(m.getPrimaryGamepad()==&x,"true pad preferred to mapped wheel");}
 write("[Device]\nSteering=x|0|axis|0|0\n");
 {Manager m;m.onControllerAdded(1);assert(m.readBindingIni(path,true));check(padAxis(vb(m,ADChannel::Steering),SDL_GAMEPAD_AXIS_LEFTX)&&vb(m,ADChannel::Steering)[0].isRawDevice(),"incomplete Device-only preserves raw and adds scoped pad defaults");}
 write("[Gamepad]\nA=B\nSteering=Unbound\n");
 {Manager m;m.onControllerAdded(1);assert(m.readBindingIni(path,true));check(vb(m,ADChannel::Steering).empty(),"explicit Unbound preserved");check(!padButton(sb(m,SwitchId::GearDown),SDL_GAMEPAD_BUTTON_B),"custom B conflict is not filled");}
 write("[Gamepad]\nA=A\nSteering=NoSuchBinding\n");
 {Manager m;m.onControllerAdded(1);assert(m.readBindingIni(path,true));check(vb(m,ADChannel::Steering).empty(),"invalid explicitly named action not filled");}
 write("[BindingsFormat]\nComplete=1\n[Gamepad]\nA=A\n");
 {Manager m;m.onControllerAdded(1);assert(m.readBindingIni(path,true));check(vb(m,ADChannel::Steering).empty(),"complete map never filled");}
 write("[Gamepad]\nA=A\n");
 {Manager m;m.onControllerAdded(1);assert(m.readBindingIni(path,true));auto& b=sb(m,SwitchId::B);b.clear();assert(m.saveBindingIni(second));Manager reload;reload.onControllerAdded(4);assert(reload.readBindingIni(second,true));check(reload.switchBindings[size_t(SwitchId::Start)].update(reload.getPrimaryGamepad(),resolve,true).currentValue==0,"recovered mappings stay scoped after save/reload");reload.onControllerAdded(1);reload.onControllerRemoved(4);check(sb(reload,SwitchId::B).empty(),"deleted recovered default stays deleted after restart");check(reload.switchBindings[size_t(SwitchId::Start)].update(reload.getPrimaryGamepad(),resolve,true).currentValue>.5,"saved recovery activates on supported pad");}
 write("[BindingsFormat]\nComplete=1\n[Gamepad]\nA=Unbound\n[RecoveredPad]\nA=A\n");
 {Manager m;m.onControllerAdded(1);assert(m.readBindingIni(path,true));check(sb(m,SwitchId::A).empty(),"ordinary Unbound rejects recovered tag");}
 write("[Gamepad]\nA=Unbound\n");
 {Manager m;m.onControllerAdded(1);assert(m.readBindingIni(path,true));check(vb(m,ADChannel::Steering).empty(),"explicit unbound-only is not recovery permission");}
 write("[Gamepad]\nSteering=garbage\n[Keyboard]\nSteering=Left\n");
 {Manager m;m.onControllerAdded(1);assert(m.readBindingIni(path,true));check(!padAxis(vb(m,ADChannel::Acceleration),SDL_GAMEPAD_AXIS_RIGHT_TRIGGER),"invalid pad token plus valid keyboard does not infer pad");}
 write("# This file is maintained automatically and should not need manual editing.\n[Device]\nSteering=x|0|axis|0|0\n");
 {Manager m;m.onControllerAdded(1);assert(m.readBindingIni(path,true));check(vb(m,ADChannel::Steering).size()==1,"legacy complete raw map stays exactly raw");}
 write("[Keyboard]\nSteering=Left\n");
 {Manager m;m.onControllerAdded(1);assert(m.readBindingIni(path,true));check(!padAxis(vb(m,ADChannel::Steering),SDL_GAMEPAD_AXIS_LEFTX)&&vb(m,ADChannel::Steering)[0].isKeyboard(),"keyboard-only profile unchanged");}
 write("[Gamepad]\nA=A\n");
 {Manager m;m.onControllerAdded(1);assert(m.readBindingIni(path,false));check(vb(m,ADChannel::Steering).empty(),"explicit profile import never infers");}
 {Manager m;m.onControllerAdded(3);ps.type=SDL_GAMEPAD_TYPE_PS4;assert(m.readBindingIni(path,true));check(padAxis(vb(m,ADChannel::Steering),SDL_GAMEPAD_AXIS_LEFTX),"DualShock4 partial route");ps.type=SDL_GAMEPAD_TYPE_PS5;m.onControllerAdded(1);m.onControllerRemoved(3);check(m.switchBindings[size_t(SwitchId::B)].update(m.getPrimaryGamepad(),resolve,true).currentValue>.5,"scoped defaults apply on PS to Xbox switch");}
 {Manager m;m.onControllerAdded(1);assert(m.readBindingIni(path,true));write("[Gamepad]\nA=garbage\n");check(!m.readBindingIni(path,true)&&padButton(sb(m,SwitchId::A),SDL_GAMEPAD_BUTTON_A),"malformed reload transaction retains working explicit map");}
 SDL_GamepadBinding stick{};stick.input_type=SDL_GAMEPAD_BINDTYPE_AXIS;stick.input.axis={0,-32768,32767};stick.output_type=SDL_GAMEPAD_BINDTYPE_AXIS;stick.output.axis={SDL_GAMEPAD_AXIS_LEFTX,-32768,32767};x.mappings={stick};auto raw=InputBinding::joystickAxis("x",0,0);
 bool shaped=false;check(raw.read(&x,resolve,true,&shaped)==0&&shaped,"actual signed stick shaped");
 InputBinding standard(SDL_GAMEPAD_AXIS_LEFTX);
 check(standard.read(&x,resolve,true,&shaped)==0&&shaped,"actual standard stick shape");
 x.mappings[0].input.axis.axis_min=0;x.mappings[0].input.axis.axis_max=32767;
 check(standard.read(&x,resolve,true,&shaped)>.04&&!shaped,"logical stick remapped to half-axis not shaped");
 x.mappings[0].output.axis.axis=SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
 check(raw.read(&x,resolve,true,&shaped)>.04&&!shaped,"raw axis mapped to trigger not shaped");
 x.mappings={stick,stick};x.mappings[1].output.axis.axis=SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
 check(raw.read(&x,resolve,true,&shaped)>.04&&!shaped,"ambiguous stick/trigger raw axis not shaped");
 // Prompt family belongs to the actual winning mapped device, not merely
 // whichever controller happens to occupy the primary index.
 auto genuinePS=[&](Manager& m) {
  jp.button=true;InputAction a;a.add(InputBinding::joystickButton("p",0,0));a.update(m.getPrimaryGamepad(),resolve,true);
  assert(Game::MappedPromptPadType.load()==Game::GamepadType::PS);
 };
 {Manager m;m.setPrimaryGamepad(-1);m.onControllerAdded(1);m.onControllerAdded(3);genuinePS(m);m.onControllerRemoved(3);
 check(Game::MappedPromptPadType.load()==Game::GamepadType::None&&Game::CurrentPadType==Game::GamepadType::Xbox&&m.getPrimaryGamepad()==&x,"secondary winning PS removal clears stale prompt, primary Xbox fallback remains");}
 {Manager m;m.setPrimaryGamepad(-1);m.onControllerAdded(1);m.onControllerAdded(3);m.onControllerAdded(4);genuinePS(m);m.onControllerRemoved(4);
 check(Game::MappedPromptPadType.load()==Game::GamepadType::PS,"irrelevant nonprimary mapped removal preserves actual winner");}
 {Manager m;m.setPrimaryGamepad(-1);m.onControllerAdded(2);m.onControllerAdded(1);m.onControllerAdded(3);genuinePS(m);m.onControllerRemoved(2);
 check(Game::MappedPromptPadType.load()==Game::GamepadType::PS&&m.getPrimaryGamepad()==&x,"removal before primary index preserves still-attached PS winner");}
 {Manager m;m.setPrimaryGamepad(-1);m.onControllerAdded(1);m.onControllerAdded(3);genuinePS(m);m.onControllerRemoved(1);
 check(Game::MappedPromptPadType.load()==Game::GamepadType::PS&&m.getPrimaryGamepad()==&ps,"primary removal preserves still-connected actual winner");}
 {Manager m;m.setPrimaryGamepad(-1);m.onControllerAdded(1);m.onControllerAdded(3);m.devices.push_back({2,&jw});genuinePS(m);m.onJoystickRemoved(2);
 check(Game::MappedPromptPadType.load()==Game::GamepadType::PS,"irrelevant raw-only joystick removal does not clear genuine winner");}
 {Manager m;m.setPrimaryGamepad(-1);m.onControllerAdded(1);m.onControllerAdded(3);m.devices.push_back({3,&jp});genuinePS(m);m.onJoystickRemoved(3);
 check(Game::MappedPromptPadType.load()==Game::GamepadType::None&&Game::CurrentPadType==Game::GamepadType::Xbox,"winning joystick removal clears family even before paired gamepad event");}
 {Manager m;m.setPrimaryGamepad(-1);m.onControllerAdded(1);m.onControllerAdded(3);genuinePS(m);jw.button=true;InputAction a;a.add(InputBinding::joystickButton("w",0,0));a.update(m.getPrimaryGamepad(),resolve,true);
 check(Game::MappedPromptPadType.load()==Game::GamepadType::PS,"mapped-Xbox wheel activity cannot overwrite recognised pad winner");}
 // Sanitized mixed-format profile: calibrated raw steer, two explicit digital
 // directions, calibrated raw accelerator, canonical raw menu/gear buttons.
 // Never reuse the user's actual GUID/serial/VID/PID or actual profile bytes.
 SDL_GamepadBinding axis1{};axis1.input_type=SDL_GAMEPAD_BINDTYPE_AXIS;axis1.input.axis={1,-32768,32767};axis1.output_type=SDL_GAMEPAD_BINDTYPE_AXIS;axis1.output.axis={SDL_GAMEPAD_AXIS_LEFTX,-32768,32767};
 SDL_GamepadBinding axis5{};axis5.input_type=SDL_GAMEPAD_BINDTYPE_AXIS;axis5.input.axis={5,-32768,32767};axis5.output_type=SDL_GAMEPAD_BINDTYPE_AXIS;axis5.output.axis={SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,0,32767};
 SDL_GamepadBinding btn{};btn.input_type=SDL_GAMEPAD_BINDTYPE_BUTTON;btn.input.button=6;btn.output_type=SDL_GAMEPAD_BINDTYPE_BUTTON;btn.output.button=SDL_GAMEPAD_BUTTON_A;
 x.mappings={axis1,axis5,btn};jx.axis=12000;jx.button=false;x.axis=26000;x.button=false; jw.axis=220;
 write("[Gamepad]\nBrake=LT\nSelection Left-=LS-X\nSelection Up-=LS-Y\nX=X\nY=Y\nGear Up=RS-Y\n[Device]\nSteering=x|0|axis|1|0|0|-32768|513|32767|1\nSteering=x|0|button|3|0\nSteering=x|0|button|4|0\nAcceleration=x|0|axis|5|0|1|-32768|-32000|32767|1\nA=x|0|button|6|0\n[Keyboard]\nSteering=Left\n");
 {Manager m;assert(m.readBindingIni(path,true));m.onControllerAdded(1);refresh(m);auto &a=vb(m,ADChannel::Steering);const float explicitValue=a[0].read(m.getPrimaryGamepad(),resolve,true);check(a[0].axisRest==513&&a[1].isRawDevice()&&!a[1].negate&&a[2].isRawDevice()&&!a[2].negate,"mixed raw steering/calibration and digital polarity unchanged");
  const auto got=m.volumeBindings[size_t(ADChannel::Steering)].update(m.getPrimaryGamepad(),resolve,false,true).currentValue;
  check(std::abs(got-explicitValue)<.00001f,"same physical Xbox raw steering wins without recovered magnitude fight");
  const auto explicitAccel=vb(m,ADChannel::Acceleration)[0].read(m.getPrimaryGamepad(),resolve,false);
  const auto gotAccel=m.volumeBindings[size_t(ADChannel::Acceleration)].update(m.getPrimaryGamepad(),resolve,false).currentValue;
  check(std::abs(gotAccel-explicitAccel)<.00001f,"same physical Xbox raw calibrated accelerator wins");
  m.onControllerRemoved(1);m.onControllerAdded(1);refresh(m);
  check(std::abs(m.volumeBindings[size_t(ADChannel::Steering)].update(m.getPrimaryGamepad(),resolve,false,true).currentValue-explicitValue)<.00001f,"same-device override remains across reconnect");}
 write("[Device]\nSteering=w|0|axis|1|0\n");
 {Manager m;m.onControllerAdded(1);assert(m.readBindingIni(path,true));refresh(m);const auto expected=PadInputPolicy::shapeSteering(x.axis/32767.f,.2f);check(std::abs(m.volumeBindings[size_t(ADChannel::Steering)].update(m.getPrimaryGamepad(),resolve,false,true).currentValue-expected)<.00001f,"unrelated wheel raw does not block recovered Xbox steering");}
 write("[Device]\nStart=x|0|button|6|0\n");
 {Manager m;m.onControllerAdded(1);assert(m.readBindingIni(path,true));refresh(m);x.button=true;check(m.switchBindings[size_t(SwitchId::A)].update(m.getPrimaryGamepad(),resolve,true).currentValue==0,"custom raw use of face button blocks inferred conflicting menu A");}
 write("[Device]\nGear Up=x|0|button|6|0\n");
 {Manager m;m.onControllerAdded(1);assert(m.readBindingIni(path,true));refresh(m);check(m.switchBindings[size_t(SwitchId::A)].update(m.getPrimaryGamepad(),resolve,true).currentValue>.5,"canonical raw gear A can share inferred menu A");}
 write("[BindingsFormat]\nComplete=1\n[Gamepad]\nB=B\n[RecoveredPad]\nAcceleration=LS-X\n");
 {Manager m;m.onControllerAdded(1);assert(m.readBindingIni(path,true));check(vb(m,ADChannel::Acceleration).empty(),"noncanonical tag cannot inject arbitrary mapping");}
 write("[BindingsFormat]\nComplete=1\nAutoBackend=2\n[Device]\nSteering=x|0|axis|0|0\n[Gamepad]\nA=A\n");
 {Manager m;assert(m.readBindingIni(path,true));check(vb(m,ADChannel::Steering).size()==1&&padButton(sb(m,SwitchId::A),SDL_GAMEPAD_BUTTON_A),"old/new loader ignores metadata while preserving explicit/raw map");}
#if HAS_BACKEND_PROFILE
 auto pin=[&](std::string data){write(data);return Manager::inspectAutoBackendProfile(path);};
 auto both=pin("[BindingsFormat]\nComplete=1\nAutoBackend=2\n[Device]\nSteering=x|0|axis|0|0\n");
 check(both.hasRaw&&both.pinnedBackend==2,"valid complete raw pin 2");
 auto wgi=pin("[BindingsFormat]\nComplete=1\nAutoBackend=0\n[Device]\nSteering=x|0|axis|0|0\n");
 check(wgi.hasRaw&&wgi.pinnedBackend==0,"valid complete raw pin 0");
 auto noRaw=pin("[BindingsFormat]\nComplete=1\nAutoBackend=2\n[Gamepad]\nA=A\n");
 check(!noRaw.hasRaw&&noRaw.pinnedBackend==-1,"pin ignored without raw");
 auto partial=pin("[BindingsFormat]\nAutoBackend=2\n[Device]\nSteering=x|0|axis|0|0\n");
 check(partial.hasRaw&&partial.pinnedBackend==-1,"pin ignored in incomplete profile");
 auto corrupt=pin("[BindingsFormat]\nComplete=1\nAutoBackend=garbage\n[Device]\nSteering=x|0|axis|0|0\n");
 check(corrupt.hasRaw&&corrupt.pinnedBackend==-1,"corrupt pin falls back legacy");
 auto dup=pin("[BindingsFormat]\nComplete=1\nAutoBackend=0\nAutoBackend=2\n[Device]\nSteering=x|0|axis|0|0\n");
 check(dup.hasRaw&&dup.pinnedBackend==-1,"conflicting pins fail closed");
 auto invalid=pin("[BindingsFormat]\nComplete=1\nAutoBackend=2\n[Device]\nSteering=invalid\n");
 check(!invalid.hasRaw&&invalid.pinnedBackend==-1,"malformed Device token not raw");
 auto unbound=pin("[BindingsFormat]\nComplete=1\nAutoBackend=2\n[Device]\nSteering=Unbound\n");
 check(!unbound.hasRaw&&unbound.pinnedBackend==-1,"unbound Device token not raw");
 check(PadInputPolicy::selectBackend(1,2,true)==1&&PadInputPolicy::selectBackend(2,0,false)==2&&PadInputPolicy::selectBackend(3,2,true)==3,"explicit 1/2/3 override pin and detection");
 check(PadInputPolicy::selectBackend(0,0,true)==0&&PadInputPolicy::selectBackend(0,2,false)==2&&PadInputPolicy::selectBackend(0,-1,true)==2&&PadInputPolicy::selectBackend(0,-1,false)==0,"auto pin/old fallback policy");
 {write("[Device]\nSteering=x|0|axis|0|0\n");Manager m;m.activeAutomaticBackend=0;assert(m.readBindingIni(path,true));assert(m.saveBindingIni(second));auto saved=Manager::inspectAutoBackendProfile(second);check(saved.hasRaw&&saved.pinnedBackend==0,"actual new save roundtrip auto marker");}
#endif
 std::cout<<"FAILURES="<<errors<<"\n";return !!errors;
}
'''
# reconstruct actual core using parsed type names from header; use fixture only for platform/runtime.
with tempfile.TemporaryDirectory() as d:
 exe=pathlib.Path(d)/'fixture'
 result=subprocess.run(['g++','-std=c++17','-I',str(ROOT/'src'),'-x','c++','-','-o',str(exe)],input=('#define HAS_RAW_CONFLICT_GUARD '+str(int('refreshRecoveredPadConflicts' in h))+'\n#define HAS_BACKEND_PROFILE '+str(int('inspectAutoBackendProfile' in h))+'\n'+pre+names+body+manager+main).replace('__FUNCTION__','"function"'),text=True)
 if result.returncode:sys.exit(result.returncode)
 sys.exit(subprocess.run([str(exe),str(pathlib.Path(d)/'binding.ini')]).returncode)
