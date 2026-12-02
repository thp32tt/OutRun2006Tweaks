"""Focused actual physical c64 hook entry, lower setters and attachment rollback.
The native D3D9 trampoline and normal game pose preparation tail are mocked.
No external asset, physical GPU or HMD is required.
"""
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parent.parent
game=(root/"src/vr/game/outrun_renderer.cpp").read_text()
r7=(root/"src/vr/d3d9/stereo_renderer_r7.inc").read_text()
r32=(root/"src/vr/d3d9/stereo_renderer_r32.cpp").read_text()
def extract(source,start,end):
    a=source.index(start)
    return source[a:source.index(end,a)]
hook=extract(game,"HRESULT __stdcall SetVertexShaderConstantFDest(","const auto projectedLensCallAtUpload").replace("__stdcall ","")
hook+="return SetVertexShaderConstantFHook.stdcall<HRESULT>(device,startRegister,constantData,vector4fCount);\n}\n"
touch=extract(game,"bool UploadTouchesOutRunWvp(","bool TryPrepareOutRunWvp(")
lower=extract(r7,"bool SetWvpOneRegisterAtATime(","// The PBR VS")
restore=extract(r7,"bool RestoreRightPassState(","bool TryBootstrapRightDepthFromRecentClear(")
batch=extract(r32,"bool R32SetWvpBatch(","bool R32GetSavedViewport(")
stub=r'''
#include <cassert>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <utility>
#include "src/vr/d3d9/internal_wvp_write.hpp"
using UINT=unsigned;
using HRESULT=int;
constexpr HRESULT S_OK=0,E_FAIL=-1;
#define SUCCEEDED(x) ((x)>=0)
#define FAILED(x) ((x)<0)
constexpr UINT OutRunWvpRegister=64,OutRunWvpRegisterCount=4;
constexpr UINT R30SupportWvpFirstRegister=64,R30SupportWvpRegisterCount=4;
struct IDirect3DSurface9 {};
struct D3DVIEWPORT9 { unsigned width=800; };
struct IDirect3DDevice9 {
    bool game=true;
    float wvp[16]{};
    unsigned calls=0,failAt=0,nestedAt=0,graphCalls=0,graphNestedAt=0;
    bool identical=false,nestedFail=false;
    IDirect3DSurface9* rt=nullptr;
    IDirect3DSurface9* depth=nullptr;
    D3DVIEWPORT9 vp{};
    HRESULT SetVertexShaderConstantF(UINT reg,const float* data,UINT count);
    void Nested();
    void Graph(){if(++graphCalls==graphNestedAt)Nested();}
    HRESULT SetViewport(const D3DVIEWPORT9* p){vp=*p;Graph();return S_OK;}
    HRESULT SetDepthStencilSurface(IDirect3DSurface9* p){depth=p;Graph();return S_OK;}
};
bool internal=true;
namespace OutRunVRStereo { bool IsInternalStereoPassActive(){return internal;} }
bool IsGameDevice(IDirect3DDevice9* d){return d&&d->game;}
bool verified=true,raw=true;
void InvalidateVerifiedWvp(){verified=false;}
void InvalidateGameWvpWrite(){raw=false;}
struct Partial{bool valid=true;void Reset(){valid=false;}};
Partial LensCentrePartialWvp,HudQueuedPartialWvp,ProjectedLensRawWvp;
std::uint64_t LensCentreUploadGeneration=1;
HRESULT SetVertexShaderConstantFDest(IDirect3DDevice9*,UINT,const float*,UINT);
struct WvpHook {
    template<class T> T stdcall(IDirect3DDevice9* d,UINT reg,const float* data,UINT count){
        auto call=++d->calls;
        if(call!=d->failAt&&data&&reg>=64&&reg<68&&count<=68-reg)
            std::memcpy(d->wvp+4*(reg-64),data,16*count);
        if(call==d->nestedAt){
            d->nestedAt=0;
            if(d->nestedFail)d->failAt=d->calls+1;
            if(d->identical)SetVertexShaderConstantFDest(d,reg,data,count);
            else d->Nested();
        }
        return call==d->failAt?E_FAIL:S_OK;
    }
} SetVertexShaderConstantFHook;
HRESULT IDirect3DDevice9::SetVertexShaderConstantF(UINT reg,const float* data,UINT count){
    return SetVertexShaderConstantFDest(this,reg,data,count);
}
void IDirect3DDevice9::Nested(){const float newer[4]={77,77,77,77};SetVertexShaderConstantF(64,newer,1);}
struct {std::uint64_t generation=1;} ExternalAtomicCandidates;
std::uint64_t R7EyeStateGeneration(){return ExternalAtomicCandidates.generation;}
std::pair<std::uint64_t,std::uint64_t> R7EyeStateFrame(){return {1,1};}
struct RtHook { template<class T> T stdcall(IDirect3DDevice9* d,UINT,IDirect3DSurface9* p){d->rt=p;d->Graph();return S_OK;} } SetRenderTargetHook;
struct DepthHook { explicit operator bool() const{return true;} template<class T> T stdcall(IDirect3DDevice9* d,IDirect3DSurface9* p){return d->SetDepthStencilSurface(p);} } SetDepthStencilSurfaceHook;
bool R30SupportTelemetryEnabled(){return true;}
unsigned R32BatchWvpUploads=0,R32BatchWvpFailures=0;
bool R32FirstBatchWvpLogged=false;
namespace spdlog {void info(const char*){}}
void Reset(){verified=raw=true;LensCentrePartialWvp.valid=HudQueuedPartialWvp.valid=ProjectedLensRawWvp.valid=true;internal=true;}
void Invalidated(){assert(!verified&&!raw&&!LensCentrePartialWvp.valid&&!HudQueuedPartialWvp.valid&&!ProjectedLensRawWvp.valid);}
'''
cases=r'''
int main(){
    namespace W=OutRunVR::InternalWvp;
    float saved[16];for(unsigned i=0;i<16;++i)saved[i]=float(i+1);
    unsigned cases=0;
    // Actual upper batch and lower per-register upload/rollback all traverse
    // the physical renderer hook. A nested identical argument is not exempt.
    for(unsigned route=0;route<3;++route)for(unsigned fault=0;fault<6;++fault){
        Reset();IDirect3DDevice9 d;auto writer=W::Serial(),generation=LensCentreUploadGeneration;
        if(fault==1||fault==2||fault==3){d.nestedAt=1;d.identical=fault==2;d.nestedFail=fault==3;}
        if(fault==4)d.failAt=1;
        if(fault==5)d.nestedAt=route==2?1:4;
        bool ok=route==0?SetWvpOneRegisterAtATime(&d,saved):route==1?
            RestoreWvpOneRegisterAtATime(&d,saved):R32SetWvpBatch(&d,saved);
        assert(ok==(fault==0));
        if(fault==0||fault==4){
            assert(W::Serial()==writer&&LensCentreUploadGeneration==generation&&verified&&raw);
            if(fault==4&&route==1)assert(d.calls==4); // independent rollback
        }else{
            Invalidated();assert(W::Serial()!=writer&&LensCentreUploadGeneration!=generation);
            if(fault!=5)assert(d.calls==2); // stop before any stale next register
            if(fault==1||fault==5)assert(d.wvp[0]==77);
        }
        assert(W::Pending==nullptr);++cases;
    }
    for(unsigned fault=0;fault<5;++fault){
        Reset();IDirect3DDevice9 d;IDirect3DSurface9 rt,depth;
        auto writer=W::Serial();D3DVIEWPORT9 vp{1024};
        if(fault>=1&&fault<=3)d.graphNestedAt=fault;
        if(fault==4)d.Nested(); // retired before the attachment restore even starts
        bool ok=RestoreRightPassState(&d,&rt,&depth,vp,saved,true,1,R7EyeStateFrame(),writer);
        assert(ok==(fault==0));
        assert(d.rt==&rt&&d.depth==&depth&&d.vp.width==1024&&d.graphCalls==3);
        if(fault){Invalidated();assert(d.calls==1&&d.wvp[0]==77);}
        else assert(d.calls==4&&verified&&raw);
        ++cases;
    }
    for(unsigned fault=0;fault<6;++fault){
        Reset();IDirect3DDevice9 d;auto writer=W::Serial();
        if(fault==0)d.game=false;
        if(fault==3)internal=false;
        if(fault==4)d.failAt=1;
        auto hr=SetVertexShaderConstantFDest(&d,fault==1?8u:64u,fault==2?nullptr:saved,fault==5?0u:1u);
        assert(hr==(fault==4?E_FAIL:S_OK)&&d.calls==1);
        if(fault==0||fault==1||fault==5)assert(W::Serial()==writer&&verified&&raw);
        else if(fault==3)assert(W::Serial()!=writer); // normal source tail is outside this test
        else{assert(W::Serial()!=writer);Invalidated();}
        ++cases;
    }
    // Mismatched device/pointer/range cannot consume a private token.
    for(unsigned fault=0;fault<4;++fault){
        Reset();IDirect3DDevice9 d,other;auto writer=W::Serial();
        {
            W::ScopedWrite scope(&d,64,saved,1);
            const float* data=fault==1?saved+4:saved;
            SetVertexShaderConstantFDest(fault==0?&other:&d,fault==2?65u:64u,data,fault==3?2u:1u);
            assert(W::Serial()!=writer);Invalidated();
        }
        assert(W::Pending==nullptr);++cases;
    }
    std::cout<<"ACTUAL_PHYSICAL_INTERNAL_WVP_WRITE_PASS "<<cases<<"\n";
}
'''
with tempfile.TemporaryDirectory(prefix="internal_wvp_") as td:
    cpp=Path(td)/"test.cpp"
    exe=Path(td)/"test"
    cpp.write_text(stub+touch+hook+lower+restore+batch+cases)
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-pedantic","-I",str(root),str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
