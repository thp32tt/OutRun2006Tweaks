#!/usr/bin/env python3
"""Exercise the delivered SkyGlow passes through Present, including the actual
R9 stereo admission predicate and poison function. D3D9 is deterministic here:
no shader pixels, GPU timing or headset behavior is inferred.
"""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1] / "src/vr/d3d9"
src = (root / "stereo_renderer_r30_r26_safe.cpp").read_text()
r7 = (root / "stereo_renderer_r7.inc").read_text()
r9 = (root / "stereo_renderer.cpp").read_text()

def section(s, a, b):
    p=s.index(a)
    return s[p:s.index(b,p+len(a))]

passes=section(src,"struct R30GlowVertex","bool R30CaptureSkyGlowSceneBeforeHud")
apply=section(src,"bool R30ApplyStereoSkyGlow","ULONGLONG R30LastTelemetryMs")
present=section(src,"HRESULT __stdcall PresentDestR30","HRESULT __stdcall ResetDestR30")
poison=section(r7,"void PoisonFrame(","bool ReadTrackedRenderState(")
poison+=section(r9,"void R9Poison(","void R9ObserveLegacyFailure(")
eligible=section(r9,"const bool frameEligible = stereoRequested","if (frameEligible)")
pre=r"""
#include <array>
#include <cassert>
#include <cstdio>
#include <cstdint>
#define __stdcall
using HRESULT=int; using DWORD=unsigned; using UINT=unsigned; using HWND=void*; using RGNDATA=int;
struct RECT { int left,top,right,bottom; }; struct D3DVIEWPORT9{UINT X,Y,Width,Height; float MinZ,MaxZ;};
enum { D3D_OK=0,E_FAIL=-1,D3DERR_NOTFOUND=-2,D3DSBT_ALL, D3DFVF_XYZRHW,D3DFVF_TEX1,
D3DSAMP_MINFILTER,D3DSAMP_MAGFILTER,D3DSAMP_MIPFILTER,D3DSAMP_ADDRESSU,D3DSAMP_ADDRESSV,
D3DTEXF_LINEAR,D3DTEXF_NONE,D3DTADDRESS_CLAMP,D3DRS_ZENABLE,D3DZB_FALSE,D3DRS_ZWRITEENABLE,
D3DRS_STENCILENABLE,D3DRS_ALPHATESTENABLE,D3DRS_ALPHABLENDENABLE,
D3DRS_SRCBLEND,D3DBLEND_ONE,D3DRS_DESTBLEND,D3DRS_BLENDOP,D3DBLENDOP_ADD,D3DRS_COLORWRITEENABLE,
D3DCOLORWRITEENABLE_RED,D3DCOLORWRITEENABLE_GREEN,D3DCOLORWRITEENABLE_BLUE,D3DCOLORWRITEENABLE_ALPHA,
D3DRS_SCISSORTESTENABLE,D3DPT_TRIANGLESTRIP, FALSE=0, TRUE=1 };
bool SUCCEEDED(int h){return h>=0;} bool FAILED(int h){return h<0;}
namespace spdlog {template<class... T>void info(T...){} template<class... T>void warn(T...){}}
std::uint64_t GetTickCount64(){return 0;}
namespace OutRunVR::FieldSky {
bool Enabled() noexcept { return false; }
struct SampleBudget { bool Allow(std::uint64_t, std::uint64_t) noexcept { return false; } };
template<class... T> void Write(const char*, T...) noexcept {}
}
namespace Settings { bool VRTelemetry=false;
struct MockSkyGlowFactor {
 int value=2;
 int get() const {return value;}
 operator int() const {return value;}
 MockSkyGlowFactor& operator=(int next){value=next;return *this;}
} SkyGlowFactor;
struct { bool get(){return true;} } SkyGlowTwoStep; }
enum class GameState {STATE_WARP,STATE_RESTART,STATE_GOAL,STATE_TIMEUP,STATE_LINK_TIMEUP,STATE_GIVEUP};
namespace Game{int* current_mode=nullptr;}
struct IDirect3DSurface9 {int id;void Release(){}} surf[6]{{0},{1},{2},{3},{4},{5}};
auto* BackBuffer=&surf[0]; auto* RightEyeSurface=&surf[1]; struct { UINT Width=100,Height=100; } BackBufferDesc;
struct IDirect3DTexture9 {IDirect3DSurface9* surface;
HRESULT GetSurfaceLevel(int,IDirect3DSurface9** o){*o=surface;return 0;}} tex[4]{{&surf[2]},{&surf[3]},{&surf[4]},{&surf[5]}};
struct IDirect3DPixelShader9 {} shaders[3];
struct {IDirect3DTexture9* reduced[2]{tex,tex+1},*temp[2]{tex+2,tex+3};
IDirect3DPixelShader9* bright=shaders,*blur=shaders+1,*composite=shaders+2;
UINT glowWidth=50,glowHeight=50,factor=2;} R30SkyGlow;
bool FrameHadWorldStereo=true,FrameHadDuplicatedDraw=true,FrameRightDrawFailed=false,FrameStereoIncomplete=false;
int PresentEpoch=3,R30SkyGlowSceneCaptureEpoch=3,R30SkyGlowScreenDrawEpoch=3,
R30SkyGlowUiCaptureSkips=0,R30SkyGlowFrames=0,R30SkyGlowFailures=0,FrameStereoPoseSequence=1;
bool R30FirstSkyGlowLogged=false,R30FirstSkyGlowFailureLogged=false;
struct{bool valid=true;}FrameStereoMetadata;
namespace OutRunVR{enum StereoFailureReason{StereoFailureNone, StereoFailureComposeFailed,StereoFailureRestoreFailed};}
OutRunVR::StereoFailureReason FrameFailureReason=OutRunVR::StereoFailureNone;
std::array<unsigned,3> FailureCounts{};
void R9LogFirstFailure(const char*,int){}
int fault=0; // 1 right composite Draw, 2 right scratch Draw, 3 right composite shader setup, 4 stateblock Apply
struct IDirect3DStateBlock9 {void Release(){} int Apply(){return fault==4?-1:0;}} stateBlock;
struct IDirect3DDevice9 {
 IDirect3DSurface9* rt=BackBuffer; RECT clip{3,4,25,26}; D3DVIEWPORT9 vp{1,2,50,49,0,1};
 int live[2]{}, publishes=0, presents=0, attempts=0;
 int CreateStateBlock(int,IDirect3DStateBlock9** s){*s=&stateBlock;return 0;}
 int GetRenderTarget(int,IDirect3DSurface9** s){*s=rt;return 0;}
 int GetDepthStencilSurface(IDirect3DSurface9** s){*s=nullptr;return D3DERR_NOTFOUND;}
 int SetRenderTarget(int,IDirect3DSurface9* s){rt=s;clip={0,0,100,100};vp={0,0,100,100,0,1};return 0;}
 int GetScissorRect(RECT* o){*o=clip;return 0;}int SetScissorRect(const RECT* o){clip=*o;return 0;}
 int GetViewport(D3DVIEWPORT9* o){*o=vp;return 0;}int SetViewport(D3DVIEWPORT9* o){vp=*o;return 0;}
 int SetDepthStencilSurface(IDirect3DSurface9*){return 0;}
 int SetPixelShader(IDirect3DPixelShader9* p){return fault==3 && rt==RightEyeSurface && p==R30SkyGlow.composite?-1:0;}
 int DrawPrimitiveUP(int,int,const void*,unsigned){++attempts;
  if(fault==1 && rt==RightEyeSurface)return -1;
  if(fault==2 && rt==tex[3].surface)return -1;
  if(rt==BackBuffer || rt==RightEyeSurface)++live[rt->id];
  return 0;}
 template<class... T>int SetTexture(T...){return 0;} template<class... T>int SetSamplerState(T...){return 0;}
 template<class... T>int SetVertexShader(T...){return 0;} template<class... T>int SetFVF(T...){return 0;}
 template<class... T>int SetRenderState(T...){return 0;} template<class... T>int SetPixelShaderConstantF(T...){return 0;}
 template<class... T>int StretchRect(T...){return 0;}
};
bool R30EnsureSkyGlowResources(IDirect3DDevice9*){return true;}
bool EnsureStereoResources(IDirect3DDevice9*){return true;}
bool StereoWanted(){return true;} bool R30OverlayCallbacksArmed(){return true;}
bool IsGameDevice(IDirect3DDevice9*){return true;}void R30MaybeLogTelemetry(){}
struct InternalPassScope{InternalPassScope(){}~InternalPassScope(){}};
"""
hook="""
struct LowerPresent{template<class T>T stdcall(IDirect3DDevice9* device,const RECT*,const RECT*,HWND,const RGNDATA*){
 const bool stereoRequested=true;\n"""+eligible+"""
 if(frameEligible)++device->publishes;
 ++device->presents;return 17;}} R30PresentR29Hook;
"""
main=r"""
int main(){
 int failures=0;
 for(int f: {1,2,3,4,0,5}) {
    IDirect3DDevice9 d; fault=f;
    Settings::SkyGlowFactor=f==5?0:2;
    FrameStereoIncomplete=false;FrameFailureReason=OutRunVR::StereoFailureNone;
    const auto hr=PresentDestR30(&d,nullptr,nullptr,nullptr,nullptr);
    const bool expectPublished=f==0 || f==2 || f==5;
    const bool ok=hr==17 && d.presents==1 && d.publishes==int(expectPublished) &&
       (f!=0 || (d.live[0]==1 && d.live[1]==1)) &&
       (f!=2 || (!d.live[0] && !d.live[1])) &&
       (f!=5 || d.attempts==0) &&
       d.rt==BackBuffer && d.clip.right==25 && d.vp.X==1 && d.vp.Width==50;
    std::printf("fault=%d L/R=%d/%d published=%d afterClip=%d %s\n", f,
       d.live[0],d.live[1],d.publishes,d.clip.right,ok?"PASS":"FAIL"); failures+=!ok;
 }
 return failures?1:0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    cpp=Path(tmp)/"glow.cpp"; exe=cpp.with_suffix("")
    cpp.write_text(pre+poison+hook+passes+apply+present+main)
    subprocess.run([os.getenv("CXX","c++"),"-std=c++17",str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print("PASS R26 stereo SkyGlow transaction through R30 Present and lower R9 admission; HMD UNTESTED")
