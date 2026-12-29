"""Compile the two actual AC-only permission expressions; verify no broad VR repair."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,subprocess
root=Path(__file__).resolve().parents[1]
gpu=(root/'src/vr/game/dino_external_d3d9.hpp').read_text()
r7=(root/'src/vr/d3d9/stereo_renderer_r7.inc').read_text()
def expr(code,start):
 a=code.index(start);return code[a:code.index(';',a)+1]
gate=expr(gpu,'offerStereoNullStride=!mono')
tag=expr(r7,'const bool managedAcOrdered=split')
assert gpu.index('const HRESULT restore=applySaved();')<gpu.index(gate)<gpu.index('const bool jointRestore=restoreWholeStockState()')
assert 'result.monoGeometry,&verifiedGeometry,privateNullStrideOnly' in gpu
assert 'VerifyExternalGeometry(verifiedGeometry,restorable' in gpu
assert 'stateOk&&rasterCurrent&&SUCCEEDED(hr)' in gpu
assert '},false,managedAcOrdered?eye:2u};' in r7
assert 'StageWholeIsolatedVehicle(current' in r7
src=r'''
#include <cstdio>
#include <cassert>
bool SUCCEEDED(int x){return x>=0;}
enum class IsolatedMeshPass{All,OpaqueOnly,GlassOnly};
enum class SidecarRole{Vehicle,DashboardOverlay};
struct AcSceneWitness {enum class Phase{Closed,Start,Race,Goal};Phase phase=Phase::Closed;unsigned player=0,camera=0;};
int main(){
 unsigned long success=0;
 for(unsigned missing=0;missing<(1u<<20);++missing){
    auto good=[&](unsigned bit){return !(missing&(1u<<bit));};
    const bool mono=!good(0);
    struct Raster{unsigned privateAcEye;};Raster p{good(1)?0u:2u};auto* isolated=&p;
    const bool kn5Body_=good(2);
    struct Cpu{bool acVisual;}cpu_{good(3)};
    const bool pbrReady_=good(4);
    const auto role_=good(5)?SidecarRole::Vehicle:SidecarRole::DashboardOverlay;
    const unsigned expectedPose=good(6)?42u:0u;
    const auto phase=good(7)?(missing&1?IsolatedMeshPass::GlassOnly:IsolatedMeshPass::OpaqueOnly):IsolatedMeshPass::All;
    const bool between=!good(8),glassRun=!good(9);
    struct Witness{bool vertex;Witness Identity()const{return *this;}}stockGeometry{!good(10)};
    const int restore=good(11)?0:-1,hr=good(12)?0:-1;
    struct Result {bool api,fatalDevice;struct Receipt{unsigned expectedMeshes,attemptedMeshes,submittedMeshes;}receipt;};
    Result result{!good(13),!good(14),{good(17)?354u:0u,good(18)?354u:353u,good(18)?354u:352u}};
    const bool interleaveDirty=!good(15),interleaveFailed=!good(16);
    auto current=[&]{return good(19);};
    auto verifyStockWvp=[&]{return good(19);};
    bool offerStereoNullStride=false;
    GATE
    assert(offerStereoNullStride==(missing==0));success+=offerStereoNullStride;
    if(missing==0){
       p.privateAcEye=1;
       {const auto phase=IsolatedMeshPass::GlassOnly;
        GATE
        assert(offerStereoNullStride);}
       result.receipt.submittedMeshes=353u;GATE
       assert(!offerStereoNullStride);
    }
 }
 unsigned tags=0;
 for(unsigned bad=0;bad<128;++bad){
   const bool split=!(bad&1);
   struct Input{bool includeDashboard;int acCamera;AcSceneWitness acScene;unsigned player;}input;
   input.includeDashboard=bool(bad&2);input.acCamera=(bad&4)?-1:(bad&8)?3:1;
   input.acScene={bad&16?AcSceneWitness::Phase::Closed:AcSceneWitness::Phase::Race,(bad&32)?2u:1u,(bad&64)?0u:3u};input.player=1u;
   TAG
   assert(managedAcOrdered==(bad==0));tags+=managedAcOrdered;
 }
 std::printf("1048576 stereo phase admission combinations, %lu admitted; 128 R7 tags, %u admitted\n",success,tags);
}
'''.replace('GATE',gate).replace('TAG',tag)
with TemporaryDirectory() as d:
 p=Path(d)/'gate.cpp';e=Path(d)/'gate';p.write_text(src)
 subprocess.run([os.environ.get('CXX','g++'),'-std=c++17','-O1','-Wall','-Wextra','-Werror','-pedantic',str(p),'-o',str(e)],check=True)
 subprocess.run([str(e)],check=True)
