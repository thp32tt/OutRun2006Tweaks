#!/usr/bin/env python3
"""Run the actual known-atlas resolver + session family block against synthetic paths.
No game executable, user files or Windows/HMD run. The OS regular-file check is
replaced only with a Windows-style case-insensitive file/directory fixture.
"""
import sys,subprocess,tempfile
from pathlib import Path
r=Path(sys.argv[1]);s=(r/'src/hooks_textures.cpp').read_text()
hash_start=s.index('const bool padAtlas =');hash_end=s.index(';',hash_start)
assert all(h in s[hash_start:hash_end] for h in ['0x455717B2','0x1F77CB88','0xFA7BBB13','0x39229D64','0xACF61D7C','0x31C58963','0x616FC97B'])
start=s.index('std::filesystem::path path_load;',hash_end)
end=s.index('if (replacementExists(path_load))',start)
select=s[start:end];old='return !path.empty() && std::filesystem::is_regular_file(path, ec);';assert select.count(old)==1;select=select.replace(old,'return WindowsRegular(path);')
start=s.index('if (padAtlas)',hash_end);end=s.index('std::string ddsName =',start);family=s[start:end]
vr='padFamily.Observe' in family
if vr:
 cursor=(r/'src/vr/game/texture_pack_cursor.hpp').read_text();a=cursor.index('class SessionPadFamily final');b=cursor.index('// UI xstset',a);family_support=cursor[a:b].strip()
 family_state='SessionPadFamily padFamily{}; const char* padType=nullptr;'
 family_reset='padFamily=SessionPadFamily{};padType=nullptr;'
else:
 assert 'if (!padFamilyLocked)' in family and 'padFamilyLocked = true;' in family
 family_support='';family_state='bool padFamilyLocked=false;const char* padType=nullptr;';family_reset='padFamilyLocked=false;padType=nullptr;'
pre=r'''
#include <filesystem>
#include <string>
#include <unordered_map>
#include <algorithm>
#include <cassert>
#include <iostream>
#include <atomic>
#include <system_error>
#include <cstdint>
using P=std::filesystem::path;
using Files=std::unordered_map<P,std::string>;
std::string lower(P p){auto s=p.generic_string();std::transform(s.begin(),s.end(),s.begin(),[](unsigned char c){return std::tolower(c);});return s;}
struct Cache{Files files;bool exists(const P& p)const{return files.contains(p);}} FileSystem;
std::string value(const P& p){for(const auto& [f,v]:FileSystem.files)if(v!="directory"&&lower(f)==lower(p))return v;return "";}
bool WindowsRegular(const P& p){return !p.empty()&&!value(p).empty();}
struct Selection{P path;std::string identity;};
Selection pick(bool padAtlas,const char* padType,const P& texturePackName,const std::string& ddsName,const std::string& ddsNameIndexed){
 bool usePadDirectory=padType!=nullptr; P XmtLoadPath="textures/load";
'''+select+r'''
 return {path_load,replacementExists(path_load)?value(path_load):""};
}
namespace Game{
 enum class GamepadType {None,PC,Xbox,PS,Switch};
 const char* PadTypes[]={"None","PC","Xbox","PlayStation","Switch"};
 std::atomic<GamepadType> CurrentPadType{GamepadType::PC},MappedPromptPadType{GamepadType::None};
 GamepadType ForcedPadType=GamepadType::None;
}
'''+family_support+'\n'+family_state+r'''
const char* family_for(bool padAtlas){bool usePadDirectory=false;
'''+family+r'''
 return usePadDirectory?padType:nullptr;
}
void reset_family(){
'''+family_reset+r'''
 Game::CurrentPadType=Game::GamepadType::PC;Game::MappedPromptPadType=Game::GamepadType::None;Game::ForcedPadType=Game::GamepadType::None;
}
int main(){
 P base="textures/load";
 int compatibility=0;
 for(auto pair: {std::pair<P,std::string>{"spr_sprani_game_cvt_Exst","39229D64_1024x1024.dds"},{"spr_sprani_etc_cvt_Exst","1F77CB88_128x128.dds"}}){
   auto pack=pair.first,full=P(pack.string()+".sz"),plain=P(pair.second),idx=P("7_"+pair.second);
   for(const char* family:{"Xbox","PlayStation","Switch"}){
      const auto old=base/pack/family/plain,canonical=base/family/pack/plain;
      FileSystem.files={{old,"legacy-2x"},{canonical,"correct-hd"}};
      auto pred=pick(true,family,full,plain.string(),idx.string());assert(pred.path==old&&pred.identity=="legacy-2x");
      FileSystem.files[old]="correct-hd";pred=pick(true,family,full,plain.string(),idx.string());assert(pred.path==old&&pred.identity=="correct-hd");
      FileSystem.files.erase(old);pred=pick(true,family,full,plain.string(),idx.string());assert(pred.path==canonical&&pred.identity=="correct-hd");
      FileSystem.files.clear();FileSystem.files[old]="correct-hd";assert(pick(true,family,full,plain.string(),idx.string()).identity=="correct-hd");++compatibility;
      // Higher path can be directory, not a regular DDS.
      FileSystem.files={{old,"directory"},{canonical,"correct-hd"}};assert(pick(true,family,full,plain.string(),idx.string()).identity=="correct-hd");
   }
   FileSystem.files={{base/pack/plain,"common"},{base/"Keyboard"/pack/plain,"keyboard"},{base/plain,"root-old"}};
   assert(pick(true,nullptr,full,plain.string(),idx.string()).identity=="common");assert(pick(true,"Keyboard",full,plain.string(),idx.string()).identity=="keyboard");
 }
 for(auto family:{"Keyboard","Xbox","PlayStation","Switch"}){
   P pack="spr_sprani_sumo_fe_cvt_Exst",plain="616FC97B_512x128.dds";
   FileSystem.files={{base/family/pack/plain,"official-family-616"},{base/pack/plain,"common"}};
   assert(pick(true,family,P(pack.string()+".sz"),plain.string(),"7_"+plain.string()).identity=="official-family-616");
 }
 FileSystem.files={{base/"OtherPack"/"1_ABCD1234_64x64.dds","custom-indexed"},{base/"OtherPack"/"ABCD1234_64x64.dds","custom-plain"}};
 assert(pick(false,nullptr,"OtherPack.sz","ABCD1234_64x64.dds","1_ABCD1234_64x64.dds").identity=="custom-indexed");
 using G=Game::GamepadType;
 reset_family();assert(!family_for(false));Game::CurrentPadType=G::Xbox;assert(std::string(family_for(true))=="Xbox");Game::CurrentPadType=G::PC;Game::MappedPromptPadType=G::PS;assert(std::string(family_for(true))=="Xbox");
 reset_family();assert(!family_for(true));Game::CurrentPadType=G::Xbox;assert(!family_for(true));
 reset_family();Game::CurrentPadType=G::Xbox;Game::MappedPromptPadType=G::PS;assert(std::string(family_for(true))=="PlayStation");
 reset_family();Game::CurrentPadType=G::Xbox;Game::MappedPromptPadType=G::PS;Game::ForcedPadType=G::Switch;assert(std::string(family_for(true))=="Switch");
 assert(compatibility==6);std::cout<<"PASS actual 6 legacy priority RED→GREEN, 6 clean/alternate, regular files, PC/keyboard, 616 family, non-target indexed, first session family stable\n";
}
'''
with tempfile.TemporaryDirectory() as d:
 exe=Path(d)/'fixture';subprocess.run(['g++','-std=c++20','-Wall','-Wextra','-Werror','-x','c++','-','-o',str(exe)],input=pre,text=True,check=True);subprocess.run([str(exe)],check=True)
