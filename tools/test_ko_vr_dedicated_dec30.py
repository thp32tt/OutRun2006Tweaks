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
struct ImVec4{float x,y,z,w;};struct ImFont{bool IsGlyphInFont(ImWchar)const{return true;}ImVec2 CalcTextSizeA(float sz,float,int,const char* s)const{return {float(strlen(s)),sz};}};
struct ImDrawList{int texts=0;std::string last;ImVec2 lastPos;void AddText(ImFont*,float,ImVec2 p,unsigned,const char* s,const char* =nullptr,float=0,const ImVec4* =nullptr){++texts;last=s;lastPos=p;}void PushClipRect(ImVec2,ImVec2,bool){}void PopClipRect(){}};
struct ImDrawData{bool Valid{};int FrameCount{};ImVec2 DisplayPos,DisplaySize,FramebufferScale;void* OwnerViewport{};void* Textures{};std::vector<ImDrawList*>CmdLists; void Clear(){CmdLists.clear();}void AddDrawList(ImDrawList* d){CmdLists.push_back(d);}};
struct Atlas{ImFont* AddFontFromFileTTF(const char*,float){return nullptr;}};
namespace ImGui {struct IO{ImVec2 DisplaySize{3440,1440};Atlas* Fonts=nullptr;};inline IO io;inline ImDrawList bg;IO& GetIO(){return io;}ImDrawList* GetBackgroundDrawList(){return &bg;}}
#define IM_COL32(R,G,B,A) ((unsigned)(A)<<24|(unsigned)(B)<<16|(unsigned)(G)<<8|(unsigned)(R))
namespace Module{inline std::filesystem::path DllPath,ExePath;inline void* ExeHandle=nullptr;template<class T=uint8_t>T* exe_ptr(uintptr_t r){return reinterpret_cast<T*>(0x400000+r);}}
namespace Game{inline int state=9,*current_mode=&state;inline bool gameplay=false;inline bool is_vr_gameplay_presentation(){return gameplay;}inline ImVec2 scale{2.f,2.f},size{1920,1080};inline auto*screen_scale=&scale,*screen_resolution=&size;}
namespace Settings{inline bool VREnabled=true, OverlayEnabled=true;inline int UIScalingMode=1,UILetterboxing=1;}
struct SafetyHookContext{uintptr_t esp{},esi{},edi{},ecx{},ebx{};};struct SafetyHookMid{bool on=false;explicit operator bool()const{return on;}void reset(){on=false;}};
namespace safetyhook{SafetyHookMid create_mid(uint8_t*,void(*)(SafetyHookContext&)){return {true};}}
struct Hook{virtual std::string_view description()=0;virtual bool validate()=0;virtual bool apply()=0;};
namespace spdlog{template<class...T>void info(const char*,T&&...){}}
'''
post=r'''
int main(){
 using namespace KoDesktop;
 auto expect=[](bool b,std::source_location origin=std::source_location::current()){if(!b)std::fprintf(stderr,"fixture assertion line %u\n",origin.line());assert(b);};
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
 // Exact frontend and HUD are disjoint; no desktop or active pause fallback.
 for(auto mode:{18,19,20}){resetstate(mode,true);expect(routeNow()==HudPolicy::Route::Off);inv(0x4ead78,852,key(852));expect(queued==0);}
 resetstate(16,true);expect(armedRoute==HudPolicy::Route::Hud);inv(0x4ead78,852,key(852));expect(queued==0);
 auto direct=[&](unsigned id){u(sp)=0x400001;u(sp+4)=key(id);u(sp+8)=0;u(sp+12)=0;SafetyHookContext ct{};ct.esp=sp;print(ct);};
 direct(847);expect(queued==1&&u(sp+4)==key(847));draw(); ImDrawData all,hd,ordinary;ImDrawList foreign;all.CmdLists={&ImGui::bg,&foreign};
 expect(splitHudDrawData(&all,hd,ordinary)&&hd.CmdLists.size()==1&&hd.CmdLists[0]==&ImGui::bg&&ordinary.CmdLists.size()==1&&ordinary.CmdLists[0]==&foreign);
 beginHudStereoPass();hudStereoResult(false);endHudStereoPass();direct(847);expect(u(sp+4)==key(847));draw();
 beginHudStereoPass();hudStereoResult(true);endHudStereoPass();direct(847);expect(u(sp+4)!=key(847));direct(935);expect(queued==1&&u(sp+4)==key(935));draw();
 deviceLost();expect(!hudGate.maySuppress()&&!ready);
 Settings::VREnabled=false;expect(routeNow()==HudPolicy::Route::Off);
 std::puts("PASS: actual VR print/queue/field/ownership source against synthetic fixtures; no Windows/HMD result.");
}
'''
# The source uses 4-byte guest ABI. For host mock only, fail the harness on
# 64-bit if native printer arguments have not been made explicit-width.
with tempfile.TemporaryDirectory() as d:
    p=Path(d);(p/'fixture.cpp').write_text(pre+'\n'+body+'\n'+post)
    subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-O0','-g0','-no-pie','-Wl,-Ttext-segment=0x10000000','-DOUTRUN_VR_R26_HUD_COMPARE=1','-I',str(root/'src'),str(p/'fixture.cpp'),'-o',str(p/'fixture')],check=True)
    subprocess.run([str(p/'fixture')],check=True)
