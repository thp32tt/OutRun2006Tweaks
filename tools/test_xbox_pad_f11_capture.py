#!/usr/bin/env python3
"""Actual F11 capture, baseline, calibration and wait-state code; portable SDL/ImGui doubles."""
from pathlib import Path
import subprocess,tempfile,sys
root=Path(sys.argv[1]); h=(root/'src/input_manager.hpp').read_text(); u=(root/'src/overlay/input_bindings_ui.cpp').read_text()
def part(s,a,b):
 i=s.index(a);return s[i:s.index(b,i+len(a))]
p=r'''
#include <array>
#include <algorithm>
#include <cmath>
#include <vector>
#include <unordered_map>
#include <string>
#include <string_view>
#include <optional>
#include <functional>
#include <atomic>
#include <chrono>
#include <cassert>
#include <iostream>
#include <cstring>
#include <cstdint>
#include <cstdio>
#include "pad_input_policy.hpp"
#define stricmp strcasecmp
using Uint8=uint8_t;using Uint16=uint16_t;using Sint16=int16_t;using SDL_JoystickID=uint32_t;
enum SDL_GamepadType{SDL_GAMEPAD_TYPE_UNKNOWN,SDL_GAMEPAD_TYPE_XBOX360,SDL_GAMEPAD_TYPE_XBOXONE,SDL_GAMEPAD_TYPE_PS3,SDL_GAMEPAD_TYPE_PS4,SDL_GAMEPAD_TYPE_PS5,SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT,SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT,SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR,SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO};
enum SDL_JoystickType{SDL_JOYSTICK_TYPE_UNKNOWN,SDL_JOYSTICK_TYPE_GAMEPAD,SDL_JOYSTICK_TYPE_WHEEL};
enum SDL_GamepadButton{SDL_GAMEPAD_BUTTON_INVALID=-1,SDL_GAMEPAD_BUTTON_SOUTH,SDL_GAMEPAD_BUTTON_EAST,SDL_GAMEPAD_BUTTON_WEST,SDL_GAMEPAD_BUTTON_NORTH,SDL_GAMEPAD_BUTTON_BACK,SDL_GAMEPAD_BUTTON_GUIDE,SDL_GAMEPAD_BUTTON_START,SDL_GAMEPAD_BUTTON_LEFT_STICK,SDL_GAMEPAD_BUTTON_RIGHT_STICK,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,SDL_GAMEPAD_BUTTON_DPAD_UP,SDL_GAMEPAD_BUTTON_DPAD_DOWN,SDL_GAMEPAD_BUTTON_DPAD_LEFT,SDL_GAMEPAD_BUTTON_DPAD_RIGHT,SDL_GAMEPAD_BUTTON_MISC1,SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1,SDL_GAMEPAD_BUTTON_LEFT_PADDLE1,SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2,SDL_GAMEPAD_BUTTON_LEFT_PADDLE2,SDL_GAMEPAD_BUTTON_TOUCHPAD,SDL_GAMEPAD_BUTTON_MISC2,SDL_GAMEPAD_BUTTON_MISC3,SDL_GAMEPAD_BUTTON_MISC4,SDL_GAMEPAD_BUTTON_MISC5,SDL_GAMEPAD_BUTTON_MISC6,SDL_GAMEPAD_BUTTON_COUNT};
#define SDL_GAMEPAD_BUTTON_A SDL_GAMEPAD_BUTTON_SOUTH
#define SDL_GAMEPAD_BUTTON_B SDL_GAMEPAD_BUTTON_EAST
#define SDL_GAMEPAD_BUTTON_X SDL_GAMEPAD_BUTTON_WEST
#define SDL_GAMEPAD_BUTTON_Y SDL_GAMEPAD_BUTTON_NORTH
enum SDL_GamepadAxis{SDL_GAMEPAD_AXIS_INVALID=-1,SDL_GAMEPAD_AXIS_LEFTX,SDL_GAMEPAD_AXIS_LEFTY,SDL_GAMEPAD_AXIS_RIGHTX,SDL_GAMEPAD_AXIS_RIGHTY,SDL_GAMEPAD_AXIS_LEFT_TRIGGER,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,SDL_GAMEPAD_AXIS_COUNT};
enum SDL_GamepadBindingType{SDL_GAMEPAD_BINDTYPE_NONE,SDL_GAMEPAD_BINDTYPE_BUTTON,SDL_GAMEPAD_BINDTYPE_AXIS,SDL_GAMEPAD_BINDTYPE_HAT};
struct SDL_GamepadBinding{SDL_GamepadBindingType input_type; union{int button;struct{int axis,axis_min,axis_max;}axis;struct{int hat,hat_mask;}hat;}input;SDL_GamepadBindingType output_type;union{SDL_GamepadButton button;struct{SDL_GamepadAxis axis;int axis_min,axis_max;}axis;}output;};
enum SDL_Scancode{SDL_SCANCODE_UNKNOWN,SDL_SCANCODE_ESCAPE,SDL_SCANCODE_DELETE,SDL_SCANCODE_BACKSPACE,SDL_SCANCODE_F11};
constexpr Uint8 SDL_HAT_CENTERED=0;constexpr int XINPUT_GAMEPAD_TRIGGER_THRESHOLD=30;
struct SDL_Joystick{SDL_JoystickID id;SDL_JoystickType type;std::array<Sint16,8> axes{};std::array<bool,32> buttons{};std::array<Uint8,2> hats{};};
struct SDL_Gamepad{SDL_Joystick* joystick;SDL_GamepadType type;std::array<Sint16,SDL_GAMEPAD_AXIS_COUNT> axes{};std::array<bool,SDL_GAMEPAD_BUTTON_COUNT> buttons{};std::vector<SDL_GamepadBinding> mappings{};};
SDL_Gamepad* pads[8]{};bool keyboard[64]{};
SDL_Gamepad* SDL_GetGamepadFromID(SDL_JoystickID id){return pads[id];}
SDL_GamepadType SDL_GetGamepadType(SDL_Gamepad* p){return p->type;}SDL_GamepadType SDL_GetRealGamepadType(SDL_Gamepad* p){return p->type;}
SDL_Joystick* SDL_GetGamepadJoystick(SDL_Gamepad* p){return p?p->joystick:nullptr;}SDL_JoystickType SDL_GetJoystickType(SDL_Joystick* j){return j->type;}
SDL_JoystickID SDL_GetJoystickID(SDL_Joystick* j){return j->id;}SDL_JoystickID SDL_GetGamepadID(SDL_Gamepad* p){return p->joystick->id;}
Sint16 SDL_GetGamepadAxis(SDL_Gamepad* p,SDL_GamepadAxis i){return p->axes[size_t(i)];}
bool SDL_GetGamepadButton(SDL_Gamepad* p,SDL_GamepadButton i){return p->buttons[size_t(i)];}
Sint16 SDL_GetJoystickAxis(SDL_Joystick* j,int i){return j->axes[size_t(i)];}
bool SDL_GetJoystickButton(SDL_Joystick* j,int i){return j->buttons[size_t(i)];}
Uint8 SDL_GetJoystickHat(SDL_Joystick* j,int i){return j->hats[size_t(i)];}
int SDL_GetNumJoystickAxes(SDL_Joystick* j){return int(j->axes.size());}int SDL_GetNumJoystickButtons(SDL_Joystick* j){return int(j->buttons.size());}int SDL_GetNumJoystickHats(SDL_Joystick* j){return int(j->hats.size());}
const bool* SDL_GetKeyboardState(int* n){if(n)*n=64;return keyboard;}
SDL_GamepadBinding **SDL_GetGamepadBindings(SDL_Gamepad *p,int *n){*n=int(p->mappings.size());auto **r=(SDL_GamepadBinding**)malloc(sizeof(void*)*(*n+1));for(int i=0;i<*n;i++)r[i]=&p->mappings[i];r[*n]=nullptr;return r;}
void SDL_free(void* p){free(p);}
namespace Settings{float PadSteeringDeadZone=.4f;float SteeringDeadZone=0.f;}
namespace Game{enum class GamepadType{None,PC,Xbox,PS,Switch};std::atomic<GamepadType> MappedPromptPadType{GamepadType::None};GamepadType CurrentPadType=GamepadType::PC;}
enum class ADChannel{Steering,Acceleration,Brake,Count};
enum class SwitchId{Start,A,B,Count};
enum ImGuiKey {ImGuiKey_Escape,ImGuiKey_Delete,ImGuiKey_Backspace};
namespace ImGui{bool IsKeyPressed(ImGuiKey){return false;}void CloseCurrentPopup(){}}
'''
names=(root/'src/input_names.hpp').read_text().split('namespace InputNames',1)[1]
body='namespace InputNames'+names+'\n'+part(h,'enum class ListenState','\n\tstd::string displayName(')+'\n};\n'+part(h,'class InputAction\n','// ReadSwitch translates')
# Same manager field names/identity semantics; actual production anyInputPressed
# and all actual F11 capture/release methods are extracted verbatim.
manager=r'''
class InputManager{
public:
 enum class ActionKind{Volume,Switch,Mod};
 struct InputDevice{SDL_JoystickID instanceId;SDL_Joystick* joystick;bool isGamepad;std::string guid;int occurrence;Uint16 vendor,product;std::string serial,path;};
 static InputManager instance;
 std::vector<InputDevice> devices;SDL_Gamepad* primary=nullptr;std::array<InputAction,16> actions;
 SDL_Gamepad* getPrimaryGamepad(){return primary;}
 InputAction& actionFor(ActionKind k,int i){return actions[size_t(k)*4+i];}
 static const std::string& actionName(ActionKind,int){static const std::string name="fixture";return name;}
 const InputDevice* deviceForBinding(const InputBinding& b)const{
  if(!b.isRawDevice())return nullptr;
  for(auto& d:devices)if(b.deviceGuid==d.guid&&b.deviceOccurrence==d.occurrence&&(!b.deviceVendor||b.deviceVendor==d.vendor)&&(!b.deviceProduct||b.deviceProduct==d.product))return &d;
  return nullptr;
 }
 SDL_Joystick* joystickForBinding(const InputBinding& b)const {const auto* d=deviceForBinding(b);return d?d->joystick:nullptr;}
'''
manager+=part(h,'bool anyInputPressed()','InputSourceType lastInputSource()')+'\n};\nInputManager InputManager::instance;\n'
ui=r'''
class UI{
public:
'''
ui+=part(u,'struct Selection\n','// The order actions')
# All relevant data members (including newly added neutral/guard snapshot).
ui+=part(u,'Selection bindTarget;','// Track binding changes')
ui+=part(u,'bool quickSetupActive = false;','std::vector<Settings::SettingBase*> pendingSettings')
ui+=r'''
 bool unsavedChanges=false;std::string persistenceStatus;
 static constexpr int QuickSetupSteps[1]={0};
 static Selection quick_setup_selection(int){return Selection{};}
 void restore_quick_setup_backup(){quickSetupActive=false;}
 static std::string binding_conflicts(const InputBinding&,const Selection&){return {};}
'''
ui+=part(u,'static InputAction& action_for','// Quick Setup replaces only the source')
ui+=part(u,'static bool same_source_family','void skip_quick_setup_step()')
ui+=part(u,'static InputBinding with_device_identity','private:\n\tvoid begin_calibration')
ui+=part(u,'void draw_listening_popup()','const KoQuick::Scope quick;')+'\n}\n};\n'
main=r'''
static int failures=0;
static void check(bool b,const char* s){std::cout<<(b?"PASS ":"FAIL ")<<s<<"\n";failures+=!b;}
static SDL_GamepadBinding mapAxis(int raw,SDL_GamepadAxis output,int lo=-32768,int hi=32767){SDL_GamepadBinding a{};a.input_type=SDL_GAMEPAD_BINDTYPE_AXIS;a.input.axis={raw,lo,hi};a.output_type=SDL_GAMEPAD_BINDTYPE_AXIS;a.output.axis={output,-32768,32767};return a;}
int main(){
 auto& m=InputManager::instance;SDL_Joystick jx{1,SDL_JOYSTICK_TYPE_GAMEPAD},jw{2,SDL_JOYSTICK_TYPE_WHEEL},jp{3,SDL_JOYSTICK_TYPE_GAMEPAD};
 SDL_Gamepad x{&jx,SDL_GAMEPAD_TYPE_XBOXONE},w{&jw,SDL_GAMEPAD_TYPE_XBOXONE},ps{&jp,SDL_GAMEPAD_TYPE_PS5};pads[1]=&x;pads[2]=&w;pads[3]=&ps;
 auto d=[&](SDL_Joystick& j,std::string id){return InputManager::InputDevice{j.id,&j,true,id,0,111,222,"serial-"+id,"path-"+id};};
 UI::Selection steer{InputManager::ActionKind::Volume,int(ADChannel::Steering)},accel{InputManager::ActionKind::Volume,int(ADChannel::Acceleration)};
 auto reset=[&](SDL_Gamepad* p,bool raw=true){for(auto& a:m.actions)a.clear();m.primary=p;m.devices.clear();if(raw&&p)m.devices.push_back(d(*p->joystick,p==&x?"x":p==&ps?"p":"w"));jx.axes.fill(0);jw.axes.fill(0);jp.axes.fill(0);jx.buttons.fill(false);jp.buttons.fill(false);jw.buttons.fill(false);x.axes.fill(0);w.axes.fill(0);ps.axes.fill(0);x.buttons.fill(false);ps.buttons.fill(false);w.buttons.fill(false);x.mappings={mapAxis(1,SDL_GAMEPAD_AXIS_LEFTX),mapAxis(5,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)};ps.mappings={mapAxis(1,SDL_GAMEPAD_AXIS_LEFTX)};isListeningForInput=ListenState::False;};
 auto start=[&](UI& ui,UI::Selection s,int row=-1){ui.begin_listening(s,row);ui.draw_listening_popup();assert(isListeningForInput==ListenState::Listening);};
 auto& a=m.actionFor(steer.kind,steer.index).bindings();
 auto& gas=m.actionFor(accel.kind,accel.index).bindings();
 reset(&x);{UI ui;jx.axes[1]=x.axes[0]=9830;start(ui,steer);jx.axes[1]=x.axes[0]=31130;assert(ui.HandleNewBinding());check(a.size()==1&&a[0].kind==InputBinding::Kind::PadAxis,"deliberate 30->95% mapped stick captured");ui.draw_listening_popup();check(isListeningForInput==ListenState::WaitForBindButtonRelease,"held 95% cannot release");jx.axes[1]=x.axes[0]=19660;ui.draw_listening_popup();check(isListeningForInput==ListenState::WaitForBindButtonRelease,"30% travel away from neutral still waits despite drive deadzone");jx.axes[1]=x.axes[0]=9830;ui.draw_listening_popup();check(isListeningForInput==ListenState::False,"30% biased neutral releases independently of 40% drive deadzone");}
 reset(&x);{UI ui;auto b=InputBinding::joystickAxis("x",0,1,true,InputBinding::AxisMode::Signed,5500,true);b.axisMinimum=-18000;b.axisMaximum=28000;b.deviceVendor=111;b.deviceProduct=222;a.push_back(b);jx.axes[1]=x.axes[0]=5500;start(ui,steer,0);jx.axes[1]=x.axes[0]=-22000;assert(ui.HandleNewBinding());check(a[0].kind==InputBinding::Kind::JoyAxis&&a[0].axisMinimum==-18000&&a[0].axisRest==5500&&a[0].axisMaximum==28000&&a[0].negate,"same physical mapped rebind preserves explicit calibrated raw steering/polarity");}
 reset(&x);{UI ui;auto b=InputBinding::joystickAxis("x",0,5,false,InputBinding::AxisMode::FromRest,-18000,true);b.axisMinimum=-23000;b.axisMaximum=28000;b.deviceVendor=111;b.deviceProduct=222;gas.push_back(b);jx.axes[5]=-18000;start(ui,accel,0);jx.axes[5]=26000;x.axes[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER]=29000;assert(ui.HandleNewBinding());check(gas[0].kind==InputBinding::Kind::JoyAxis&&gas[0].axisMode==InputBinding::AxisMode::FromRest&&gas[0].axisRest==-18000&&gas[0].axisMinimum==-23000&&gas[0].axisMaximum==28000,"same mapped trigger rebind preserves advanced raw pedal calibration");}
 reset(&x,false);{UI ui;start(ui,steer);x.axes[0]=-28000;assert(ui.HandleNewBinding());check(a[0].kind==InputBinding::Kind::PadAxis&&!a[0].negate,"no raw device fallback left-first steering never inverts");}
 reset(&x);{UI ui;x.mappings={mapAxis(1,SDL_GAMEPAD_AXIS_LEFTX,0,32767)};start(ui,steer);x.axes[0]=jx.axes[1]=28000;assert(ui.HandleNewBinding());check(a[0].kind==InputBinding::Kind::JoyAxis&&a[0].axisMode==InputBinding::AxisMode::FromRest,"logical stick mapped to physical trigger not captured as a signed mapped stick");}
 reset(&x);{UI ui;start(ui,steer);x.buttons[SDL_GAMEPAD_BUTTON_MISC1]=true;jx.buttons[17]=true;assert(ui.HandleNewBinding());check(a[0].isRawDevice(),"extra Share button captured via persistent raw fallback instead of blank INI name");}
 reset(&ps);{UI ui;start(ui,steer);ps.axes[0]=jp.axes[1]=26000;assert(ui.HandleNewBinding());check(a[0].kind==InputBinding::Kind::PadAxis,"supported DualSense standard physical stick captured as mapped");}
 reset(&w);{UI ui;start(ui,steer);w.axes[0]=jw.axes[1]=-26000;assert(ui.HandleNewBinding());check(a[0].kind==InputBinding::Kind::JoyAxis&&a[0].axisMode==InputBinding::AxisMode::Signed&&!a[0].negate,"mapped wheel keeps raw signed capture");}
 reset(&w);{UI ui;auto b=InputBinding::joystickAxis("w",0,1,true,InputBinding::AxisMode::Signed,1200,true);b.axisMinimum=-24000;b.axisMaximum=25000;a.push_back(b);jw.axes[1]=1200;start(ui,steer,0);jw.axes[1]=-25000;assert(ui.HandleNewBinding());check(a[0].kind==InputBinding::Kind::JoyAxis&&a[0].axisRest==1200&&a[0].axisMinimum==-24000&&a[0].axisMaximum==25000&&a[0].negate,"same raw wheel axis rebind preserves calibration");}
 reset(&w);{UI ui;auto b=InputBinding::joystickAxis("w",0,1,true,InputBinding::AxisMode::Signed,1200,true);b.axisMinimum=-24000;b.axisMaximum=25000;a.push_back(b);start(ui,steer,0);jw.axes[2]=27000;assert(ui.HandleNewBinding());check(a[0].controlIndex==2&&a[0].axisMinimum==-32768&&a[0].axisMaximum==32767,"different axis rebind does not copy old calibration");}
 reset(&x);{UI ui;auto b=InputBinding::joystickAxis("x",0,1,true,InputBinding::AxisMode::Signed,5500,true);b.axisMinimum=-18000;b.axisMaximum=28000;a.push_back(b);ui.quickSetupActive=true;start(ui,steer);x.axes[0]=jx.axes[1]=26000;assert(ui.HandleNewBinding());check(ui.quickSetupCandidate&&ui.quickSetupCandidate->kind==InputBinding::Kind::JoyAxis&&ui.quickSetupCandidate->axisMinimum==-18000&&ui.quickSetupCandidate->axisMaximum==28000,"Quick Setup same physical raw calibration not zeroed");m.devices.push_back(d(jw,"w"));InputBinding generic(SDL_GAMEPAD_AXIS_LEFTX);auto wheel=InputBinding::joystickAxis("w",0,1);check(UI::same_source_family(generic,b)&&!UI::same_source_family(wheel,b),"Quick Setup removes mapped alias of same pad but not unrelated wheel");}
 reset(&x,false);{UI ui;start(ui,steer);x.buttons[SDL_GAMEPAD_BUTTON_MISC1]=true;check(!ui.HandleNewBinding()&&a.empty(),"mapped-only unknown extra button cannot commit a blank persistent token");}
 reset(nullptr);{UI ui;start(ui,steer);m.primary=&x;m.devices.push_back(d(jx,"x"));jx.axes[1]=x.axes[0]=29000;check(!ui.HandleNewBinding()&&a.empty(),"hot-plugged axis acquires baseline before deliberate travel");jx.axes[1]=x.axes[0]=-29000;check(ui.HandleNewBinding()&&!a[0].negate,"hot-plugged stick then deliberate left capture works");}
 reset(&x,false);{UI ui;UI::Selection digital{InputManager::ActionKind::Switch,int(SwitchId::A)};start(ui,digital);x.axes[0]=-28000;assert(ui.HandleNewBinding());auto& b=m.actionFor(digital.kind,digital.index).bindings();check(b.size()==1&&b[0].kind==InputBinding::Kind::PadAxis&&b[0].negate,"non-steering mapped axis left-first still selects negative direction");}
 reset(&ps);{UI ui;ps.type=SDL_GAMEPAD_TYPE_PS4;start(ui,steer);ps.axes[0]=jp.axes[1]=-26000;assert(ui.HandleNewBinding());check(a[0].kind==InputBinding::Kind::PadAxis&&!a[0].negate,"DualShock4 recognised physical stick captures mapped signed direction");ps.type=SDL_GAMEPAD_TYPE_PS5;}
 reset(&x);{UI ui;start(ui,steer);jx.axes[1]=x.axes[0]=29000;assert(ui.HandleNewBinding());jx.axes[1]=x.axes[0]=0;jx.buttons[2]=true;ui.draw_listening_popup();check(isListeningForInput==ListenState::WaitForBindButtonRelease,"another held button keeps release guard armed");jx.buttons[2]=false;ui.draw_listening_popup();check(isListeningForInput==ListenState::False,"unrelated button release completes guard");}
 reset(&w);{UI ui;w.axes[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER]=-32768;jw.axes[5]=-32768;ui.begin_listening(steer,-1);ui.draw_listening_popup();check(isListeningForInput==ListenState::Listening,"mapped wheel idle full axis does not block initial listening");if(isListeningForInput==ListenState::Listening){jw.axes[1]=28000;check(ui.HandleNewBinding()&&a[0].kind==InputBinding::Kind::JoyAxis,"mapped wheel can bind deliberate raw axis with biased pedal rest");}}
 reset(&x);{UI ui;x.type=SDL_GAMEPAD_TYPE_UNKNOWN;x.axes[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER]=32767;jx.axes[5]=32767;ui.begin_listening(steer,-1);ui.draw_listening_popup();check(isListeningForInput==ListenState::Listening,"unknown controller idle full mapped axis not treated as held standard pad");x.type=SDL_GAMEPAD_TYPE_XBOXONE;}
 reset(&x);{UI ui;x.axes[0]=jx.axes[1]=30000;x.buttons[SDL_GAMEPAD_BUTTON_A]=true;jx.buttons[0]=true;ui.begin_listening(steer,-1);ui.draw_listening_popup();check(isListeningForInput==ListenState::WaitForButtonRelease,"held recognised Xbox button+stick prevents initial capture");x.buttons[SDL_GAMEPAD_BUTTON_A]=false;jx.buttons[0]=false;ui.draw_listening_popup();check(isListeningForInput==ListenState::WaitForButtonRelease,"still held physical Xbox stick prevents initial capture");x.axes[0]=jx.axes[1]=9830;ui.draw_listening_popup();check(isListeningForInput==ListenState::Listening&&!ui.HandleNewBinding(),"opening held stick release establishes new neutral without assigning release motion");x.axes[0]=jx.axes[1]=31000;check(ui.HandleNewBinding(),"deliberate post-opening stick travel captured");}
 // The wheel contract used to require a temporary min/max range on the
 // release-guard clone. A new Quick Setup axis intentionally has zero
 // calibrated span; its physical input must still hold the listener until
 // it actually returns to the observed neutral. Never mutate its saved data.
 reset(&w);{UI ui;ui.quickSetupActive=true;jw.axes[1]=5000;start(ui,steer);jw.axes[1]=28000;assert(ui.HandleNewBinding()&&ui.quickSetupCandidate);const auto proposed=*ui.quickSetupCandidate;
  check(proposed.kind==InputBinding::Kind::JoyAxis&&proposed.axisMinimum==5000&&proposed.axisRest==5000&&proposed.axisMaximum==5000,"fresh Quick Setup raw signed axis intentionally zero span");
  ui.arm_release_guard(proposed);ui.quickSetupCandidate.reset();ui.quickSetupStep=1;isListeningForInput=ListenState::WaitForBindButtonRelease;
  ui.draw_listening_popup();check(isListeningForInput==ListenState::WaitForBindButtonRelease,"zero-span Quick Setup signed axis still held after confirm");
  jw.axes[1]=7500;ui.draw_listening_popup();check(isListeningForInput==ListenState::False,"zero-span Quick Setup signed axis near captured neutral releases");
  check(proposed.axisMinimum==proposed.axisRest&&proposed.axisMaximum==proposed.axisRest,"transient signed release never rewrites candidate calibration");}
 reset(&w);{UI ui;ui.quickSetupActive=true;jw.axes[1]=-4200;start(ui,steer);jw.axes[1]=-31000;assert(ui.HandleNewBinding()&&ui.quickSetupCandidate);const auto proposed=*ui.quickSetupCandidate;
  ui.arm_release_guard(proposed);ui.quickSetupCandidate.reset();ui.quickSetupStep=0;isListeningForInput=ListenState::WaitForBindButtonRelease;
  ui.draw_listening_popup();check(isListeningForInput==ListenState::WaitForBindButtonRelease,"zero-span Quick Setup retry waits for held negative travel");
  jw.axes[1]=-4200;ui.draw_listening_popup();check(isListeningForInput==ListenState::WaitForButtonRelease,"zero-span retry resumes same step only at physical neutral");
  ui.draw_listening_popup();check(isListeningForInput==ListenState::Listening&&a.empty(),"zero-span retry does not commit a binding");}
 reset(&w);{UI ui;ui.quickSetupActive=true;jw.axes[5]=30000;start(ui,accel);jw.axes[5]=-28000;assert(ui.HandleNewBinding()&&ui.quickSetupCandidate);const auto proposed=*ui.quickSetupCandidate;
  check(proposed.kind==InputBinding::Kind::JoyAxis&&proposed.axisMode==InputBinding::AxisMode::FromRest&&proposed.axisMinimum==30000&&proposed.axisMaximum==30000&&!proposed.axisPositive,"fresh negative-travel Quick Setup pedal intentionally zero span");
  ui.arm_release_guard(proposed);ui.quickSetupCandidate.reset();ui.quickSetupStep=1;isListeningForInput=ListenState::WaitForBindButtonRelease;
  ui.draw_listening_popup();check(isListeningForInput==ListenState::WaitForBindButtonRelease,"zero-span Quick Setup pedal remains waiting at depressed position");
  jw.axes[5]=30000;ui.draw_listening_popup();check(isListeningForInput==ListenState::False,"zero-span Quick Setup pedal releases at physical rest");}
 std::cout<<"FAILURES="<<failures<<"\n";return !!failures;
}
'''
with tempfile.TemporaryDirectory() as d:
 exe=Path(d)/'fixture'
 x=subprocess.run(['g++','-std=c++17','-I',str(root/'src'),'-x','c++','-','-o',str(exe)],input=p+body+manager+ui+main,text=True)
 if x.returncode:sys.exit(x.returncode)
 sys.exit(subprocess.run([str(exe)]).returncode)
