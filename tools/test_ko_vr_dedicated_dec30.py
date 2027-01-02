#!/usr/bin/env python3
"""Portable tests of the actual VR runtime source with mock services; not a game, Win32 or HMD run."""
from pathlib import Path
import os,tempfile,subprocess
root=Path(__file__).resolve().parents[1]
body=(root/'src/ko_desktop_runtime.cpp').read_text()
drop={'<Windows.h>','<wincrypt.h>','<imgui.h>','"hook_mgr.hpp"','"plugin.hpp"','"game_addrs.hpp"'}
body='\n'.join(l for l in body.splitlines() if not (l.startswith('#include ') and l.split(' ',1)[1] in drop) and not l.startswith('#pragma comment'))
pre=r'''
#include <array>
#include <atomic>
#include <cassert>
#include <source_location>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
#include <cmath>
#include <sys/mman.h>
#include <limits>
#include <algorithm>
#include <iterator>
using DWORD=uint32_t;using BYTE=uint8_t;using ImWchar=uint16_t;
constexpr unsigned MAX_PATH=260, PAGE_GUARD=0x100,PAGE_NOACCESS=1,PAGE_READONLY=2,PAGE_READWRITE=4,PAGE_WRITECOPY=8,PAGE_EXECUTE_READ=0x20,PAGE_EXECUTE_READWRITE=0x40,PAGE_EXECUTE_WRITECOPY=0x80,MEM_COMMIT=4096,STATE_TITLE=4,STATE_MENU=9,STATE_SELECTOR=10,STATE_SUMO_FE=32,STATE_GAME=16;
struct MEMORY_BASIC_INFORMATION{int State{},Protect{};void* BaseAddress{};size_t RegionSize{};};
static bool VirtualQuery(const void* p,MEMORY_BASIC_INFORMATION* m,size_t){auto v=(uintptr_t)p;if(v<0x500000||v>=0x980000)return false;*m={MEM_COMMIT,PAGE_READWRITE,(void*)0x500000,0x480000};return true;}
static unsigned GetWindowsDirectoryW(wchar_t*,size_t){return 0;}
static bool CryptHashCertificate2(const wchar_t*,int,void*,const BYTE*,DWORD,BYTE*,DWORD*){return false;}
static DWORD GetCurrentThreadId(){return 2;}
struct ImVec2{float x{},y{};ImVec2(float a=0,float b=0):x(a),y(b){}};
struct ImVec4{float x,y,z,w;};struct ImFont{bool available=true;bool IsGlyphInFont(ImWchar)const{return available;}ImVec2 CalcTextSizeA(float sz,float,int,const char* s)const{return {float(strlen(s)),sz};}};
struct ImDrawList{int texts=0;std::string last;ImVec2 lastPos;void AddText(ImFont*,float,ImVec2 p,unsigned,const char* s,const char* =nullptr,float=0,const ImVec4* =nullptr){++texts;last=s;lastPos=p;}void PushClipRect(ImVec2,ImVec2,bool){}void PopClipRect(){}};
struct ImDrawData{bool Valid{};int FrameCount{};ImVec2 DisplayPos,DisplaySize,FramebufferScale;void* OwnerViewport{};void* Textures{};std::vector<ImDrawList*>CmdLists; void Clear(){CmdLists.clear();}void AddDrawList(ImDrawList* d){CmdLists.push_back(d);}};
struct Atlas{ImFont* AddFontFromFileTTF(const char*,float){return nullptr;}};
namespace ImGui {struct IO{ImVec2 DisplaySize{3440,1440};Atlas* Fonts=nullptr;};inline IO io;inline ImDrawList bg;IO& GetIO(){return io;}ImDrawList* GetBackgroundDrawList(){return &bg;}}
#define IM_COL32(R,G,B,A) ((unsigned)(A)<<24|(unsigned)(B)<<16|(unsigned)(G)<<8|(unsigned)(R))
namespace Module{inline std::filesystem::path DllPath,ExePath;inline void* ExeHandle=nullptr;template<class T=uint8_t>T* exe_ptr(uintptr_t r){return reinterpret_cast<T*>(0x400000+r);}}
namespace Game{inline int state=9,*current_mode=&state;inline bool gameplay=false;inline bool is_vr_gameplay_presentation(){return gameplay;}inline ImVec2 scale{2.f,2.f},size{1920,1080};inline auto*screen_scale=&scale,*screen_resolution=&size;}
namespace Settings{inline bool VREnabled=true, OverlayEnabled=true;inline int UIScalingMode=1,UILetterboxing=1;}
struct SafetyHookContext{uintptr_t esp{},esi{},edi{},ecx{},ebx{},ebp{};};struct SafetyHookMid{bool on=false;explicit operator bool()const{return on;}void reset(){on=false;}};
namespace safetyhook{SafetyHookMid create_mid(uint8_t*,void(*)(SafetyHookContext&)){return {true};}}
struct Hook{virtual std::string_view description()=0;virtual bool validate()=0;virtual bool apply()=0;};
namespace spdlog{template<class...T>void info(const char*,T&&...){}}
'''
post=r'''
int main(){
 using namespace KoDesktop;
 unsigned assertionCount=0;auto expect=[&](bool b,std::source_location origin=std::source_location::current()){++assertionCount;if(!b)std::fprintf(stderr,"fixture assertion line %u\n",origin.line());assert(b);};
 auto* reg=mmap((void*)0x500000,0x480000,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
 if(reg!=(void*)0x500000){std::perror("allocate fixture");return 2;}
 auto ptr=[](uintptr_t a){return reinterpret_cast<char*>(a);};
 auto u=[](uintptr_t a)->uint32_t&{return *reinterpret_cast<uint32_t*>(a);};
 auto* table=(const char**)0x700000;*(const char***)0x7f8d74=table;
 constexpr uint32_t sp=0x820400,w=0x810000,fmt=0x626468, scratch=0x8303e8;
 strcpy(ptr(fmt),"%s");
 for(unsigned id=0;id<1356;++id){table[id]=ptr(0x720000+id*128);std::snprintf((char*)table[id],128,"Synthetic row %u",id);}
 auto inv=[&](uint32_t ret,unsigned id,uint32_t key,uint32_t f=0x626468){u(sp)=ret;u(sp+4)=f;u(sp+8)=key;u(sp+12)=id;SafetyHookContext c{};c.esp=sp;print(c);};
 auto key=[&](unsigned id){return uint32_t((uintptr_t)table[id]);};
 auto resetstate=[&](int state,bool gameplay){Game::state=state;Game::gameplay=gameplay;draw();};
 ImFont hfont;font=&hfont;installed=true;vrOptIn=vrTheaterOptIn=vrHudOptIn=true;draw();
 expect(ready&&armedRoute==HudPolicy::Route::Theater);expect(!canonicalImage());
 u(0x956bcc)=0xffffffff;u(0x956bd8)=1;*(short*)0x956bb8=72;*(short*)0x956bba=32;*(short*)0x956bbe=16;*(float*)0x956bc8=1;
 for(unsigned id=852;id<=883;++id){auto n=queued;inv(0x4ead78,id,key(id));expect(queued==n+1&&u(sp+4)==fmt&&u(sp+8)!=key(id));expect(queue[n].id==id&&u(sp+12)==id);}
 for(unsigned id:{898u,899u,900u,901u,902u,903u,904u,905u,913u,914u,915u}){auto n=queued;inv(0x4e8e65,id,key(id));expect(queued==n+1);}
 for(unsigned id:{906u,907u,908u,917u,918u}){auto n=queued;inv(0x4e8f09,id,key(id));expect(queued==n+1);}
 for(unsigned id:{909u,910u,911u}){auto n=queued;inv(0x4e8e65,id,key(id));expect(queued==n);}
 auto n=queued;inv(0x400123,853,key(853));inv(0x4ead78,853,key(854));inv(0x4ead78,853,key(853),fmt+4);expect(queued==n);
 unsigned prints=ImGui::bg.texts;draw();expect(ImGui::bg.texts==int(prints+n));
 resetstate(32,false);expect(routeNow()==HudPolicy::Route::Theater&&ready);
 // Actual raw non-formatted "Not Signed In" label, exact native coordinates.
 *(short*)0x956bb8=60;*(short*)0x956bba=70;
 u(sp)=0x4413e7;u(sp+4)=key(1140);u(sp+8)=1140;u(sp+12)=0x13579;SafetyHookContext stat{};stat.esp=sp;
 print(stat);expect(queued==1&&queue[0].id==1140&&queue[0].x==60&&queue[0].y==70&&u(sp+4)!=key(1140)&&u(sp+8)==1140&&u(sp+12)==0x13579);draw();

 // Screenshot 428: enter the same mod-owned producer wrapper and the
 // actual renderer with guest vararg stack and exact table identities.
 {
  std::strcpy((char*)table[1140],"Not Signed In");std::strcpy((char*)table[541],"OutRun Miles:");
  const auto report=[&](int value,bool expectKorean,int fault=0){
   const auto before=queued;const auto* text_NotSignedIn=table[fault==4?1141:1140];const auto* text_OutRunMiles=table[541];const int numMiles=value;
   auto native=[&](const char* f,const char* a,const char* b,int amount){
    u(sp)=0x10002000;u(sp+4)=uint32_t(uintptr_t(f));u(sp+8)=uint32_t(uintptr_t(a));u(sp+12)=uint32_t(uintptr_t(b));u(sp+16)=uint32_t(amount);u(sp+20)=0x12345678;
    if(fault==1)u(sp+8)=key(1141);
    if(fault==2)u(sp+12)=key(1141);
    if(fault==3)u(sp+16)^=1u;
    const uint32_t a0=u(sp+8),b0=u(sp+12),c0=u(sp+16);
    SafetyHookContext statusCall{};statusCall.esp=sp;print(statusCall);
    if(queued==before+1) {
      const auto* suppressed=(const char*)(uintptr_t)u(sp+4);
      expect(std::string_view(queue[before].text)==std::string("로그인되지 않음 - 아웃런 마일: ")+std::to_string(value));
      expect(std::string_view(suppressed)==std::string(std::string(a).size()+3+std::string(b).size()+1+std::to_string(value).size(),' '));
    }else expect(u(sp+4)==uint32_t(uintptr_t(f)));
    expect(u(sp+8)==a0&&u(sp+12)==b0&&u(sp+16)==c0&&u(sp+20)==0x12345678);
   };
#if __has_include("ko_menu_status.hpp")
   KoMenuStatus::print(native,text_NotSignedIn,text_OutRunMiles,numMiles);
#else
   native("%s - %s %d",text_NotSignedIn,text_OutRunMiles,numMiles);
#endif
   expect(queued==before+(expectKorean?1:0));
  };
  // Original native anchor; live amount and both signed int limits.
  *(short*)0x956bb8=60;*(short*)0x956bba=70;
  report(2592,true);report(0,true);report(2147483647,true);report(-2147483647-1,true);
  // Unowned argument substitutions, wrong live pointers, and clip fallback.
  report(2592,false,1);report(2592,false,2);report(2592,false,3);report(2592,false,4);
  Game::state=0x0a;report(2592,true);Game::state=0x10;report(2592,false);Game::state=0x21;report(2592,false);Game::state=0x20;
  std::strcpy((char*)table[541],"invalid %s");report(2592,false);std::strcpy((char*)table[541],"OutRun Miles:");
  hfont.available=false;report(2592,false);hfont.available=true;

  *(short*)0x956bb8=640;report(2592,false);*(short*)0x956bb8=60;
  // Copy of the same words, outside the exact producer and stack owner.
  u(sp)=0x10002000;u(sp+4)=uint32_t(uintptr_t("%s - %s %d"));u(sp+8)=key(1140);u(sp+12)=key(541);u(sp+16)=2592;
  SafetyHookContext forged{};forged.esp=sp;auto unchanged=queued;print(forged);expect(queued==unchanged);
  *(short*)0x956bb8=72;*(short*)0x956bba=32;
  draw();
 }

 *(short*)0x956bb8=72;*(short*)0x956bba=32;
 // Bound copy of ID935 in SUMO FE must retain the canonical formatter, skip stale/copy-only cases.
 SafetyHookContext set{};set.esp=sp+256;set.edi=w;set.esi=w-0x4d4;u(set.esp)=0x48d295;u(set.esp+4)=w;u(set.esp+8)=key(935);field_box_set(set);
 strcpy(ptr(w+0x4e),table[935]);SafetyHookContext c{};c.esp=sp;c.esi=w+0x4e;u(sp)=0x48f45a;u(sp+4)=fmt;u(sp+8)=c.esi;u(sp+24)=0x48c931;
 print(c);expect(queued==1&&queue[0].id==935&&u(sp+4)==fmt&&u(sp+8)!=c.esi);draw();
 c.ecx=w;field_forget_this(c);u(sp+8)=c.esi;print(c);expect(queued==0&&u(sp+8)==c.esi);
 // Arbitrary equality cannot hide an unknown/PID-controlled label. Only the
 // proved exit mailbox, bound widget, complete two native rows and parent path.
 unsigned footer[]={661,662,664,666};
 for(auto id:footer){const auto before=queued;inv(0x4465d3,id,key(id));expect(queued==before+1&&queue[before].id==id&&u(sp+4)==fmt);}
 auto before=queued;inv(0x4465d3,935,key(935));expect(queued==before);draw();
 resetstate(4,false);
 strcpy((char*)table[1203],"These words make a synthetic exit");
 strcpy(ptr(0x65d00c),table[1203]);u(0x65e00c)=10;
 SafetyHookContext box{};box.esp=sp+512;box.edi=w;box.esi=w-0x4d4;
 u(box.esp)=0x4c52a0;u(box.esp+4)=23;u(box.esp+8)=key(1203);u(box.esp+12)=0xffffffff;u(box.esp+16)=10;u(box.esp+20)=1203;field_exit_begin(box);expect(exitSource==key(1203));
 u(box.esp)=0x48d295;u(box.esp+4)=w;u(box.esp+8)=0x65d00c;u(box.esp+80)=0x49286d;field_box_set(box);expect(confirmField.id==1203);
 strcpy(ptr(w+0x4e),table[1203]);strcpy(ptr(scratch),"These words make");strcpy(ptr(scratch+128),"a synthetic exit");
 u(w+0x460)=0;u(w+0x468)=512;u(w+0x484)=20;
 // When native split text cannot fit both Korean rows, preserve the entire native first row.
 SafetyHookContext split{};split.esp=sp;split.ebx=0;split.esi=w;split.edi=scratch;
 u(sp)=0x48f191;u(sp+4)=scratch;u(sp+48)=0x48c931;
 *(short*)0x956bba=470;print(split);expect(queued==0&&u(sp+4)==scratch);
 *(short*)0x956bba=32;u(w+0x484)=0;print(split);expect(queued==0&&u(sp+4)==scratch);
 u(w+0x484)=20;u(sp)=0x48f096;u(sp+36)=0x48c931;print(split);expect(queued==0&&u(sp+4)==scratch);
 for(unsigned line:{0u,1u}){*(short*)0x956bba=32+line*20;SafetyHookContext s{};s.esp=sp;s.ebx=line;s.esi=w;s.edi=scratch+128*line;
 u(sp)=0x48f191;u(sp+4)=uint32_t(s.edi);u(sp+48)=0x48c931;auto old=queued;print(s);expect(queued==old+1&&queue[old].id==1203);
 expect(std::string_view(queue[old].text)==(line?"정말 종료하시겠습니까?":"아웃런 2006: 코스트 투 코스트"));expect(u(sp+4)!=s.edi);}
 draw();strcpy(ptr(scratch+128),"changed second row");SafetyHookContext bad{};bad.esp=sp;bad.esi=w;bad.edi=scratch;u(sp+4)=scratch;print(bad);expect(queued==0&&u(sp+4)==scratch);
 for(unsigned id:{497u,498u}){auto w2=w+0x1000+id*4;SafetyHookContext put{};put.esp=sp+600;put.ecx=w2;put.esi=w2-0xe8;u(put.esp)=0x4ed20b;u(put.esp+4)=key(id);u(put.esp+52)=id==497?0x4929a3:0x4929b9;field_exit_option(put);u(w2)=14;strcpy(ptr(w2+0x24),table[id]);
 SafetyHookContext opt{};opt.esp=sp;opt.esi=w2+0x24;u(sp)=0x4edbe7;u(sp+4)=fmt;u(sp+8)=opt.esi;auto old=queued;print(opt);expect(queued==old+1&&queue[old].id==id&&u(sp+4)==fmt&&u(sp+8)!=opt.esi);}
 draw();
 // Title modal exists independently of the overlay or device lifetime.
 // Reacquire it at the exact draw branch without another mailbox/setter event.
 {
   constexpr unsigned modal=0x860000,body=modal+0x544,yesNode=0x862000,noNode=0x862200;
   const auto yn=yesNode+0xe8,nn=noNode+0xe8;
   // Visible source and line split from the owner's screenshot.
   strcpy((char*)table[1203],"Are you sure you want to quit OutRun2006: Coast2Coast?");
   strcpy((char*)table[497],"Yes");strcpy((char*)table[498],"No");strcpy(ptr(0x65d00c),table[1203]);
   u(0x65d008)=UINT32_MAX;u(0x65e00c)=10;u(0x65e010)=10;
   u(0x5c1c38)=0x492fb0;u(0x5c1844)=0x48c5f0;u(0x5c18ac)=0x48f3c0;
   u(modal)=0x5c1c2c;u(modal+4)=UINT32_MAX;u(modal+8)=0x2e;
   u(modal+0x38)=2;u(modal+0x3c)=yesNode;u(modal+0x70)=0x5c1838;ptr(modal+0xa4)[0]=1;
   u(body)=0x5c18a0;u(body+0x458)=strlen(table[1203]);u(body+0x460)=0;u(body+0x468)=512;u(body+0x484)=20;
   strcpy(ptr(body+0x4e),table[1203]);
   u(yesNode)=0;u(noNode)=1;u(yesNode+8)=u(noNode+8)=1;u(yesNode+0x10)=u(noNode+0x10)=UINT32_MAX;
   u(yesNode+0x174)=noNode;u(noNode+0x174)=0;u(yn)=u(nn)=14;
   strcpy(ptr(yn+0x24),table[497]);strcpy(ptr(nn+0x24),table[498]);
   u(yn+0x18)=strlen(table[497]);u(nn+0x18)=strlen(table[498]);u(yn+0x10)=u(nn+0x10)=32;u(yn+0x14)=u(nn+0x14)=240;
   strcpy(ptr(scratch),"Are you sure you want to quit");strcpy(ptr(scratch+128),"OutRun2006: Coast2Coast?");ptr(scratch)[256]=0;
   auto rebind=[&](){SafetyHookContext c{};c.edi=modal;
#if __has_include("ko_exit_modal_recovery.inl")
       field_exit_draw(c);
#endif
   };
   auto drawRow=[&](unsigned line,bool accepted,unsigned outer=0x492fe7){u(sp)=0x48f191;u(sp+4)=scratch+128*line;u(sp+48)=0x48c931;u(sp+72)=outer;
      *(short*)0x956bba=32+line*20;SafetyHookContext c{};c.esp=sp;c.esi=body;c.edi=scratch+128*line;c.ebx=line;auto before=queued;print(c);
      expect(queued==before+(accepted?1:0));if(accepted){expect(queue[before].id==1203&&std::string_view(queue[before].text)==exitLines[line]);expect(u(sp+4)!=scratch+128*line);}else expect(u(sp+4)==scratch+128*line);};
   auto drawChoice=[&](unsigned node,unsigned id,bool accepted,unsigned outer=0x4ed5a4){const unsigned widget=node+0xe8;u(sp)=0x4edbe7;u(sp+4)=fmt;u(sp+8)=widget+0x24;u(sp+28)=outer;
      SafetyHookContext c{};c.esp=sp;c.esi=widget+0x24;c.edi=node;auto before=queued;print(c);
      expect(queued==before+(accepted?1:0));if(accepted){expect(queue[before].id==id);expect(u(sp+8)!=widget+0x24);}else expect(u(sp+8)==widget+0x24);};
   u(box.esp)=0x4c52a0;u(box.esp+4)=23;u(box.esp+8)=key(1203);u(box.esp+12)=UINT32_MAX;u(box.esp+16)=10;u(box.esp+20)=1203;field_exit_begin(box);
   u(box.esp)=0x48d295;u(box.esp+4)=w;u(box.esp+8)=0x65d00c;u(box.esp+80)=0x49286d;field_box_set(box);strcpy(ptr(w+0x4e),table[1203]);
   for(unsigned id:{497u,498u}){auto oldw=w+0x1000+id*4;SafetyHookContext put{};put.esp=sp+600;put.ecx=oldw;put.esi=oldw-0xe8;u(put.esp)=0x4ed20b;u(put.esp+4)=key(id);u(put.esp+52)=id==497?0x4929a3:0x4929b9;field_exit_option(put);u(oldw)=14;strcpy(ptr(oldw+0x24),table[id]);}
   expect(confirmField.widget==w&&exitAccept.widget&&exitDeny.widget);
   rebind();drawChoice(yesNode,497,true);drawRow(0,true);draw();
   deviceLost();expect(!exitSource&&!ready);rebind();drawRow(0,false);
   draw();expect(ready&&armedRoute==HudPolicy::Route::Theater);
   rebind();drawChoice(yesNode,497,true);drawChoice(noNode,498,true);drawRow(0,true);drawRow(1,true);
   auto previous=ImGui::bg.texts;draw();expect(ImGui::bg.texts==previous+4&&queued==0);
   for(unsigned fault=0;fault<11;++fault){
      const auto oldVis=ptr(modal+0xa4)[0];const auto oldSource=table[1203];const auto oldThread=drawingThread.load();
      switch(fault){case 0:ptr(modal+0xa4)[0]=0;break;case 1:u(0x65e00c)=9;break;case 2:u(modal)=0;break;case 3:u(body)=0;break;case 4:u(yesNode+0x174)=yesNode;break;case 5:ptr(nn+0x24)[0]='?';break;case 6:table[1203]=table[935];break;case 7:Game::state=0x10;Game::gameplay=true;break;case 8:u(yn+0x18)=99;break;case 9:u(modal+0x38)=3;break;case 10:drawingThread.store(77);break;}
      rebind();drawChoice(yesNode,497,false);drawRow(0,false);
      ptr(modal+0xa4)[0]=oldVis;Game::state=4;Game::gameplay=false;drawingThread.store(oldThread);u(0x65e00c)=10;u(modal)=0x5c1c2c;u(body)=0x5c18a0;u(yesNode+0x174)=noNode;strcpy(ptr(nn+0x24),table[498]);table[1203]=oldSource;u(yn+0x18)=strlen(table[497]);u(modal+0x38)=2;
   }
   rebind();drawChoice(yesNode,497,false,0x123456);drawRow(0,false,0x123456);
   // System-mode recovery must NOT broaden the stricter VR theater route.
   resetstate(0,false);expect(!ready&&!exitSource&&routeNow()==HudPolicy::Route::Off);rebind();drawRow(0,false);
   resetstate(4,false);expect(ready);rebind();drawRow(0,true);draw();
   // Actual route transitions and VR theater opt-in remain mandatory.
   resetstate(16,true);expect(armedRoute==HudPolicy::Route::Hud&&!exitSource);rebind();drawRow(0,false);
   resetstate(4,false);expect(armedRoute==HudPolicy::Route::Theater&&ready);rebind();drawRow(0,true);draw();
   Settings::VREnabled=false;rebind();drawRow(0,false);draw();expect(!ready&&!exitSource);
   Settings::VREnabled=true;draw();expect(ready);rebind();drawChoice(noNode,498,true);draw();
   u(box.esp)=0x1234;field_exit_begin(box);drawRow(0,false);drawChoice(yesNode,497,false);draw();
 }
 // Exact frontend and HUD are disjoint; no desktop or active pause fallback.
 for(auto mode:{18,19,20}){resetstate(mode,true);expect(routeNow()==HudPolicy::Route::Off);inv(0x4ead78,852,key(852));expect(queued==0);}
 resetstate(16,true);expect(armedRoute==HudPolicy::Route::Hud);inv(0x4ead78,852,key(852));expect(queued==0);
 auto direct=[&](unsigned id){u(sp)=0x400001;u(sp+4)=key(id);u(sp+8)=0;u(sp+12)=0;SafetyHookContext ct{};ct.esp=sp;print(ct);};
 direct(847);expect(queued==1&&u(sp+4)==key(847));draw(); ImDrawData all,hd,ordinary;ImDrawList foreign;all.CmdLists={&ImGui::bg,&foreign};
 expect(splitHudDrawData(&all,hd,ordinary)&&hd.CmdLists.size()==1&&hd.CmdLists[0]==&ImGui::bg&&ordinary.CmdLists.size()==1&&ordinary.CmdLists[0]==&foreign);
 beginHudStereoPass();hudStereoResult(false);endHudStereoPass();direct(847);expect(u(sp+4)==key(847));draw();
 beginHudStereoPass();hudStereoResult(true);endHudStereoPass();direct(847);expect(u(sp+4)!=key(847));direct(935);expect(queued==1&&u(sp+4)==key(935));draw();
 // January 2: execute the real print/draw queue against guest-width fixtures.
 // Result is a dedicated mono route; a direct table lookup must not admit
 // player names, neighboring labels or GOAL/TIMEUP overlays.
 for(auto mode:{18,19,20,21}){resetstate(mode,true);direct(1092);expect(queued==0);}
 for(int resultMode:{22,26}){resetstate(resultMode,false);
 const uint32_t returns[]{0x4b4efc,0x4b4ec5,0x4b4e8a};
 for(unsigned j=0;j<3;++j){
  const unsigned id=1092+j;
  *(short*)0x956bb8=50;*(short*)0x956bba=419;
  auto result=[&](uint32_t call,unsigned n,uint32_t address){u(sp)=call;u(sp+4)=address;u(sp+8)=n;u(sp+12)=50;u(sp+16)=419;SafetyHookContext k{};k.esp=sp;print(k);};
  result(returns[(j+1)%3],id,key(id));expect(!queued&&u(sp+4)==key(id));
  result(returns[j],id+1,key(id));expect(!queued);
  result(returns[j],id,key(935));expect(!queued);
  *(short*)0x956bb8=51;result(returns[j],id,key(id));expect(!queued);
  *(short*)0x956bb8=50;result(returns[j],id,key(id));expect(queued==1&&queue[0].id==id&&u(sp+4)!=key(id)&&u(sp+8)==id);
  draw();expect(queued==0);direct(935);expect(!queued);
 }
 resetstate(resultMode,true);direct(1092);expect(!queued);
 }
 resetstate(9,false);
 // No stale setter ownership: use the live parent's native member layout,
 // lookup order, virtual dispatch and displayed copy. Fill only fixture data.
 constexpr uint32_t owner=0x760000;
 u(owner)=0x5cdf3c;u(0x5cdf48)=0x4e7a80;u(0x5c18ac)=0x48f3c0;
 for(unsigned i=0;i<66;++i){
  const unsigned idx=i<60?(i%2)*30+i/2:i;
  const uint32_t wi=owner+0x38+0x48c*i;
  const uint32_t source=0x5a3f10u+courseOffsets[idx];u(0x635f40+4*idx)=source;
  std::snprintf(ptr(source),96,"Fixture course name %u",idx);
  strcpy(ptr(wi+0x4e),ptr(source));u(wi)=0x5c18a0;
  auto put=[&](uint32_t pt,uint32_t ix,uint32_t parent,uint32_t ret){u(sp)=0x48f45a;u(sp+4)=fmt;u(sp+8)=pt;u(sp+20)=wi;u(sp+24)=ret;
   SafetyHookContext k{};k.esp=sp;k.esi=pt;k.ebx=parent;k.edi=ix;print(k);};
  put(wi+0x4e,i,owner,0x4e7a18);expect(!queued);
  put(wi+0x4e,(i+1)%66,owner,0x4e7a19);expect(!queued);
  put(wi+0x4e,i,owner+4,0x4e7a19);expect(!queued);
  u(wi)=0x5c18a4;put(wi+0x4e,i,owner,0x4e7a19);expect(!queued);u(wi)=0x5c18a0;
  ptr(wi+0x4e)[0]='x';put(wi+0x4e,i,owner,0x4e7a19);expect(!queued);strcpy(ptr(wi+0x4e),ptr(source));
  put(wi+0x4e,i,owner,0x4e7a19);expect(queued==1&&u(sp+4)==fmt&&u(sp+8)!=wi+0x4e&&u(sp+24)==0x4e7a19);
  if(idx<60)expect(queue[0].id==129+idx);
  if(idx==60)expect(std::string_view(queue[0].text)=="팜 비치 (T)");
  if(idx==65)expect(std::string_view(queue[0].text)=="비치 (BR)");
  draw();
 }
 // Post-score ranking upload question. Direct IDs, other online windows
 // and player text must never acquire the new isolated mono presentation.
 resetstate(33,false);
 constexpr uint32_t boxOwner=0x836d30;
 const unsigned did[]{969,968,498,497}; const uint32_t off[]{0x48,0x4d4,0x960,0xdec};
 const uint32_t sites[]{0x48c922,0x48c931,0x48c94a,0x48c9c2};
 u(0x836d14)=0;ptr(boxOwner+0x34)[0]=1;
 for(unsigned j=0;j<4;++j){u(boxOwner+off[j])=0x5c18a0;strcpy(ptr(boxOwner+off[j]+0x4e),table[did[j]]);}
 auto modalPaint=[&](unsigned j,uint32_t caller){auto g=boxOwner+off[j]+0x4e;SafetyHookContext c{};c.esp=sp;c.esi=g;
  u(sp)=0x48f45a;u(sp+4)=fmt;u(sp+8)=g;u(sp+24)=caller;print(c);};
 for(unsigned j=0;j<4;++j){
  direct(did[j]);expect(!queued);modalPaint(j,sites[(j+1)%4]);expect(!queued);
  u(0x836d14)=3;modalPaint(j,sites[j]);expect(!queued);u(0x836d14)=0;
  ptr(boxOwner+0x34)[0]=0;modalPaint(j,sites[j]);expect(!queued);ptr(boxOwner+0x34)[0]=1;
  modalPaint(j,sites[j]);expect(queued==1&&queue[0].id==did[j]&&u(sp+4)==fmt);draw();}
 // Wrapped body: preflight both anchors. Only if the buffers reconstruct
 // the entire stock sentence, not an arbitrary or partial copy, suppress.
 auto bw=boxOwner+off[1];std::string nt=table[968];auto sep=nt.find(' ');
 strcpy(ptr(scratch),nt.substr(0,sep).c_str());strcpy(ptr(scratch+128),nt.substr(sep+1).c_str());
 u(bw+0x460)=0;u(bw+0x468)=440;u(bw+0x484)=25;
 auto modalLine=[&](unsigned j){SafetyHookContext c{};c.esp=sp;c.esi=bw;c.edi=scratch+j*128;c.ebx=j;
  u(sp)=0x48f191;u(sp+4)=c.edi;u(sp+48)=sites[1];*(short*)0x956bba=200+25*j;*(short*)0x956bb8=100;print(c);};
 u(bw+0x484)=0;modalLine(0);expect(!queued);u(bw+0x484)=25;
 u(bw+0x468)=1;modalLine(0);expect(!queued);u(bw+0x468)=440;
 ptr(scratch+256)[0]='X';modalLine(0);expect(!queued);ptr(scratch+256)[0]=0;
 for(unsigned j=0;j<2;++j){modalLine(j);expect(queued==j+1&&queue[j].id==968&&u(sp+4)!=scratch+j*128);}
 draw();resetstate(9,false);
 // Immediate-tail course prompts: the exactly copied widget only, its original
 // caller and activation, then consume once; do not match another copy by text.
 resetstate(32,false);
 for(const auto id:{1122u,1123u,897u}){
  const auto call=id==1122?0x4eada8u:0x4eae55u;const auto pc=0x4e7990u;
  auto bind=[&](unsigned nid,uint32_t src,uint32_t wh){SafetyHookContext b{};b.esp=sp-40;b.esi=wh;b.ebp=w-0x1f7c;
   u(b.esp)=call;u(b.esp+4)=wh;u(b.esp+8)=src;u(b.esp+12)=nid;u(b.esp+64)=pc;field_text_set(b);};
  auto paint=[&](uint32_t caller){SafetyHookContext b{};b.esp=sp;b.esi=w+0x4e;u(sp)=0x48f45a;u(sp+4)=fmt;u(sp+8)=b.esi;u(sp+24)=caller;print(b);};
  strcpy(ptr(w+0x4e),table[id]);u(w)=0x5c18a0;u(w-0x1f7c)=0x5cec1c;u(0x5cec28)=0x4ea610;
  bind(id,key(id),w+4);paint(pc);expect(!queued);bind(id,key(539),w);paint(pc);expect(!queued);
  bind(id,key(id),w);paint(pc+1);expect(!queued);
  paint(pc);expect(queued==1&&queue[0].id==id&&u(sp+4)==fmt&&u(sp+8)!=w+0x4e);
  paint(pc);expect(queued==1&&u(sp+8)==w+0x4e);draw();
  bind(id,key(id),w);draw();paint(pc);expect(!queued);
 }
 // Result and frontend do not share an arm across the switch.
 Game::state=22;Game::gameplay=false;direct(935);expect(!queued);draw();
 deviceLost();expect(!hudGate.maySuppress()&&!ready);
 Settings::VREnabled=false;expect(routeNow()==HudPolicy::Route::Off);
 std::printf("PASS: actual VR print/queue/field/ownership source, %u assertions, synthetic and screenshot text; no Windows/HMD result.\n",assertionCount);
}
'''
# Optional owner-local run: feed the real 66 immutable names and six table
# entries into the same unmodified print/queue code; keep them out of source,
# logs, CI artifacts and release packages.
if os.environ.get('OR2_VR_TEST_STOCK_EXE') or os.environ.get('OR2_VR_TEST_LANG_FILE'):
    import struct
    from verify_ko_vr_owned_jan02 import main as verify_owned
    ef=os.environ['OR2_VR_TEST_STOCK_EXE'];lf=os.environ['OR2_VR_TEST_LANG_FILE']
    verify_owned(ef,lf)
    b=Path(ef).read_bytes();raw=Path(lf).read_bytes()
    def literal(s):return '"'+''.join('\\x%02x'%v for v in s.encode('ascii'))+'"'
    names=[]
    for i in range(66):
        addr=struct.unpack_from('<I',b,0x635f40-0x62f000+0x22e000+4*i)[0]
        off=addr-0x596000+0x195000
        names.append(literal(b[off:off+128].split(bytes(1),1)[0].decode('ascii')))
    setup=[]
    for i in (*range(129,189),497,498,897,968,969,1092,1093,1094,1122,1123):
        off=struct.unpack_from('<I',raw,8+4*i)[0]
        msg=raw[off:].decode('utf-16-le').split(chr(0),1)[0]
        setup.append('strcpy(ptr(uintptr_t(table[%d])),%s);'%(i,literal(msg)))
    post=post.replace(' // January 2:', '\n'.join(setup)+'\n // January 2:')
    post=post.replace('std::snprintf(ptr(source),96,"Fixture course name %u",idx);',
                      'constexpr const char* stockNames[]{'+','.join(names)+'};strcpy(ptr(source),stockNames[idx]);')
# The source uses 4-byte guest ABI. For host mock only, fail the harness on
# 64-bit if native printer arguments have not been made explicit-width.
with tempfile.TemporaryDirectory() as d:
    p=Path(d);(p/'fixture.cpp').write_text(pre+'\n'+body+'\n'+post)
    subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-O0','-g0','-no-pie','-Wl,-Ttext-segment=0x10000000','-DOUTRUN_VR_R26_HUD_COMPARE=1','-I',str(root/'src'),str(p/'fixture.cpp'),'-o',str(p/'fixture')],check=True)
    subprocess.run([str(p/'fixture')],check=True)
