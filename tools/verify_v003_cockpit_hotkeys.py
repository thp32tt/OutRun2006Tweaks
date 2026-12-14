#!/usr/bin/env python3
"""Compile and execute the real input adapter with deterministic OS/game fixtures."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

repo=Path(__file__).resolve().parents[1]
src=(repo/'src/input_manager.cpp').read_text(encoding='utf-8-sig')
start=src.index('void InputManager::applyVrCockpitHotkeys()')
body=src[start:src.index('void InputManager_Update()',start)]
h=(repo/'src/input_manager.hpp').read_text(encoding='utf-8-sig')
assert 'updateModActions(gamepad);\n\t\tapplyVrCockpitHotkeys();\n\t\tupdateRawDInputState();' in h
stubs=r'''
#include <atomic>
#include <array>
#include <cassert>
#include <cstdint>
#include "src/vr/game/v003_cockpit_hotkeys.hpp"
using DWORD=unsigned long;
enum { VK_CONTROL=1,VK_MENU,VK_SHIFT,VK_NUMPAD2,VK_NUMPAD3,VK_NUMPAD4,VK_NUMPAD6,VK_NUMPAD8,VK_NUMPAD9 };
static std::array<bool,256> held{};
int GetAsyncKeyState(int key) { return held[key]?0x8000:0; }
int GetForegroundWindow() { return 1; }
DWORD front=7;
DWORD GetWindowThreadProcessId(int,DWORD* pid) {return *pid=front;}
DWORD GetCurrentProcessId() {return 7;}
struct InputState {}; // existing input_manager.hpp type in Windows PCH context
struct EvWorkCamera { char cam_mode_34A=0; };
enum { STATE_START=13,STATE_GAME=16 };
namespace Game {
int mode=STATE_START;
int* current_mode=&mode;
EvWorkCamera c;
bool hasCar=true;
bool pl_car() { return hasCar; }
EvWorkCamera* camera() { return &c; }
}
namespace Settings {
bool VREnabled=true,VRQuestCockpitV2Enabled=true,VRQuestCockpitV2Hotkeys=true;
template<class T> struct Setting {
 T v{},lo=-1.f,hi=1.f;
 struct Bounds { T min,max; };
 Bounds range() const { return {lo,hi}; }
 T get() const { return v; }
 Setting& operator=(T x) { v=x; return *this; }
};
Setting<float> VRQuestCockpitV2SeatBack,VRQuestCockpitV2SeatDown,VRQuestCockpitV2SeatRight;
}
namespace Overlay { bool IsBindingDialogActive=false,IsActive=false; }
namespace OutRunVR::QuestCockpitV2 { std::atomic<bool> NativeOriginalHooksReady{true}; }
enum class SwitchId { ChangeView=18 };
struct InputManager {
 std::uint32_t switch_current=0,switch_previous=0;
 bool suppressGameUntilRelease=false;
 void applyVrCockpitHotkeys();
};
'''
exercise=r'''
int main(){
 InputManager i;
 constexpr auto view=0x40000u, steeringIndependent=0x80u;
 auto tick=[&](unsigned physical=0x80u) {
  i.switch_previous=i.switch_current; i.switch_current=physical;
  i.applyVrCockpitHotkeys(); return i.switch_current;
 };
 held[VK_CONTROL]=true; held['1']=true;
 assert(tick()==steeringIndependent); // state START
 Game::mode=STATE_GAME; assert(tick()==steeringIndependent); // still held
 held['1']=false; tick();
 held['1']=true; front=9; assert(tick()==steeringIndependent);
 front=7; assert(tick()==steeringIndependent); // focus regained, but still held
 held['1']=false; tick();
 held['1']=true; assert(tick()==(view|steeringIndependent));
 Game::c.cam_mode_34A=2; assert(tick()==steeringIndependent);
 assert(tick()==(view|steeringIndependent)); // second separate native edge
 Game::c.cam_mode_34A=1; assert(tick()==steeringIndependent);
 held['1']=false; held['I']=true; Overlay::IsActive=true;
 assert(tick()==steeringIndependent);
 assert(Settings::VRQuestCockpitV2SeatBack.get()==0);
 Overlay::IsActive=false; tick(); // held across close
 assert(Settings::VRQuestCockpitV2SeatBack.get()==0);
 held['I']=false; tick(); held['I']=true; tick();
 assert(Settings::VRQuestCockpitV2SeatBack.get()==-.02f);
 held['I']=false; tick();
 const auto push=[&](char key) { held[key]=true; tick(); held[key]=false; tick(); };
 push('K'); assert(Settings::VRQuestCockpitV2SeatBack.get()==0.f);
 push('U'); assert(Settings::VRQuestCockpitV2SeatDown.get()==-.02f);
 push('O'); assert(Settings::VRQuestCockpitV2SeatDown.get()==0.f);
 push('J'); assert(Settings::VRQuestCockpitV2SeatRight.get()==-.02f);
 push('L'); assert(Settings::VRQuestCockpitV2SeatRight.get()==0.f);
 held[VK_CONTROL]=false; push('I');
 assert(Settings::VRQuestCockpitV2SeatBack.get()==0.f);
 held[VK_CONTROL]=true; held[VK_SHIFT]=true; push('U');
 assert(Settings::VRQuestCockpitV2SeatDown.get()==0.f);
 held[VK_SHIFT]=false;
 held[VK_NUMPAD8]=true; tick(); held[VK_NUMPAD8]=false; tick();
 assert(Settings::VRQuestCockpitV2SeatBack.get()==0.f); // no numpad binding
 held['2']=true; assert(tick()==(view|steeringIndependent));
 Game::c.cam_mode_34A=0; assert(tick()==steeringIndependent);
 held['1']=true; held['2']=false;
 // The user presses the existing normal view button at the same time.
 assert(tick(view|steeringIndependent)==(view|steeringIndependent));
 assert(tick()==steeringIndependent);

 // A native camera change is first observed on a later input poll.
 // A new key arriving on that exact poll must survive the release gap.
 const auto enterFrom=[&](int outside){
  held.fill(false); i={}; Game::mode=STATE_START; tick();
  Game::mode=STATE_GAME; Game::c.cam_mode_34A=char(outside);
  held[VK_CONTROL]=true; held['1']=true;
  assert(tick()==(view|steeringIndependent)); held['1']=false;
  if(outside==0){
   Game::c.cam_mode_34A=2; assert(tick()==steeringIndependent);
   assert(tick()==(view|steeringIndependent));
  }
  Game::c.cam_mode_34A=1;
 };
 for(int outside:{0,2}){
  enterFrom(outside);
  held['2']=true; assert(tick()==steeringIndependent); // release the Enter pulse
  held['2']=outside==2; // tap from 0, hold from 2
  assert(tick()==(view|steeringIndependent));
  Game::c.cam_mode_34A=0;
  if(outside==2){
   assert(tick()==steeringIndependent); assert(tick()==(view|steeringIndependent));
   Game::c.cam_mode_34A=2;
  }
  held['2']=false; held['1']=true; assert(tick()==steeringIndependent);
  held['1']=false; assert(tick()==(view|steeringIndependent)); // reverse boundary
 }
 enterFrom(2);
 held['I']=true; assert(tick()==steeringIndependent); assert(tick()==steeringIndependent);
 assert(Settings::VRQuestCockpitV2SeatBack.get()==-.02f); // one notch, no repeat
 enterFrom(2);
 held['2']=true; assert(tick(view|steeringIndependent)==(view|steeringIndependent));
 assert(tick()==steeringIndependent); assert(tick()==steeringIndependent); // F wins

 for(int modifier:{VK_MENU,VK_SHIFT}){
  enterFrom(2); assert(tick()==steeringIndependent);
  // An uninterrupted Ctrl+I must not repeat when Alt/Shift is lifted
  // on the first poll back in the game. A different key is independent.
  held['I']=true; tick(); const auto notch=Settings::VRQuestCockpitV2SeatBack.get();
  front=9; held[modifier]=true; tick();
  front=7; held[modifier]=false; assert(tick()==steeringIndependent);
  assert(Settings::VRQuestCockpitV2SeatBack.get()==notch);
  const auto height=Settings::VRQuestCockpitV2SeatDown.get();
  held['U']=true; tick(); assert(Settings::VRQuestCockpitV2SeatDown.get()==height-.02f);
  held['U']=held['I']=false; tick();
  push('I'); assert(Settings::VRQuestCockpitV2SeatBack.get()==notch-.02f);

  // An inhibited Ctrl+2 first seen in the binding dialog isn't a real
  // return press on close. Releasing and pressing it must still work.
  Overlay::IsBindingDialogActive=true; held[modifier]=held['2']=true; tick();
  Overlay::IsBindingDialogActive=false; held[modifier]=false;
  assert(tick()==steeringIndependent); assert(tick()==steeringIndependent);
  held['2']=false; tick(); held['2']=true;
  assert(tick()==(view|steeringIndependent));
  Game::c.cam_mode_34A=0; assert(tick()==steeringIndependent);
  assert(tick()==(view|steeringIndependent));
  Game::c.cam_mode_34A=2; held['2']=false; tick();
 }
}
'''
with TemporaryDirectory() as temp:
    f=Path(temp)/'test.cpp'
    exe=Path(temp)/'test'
    f.write_text(stubs+body+exercise,encoding='utf-8')
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=undefined',
                    '-I',str(repo),str(f),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('Native-adapter fixtures PASS')
