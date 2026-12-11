#!/usr/bin/env python3
"""Compile the shipped R30 shader/FOV raster transaction and its R7 restorer.
Only D3D9 and unrelated telemetry are mocked. RT0 rebinding resets both raster
rectangles. The R62/XYZRHW transaction is NOT a substitute for this owner.
"""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1] / "src/vr/d3d9"
r30 = (root / "stereo_renderer_r30_r26_safe.cpp").read_text()
r7 = (root / "stereo_renderer_r7.inc").read_text()
hud = r30.split("HRESULT R30TryScreenSpaceFovDraw(", 1)[1].split(
    "HRESULT R30GuardScreenSpace(", 1)[0]
capture = hud[hud.index("D3DVIEWPORT9 savedViewport{};"):hud.index("R30LensTransactionTrace lensTransaction")]
left_upload = hud[hud.index("leftWvpOk = SetWvpOneRegisterAtATime("):].split(";", 1)[0] + ";"
left_draw = hud[hud.index("const HRESULT leftHr = actualDraw();"):].split(";", 1)[0] + ";"
right = hud[hud.index("HRESULT rightHr ="):hud.index("lensTransaction.Emit(lensTransaction.rightStage")]
receipt = hud[hud.index("const bool pairComplete = SUCCEEDED(rightHr)"):].split(";", 1)[0] + ";"
restore = r7[r7.index("bool RestoreRightPassState("):].split("\n", 1)[0]

pre = r"""
#include <cassert>
#include <cstdio>
#include <cstdlib>
using HRESULT = int;
enum { D3D_OK=0, E_FAIL=-1, E_NOTIMPL=-2 };
bool FAILED(int hr){ return hr<0; } bool SUCCEEDED(int hr){return !FAILED(hr);}
struct RECT { long left, top, right, bottom; };
struct D3DVIEWPORT9 { unsigned X, Y, Width, Height; };
struct IDirect3DSurface9 { } surfaces[4];
auto* TrackedRenderTarget = &surfaces[0]; auto* RightEyeSurface = &surfaces[1];
auto* TrackedDepthStencil = &surfaces[2]; auto* RightEyeDepth = &surfaces[3];
struct IDirect3DDevice9 {
    RECT rect{5,4,25,20}; D3DVIEWPORT9 vp{2,3,50,45};
    int stage=0, sets=0, binds=0, draws=0, left=-1, right=-1, wvp=0;
    HRESULT GetScissorRect(RECT* out){ if(stage==1)return E_FAIL; *out=rect; return 0;}
    HRESULT SetScissorRect(const RECT* r){ if(++sets==stage-1)return E_FAIL; rect=*r; return 0;}
    HRESULT GetViewport(D3DVIEWPORT9* out){*out=vp;return 0;}
    HRESULT SetViewport(const D3DVIEWPORT9* in){vp=*in;return 0;}
    HRESULT SetDepthStencilSurface(IDirect3DSurface9*){return 0;}
};
struct RT {template<class T>T stdcall(IDirect3DDevice9*d,unsigned,IDirect3DSurface9*){
 ++d->binds; d->rect={0,0,100,100}; d->vp={0,0,100,100}; return 0;}} SetRenderTargetHook;
struct DS {explicit operator bool()const{return true;}
 template<class T>T stdcall(IDirect3DDevice9*d,IDirect3DSurface9*s){return d->SetDepthStencilSurface(s);}} SetDepthStencilSurfaceHook;
struct InternalPassScope { InternalPassScope(){} ~InternalPassScope(){} };
bool SetWvpOneRegisterAtATime(IDirect3DDevice9*d,const float* w){d->wvp=int(*w);return true;}
namespace OutRunVR { enum StereoFailureReason { StereoFailureRightStateFailed,
 StereoFailureRightWvpUploadFailed, StereoFailureRightDrawFailed };
 namespace D3D9ResetTrace{ struct Snapshot{}; Snapshot Read(){return {};}} }
struct Trace {const char* rightStage=nullptr; bool rightWvpAttempted=false,rightWvpOk=false,
 sample=false,rightDrawAttempted=false,restoreAttempted=false,restoreOk=false;
 HRESULT rightDrawHr=0,rightResultHr=0; struct Sink{void Capture(IDirect3DDevice9*){}} right,post;};
"""
entry = r"""
int shader(IDirect3DDevice9* device){
    constexpr bool lensPhysicalCandidate=false;
"""
left = r"""
    Trace lensTransaction; float original[1]{0}; float eyeConstants[2][1]{{1},{2}};
    auto* savedRt=TrackedRenderTarget; auto* savedDepth=TrackedDepthStencil;
    auto actualDraw=[&]{++device->draws;
        (device->binds ? device->right : device->left)=device->rect.right;
        assert(device->vp.X==2 && device->vp.Width==50 && device->wvp==(device->binds?2:1));
        return D3D_OK;};
    bool leftWvpOk=false;

"""
end = r"""
    return pairComplete ? 1 : 0;
}
int main(){
    for (int stage : {0,1,2,3}) {
        IDirect3DDevice9 d; d.stage=stage;
        const int result=shader(&d);
        std::printf("stage=%d L=%d R=%d after=%ld completed=%d draws=%d\n",
            stage,d.left,d.right,d.rect.right,result,d.draws);
        std::fflush(stdout);
        if(stage==0) assert(d.left==25 && d.right==25 && d.rect.right==25 && result==1 && d.draws==2);
        if(stage==1) assert(result==E_NOTIMPL && !d.draws && !d.binds && d.rect.right==25);
        if(stage==2) assert(result==0 && d.draws==1 && d.rect.right==25);
        if(stage==3) assert(result==0 && d.draws==2 && d.right==25);
        assert(d.wvp==0 && d.vp.X==2 && d.vp.Width==50);
    }
}
"""
with tempfile.TemporaryDirectory() as tmp:
    cpp = Path(tmp) / "shader.cpp"
    exe = cpp.with_suffix("")
    cpp.write_text("#include <initializer_list>\n"+pre+restore+entry+capture+left+left_upload+left_draw+right+receipt+end)
    subprocess.run([os.getenv("CXX","c++"), "-std=c++17", str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], cwd=tmp, check=True)
print("PASS R30 shader Hud2D clipped scissor: bilateral + replay/restore/capture fault injection")
