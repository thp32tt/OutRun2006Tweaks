#!/usr/bin/env python3
"""Compile actual release hook workers, rollback functions, callbacks and buffer
registry against instrumented SafetyHook/COM objects. No D3D driver is loaded."""
from pathlib import Path
import subprocess
import tempfile
import re
import os
import shutil
from verify_v003_partial_install_isolation import BASE, source, body

def section(s, a, b):
    i = s.index(a)
    return s[i:s.index(b,i)]
def catch_block(s, name, next_token):
    start = body(s, name)
    i = s.index(start)
    return s[i:s.index(next_token,i)]

def compile_run(tmp,name,code):
    cpp = tmp/(name+'.cpp')
    exe = tmp/(name+('.exe' if os.name=='nt' else ''))
    cpp.write_text(code)
    if os.name=='nt' and shutil.which('cl'):
        cmd = ['cl','/nologo','/EHsc','/std:c++20','/I'+str(BASE),str(cpp),'/Fe:'+str(exe)]
    else:
        cmd = [os.getenv('CXX','g++'),'-std=c++20','-pthread','-I',str(BASE),str(cpp),'-o',str(exe)]
    subprocess.run(cmd,cwd=tmp,check=True)
    subprocess.run([str(exe)],check=True)

def installers():
    r9,r30=source(''),source('_r30_r26_safe')
    h9 = re.findall(r'SafetyHookInline (R9\w+CallbackHook)\{\}',r9)
    h30 = re.findall(r'SafetyHookInline (R30\w+R29Hook)\{\}',r30)
    assert len(h9)==9 and len(h30)==6
    callbacks = set(re.findall(r'create_inline\(\s*reinterpret_cast<void\*>\(&([\w]+)\),\s*([\w]+),\s*disabled\)',
                               body(r9,'R9InstallCallbackPolicy')+body(r30,'R30InstallThread')))
    names = {n for pair in callbacks for n in pair}
    text = r"""
#include <atomic>
#include <array>
#include <cassert>
#include <optional>
#include <thread>
#include <vector>
#include <cstdint>
#include "published_hook_lifetime.hpp"
#define __stdcall
#define WINAPI
using HRESULT=int; using DWORD=unsigned; struct IDirect3DDevice9{} game;
struct D3DPRESENT_PARAMETERS{}; using IDirect3DSurface9=int;
constexpr bool SUCCEEDED(int hr){return hr>=0;}
int mode,point,retireMode,created,enabled,retired,nativeHr,nativeCalls,teardown;
bool capture;
struct SafetyHookInline {
    bool original=false, active=false;
    explicit operator bool() const {return original;}
    bool enabled() const {return active;}
    std::optional<int> enable(){if (++::enabled==point && mode>=2) {
        if (mode==3) throw 1; return {}; } active=true; return 0;}
    std::optional<int> disable(){++retired;if(retireMode==2) throw 1;
        if(retireMode==1)return {}; active=false;return 0;}
    template<class T,class...A> T stdcall(A...){assert(original);++nativeCalls;return nativeHr;}
};
namespace safetyhook {
struct InlineHook{enum {StartDisabled};};
template<class F> SafetyHookInline create_inline(void*,F,int) {
    if(++created==point && mode<=1){if(mode==1)throw 1; return {};}
    return {true,false}; }
}
namespace spdlog {template<class...T>void info(T...){} template<class...T>void error(T...){}
template<class...T>void warn(T...){}}
namespace HookManager {void ReportAsyncResult(const char*,bool){}}
void Sleep(unsigned){}
namespace OutRunVR::RuntimeEligibility {enum class InstallState {Pending, Ready, Failed};}
using State=OutRunVR::RuntimeEligibility::InstallState;
std::atomic<State> R30InstallState{State::Pending},R26InstallState{State::Ready};
const unsigned StereoInstallReady=1,StereoInstallFailed=2;
std::atomic<unsigned> StereoInstallState{1};
std::atomic<IDirect3DDevice9*> StereoInstalledDevice{&game};
const char* R9BuildId="test";
void R30StopBufferShadowCapture(){capture=false;}
void R30InstallBufferCreationHooks(IDirect3DDevice9*){}
double R30HudScaleValue(){return 1;}
bool IsGameDevice(IDirect3DDevice9* d){return d==&game;}
void R9ReleaseMonoResources(){++teardown;} void R9ReleaseDepthIdentity(){++teardown;}
bool R9StereoSeeded,R9MonoSeeded,R9MonoBackupGap,R9MonoElisionArmed,R9ExpectMainDepthAfterReset;
int R9MonoElisionFailureStreak; IDirect3DSurface9* TrackedDepthStencil{};
void R9CaptureMainDepth(IDirect3DSurface9*,const char*){++teardown;}
"""
    names.discard("ResetDestR9")
    text+='\n'.join('void '+n+'(){}' for n in sorted(names))+'\n'
    text+='\n'.join('SafetyHookInline '+n+';' for n in h9+h30)+'\n'
    text+=section(r9,'constexpr std::uint32_t R9InstallPending','IDirect3DSurface9* R9MainDepthIdentity')+'\n'
    text+=body(r9,'ResetDestR9')+'\n'
    text+=section(r9,'std::array<SafetyHookInline*, 9> R9CallbackPolicyHooks','class VRFinalTestR9Hook')+'\n'
    text+=body(r30,'R30OverlayCallbacksArmed')+'\n'
    text+=section(r30,'std::array<SafetyHookInline*, 6> R30OverlayHooks','class VRStereoR30HudHook')+'\n'
    return text + r"""
int main(){
  for(bool r30:{false,true}) for(mode=0;mode<4;++mode)
  for(point=1;point<=(r30?6:9);++point) for(retireMode=0;retireMode<3;++retireMode){
    R30InstallState=State::Pending; R9InstallState=R9InstallPending; capture=true;
    created=enabled=retired=teardown=nativeCalls=0;
    for(auto*h:R9CallbackPolicyHooks())*h={};
    for(auto*h:R30OverlayHooks())*h={};
    if(r30)R30InstallThread(nullptr);else R9InstallThread(nullptr);
    assert(r30?(R30InstallState==State::Failed && !capture):R9InstallState==R9InstallFailed);
    assert(retired==(mode>=2?point-1:0)); // every activated original survives disable failure/throw
    if(mode>=2 && !r30){
      for(int result:{-978,1}){
        nativeHr=result;
        assert(ResetDestR9(&game,nullptr)==result && !teardown);
      }
      assert(nativeCalls==2);
    }
  }
  // A detour already entered before rollback but has not called its trampoline.
  for(retireMode=0;retireMode<3;++retireMode){
    R9ResetCallbackHook={true,true};R9InstallState=R9InstallPending;
    std::atomic<bool>entered{false},resume{false}; nativeCalls=teardown=0;nativeHr=-1234;
    std::thread delayed([&]{entered=true;while(!resume.load())std::this_thread::yield();
      assert(ResetDestR9(&game,nullptr)==-1234);});
    while(!entered.load())std::this_thread::yield();R9RollbackCallbackPolicy();
    resume=true;delayed.join();assert(!teardown && nativeCalls==1);
  }
}
"""

def middle_layers():
    sources={n:source("_r"+str(n)) for n in (13,22,26)}
    text=installers().split("void Sleep(unsigned)")[0]+r"""
using D3DPRIMITIVETYPE=int; using UINT=unsigned;using RECT=int;using HWND=void*;using RGNDATA=int;
using State=int;
namespace OutRunVR::RuntimeEligibility {enum class InstallState{Pending,Ready,Failed};
 bool IsReady(const std::atomic<InstallState>& s){return s.load()==InstallState::Ready;}}
using Status=OutRunVR::RuntimeEligibility::InstallState;
std::atomic<Status>R22InstallState,R26InstallState;
const unsigned R13InstallFailed=2;std::atomic<unsigned>R13InstallState;std::atomic<bool>R13OverlayReady;
namespace OutRunVR::State::StateBlockTracker {void SetR22Reliable(bool){}void SetLifecycleHooksReady(bool){}
bool R22Reliable(){return false;}bool CoverageLost(){return true;}}
namespace OutRunVR {const int StereoFailureLeftDrawFailed=0;}
bool R13ForceMonoShadow;
bool IsGameDevice(IDirect3DDevice9*d){return d==&game;}
void R22FailClosedEligibility(){++teardown;}void R22ResetBaselineTracking(){++teardown;}
void R22PrimeShadowState(IDirect3DDevice9*){++teardown;}int R22ShadowState;
bool FAILED(int hr){return hr<0;}
bool R26TrackedOcclusionNeedsSingleExecution(IDirect3DDevice9*){++teardown;return false;}
bool R26TrackedOcclusionDrawIsWriteFree(IDirect3DDevice9*){return false;}
void NotifyTopLevelDraw(IDirect3DDevice9*){++teardown;}
void R9Poison(int,const char*,int){++teardown;}
int R26OcclusionUnreliableStateRejects,R26OcclusionWriteRejects,R26TrackedOcclusionSingleExec,OcclusionStereoRejects;
bool R26FirstOcclusionUnreliableStateLogged,R26FirstOcclusionWriteRejectLogged,R26FirstTrackedOcclusionLogged;
SafetyHookInline DrawPrimitiveHook;
"""
    hooks=set()
    for src in sources.values():
        hooks.update(re.findall(r'SafetyHookInline (R\d+\w+Hook)\{\}',src))
    text+='\n'.join("SafetyHookInline "+h+";" for h in sorted(hooks))+'\n'
    for n,rollback,f in [(13,"R13RollbackOverlayHooks","PresentDestR13"),
                         (22,"R22RollbackHooks","ResetDestR22"),
                         (26,"R26RollbackHooks","DrawPrimitiveDestR26")]:
        text+=body(sources[n],rollback)+'\n'
        if n==26:
            text+="template <typename ActualDraw, typename NormalR23Draw>\n"+body(sources[n],"R26GuardTrackedOcclusion")
        text+=body(sources[n],f)+'\n'
    return text+r"""
int main(){
 for(retireMode=0;retireMode<3;++retireMode)for(int outcome:{-998,1}){
    R13OverlayReady=false;R22InstallState=Status::Pending;R26InstallState=Status::Pending;
    R13PresentR9Hook={true,true};R22ResetR13Hook={true,true};R26DrawPrimitiveR23Hook={true,true};
    nativeHr=outcome;nativeCalls=teardown=0;R13ForceMonoShadow=true;
    auto callbacks=[&]{assert(PresentDestR13(&game,nullptr,nullptr,nullptr,nullptr)==outcome);
        assert(ResetDestR22(&game,nullptr)==outcome);assert(DrawPrimitiveDestR26(&game,4,0,1)==outcome);};
    callbacks();
    R13RollbackOverlayHooks();R22RollbackHooks();R26RollbackHooks();
    assert(R13InstallState==R13InstallFailed && R22InstallState==Status::Failed && R26InstallState==Status::Failed);
    callbacks();assert(R13ForceMonoShadow && !teardown && nativeCalls==6);
 }
}
"""
def buffers():
    s=source('_r30_r26_safe')
    text=r"""
#include <atomic>
#include <thread>
#include <vector>
#include <mutex>
#include <cassert>
#include <cstring>
#include <cstdint>
#include "r30_shadow_ranges.hpp"
#include "r30_shadow_scratch.hpp"
#include "r30_shadow_bytes.hpp"
#include "r30_early_rhw_shadow.hpp"
#define __stdcall
#define STDMETHODCALLTYPE
using UINT=unsigned;using ULONG=unsigned;using HRESULT=int;using DWORD=unsigned;
constexpr HRESULT S_OK=0,E_POINTER=-1,E_NOINTERFACE=-2;
bool FAILED(int hr){return hr<0;}bool SUCCEEDED(int hr){return hr>=0;}
using D3DFORMAT=int;using D3DPOOL=int;using D3DRESOURCETYPE=int;
constexpr int D3DFMT_INDEX16=1,D3DFMT_INDEX32=2,D3DFMT_UNKNOWN=0,D3DPOOL_DEFAULT=0;
constexpr int D3DRTYPE_VERTEXBUFFER=1,D3DRTYPE_INDEXBUFFER=2;
constexpr int D3DSPD_IUNKNOWN=1,D3DLOCK_READONLY=16,D3DLOCK_DISCARD=32;
struct GUID{unsigned a;unsigned short b,c;unsigned char d[8];};
using REFGUID=const GUID&;using REFIID=int;constexpr int IID_IUnknown=42;
struct IUnknown{virtual HRESULT QueryInterface(REFIID,void**)=0;virtual ULONG AddRef()=0;virtual ULONG Release()=0;};
namespace Microsoft::WRL {
template<class T>class ComPtr{T* p=nullptr;public:
 ComPtr()=default;ComPtr(std::nullptr_t){} ComPtr(const ComPtr& o):p(o.p){if(p)p->AddRef();}
 ComPtr(ComPtr&& o):p(o.p){o.p=nullptr;}~ComPtr(){if(p)p->Release();}
 T* Get()const{return p;} T* operator->()const{return p;}explicit operator bool()const{return p!=nullptr;}
 void Attach(T* t){if(p)p->Release();p=t;}
};}
struct IDirect3DDevice9{std::atomic<int> refs{0};void Release(){--refs;}} game,other;
std::atomic<IDirect3DDevice9*>StereoInstalledDevice{&game};
struct Desc{UINT Size=16;DWORD Usage=0;int Pool=0,Format=D3DFMT_INDEX16;};
using D3DVERTEXBUFFER_DESC=Desc;using D3DINDEXBUFFER_DESC=Desc;
struct IDirect3DResource9{
 int type; IDirect3DDevice9* owner; bool noOwner=false,denyData=false; Desc desc{};
 std::atomic<int> sets{0};std::mutex mutex;IUnknown* value=nullptr;unsigned key=0;
 ~IDirect3DResource9(){if(value)value->Release();}
 int GetType(){return type;}
 int GetDevice(IDirect3DDevice9**o){if(noOwner)return -1;*o=owner;++owner->refs;return 0;}
 int GetDesc(Desc*d){*d=desc;return 0;}
 int GetPrivateData(REFGUID k,void*out,DWORD*size){std::lock_guard<std::mutex>l(mutex);
  if(!value||k.a!=key)return -1;assert(*size==sizeof(IUnknown*));value->AddRef();
  *static_cast<IUnknown**>(out)=value;return 0;}
 int SetPrivateData(REFGUID k,const void*p,DWORD size,DWORD flags){std::lock_guard<std::mutex>l(mutex);
  if(denyData)return -1;assert(!value && size==sizeof(IUnknown*) && flags==D3DSPD_IUNKNOWN);
  value=(IUnknown*)p;key=k.a;value->AddRef();++sets;return 0;}
};
using IDirect3DVertexBuffer9=IDirect3DResource9;using IDirect3DIndexBuffer9=IDirect3DResource9;
namespace OutRunVR::GameSemantic{thread_local unsigned ExternalOverlaySemanticDepth=0;}
int nativeHr=0,nativeCalls=0;struct SafetyHookInline {
 template<class T,class...Args>T stdcall(Args...){++nativeCalls;return nativeHr;}};
"""
    text+=section(s,'constexpr UINT R30MaxShadowBytes','        struct R30ScratchBuffers')
    text+=section(s,'        void R30MergeValidRange','        bool R30CopyVertexShadow')
    text+=section(s,'        HRESULT __stdcall R30VertexBufferLockDest','        template <typename Destination>')
    return text+r"""
int main(){
 for(int type:{D3DRTYPE_VERTEXBUFFER,D3DRTYPE_INDEXBUFFER}){
   IDirect3DResource9 gameBuffer{type,&game}, foreignBuffer{type,&other};
   auto lock=[&](auto*p,void**data){
     return type==D3DRTYPE_VERTEXBUFFER?R30VertexBufferLockDest(p,0,4,data,0):R30IndexBufferLockDest(p,0,4,data,0);};
   auto unlock=[&](auto*p){return type==D3DRTYPE_VERTEXBUFFER?R30VertexBufferUnlockDest(p):R30IndexBufferUnlockDest(p);};
   auto lookup=[&](auto*p){return type==D3DRTYPE_VERTEXBUFFER?R30FindVertexShadow(p):R30FindIndexShadow(p);};
   auto ensure=[&](auto*p){return type==D3DRTYPE_VERTEXBUFFER?R30EnsureVertexShadow(p):R30EnsureIndexShadow(p);};
   unsigned sample=0x1234;void* data=&sample;
   R30BufferShadowCaptureArmed=false;nativeHr=1;assert(lock(&gameBuffer,&data)==1);
   assert(!lookup(&gameBuffer));R30BufferShadowCaptureArmed=true;
   for(int hr:{-99,1}){nativeHr=hr;int before=nativeCalls;assert(lock(&foreignBuffer,&data)==hr);
       assert(unlock(&foreignBuffer)==hr && nativeCalls==before+2 && !foreignBuffer.sets);}
   assert(!R30ShadowReservedBytes.load());
   nativeHr=-2;assert(lock(&gameBuffer,&data)==-2 && !gameBuffer.sets);
   gameBuffer.noOwner=true;nativeHr=1;assert(lock(&gameBuffer,&data)==1 && !gameBuffer.sets);
   gameBuffer.noOwner=false;gameBuffer.denyData=true;assert(lock(&gameBuffer,&data)==1 && !R30ShadowReservedBytes.load());
   gameBuffer.denyData=false;OutRunVR::GameSemantic::ExternalOverlaySemanticDepth=1;
   assert(lock(&gameBuffer,&data)==1 && !gameBuffer.sets);
   OutRunVR::GameSemantic::ExternalOverlaySemanticDepth=0;
   std::vector<std::thread> publishers;for(int n=0;n<16;++n)
      publishers.emplace_back([&]{assert(ensure(&gameBuffer));});
   for(auto& t:publishers)t.join();
   assert(gameBuffer.sets==1 && R30ShadowReservedBytes==16);
   assert(lock(&gameBuffer,&data)==1 && unlock(&gameBuffer)==1);
   auto entry=lookup(&gameBuffer);assert(entry&&entry->bytes.size()==16 &&
        !std::memcmp(entry->bytes.data(),&sample,sizeof(sample)));
   assert(!game.refs && !other.refs);
 } assert(!R30ShadowReservedBytes.load());
 // Four 16-MiB reservations fit; a foreign allocation and the fifth game
 // buffer do not consume a byte beyond the shared cap. No payload is allocated.
 {
   IDirect3DResource9 a{1,&game},b{2,&game},c{1,&game},d{2,&game},overflow{1,&game},foreign{2,&other};
   for(auto*p:{&a,&b,&c,&d,&overflow,&foreign})p->desc.Size=R30MaxShadowBytes;
   assert(!R30EnsureVertexShadow(&b) && !R30EnsureIndexShadow(&a)); // shared method, wrong resource type
   assert(!R30EnsureIndexShadow(&foreign));
   assert(R30EnsureVertexShadow(&a)&&R30EnsureIndexShadow(&b)&&R30EnsureVertexShadow(&c)&&R30EnsureIndexShadow(&d));
   assert(!R30EnsureVertexShadow(&overflow) && R30ShadowReservedBytes==R30TotalShadowBudgetBytes);
 }
 assert(!R30ShadowReservedBytes.load());
 // Actual reuse of an identical resource address cannot transfer game bytes to a foreign device.
 alignas(IDirect3DResource9) unsigned char slot[sizeof(IDirect3DResource9)];
 auto* r=new(slot)IDirect3DResource9{D3DRTYPE_VERTEXBUFFER,&game};
 {auto retained=R30EnsureVertexShadow(r);assert(retained);r->~IDirect3DResource9();
  r=new(slot)IDirect3DResource9{D3DRTYPE_VERTEXBUFFER,&other};
  assert(!R30EnsureVertexShadow(r) && !r->sets && R30ShadowReservedBytes==16);}
 r->~IDirect3DResource9();assert(!R30ShadowReservedBytes.load());
}
"""
if __name__=="__main__":
    with tempfile.TemporaryDirectory() as d:
        compile_run(Path(d),"partial-install",installers())
        compile_run(Path(d),"middle-layers",middle_layers())
        compile_run(Path(d),"resource-owner",buffers())
    print("Source-bound R9/R30 install faults, R13/R22/R26 forward/retire, retained originals, VB/IB ownership and lifetime: PASS")
