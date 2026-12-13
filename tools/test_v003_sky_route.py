#!/usr/bin/env python3
"""Replay START mask at the real R28/R27/R13 boundary; device & R9 are fixtures."""
from pathlib import Path
import subprocess, tempfile, os

root = Path(__file__).resolve().parents[1]
d = root / "src/vr/d3d9"
r26 = (d/"stereo_renderer_r26.cpp").read_text()
r13 = (d/"stereo_renderer_r13.cpp").read_text()

def extract(src, key):
    first = src.index(key)
    depth = 0
    for n in range(src.index('{', first), len(src)):
        depth += (src[n] == '{') - (src[n] == '}')
        if not depth:
            return src[first:n+1] + '\n'
    raise ValueError(key)

stubs = r'''
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include "vr/game/field_start_evidence.hpp"
using HRESULT=int;
constexpr int E_NOTIMPL=-8;
#define FAILED(hr) ((hr)<0)
constexpr int OutRunWvpRegister=64, OutRunWvpRegisterCount=4;
constexpr float VerifiedWvpEpsilon=.00001f;
struct D3DMATRIX { float m[16]{}; };
struct IDirect3DVertexShader9 {
    int refs{};
    void Release(){assert(refs>0); --refs;}
} vs, other;
enum Bad { Good, NotGame, Internal, Offscreen, Off, NotSeeded, Aux, Shadow,
    UnknownQuery, Query, BadSemantic, NoVerified, MissingPose, PoseMismatch,
    StaleProjection, ProjectionMismatch, StaleRows, MissingShader, WrongShader,
    DeviceError, MissingHead, MismatchedSerial, Nested, FrameMismatch, MissingProjection,
    StaleProjectionPose, MissingConstants, MissingShaderStamp, Recording, End };
Bad fault=Good;
std::uintptr_t id(){return reinterpret_cast<std::uintptr_t>(&vs);}
std::atomic<std::uintptr_t> CurrentVertexShaderIdentity{id()};
std::atomic<std::uint64_t> VertexShaderSerial{6};
int epochReads=0;
bool bumpOnRead=false;
unsigned bindingReads=0;
std::atomic<bool> OcclusionQueryTrackingUnavailable{false};
std::atomic<unsigned> ActiveOcclusionQueries{0};
bool InternalStereoPass=false,R13ForceMonoShadow=false,R9StereoSeeded=true;
bool trace=false;
unsigned R26InstallState=1,FrameStereoPoseSequence=0;
unsigned R13DrawTimeZeroDisparityDraws=0,R27WorldEffectDraws=0;
bool R13FirstDrawTimeZeroDisparityLogged=true,R27FirstWorldEffectLogged=true;
struct IDirect3DDevice9 {
    int GetVertexShaderConstantF(unsigned start,float* m,unsigned count) {
        assert(start==64 && count==4); m[0]=fault==StaleRows?1:0;
        return fault==MissingConstants?-1:0;
    }
    int GetVertexShader(IDirect3DVertexShader9** p){
        ++bindingReads;
        if(bumpOnRead){bumpOnRead=false;++VertexShaderSerial;}
        *p=(fault==MissingShader||fault==DeviceError)?nullptr:(fault==WrongShader?&other:&vs);
        if(*p) ++(*p)->refs;
        return fault==DeviceError?-1:0;
    }
} device;
namespace OutRunVR {
namespace GplShaderFingerprint {bool TraceEnabled(){return trace;}}
namespace RuntimeEligibility {bool IsReady(unsigned x){return x==1;}}
namespace FieldSky { bool Enabled(){return true;} }
namespace State::StateBlockTracker {bool Recording(){return fault==::Recording;}}
namespace GameSemantic {
enum class RenderScope {WorldSky, ScreenHud, SkyGlow, SceneEffect, None, WorldBillboard, ScreenOverlay2D};
enum class ProducerToken {None, LensFlareCentre};
struct PhysicalDrawCommand {RenderScope scope=RenderScope::WorldSky; ProducerToken producer=ProducerToken::None; bool queued=false;} cmd;
PhysicalDrawCommand CapturePhysicalDrawCommand(){return cmd;}
RenderScope EffectiveScope(){return cmd.scope;}
bool QueueRenderActive(){return cmd.queued;}
ProducerToken CurrentRenderProducerToken(){return cmd.producer;}
}}
namespace spdlog {void info(const char*){}}
namespace OutRunVRRenderer {
struct LatchedStereoFrame{unsigned poseSequence=7746; bool valid=true;};
bool R28PerspectiveWorldSemantic(){return fault!=BadSemantic;}
bool GetLatchedStereoFrame(LatchedStereoFrame& s){s.poseSequence=fault==PoseMismatch?20:7746;return fault!=MissingPose;}
bool GetLastVerifiedWvp(float*,unsigned& g,unsigned& p,std::uintptr_t& s,std::uint64_t& k){
    // Simulate a stamp change between R28's matching-epoch rejection and R26.
    g=8; p=7746; s=id(); k=(fault==MismatchedSerial&&epochReads)?7:6;return fault!=NoVerified;
}
bool GetR28VerifiedProjection(float*,unsigned& g,unsigned& p){
    g=fault==StaleProjection?7:8;p=fault==StaleProjectionPose?20:7746;return fault!=MissingProjection;
}
}
bool IsGameDevice(IDirect3DDevice9*){return fault!=NotGame;}
bool StereoWanted(){return fault!=Off;}
bool TargetIsBackBuffer(){return fault!=Offscreen;}
bool AnyAuxRenderTargetActive(){return fault==Aux;}
bool GetCurrentShaderEpoch(std::uintptr_t& s,std::uint64_t& k){
    s=CurrentVertexShaderIdentity.load(); k=fault==Nested && epochReads>0?7:VertexShaderSerial.load(); ++epochReads;
    return s && fault!=MissingShaderStamp;
}
const D3DMATRIX* GetQuestHeadInverseForPresent(unsigned p){
    static D3DMATRIX m;assert(p==7746);return fault==MissingHead?nullptr:&m;
}
bool ReadProjection(D3DMATRIX& p){p.m[0]=fault==ProjectionMismatch?1:0;return true;}
bool FloatArrayNear(const float* a,const float* b,unsigned n,float eps){
    for(unsigned i=0;i<n;++i) if(!(std::fabs(a[i]-b[i])<=eps))return false;
    return true;
}
enum class R13EffectClass {World,Flat,Unknown};
struct R13EffectSnapshot{R13EffectClass classification=R13EffectClass::Flat;bool zKnown=true,zEnabled=false;} effect;
struct R13EffectOverrideScope{explicit R13EffectOverrideScope(const R13EffectSnapshot&){}};
R13EffectSnapshot R13CaptureDrawTimeEffect(IDirect3DDevice9*){return effect;}
void R46TraceShaderFingerprint(IDirect3DDevice9*,R13EffectSnapshot){}
bool R27ShouldBypassLegacyZeroDisparity(IDirect3DDevice9*,R13EffectSnapshot){return false;}
unsigned R28RebindSemanticReject=0,R28RebindNoVerified=0,R28RebindPoseReject=0;
unsigned R28RebindConstantMismatch=0,R28RebindProjectionMismatch=0,R28ShaderEpochWorldRebinds=0;
bool R28FirstShaderEpochWorldLogged=false;
'''
body = (extract(r13,'bool R13DrawTimeFragileEffectNeedsZeroDisparity(')
        +extract(r13,'template <typename LegacyDraw>\n        HRESULT R13RunLegacyDrawWithDrawTimeEffectPolicy(')
        +extract(r26,'bool R28CanRebindVerifiedWorld(')
        +extract(r26,'template <typename R9Draw>\n        HRESULT R28RunWithVerifiedWorldEpoch(')
        +r26[r26.index('bool R37DepthDisabledFragileOverlay('):r26.index('HRESULT __stdcall DrawPrimitiveDestR27Effect(')])
exercise = r'''
using namespace OutRunVR::GameSemantic;
unsigned live=0,masked=0,calls=0;
int render(){
    ++calls;
    const bool bound=CurrentVertexShaderIdentity.load()!=0;
    (bound?live:masked)++;
    OutRunVR::FieldSky::StartTrace.Draw("STEREO_PAIR",true,bound,false,
        bound?7746:0,true,0,true,0,true,CurrentVertexShaderIdentity.load());
    return 23;
}
void one(bool expectLive) {
    live=masked=calls=epochReads=0;
    int hr=R27GuardWorldEffect(&device,render,[]{
        return R13RunLegacyDrawWithDrawTimeEffectPolicy(&device,true,render);
    });
    assert(hr==23&&calls==1&&vs.refs==0&&other.refs==0);
    assert(CurrentVertexShaderIdentity.load()==id());
    assert(live==unsigned(expectLive)&&masked==unsigned(!expectLive));
}
// Stored upload A/6, current tracker B/7. Only a real bound B can justify
// borrowing A's verified epoch. A second draw or leaked stamp is a failure.
void changed(Bad physical, bool expectRebind, bool nested=false,
             RenderScope scope=RenderScope::WorldSky) {
    const auto b=reinterpret_cast<std::uintptr_t>(&other);
    cmd={};cmd.scope=scope;fault=physical;effect={};bumpOnRead=nested;
    CurrentVertexShaderIdentity=b;VertexShaderSerial=7;
    epochReads=0;bindingReads=0;
    unsigned draws=0, before=R28ShaderEpochWorldRebinds;
    auto observe=[&](){
        ++draws;
        if(expectRebind)assert(CurrentVertexShaderIdentity==id()&&VertexShaderSerial==6);
        else assert(CurrentVertexShaderIdentity==0); // R13 mask, R7 will check actual VS/FVF
        return 23;
    };
    const int hr=R27GuardWorldEffect(&device,observe,[&](){
        return R13RunLegacyDrawWithDrawTimeEffectPolicy(&device,true,observe);
    });
    assert(hr==23&&draws==1&&vs.refs==0&&other.refs==0);
    assert(CurrentVertexShaderIdentity==b&&VertexShaderSerial==(nested?8u:7u));
    assert(R28ShaderEpochWorldRebinds==before+unsigned(expectRebind));
    if(scope==RenderScope::WorldSky)assert(bindingReads>0);
    else assert(bindingReads==0);
}
int main(){
    auto& t=OutRunVR::FieldSky::StartTrace;
    std::string log;
    for(unsigned e=0;e<320;++e){
        const unsigned mode=e<161?13:16;
        t.Source(mode,1,0,0,0,0,0,0);
        effect=(e%4==3)?R13EffectSnapshot{}:R13EffectSnapshot{R13EffectClass::World,true,true};
        for(int n=0;n<4;++n) one(true);
        t.Finish(1000+e,2528+e,mode,22,7746,0,0,true,true,false,false,"fixture",
            [&](const char* buf,size_t len){log.append(buf,len);});
    }
    assert(std::count(log.begin(),log.end(),'\n')==320);
    assert(log.find("rot=0 flat=4")==std::string::npos);
    assert(log.find("rot=4 flat=0")!=std::string::npos);
    effect={};
    trace=true; one(true);
    for(int i=1;i<End;++i){
        fault=Bad(i); InternalStereoPass=fault==Internal;R9StereoSeeded=fault!=NotSeeded;
        R13ForceMonoShadow=fault==Shadow;ActiveOcclusionQueries=fault==Query;
        OcclusionQueryTrackingUnavailable=fault==UnknownQuery;
        FrameStereoPoseSequence=fault==FrameMismatch?7:0;
        one(false);
    }
    fault=Good;trace=false;
    for(auto s:{RenderScope::None,RenderScope::ScreenHud,RenderScope::SkyGlow,
            RenderScope::SceneEffect,RenderScope::WorldBillboard}) {
        cmd.scope=s;one(false);
    }
    cmd={}; cmd.producer=ProducerToken::LensFlareCentre;one(false);
    cmd={}; effect={R13EffectClass::Unknown,false,false}; one(false);
    effect={};R26InstallState=0;one(false);
    // Reconstruct the masked dispatch signature from the real observer,
    // without hashing a machine-specific shader pointer into the test.
    OutRunVR::FieldSky::StartEvidence control{};
    std::string raw;
    for(unsigned e=0;e<8;++e) {
        control.Source(13,1,0,0,0,0,0,0);
        for(int i=0;i<4;++i)
            control.Draw("STEREO_PAIR",true,false,false,0,true,0,true,0,true,0);
        control.Finish(1000+e,e,13,22,7746,0,0,true,true,false,false,"control",
            [&](const char* p,size_t n){raw.append(p,n);});
    }
    assert(raw.find("rot=0 flat=4")!=std::string::npos);
    assert(raw.find("/1fff8534")!=std::string::npos);
    assert(raw.find("pose=7746/0")!=std::string::npos);
    assert(log.find("keep=4 veto=0")!=std::string::npos);
    R26InstallState=1;
    for(bool tracing:{false,true}){
        trace=tracing;
        changed(MissingShader,false);
        changed(WrongShader,true); // B is different from A, but matches the actual draw
        changed(Good,false); // live A does not match B
        changed(DeviceError,false);
        changed(WrongShader,false,true);
        changed(MissingShader,true,false,RenderScope::None); // unrelated path unchanged
    }
    puts("PASS: actual R28 rebind with trace on/off, live binding, reentrancy and non-sky controls");
    puts("PASS: 320-frame 4-draw mask replay, no duplicate native dispatch; binding, WVP, view, pose, hazard and non-sky controls retained (HMD untested)");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    f=Path(tmp)/'test.cpp'
    f.write_text(stubs+body+exercise)
    target=Path(tmp)/'test'
    subprocess.run([os.getenv('CXX','g++'),'-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=undefined',
                    '-DOUTRUN_VR_R26_HUD_COMPARE=1','-I',str(root/'src'),str(f),'-o',str(target)],check=True)
    subprocess.run([target],check=True)
