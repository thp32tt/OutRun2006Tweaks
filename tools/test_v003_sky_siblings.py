#!/usr/bin/env python3
"""One actual upload, four direct draw admissions. Compile production R26/R7 gates.
RC3 negative control is executable without the candidate's new scope or pair receipt.
D3D and the original producer's input sequence are fixtures, not headset proof.
"""
from test_v003_sky_deferred import stubs, native, body, gate, root, r7
import os, subprocess, tempfile
from pathlib import Path
group = root/'src/vr/game/sky_sibling_batch.hpp'
if group.exists():
    hooks=(root/'src/hooks_graphics.cpp').read_text()
    owner=hooks.split('static void __cdecl RaceSkyDisplayDest',1)[1].split('public:',1)[0]
    pmt=hooks.split('static void __cdecl TraceLensOpaquePmtEntry',1)[1].split('LensAxisOpaquePmtOwner axisPmt',1)[0]
    assert owner.index('ScopedExactProducerSemantic sky(')<owner.index('SkySibling::Scope skyBatch(EffectiveScope()==RenderScope::WorldSky)')<owner.index('RaceSkyDisplayHook.ccall<void>(work)')
    assert pmt.index('ScopedExactProducerSemantic queuedSkyScope(')<pmt.index('SkySibling::Scope skyBatch(')<pmt.index('Module::fn_ptr<LensOpaquePmtEntryFn>(0x4700)(entry)')
    stubs = '#include "vr/game/sky_sibling_batch.hpp"\n'+stubs
    # The actual R7 draw result and restored pair path -- not a copy of its policy.
    p = r7.index('if (draw.lateSkyTicket)' if 'if (draw.lateSkyTicket)' in r7 else 'if (draw.lateSkyTicket &&')
    pair = r7[p:r7.index('#endif',p)]
else:
    pair = ''
    stubs += 'namespace OutRunVR::SkySibling {struct Scope { explicit Scope(bool){} };}\n'
extra = r"""
using namespace OutRunVR::GameSemantic;
using namespace OutRunVRRenderer;
enum class EyeBuildResult {NonWorld,WorldStereo,FatalError};
enum class FlatCause {NoVerifiedRows,ChangedSerial,ChangedShader,BothChanged};
struct State { unsigned lateSkyTicket=0; std::uint64_t lateSkyDraw=0; bool worldStereo=false, fixedFunctionWorld=false; EyeBuildResult NonWorld(FlatCause){return EyeBuildResult::NonWorld;}};
EyeBuildResult admit(State& state){
    auto* device=&::device;(void)device;
    LatchedStereoFrame stereo;
""" + gate + r"""
    if(verifiedConstants[0]!=5)std::abort();
    return EyeBuildResult::WorldStereo;
}
unsigned got=0, fails=0,nativeCalls=0;
void reset(){
    cmd={};effect={};fault=Good;CurrentVertexShaderIdentity=0;VertexShaderSerial=5;FrameStereoPoseSequence=0;
    OutRunVRStereo::draw=80; R28StockDevice=&device;R28StockDepth=1;
    ++R28StockSerial;++LensCentreUploadGeneration;
    LatchedPoseEpoch=7;LatchedPoseSequence=7746;PresentPoseLocked=true;globals=rows=true;
    InvalidateVerifiedWvp(); std::fill(std::begin(R28RawWvp),std::end(R28RawWvp),0.f);
    R28RawWvp[5]=1;
    float patched[16]{5};OutRunVR::HudNativeSource::SourceStamp pre{};
    submit(true,true,&device,pre,patched,R28RawWvp);
    CurrentVertexShaderIdentity=id();VertexShaderSerial=6;R28StockDepth=0;
}
void one(unsigned ordinal, bool expected, int failure=0){
    State draw{};bool rightDrawAttempted=failure!=1,restoreOk=failure!=2;
    bool FrameStereoIncomplete=failure==3,FrameRightDrawFailed=failure==4;
    int rightHr=failure==5?-1:0;
    (void)rightDrawAttempted;(void)restoreOk;(void)FrameStereoIncomplete;(void)FrameRightDrawFailed;(void)rightHr;
    OutRunVRStereo::draw=ordinal; epochReads=0;
    auto render=[&]{
        ++nativeCalls;
        if(CurrentVertexShaderIdentity&&admit(draw)==EyeBuildResult::WorldStereo){
            draw.worldStereo=true;++got;
        }
        auto* device=&::device;(void)device;
""" + pair + r"""
        return 23;
    };
    auto legacy=[&](){return R13RunLegacyDrawWithDrawTimeEffectPolicy(&device,true,render);};
    const int result=R27GuardWorldEffect(&device,render,legacy);
    if(result!=23||draw.worldStereo!=expected||vs.refs||other.refs) {
        if(++fails<9)std::fprintf(stderr,"draw %u: expected rotated=%d, actual=%d, hr=%d\n",ordinal,expected,draw.worldStereo,result);
    }
}
int main(){
    using OutRunVR::SkySibling::Scope;
    for(unsigned frame=0;frame<82;++frame){
        Scope owner(true);reset();
        for(unsigned d=81;d<=84;++d)one(d,true);
        one(85,false); // Never broaden to an unbounded sequence of materials.
    }
    for(unsigned h=0;h<21;++h){
        Scope owner(true);reset();one(81,true,h<=4 ? int(h+1) : 0);
        if(h==5)++LensCentreUploadGeneration;
        if(h==6)++LatchedPoseEpoch;
        if(h==7)++R28StockSerial;
        if(h==8)cmd.queued=true;
        if(h==9)cmd.scope=RenderScope::ScreenHud;
        if(h==10)fault=Recording;
        if(h==11)fault=WrongShader;
        if(h==12)fault=StaleRows;
        if(h==13)fault=ProjectionMismatch;
        if(h==14)++VertexShaderSerial;
        if(h==15)cmd.producer=ProducerToken::LensFlareCentre;
        if(h==16)InvalidateVerifiedWvp();
        if(h==17)rows=false;
        if(h==18)FrameStereoPoseSequence=7000;
        if(h==19){Scope otherOwner(true);one(82,false);}
        else one(h==20?83:82,false);
    }
    {Scope owner(true);reset();one(81,true); // A missed physical draw breaks the continuation.
     fault=WrongShader;one(82,false);fault=Good;one(83,false);}
    {Scope owner(true);reset();one(81,true);one(82,true,2);one(83,false);}
    {reset();one(81,true);one(82,false);} // RC3 baseline only outside proven scope.
    std::printf("one upload / four sibling sky draws: 82 simulated frames; actual calls=%u; rotated=%u; wrong=%u; HMD NOT TESTED\n",nativeCalls,got,fails);
    return fails!=0;
}
"""
if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as t:
        cpp=Path(t)/'sibling.cpp'; exe=cpp.with_suffix('')
        cpp.write_text(stubs+native+body+extra)
        subprocess.run([os.environ.get("CXX","c++"),"-std=c++17","-O2","-Wall","-Wextra","-Werror","-fsanitize=undefined","-fno-sanitize-recover=all","-DOUTRUN_VR_R26_HUD_COMPARE=1","-I",str(root/'src'),str(cpp),"-o",str(exe)],check=True)
        subprocess.run([exe],check=True)
