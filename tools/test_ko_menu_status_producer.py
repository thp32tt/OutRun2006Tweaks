#!/usr/bin/env python3
"""Compile the exact production ShowOutRunMilesOnMenu destination with a second-TU printer.
No Windows/game/HMD: SDK stubs are intentionally limited to three input symbols."""
import os
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parents[1]
src=(root/"src/hooks_misc.cpp").read_text()
start=src.index("class ShowOutRunMilesOnMenu")
dest=src[src.index("static void destination(",start):src.index("\npublic:",start)]
assert "Game::Sumo_GetStringFromId(0x21D)" in dest
assert "(int)*Game::Sumo_NumOutRunMiles" in dest
assert "KoMenuStatus::print(Game::Sumo_Printf" in dest

pre=r'''
#include <cassert>
#include <cstdint>
#include <cstring>
#include "ko_menu_status.hpp"
extern unsigned calls;
extern uint32_t expected;
extern char offline[], miles[], name[];
extern bool expectOwned;
extern void receive(const char*,const char*,const char*,int);
namespace Game{
  float value=2592;
  float* Sumo_NumOutRunMiles=&value;
  char* Sumo_GetStringFromId(int id){assert(id==541);return miles;}
  void (*Sumo_Printf)(const char*,const char*,const char*,int)=receive;
}
struct SafetyHookContext{uintptr_t eax;};
'''
post=r'''
int main(){
 SafetyHookContext c{reinterpret_cast<uintptr_t>(offline)};
 for(int v:{2592,0,-1,65535}){
   calls=0;expected=static_cast<uint32_t>(v);Game::value=float(v);expectOwned=true;
   destination(c);
   assert(calls==1&&!KoMenuStatus::active);
 }
 // The exact native producer still sends the original caller-supplied
 // value if invoked for a different state. Only the renderer rejects it.
 c.eax=reinterpret_cast<uintptr_t>(name);expectOwned=false;
 calls=0;destination(c);assert(calls==1&&!KoMenuStatus::active);
 std::puts("PASS: exact production destination, one synchronous native call, caller's pointers and count intact; scope is shared across translation units and expires");
}
'''
consumer=r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <array>
#include <string_view>
#include "ko_menu_status.hpp"
unsigned calls=0;
uint32_t expected=0;
char offline[]="Not Signed In", miles[]="OutRun Miles:", name[]="Synthetic player";
bool expectOwned=true;
void receive(const char* f,const char* s,const char* m,int n){
 ++calls;
 assert(std::string_view(f)=="%s - %s %d"&&m==miles&&uint32_t(n)==expected);
 assert(s==(expectOwned?offline:name)&&KoMenuStatus::address(uintptr_t(f)));
 std::array<const char*,1356> table{};table[1140]=offline;table[541]=miles;
 assert(KoMenuStatus::owns(table.data(),uint32_t(uintptr_t(s)),uint32_t(uintptr_t(m)),uint32_t(n))==expectOwned);
}
'''
with tempfile.TemporaryDirectory() as d:
 p=Path(d)
 (p/"producer.cpp").write_text(pre+"\n#include <cstdio>\n"+dest+"\n"+post)
 (p/"consumer.cpp").write_text(consumer)
 subprocess.run([os.environ.get("CXX","c++"),"-std=c++20","-no-pie","-I",str(root/"src"),str(p/"producer.cpp"),str(p/"consumer.cpp"),"-o",str(p/"fixture")],check=True)
 subprocess.run([str(p/"fixture")],check=True)
