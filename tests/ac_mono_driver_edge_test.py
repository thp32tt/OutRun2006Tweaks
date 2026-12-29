"""Compile the unmodified 2D transaction header against an instrumented D3D boundary.
Run: python tests/ac_mono_driver_edge_test.py (g++/clang++ in PATH).
No game/vehicle assets, no graphics device. Not a Windows or headset playtest.
"""
from pathlib import Path
from tempfile import TemporaryDirectory
import shutil, subprocess, os

ROOT=Path(__file__).resolve().parents[1]
game=ROOT/'src/vr/game'
# Verify that permissive policy never removes a physical-state proof.
code=(game/'dino_external_d3d9.hpp').read_text()
for fragment in ('shaderMono=mono&&cpu_.acVisual&&pbrReady_', 'AdmitMonoPart(mesh.glass||digit,', 'const bool digit=IsDashboardReadout(binding);',
                 'if(isolated&&acVisual&&!IsDashboardReadout(binding)) {',
                 'if(shaderMono&&!bodyParts)', 'if(shaderMono&&stage)++result.optionalMaps;',
                 '(!shaderMono&&!meshTransforms.Apply', '(!shaderMono&&!meshRouting.Apply',
                 '(!shaderMono&&FAILED(device->SetTransform', 'stockTransforms.Verify(restorable',
                 'stockRouting.Verify(restorable', 'SUCCEEDED(restore)&&restorable()&&!interleaveDirty&&jointRestore',
                 'stateOk&&rasterCurrent&&SUCCEEDED(hr)', 'result.receipt.submittedMeshes==result.receipt.expectedMeshes'):
    assert fragment in code,fragment
assert code.index('AdmitMonoPart(mesh.glass||digit,') < code.index('const auto applySaved=') and code.index('AdmitMonoPart(mesh.glass||digit,') < code.index('        const bool captured=capture(')
with TemporaryDirectory() as work:
    t=Path(work)
    (t/'game').mkdir();(t/'state').mkdir()
    for n in ('ac_mono_part_policy.hpp','ac_mono_raster.hpp'):
        shutil.copyfile(game/n,t/'game'/n)
    (t/'state/state_block_tracker.hpp').write_text('#pragma once\nnamespace OutRunVR::State::StateBlockTracker {inline bool Recording(){return false;}}\n')
    (t/'game/dino_external_d3d9.hpp').write_text(r"""
#pragma once
#include "ac_mono_part_policy.hpp"
#include <cstdint>
#include <cstring>
#include <cassert>
using UINT=unsigned; using HRESULT=std::int32_t;
constexpr HRESULT S_OK=0,E_FAIL=-1,lost=-2005530520; constexpr int D3DPT_TRIANGLELIST=4;
inline bool SUCCEEDED(HRESULT h){return h>=0;} inline bool FAILED(HRESULT h){return h<0;}
struct D3DMATRIX{}; struct D3DVIEWPORT9{unsigned Width=1280,Height=720;float MinZ=0,MaxZ=1;};
struct IDirect3DSurface9{int refs=0;void Release(){assert(refs>0);--refs;}};
struct IDirect3DDevice9{
 IDirect3DSurface9 color,depth;int calls=0;HRESULT outcome=S_OK;
 HRESULT GetRenderTarget(int,IDirect3DSurface9** p){*p=&color;++color.refs;return S_OK;}
 HRESULT GetDepthStencilSurface(IDirect3DSurface9** p){*p=&depth;++depth.refs;return S_OK;}
 HRESULT GetViewport(D3DVIEWPORT9* p){*p=D3DVIEWPORT9{};return S_OK;}
 HRESULT DrawIndexedPrimitive(int,int,int,unsigned,int,unsigned){++calls;return outcome;}
};
namespace OutRunVR::AcDebug {
inline unsigned logs=0;inline long code=0;
inline void MonoDraw(const char*,const char*,const char*,long h,int,int,unsigned,unsigned,unsigned,unsigned,int,unsigned,const char*,const char*,int,const char*,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned){
 ++logs;code=h;
}}
namespace OutRunVR::DinoSidecar {
struct AcMonoGroups {int model=0;bool failed=false,active=true;
 template<class F> bool Admit(bool owned,bool attached,F draw){return owned&&attached&&draw();}};
// Gauge-candidate shared contract: generated speed AND gear readouts.
enum class DashboardKind{SpeedNeedle, RpmNeedle, GearVisible, SpeedDigitVisible};
struct DashboardBinding{DashboardKind kind;};
inline bool IsDashboardReadout(const DashboardBinding* b) noexcept {
 return b && (b->kind==DashboardKind::GearVisible||b->kind==DashboardKind::SpeedDigitVisible);
}
struct DashboardTelemetry{};struct AcSceneWitness{};enum class FerrariModelSlot{GenericId};
inline bool AcFatalDeviceResult(HRESULT h){return h==lost;}
inline bool MainBackbufferActive(IDirect3DDevice9*d){return bool(d);}
inline int AcMenuVariant(int i){return i;}
struct IsolatedEyeRaster {void* context;bool(*current)(void*)noexcept;bool(*restore)(void*)noexcept;
 using MaterialCheck=bool(*)(void*)noexcept;
 HRESULT(*draw)(void*,UINT,UINT,void*,MaterialCheck)noexcept;bool desktop;};
struct Owner{
 int gen=4,quarantines=0;bool firstMaterial=true,secondMaterial=true,dirty=false,fault=false,replace=false;const DashboardBinding* skippedReadout=nullptr;
 bool CandidateResourceCurrent(IDirect3DDevice9*,FerrariModelSlot,int,unsigned g,unsigned,bool){return gen==int(g);}
 unsigned CandidateResourceGeneration(IDirect3DDevice9*,FerrariModelSlot,int){return gen;}
 void QuarantineUnsafeFrame(IDirect3DDevice9* device,const char* reason){assert(!std::strcmp(reason,(fault||device->outcome==lost)?"GPU_DEVICE_ERROR":dirty?"GPU_STATE_UNVERIFIED":"GPU_PARTIAL_SUBMISSION"));++quarantines;}
 struct R{bool fatalDevice=false;bool isolatedEyeComplete=false;struct {bool stateRestored=false,stateMayBeDirty=false,possiblySubmitted=false;unsigned expectedMeshes=2;} receipt;
 struct {const char* stage="EXACT";unsigned delta=0,foreign=0;bool corrected=false;
 unsigned stockNull=2,returnedNull=2,stockStride=0,observedStride=0,returnedStride=0,lastStride=0;} monoGeometry;
 const char *stage="SUBMIT",*restoreStage="MOCK",*api=nullptr,*restoreBank=nullptr;long apiHr=0;
 int mesh=0,material=0,firstSkipped=-1;unsigned skipped=0,optionalMaps=0;};
 R DrawNativeScene(IDirect3DDevice9*,D3DMATRIX,D3DMATRIX,D3DMATRIX,DashboardTelemetry,int,unsigned,int,int,IsolatedEyeRaster* raster){
  R r;r.fatalDevice=fault;bool ok=true;
  for(int i=0;i<2 && ok;i++){
   if(i&&skippedReadout){assert(AdmitMonoPart(IsDashboardReadout(skippedReadout),true,true,false)==MonoPartAdmission::SkipDecoration);++r.skipped;--r.receipt.expectedMeshes;continue;}
   r.receipt.possiblySubmitted=true; // old code uses this even before a DIP
   ok=SUCCEEDED(raster->draw(raster->context,3,1,i?&secondMaterial:&firstMaterial,
    [](void*p)noexcept{return *static_cast<bool*>(p);}));
  }
  r.receipt.stateRestored=!dirty;r.receipt.stateMayBeDirty=dirty;
  r.isolatedEyeComplete=ok&&!dirty;if(replace)++gen;return r;
 }
};
inline Owner owner;inline Owner& GlobalGpu(){return owner;}
}
""")
    (t/'main.cpp').write_text(r"""
#include "game/ac_mono_raster.hpp"
#include <cstdio>
#include <initializer_list>
using namespace OutRunVR::DinoSidecar;
int main(){
 for(int mask=0;mask<16;mask++){
   bool deco=mask&1,mesh=mask&2,material=mask&4,albedo=mask&8;
   assert(AdmitMonoPart(deco,mesh,material,albedo)==(mesh&&material&&albedo?MonoPartAdmission::Draw:
       deco?MonoPartAdmission::SkipDecoration:MonoPartAdmission::Reject));
 }
 const DashboardBinding gear{DashboardKind::GearVisible},speed{DashboardKind::SpeedDigitVisible},
                         speedNeedle{DashboardKind::SpeedNeedle},rpmNeedle{DashboardKind::RpmNeedle};
 assert(IsDashboardReadout(&gear)&&IsDashboardReadout(&speed));
 assert(!IsDashboardReadout(nullptr)&&!IsDashboardReadout(&speedNeedle)&&!IsDashboardReadout(&rpmNeedle));
 for(const auto* b:{&gear,&speed,&speedNeedle,&rpmNeedle,static_cast<const DashboardBinding*>(nullptr)}) {
   const bool generated=b==&gear||b==&speed;
   assert(AdmitMonoPart(IsDashboardReadout(b),true,true,false)==(generated?
    MonoPartAdmission::SkipDecoration:MonoPartAdmission::Reject));
 }
 for(int test=0;test<10;test++){
   owner=Owner{};IDirect3DDevice9 dev{};
   owner.firstMaterial=test!=1&&test!=3&&test!=8;owner.fault=test==8;
   owner.secondMaterial=test!=2;owner.dirty=test==3||test==6;
   owner.replace=test==6;owner.skippedReadout=test==7?&gear:test==9?&speed:nullptr;
   if(test==4)dev.outcome=lost;
   if(test==5){owner.firstMaterial=false;owner.replace=true;}
   {
    AcMonoRaster tx;tx.device=&dev;tx.generation=4;
    tx.sourceCurrent=[](const AcMonoRaster&)noexcept{return true;};
    assert(tx.Capture());auto ok=tx.Draw();assert(ok==(test==0||test==7||test==9));
    const int exp[]={2,0,1,0,1,0,2,1,0,1};
    assert(dev.calls==exp[test]&&tx.dipCalls==unsigned(exp[test]));
    const bool unsafe=test==2||test==3||test==4||test==8;
    assert(owner.quarantines==int(unsafe));
    assert(tx.partial==(!ok&&dev.calls>0));if(test==4)assert(OutRunVR::AcDebug::code==lost);
   }
   assert(dev.color.refs==0&&dev.depth.refs==0);
 }
 std::puts("PASS: 16 admission combinations + 5 dashboard-readout policy cases + 10 production 2D draw transactions");
}
""")
    cc=os.environ.get('CXX') or shutil.which('g++') or shutil.which('clang++')
    assert cc,'C++17 compiler required'
    exe=t/('trial.exe' if os.name=='nt' else 'trial')
    subprocess.run([cc,'-std=c++17','-Wall','-Wextra',str(t/'main.cpp'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
