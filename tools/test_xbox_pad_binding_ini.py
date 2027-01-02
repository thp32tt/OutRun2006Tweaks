#!/usr/bin/env python3
from pathlib import Path
import tempfile,subprocess,sys
root=Path(sys.argv[1]).resolve()
s=(root/'src/input_manager.hpp').read_text()
key = "bool readBindingIni(const std::filesystem::path& iniPath, bool recoverPartial"
fn=s[s.index(key):s.index('// Writes every binding of one source kind',s.index(key))]
# The complete readBindingIni implementation is compiled verbatim. Narrow fake
# parser/binding types establish fixtures without Windows/SDL or game binaries.
h=r'''
#include <algorithm>
#include <array>
#include <string>
#include <cstring>
#include <sstream>
#include <fstream>
#include <filesystem>
#include <iterator>
#include <vector>
#include <optional>
#include <cassert>
#include <iostream>
#include "pad_input_policy.hpp"
#define stricmp strcasecmp
namespace spdlog{template<class... T> void info(T&&...){} template<class... T> void error(T&&...){} template<class... T> void warn(T&&...){}}
enum class SDL_GamepadButton {A,B};enum class SDL_GamepadAxis{LEFTX,RIGHT_TRIGGER};
struct SDL_Gamepad{bool xbox;};
bool isXboxPad(SDL_Gamepad* p){return p&&p->xbox;}
enum class SwitchId{A,B,Count};enum class ModAction{OverlayToggle,Count};
struct InputBinding{
 enum class Kind{PadButton,PadAxis,JoyAxis,Key}; Kind kind;bool negate=false;
 SDL_GamepadButton button=SDL_GamepadButton::A;SDL_GamepadAxis axis=SDL_GamepadAxis::LEFTX;
 bool isGamepad()const{return kind==Kind::PadAxis||kind==Kind::PadButton;}
 bool isAxis()const{return kind==Kind::PadAxis||kind==Kind::JoyAxis;}
};
struct InputAction{std::vector<InputBinding> b;auto& bindings(){return b;}const auto& bindings()const{return b;}void clear(){b.clear();}void add(const InputBinding& x){b.push_back(x);}};
namespace ADChannelHolder{} enum class ADChannel{Steering,Acceleration,Count};
class Manager{
public:
 enum class ActionKind{Volume,Switch,Mod};
 struct ActionRef{using Kind=ActionKind;Kind kind;int index;bool negate=false;};
 struct IniEntry{std::string section,key,value;};
 std::array<InputAction,2> volumeBindings,switchBindings;
 std::array<InputAction,1> modBindings;
 inline static const std::string volumeNames[]{"Steering","Acceleration"};
 inline static const std::string switchNames[]{"A","B"};
 SDL_Gamepad primary{true};
 SDL_Gamepad* getPrimaryGamepad(){return &primary;}
 void ensureOverlayBindable(){if(modBindings[0].b.empty())modBindings[0].add({InputBinding::Kind::Key});}
 void setupDefaultBindings(){
  for(auto& a:volumeBindings)a.clear();for(auto& a:switchBindings)a.clear();for(auto& a:modBindings)a.clear();
  volumeBindings[0].add({InputBinding::Kind::Key});
  volumeBindings[0].add({InputBinding::Kind::PadAxis});
  volumeBindings[1].add({InputBinding::Kind::PadAxis,false,SDL_GamepadButton::A,SDL_GamepadAxis::RIGHT_TRIGGER});
  switchBindings[0].add({InputBinding::Kind::PadButton});
  switchBindings[1].add({InputBinding::Kind::PadButton,false,SDL_GamepadButton::B});
  ensureOverlayBindable();
 }
 static std::vector<IniEntry> parseIniLines(std::istream& input){
  std::vector<IniEntry> r;std::string l,sec;
  while(std::getline(input,l)){if(l.empty()||l[0]=='#')continue;if(l[0]=='['){sec=l.substr(1,l.size()-2);continue;}auto pos=l.find('=');if(pos!=std::string::npos)r.push_back({sec,l.substr(0,pos),l.substr(pos+1)});}
  return r;
 }
 static std::optional<ActionRef> parseActionName(std::string_view n){
  for(int i=0;i<2;i++){if(n==volumeNames[i])return ActionRef{ActionKind::Volume,i};if(n==switchNames[i])return ActionRef{ActionKind::Switch,i};}return {};
 }
 static std::optional<InputBinding> parseDeviceBindingValue(std::string v){if(v=="RAW")return InputBinding{InputBinding::Kind::JoyAxis};return{};}
 static std::optional<InputBinding> parseBindingValue(std::string v,bool key){
  using K=InputBinding::Kind;
  if(v=="bad")return{};
  if(key)return InputBinding{K::Key};
  if(v=="A")return InputBinding{K::PadButton};
  if(v=="B")return InputBinding{K::PadButton,false,SDL_GamepadButton::B};
  if(v=="LS-X")return InputBinding{K::PadAxis};return{};
 }
 void addBinding(const ActionRef& a,const InputBinding& b){
  if(a.kind==ActionKind::Volume)volumeBindings[a.index].add(b);else if(a.kind==ActionKind::Switch)switchBindings[a.index].add(b);else modBindings[a.index].add(b);
 }
'''
# Test only the production load/recovery orchestration, not parseIniLines,
# action-name recognition, SDL operation or Windows profile persistence.
main=r'''
};
int main(int argc,char**argv){
 assert(argc==2);auto path=std::filesystem::path(argv[1]);
 auto test=[&](std::string data,bool recover,bool xbox=true){
  std::ofstream file(path);file<<data;file.close();Manager m;m.primary.xbox=xbox;bool ok=m.readBindingIni(path,recover);assert(ok);return m;};
 auto partial=test("[Gamepad]\nA=A\n[Keyboard]\nSteering=Left\n",true);
 assert(partial.switchBindings[0].b.size()==1&&partial.switchBindings[1].b.size()==1);
 assert(partial.volumeBindings[0].b.size()==2&&partial.volumeBindings[0].b[0].kind==InputBinding::Kind::Key);
 auto unbound=test("[Gamepad]\nA=Unbound\nB=B\n",true);
 assert(unbound.switchBindings[0].b.empty());
 auto conflicting=test("[Gamepad]\nA=B\n",true);
 assert(conflicting.switchBindings[1].b.empty());
 auto complete=test("[BindingsFormat]\nComplete=1\n[Gamepad]\nA=A\n",true);
 assert(complete.switchBindings[1].b.empty());
 auto legacy=test("# This file is maintained automatically and should not need manual editing.\n[Gamepad]\nA=A\n",true);
 assert(legacy.switchBindings[1].b.empty());
 auto explicitBlank=test("[Gamepad]\nA=\nB=B\n",true);
 assert(explicitBlank.switchBindings[0].b.empty());
 auto profile=test("[Gamepad]\nA=A\n",false);
 assert(profile.switchBindings[1].b.empty());
 auto raw=test("[Device]\nSteering=RAW\n[Gamepad]\nA=A\n",true);
 assert(raw.volumeBindings[0].b[0].kind==InputBinding::Kind::JoyAxis&&raw.switchBindings[1].b.empty());
 auto keyboard=test("[Keyboard]\nSteering=Left\n",true);
 assert(keyboard.switchBindings[1].b.empty());
 auto unknown=test("[Gamepad]\nA=A\n",true,false);
 assert(unknown.switchBindings[1].b.empty());
 auto allUnbound=test("[BindingsFormat]\nComplete=1\n[Gamepad]\nA=Unbound\nB=Unbound\n",true);
 assert(allUnbound.switchBindings[0].b.empty()&&allUnbound.switchBindings[1].b.empty()&&!allUnbound.modBindings[0].b.empty());
 Manager invalid;invalid.setupDefaultBindings();{std::ofstream f(path);f<<"[Gamepad]\nA=bad\n";}
 assert(!invalid.readBindingIni(path,true)&&invalid.switchBindings[1].b.size()==1);
 std::cout<<"12 exact INI load-policy orchestration fixtures PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
 exe=Path(d)/'test'
 subprocess.run(['g++','-std=c++17','-I',str(root/'src'),'-x','c++','-','-o',str(exe)],input=h+fn.replace("__FUNCTION__", '"readBindingIni"')+main,text=True,check=True)
 subprocess.run([str(exe),str(Path(d)/'test.ini')],check=True)

