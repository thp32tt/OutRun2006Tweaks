#!/usr/bin/env python3
"""Exercise the shipping primary shared-eye open/descriptor/commit against a fake D3D device.
Only COM, the later hold-copy stage and unrelated display fields are stubbed. No GPU/HMD claim.
"""
import os, subprocess, tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
base = (root / 'vrhost/src/main.cpp').read_text()
host = (root / 'vrhost/src/main_r23.cpp').read_text()
safe = (root / 'vrhost/src/runtime/d3d9ex_direct_passthrough.hpp').read_text()

def between(s,a,b):
    i=s.index(a)
    return s[i:s.index(b,i)]

code = r"""
#include "src/vr/ipc/protocol.hpp"
#include <array>
#include <cstdint>
#include <iostream>
#include <utility>
using namespace OutRunVR;
using Frame=SharedRenderFrameState;
using HANDLE=void*;using HRESULT=int;
#define __uuidof(t) 0
bool FAILED(HRESULT v){return v<0;}
enum DXGI_FORMAT {DXGI_FORMAT_UNKNOWN,DXGI_FORMAT_B8G8R8A8_UNORM,DXGI_FORMAT_R8G8B8A8_UNORM,DXGI_FORMAT_R10G10B10A2_UNORM,DXGI_FORMAT_R16G16B16A16_FLOAT};
enum D3DFORMAT { D3DFMT_A8R8G8B8=21,D3DFMT_A8B8G8R8=32,D3DFMT_A2B10G10R10=31,D3DFMT_A16B16G16R16F=113 };
struct D3D11_TEXTURE2D_DESC {unsigned Width=200, Height=100,MipLevels=1,ArraySize=1;DXGI_FORMAT Format=DXGI_FORMAT_B8G8R8A8_UNORM;struct {unsigned Count=1;}SampleDesc;};
int opens=0,queries=0,copies=0,errors=0;unsigned lastL=0,lastR=0;
struct ID3D11Texture2D {
    unsigned pixelOwner=0;D3D11_TEXTURE2D_DESC d{};
    void GetDesc(D3D11_TEXTURE2D_DESC* p){++queries;*p=d;}
    void Release(){}
};
struct ID3D11Resource{
    ID3D11Texture2D* t{};
    int QueryInterface(int,void** p){*p=t;return t?0:-1;}
    void Release(){}
};
struct ID3D11ShaderResourceView{ void Release(){}; };
struct Device{
    std::array<ID3D11Resource,16> handles{};ID3D11ShaderResourceView srv{};
    int OpenSharedResource(HANDLE h,int,void** p){++opens;auto i=reinterpret_cast<std::uintptr_t>(h);
        if(i>=handles.size()||!handles[i].t)return -1;*p=&handles[i];return 0;}
    int CreateShaderResourceView(ID3D11Texture2D*,void*,ID3D11ShaderResourceView** s){*s=&srv;return 0;}
};
template<class T> void ReleaseCom(T*& p){if(p){p->Release();p=nullptr;}}
namespace OutRunVrD3D9ExDirectPassthrough {
""" + between(safe, 'inline DXGI_FORMAT ExpectedDeclaredFormat(', 'inline void ResetSafeEyes()') + r"""
}
struct StereoCompositor{
    Device* device_=nullptr; struct {unsigned width=200,height=100;}projection_;
    bool directFrameValid_=false,directTransportReady_=false,stereoSourceValid_=false,
         directTransportEnabled_=true,directOpenFailureLogged_=false;
    unsigned directActiveSlot_=0;
""" + between(base, 'std::array<ID3D11Texture2D*, OutRunVR::RenderFrameRingSize> directLeft_', 'ID3D11Texture2D* directSnapshotLeft_') + between(base, 'bool PrepareDirectStereoSource(', 'bool CommitDirectStereoSource(') + r"""
};
""" + between(host, 'struct R23DirectSlotDescriptor','std::uint64_t R23HoldCopyPairs') + between(host, 'bool R23ValidateDirectResourceSize(', 'void R23InvalidateDirect(StereoCompositor&') + r"""
void R23InvalidateDirectHold(){}
bool R23StageDirectHold(StereoCompositor& c, const Frame& f,const D3D11_TEXTURE2D_DESC&){
    ++copies;auto s=f.reserved[RenderFrameDirectSlotIndex];
    lastL=c.directLeft_[s]->pixelOwner;lastR=c.directRight_[s]->pixelOwner;return true;
}
""" + between(host, 'void R23InvalidateDirect(StereoCompositor&', '// XR STOPPING') + between(host,'bool R23CommitDirectAfterValidation(', 'bool R23CommitClassicAfterValidation(') + r"""
void check(bool ok,const char* why){if(!ok){++errors;std::cerr<<"FAIL "<<why<<"\n";}}
int main(){
    Frame f{};f.clientPid=100;f.frameId=1;f.flags=RenderFrameDirectGpuTransport;
    auto& a=f.reserved;a[RenderFrameRunGenerationIndex]=21;a[RenderFrameDirectGenerationIndex]=3;
    a[RenderFrameDirectLeftHandleIndex]=4;a[RenderFrameDirectRightHandleIndex]=5;
    f.backbufferWidth=a[RenderFrameDirectWidthIndex]=200;f.backbufferHeight=a[RenderFrameDirectHeightIndex]=100;
    a[RenderFrameDirectFormatIndex]=D3DFMT_A8R8G8B8;
    Device d;StereoCompositor c;c.device_=&d;ID3D11Texture2D tex[12]{};
    for(unsigned i=0;i<12;++i)tex[i].pixelOwner=i+1;
    auto bind=[&](unsigned k){d.handles[4].t=&tex[k];d.handles[5].t=&tex[k+1];};
    auto commit=[&](){++f.frameId;return R23CommitDirectAfterValidation(c,f);};
    bind(0);check(commit()&&lastL==1&&lastR==2,"initial pair");
    auto h=opens,q=queries;
    for(int i=0;i<600;++i)check(commit(),"unchanged accepted");
    check(opens==h && queries==q,"600 hot frames: zero reopens or descriptor reads");
    ++a[RenderFrameRunGenerationIndex];bind(2);h=opens;
    check(commit()&&opens==h+2&&lastL==3&&lastR==4,"same PID reused handles in distinct run must use BOTH new sources");
    ++f.clientPid;bind(4);h=opens;
    check(commit()&&opens==h+2&&lastL==5&&lastR==6,"same run number different PID must reopen both sources");
    ++a[RenderFrameDirectGenerationIndex];bind(6);h=opens;
    check(commit()&&opens==h+2&&lastL==7&&lastR==8,"transport generation rebind");
    int old=copies;
    a[RenderFrameDirectFormatIndex]=D3DFMT_A8B8G8R8;
    check(!commit()&&copies==old&&!c.directFrameValid_,"known allowed but wrong format on hot slot may not stage");
    ++a[RenderFrameDirectGenerationIndex];
    check(!commit()&&copies==old&&!c.directFrameValid_,"known allowed but wrong format on cold slot may not stage");
    a[RenderFrameDirectFormatIndex]=0;
    check(!commit()&&copies==old,"unknown declared format never stages");
    a[RenderFrameDirectFormatIndex]=D3DFMT_A8R8G8B8;check(commit(),"valid descriptor recovers after rejection");
    f.backbufferWidth=a[RenderFrameDirectWidthIndex]=201; old=copies;
    check(!commit()&&copies==old,"wrong width on same handles denied");
    f.backbufferWidth=a[RenderFrameDirectWidthIndex]=200;
    ++a[RenderFrameRunGenerationIndex];bind(8);d.handles[5].t=nullptr;old=copies;
    check(!commit()&&copies==old&&!c.directTransportReady_,"half-reopened pair cannot present previous right eye");
    d.handles[5].t=&tex[9];check(commit()&&lastL==9&&lastR==10,"retry after failed right eye");
    old=copies;a[RenderFrameRunGenerationIndex]=0;check(!commit()&&copies==old,"zero run");
    a[RenderFrameRunGenerationIndex]=23;f.clientPid=0;check(!commit()&&copies==old,"zero PID");
    if(errors)return 1;
    std::cout<<"PASS primary shared-eye producer ownership, both formats, partial opens, 600 hot frames, zero copies on rejects\n";
}
"""
with tempfile.TemporaryDirectory() as t:
    cpp=Path(t)/'primary.cpp'; exe=Path(t)/'primary'
    cpp.write_text(code)
    subprocess.run([os.environ.get('CXX','c++'),'-std=c++17','-O2','-I',str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
