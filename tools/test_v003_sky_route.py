#!/usr/bin/env python3
"""Replay START mask at the real R28/R27/R13 boundary; device & R9 are fixtures."""
from pathlib import Path
import subprocess, tempfile, os, sys

root = Path(__file__).resolve().parents[1]
d = root / "src/vr/d3d9"
r26 = (d/"stereo_renderer_r26.cpp").read_text()
r13 = (d/"stereo_renderer_r13.cpp").read_text()
r7 = (d/"stereo_renderer_r7.inc").read_text()
r9 = (d/"stereo_renderer.cpp").read_text()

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
#if __has_include("vr/game/sky_sibling_batch.hpp")
#include "vr/game/sky_sibling_batch.hpp"
#endif
namespace OutRunVRStereo {inline std::uint64_t draw=80; inline std::uint64_t GetTopLevelDrawSerial(){return draw;}}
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
bool GetR26LateSky(IDirect3DDevice9*,std::uint64_t,float*,float*,std::uint32_t&,std::uint32_t&){return false;}
unsigned InspectR26SkySource(IDirect3DDevice9*,std::uintptr_t,std::uint64_t){return 0;}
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
#include <cstring>
#define __stdcall
#define SUCCEEDED(hr) ((hr)>=0)
struct D3DPRESENT_PARAMETERS{} params;
constexpr int D3D_OK=0,D3DERR_INVALIDCALL=-21;
bool compat=true,owner=true;
int resetHr=0,resetCalls=0,legacyCalls=0;
struct ResetHook{
    template<class T>T stdcall(IDirect3DDevice9*,D3DPRESENT_PARAMETERS*){++legacyCalls;return 3;}
} R13ResetR9Hook;
namespace OutRunVRD3D9ExUpgradeR13{
bool IsCompatDevice(IDirect3DDevice9*){return compat;}
void DisarmLegacyResetHook(){}
bool ResetCompatDevice(IDirect3DDevice9*,D3DPRESENT_PARAMETERS*,int& hr){
    ++resetCalls;hr=resetHr;return owner;
}
}
namespace OutRunVR{
enum { StereoDisabled=0, StereoFailureNone=0 };
namespace GameSemantic {void EndSpriteQueueFrame(bool){}}
}
namespace spdlog {void error(const char*){}}
std::atomic<bool> R13OverlayReady{true};
bool R13DirectCopyPathRejected,R9MonoSeeded,R9MonoBackupGap,R9ExpectMainDepthAfterReset;
bool R9MonoElisionArmed,LastStereoWanted,RightStencilSynchronized,FramePoseMismatchLogged;
bool FirstMainDepthReuseLogged,FirstMainClearLogged,FirstDepthBootstrapLogged,FrameStereoIncomplete;
bool FrameHadDuplicatedDraw,FrameHadWorldStereo,FrameRightDrawFailed,TrackedDepthStencil;
unsigned R9MonoElisionFailureStreak,LastMainDepthClearFlags,LastMainDepthClearStencil;
int R13DirectCopyRejectHr,FrameFailureReason,AuxRenderTargetActive,LastMainDepthClearDesc;
int FrameStereoMetadata;
float LastMainDepthClearZ;
std::uint64_t PresentEpoch=1,LastMainDepthClearEpoch,LastBeginSceneCountAtPresent,R9FirstFailureEpoch;
void R9ReleaseMonoResources(){}
void R9ReleaseDepthIdentity(){}
void R13ReleaseAckState(){}
void ReleaseStereoResources(){}
void PublishStereoState(int,bool,int,int){}
void PublishRenderFrame(int,int,int,int,int,void*){}
void EnsureStereoResources(IDirect3DDevice9*){}
void R9CaptureMainDepth(bool,const char*){}
bool MatrixFinite(const D3DMATRIX& m){return std::isfinite(m.m[0]);}
unsigned sourcePose=7746,nativeReads=0,headReads=0;
float marker=1;
bool haveNative=true;
namespace OutRunVRRenderer {
void NotifyGameReset(){}
int GetBeginSceneCallCount(){return 9;}
bool GetQuestNativeEyeInversePair(float (&m)[2][16],unsigned& pose){
    ++nativeReads;pose=sourcePose;m[0][0]=marker;m[1][0]=-marker;return haveNative;
}
bool GetLatchedHeadInverse(float* m,unsigned& pose){
    ++headReads;pose=sourcePose;m[0]=marker;return fault!=MissingHead;
}
}
'''+(
    r7[r7.index('using QuestNativeEyePairMatrices ='):r7.index('bool FirstFixedFunctionWorldLogged')]
    +extract(r7,'const QuestNativeEyePairMatrices* GetQuestNativeEyePairForPresent(')
    +extract(r7,'const D3DMATRIX* GetQuestHeadInverseForPresent(')
    +extract(r13,'void R13ResetCommonPre(')
    +extract(r13,'HRESULT __stdcall ResetDestR13(')
    +'void finish_present(){\n'
    +r9[r9.index('FrameHadDuplicatedDraw = false;'):r9.index('if (++PresentEpoch == 0) PresentEpoch = 1;')
        +len('if (++PresentEpoch == 0) PresentEpoch = 1;')]
    +'\n}\n'
)+r'''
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
body = (extract(r7,'struct R7LateSkyClaim')+';\n'
        +extract(r13,'bool R13DrawTimeFragileEffectNeedsZeroDisparity(')
        +extract(r13,'template <typename LegacyDraw>\n        HRESULT R13RunLegacyDrawWithDrawTimeEffectPolicy(')
        +extract(r26,'bool R28CanRebindVerifiedWorld(')
        +extract(r26,'template <typename R9Draw>\n        HRESULT R28RunWithVerifiedWorldEpoch(')
        +r26[r26.index('bool R37DepthDisabledFragileOverlay('):r26.index('HRESULT __stdcall DrawPrimitiveDestR27Effect(')])
# The R26+HUD TU omits R31's state-block consumer. As in D3D9, the
# setter records into a block without changing the device's current VS.
r22=(d/"stereo_renderer_r22.cpp").read_text()
state_blocks = r'''
std::atomic<bool> StereoBaseCallbacksArmed{true};
unsigned R22InstallState=1, R22ShadowState=0, armedBlocks=0;
struct IDirect3DStateBlock9{IDirect3DVertexShader9* saved=nullptr;} block;
bool recording=false,failEnd=false;
struct NativeBlock {
    template<class T>T stdcall(IDirect3DDevice9*){assert(!recording);recording=true;return 0;}
    template<class T>T stdcall(IDirect3DDevice9*,IDirect3DVertexShader9* v){
        assert(recording);block.saved=v;return 0;
    }
    template<class T>T stdcall(IDirect3DDevice9*,IDirect3DStateBlock9** b){
        assert(recording);if(failEnd)return -5;
        recording=false;*b=&block;return 0;
    }
} R22BeginStateBlockHook,SetVertexShaderHook,R22EndStateBlockHook;
namespace OutRunVR::State::StateBlockTracker {bool LifecycleHooksReady(){return true;}}
namespace OutRunVR::State::StateBlockEvents {
void NotifyBegin(IDirect3DDevice9*){}
void NotifyEnd(IDirect3DDevice9*,int){}
}
void InvalidateTrackedRenderStates(){}
void R22EnsureStateBlockApplyHook(IDirect3DStateBlock9* b){assert(b==&block);++armedBlocks;}
''' + (extract(r7,'HRESULT __stdcall SetVertexShaderDest(')
    +extract(r22,'void R22ResynchronizeShaderEpoch(')
    +extract(r22,'HRESULT __stdcall BeginStateBlockDestR22(')
    +extract(r22,'HRESULT __stdcall EndStateBlockDestR22('))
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

// Exercise the compat owner, not the older Reset chain. Real R9 Present
// cleanup advances the epoch for each simulated passive recovery frame.
// Host freshness, post-reset baseline verification and Direct3D are fixtures.
unsigned checks=0,failures=0;
void check(bool ok,const char* label){
    ++checks;
    if(!ok){++failures;std::printf("FAIL: %s\n",label);}
}
void before_reset(unsigned epoch,unsigned pose,bool oldValid){
    PresentEpoch=epoch;
    QuestNativePairLatch={};
    marker=1;sourcePose=pose;haveNative=oldValid;fault=oldValid?Good:MissingHead;
    assert(bool(GetQuestNativeEyePairForPresent(pose))==oldValid);
    assert(bool(GetQuestHeadInverseForPresent(pose))==oldValid);
    fault=Good;haveNative=true;
    finish_present();finish_present(); // No eye reads during a subsequent menu interval.
    R9MonoElisionArmed=true;R9MonoElisionFailureStreak=2;
    FrameHadWorldStereo=FrameHadDuplicatedDraw=FrameRightDrawFailed=true;
    FrameStereoPoseSequence=pose;
    marker=2;sourcePose=7746;
    headReads=nativeReads=0;legacyCalls=resetCalls=0;
}
void recover(unsigned epoch,unsigned pose,bool valid,unsigned passive){
    before_reset(epoch,pose,valid);
    assert(ResetDestR13(&device,&params)==0 && resetCalls==1 && !legacyCalls);
    assert(PresentEpoch==1&&!R9StereoSeeded);
    for(unsigned n=0;n<passive;++n) finish_present();
    CurrentVertexShaderIdentity=id();VertexShaderSerial=6;R9StereoSeeded=true;
    const auto veto=R26SkyMaskVeto(&device,effect);
    calls=live=masked=0;
    const int hr=R27GuardWorldEffect(&device,render,[]{
        return R13RunLegacyDrawWithDrawTimeEffectPolicy(&device,true,render);
    });
    check(hr==23&&calls==1&&live==1&&!masked&&vs.refs==0,"one unmasked sky dispatch");
    const auto* h=GetQuestHeadInverseForPresent(sourcePose);
    const auto* pair=GetQuestNativeEyePairForPresent(sourcePose);
    std::printf("ResetEx old=%u/%u valid=%d resume=%llu veto=%u head=%g left=%g right=%g\n",
        epoch,pose,int(valid),static_cast<unsigned long long>(PresentEpoch),veto,
        h?h->m[0]:0.,pair?(*pair)[0][0]:0.,pair?(*pair)[1][0]:0.);
    check(veto==0 && h && h->m[0]==2 && headReads==1,"fresh sky head");
    check(pair && (*pair)[0][0]==2 && (*pair)[1][0]==-2 && nativeReads==1,"fresh eye pair");
    // No second resolution or pose switch within the same new Present.
    check(!GetQuestHeadInverseForPresent(8001)&&!GetQuestNativeEyePairForPresent(8001)
        && headReads<=1&&nativeReads<=1,"same-Present pose mismatch rejected");
}
int reset_checks(){
    for(int mode=0;mode<3;++mode){
        before_reset(2,11,true);
        fault=mode==0?NotGame:Good;compat=mode!=1;R13OverlayReady=mode!=2;
        check(ResetDestR13(&device,&params)==3 && legacyCalls==1 && !resetCalls &&
              FrameStereoPoseSequence==11 && QuestNativePairLatch.resolved &&
              R9MonoElisionArmed,"other reset chain stays with its owner");
        fault=Good;compat=true;R13OverlayReady=true;
    }
    for(int mode=0;mode<3;++mode){
        before_reset(2,11,true);
        owner=mode!=2;resetHr=mode==1?-6:0;
        check(ResetDestR13(&device,&params)==(owner?resetHr:D3DERR_INVALIDCALL) &&
            resetCalls==1 && !legacyCalls,"preserve HRESULT and single owner");
        check(!FrameHadDuplicatedDraw&&!FrameHadWorldStereo&&!FrameRightDrawFailed &&
            !FrameStereoPoseSequence,"unfinished pre-reset frame retired");
        check(!R9MonoElisionArmed&&!R9MonoElisionFailureStreak,"bootstrap mono backup restored");
        if(mode){
            owner=true;resetHr=0;
            check(ResetDestR13(&device,&params)==0 && resetCalls==2 && !legacyCalls,
                "recovery retry keeps one owner per attempt");
        }
    }
    recover(2,11,true,1);      // Old pose differs from fresh WVP.
    recover(3,7746,true,2);    // Same sequence, different matrix generation.
    recover(2,7746,false,1);   // Old failed lookup cannot poison a fresh pose.
    recover(751,11,true,1);    // Noncolliding epoch control.
    recover(2,11,true,2);      // Different number of passive Presents.
    before_reset(2,7746,true);
    assert(ResetDestR13(&device,&params)==0);
    finish_present();R9StereoSeeded=true;
    CurrentVertexShaderIdentity=id();VertexShaderSerial=6;
    fault=MissingHead;haveNative=false;
    const auto lostVeto=R26SkyMaskVeto(&device,effect);
    const auto* lostPair=GetQuestNativeEyePairForPresent(7746);
    check(lostVeto==256&&!lostPair,"old success cannot hide current tracking loss");
    fault=Good;haveNative=true;
    check(!GetQuestHeadInverseForPresent(7746)&&!GetQuestNativeEyePairForPresent(7746)
        && headReads==1&&nativeReads==1,"new failure stays atomic within this Present");
    const auto oldHead=headReads,oldNative=nativeReads;
    finish_present();
    check(GetQuestHeadInverseForPresent(7746)&&GetQuestNativeEyePairForPresent(7746)
        && headReads==oldHead+1&&nativeReads==oldNative+1,"next Present may recover");
    std::printf("ResetEx sky: %u checks, %u failed; hardware not exercised\n",checks,failures);
    return failures?1:0;
}
void sky_after_recording(){
    for(auto* recorded:{static_cast<IDirect3DVertexShader9*>(nullptr),&other,&vs}){
        for(bool rejectFirst:{false,true}){
            fault=Good;cmd={};effect={};CurrentVertexShaderIdentity=id();VertexShaderSerial=6;
            IDirect3DStateBlock9* b=nullptr;
            const auto armed=armedBlocks,reads=bindingReads;
            assert(BeginStateBlockDestR22(&device)==0);
            assert(SetVertexShaderDest(&device,recorded)==0);
            if(rejectFirst){
                failEnd=true;
                assert(EndStateBlockDestR22(&device,&b)==-5);
                assert(!b&&recording&&armedBlocks==armed&&bindingReads==reads);
                failEnd=false;
            }
            assert(EndStateBlockDestR22(&device,&b)==0);
            assert(b==&block&&block.saved==recorded&&!recording&&armedBlocks==armed+1);
            check(CurrentVertexShaderIdentity==id(),"recorded VS leaked before Apply");
            check(bindingReads<=reads+1&&!vs.refs&&!other.refs,"bounded live VS read and release");
            live=masked=calls=epochReads=0;
            const int hr=R27GuardWorldEffect(&device,render,[]{
                return R13RunLegacyDrawWithDrawTimeEffectPolicy(&device,true,render);
            });
            check(hr==23&&calls==1&&live==1&&!masked,"same sky before and after recording");
        }
    }
    VertexShaderSerial=6;
}
int main(){
    sky_after_recording();
    std::printf("R22 recorded sky: %u checks, %u failed\n",checks,failures);
    const bool recordingFailed=failures!=0;
    checks=failures=0;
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
        ++PresentEpoch; // Each independently injected head-pose fault begins a new frame.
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
    fault=Good;cmd={};effect={};trace=bumpOnRead=false;
    return reset_checks() || recordingFailed;
}
'''
if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp:
        f=Path(tmp)/'test.cpp'
        f.write_text(stubs+body+state_blocks+exercise)
        target=Path(tmp)/'test'
        subprocess.run([os.getenv('CXX','g++'),'-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=undefined',
                        '-DOUTRUN_VR_R26_HUD_COMPARE=1','-I',str(root/'src'),str(f),'-o',str(target)],check=True)
        subprocess.run([target],check=True)
    # The field serializer equivalence probe uses a Linux mock of Win32 I/O.
    if sys.platform == "linux":
        subprocess.run([sys.executable, str(root/"tools/test_v003_sky_nonworld.py")], check=True)
        subprocess.run([sys.executable, str(root/"tools/test_v003_sky_wvp.py")], check=True)
        subprocess.run([sys.executable, str(root/"tools/test_v003_sky_deferred.py")], check=True)
        subprocess.run([sys.executable, str(root/"tools/test_r26_sky_epoch_guards.py")], check=True)
        subprocess.run([sys.executable, str(root/"tools/test_v003_sky_siblings.py")], check=True)
        subprocess.run([sys.executable, str(root/"tools/test_v003_sky_gate_diagnostics.py")], check=True)
        subprocess.run([sys.executable, str(root/"tools/test_v003_sky_immediate_owner.py")], check=True)
