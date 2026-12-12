"""Exercise the production desktop/selector model, PMT and raster adapters together.

Linux fixture uses a static low-address fake game arena (-no-pie) for retail DWORDs.
No retail assets or EXE are read, copied or executed. Shader/KN5 coverage is tested
separately by kn5_stereo_upload_smoke.py. Here the GPU and the engine are fakes.
"""
from pathlib import Path
import subprocess, tempfile, sys
root = Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]
game = root / 'src/vr/game'
hooks=(root/'src/hooks_graphics.cpp').read_text()
mono=(game/'ac_mono_raster.hpp').read_text()
def between(s,a,b):
    start=s.index(a)
    return s[start:s.index(b,start)]
queue=between(hooks,'    static bool NativeModelQueueEmpty()', '            AcEvent(acCamera,model,"ELIGIBLE","VR_PLAYER");')
consumers=between(hooks,'    using LensOpaquePmtEntryFn =','    static bool NativeSortedAlphaEdgeCanonical()')
desktop=between(hooks,'    static void __cdecl TraceAcDesktopPmtEntry(', '    static void __cdecl TraceLensOpaquePmtEntry(')
# Preserve the production queue and owner code unchanged. Replace only dependencies.
source=r'''
#include "ac_view_policy.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <type_traits>
#define __cdecl
#define SUCCEEDED(hr) ((hr)>=0)
constexpr int E_FAIL=-1;
constexpr unsigned D3DPT_TRIANGLELIST=4;
using UINT=unsigned;
using HRESULT=int;
struct D3DMATRIX {
 float m[4][4]{};
 void Reset(){for(int i=0;i<4;++i)m[i][i]=1.f;}
};
#define _11 m[0][0]
#define _22 m[1][1]
#define _44 m[3][3]
struct D3DVIEWPORT9 {unsigned X=0,Y=0,Width=1920,Height=1080;float MinZ=0.f,MaxZ=1.f;};
struct IDirect3DSurface9 {int refs=0;void Release(){assert(refs>0);--refs;}} mainSurface,other,depth;
enum Fault {OK,NO_FRAME,WRONG_CAR,WRONG_SLOT,WRONG_VARIANT,WRONG_KIND,MALFORMED,
 MISSING_MAIN,MISSING_DEPTH,NO_RESET_GUARD,NOT_READY,NO_GAUGES,VIEWPORT_DRIFT,ALPHA_DRIFT,
 FOREIGN_MESH,SOURCE_DRIFT,BAD_MATERIAL,DRAW_FAILURE,FAILED_RESTORE,NO_GPU_GEN,
 OFFSCREEN,RECORDING,UNKNOWN_VIEW,NOT_MANAGER,FADE,REVOKED,NO_CONSUMER,NO_EDGE,HIDDEN,
 INVALID_EVENT,DUPLICATE_HOST,NO_QUEUE_MODE,NESTED,END};
Fault fault=OK;
unsigned raw=0,stock=0,wrapper=0,prepared=0,monoDraws=0,quarantined=0,begins=0,ends=0;
bool drift=false,selector=false,merged=false,alt=false;
struct IDirect3DDevice9 {
 int GetRenderTarget(int,IDirect3DSurface9** s){*s=&mainSurface;++(*s)->refs;return 0;}
 int GetDepthStencilSurface(IDirect3DSurface9** s){if(fault==MISSING_DEPTH)return E_FAIL;*s=&depth;++(*s)->refs;return 0;}
 int GetViewport(D3DVIEWPORT9* v){*v={};if(drift&&fault==VIEWPORT_DRIFT)++v->X;return 0;}
 int DrawIndexedPrimitive(unsigned,unsigned,unsigned,unsigned,unsigned,unsigned){++raw;return fault==DRAW_FAILURE?E_FAIL:0;}
} device;
struct EVWORK_CAR {
 unsigned dword0=8, flags_4=0x4000;
 unsigned char car_id_10=0;
 int car_kind_11=2;
 D3DMATRIX matrix_B0{},matrix_F0{};
 float field_1F8=130.f;
 unsigned dword20C=4500,cur_gear_208=2;
 unsigned char extra[0xf00]{};
} car;
struct Camera {int cam_mode_34A=2;} cam;
void Original(EVWORK_CAR*,int,int);
void QueueStart();
void QueueFinish();
void Pmt(const std::uint32_t*){++stock;}
alignas(32) unsigned char image[0x600000]{};
namespace Module {
 template<class T> T* exe_ptr(unsigned rva){return reinterpret_cast<T*>(image+rva);}
 template<class T> T fn_ptr(unsigned rva){
    if constexpr(std::is_same_v<T,void(*)(EVWORK_CAR*,int,int)>){assert(rva==0x69600);return Original;}
    else if constexpr(std::is_same_v<T,void(*)()>){assert(rva==0x52b0||rva==0x52c0);return rva==0x52b0?QueueStart:QueueFinish;}
    else {assert(rva==0x4700||rva==0x5cf0);return Pmt;}
 }
}
namespace Game {
 bool is_vr_gameplay_presentation(){return !selector||fault==DUPLICATE_HOST;}
 auto* pl_car(){return fault==WRONG_CAR?nullptr:&car;}
 auto* camera(){return &cam;}
 auto* D3DDevice(){return &device;}
}
bool IsPlayableCarGameplay(){return !selector;}
namespace Settings {
 struct Value {int value;int get()const{return value;}operator int()const{return value;}};
 Value VREnabled{0},VRExternalFerrariTest{1},VRF50ExternalModel{0},VRExternalFerrariNativeCallbackReplacement{1},VRExternalFerrariTestCarId{2};
}
namespace QuestCockpitGlassLive {bool Memory(const void* p,std::size_t){return p!=nullptr;}}
namespace OutRunVRStereo {void RetireRepeatedNativeVehicle(std::uintptr_t){}}
#define OUTRUN_AC_DEBUG_IDENTITY 1
namespace OutRunVR::AcDebug {
 unsigned identity=0,drawn=0;
 void Identity(int requested,int model,int kind,int lane,int vm) noexcept {
   assert(Settings::VRExternalFerrariTestCarId.value==requested);
   assert(kind==car.car_kind_11&&lane==car.car_id_10);
   assert(vm==int(car.flags_4>>14)&&model==kind-(fault==WRONG_KIND));
   ++identity;
 }
 void View(bool vr,int,int,const char*) noexcept {assert(vr==bool(Settings::VREnabled.value));}
 void Result(const char* status,const char* reason,int model) noexcept {
   if(!std::strcmp(status,"DRAWN")){
     assert(!std::strcmp(reason,selector?(merged?"KN5_C2C":"KN5_O2SP"):"KN5_MONO"));
     assert(car.car_kind_11==model);
     ++drawn;
   }
 }
}
namespace OutRunVR::State::StateBlockTracker {bool Recording(){return fault==RECORDING;}}
namespace OutRunVR::QuestCockpitV2 {
 bool InSceneEffect(){return fault==OFFSCREEN;}
 struct Trace {bool Active()const{return !selector&&fault!=NO_FRAME;}unsigned ActiveEpoch()const{return 71;}} trace;
 auto& NativeFrameTrace(){return trace;}
}
namespace OutRunVR::AcPreview {
 bool Current(EVWORK_CAR* p,int m,bool c2c){return selector&&p==&car&&m==car.car_kind_11&&merged==c2c&&fault!=INVALID_EVENT;}
}
namespace OutRunVR::DinoSidecar {
 bool AcDesktopMode(){return !Settings::VREnabled;}
 bool AcStereoMode(){return Settings::VREnabled;}
 AcMode AcLaunchMode(){return AcDesktopMode()?AcMode::Desktop:AcMode::Stereo;}
 bool AcManagerSource(int){return fault!=NOT_MANAGER;}
 bool MainBackbufferActive(IDirect3DDevice9* d){return d==&device&&fault!=MISSING_MAIN;}
 enum class FerrariModelSlot{GenericId};
 struct DashboardTelemetry {unsigned speed;};
 DashboardTelemetry SanitizeDashboardTelemetry(float speed,unsigned,unsigned){return {unsigned(speed)};}
 struct F {void Reset(){}void Apply(D3DMATRIX&,std::uint64_t,std::uintptr_t,float,bool){}} pose;
 auto& GlobalF50PoseFilter(){return pose;}
 struct IsolatedEyeRaster {
    void* context;
    bool (*current)(void*) noexcept;
    bool (*restoreCurrent)(void*) noexcept;
    using MaterialCheck=bool(*)(void*) noexcept;
    HRESULT (*draw)(void*,UINT,UINT,void*,MaterialCheck) noexcept;
    bool desktop;
 };
 struct Body {
    bool SelectSidecar(FerrariModelSlot,unsigned char){return false;}
    bool PrepareManagedMono(IDirect3DDevice9* d,unsigned char id,float& lift){
        ++prepared;lift=0;return d==&device&&id==car.car_kind_11&&fault!=NOT_READY;
    }
    bool HasGlassMeshes(){return true;}
    bool Kn5DashboardReady(DashboardTelemetry s){return s.speed==(selector?0u:130u)&&fault!=NO_GAUGES;}
    const char* PreparationName(){return "COLD";}
    const char* LastLoadFailureName(){return "MISSING";}
    bool AllowIsolatedCandidateSeed(std::uint64_t e){return e!=0;}
    unsigned CandidateResourceGeneration(IDirect3DDevice9*,FerrariModelSlot,unsigned char){return fault==NO_GPU_GEN?0:91;}
    bool CandidateResourceCurrent(IDirect3DDevice9* d,FerrariModelSlot,unsigned char id,std::uint64_t gen,std::uint64_t e)const{
        return d==&device&&id==car.car_kind_11&&gen==91&&e&&!(drift&&fault==REVOKED);
    }
    void QuarantineUnsafeFrame(IDirect3DDevice9*){++quarantined;}
    struct Report {bool isolatedEyeComplete;struct {bool stateRestored,stateMayBeDirty,possiblySubmitted;} receipt;};
    Report DrawNativeScene(IDirect3DDevice9*,const D3DMATRIX& w,const D3DMATRIX&,const D3DMATRIX&,
        DashboardTelemetry,unsigned,std::uint64_t epoch,unsigned xr,unsigned,IsolatedEyeRaster* r){
        ++monoDraws;
        assert(r->desktop&&epoch!=0&&!xr&&r->current(r->context)&&r->restoreCurrent(r->context));
        assert(w.m[3][0]==(selector?3.f:1.f));
        auto hr=r->draw(r->context,6,2,nullptr,[](void*)noexcept{return fault!=BAD_MATERIAL;});
        return {hr==0&&fault!=FAILED_RESTORE,{fault!=FAILED_RESTORE,fault==FAILED_RESTORE,raw>0}};
    }
 } body;
 auto& GlobalGpu(){return body;}
}
''' + mono[mono.index('namespace OutRunVR::DinoSidecar {'):] + r'''
struct Hook {
 inline static EVWORK_CAR* NativeModelPlayer=&car;
''' + queue + r'''
        }
        original(player,model,variant);
    }
''' + consumers + desktop + r'''
};
using namespace OutRunVR::DinoSidecar;
std::uint32_t* q=Module::exe_ptr<std::uint32_t>(0x464ef8);
std::uint32_t* mode=Module::exe_ptr<std::uint32_t>(0x4999b0);
std::uint32_t* node=Module::exe_ptr<std::uint32_t>(0x380000);
std::uint32_t* flag=Module::exe_ptr<std::uint32_t>(0x380200);
unsigned ptr(const void* p){
 auto v=reinterpret_cast<std::uintptr_t>(p);assert(v<=UINT32_MAX);return unsigned(v);
}
void QueueStart(){++begins;*mode=fault==NO_QUEUE_MODE?1u:0u;}
void QueueFinish(){
    ++ends;
    if(q[0]){
        if(node[8])Hook::TraceNativeVehicleSortedAlpha(node);
        else Hook::TraceAcDesktopPmtEntry(node);
    }
    q[0]=0;*mode=1;
}
void Original(EVWORK_CAR*,int model,int){
    ++wrapper;
    if(model<0||model>=30){++stock;return;}
    auto& profile=*NativeModelProfileFor(model);
    for(unsigned group=0;group<(merged||alt?2u:3u);++group){
        Hook::NativeModelQueueBegin();
        if(!alt||group==1){
            q[0]=1;q[1]=256;q[5]=ptr(node);
            node[5]=1;node[6]=ptr(flag);node[7]=1;node[8]=group==1;
            const auto bank=merged?(group==0?1u:2u):group;
            const unsigned bit=__builtin_ctz(profile.parts[bank]);
            node[14]=alt?AcAlternateId(model):profile.prefix|bit;
            *flag=node[8]?0x202u:1u;
            if(fault==ALPHA_DRIFT)*flag=0;
            if(fault==FOREIGN_MESH)node[14]^=0x80000000u;
            if(fault==SOURCE_DRIFT)cam.cam_mode_34A=3;
            drift=true;
        }
        Hook::NativeModelQueueEnd();
    }
}
unsigned run(int model,int lane,int camera,Fault current){
 fault=current;
 OutRunVR::AcDebug::identity=OutRunVR::AcDebug::drawn=0;
 stock=raw=wrapper=prepared=monoDraws=quarantined=begins=ends=0;
 drift=false;*mode=1;q[0]=0;
 NativeVehicleModelEdgesReady=fault!=NO_EDGE;NativeVehiclePmtConsumerReady=fault!=NO_CONSUMER;
 AcDesktopResetCovered=fault!=NO_RESET_GUARD;
 car.car_kind_11=model+(fault==WRONG_KIND);car.car_id_10=static_cast<unsigned char>(lane);
 car.flags_4=fault==HIDDEN?0u:alt?0x8000u:0x4000u;
 const float opacity=fault==FADE?.5f:1.f;
 std::memcpy(reinterpret_cast<unsigned char*>(&car)+0xe9c,&opacity,4);
 cam.cam_mode_34A=fault==UNKNOWN_VIEW?3:camera;
 const int selected=CanonicalFerrariExternalCarId(model);
 Settings::VRExternalFerrariTestCarId.value=fault==WRONG_SLOT?(selected+1)%15:selected;
 Hook::NativeModelPlayer=fault==NESTED?nullptr:&car;
 auto* layout=Module::exe_ptr<std::uint32_t>(0x1b0cb8+model*0x128);
 Module::exe_ptr<std::uint32_t>(0x1b2f68)[model]=ptr(layout);
 std::memset(layout,0xff,0x128);
 const auto profile=*NativeModelProfileFor(model);
 for(unsigned group=0;group<3;++group){
    unsigned mask=profile.parts[group];unsigned n=0;
    while(mask){
        unsigned bit=__builtin_ctz(mask);assert(n<NativeModelFieldCounts[group]);
        layout[NativeModelFields[group][n++]]=profile.prefix|bit;
        mask&=mask-1;
    }
 }
 layout[1]=AcAlternateId(model)+(fault==MALFORMED);layout[5]=AcAuxId(model);
 if(selector)Hook::OnAcPreview(&car,model,0,merged,Original);
 else Hook::OnNativeRaceModel(&car,model,fault==WRONG_VARIANT?1:0);
 assert(!ActiveAcMonoRaster&&!ActiveNativeVehicleStockReplay);
 assert(wrapper==1&&begins==ends&&!mainSurface.refs&&!depth.refs);
 if(fault==OK){
   if(raw!=1||stock||monoDraws!=1||prepared!=1)
      std::fprintf(stderr,"FAIL model=%d lane=%d view=%d preview=%d alt=%d c2c=%d raw=%u stock=%u draws=%u prep=%u\n",
        model,lane,camera,selector,alt,merged,raw,stock,monoDraws,prepared);
   assert(raw==1&&stock==0&&monoDraws==1&&prepared==1);
   assert(OutRunVR::AcDebug::identity==1);
#if __has_include("vr/game/ac_runtime_diagnostics.hpp")
   assert(OutRunVR::AcDebug::drawn==1);
#endif
 }
 else {assert(!OutRunVR::AcDebug::drawn);assert(stock>0);if(fault!=DRAW_FAILURE&&fault!=FAILED_RESTORE)assert(!raw);}
 return 1;
}
int main(){
 Module::exe_ptr<D3DMATRIX>(0x55D860)->Reset();
 Module::exe_ptr<D3DMATRIX>(0x55D8A0)->Reset();
 car.matrix_B0.Reset();car.matrix_F0.Reset();car.matrix_B0.m[3][0]=1.f;car.matrix_F0.m[3][0]=2.f;
 unsigned n=0;
 for(int model=0;model<30;++model){
    selector=false;merged=false;Settings::VREnabled.value=0;
    for(int lane=0;lane<8;++lane){
        for(int cam=0;cam<=2;++cam)n+=run(model,lane,cam,OK);
        alt=true;n+=run(model,lane,1,OK);n+=run(model,lane,1,FADE);alt=false;
    }
    selector=true;
    for(int vr=0;vr<=1;++vr)for(bool c2c:{false,true}){
        Settings::VREnabled.value=vr;merged=c2c;
        n+=run(model,0,1,OK);n+=run(model,0,1,INVALID_EVENT);
        n+=run(model,0,1,DUPLICATE_HOST);
    }
 }
 selector=false;merged=false;Settings::VREnabled.value=0;
 for(int f=1;f<END;++f)if(f!=INVALID_EVENT&&f!=DUPLICATE_HOST&&f!=FADE)
     n+=run(2,0,2,static_cast<Fault>(f));
 std::printf("AC_MONO_COMPILED_HOOK_PASS %u scenarios; retail/D3D surfaces mocked\n",n);
}
'''
with tempfile.TemporaryDirectory() as temp:
    path=Path(temp)/'ac_hook.cpp'
    path.write_text(source)
    exe=path.with_suffix('')
    subprocess.run(['g++','-no-pie','-std=c++17','-Isrc','-Isrc/vr/game','-Wall','-Wextra','-Werror','-pedantic',
                    str(path),'-o',str(exe)],cwd=root,check=True)
    subprocess.run([str(exe)],check=True)
