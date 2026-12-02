"""Actual R31 verified-world cache builder and retirement paths, mocked D3D9."""
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parent.parent
r31=(root/"src/vr/d3d9/stereo_renderer_r31.cpp").read_text()
def section(start,end):
    a=r31.index(start)
    return r31[a:r31.index(end,a)]
fields=section("std::uint32_t R31BlockedVerifiedGeneration","struct R31FramePerf")
build=section("bool R31ProjectionMatches(","void R31DiscardUnreliableDrawCaches(")+section("template<class Current>\n        bool R31PrepareEyeTailCache(","struct R31OwnedResult")
reset=section("inline void R31ResetFastPathState()","void R31FinalizePerfFrame()")
block=section("void R31BlockCurrentVerifiedGeneration()","void R31ResynchronizeShaderEpoch(")
stub=r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include "src/vr/d3d9/internal_wvp_write.hpp"
struct IDirect3DDevice9 {};
struct D3DMATRIX {float m[4][4];};
struct R31SupportFastWorldConstants {
    float originalConstants[16]{},eyeConstants[2][16]{};
    std::uint32_t poseSequence=0;
};
namespace OutRunVRRenderer {
    struct LatchedStereoFrame {
        std::uint32_t poseSequence=7;
        float eyeOrientation[2][4]{},eyeOffset[2][3]{},eyeFov[2][4]{};
    };
}
constexpr std::uint64_t LiveWvpValidationInterval=16;
'''
support=r'''
namespace W=OutRunVR::InternalWvp;
unsigned fault=0,mode=0,triggered=0,multiplyCalls=0;
bool reliable=false;
std::uint64_t present=9,shaderEpoch=3;
std::uint32_t generation=1,pose=7;
std::uintptr_t shader=100;
float source=1;
bool verified=true;
int R31Window=0;
void R31TelemetryResetFrameWindow(){}
void R31ResetFastPathState() noexcept;
void R31BlockCurrentVerifiedGeneration() noexcept;
void Inject(unsigned at){
    if(fault!=at||triggered++)return;
    switch(mode){
        case 0:W::NoteOriginalWrite();++generation;break;
        case 1:R31ResetFastPathState();break;
        case 2:++shaderEpoch;break;
        case 3:++present;break;
        case 4:++pose;break;
        case 5:verified=false;break;
        case 6:R31BlockCurrentVerifiedGeneration();break;
    }
}
namespace OutRunVRRenderer {
    bool GetLastVerifiedWvpStamp(std::uint32_t& g,std::uint32_t& p,std::uintptr_t& s,std::uint64_t& serial) noexcept {
        if(!verified)return false;
        g=generation;p=pose;s=shader;serial=3;return true;
    }
    bool GetLastVerifiedWvp(float* v,std::uint32_t& g,std::uint32_t& p,std::uintptr_t& s,std::uint64_t& serial){
        if(!GetLastVerifiedWvpStamp(g,p,s,serial))return false;
        for(unsigned i=0;i<16;++i)v[i]=source+float(i);
        return true;
    }
}
namespace OutRunVR::State::StateBlockTracker {bool Reliable(){return reliable;}}
namespace OutRunVR::D3D9 {bool LiveVertexShaderMatches(IDirect3DDevice9*,std::uintptr_t){Inject(1);return true;}}
std::uint64_t R30SupportPresentEpoch(){return present;}
bool R30SupportCurrentShaderEpoch(std::uintptr_t& s,std::uint64_t& epoch){s=shader;epoch=shaderEpoch;return true;}
bool R30SupportTelemetryEnabled(){return true;}
bool R30SupportValidateVerifiedWvp(IDirect3DDevice9*,const float* v,float* live){
    std::memcpy(live,v,16*sizeof(float));Inject(2);return mode!=7;
}
bool R30SupportGetVerifiedProjection(float* out,std::uint32_t& g,std::uint32_t& p){
    for(unsigned i=0;i<16;++i)out[i]=float(i+1);
    g=generation;p=pose;Inject(3);return true;
}
float R30SupportWorldScale(){Inject(4);return 1;}
bool R30SupportMatrixFinite(const D3DMATRIX& m){return std::isfinite(m.m[0][0]);}
bool R30SupportGetInverseProjection(const D3DMATRIX& p,D3DMATRIX& inv){inv=p;Inject(5);return true;}
D3DMATRIX R30SupportMatrixFromQuaternionTranslation(const float*,const float* v,float){D3DMATRIX m{};m.m[0][0]=v[0];return m;}
D3DMATRIX R30SupportInverseRigid(const D3DMATRIX& p){return p;}
D3DMATRIX R30SupportProjectionFromFov(const D3DMATRIX& p,const float*){return p;}
D3DMATRIX R30SupportMultiplyMatrix(const D3DMATRIX& a,const D3DMATRIX& b){
    ++multiplyCalls;D3DMATRIX m=a;m.m[0][0]+=b.m[0][0];
    Inject(6);return m;
}
D3DMATRIX R30SupportTransposeMatrix(const D3DMATRIX& p){return p;}
void Init(){
    fault=mode=triggered=multiplyCalls=0;
    generation=1;pose=7;shaderEpoch=3;present=9;source=1;verified=true;reliable=false;
    R31ResetFastPathState();
}
'''
cases=r'''
int main(){
    IDirect3DDevice9 d;OutRunVRRenderer::LatchedStereoFrame stereo{};
    stereo.eyeOffset[1][0]=0.06f;
    unsigned cases=0;
    for(unsigned path=0;path<3;++path)for(unsigned point=1;point<=6;++point)
    for(unsigned kind=0;kind<7;++kind){
        // Inversion and multiply are deliberately skipped for a cache hit.
        if(path&&point>=5)continue;
        Init();
        R31SupportFastWorldConstants out{};
        if(path){
            assert(R31BuildFastWorldConstants(&d,stereo,out));
            if(path==2){
                source=2;assert(R31BuildFastWorldConstants(&d,stereo,out));
                source=1; // recent hit
            }
        }
        out.originalConstants[0]=999;out.eyeConstants[0][0]=888;out.poseSequence=123;
        const auto old=out;
        fault=point;mode=kind;triggered=0;
        const bool ok=R31BuildFastWorldConstants(&d,stereo,out);
        assert(!ok&&triggered&&out.originalConstants[0]==old.originalConstants[0]&&
            out.eyeConstants[0][0]==old.eyeConstants[0][0]&&out.poseSequence==old.poseSequence);
        if(kind==1||kind==6)assert(!R31WorldCache.valid&&!R31EyeCache.valid);
        if(point==5||point==6)assert(!R31WorldCache.valid);
        ++cases;
    }
    Init();R31SupportFastWorldConstants a{},b{};
    assert(R31BuildFastWorldConstants(&d,stereo,a)&&R31WorldCache.valid&&R31EyeCache.valid);
    const auto n=multiplyCalls;
    assert(R31BuildFastWorldConstants(&d,stereo,b)&&multiplyCalls==n);
    assert(a.eyeConstants[0][0]==b.eyeConstants[0][0]&&a.eyeConstants[0][0]!=a.eyeConstants[1][0]);
    source=2;W::NoteOriginalWrite();++generation;
    assert(R31BuildFastWorldConstants(&d,stereo,b)&&multiplyCalls==n+2);
    source=1;W::NoteOriginalWrite();++generation;
    assert(R31BuildFastWorldConstants(&d,stereo,b)&&multiplyCalls==n+2&&a.eyeConstants[0][0]==b.eyeConstants[0][0]);++cases;
    Init();mode=7;
    assert(!R31BuildFastWorldConstants(&d,stereo,b)&&R31BlockedVerifiedGeneration==generation);
    mode=0;assert(!R31BuildFastWorldConstants(&d,stereo,b));
    ++generation;W::NoteOriginalWrite();
    assert(R31BuildFastWorldConstants(&d,stereo,b));++cases;
    std::cout<<"ACTUAL_R31_WORLD_WVP_OWNERSHIP_PASS "<<cases<<"\n";
}
'''
with tempfile.TemporaryDirectory(prefix="r31_wvp_") as td:
    cpp=Path(td)/"test.cpp";exe=Path(td)/"test"
    cpp.write_text(stub+fields+support+reset+block+build+cases)
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-pedantic","-I",str(root),str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
