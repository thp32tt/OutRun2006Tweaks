#!/usr/bin/env python3
"""Compile real R26 veto + same-frame evidence, including narrow-buffer fallback."""
import os, subprocess, tempfile
from pathlib import Path
from test_v003_sky_route import stubs, body, r7, extract, root

game=(root/'src/vr/game/outrun_renderer_r23.cpp').read_text()
renderer=(root/'src/vr/game/outrun_renderer.cpp').read_text()
stubs=stubs.replace('bool Enabled(){return true;}','bool on=true; bool Enabled(){return on;}')
stubs=stubs.replace('unsigned InspectR26SkySource(IDirect3DDevice9*,std::uintptr_t,std::uint64_t){return 0;}','')
stubs=stubs.replace('s=id(); k=(fault==MismatchedSerial&&epochReads)?7:6;', 's=uploadShader;k=uploadSerial;')
stubs=stubs.replace('bool R28PerspectiveWorldSemantic()', 'std::uintptr_t uploadShader=id();unsigned uploadSerial=6;bool R28PerspectiveWorldSemantic()')
stubs=stubs.replace('bool queued=false;', 'bool queued=false; const void* queueNode=nullptr; std::uint64_t queueEpoch=0;')
stubs=stubs.replace('struct D3DMATRIX { float m[16]{}; };','struct D3DMATRIX { float m[4][4]{}; };').replace('std::isfinite(m.m[0])','std::isfinite(m.m[0][0])').replace('p.m[0]=fault','p.m[0][0]=fault')
stub_source=r'''
namespace OutRunVRRenderer {
using namespace OutRunVR::GameSemantic;
bool RendererGlobalsChecked=true,RendererGlobalsValid=true;
bool LastGameWvpWriteValid=true,LastVerifiedWvpValid=false,LatchedHeadInverseValid=true;
std::atomic<bool> RendererInjectionAllowed{true};
std::uint64_t LatchedPoseEpoch=1,LastGameWvpPoseEpoch=1,LastGameWvpWriteSerial=100;
std::uint64_t LastGameWvpShaderSerial=6,LastGameWvpQueueNodeEpoch=0;
IDirect3DDevice9* R28StockDevice=&device;
unsigned R28StockDepth=0,LatchedPoseSequence=7746;
std::uintptr_t LastGameWvpShaderIdentity=id();
RenderScope LastGameWvpSemanticScope=RenderScope::WorldSky;
ProducerToken LastGameWvpProducerToken=ProducerToken::None;
const void* LastGameWvpQueueNode=nullptr;
float LastGameWvpWrite[16]{},LastRawGameWvpWrite[16]{},R28RawWvp[16]{};
unsigned matrixReads=0;
bool R28RawWvpComplete(){return true;}
bool ReadRendererMatrices(D3DMATRIX&,D3DMATRIX& p,D3DMATRIX& w,bool){
    ++matrixReads;p.m[0][0]=w.m[0][0]=1;return true;
}
constexpr float WvpVerifyAbsoluteEpsilon=.05f;
'''+extract(renderer,'bool MatrixNear(')+extract(r7,'D3DMATRIX MultiplyMatrix(')
if 'unsigned InspectR26SkySource(' in game:
    stub_source+=extract(game,'unsigned InspectR26SkySource(')
stub_source+='}\n'
main=r'''
int main(){
    using namespace OutRunVRRenderer;
    using namespace OutRunVR::FieldSky;
    unsigned calls=0,failed=0;
    {
        // At 20 bytes only the legacy tag can fit; its location and CRLF survive.
        FlatProbe::Notes n{};
        char tiny[20]="a\r\n";size_t used=3;
        n.Queue(used,0x12121212u,1);
        n.Attach(tiny,used);
        assert(used==15&&std::string(tiny)=="a nw=12121212\r\n");
        char ample[128]="a\r\nb\r\nc\r\n";used=9;
        n.Queue(3,0x12121212u,1);n.Queue(9,0x11111111u);
        n.Attach(ample,used);
        assert(used==45&&std::string(ample)=="a wp=00000001 nw=12121212\r\nb\r\nc nw=11111111\r\n");
    }
    auto masked=[&](){++calls;assert(!CurrentVertexShaderIdentity.load());return 23;};
    auto legacy=[&](){return R13RunLegacyDrawWithDrawTimeEffectPolicy(&device,true,masked);};
    R28RawWvp[0]=LastGameWvpWrite[0]=LastRawGameWvpWrite[0]=1.f;
    // Original 0x10 bundles absent WVP, shader-only, serial-only and joint mismatch.
    std::string text;
    for(unsigned i=0;i<8;++i){
        fault=i<4 ? NoVerified:Good;
        uploadShader=(i==4||i==6)?id()+1:id();
        uploadSerial=(i==5||i>=6)?7:6;
        LastGameWvpWriteValid=i!=1;
        LastGameWvpPoseEpoch=i==2?2:1;
        LastGameWvpWrite[0]=i==3?3.f:1.f;
        on=i!=7;
        StartTrace.Source(13,1,0,0,0,0,0,0);
        for(int n=0;n<4;++n) {
            // R28 normally rejects a different epoch for one of its other gates:
            // force an actual projection mismatch rather than stubbing this exit.
            if(i>=4)fault=StaleProjection;
            const unsigned veto=R26SkyMaskVeto(&device,effect);
            assert(veto==16u);
            auto hr=R27GuardWorldEffect(&device,[]{return 99;},legacy);
            assert(hr==23&&vs.refs==0&&CurrentVertexShaderIdentity==id());
            StartTrace.Draw("STEREO_PAIR",true,false,false,0,true,0,true,0,true,0,2);
        }
        StartTrace.Finish(i,i,13,5,7746,0,0,true,true,false,false,"fixture",
            [&](const char* p,size_t size){text.append(p,size);});
    }
    auto pos=std::size_t{0};
    for(unsigned i=0;i<8;++i) {
        const auto start=text.find(" sky_start epoch=",pos);assert(start!=std::string::npos);
        const auto lineBegin=text.rfind('\n',start);
        const auto end=text.find('\n',start);assert(end!=std::string::npos);
        const auto begin=lineBegin==std::string::npos?0:lineBegin+1;
        const auto row=text.substr(begin,end-begin);pos=end+1;
        unsigned word=0;
        const auto wp=row.find(" wp=");
        assert(row.find(" nw=02020202")!=std::string::npos);
        if(i==7){assert(wp==std::string::npos);continue;}
        if(wp==std::string::npos||std::sscanf(row.c_str()+wp," wp=%8x",&word)!=1) {++failed;continue;}
        const unsigned reason[]={1,1,1,1,2,4,6};
        if((word&15)!=reason[i])++failed;
        if(bool(word&16)!=(i!=1))++failed;
        if(bool(word&32)!=(i!=1&&i!=2))++failed;
        if(bool(word&512)!=(i!=1&&i!=3))++failed;
        if(!(word&4096))++failed;
        if(row.find(" veto=10 ")==std::string::npos)++failed;
    }
    std::printf("R26 first 0x10: %u missing/wrong checks, %u calls, %u basis reads. No HMD.\n",
        failed,calls,matrixReads);
    return !(calls==32&&matrixReads==7&&!failed);
}'''
with tempfile.TemporaryDirectory() as tmp:
    f=Path(tmp)/'sky.cpp'
    f.write_text(stubs+stub_source+body+main)
    out=Path(tmp)/'sky'
    subprocess.run([os.getenv('CXX','g++'),'-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=undefined','-DOUTRUN_VR_R26_HUD_COMPARE=1','-I',str(root/'src'),str(f),'-o',str(out)],check=True)
    subprocess.run([out],check=True)
