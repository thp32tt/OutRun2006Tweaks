#!/usr/bin/env python3
"""Native c64 accepted before VS bind: exercise the real recorder, veto, R13 and R7 admission."""
from test_v003_sky_route import stubs, body, root, r7, extract
import tempfile, subprocess, os
from pathlib import Path

base=(root/'src/vr/game/outrun_renderer.cpp').read_text()
overlay=(root/'src/vr/game/outrun_renderer_r23.cpp').read_text()
def cut(text,start,end):
    i=text.index(start);return text[i:text.index(end,i)]
late='R26RememberLateSky' in base
stubs=stubs.replace(extract(stubs,'bool GetLastVerifiedWvp('),'')
stubs=stubs.replace('bool queued=false;', 'bool queued=false; const void* queueNode=nullptr; std::uint64_t queueEpoch=0;')
stubs=stubs.replace('m[0]=fault==StaleRows?1:0;', 'm[0]=fault==StaleRows?7:5;')
stubs=stubs.replace('return s && fault!=MissingShaderStamp;', 'return s && k && fault!=MissingShaderStamp;')
stubs=stubs.replace('bool GetR28VerifiedProjection(', 'extern std::uint32_t LastVerifiedWvpGeneration;bool GetR28VerifiedProjection(').replace('g=fault==StaleProjection?7:8;', 'g=LastVerifiedWvpGeneration;')
stubs=stubs.replace('struct D3DMATRIX { float m[16]{}; };','struct D3DMATRIX { float m[4][4]{}; };').replace('std::isfinite(m.m[0])','std::isfinite(m.m[0][0])').replace('p.m[0]=fault','p.m[0][0]=fault')
if 'bool GetR26LateSky(' in stubs: stubs=stubs.replace(extract(stubs,'bool GetR26LateSky('),'')
native=r"""
namespace OutRunVR::HudNativeSource {
using namespace GameSemantic;
struct SourceStamp {bool queueActive=false; RenderScope scope=RenderScope::WorldSky; ProducerToken producer=ProducerToken::None;
 const void* node=nullptr; std::uint64_t nodeEpoch=0,poseEpoch=7;std::uintptr_t shader=0;std::uint64_t shaderEpoch=5,drawSerial=80;};
}
namespace OutRunVRStereo {
bool GetCurrentShaderEpoch(std::uintptr_t& shader,std::uint64_t& serial) {return ::GetCurrentShaderEpoch(shader,serial);}
}
namespace OutRunVRRenderer {
using namespace OutRunVR::GameSemantic;
float LastVerifiedWvp[16]{},R28RawWvp[16]{};
bool LastVerifiedWvpValid=false,LastGameWvpWriteValid=false,LatchedHeadInverseValid=true;
std::uint32_t LastVerifiedWvpGeneration=0,LastVerifiedWvpPoseSequence=0,LatchedPoseSequence=7746;
std::uintptr_t LastVerifiedShaderIdentity=0;
std::uint64_t LastVerifiedShaderSerial=0, LatchedPoseEpoch=7, LensCentreUploadGeneration=9;
std::atomic<bool> RendererInjectionAllowed{true};
bool PresentPoseLocked=true;
IDirect3DDevice9* R28StockDevice=&device;
std::uint64_t R28StockSerial=123;
unsigned R28StockDepth=1;
bool rows=true,globals=true,RendererGlobalsChecked=true,RendererGlobalsValid=true;
bool R28RawWvpComplete(){return rows;}
bool GetRendererBaseProjection(float* p){p[0]=0;return globals;}
bool ReadRendererMatrices(D3DMATRIX&,D3DMATRIX& p,D3DMATRIX& w,bool){
    p.m[1][1]=w.m[1][1]=1;return globals;
}
constexpr float WvpVerifyAbsoluteEpsilon=.05f;
""" +extract(base,'bool MatrixNear(')+extract(r7,'D3DMATRIX MultiplyMatrix(')
if late:
    native+=cut(base,'struct R26UnboundSkyWrite','#endif')
    native+=extract(overlay,'void R26RememberLateSky(')+extract(overlay,'bool GetR26LateSky(')
native+=extract(base,'void InvalidateVerifiedWvp()\n\t\t{')+extract(base,'void RecordVerifiedWvp(')+extract(base,'bool GetLastVerifiedWvp(')
native+=r"""
void submit(bool prepared,bool nativeSourceCurrent,IDirect3DDevice9* device,
 const OutRunVR::HudNativeSource::SourceStamp& hudBefore,float* patchedData,const float* constantData) {
    (void)device;(void)hudBefore;(void)constantData;
    if(prepared && nativeSourceCurrent) {
       unsigned wvpOffsetRegisters=0;
""" +cut(base,'RecordVerifiedWvp(patchedData + wvpOffsetRegisters * 4);','if (!FirstInjectedLogged)')+r"""
    }
}
}
"""
gate=cut(r7,'float verifiedConstants[16]','if (FAILED(device->GetVertexShaderConstantF(')
exercise=r"""
using namespace OutRunVR::GameSemantic;
using namespace OutRunVRRenderer;
enum class EyeBuildResult {NonWorld,WorldStereo,FatalError};
enum class FlatCause {NoVerifiedRows,ChangedSerial,ChangedShader,BothChanged};
struct State {unsigned lateSkyTicket=0; std::uint64_t lateSkyDraw=0; EyeBuildResult NonWorld(FlatCause){return EyeBuildResult::NonWorld;}};
EyeBuildResult admission(IDirect3DDevice9* device) {
    (void)device;
    State state; LatchedStereoFrame stereo;
""" + gate + r"""
    assert(verifiedConstants[0]==5&&verifiedConstants[15]==0);
    return EyeBuildResult::WorldStereo;
}
int main() {
    unsigned got=0,wanted=0,calls=0,failures=0;
    std::string log;
    auto& trace=OutRunVR::FieldSky::StartTrace;
    for(unsigned i=0;i<320;++i)for(unsigned part=0;part<4;++part) {
        if(!part)trace.Source(13,1,0,0,0,0,0,0);
        unsigned c=i<288 ? 0 : i-288;
        // Only every fourth frame performs an unbound receipt. All negative
        // controls use that same path, modified at one validation boundary.
        const bool delayed=i>=288 || i%4==2;
        const bool expect=c==0 || c==31;
        cmd={};fault=Good;FrameStereoPoseSequence=0;epochReads=0;
        CurrentVertexShaderIdentity=delayed?0:id();VertexShaderSerial=delayed?5:6;
        OutRunVRStereo::draw=80;R28StockDevice=&device;R28StockDepth=1;
        ++R28StockSerial; ++LensCentreUploadGeneration;
        LatchedPoseEpoch=7;LatchedPoseSequence=7746;PresentPoseLocked=true;globals=rows=true;
        InvalidateVerifiedWvp();
        float patched[16]{5};R28RawWvp[5]=1;
        OutRunVR::HudNativeSource::SourceStamp pre{};
        if(c==1)pre.poseEpoch=6;
        if(c==2)pre.scope=RenderScope::ScreenHud;
        if(c==3)pre.shader=id();
        if(c==4)pre.shaderEpoch=3;
        if(c==5)pre.drawSerial=70;
        if(c==6)pre.queueActive=true;
        if(c==7)pre.producer=ProducerToken::LensFlareCentre;
        if(c==8)R28StockDepth=2;
        if(c==9)globals=false;
        submit(c!=10,c!=11,&device,pre,patched,R28RawWvp);
        CurrentVertexShaderIdentity=id();VertexShaderSerial=6;
        OutRunVRStereo::draw=81;R28StockDepth=0;globals=true;
        if(c==12)InvalidateVerifiedWvp();
        if(c==13)++LatchedPoseEpoch;
        if(c==14)++LatchedPoseSequence;
        if(c==15)++R28StockSerial;
        if(c==16)++LensCentreUploadGeneration;
        if(c==17)R28RawWvp[5]=8;
        if(c==18)R28StockDevice=nullptr;
        if(c==19)rows=false;
        if(c==20)VertexShaderSerial=7;
        if(c==21)++OutRunVRStereo::draw;
        if(c==22)cmd.scope=RenderScope::ScreenHud;
        if(c==23)fault=WrongShader;
        if(c==24)fault=StaleRows;
        if(c==25)fault=ProjectionMismatch;
        if(c==26)fault=Recording;
        if(c==27)fault=MissingPose;
        if(c==28)FrameStereoPoseSequence=7722;
        if(c==29)fault=MissingConstants;
        if(c==30)fault=MissingShader;
        auto render=[&](){
            ++calls;
            const bool rotated=CurrentVertexShaderIdentity &&
                admission(&device)==EyeBuildResult::WorldStereo;
            got+=rotated;wanted+=expect;
            if(rotated!=expect && ++failures<6)
                std::fprintf(stderr,"wrong route: frame=%u draw=%u condition=%u expected=%d actual=%d\n",i,part,c,expect,rotated);
            return 23;
        };
        auto legacy=[&](){return R13RunLegacyDrawWithDrawTimeEffectPolicy(&device,true,render);};
        assert(R27GuardWorldEffect(&device,render,legacy)==23 && !vs.refs && !other.refs);
        assert(CurrentVertexShaderIdentity==id()&&(!delayed||!LastVerifiedWvpValid));
        if(delayed && !c) assert(admission(&device)==EyeBuildResult::NonWorld);
        if(part==3)trace.Finish(i,i,13,i+1,7746,0,0,true,true,false,false,"fixture",
            [&](const char* p,size_t n){assert(n<=4096);log.append(p,n);});
    }
    const auto count=[&](const char* word){
        unsigned n=0;for(std::size_t p=0;(p=log.find(word,p))!=std::string::npos;++p)++n; return n;
    };
    if(count("sky_start ")!=320 || count(" late=4/4")!=74 || !count(" late=4/0")) {
        ++failures;std::fprintf(stderr,"unbound claim receipts missing (%u/%u)\n",
            count(" late=4/4"),count(" late=4/0"));
    }
    std::printf("R26 unbound c64 -> physical VS: %u/1280 calls; %u/%u intended stereo, %u mismatches, 30 negative conditions; D3D calls mocked\n",calls,got,wanted,failures);
    return failures || calls!=1280;
}
"""
if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as t:
        out=Path(t)/'deferred';src=out.with_suffix('.cpp')
        src.write_text(stubs+native+body+exercise)
        subprocess.run([os.getenv('CXX','g++'),'-std=c++17','-O2','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all','-DOUTRUN_VR_R26_HUD_COMPARE=1','-I',str(root/'src'),str(src),'-o',str(out)],check=True)
        subprocess.run([out],check=True)
