"""Compile the actual R7 A1/A2/A3 stage, attachment and transport functions.
D3D9 and GpuOwner are fault-injected mocks; Windows CI compiles the real GPU mesh owner.
"""
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parent.parent
subprocess.run(["python3",str(root/"tests/internal_wvp_write_test.py")],check=True)
subprocess.run(["python3",str(root/"tests/r7_initial_stereo_resource_transaction_test.py")],check=True)
subprocess.run(["python3",str(root/"tests/r7_interop_probe_transaction_test.py")],check=True)
subprocess.run(["python3",str(root/"tests/r31_world_wvp_ownership_test.py")],check=True)
r7=(root/"src/vr/d3d9/stereo_renderer_r7.inc").read_text()
gpu=(root/"src/vr/game/dino_external_d3d9.hpp").read_text()
precommit=(root/"src/vr/game/external_car_atomic_precommit.hpp").read_text()
assert "return false;" in precommit[precommit.index("RuntimeExternalCarAtomicStageReady()"):]
a=r7.index("enum class R7CandidateSeedResult")
seed=r7[a:r7.index("// A successful seed is ONLY",a)]
a=r7.index("void R7InvalidateSealedContent()")
seal=r7[a:r7.index("void RevokeDepthClearReplayBeforeLeftDraw(",a)]
a=r7.index("bool PublishRenderFrame(")
actual_publish=r7[a:r7.index("// Select at most one complete descriptor.",a)]
a=r7.index("bool R7PublishAtomicPairOrStock(")
select=r7[a:r7.index("void R7RetireDirectResetFrameIdentity()",a)]
a=r7.index("void ReleaseDirectTransportSlotObjects()")
ring_release=r7[a:r7.index("void RetireDirectTransportFramePublications()",a)]
a=r7.index("template<class T> struct R7TransferLease")
transfer=r7[a:r7.index("bool ResolveDirectTransport(",a)]
a=r7.index("bool ResolveDirectTransport(")
resolve=r7[a:r7.index("// A copied pair",a)]
a=r7.index("template<class Current>\n        HRESULT StretchDirectEye(")
stock_copy=r7[a:r7.index("bool EnsureDirectTransportResources(",a)]
a=r7.index("struct R7AtomicPresentTicket")
completion=r7[a:r7.index("bool DirectTransportFrameReadyAfterPresent(",a)]
a=r7.index("bool R7PrepareVehicleEyeTransforms(")
stage=r7[a:r7.index("const char* NativeVehicleReplacementBlockReason()",a)]
a=r7.index("const char* NativeVehicleReplacementBlockReason()",a)
native_api=r7[a:r7.index("void R7SetDirectResetRasterOwner(",a)]
a=r7.index("bool R7NativeStockOnlyDraw()")
native_omit=r7[a:r7.index("bool RestoreRightPassState(",a)]
a=r7.index("template<class Draw,class Current>\n        HRESULT R7SceneAuxiliaryInputDraw(")
actual_up=r7[a:r7.index("        // An early RT0 switch with secondary outputs",a)]
a=r7.index("bool RestoreRightPassState(",a)
right_restore=r7[a:r7.index("bool TryBootstrapRightDepthFromRecentClear(",a)]
a=r7.index("HRESULT __stdcall ClearDest(")
upper_clear=r7[a:r7.index("HRESULT __stdcall SetRenderTargetDest(",a)].replace("__stdcall ","")
a=r7.index("bool RestoreWvpOneRegisterAtATime(")
wvp_restore=r7[a:r7.index("// The PBR VS",a)]
owner_header=(root/"src/vr/core/r29_owner_api.hpp").read_text()
a=owner_header.index("    class R29OwnerEyeScope final")
owner_decl=owner_header[a:owner_header.index("    bool R29OwnerStereoWanted()",a)]
split_r30=(root/"src/vr/d3d9/stereo_renderer_r30.cpp").read_text()
a=split_r30.index("        bool R30VerifyNativeStreamRestore(")
split_stream=split_r30[a:split_r30.index("// The original 6 +TIME",a)]
safe=(root/"src/vr/d3d9/stereo_renderer_r30_r26_safe.cpp").read_text()
a=safe.index("template<class Draw>\n        HRESULT R30SafeCandidateRaw(")
safe_raw=safe[a:safe.index("// R26-safe comparison owner:",a)]
a=r7.index("void RevokeDepthClearReplayBeforeLeftDraw(")
revoke=r7[a:r7.index("// Direct stock fallbacks",a)]
a=r7.index("        template<class Current>\n        bool R7VerifyAuxiliaryOutputGraph(",r7.index("// Physical output identity is independent"))
graph_verify=r7[a:r7.index("        // Clear is clipped by BOTH",a)]
a=r7.index("bool R7RetainedMainDepthPair()")
native_replay_eye=r7[a:r7.index("// Narrow shared-source owner:",a)]
a=r7.index("bool CreateRightDepthForTracked(")
right_depth_allocate=r7[a:r7.index("bool InitializeAuxRenderTargetState(",a)]
a=r7.index("HRESULT __stdcall SetDepthStencilSurfaceDest(")
depth_bind=r7[a:r7.index("HRESULT __stdcall QueryIssueDest(",a)].replace("__stdcall ","")
independent_witness=r7[r7.index("        struct R7IndependentStockRaster {"):r7.index("        template<class Draw>\n        HRESULT R7ExecuteAuxiliaryRaster")]
a=r7.index("        struct R7SceneTransferScope {")
scene_transfer_scope=r7[a:r7.index("        // The deferred graph is independent",a)]
r9=(root/"src/vr/d3d9/stereo_renderer.cpp").read_text()
a=r9.index("HRESULT __stdcall SetDepthStencilSurfaceDestR9(")
r9_depth_bind=r9[a:r9.index("HRESULT __stdcall SetRenderTargetDestR9(",a)].replace("__stdcall ","")
native_predicate=r7[r7.index("bool R7NativeNonBodyCommand("):r7.index("bool R7CandidateOffscreenRasterAdmission(")]
sem=(root/"src/vr/game/render_semantics.hpp").read_text()
command=sem[sem.index("    struct PhysicalDrawCommand final"):sem.index("    // An ambiguous screen draw")]
r13=(root/"src/vr/d3d9/stereo_renderer_r13.cpp").read_text()
r29=(root/"src/vr/d3d9/stereo_renderer_r29.cpp").read_text()
a=r29.index("    HRESULT R29OwnerCallOriginalSetRenderTarget(")
owner_impl=r29[a:r29.index("    bool R29OwnerStereoWanted()",a)]
a=r13.index("bool R13ReadAtomicReserveAcks(")
r13_resolve=r13[a:r13.index("void R13ResetCommonPre(",a)]
a=r29.index("bool R29OwnerGetDirectTransportStamp(")
r29_poll=r29[a:r29.index("void R29OwnerRetireDirectTransportSlotPublication(",a)]
a=r29.index("R29OwnerDirectTransportCopyResult\n    R29OwnerCopyDirectTransportEyesAndIssueFence(")
r29_copy=r29[a:r29.index("bool R29OwnerTryGetEffectTelemetrySnapshot(",a)]
r32=(root/"src/vr/d3d9/stereo_renderer_r32.cpp").read_text()
r22=(root/"src/vr/d3d9/stereo_renderer_r22.cpp").read_text()
a=r22.index("        bool R22ApplyGameScissor(")
r22_restore=r22[a:r22.index("        void R22FailClosedReplayState(",a)]
a=r22.index("        bool R22CaptureGameScissor(")
r22_capture=r22[a:r22.index("        bool R22PrimeShadowState(",a)]
a=r32.index("        bool R32RestoreWvp(")
r32_restore=r32[a:r32.index("        template <typename LowerDraw>",a)]
a=r32.index("std::uint32_t R32RejectedTransportGeneration=0;")
r32_resolve=r32[a:r32.index("thread_local unsigned R32ClassicResetDepth",a)]
r31=(root/"src/vr/d3d9/stereo_renderer_r31.cpp").read_text()
a=r31.index("std::uint32_t R31BlockedVerifiedGeneration")
r31_fields=r31[a:r31.index("struct R31FramePerf",a)]
a=r31.index("bool R31ProjectionMatches(")
r31_build=r31[a:r31.index("void R31DiscardUnreliableDrawCaches(",a)]
a=r31.index("template<class Current>\n        bool R31PrepareEyeTailCache(")
r31_build+=r31[a:r31.index("struct R31OwnedResult",a)]
r33=(root/"src/vr/d3d9/stereo_renderer_r33.cpp").read_text()
a=r33.index("        template <typename ActualDraw>\n        R32ReviewOwnedResult R33TryFastWorld(")
upper_r33=r33[a:r33.index("        template <typename ActualDraw>",a+10)]
a=split_r30.index("        template <typename LeftDraw, typename RightDraw>\n        HRESULT R30ExecuteXyzrhwStereo(")
upper_r30=split_r30[a:split_r30.index("        OutRunVR::StereoLowerDraw::Attempt<HRESULT> R30TryXyzrhwPrimitiveUP(",a)]
a=r22.index("    class R22RasterReplayGuard")
upper_guard=r22[a:r22.index("    inline bool PrimeTrackedRasterShadow(",a)]
a=r29.index("    HRESULT R29OwnerRunRasterReplayGuardCallback(")
upper_callback=r29[a:r29.index("    OutRunVR::RuntimeEligibility::InstallState",a)]
a=split_r30.index("        bool R30ExternalImGuiIdentity(")
upper_f11=split_r30[a:split_r30.index("        bool R30XyzrhwHasProjectedDepthSignature(",a)]
a=split_r30.index("        using R30ScreenDrawAttempt =")
upper_shader_r30=split_r30[a:split_r30.index("        template <typename ActualDraw, typename R29Draw>",a)]
a=r33.index("        template <typename ActualDraw>\n        R32ReviewOwnedResult R33TryHud(")
upper_shader_r33=r33[a:r33.index("        template <typename ActualDraw, typename LowerR29Draw>",a)]
# The same semantic enum/command types are used by the existing mock harness.
# Strip only includes (the mocked game namespace already provides those types).
a=r7.index("bool WaitForEventQuery(")
stock_wait=r7[a:r7.index("bool QueryGameAdapterLuid(",a)]
a=r7.index("bool DirectTransportFrameReadyAfterPresent(")
stock_completion=r7[a:r7.index("        bool\n        RestoreRightPassState(",a)]
proof_files=["src/vr/d3d9/lens_centre_source_provenance.hpp",
    "src/vr/game/stage_extension_physical_source.hpp","src/vr/game/goal_progress_physical_source.hpp",
    "src/vr/game/hud_native_source_transaction.hpp","src/vr/game/car_base_shadow_stereo.hpp",
    "src/vr/game/rank_marker_physical_source.hpp"]
hud_proofs="\n".join("\n".join(line for line in (root/p).read_text().splitlines()
    if not line.startswith(("#pragma once","#include"))) for p in proof_files)
game_renderer=(root/"src/vr/game/outrun_renderer.cpp").read_text()
a=game_renderer.index("\tbool GetLastVerifiedWvpStamp(")
verified_stamp=game_renderer[a:game_renderer.index("\tbool GetLastGameWvpWrite(",a)]
a=game_renderer.index("\tbool GetLastGameWvpWriteStamp(")
raw_stamp=game_renderer[a:game_renderer.index("\tbool GetLastProjectedLensRawWvp(",a)]
a=split_r30.index("        bool R30CaptureProjectedRankPhysicalSource(")
rank_capture=split_r30[a:split_r30.index("        template <typename LeftDraw, typename RightDraw>",a)]
a=split_r30.index("        bool R30HasExactLensCentreRawWvp(")
exact_capture=split_r30[a:split_r30.index("        // Exact Calc3D2D rank glyph",a)]
a=gpu.index("enum class IsolatedMeshPass")
types=gpu[a:gpu.index("class GpuOwner",a)]
stub=r'''
#include <cassert>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <iostream>
#include "src/vr/ipc/protocol.hpp"
#include "src/vr/d3d9/internal_wvp_write.hpp"
#include "src/vr/game/external_car_native_stock_replay.hpp"
#include "src/vr/game/external_car_eye_transform_proof.hpp"
#include "src/vr/game/external_car_draw_order.hpp"
namespace OutRunVR::AcDebug {template<class... A>void StereoStage(A...){} template<class... A>void StereoDraw(A...){}}
using HRESULT=int;using UINT=unsigned;using DWORD=unsigned;using D3DCOLOR=DWORD;
constexpr HRESULT S_OK=0,S_FALSE=1,E_FAIL=-1,D3DERR_NOTFOUND=-2,D3DERR_INVALIDCALL=-3,E_NOTIMPL=-4,E_INVALIDARG=-5;
constexpr int D3DPT_TRIANGLELIST=4,D3DISSUE_END=1;
constexpr DWORD D3DCLEAR_TARGET=1,D3DCLEAR_ZBUFFER=2,D3DCLEAR_STENCIL=4;
bool SUCCEEDED(HRESULT hr){return hr>=0;} bool FAILED(HRESULT hr){return hr<0;}
enum D3DTEXTUREFILTERTYPE {D3DTEXF_NONE,D3DTEXF_LINEAR};
struct RECT {int left=0,top=0,right=800,bottom=600;};
struct D3DVIEWPORT9 {UINT X=0,Y=0,Width=800,Height=600;float MinZ=0,MaxZ=1;};
namespace OutRunVRRenderer {
    extern std::uint32_t LastVerifiedWvpGeneration;
    std::uint64_t GetLastGameWvpPoseEpoch();
    std::uint64_t GetCurrentLatchedPoseEpoch();
    bool GetLastRawGameWvpWrite(float*,std::uint64_t&,std::uint64_t&,std::uintptr_t&,std::uint64_t&) noexcept;
    bool GetLastGameWvpWriteStamp(std::uint64_t&,std::uint64_t&,std::uintptr_t&,std::uint64_t&) noexcept;
    bool GetLastVerifiedWvpStamp(std::uint32_t&,std::uint32_t&,std::uintptr_t&,std::uint64_t&) noexcept;
}
bool R29OwnerCurrentShaderEpoch(std::uintptr_t&,std::uint64_t&);
std::uint64_t R29OwnerTopLevelDrawSerial();
struct D3DMATRIX {float m[4][4];};
// D3D9's named matrix members alias this portable mock array.
#define _11 m[0][0]
#define _12 m[0][1]
#define _14 m[0][3]
#define _21 m[1][0]
#define _22 m[1][1]
#define _24 m[1][3]
#define _34 m[2][3]
#define _41 m[3][0]
#define _42 m[3][1]
#define _44 m[3][3]
using INT=int;using D3DPRIMITIVETYPE=int;
constexpr DWORD D3DFVF_POSITION_MASK=0xe,D3DFVF_XYZ=2,D3DFVF_DIFFUSE=0x40,D3DFVF_TEXCOUNT_MASK=0xf00,D3DFVF_TEX1=0x100;
constexpr DWORD D3DRS_ZENABLE=7,D3DZB_TRUE=1,D3DZB_FALSE=0,FALSE=0;
constexpr unsigned D3DTS_WORLD=0,D3DTS_VIEW=1,D3DTS_PROJECTION=2,D3DGETDATA_FLUSH=1;
bool MatrixFinite(const D3DMATRIX& m){for(auto& row:m.m)for(float f:row)if(!std::isfinite(f))return false;return true;}
D3DMATRIX MultiplyMatrix(const D3DMATRIX& a,const D3DMATRIX& b){
    D3DMATRIX m{};for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j)for(unsigned k=0;k<4;++k)m.m[i][j]+=a.m[i][k]*b.m[k][j];return m;
}
D3DMATRIX ProjectionFromFov(const D3DMATRIX& base,const OutRunVR::SharedFov& fov){auto m=base;m.m[2][0]=fov.angleLeft;return m;}
struct D3DSURFACE_DESC {unsigned Width=800,Height=600,Format=1,MultiSampleType=0,MultiSampleQuality=0;};
struct IDirect3DSurface9 {
    unsigned refs=0,draws=0,pixels=0;void (*onZeroRelease)()=nullptr;
    void AddRef(){++refs;}
    void Release(){assert(refs);--refs;if(!refs&&onZeroRelease){auto callback=onZeroRelease;onZeroRelease=nullptr;callback();}}
    void (*onGetDesc)()=nullptr;
    HRESULT GetDesc(D3DSURFACE_DESC* d){*d={};if(onGetDesc){auto cb=onGetDesc;onGetDesc=nullptr;cb();}return S_OK;}
};
template<class T>void ReleaseCom(T*& p){if(p){p->Release();p=nullptr;}}
struct IDirect3DSwapChain9{unsigned refs=0;void Release(){assert(refs);--refs;}};
struct IDirect3DVertexBuffer9{unsigned refs=0;void Release(){assert(refs);--refs;}};
struct IDirect3DIndexBuffer9{unsigned refs=0;void Release(){assert(refs);--refs;}};
template<class T>void R30ReleaseCom(T*& p){ReleaseCom(p);}
struct IDirect3DVertexShader9 { void Release(){} };
struct IDirect3DDevice9 {
    DWORD fvf=0;bool f11Mode=false;
    D3DMATRIX transforms[3]{};
    unsigned projectionReads=0,projectionWrites=0;
    unsigned projectionFailAt=0,projectionNoOpAt=0;
    bool projectionReadFail=false,projectionReadMismatch=false;
    void (*onProjectionRead)(IDirect3DDevice9*)=nullptr;
    void (*onProjectionWrite)(IDirect3DDevice9*)=nullptr;
    void (*onWvpWrite)(IDirect3DDevice9*)=nullptr;
    void (*onFvfRead)(IDirect3DDevice9*)=nullptr;
    HRESULT GetFVF(DWORD* p){*p=fvf;if(onFvfRead)onFvfRead(this);return S_OK;}
    HRESULT GetTransform(unsigned type,D3DMATRIX* out){
        assert(type<3);*out=transforms[type];
        if(type==D3DTS_PROJECTION){
            ++projectionReads;if(onProjectionRead)onProjectionRead(this);
            if(projectionReadMismatch)out->m[0][0]+=1;
            if(projectionReadFail)return E_FAIL;
        }return S_OK;
    }
    HRESULT SetTransform(unsigned type,const D3DMATRIX* in){
        assert(type<3);
        if(type==D3DTS_PROJECTION){
            ++projectionWrites;
            if(projectionWrites==projectionFailAt)return E_FAIL;
            if(projectionWrites!=projectionNoOpAt)transforms[type]=*in;
            if(onProjectionWrite)onProjectionWrite(this);
        }else transforms[type]=*in;
        return S_OK;
    }
    HRESULT GetVertexShader(IDirect3DVertexShader9** p){*p=nullptr;return S_OK;}
    IDirect3DSwapChain9 chain;unsigned GetNumberOfSwapChains(){return 1;}
    HRESULT GetSwapChain(unsigned,IDirect3DSwapChain9** out){*out=&chain;++chain.refs;return S_OK;}
    IDirect3DSurface9 *rt=nullptr,*depth=nullptr,*aux=nullptr;
    IDirect3DSurface9 depthAllocation{};
    unsigned depthCreates=0;bool depthCreateFail=false,depthCreateNull=false;
    void (*onDepthCreate)(IDirect3DDevice9*)=nullptr;
    HRESULT CreateDepthStencilSurface(UINT,UINT,UINT,UINT,UINT,int discard,IDirect3DSurface9** out,void*){
        assert(!discard);++depthCreates;
        *out=depthCreateNull?nullptr:&depthAllocation;
        if(*out)(*out)->AddRef();
        if(onDepthCreate){auto cb=onDepthCreate;onDepthCreate=nullptr;cb(this);}
        return depthCreateFail?E_FAIL:S_OK;
    }
    IDirect3DVertexBuffer9* stream=nullptr;IDirect3DIndexBuffer9* indices=nullptr;
    UINT streamOffset=0,streamStride=0;
    bool streamReadFail=false,indexReadFail=false;
    HRESULT GetStreamSource(UINT,IDirect3DVertexBuffer9** p,UINT* o,UINT* s){
        *p=stream;if(*p)++(*p)->refs;*o=streamOffset;*s=streamStride;return streamReadFail?E_FAIL:S_OK;}
    HRESULT GetIndices(IDirect3DIndexBuffer9** p){*p=indices;if(*p)++(*p)->refs;return indexReadFail?E_FAIL:S_OK;}
    unsigned streamSets=0,indexSets=0;bool streamRestoreFail=false,indexRestoreFail=false;
    HRESULT SetStreamSource(UINT slot,IDirect3DVertexBuffer9* p,UINT offset,UINT stride){
        assert(slot==0);++streamSets;if(streamRestoreFail)return E_FAIL;
        stream=p;streamOffset=offset;streamStride=stride;return S_OK;}
    HRESULT SetIndices(IDirect3DIndexBuffer9* p){
        ++indexSets;if(indexRestoreFail)return E_FAIL;indices=p;return S_OK;}
    D3DVIEWPORT9 vp{};RECT scissor{};unsigned rejectViewportWidth=0;
    bool resetClipOnRt=false,clipReadFail=false,clipSetNoOp=false,clipSetFail=false;
    unsigned clipReads=0;
    bool depthReadFail=false,depthBindNoOp=false,mutateDepthRead=false;
    unsigned depthReads=0,mutateDepthAt=0;
    bool retireOnRt=false,retireOnDepth=false;
    unsigned frameRetireOnRt=0,frameRetireOnDepth=0;
    void (*onPrivateBind)(IDirect3DDevice9*,bool)=nullptr;
    unsigned rtWrites=0,depthWrites=0,viewportWrites=0,wvpWrites=0,wvpFailAt=0,wvpRetireAt=0;
    float wvp[16]{};
    unsigned scissorWrites=0,scissorEnableWrites=0;
    bool retireOnViewport=false,retireOnScissor=false;
    unsigned frameRetireOnViewport=0,frameRetireOnScissor=0;
    unsigned rasterCaptureReads=0,rasterCaptureRetireAt=0,rasterCaptureRetireMode=0;
    void RasterCaptureStep();
    IDirect3DSurface9* scissorReadRt=nullptr;
    IDirect3DSurface9* scissorReadDepth=nullptr;
    IDirect3DSurface9* scissorReadAux=nullptr;
    unsigned scissorReadDelay=0;
    void (*onViewportRead)(IDirect3DDevice9*)=nullptr;
    void (*onRtRead)(IDirect3DDevice9*,UINT)=nullptr;
    bool corruptDepthAfterScissor=false;
    HRESULT SetRenderState(DWORD,DWORD){++scissorEnableWrites;return S_OK;}
    HRESULT GetRenderState(DWORD state,DWORD* out){*out=f11Mode&&state==D3DRS_ZENABLE?0:1;RasterCaptureStep();return S_OK;}
    unsigned wvpReads=0;void (*onWvpRead)(IDirect3DDevice9*)=nullptr;bool wvpReadFail=false,wvpReadMismatch=false;
    HRESULT GetVertexShaderConstantF(UINT reg,float* data,UINT count){++wvpReads;if(onWvpRead)onWvpRead(this);assert(reg==64&&count==4);std::memcpy(data,wvp,sizeof(wvp));if(wvpReadMismatch)data[0]+=1;return wvpReadFail?E_FAIL:S_OK;}
    HRESULT SetVertexShaderConstantF(UINT reg,const float* data,UINT count);
    HRESULT StretchRect(IDirect3DSurface9*,const RECT*,IDirect3DSurface9*,const RECT*,D3DTEXTUREFILTERTYPE);
    HRESULT GetRenderTarget(UINT slot,IDirect3DSurface9** p){*p=slot?(slot==1?aux:nullptr):rt;if(*p)++(*p)->refs;if(onRtRead)onRtRead(this,slot);return *p?S_OK:D3DERR_NOTFOUND;}
    HRESULT GetDepthStencilSurface(IDirect3DSurface9** p);
    HRESULT GetViewport(D3DVIEWPORT9* out){*out=vp;if(onViewportRead)onViewportRead(this);RasterCaptureStep();return S_OK;}
    HRESULT GetScissorRect(RECT* out){
        ++clipReads;*out=scissor;RasterCaptureStep();
        if(corruptDepthAfterScissor&&scissorReadDelay==1){
            corruptDepthAfterScissor=false;
            onRtRead=+[](IDirect3DDevice9* d,UINT slot){
                if(slot==1){d->onRtRead=nullptr;d->depth=nullptr;}
            };
        }
        if(scissorReadDelay&&!--scissorReadDelay){
            if(scissorReadRt)rt=scissorReadRt;
            if(scissorReadDepth)depth=scissorReadDepth;
            if(scissorReadAux)aux=scissorReadAux;
        }
        return clipReadFail?E_FAIL:S_OK;
    }
    HRESULT SetViewport(const D3DVIEWPORT9* v);
    HRESULT SetDepthStencilSurface(IDirect3DSurface9* s){depth=s;return S_OK;}
    HRESULT SetScissorRect(const RECT* r);
};
struct R7AtomicCandidatePair {
    struct Eye {IDirect3DSurface9 *color=nullptr,*depth=nullptr;} eyes[2]{};
    IDirect3DSurface9* provenLiveColor[2]{};
    IDirect3DSurface9* provenLiveDepth[2]{};
    Eye provenLiveLeases[2]{};
    IDirect3DDevice9* device=nullptr;
    struct {UINT Width=800,Height=600;} colorDesc;
    UINT simultaneousTargets=1;std::uint64_t generation=1;bool sceneTransferInFlight=false;
} ExternalAtomicCandidates;
std::uint64_t PresentEpoch=9,ExternalAtomicReplayEpoch=9,R7CandidateBoundarySerial=0,FrameStereoPoseSequence=7,DirectTransportGeneration=4;
std::uint64_t R7SubmittedRasterEpoch=0,R7SubmittedRasterSerial=0,R7AuxiliaryContentSerial=0;
bool FrameStereoIncomplete=false,FrameRightDrawFailed=false,R7CandidateResetInFlight=false,InternalStereoPass=false,R7VehicleStageInFlight=false,R7NativeFinishInFlight=false,DirectTransportResourcesReady=true;
bool probeCurrent=true;unsigned copyProbeLossAt=0;
bool R7VerifiedInteropCurrent(){return probeCurrent;}
OutRunVRRenderer::LatchedStereoFrame FrameStereoMetadata;
using NativeEyeMatrices=float[2][16];
NativeEyeMatrices nativeEyes{};
bool nativeEyesAvailable=true;
D3DMATRIX acHead{};bool expectAcWorld=false;
bool acHeadValid=true;
const D3DMATRIX* GetQuestHeadInverseForPresent(std::uint32_t pose){
    return acHeadValid&&pose==FrameStereoPoseSequence?&acHead:nullptr;
}
D3DMATRIX MatrixFromQuaternionTranslation(const float*,const float* offset,float scale){
    D3DMATRIX out{};for(int i=0;i<4;++i)out.m[i][i]=1;
    for(int i=0;i<3;++i)out.m[3][i]=scale*offset[i];
    return out;
}
D3DMATRIX InverseRigid(D3DMATRIX x){for(int i=0;i<3;++i)x.m[3][i]*=-1;return x;}
namespace Settings { float VRWorldScale=1.f,VRStereoDepth=1.f; }
const NativeEyeMatrices* GetQuestNativeEyePairForPresent(std::uint32_t pose){
    return nativeEyesAvailable&&pose==FrameStereoPoseSequence?&nativeEyes:nullptr;
}
std::atomic<bool> OcclusionQueryTrackingUnavailable{false},StereoBaseCallbacksArmed{true};std::atomic<unsigned> ActiveOcclusionQueries{0};
bool R7CandidatePresentBoundaryCovered=true,R7CandidateResetBoundaryCovered=true;
namespace Settings {bool VRExternalFerrariTest=true,VRF50ExternalModel=false,VRDirectGpuOnly=true;}
bool HostDirectTransportReady(){return true;}
IDirect3DSurface9 *BackBuffer=nullptr,*TrackedRenderTarget=nullptr,*TrackedDepthStencil=nullptr,*RightEyeSurface=nullptr,*RightEyeDepth=nullptr;
IDirect3DSurface9* R7EffectiveRightEyeDepth() noexcept{return TrackedDepthStencil?RightEyeDepth:nullptr;}
struct Stamp {unsigned invalidated=0;DWORD flags=0;void Invalidate(){++invalidated;}
    bool Current(std::uint64_t)const{return flags!=0;}
    void OnPotentialWrite(DWORD){} void OnBindingChange(bool changed){if(changed)Invalidate();}} LastMainDepthClearStamp;
bool RightDepthSynchronized=true,RightStencilSynchronized=true;
unsigned restoreErrors=0,rawCalls=0,rawFail=0,rawReset=0,rawPresent=0,copyCalls=0,copyFail=0,copyFailSecond=0,fenceCalls=0,fenceRevoke=0;
unsigned auxAt=0,viewportAt=0,scissorAt=0,rawMutationAt=0,auxRestoreCalls=0,rawFovDriftAt=0,rawWriterAt=0;
unsigned rawSuccessor=0,rawSuccessorFault=0,rawSuccessorEpoch=0,stateRestoreAttempts=0;
bool rawSuccessorAdmitted=true;
bool restoreMismatch=false,auxRestoreFail=false,lateRestoreAux=false;
IDirect3DSurface9 unexpectedAux{};
bool nativeValid=true,allowPublication=true,overlayDirty=false,overlayGlass=false,publishValid=true;
bool bodyAdmission=true,dashAdmission=true;
std::uint64_t bodyGeneration=1,dashGeneration=1;
unsigned rawAssetRetire=0,copyAssetRetire=0;bool retireDashboard=false;
unsigned stageTags[16]{},stageTagCount=0;
bool IsGameDevice(IDirect3DDevice9* d){return d&&d==ExternalAtomicCandidates.device;}
bool R7CandidateReadbackCovered=true;
bool GameplayActive(){return true;}
bool AnyAuxRenderTargetActive(){return false;}
bool TargetIsBackBuffer(){return BackBuffer&&TrackedRenderTarget==BackBuffer;}
void NoteRestoreFailure(const char*){++restoreErrors;}
struct InternalPassScope {bool old=InternalStereoPass;InternalPassScope(){InternalStereoPass=true;}~InternalPassScope(){InternalStereoPass=old;}};
struct RtHook {
    explicit operator bool()const{return true;}
    template<class H>H stdcall(IDirect3DDevice9* d,UINT slot,IDirect3DSurface9* s){
        assert(InternalStereoPass);
        if(slot){assert(slot==1&&!s);++auxRestoreCalls;if(auxRestoreFail)return E_FAIL;d->aux=nullptr;return S_OK;}
        ++d->rtWrites;
        d->rt=(restoreMismatch&&s==BackBuffer&&rawCalls)?RightEyeSurface:s;
        if(d->resetClipOnRt)d->scissor={};
        if(d->retireOnRt)++ExternalAtomicCandidates.generation;
        if(d->frameRetireOnRt==1)++PresentEpoch;else if(d->frameRetireOnRt==2)++R7CandidateBoundarySerial;
        if(lateRestoreAux&&s==BackBuffer&&rawCalls){d->aux=&unexpectedAux;lateRestoreAux=false;}
        if(d->onPrivateBind&&s!=BackBuffer&&s!=RightEyeSurface)d->onPrivateBind(d,false);
        return S_OK;
    }
} SetRenderTargetHook;
struct DepthHook {
    explicit operator bool()const{return true;}
    template<class H>H stdcall(IDirect3DDevice9* d,IDirect3DSurface9* s){++d->depthWrites;if(!d->depthBindNoOp)d->depth=s;if(d->retireOnDepth)++ExternalAtomicCandidates.generation;if(d->frameRetireOnDepth==1)++PresentEpoch;else if(d->frameRetireOnDepth==2)++R7CandidateBoundarySerial;if(d->onPrivateBind&&s&&s!=TrackedDepthStencil&&s!=RightEyeDepth)d->onPrivateBind(d,true);return S_OK;}
} SetDepthStencilSurfaceHook;
std::uint64_t R7EyeStateGeneration() noexcept{return ExternalAtomicCandidates.generation;}
std::pair<std::uint64_t,std::uint64_t> R7EyeStateFrame() noexcept{return {PresentEpoch,R7CandidateBoundarySerial};}
void IDirect3DDevice9::RasterCaptureStep(){if(++rasterCaptureReads==rasterCaptureRetireAt){if(rasterCaptureRetireMode==1)++PresentEpoch;else if(rasterCaptureRetireMode==2)++R7CandidateBoundarySerial;else ++ExternalAtomicCandidates.generation;}}
HRESULT IDirect3DDevice9::SetViewport(const D3DVIEWPORT9* v){++viewportWrites;if(rejectViewportWidth==v->Width)return E_FAIL;vp=*v;if(retireOnViewport)++ExternalAtomicCandidates.generation;if(frameRetireOnViewport==1)++PresentEpoch;else if(frameRetireOnViewport==2)++R7CandidateBoundarySerial;return S_OK;}
HRESULT IDirect3DDevice9::SetScissorRect(const RECT* r){++scissorWrites;if(!clipSetNoOp)scissor=*r;if(retireOnScissor)++ExternalAtomicCandidates.generation;if(frameRetireOnScissor==1)++PresentEpoch;else if(frameRetireOnScissor==2)++R7CandidateBoundarySerial;return clipSetFail?E_FAIL:S_OK;}
constexpr UINT OutRunWvpRegister=64,OutRunWvpRegisterCount=4;
HRESULT IDirect3DDevice9::SetVertexShaderConstantF(UINT reg,const float* data,UINT count){
    assert(count==1&&reg>=64&&reg<68);
    ++wvpWrites;if(wvpWrites==wvpRetireAt)++ExternalAtomicCandidates.generation;
    if(wvpWrites==wvpFailAt)return E_FAIL;
    std::memcpy(wvp+(reg-64)*4,data,4*sizeof(float));if(onWvpWrite)onWvpWrite(this);return S_OK;
}
void R7InvalidateSealedContent() noexcept;
HRESULT IDirect3DDevice9::GetDepthStencilSurface(IDirect3DSurface9** p){
    *p=depth;if(*p)++(*p)->refs;
    ++depthReads;
    if(mutateDepthRead||depthReads==mutateDepthAt)R7InvalidateSealedContent();
    return depthReadFail?E_FAIL:*p?S_OK:D3DERR_NOTFOUND;
}
struct DrawHook {
    explicit operator bool()const{return true;}
    template<class H>H stdcall(IDirect3DDevice9* d,int,int,UINT,UINT,UINT,UINT){
        assert(InternalStereoPass);
        auto& p=ExternalAtomicCandidates;
        assert((d->rt==p.eyes[0].color&&d->depth==p.eyes[0].depth)||
               (d->rt==p.eyes[1].color&&d->depth==p.eyes[1].depth));
        ++rawCalls;
        if(rawCalls==rawReset){++p.generation;p.device=nullptr;return E_FAIL;}
        if(rawCalls==rawPresent){++R7CandidateBoundarySerial;ExternalAtomicReplayEpoch=0;return E_FAIL;}
        if(rawCalls==rawSuccessor){
            if(rawSuccessorEpoch)++PresentEpoch;else ++R7CandidateBoundarySerial;
            ExternalAtomicReplayEpoch=rawSuccessorAdmitted?PresentEpoch:0;
            if(rawSuccessorFault==1)d->rt=RightEyeSurface;
            if(rawSuccessorFault==2)d->depth=RightEyeDepth;
            if(rawSuccessorFault==3)d->aux=&unexpectedAux;
            if(rawSuccessorFault==4)d->vp.Width=640;
            if(rawSuccessorFault==5)d->scissor.right=640;
            return E_FAIL;
        }
        if(rawCalls==rawFail)return E_FAIL;
        ++d->rt->draws;++d->depth->draws;
        if(rawCalls==auxAt)d->aux=&unexpectedAux;
        if(rawCalls==rawMutationAt)R7InvalidateSealedContent();
        if(rawCalls==rawFovDriftAt)FrameStereoMetadata.eyeFov[1].angleLeft+=0.125f;
        if(rawCalls==rawWriterAt){OutRunVR::InternalWvp::NoteOriginalWrite();d->wvp[0]=77;}
        if(rawCalls==viewportAt)++d->vp.X;
        if(rawCalls==scissorAt)--d->scissor.right;
        if(rawCalls==rawAssetRetire)++(retireDashboard?dashGeneration:bodyGeneration);
        return S_OK;
    }
} DrawIndexedPrimitiveHook;
void R7InvalidateSealedContent() noexcept;
extern unsigned copyMutationAt,copyResetAt,copyRecreateAt,copyStereoDriftAt;
struct StretchHook {
    template<class H>H stdcall(IDirect3DDevice9*,IDirect3DSurface9* s,const RECT*,IDirect3DSurface9* dst,const RECT*,D3DTEXTUREFILTERTYPE){
        assert(s&&dst);++copyCalls;if(copyCalls==copyFail||copyCalls==copyFailSecond)return E_FAIL;
        dst->pixels=s->pixels;
        if(copyCalls==copyMutationAt)R7InvalidateSealedContent();
        if(copyCalls==copyStereoDriftAt)FrameStereoMetadata.effectiveEyePosition[1][0]+=0.125f;
        if(copyCalls==copyResetAt){++DirectTransportGeneration;DirectTransportResourcesReady=false;}
        if(copyCalls==copyProbeLossAt)probeCurrent=false;
        if(copyCalls==copyRecreateAt)++DirectTransportGeneration;
        if(copyCalls==copyAssetRetire)++(retireDashboard?dashGeneration:bodyGeneration);
        return S_OK;
    }
} StretchRectHook;
HRESULT IDirect3DDevice9::StretchRect(IDirect3DSurface9* src,const RECT* a,IDirect3DSurface9* dst,const RECT* b,D3DTEXTUREFILTERTYPE filter){return StretchRectHook.stdcall<HRESULT>(this,src,a,dst,b,filter);}
unsigned fencePolls=0,pollFault=0,DirectTransportFenceTimeouts=0,issueFailAt=0;
void (*onFencePoll)()=nullptr;void (*onFenceRelease)()=nullptr;
unsigned copyMutationAt=0,copyResetAt=0,copyRecreateAt=0,copyStereoDriftAt=0;
void R7InvalidateSealedContent() noexcept;
std::uint64_t fakeTicks=0;
std::uint64_t GetTickCount64(){return fakeTicks;}
void Sleep(unsigned){++fakeTicks;}
struct Event {
    unsigned refs=0;
    void AddRef(){++refs;}
    void Release(){assert(refs);--refs;if(!refs&&onFenceRelease)onFenceRelease();}
    HRESULT Issue(DWORD){++fenceCalls;if(fenceRevoke)ExternalAtomicReplayEpoch=0;return fenceCalls==issueFailAt?E_FAIL:S_OK;}
    HRESULT GetData(void*,unsigned,unsigned){++fencePolls;assert(refs);if(onFencePoll)onFencePoll();
        if(pollFault==1)return S_FALSE;
        if(pollFault==2)return E_FAIL;
        if(pollFault==3)++bodyGeneration;
        if(pollFault==4)++DirectTransportGeneration;
        if(pollFault==5)ExternalAtomicReplayEpoch=0;
        if(pollFault==6)++dashGeneration;
        if(pollFault==7)++PresentEpoch;
        return S_OK;
    }
};
using IDirect3DQuery9=Event;
struct DirectTransportSlot {IDirect3DSurface9 *leftSurface=nullptr,*rightSurface=nullptr;Event* fence=nullptr;bool published=false,producerPending=false;OutRunVR::DinoSidecar::IsolatedVehicleKey nativeVehicle{};std::uint64_t atomicPresentEpoch=0;std::uint32_t atomicTransportGeneration=0,frameId=0,pendingFrameId=0;bool atomicFenceComplete=false,atomicCopyQuarantined=false;std::uint64_t atomicBoundary=0,atomicRasterSerial=0,atomicNativeWriter=0;void* leftHandle=nullptr;void* rightHandle=nullptr;OutRunVRRenderer::LatchedStereoFrame atomicStereo{};IDirect3DSurface9* leftTexture=nullptr;IDirect3DSurface9* rightTexture=nullptr;};
std::array<DirectTransportSlot,OutRunVR::RenderFrameRingSize> DirectTransportSlots{};
std::uint32_t ActiveDirectTransportSlot=0;

struct {std::uint32_t hostDirectConsumedFrameId=0;} shared;
auto* SharedState=&shared;
struct {unsigned Width=800,Height=600;} BackBufferDesc;
bool TrackedStencilFormatKnown=false,StereoResourcesReady=true,FirstMainDepthReuseLogged=true;
bool FrameHadDuplicatedDraw=false,FrameHadWorldStereo=false;
bool FormatHasStencil(unsigned){return true;}
void PoisonFrame(OutRunVR::StereoFailureReason){FrameStereoIncomplete=true;}
// The actual R7 depth allocator is extracted below.
using ULONGLONG=std::uint64_t;
unsigned R9DepthCalls=0,R9NullDepthBinds=0,R9MainDepthRestores=0,R9TransientDepthBinds=0;
bool R9DeferredDepth=false,R9MainDepthKnown=true,R9ExpectMainDepthAfterReset=false;
IDirect3DSurface9* R9DeferredDepthIdentity=nullptr;
IDirect3DSurface9* R9MainDepthIdentity=nullptr;
ULONGLONG R9LastMainDepthRestoreLogMs=0;
bool R9CaptureMainDepth(IDirect3DSurface9*,const char*){return false;}
bool R9GetDesc(IDirect3DSurface9* s,D3DSURFACE_DESC& d){return s&&SUCCEEDED(s->GetDesc(&d));}
namespace Settings {bool VRTelemetry=false;}
void (*onTrackedReplace)()=nullptr;
std::uint64_t R7TrackedRtBindSerial=0,R7TrackedDepthBindSerial=0;
template<class Current> bool ReplaceSurfaceRef(IDirect3DSurface9*& old,IDirect3DSurface9* now,Current&& current){if(!current())return false;old=now;if(onTrackedReplace){auto cb=onTrackedReplace;onTrackedReplace=nullptr;cb();}return current()&&old==now;}
struct R7SceneBindingProof {
    IDirect3DDevice9* device;std::uint64_t generation,epoch,boundary,serial;
    bool HasDepth()const noexcept{return false;}
};
unsigned rawAuxDepthCalls=0;
struct R7IndependentStockRaster;
// The transport fixture has no auxiliary creation tags or detached INTZ
// receipt. Keep its existing physical main-eye witness and depth hook real.
// The exact auxiliary graph, normal first bind, Clear and publication owners
// are exercised in r7_auxiliary_fill_provenance_test.py (required CI).
// These inactive-boundary doubles must never manufacture a publication.
struct R7NormalNativeColorPublication {
    bool armed=false;
    ~R7NormalNativeColorPublication(){assert(!armed);}
};
struct R7RawSceneDepthHandoff {IDirect3DDevice9* device=nullptr;} R7RawSceneDepthPending{};
struct R7RawSceneShadowCompletion {
    IDirect3DDevice9* device;
    R7RawSceneDepthHandoff initial{};
    bool adopted=false;
    template<class Current>bool VerifyFreshDepth(Current owner) noexcept {
        assert(!initial.device);return owner();
    }
    template<class Current>bool VerifyFirstTaggedAfterWitness(Current owner,const R7IndependentStockRaster&) noexcept {
        assert(!initial.device);return owner();
    }
    ~R7RawSceneShadowCompletion(){assert(!initial.device&&!adopted);}
};
bool R7RawSceneDepthHandoffEligible(IDirect3DDevice9*,IDirect3DSurface9*) noexcept {
    assert(!R7RawSceneDepthPending.device);return false;
}
bool R7RetirePendingRawSceneDepth(IDirect3DDevice9*) noexcept {
    assert(!R7RawSceneDepthPending.device);return false;
}
bool R7FirstNormalIndependentBindCandidate(IDirect3DDevice9*,UINT,IDirect3DSurface9*) noexcept {return false;}
template<class Bind>bool R7TryRawSceneDetachedGraphBind(IDirect3DDevice9*,UINT,IDirect3DSurface9*,Bind&,HRESULT&,
    R7IndependentStockRaster*,R7RawSceneDepthHandoff*) noexcept {assert(false);return false;}
template<class Current>bool R7FinishNormalNativeColorPublication(IDirect3DDevice9*,R7NormalNativeColorPublication&,
    const R7IndependentStockRaster&,Current) noexcept {assert(false);return false;}
template<class Raster>bool R7TryNormalFirstIndependentRaster(IDirect3DDevice9*,Raster&,HRESULT&,bool,DWORD,bool,D3DCOLOR,float,DWORD) noexcept {
    assert(!R7RawSceneDepthPending.device);return false;
}
// Raw independent handoff is exercised in the auxiliary producer fixture.
bool R7RawIndependentHandoffEligible(IDirect3DDevice9*,UINT,IDirect3DSurface9*) noexcept{return false;}
template<class Bind>HRESULT R7ExecuteAuxiliaryDepthBind(IDirect3DDevice9*,IDirect3DSurface9* requested,bool,Bind&& bind,R7IndependentStockRaster* witness=nullptr);
struct R7NativeStockSamplerIdentity {bool Captured() const{return false;}void Verify(){}void Finish(){}};
bool R7CandidateDisjointOffscreenRaster(IDirect3DDevice9*) noexcept{return false;}
void (*onDepthMaskRead)(IDirect3DDevice9*)=nullptr;
bool LeftDrawMayWriteDepth(IDirect3DDevice9* d){if(onDepthMaskRead){auto cb=onDepthMaskRead;onDepthMaskRead=nullptr;cb(d);}return false;}
bool LeftDrawMayWriteStencil(IDirect3DDevice9*){return false;}
template<class Draw>bool R7TrySceneAuxiliaryRaster(IDirect3DDevice9*,Draw&,bool,HRESULT&,bool&,DWORD,bool,bool,bool,bool,DWORD,float,DWORD,bool){return false;}
bool R7RetireMixedRawMainRaster(IDirect3DDevice9*) noexcept{return false;} // actual mixed graph tested in auxiliary fixture
bool R7RetirePendingRawIndependentGraph(IDirect3DDevice9*,bool=false) noexcept{return false;}
template<class Clear>bool R7TryRawIndependentRaster(IDirect3DDevice9*,Clear&,DWORD,bool,DWORD,float,DWORD,HRESULT&,bool=true){return false;}
template<class Draw>HRESULT R7ExecuteAuxiliaryRaster(IDirect3DDevice9*,Draw& draw,bool,bool){return draw();}
namespace OutRunVR::DinoSidecar {bool ActiveExternalStereoMesh=false;}
struct IDirect3DBaseTexture9;
unsigned mainSamplerOutputFault=0;
template<class Draw>HRESULT R7ExecuteSceneSamplerDraw(IDirect3DDevice9* device,unsigned,Draw& draw,bool&,bool,
    IDirect3DBaseTexture9*,IDirect3DBaseTexture9* const*,unsigned,
    OutRunVR::DinoSidecar::NativeAuxiliaryInputGraph* graph,R7NativeStockSamplerIdentity*,
    bool (*validateOutputs)(void*)=nullptr,void* outputContext=nullptr){
    if(validateOutputs&&!validateOutputs(outputContext))return E_FAIL;
    if(graph)graph->captured=true;
    if(mainSamplerOutputFault==1)device->rt=BackBuffer;
    if(mainSamplerOutputFault==2)device->depth=TrackedDepthStencil;
    if(mainSamplerOutputFault==3)device->aux=&unexpectedAux;
    return draw();
}
 unsigned DirectTransportWidth=800,DirectTransportHeight=600,DirectTransportRingBackpressure=0;
std::uint64_t R7StagedTransportFaultGeneration=0;
bool EnsureDirectTransportResources(IDirect3DDevice9*){return DirectTransportResourcesReady;}
bool FrameIdAtOrAfter(std::uint32_t a,std::uint32_t b){return static_cast<std::int32_t>(a-b)>=0;}
IDirect3DDevice9* R7ExpectedPhysicalPresentDevice=nullptr;
IDirect3DSwapChain9* R7ExpectedPhysicalPresentChain=nullptr;
bool R7ExpectedPresentExSeen=false,R7ExpectedChainPresentSeen=false;
void R7ReportNativePair(const OutRunVR::DinoSidecar::IsolatedVehicleKey&,const char*,HRESULT){}
namespace OutRunVR::State::StateBlockTracker {bool recording=false;bool Recording(){return recording;}bool Reliable(){return true;}}
namespace OutRunVR::GameSemantic {
    unsigned auxSemantic=0,ExternalOverlaySemanticDepth=0;std::uint64_t rawHudGeneration=101;
    enum class RenderScope : std::uint8_t { None,WorldParticle,WorldBillboard,ScreenHud,ScreenOverlay2D,ProjectedWorldMarker2D,ProjectedScreenEffect2D,SkyGlow,SceneEffect };
    enum class ProducerToken : std::uint8_t { None,CarBaseShadow,OutRunHudText,RankMarkerSprani,LensFlareCentre,StageExtensionTime,ResultProgress,DispRankFirst,DispRankClipSprite,RankMarkerClipSprite,RivalMarkerSprani };
    constexpr bool CanReprojectFiniteResultHudPlane(RenderScope s,ProducerToken p){
        return s==RenderScope::ScreenHud&&(p==ProducerToken::StageExtensionTime||p==ProducerToken::ResultProgress);
    }
    struct ProjectedMarkerInfo{bool valid=false;float viewX=0,viewY=0,viewZ=0;bool exactOrdinalEyeCant=false;};
    inline ProjectedMarkerInfo marker{true,1,2,3,false};
    const ProjectedMarkerInfo* CurrentProjectedMarker(){return &marker;}
    const char* Name(ProducerToken){return "mock";}
'''+command+r'''
    PhysicalDrawCommand CapturePhysicalDrawCommand(){
        switch(auxSemantic){
        case 1:return {RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
        case 2:return {RenderScope::ScreenHud,ProducerToken::OutRunHudText};
        case 3:return {RenderScope::ProjectedWorldMarker2D,ProducerToken::RankMarkerSprani,&auxSemantic,1,true};
        case 5:return {RenderScope::ScreenOverlay2D,ProducerToken::None};
        case 6:return {RenderScope::WorldBillboard,ProducerToken::LensFlareCentre,nullptr,0,false,1};
        case 7:return {RenderScope::ScreenHud,ProducerToken::StageExtensionTime};
        case 8:return {RenderScope::ScreenHud,ProducerToken::ResultProgress};
        case 9:return {RenderScope::ScreenHud,ProducerToken::OutRunHudText,&auxSemantic,2,true};
        default:return {};
        }
    }
}
namespace OutRunVR::QuestCockpitV2 {
    bool ExactPassengerRenderActive(){return OutRunVR::GameSemantic::auxSemantic==4;}
}
namespace OutRunVR::DinoSidecar {
    enum class FerrariModelSlot : unsigned char {F50,GenericId};
    struct DashboardTelemetry {float speedKph=0.f,rpm=0.f;std::uint32_t gear=0;bool valid=false;};
    struct MeshDrawReceipt {bool stateMayBeDirty=false;unsigned attemptedMeshes=0,submittedMeshes=0,expectedMeshes=0;};
    bool RuntimeExternalCarAtomicStageReady(){return allowPublication;}
'''
gpu_stub=r'''
    constexpr unsigned MaxGroups=512;
    struct MockGpu {
        unsigned count=3;bool dashboard=false;
        inline static unsigned lateAttachmentFault=0,lateAttachmentDraw=0;
        inline static unsigned materialChecks=0,materialFaultAt=0,materialRetireAt=0,materialRestoreFaultAt=0;
        inline static unsigned materialGraphFaultAt=0;
        inline static bool materialGraphChanged=false;
        bool HasGlassMeshes(){return dashboard?overlayGlass:true;}
        bool SelectionMatches(FerrariModelSlot,unsigned char){return true;}
        bool ReadyForCandidateSeed(IDirect3DDevice9*,FerrariModelSlot,unsigned char) const {return true;}
        bool IsolatedCandidateSeedAdmitted(std::uint64_t epoch) const {return epoch==PresentEpoch&&(dashboard?dashAdmission:bodyAdmission);}
        bool CandidateResourceCurrent(IDirect3DDevice9*,FerrariModelSlot,unsigned char,
            std::uint64_t generation,std::uint64_t epoch)const{
            return generation&&generation==(dashboard?dashGeneration:bodyGeneration)&&IsolatedCandidateSeedAdmitted(epoch);
        }
        unsigned HasEmbeddedSpeedAndRpm(){return 0;}unsigned EmbeddedGearMask(){return 0;}
        bool CollectIsolatedGlass(const D3DMATRIX&,const D3DMATRIX&,const D3DMATRIX&,const DashboardTelemetry&,unsigned,unsigned,GlassDepthItem* out,unsigned capacity,unsigned& n)const{
            if(n==capacity)return false;
            if(!dashboard||overlayGlass)out[n++]={dashboard?MaxGroups:0u,dashboard?2.f:1.f};
            return true;
        }
        GpuDrawResult DrawNativeScene(IDirect3DDevice9* d,const D3DMATRIX&,const D3DMATRIX& view,const D3DMATRIX& projection,const DashboardTelemetry&,unsigned,std::uint64_t,std::uint64_t,unsigned,const IsolatedEyeRaster* raster,IsolatedMeshPass phase=IsolatedMeshPass::All,const IsolatedMeshInterleave* between=nullptr,const IsolatedGlassRun* run=nullptr){
            GpuDrawResult r{};
            const bool right=d->rt==ExternalAtomicCandidates.eyes[1].color;
            if(raster->privateAcEye<2u)assert(raster->privateAcEye==unsigned(right)&&phase!=IsolatedMeshPass::All);
            if(expectAcWorld){
                assert(view.m[3][0]==(right?-.03f:.03f)&&view.m[3][1]==3.f);
            }else assert(view.m[3][0]==(right?0.06f:0.f));
            assert(projection.m[2][0]==(right?1.f:-1.f));
            if(phase==IsolatedMeshPass::GlassOnly)assert(d->vp.Width==800&&d->vp.MinZ==0&&d->scissor.right==800);
            const unsigned draws=run?run->count:phase==IsolatedMeshPass::All?count:
                phase==IsolatedMeshPass::OpaqueOnly?count-1:1;
            for(unsigned i=0;i<draws;++i){
                if(between&&i==draws-1){
                    bool dirty=false;
                    if(!between->draw(between->context,dirty)||dirty){
                        r.receipt.stateMayBeDirty=dirty||!raster->Restorable();return r;
                    }
                }
                assert(stageTagCount<16);
                stageTags[stageTagCount++]=phase==IsolatedMeshPass::GlassOnly?2u:dashboard?1u:(between&&i==draws-1)?2u:0u;
                if(lateAttachmentFault&&rawCalls==lateAttachmentDraw){
                    if(lateAttachmentFault==1)d->scissorReadRt=BackBuffer;
                    if(lateAttachmentFault==2)d->scissorReadDepth=TrackedDepthStencil;
                    if(lateAttachmentFault==3)d->scissorReadAux=&unexpectedAux;
                    if(lateAttachmentFault==4)d->corruptDepthAfterScissor=true;
                    d->scissorReadDelay=1;lateAttachmentFault=0;
                }
                if(materialGraphFaultAt==materialChecks+1){
                    d->onRtRead=+[](IDirect3DDevice9* dev,UINT slot){
                        if(slot==0){dev->onRtRead=nullptr;materialGraphChanged=true;}
                    };
                }
                if(!raster->Current()||FAILED(raster->draw(raster->context,3,1,nullptr,
                    [](void*) noexcept {
                        ++materialChecks;
                        if(materialChecks==materialRetireAt)++dashGeneration;
                        return materialChecks!=materialFaultAt&&!materialGraphChanged;
                    }))) {
                    const bool restorable=raster->Restorable();
                    stateRestoreAttempts+=unsigned(restorable);
                    r.receipt.stateMayBeDirty=!restorable;return r;
                }
            }
            const bool restorable=raster->Restorable();stateRestoreAttempts+=unsigned(restorable);
            r.receipt.stateMayBeDirty=(dashboard&&overlayDirty)||!restorable||
                (materialRestoreFaultAt&&materialChecks==materialRestoreFaultAt);
            r.isolatedEyeComplete=!r.receipt.stateMayBeDirty&&raster->Current();
            return r;
        }
    };
    MockGpu& GlobalGpu(){static MockGpu g{3,false};return g;}
    MockGpu& GlobalDashboardGpu(){static MockGpu g{2,true};return g;}
}
OutRunVR::DinoSidecar::IsolatedVehicleKey R7StagedVehicle{},R7NativeCompletedVehicle{};
OutRunVRRenderer::LatchedStereoFrame R7StagedVehicleStereo{};
UINT R7StagedVehicleTargets=0;
OutRunVR::DinoSidecar::AcSceneWitness R7AcSeedOwner{};
OutRunVR::DinoSidecar::ExternalVehicleStageInput R7NativePublicationInput{};
OutRunVR::DinoSidecar::NativeVehicleStageRaster R7NativePublicationRaster{};
'''
publisher=r'''
using LONG=std::int32_t;
struct LARGE_INTEGER {std::int64_t QuadPart=0;};
LONG InterlockedIncrement(volatile LONG* p){return ++*p;}
void MemoryBarrier(){}
void QueryPerformanceCounter(LARGE_INTEGER* p){p->QuadPart=42;}
std::uint32_t GetCurrentProcessId(){return 123;}
OutRunVR::SharedRenderFrameRing testRing{},otherRing{};
auto* RenderFrameRing=&testRing;
bool RenderFrameRingClaimed=true;
std::uint32_t RenderFrameRunGeneration=17,DirectTransportFormat=21;
bool EnsureRenderFrameState(){return RenderFrameRingClaimed;}
unsigned descriptorCalls=0,descriptorRevocation=0,descriptorFault=0;
void WriteGameBuildTag(OutRunVR::SharedRenderFrameState&){}
void WriteGameMirrorClientRect(OutRunVR::SharedRenderFrameState&){
    ++descriptorCalls;
    if(descriptorRevocation==descriptorCalls)++bodyGeneration;
    if(descriptorFault==1)++DirectTransportGeneration;
    if(descriptorFault==2)RenderFrameRing=&otherRing;
    if(descriptorFault==3)RenderFrameRing->publishSequence+=2;
    if(descriptorFault==4)R7InvalidateSealedContent();
    if(descriptorFault==5)++DirectTransportWidth;
    if(descriptorFault==6)++DirectTransportFormat;
}
namespace OutRunVRRenderer {unsigned GetActiveCadenceRequestId() noexcept{return 0;}}
namespace OutRunVR::Pacing {bool Enabled(){return false;}void StampPublished(SharedRenderFrameState&,std::int64_t,bool){}}
std::atomic<bool> R13OverlayReady{true};
struct LowerResolve {template<class T>T call(IDirect3DDevice9*,std::uint32_t){return false;}} R13ResolveDirectHook;
bool R13DirectCopyPathRejected=false,R13FirstSafeAckBlockLogged=false;
HRESULT R13DirectCopyRejectHr=0;
unsigned R13SafeAckBackpressure=0;
struct R13GpuCompletionSnapshot {std::uint32_t completedFrameId[OutRunVR::RenderFrameRingSize]{};};
unsigned ackReads=0,ackFault=0;std::uint32_t ackFrame[OutRunVR::RenderFrameRingSize]{};
bool R13ReadGpuCompletionSnapshotWithRebind(R13GpuCompletionSnapshot& s){++ackReads;
 if(ackFault==1)return false;
 if(ackFault==2)++DirectTransportGeneration;
 if(ackFault==3)DirectTransportSlots[1].frameId=42;
 for(unsigned i=0;i<OutRunVR::RenderFrameRingSize;++i){s.completedFrameId[i]=ackFrame[i];}return true;}
namespace spdlog {template<class... T>void warn(const char*,T...){} template<class... T>void info(const char*,T...){}}
struct R29OwnerDirectTransportCopyResult {HRESULT hr;bool copyFailed;};
'''
r22_restore_support=r'''
constexpr DWORD D3DRS_SCISSORTESTENABLE=174;
struct R22ScissorSnapshot{D3DVIEWPORT9 viewport{};RECT rect{};DWORD enabled=1;bool viewportValid=false,rectValid=false,enableValid=false;bool Valid()const{return viewportValid&&rectValid&&enableValid;}};
R22ScissorSnapshot R22GameScissor{};
unsigned R22InternalReplayDepth=0;std::uint64_t R22ReplayGeneration=0;
std::pair<std::uint64_t,std::uint64_t> R22ReplayFrame{};
bool R22InternalViewportTouched=false,R22InternalRasterTouched=false,R9MonoBackupGap=false;
bool R22CaptureGameScissor(IDirect3DDevice9*,R22ScissorSnapshot&) noexcept;
bool R22SnapshotShadowedGameState(IDirect3DDevice9* d,R22ScissorSnapshot& out){return R22CaptureGameScissor(d,out);}
struct R22ViewportHook{explicit operator bool()const{return true;}template<class T>T stdcall(IDirect3DDevice9* d,const D3DVIEWPORT9* vp){return d->SetViewport(vp);}} R22SetViewportHook;
void R20CancelInitialSeed(IDirect3DDevice9*){}
'''
clear_support=r'''
struct D3DRECT{LONG x1,y1,x2,y2;};
constexpr HRESULT D3D_OK=S_OK;
bool StereoWanted(){return true;}
bool EnsureStereoResources(IDirect3DDevice9*,bool* retired){*retired=false;return true;}
bool SurfaceHasStencil(IDirect3DSurface9*){return false;}
bool ClearCoversStereoBackbuffer(IDirect3DDevice9*,DWORD,const D3DRECT*){return true;}
void RecordFullMainDepthClear(IDirect3DDevice9*,DWORD,const D3DRECT*,DWORD,float,DWORD){}
template<class Draw,class Deferred>bool R7TryDeferredRetainedColorClear(IDirect3DDevice9*,DWORD,const D3DRECT*,DWORD,Draw&,HRESULT&,bool&,Deferred,D3DCOLOR,float,DWORD){return false;}
template<class Draw,class Deferred>HRESULT R7ExecuteAuxiliaryClear(IDirect3DDevice9*,DWORD,const D3DRECT*,DWORD,Draw& draw,Deferred,D3DCOLOR,float,DWORD){return draw();}
template<class Draw>bool R7TrySceneAuxiliaryRaster(IDirect3DDevice9*,Draw&,bool,HRESULT&,bool&,DWORD,bool,bool,bool,bool,D3DCOLOR,float,DWORD){return false;}
R7CandidateSeedResult R7BeginExternalAtomicResourceTransaction(IDirect3DDevice9*,const D3DVIEWPORT9&,DWORD,D3DCOLOR,float,DWORD){assert(false);return R7CandidateSeedResult::Unavailable;}
struct UpperClearHook{
 unsigned privateCalls=0,stockCalls=0;bool failPrivateRight=false,mutateStockRight=false,retireRight=false,dirtyPrivateLeft=false;
 RECT expected{};bool exactClip=true;
 template<class H>H stdcall(IDirect3DDevice9* d,DWORD,const D3DRECT*,DWORD flags,D3DCOLOR color,float,DWORD){
  assert(flags&&!(flags&~(D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL)));
  assert(d->depth||flags==D3DCLEAR_TARGET);
  bool candidate=d->rt==ExternalAtomicCandidates.eyes[0].color||d->rt==ExternalAtomicCandidates.eyes[1].color;
  bool right=d->rt==RightEyeSurface||d->rt==ExternalAtomicCandidates.eyes[1].color;
  assert(d->rt&&(!exactClip||std::memcmp(&d->scissor,&expected,sizeof(expected))==0));
  if(candidate){++privateCalls;if(right&&failPrivateRight)return E_FAIL;
   if(!right&&dirtyPrivateLeft)d->clipSetFail=true;
  }else{++stockCalls;}
  if(flags&D3DCLEAR_TARGET)d->rt->pixels=color;
  if(flags&(D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL))++d->depth->draws;
  if(!candidate&&right&&mutateStockRight)--d->scissor.right;
  if(candidate&&right&&retireRight){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;return E_FAIL;}
  return S_OK;
 }
} ClearHook;
''' 
r32_restore_support=r'''
constexpr UINT R30SupportWvpFirstRegister=64,R30SupportWvpRegisterCount=4;
HRESULT R30SupportCallOriginalSetRenderTarget(IDirect3DDevice9* d,DWORD i,IDirect3DSurface9* s){return R29OwnerCallOriginalSetRenderTarget(d,i,s);}
HRESULT R30SupportCallOriginalSetDepthStencilSurface(IDirect3DDevice9* d,IDirect3DSurface9* s){return R29OwnerCallOriginalSetDepthStencilSurface(d,s);}
bool r32BatchFail=false;
bool R32SetWvpBatch(IDirect3DDevice9* d,const float* c){if(r32BatchFail)return false;std::memcpy(d->wvp,c,sizeof(d->wvp));if(d->onWvpWrite)d->onWvpWrite(d);return true;}
'''
r32_support=r'''
std::uint32_t R32DirectHostPid=12,R32DirectHostLuidLow=3,R32DirectHostLuidHigh=4;
bool R32DirectCopyPathRejected=false,R32FirstDirectCopyRejectLogged=false;
HRESULT R32DirectCopyRejectHr=0;
unsigned R32PendingFenceErrors=0;
bool R32EnsureDirectResources(IDirect3DDevice9*){return DirectTransportResourcesReady;}
bool R30SupportOverlayReadyForTransport(){return true;}
std::uint64_t R30SupportPresentEpoch(){return PresentEpoch;}
bool R30SupportDirectTransportResourcesReady(){return DirectTransportResourcesReady;}
bool R30SupportGetDirectTransportStamp(std::uint32_t& g,std::uint64_t& b){return R29OwnerGetDirectTransportStamp(g,b);}
struct R30SupportDirectTransportSlotPublication{bool published=false;std::uint32_t frameId=0;};
R30SupportDirectTransportSlotPublication R30SupportGetDirectTransportSlotPublication(unsigned i){auto& s=DirectTransportSlots[i];return {s.published,s.frameId};}
struct R30SupportGpuCompletionSnapshot {std::uint32_t completedFrameId[OutRunVR::RenderFrameRingSize]{};};
bool R30SupportTryGetGpuCompletionSnapshot(R30SupportGpuCompletionSnapshot& out){R13GpuCompletionSnapshot s{};if(!R13ReadGpuCompletionSnapshotWithRebind(s))return false;for(unsigned i=0;i<OutRunVR::RenderFrameRingSize;++i)out.completedFrameId[i]=s.completedFrameId[i];return true;}
bool R30SupportFrameIdAtOrAfter(std::uint32_t a,std::uint32_t b){return FrameIdAtOrAfter(a,b);}
HRESULT R30SupportPollDirectTransportSlotProducer(unsigned i){return R29OwnerPollDirectTransportSlotProducer(i);}
void R30SupportNoteSafeAckBackpressure(){}
void R30SupportNoteDirectTransportRingBackpressure(){}
struct R30SupportDirectTransportSourceSurfaces{IDirect3DSurface9 *left=nullptr,*right=nullptr;};
bool R30SupportTryGetDirectTransportSourceSurfaces(R30SupportDirectTransportSourceSurfaces& out){out={BackBuffer,RightEyeSurface};return true;}
void R30SupportRetireDirectTransportSlotPublication(unsigned i){auto& s=DirectTransportSlots[i];s.published=false;s.frameId=0;}
using R30SupportDirectTransportCopyResult=R29OwnerDirectTransportCopyResult;
R30SupportDirectTransportCopyResult R30SupportCopyDirectTransportEyesAndIssueFence(IDirect3DDevice9* d,unsigned i,const R30SupportDirectTransportSourceSurfaces& source){return R29OwnerCopyDirectTransportEyesAndIssueFence(d,i,source.left,source.right);}
R30SupportDirectTransportCopyResult R30SupportSubmitDirectTransportFrame(IDirect3DDevice9* d,unsigned i,unsigned frame,std::uint32_t g,std::uint64_t e,std::uint64_t b,bool pub,unsigned prior,const R30SupportDirectTransportSourceSurfaces& src){return R29OwnerSubmitDirectTransportFrame(d,i,frame,g,e,b,pub,prior,src.left,src.right);}
bool R30SupportTelemetryEnabled(){return false;}
void R30SupportMarkDirectTransportSlotPending(unsigned i,unsigned frame){auto& s=DirectTransportSlots[i];s.producerPending=true;s.frameId=s.pendingFrameId=frame;}
void R30SupportSetActiveDirectTransportSlot(unsigned i){ActiveDirectTransportSlot=i;}
'''
upper_support=r'''
#include "src/vr/d3d9/stereo_completion_gate.hpp"
#include "src/vr/d3d9/r30_state_restore_result.hpp"
unsigned upperFault=0,upperStable=0,upperPair=0,upperStock=0,upperPrivate=0,upperRoute=0;
std::array<unsigned,5> upperRetiredWrites{};
void UpperRetire(){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
void UpperRetireDraw(IDirect3DDevice9* d){upperRetiredWrites={d->rtWrites,d->depthWrites,d->viewportWrites,d->wvpWrites,d->scissorWrites};UpperRetire();}
namespace OutRunVRRenderer {
    const LatchedStereoFrame* GetLatchedStereoFrameView() noexcept{return &FrameStereoMetadata;}
    std::uint64_t mockPoseEpoch=1;
    std::uint64_t GetCurrentLatchedPoseEpoch(){return mockPoseEpoch;}
}
namespace OutRunVR::DinoSidecar {
    void RecordExternalStereoMeshPair(bool l,bool r,bool restored,unsigned,bool,bool,bool){if(l&&r&&restored)++upperPair;}
}
struct R32ReviewOwnedResult{bool owned=false;HRESULT hr=S_OK;};
struct R32ReviewFastWorldConstants{float originalConstants[16]{},eyeConstants[2][16]{};unsigned poseSequence=0;};
using R31SupportFastWorldConstants=R32ReviewFastWorldConstants;
bool useActualR31=false;
bool R31BuildFastWorldConstants(IDirect3DDevice9*,const OutRunVRRenderer::LatchedStereoFrame&,R31SupportFastWorldConstants&) noexcept;
bool R32ReviewStableStereoBase(IDirect3DDevice9*){return true;}
bool R33TelemetryEnabled(){return false;}
bool R32ReviewIsGameDevice(IDirect3DDevice9*){return true;}
bool R32ReviewInternalStereoPass(){return InternalStereoPass;}
bool R32ReviewTargetIsBackBuffer(){return true;}
void R32ReviewNoteDispatchUnstable(){}
bool R32ReviewFragileEffectCached(IDirect3DDevice9*,bool& f){f=false;return true;}
bool R32ReviewEffectIsFragileLive(IDirect3DDevice9*,bool& f){f=false;return true;}
void R32ReviewNoteDispatchFragile(){}
bool R32ReviewEnsureStereoResources(IDirect3DDevice9*){return true;}
bool R33PrepareRightDepthStereo(IDirect3DDevice9*,bool& f){f=false;return true;}
unsigned R32ReviewFrameStereoPoseSequence(){return FrameStereoPoseSequence;}
bool R32ReviewBuildFastWorldConstants(IDirect3DDevice9* d,const OutRunVRRenderer::LatchedStereoFrame& p,R32ReviewFastWorldConstants& c){
    if(useActualR31)return R31BuildFastWorldConstants(d,p,c);
    c.poseSequence=p.poseSequence;std::memcpy(c.originalConstants,d->wvp,sizeof(d->wvp));
    c.eyeConstants[0][0]=1;c.eyeConstants[1][0]=2;
    if(upperFault==5)UpperRetire();
    if(upperFault==41){++OutRunVRRenderer::LastVerifiedWvpGeneration;d->wvp[0]=77;}
    return true;
}
bool R32ReviewGetSavedViewport(IDirect3DDevice9* d,D3DVIEWPORT9& vp){return SUCCEEDED(d->GetViewport(&vp));}
bool R33GetWriteFlags(IDirect3DDevice9*,bool& d,bool& s){d=s=false;if(upperFault==4)UpperRetire();return true;}
IDirect3DSurface9* R32ReviewTrackedRenderTarget(){return TrackedRenderTarget;}
IDirect3DSurface9* R32ReviewTrackedDepthStencil(){return TrackedDepthStencil;}
IDirect3DSurface9* R32ReviewRightEyeSurface(){return RightEyeSurface;}
IDirect3DSurface9* R32ReviewRightEyeDepth(){return RightEyeDepth;}
using R32ReviewInternalStereoPassScope=InternalPassScope;
bool R32ReviewSetWvpBatch(IDirect3DDevice9* d,const float* c){return R32SetWvpBatch(d,c);}
bool R32ReviewRestoreWvp(IDirect3DDevice9* d,const float* c,const R29OwnerEyeScope& s){return R32RestoreWvp(d,c,s);}
bool R32ReviewRestoreRightPassState(IDirect3DDevice9* d,IDirect3DSurface9* rt,IDirect3DSurface9* z,const D3DVIEWPORT9& vp,const float* c,bool w,bool dl,bool sv,const R29OwnerEyeScope& s){return R32RestoreRightPassState(d,rt,z,vp,c,w,dl,sv,s);}
void R32ReviewMarkFrameRightDrawFailed(){FrameRightDrawFailed=true;}
void R32ReviewReportStereoFailure(OutRunVR::StereoFailureReason,const char*,HRESULT=S_OK){}
void R32ReviewNoteRestoreFailure(const char*){++restoreErrors;}
void R32ReviewArmStereoRecoverySafety(){FrameStereoIncomplete=true;}
void R32ReviewNoteStereoDrawWithoutMonoBackup(){}
void R32ReviewNoteMainDepthContentWrite(){}
void R33InvalidateRightForLeftWrite(bool,bool){}
bool R33SavedTargetResetViewportMatches(IDirect3DSurface9*,const D3DVIEWPORT9&){return false;}
bool R33TargetResetViewportMatches(IDirect3DSurface9*,const D3DVIEWPORT9&){return false;}
HRESULT R32ReviewSetRenderTarget(IDirect3DDevice9* d,DWORD i,IDirect3DSurface9* s){return R29OwnerCallOriginalSetRenderTarget(d,i,s);}
HRESULT R32ReviewSetDepthStencilSurface(IDirect3DDevice9* d,IDirect3DSurface9* s){return R29OwnerCallOriginalSetDepthStencilSurface(d,s);}
void R32ReviewRecordWorldStereoDuplicate(unsigned,const OutRunVRRenderer::LatchedStereoFrame&){}
void R32ReviewNoteStableTwoEyeDraw(){++upperStable;}
void R32ReviewNoteDispatchFastWorld(){}

using R30ScopedInternalPass=InternalPassScope;
struct R30XyzrhwState{bool worldEffect=true,projectedWorldMarker=false;D3DVIEWPORT9 viewport{};OutRunVRRenderer::LatchedStereoFrame stereo{};};
namespace OutRunVR::GameSemantic {
    bool IsSkyGlowPreHudBoundary(RenderScope){return false;}
    RenderScope EffectiveScope(){return CapturePhysicalDrawCommand().scope;}
}
''' + hud_proofs + r'''
namespace OutRunVR::UniversalTrace {struct ScopedDraw{static void RecordR30EyePair(bool,bool,bool){} static void RecordR33EyePair(bool,bool,bool){}};}
void R30CaptureSkyGlowSceneBeforeHud(IDirect3DDevice9*){}
bool R30CaptureProjectedRankPhysicalSource(IDirect3DDevice9*,OutRunVR::RankMarker::PhysicalRankSource&) noexcept;
bool R30CaptureStagePhysicalSource(OutRunVR::StageExtensionPhysical::Source& s){
    const auto c=OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
    s={c.scope,c.producer,c.queued,c.queueNode,c.queueEpoch,1,40,100,3,OutRunVR::GameSemantic::rawHudGeneration,39};
    return OutRunVR::StageExtensionPhysical::IsValid(s);
}
bool R30CaptureGoalPhysicalSource(OutRunVR::GoalPhysical::Source&){return true;}
std::uint64_t mockTopDraw=40;
std::uint64_t R29OwnerTopLevelDrawSerial(){return mockTopDraw;}
void R29OwnerNoteStereoDrawWithoutMonoBackup(){}
bool R29OwnerLeftDrawMayWriteDepth(IDirect3DDevice9* d){return LeftDrawMayWriteDepth(d);}
bool R29OwnerLeftDrawMayWriteStencil(IDirect3DDevice9* d){return LeftDrawMayWriteStencil(d);}
void R29OwnerNoteMainDepthContentWrite(){}
void R29OwnerMarkRightDrawFailed(){FrameRightDrawFailed=true;}
void R29OwnerInvalidateRightDepthStencilIfLeftMayWrite(IDirect3DDevice9*){}
void R29OwnerReportStereoFailure(OutRunVR::StereoFailureReason,const char*,HRESULT=S_OK){}
void R29OwnerArmMonoSafety(){FrameStereoIncomplete=true;}
void R29OwnerNoteRestoreFailure(const char*){++restoreErrors;}
bool R29OwnerTryGetTrackedViewport(D3DVIEWPORT9&){return false;}
struct UpperFrameSnapshot{IDirect3DSurface9 *trackedDepthStencil,*rightEyeSurface,*rightEyeDepth;
    bool rightDepthSynchronized=true,rightStencilSynchronized=true;
    unsigned poseSequence=7,width=800,height=600;
    bool rightDrawFailed=false,stereoIncomplete=false;
};
UpperFrameSnapshot R29OwnerCaptureFrameSnapshot(){return {TrackedDepthStencil,RightEyeSurface,RightEyeDepth};}
IDirect3DSurface9* R29OwnerBorrowTrackedRenderTarget(){return TrackedRenderTarget;}
void R29OwnerNoteStableTwoEyeDraw(){++upperStable;}
void R29OwnerRecordXyzrhwWorldStereoDuplicate(unsigned,const OutRunVRRenderer::LatchedStereoFrame&){}
void R29OwnerRecordHudStereoDuplicate(){}
unsigned R30XyzrhwWorldEffectDraws=0,R30XyzrhwHudDraws=0;
bool R30FirstXyzrhwWorldLogged=false,R30FirstXyzrhwHudLogged=false;
void R30RecordTelemetryCounter(unsigned& c){++c;}
#include "src/vr/game/stereo_lower_draw_result.hpp"
#include "src/vr/d3d9/f11_screen_2d.hpp"
namespace OutRunVRRenderer {
    bool GetLatchedStereoFrame(LatchedStereoFrame& out){out=FrameStereoMetadata;return out.valid;}
    bool LastGameWvpWriteValid=true,LastVerifiedWvpValid=true;
    std::uint64_t& LastGameWvpWriteSerial=OutRunVR::GameSemantic::rawHudGeneration;
    std::uint64_t LastGameWvpTopLevelDrawSerial=39,LastGameWvpShaderSerial=3,rawPoseEpoch=1;
    std::uintptr_t LastGameWvpShaderIdentity=100;
    float LastRawGameWvpWrite[16]{},LastVerifiedWvp[16]{};
    std::uint32_t LastVerifiedWvpGeneration=1,LastVerifiedWvpPoseSequence=7;
    std::uintptr_t LastVerifiedShaderIdentity=100;
    std::uint64_t LastVerifiedShaderSerial=3;
    std::uint64_t GetLastGameWvpPoseEpoch(){return LastGameWvpWriteValid?rawPoseEpoch:0;}
    std::uint64_t GetLastGameWvpLensCentreCallEpoch(){return 1;}
''' + verified_stamp + raw_stamp + r'''
    bool GetLastGameWvpSemanticProvenance(OutRunVR::GameSemantic::RenderScope& scope,
      std::uint64_t& epoch,const void*& node,OutRunVR::GameSemantic::ProducerToken& producer){
        auto c=OutRunVR::GameSemantic::CapturePhysicalDrawCommand();
        scope=c.scope;epoch=c.queueEpoch;node=c.queueNode;producer=c.producer;return true;}
    bool GetLastGameWvpProjectedMarker(OutRunVR::GameSemantic::ProjectedMarkerInfo& out){out=OutRunVR::GameSemantic::marker;return true;}
}
std::uintptr_t R29OwnerCurrentVertexShaderIdentity(){return OutRunVR::GameSemantic::ExternalOverlaySemanticDepth?0:100;}
bool R29OwnerCurrentShaderEpoch(std::uintptr_t& shader,std::uint64_t& epoch){shader=R29OwnerCurrentVertexShaderIdentity();epoch=3;return shader!=0;}
bool R29OwnerStableStereoBase(IDirect3DDevice9*){return true;}
bool R29OwnerEnsureStereoResources(IDirect3DDevice9*){return true;}
bool R29OwnerTryBootstrapRightDepth(IDirect3DDevice9*,bool* f){*f=false;return true;}
bool R29OwnerDepthTestActive(IDirect3DDevice9*){return false;}
bool R29OwnerStencilTestActive(IDirect3DDevice9*){return false;}
bool R29OwnerSetWvpOneRegisterAtATime(IDirect3DDevice9* d,const float* c){
    for(unsigned i=0;i<4;++i)if(FAILED(d->SetVertexShaderConstantF(64+i,c+4*i,1)))return false;
    return true;}
IDirect3DSurface9* R29OwnerBorrowTrackedDepthStencil(){return TrackedDepthStencil;}
bool R29OwnerMatrixFinite(const D3DMATRIX& m){return MatrixFinite(m);}
D3DMATRIX R29OwnerMultiplyMatrix(const D3DMATRIX& a,const D3DMATRIX& b){return MultiplyMatrix(a,b);}
D3DMATRIX R29OwnerIdentityMatrix(){D3DMATRIX a{};for(unsigned i=0;i<4;++i)a.m[i][i]=1;return a;}
enum class R30ScreenSpaceKind {None,Hud2D,FlatPerspectiveEffect,ExactLensCentreWorld,ExactCarBaseShadowWorld,ProjectedWorldMarker2D};
enum class R32ReviewScreenSpaceKind {None,Hud2D,FlatPerspectiveEffect,ExactLensCentreWorld,ExactCarBaseShadowWorld,ProjectedWorldMarker2D};
R30ScreenSpaceKind R30ClassifyScreenSpacePass(IDirect3DDevice9*){
    switch(OutRunVR::GameSemantic::auxSemantic){
        case 6:return R30ScreenSpaceKind::ExactLensCentreWorld;
        case 1:return R30ScreenSpaceKind::ExactCarBaseShadowWorld;
        case 3:return R30ScreenSpaceKind::ProjectedWorldMarker2D;
        default:return R30ScreenSpaceKind::Hud2D;
    }
}
bool R30BuildScreenSpaceEyeConstants(IDirect3DDevice9* d,const OutRunVRRenderer::LatchedStereoFrame&,R30ScreenSpaceKind,float* original,float (&eyes)[2][16],float*,float*){
    std::memcpy(original,d->wvp,sizeof(d->wvp));eyes[0][0]=1;eyes[1][0]=2;
    if(upperFault==41){++OutRunVR::GameSemantic::rawHudGeneration;d->wvp[0]=77;}
    if(upperFault==42)OutRunVR::GameSemantic::marker.exactOrdinalEyeCant=!OutRunVR::GameSemantic::marker.exactOrdinalEyeCant;
    return true;}
bool R32ReviewBuildScreenSpaceEyeConstants(IDirect3DDevice9* d,const OutRunVRRenderer::LatchedStereoFrame& s,R32ReviewScreenSpaceKind,float* original,float (&eyes)[2][16],float* scale,float* offset){
    return R30BuildScreenSpaceEyeConstants(d,s,R30ScreenSpaceKind::Hud2D,original,eyes,scale,offset);}
''' + exact_capture + r'''
float R30HudScaleValue(){return 1;}
float R30HudAspectCompensation(const OutRunVRRenderer::LatchedStereoFrame&,unsigned,unsigned){return 1;}
bool R30FirstScreenSpaceLogged=false,R30FirstFlatPerspectiveLogged=false;
unsigned R30ScreenSpaceBuildFailures=0,R30ScreenSpaceFovDraws=0;
void R32ReviewDiscardUnreliableDrawCaches(){}
std::uintptr_t R32ReviewCurrentVertexShaderIdentity(){return R29OwnerCurrentVertexShaderIdentity();}
bool R32ReviewLiveVertexShaderMatches(IDirect3DDevice9*,std::uintptr_t){return true;}
void R32ReviewRecordHudStereoDuplicate(){}
void R32ReviewNoteScreenSpaceFovDraw(){}
void R32ReviewNoteDispatchHud(){}
HRESULT R29OwnerCallRawDrawIndexedPrimitive(IDirect3DDevice9* d,D3DPRIMITIVETYPE,INT,UINT,UINT,UINT,UINT){
    return R30SafeCandidateRaw(d,[&](){
        bool right=d->rt==RightEyeSurface||d->rt==ExternalAtomicCandidates.eyes[1].color;
        if(d->rt==BackBuffer||d->rt==RightEyeSurface){
            ++upperStock;
            if(upperFault==2&&right){d->projectionReadMismatch=true;}
            if(upperFault==3&&!right){d->rt=RightEyeSurface;}
            if(upperFault==4&&!right)UpperRetire();
            if(upperFault==5&&right)return E_FAIL;
            if(upperFault==6&&right)d->projectionNoOpAt=d->projectionWrites+1;
        }else ++upperPrivate;
        return S_OK;
    },{OutRunVR::DinoSidecar::NativeAuxiliaryRasterKind::Indexed,{4,0,0,4,0,2}});
}

using R29OwnerVoidCallback=void(*)(void*) noexcept;
using R29OwnerHResultCallback=HRESULT(*)(void*) noexcept;
void R22FailClosedReplayState(IDirect3DDevice9*,const char*) noexcept {}
'''
cases=r'''
using namespace OutRunVR::DinoSidecar;
struct Fixture {
    IDirect3DDevice9 d;IDirect3DSurface9 stock[2],stockZ[2],priv[2],privZ[2],output[2],reserveOutput[2];Event event,reserveEvent;
    DirectTransportSlot& slot=DirectTransportSlots[0];
    ExternalVehicleStageInput input{};
    Fixture(){
        mockTopDraw=40;OutRunVR::GameSemantic::rawHudGeneration=101;
        OutRunVR::GameSemantic::marker={true,1,2,3,false};
        OutRunVRRenderer::LastGameWvpWriteValid=OutRunVRRenderer::LastVerifiedWvpValid=true;
        OutRunVRRenderer::LastVerifiedWvpGeneration=1;
        OutRunVRRenderer::LastVerifiedWvpPoseSequence=7;
        OutRunVRRenderer::mockPoseEpoch=OutRunVRRenderer::rawPoseEpoch=1;
        DirectTransportSlots={};slot={&output[0],&output[1],&event,false,false};ActiveDirectTransportSlot=0;
        DirectTransportSlots[2].atomicCopyQuarantined=DirectTransportSlots[3].atomicCopyQuarantined=true;
        testRing={};otherRing={};RenderFrameRing=&testRing;RenderFrameRingClaimed=true;
        testRing.clientPid=123;testRing.reserved0=RenderFrameRunGeneration;
        DirectTransportWidth=800;DirectTransportHeight=600;DirectTransportFormat=21;
        descriptorFault=0;R13DirectCopyPathRejected=R32DirectCopyPathRejected=false;
        ackReads=ackFault=0;for(auto& x:ackFrame)x=0;
        R7AtomicReserveAckReader.store(R13ReadAtomicReserveAcks);R13OverlayReady.store(true);
        slot.leftHandle=&output[0];slot.rightHandle=&output[1];
        auto& backup=DirectTransportSlots[1];backup.leftSurface=&reserveOutput[0];backup.rightSurface=&reserveOutput[1];
        backup.leftHandle=&reserveOutput[0];backup.rightHandle=&reserveOutput[1];backup.fence=&reserveEvent;
        R7AcSeedOwner={};expectAcWorld=false;
        ExternalAtomicCandidates={};ExternalAtomicCandidates.device=&d;
        for(unsigned i=0;i<2;++i){
            ExternalAtomicCandidates.eyes[i]={&priv[i],&privZ[i]};
            ExternalAtomicCandidates.provenLiveColor[i]=&stock[i];
            ExternalAtomicCandidates.provenLiveDepth[i]=&stockZ[i];
            ExternalAtomicCandidates.provenLiveLeases[i]={&stock[i],&stockZ[i]};
            stock[i].pixels=1;priv[i].pixels=2;
            for(unsigned j=0;j<16;++j)nativeEyes[i][j]=0.f;
            for(unsigned j=0;j<4;++j)nativeEyes[i][j*5]=1.f;
        }
        for(unsigned j=0;j<4;++j){input.world.m[j][j]=1;input.centerView.m[j][j]=1;input.centerProjection.m[j][j]=1;}
        nativeEyes[1][12]=0.06f;nativeEyesAvailable=true;
        BackBuffer=TrackedRenderTarget=d.rt=&stock[0];TrackedDepthStencil=d.depth=&stockZ[0];
        R9MainDepthIdentity=&stockZ[0];R9DeferredDepthIdentity=nullptr;
        R9MainDepthKnown=true;R9DeferredDepth=R9ExpectMainDepthAfterReset=false;
        R9DepthCalls=R9NullDepthBinds=R9MainDepthRestores=R9TransientDepthBinds=0;
        RightEyeSurface=&stock[1];RightEyeDepth=&stockZ[1];
        PresentEpoch=ExternalAtomicReplayEpoch=9;R7CandidateBoundarySerial=0;FrameStereoPoseSequence=7;R7StagedVehicle={};R7StagedVehicleStereo={};R7StagedVehicleTargets=0;
        FrameStereoIncomplete=FrameRightDrawFailed=R7CandidateResetInFlight=InternalStereoPass=R7VehicleStageInFlight=R7NativeFinishInFlight=false;
        ActiveOcclusionQueries=0;OcclusionQueryTrackingUnavailable=false;
        OutRunVR::State::StateBlockTracker::recording=false;
        FrameStereoMetadata={};FrameStereoMetadata.valid=true;FrameStereoMetadata.poseSequence=7;FrameStereoMetadata.eyeFov[0].angleLeft=-1;FrameStereoMetadata.eyeFov[1].angleLeft=1;DirectTransportResourcesReady=true;
        rawCalls=rawFail=rawReset=rawPresent=copyCalls=copyFail=copyFailSecond=fenceCalls=fenceRevoke=restoreErrors=auxAt=viewportAt=scissorAt=0;restoreMismatch=false;
        onFenceRelease=nullptr;
        fencePolls=pollFault=DirectTransportFenceTimeouts=issueFailAt=copyMutationAt=copyResetAt=descriptorCalls=descriptorRevocation=0;
        probeCurrent=true;copyProbeLossAt=0;
        onFencePoll=nullptr;copyStereoDriftAt=0;
        rawMutationAt=auxRestoreCalls=rawFovDriftAt=rawWriterAt=0;auxRestoreFail=lateRestoreAux=false;
        rawSuccessor=rawSuccessorFault=rawSuccessorEpoch=stateRestoreAttempts=0;
        rawSuccessorAdmitted=true;
        R7SubmittedRasterEpoch=R7SubmittedRasterSerial=R7AuxiliaryContentSerial=0;fakeTicks=0;DirectTransportGeneration=4;R7StagedTransportFaultGeneration=0;
        nativeValid=allowPublication=publishValid=bodyAdmission=dashAdmission=true;overlayDirty=overlayGlass=false;stageTagCount=0;R7NativePublicationInput={};R7NativePublicationRaster={};
        GlobalGpu().materialChecks=GlobalGpu().materialFaultAt=GlobalGpu().materialRetireAt=GlobalGpu().materialRestoreFaultAt=0;
        GlobalGpu().materialGraphFaultAt=0;GlobalGpu().materialGraphChanged=false;
        NativeVehicleModelEdgesReady=true;NativeVehiclePmtConsumerReady=true;R7NativeCompletedVehicle={};
        bodyGeneration=dashGeneration=1;rawAssetRetire=copyAssetRetire=0;retireDashboard=false;
        input.nativeFrame=12;input.pose=7;input.player=55;input.includeDashboard=true;
        input.bodyGeneration=bodyGeneration;input.dashboardGeneration=dashGeneration;
        input.nativeCurrent=[](const ExternalVehicleStageInput&) noexcept {return nativeValid;};
        input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {return publishValid;};
    }
    IsolatedStageResult Stage(){
        // This stage-only fixture synthesizes the native completion receipt
        // for transport tests. Pin the same pre-stage attachment witness
        // used by native admission; never fabricate a successor witness.
        const IsolatedVehicleKey key{ExternalAtomicCandidates.generation,R7CandidateBoundarySerial,
            PresentEpoch,input.nativeFrame,input.pose,input.player};
        const auto witness=R7VehicleStagePairWitness::Capture(&d,key);
        const auto r=StageExternalVehiclePair(&d,input);
        R7NativeCompletedVehicle=(r==IsolatedStageResult::Complete&&allowPublication)?R7StagedVehicle:IsolatedVehicleKey{};
        if(R7NativeCompletedVehicle.Same(key))R7NativeOrderedPair=witness;
        R7NativePublicationInput=input;
        R7NativePublicationRaster=NativeVehicleStageRaster::Capture(input);
        return r;
    }
    IsolatedStageResult NativeStage(unsigned fault=0){
        NativeVehicleStockReplay receipt{};
        if(!BeginNativeVehicleReplacement(&d,input,receipt))return IsolatedStageResult::Unavailable;
        receipt.model=2;
        {
            ScopedNativeVehicleStockReplay owner(receipt);
            for(unsigned group=1;group<=3;++group){
                receipt.Open(true);
                {
                    ScopedNativeVehiclePhysical p(receipt.OwnsObject(0x30000u|(group==1?0x11u:group==2?0u:1u))&&!(fault==1&&group==2));
                    for(unsigned eye=0;eye<2;++eye){
                        const auto omission=R7CaptureNativeStockOmission();
                        if(omission.owner&&!(fault==2&&group==2&&eye==1))
                            {++stock[eye].draws;++stockZ[eye].draws;
                             R7CompleteNativeStockOmission(omission,eye,S_OK);}
                        else {++stock[eye].draws;++stockZ[eye].draws;}
                    }
                }
                if(fault>=16&&group==2){
                    ScopedNativeVehiclePhysical aux(true);
                    OutRunVR::GameSemantic::auxSemantic=2;
                    for(unsigned eye=0;eye<2;++eye)for(unsigned pass=0;pass<2;++pass){
                        ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Stretch,
                            {0,2,0,0,0,0,0,0,100,eye&&fault==17?101u:100u}});
                        const R7NativeAuxiliaryStamp stamp{};
                        const auto token=stamp.ReservePhysical();assert(token);
                        assert(stamp.CompletePhysical(token));
                        const bool recorded=stamp.RecordEye(eye,pass?NativeAuxiliaryRasterDomain::CopyToScene:
                            NativeAuxiliaryRasterDomain::CopyToAuxiliary,1);
                        if(!recorded)break;
                    }
                    OutRunVR::GameSemantic::auxSemantic=0;
                }
                if(fault>=12&&fault<=15&&group==2){
                    ScopedNativeVehiclePhysical aux(true);
                    OutRunVR::GameSemantic::auxSemantic=2;
                    for(unsigned eye=0;eye<2;++eye)for(unsigned pass=0;pass<2;++pass){
                        ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Primitive,{4,pass,1}});
                        NativeAuxiliaryInputGraph inputs{};inputs.captured=true;
                        inputs.color=1u|(1u<<20);inputs.aliases[0]=inputs.aliases[20]=1;
                        if(pass){inputs.depth=2;inputs.aliases[1]=2;}
                        if(eye&&pass&&fault==13){inputs.depth=0;inputs.aliases[1]=0;}
                        if(eye&&pass&&fault==14)inputs.aliases[20]=21;
                        if(!pass){
                            const R7NativeAuxiliaryStamp stamp{};
                            const auto token=stamp.ReservePhysical();assert(token);
                            assert(stamp.CompletePhysical(token));
                            assert(stamp.RecordEye(eye,NativeAuxiliaryRasterDomain::Offscreen,17,inputs));
                        }else{
                            auto ticket=R7CaptureNativeStockOmission();assert(ticket.owner);
                            ticket.inputs=inputs;
                            ++stock[eye].draws;
                            R7CompleteNativeStockOmission(ticket,eye,fault==15&&eye?E_FAIL:S_OK);
                        }
                    }
                    OutRunVR::GameSemantic::auxSemantic=0;
                }
                if(fault>=9&&fault<=11&&group==2){
                    ScopedNativeVehiclePhysical aux(true);
                    OutRunVR::GameSemantic::auxSemantic=2;
                    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Primitive,{4,0,1}});
                    const R7NativeAuxiliaryStamp shared{};
                    const auto token=shared.ReservePhysical();
                    assert(token);
                    if(fault==10)OutRunVR::GameSemantic::auxSemantic=0;
                    assert(shared.RecordShared(token)==(fault!=10));
                    if(fault==11)assert(!shared.RecordShared(token));
                    OutRunVR::GameSemantic::auxSemantic=0;
                }
                if(fault>=6&&fault<=8&&group==2){
                    ScopedNativeVehiclePhysical aux(true);
                    OutRunVR::GameSemantic::auxSemantic=2;
                    for(unsigned n=0;n<4;++n){
                        const unsigned eye=n/2,ordinal=n%2;
                        ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,
                            {4,0,0,12,fault==7&&eye?(1-ordinal)*3:ordinal*3,1}});
                        const auto ticket=R7CaptureNativeStockOmission();
                        if(ticket.owner){++stock[eye].draws;
                            R7CompleteNativeStockOmission(ticket,eye,fault==8&&n==2?E_FAIL:S_OK);}
                    }
                    OutRunVR::GameSemantic::auxSemantic=0;
                }
                receipt.Close(true);
            }
        }
        if(fault==3)++R7CandidateBoundarySerial;
        if(fault==4)++bodyGeneration;
        if(fault==5)++dashGeneration;
        return FinishNativeVehicleReplacement(&d,input,receipt);
    }
    IsolatedStageResult OrderedNativeStage(unsigned fault,void(*tail)(Fixture&,NativeVehicleStockReplay&)=nullptr){
        NativeVehicleStockReplay receipt{};
        if(!BeginNativeVehicleReplacement(&d,input,receipt))return IsolatedStageResult::Unavailable;
        receipt.model=2;receipt.orderedStage=true;receipt.stageContext=this;
        receipt.stageBoundary=[](void* ctx,NativeVehicleStockReplay& r,bool before) noexcept {
            auto& f=*static_cast<Fixture*>(ctx);
            return StageNativeVehicleQueueBoundary(&f.d,f.input,r,before);
        };
        {
            ScopedNativeVehicleStockReplay scope(receipt);
            if(fault==1)rawFail=2; // early opaque
            if(fault==2)rawFail=10; // second glass
            if(fault==7)receipt.stageBoundary=nullptr;
            for(unsigned g=0;g<3;++g){
                receipt.OpenAtBoundary(true);
                if(!g&&fault==0){
                    assert(receipt.opaqueStaged&&!receipt.glassStaged&&rawCalls==8);
                    assert(!R7StagedVehicle.Same(receipt.key));
                    // Explicit writes are distinct from recognized native
                    // shadow/passenger raster commands even with no token.
                    assert(R7NativeOrderedMainScreenAllowed());
                    assert(!R7NativeOrderedMainScreenAllowed(false,true));
                    assert(!Transfer().handled&&!copyCalls);
                }
                {
                    ScopedNativeVehiclePhysical p(true);
                    for(unsigned eye=0;eye<2;++eye){
                        auto ticket=R7CaptureNativeStockOmission();
                        ++stock[eye].draws;++stockZ[eye].draws;
                        if(ticket.owner)R7CompleteNativeStockOmission(ticket,eye,S_OK);
                    }
                }
                if(g==1&&receipt.opaqueStaged&&!receipt.failed){
                    if(fault==3)++bodyGeneration;
                    if(fault==4){++R7CandidateBoundarySerial;ExternalAtomicReplayEpoch=0;}
                    if(fault==5){
                        OutRunVR::GameSemantic::auxSemantic=2;
                        assert(!R7NativeOrderedMainScreenAllowed());
                        ExternalAtomicReplayEpoch=0; // actual main replay veto tested in auxiliary harness
                    }else if(fault==0||fault==6){
                        // Physical shadow and passenger replay use the actual
                        // private eye attachment transaction, after opaque
                        // depth and before glass. Stock submissions stay live.
                        for(unsigned semantic:{1u,4u}){
                            OutRunVR::GameSemantic::auxSemantic=semantic;
                            assert(R7NativeOrderedMainScreenAllowed());
                            ScopedNativeVehiclePhysical p(true);
                            for(unsigned eye=0;eye<2;++eye){
                                auto* color=&stock[eye];auto* depth=&stockZ[eye];
                                d.rt=color;d.depth=depth;
                                auto ticket=R7CaptureNativeStockOmission();
                                auto draw=[&](){
                                    assert(d.rt==&priv[eye]&&d.depth==&privZ[eye]);
                                    assert(stageTagCount==8&&privZ[eye].draws==4u+(semantic==4));
                                    ++d.rt->draws;++d.depth->draws;
                                    return S_OK;
                                };
                                assert(R7ReplayInactiveEye(&d,eye,color,depth,draw)==R7CandidateSeedResult::Seeded);
                                ticket.serial=R7AuxiliaryContentSerial;
                                ++color->draws;++depth->draws;
                                R7CompleteNativeStockOmission(ticket,eye,S_OK);
                            }
                            d.rt=&stock[0];d.depth=&stockZ[0];
                        }
                    }
                    OutRunVR::GameSemantic::auxSemantic=0;
                }
                if(g==2&&receipt.opaqueStaged&&!receipt.failed){
                    if(fault==8||fault==11){
                        d.vp.Width=640;d.vp.MinZ=0.25f;d.scissor.right=640;
                        if(fault==11)d.rejectViewportWidth=800;
                    }
                    if(fault==9)nativeEyes[1][12]=0.08f;
                    if(fault==10)receipt.stageRaster.valid=false;
                    if(fault==19)input.world.m[3][0]=0.25f;
                    if(fault==20)input.slot=FerrariModelSlot::GenericId;
                    if(fault==21)++input.carId;
                    if(fault==22)input.bodyGeneration=++bodyGeneration;
                    if(fault==23){input.includeDashboard=false;input.dashboardGeneration=0;}
                    if(fault==25)input.dashboard.speedKph=72.f;
                    if(fault==26)input.dashboard.gear=4;
                    if(fault==27)input.dashboard.valid=true;
                    if(fault==29)input.nativeCurrent=[](const ExternalVehicleStageInput&) noexcept {return true;};
                    if(fault==30)input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {return true;};
                }
                receipt.CloseAtBoundary(true);
                if(g==0&&fault>=12&&fault<=15&&receipt.AuxiliaryGap()){
                    OutRunVR::GameSemantic::auxSemantic=1;
                    for(unsigned eye=0;eye<2;++eye){
                        if(eye&&fault==13)break;
                        ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,
                            {4,0,0,12,eye&&fault==14?3u:0u,1}});
                        auto* color=&stock[eye];auto* depth=&stockZ[eye];
                        d.rt=color;d.depth=depth;
                        auto ticket=R7CaptureNativeStockOmission();
                        assert(ticket.owner==&receipt&&ticket.auxiliary);
                        auto shadow=[&](){assert(d.rt==&priv[eye]&&d.depth==&privZ[eye]);
                            ++d.rt->draws;++d.depth->draws;return S_OK;};
                        assert(R7ReplayInactiveEye(&d,eye,color,depth,shadow)==R7CandidateSeedResult::Seeded);
                        ticket.serial=R7AuxiliaryContentSerial;
                        ++color->draws;++depth->draws;
                        R7CompleteNativeStockOmission(ticket,eye,eye&&fault==15?E_FAIL:S_OK);
                    }
                    d.rt=&stock[0];d.depth=&stockZ[0];
                    OutRunVR::GameSemantic::auxSemantic=0;
                }
            }
            if(fault==8||fault==11)assert(d.vp.Width==640&&d.vp.MinZ==0.25f&&d.scissor.right==640);
            if(fault==8){assert(receipt.glassStaged&&rawCalls==10);}
            if(fault==0||fault==6||(fault>=16&&fault<=18)||fault==24||fault==28||fault==31||fault==32){
                assert(receipt.glassStaged&&rawCalls==10&&stageTagCount==10);
                assert(stageTags[0]==0&&stageTags[1]==0&&stageTags[2]==1&&stageTags[3]==1);
                assert(stageTags[4]==0&&stageTags[5]==0&&stageTags[6]==1&&stageTags[7]==1);
                assert(stageTags[8]==2&&stageTags[9]==2);
                OutRunVR::GameSemantic::auxSemantic=2;
                assert(R7NativeOrderedMainScreenAllowed());
                assert(R7NativeOrderedMainScreenAllowed(false,true));
                // A trailing HUD physically replays into the completed pair
                // before final transport, not under the native glass.
                assert(receipt.AuxiliaryTail());
                for(unsigned eye=0;eye<2;++eye){
                    if(eye&&fault==17)break;
                    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Primitive,
                        {4,eye&&fault==18?3u:0u,1}});
                    d.rt=&stock[eye];d.depth=&stockZ[eye];
                    auto ticket=R7CaptureNativeStockOmission();
                    assert(ticket.owner==&receipt&&ticket.auxiliary);
                    auto hud=[&](){d.rt->pixels=7+eye;return S_OK;};
                    assert(R7ReplayInactiveEye(&d,eye,d.rt,d.depth,hud)==R7CandidateSeedResult::Seeded);
                    ticket.serial=R7AuxiliaryContentSerial;
                    d.rt->pixels=3+eye;
                    R7CompleteNativeStockOmission(ticket,eye,S_OK);
                }
                d.rt=&stock[0];d.depth=&stockZ[0];
                OutRunVR::GameSemantic::auxSemantic=0;
                if(fault==6)++dashGeneration;
                if(fault==24)input.world.m[3][0]=0.25f;
                if(fault==28)input.dashboard.rpm=9000.f;
                if(fault==31)input.publishCurrent=nullptr;
                if(fault==32)input.nativeCurrent=[](const ExternalVehicleStageInput&) noexcept {return true;};
            }
            if(tail)tail(*this,receipt);
        }
        return FinishNativeVehicleReplacement(&d,input,receipt);
    }
    IsolatedStageResult MixedReceiptStage(unsigned fault){
        NativeVehicleStockReplay receipt{};
        if(!BeginNativeVehicleReplacement(&d,input,receipt))return IsolatedStageResult::Unavailable;
        receipt.model=2;receipt.orderedStage=true;receipt.stageContext=this;
        receipt.stageBoundary=[](void* ctx,NativeVehicleStockReplay& r,bool before) noexcept {
            auto& f=*static_cast<Fixture*>(ctx);
            return StageNativeVehicleQueueBoundary(&f.d,f.input,r,before);
        };
        {
            ScopedNativeVehicleStockReplay scope(receipt);
            auto body=[&](){
                receipt.OpenAtBoundary(true);
                {ScopedNativeVehiclePhysical physical(true);
                 for(unsigned eye=0;eye<2;++eye){
                    auto ticket=R7CaptureNativeStockOmission();
                    ++stock[eye].draws;++stockZ[eye].draws;
                    if(ticket.owner)R7CompleteNativeStockOmission(ticket,eye,S_OK);
                 }}
                receipt.CloseAtBoundary(true);
            };
            body();assert(receipt.AuxiliaryGap());
            OutRunVR::GameSemantic::auxSemantic=1;
            for(unsigned eye=0;eye<2&&!receipt.failed;++eye){
                // Same logical MRT roles and full INTZ initialization;
                // distinct physical eye attachments remain owned by R7.
                NativeAuxiliaryInputGraph graph{};graph.captured=true;
                graph.color=1u;graph.aliases[0]=1;graph.sceneRoles[0]=1;
                graph.outputRoles[0]=2;graph.outputRoles[2]=3;
                graph.initialization={NativeAuxiliaryRasterKind::Clear,{7,31,0x3f800000u,0}};
                graph.rasterCaptured=true;graph.viewport[2]=800;graph.viewport[3]=600;
                graph.outputColor[0]={800,600,1,0,0};graph.outputColor[2]={800,600,1,0,0};
                graph.outputDepth={800,600,0x5a544e49u,0,0};graph.depthSeedFlags=6;
                if(eye&&fault==15)graph.outputColor[2].format=2;
                if(eye&&fault==16)graph.depthSeedFlags=2;
                if(eye&&fault==17)graph.retainedDepthRole=3;
                if(eye&&fault==1)graph.outputRoles[2]=4;
                if(eye&&fault==2)graph.initialization.args[2]=0x3f000000u;
                ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
                const R7NativeAuxiliaryStamp stamp{};
                const auto token=stamp.ReservePhysical();assert(token&&stamp.CompletePhysical(token));
                if(!stamp.RecordEye(eye,NativeAuxiliaryRasterDomain::Offscreen,21,graph))break;
                auto ticket=R7CaptureNativeStockOmission();assert(ticket.owner&&ticket.auxiliary);
                ticket.inputs.captured=true;ticket.inputs.color=5u|(1u<<20);ticket.inputs.depth=2;
                ticket.inputs.aliases[0]=ticket.inputs.aliases[20]=1;ticket.inputs.aliases[1]=2;ticket.inputs.aliases[2]=3;
                ticket.inputs.sceneRoles[0]=ticket.inputs.sceneRoles[20]=ticket.inputs.sceneRoles[1]=2;ticket.inputs.sceneRoles[2]=3;
                ticket.inputs.sampledColor[1]={800,600,1,0,0};
                ticket.inputs.sampledColor[2]={800,600,1,0,0};
                ticket.inputs.sampledDepth[1]={800,600,0x5a544e49u,0,0};
                if(eye&&fault==18)ticket.inputs.sampledDepth[1].width=640;
                if(eye&&fault==3)ticket.inputs.sceneRoles[1]=4;
                d.rt=&stock[eye];d.depth=&stockZ[eye];
                auto draw=[&](){assert(d.rt==&priv[eye]&&d.depth==&privZ[eye]);++d.rt->draws;++d.depth->draws;return S_OK;};
                assert(R7ReplayInactiveEye(&d,eye,d.rt,d.depth,draw)==R7CandidateSeedResult::Seeded);
                ticket.serial=R7AuxiliaryContentSerial;
                ++stock[eye].draws;++stockZ[eye].draws;
                R7CompleteNativeStockOmission(ticket,eye,S_OK);
            }
            d.rt=&stock[0];d.depth=&stockZ[0];OutRunVR::GameSemantic::auxSemantic=0;
            body();body();
            if(receipt.glassStaged&&!receipt.failed&&fault>=6){
                // Actual upper depth callback and main draw receipt within
                // the completed native leaf, not a manually staged result.
                assert(SetDepthStencilSurfaceDestR9(&d,nullptr)==S_OK);
                if(fault>=10){
                    // After the real opaque/glass stage and mixed graph,
                    // run exact physical Clear through the actual raw owner.
                    const auto z0=privZ[0].draws,z1=privZ[1].draws;
                    for(unsigned eye=0;eye<2;++eye){
                        d.rt=&stock[eye];d.depth=nullptr;
                        auto clear=[&](){
                            assert(!d.depth);
                            d.rt->pixels=d.rt==&priv[eye]?21+eye:1+eye;
                            return S_OK;
                        };
                        const DWORD color=eye&&fault==11?2u:1u;
                        assert(R7ExecuteRawCandidateVb(&d,clear,false,false,D3DCLEAR_TARGET,
                            fault!=12,color)==S_OK);
                    }
                    assert(privZ[0].draws==z0&&privZ[1].draws==z1);
                    d.rt=&stock[0];d.depth=nullptr;
                }
                OutRunVR::GameSemantic::auxSemantic=2;
                for(unsigned eye=0;eye<2&&!receipt.failed;++eye){
                    if(eye&&fault==8)break;
                    if(eye&&fault==7){
                        d.rt=&stock[0];d.depth=nullptr;
                        assert(SetDepthStencilSurfaceDestR9(&d,&stockZ[0])==S_OK);
                    }
                    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Primitive,{4,0,1}});
                    auto* depth=TrackedDepthStencil?&stockZ[eye]:nullptr;
                    d.rt=&stock[eye];d.depth=depth;
                    R7NativeOmissionTicket pending{};
                    auto draw=[&](){assert(d.rt==&priv[eye]&&d.depth==(depth?&privZ[eye]:nullptr));
                        d.rt->pixels=41+eye;return S_OK;};
                    assert(R7ReplayInactiveDraw(&d,eye,&stock[eye],depth,draw,false,false,true,&pending)==R7CandidateSeedResult::Seeded);
                    assert(pending.owner==&receipt&&pending.auxiliary&&pending.inputs.mainDepthAbsent==!depth);
                    d.rt->pixels=11+eye;
                    R7CompleteNativeStockOmission(pending,eye,S_OK);
                }
                d.rt=&stock[0];d.depth=TrackedDepthStencil;OutRunVR::GameSemantic::auxSemantic=0;
                if(fault==9||fault==13)assert(SetDepthStencilSurfaceDestR9(&d,&stockZ[0])==S_OK);
            }else if(receipt.glassStaged&&!receipt.failed){
                OutRunVR::GameSemantic::auxSemantic=2;
                for(unsigned eye=0;eye<2&&!receipt.failed;++eye){
                    if(eye&&fault==4)break;
                    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Stretch,{0,0}});
                    NativeAuxiliaryInputGraph graph{};graph.captured=true;graph.color=1;graph.aliases[0]=1;graph.sceneRoles[0]=3;
                    const R7NativeAuxiliaryStamp stamp{};
                    const auto token=stamp.ReservePhysical();assert(token&&stamp.CompletePhysical(token));
                    if(!stamp.RecordEye(eye,NativeAuxiliaryRasterDomain::CopyToScene,3,graph))break;
                    // Actual main-eye attachment replay for the composite
                    // payload at the end of the leaf.
                    d.rt=&stock[eye];d.depth=&stockZ[eye];
                    auto draw=[&](){d.rt->pixels=41+eye;return S_OK;};
                    assert(R7ReplayInactiveEye(&d,eye,d.rt,d.depth,draw)==R7CandidateSeedResult::Seeded);
                    d.rt->pixels=11+eye;
                }
                d.rt=&stock[0];d.depth=&stockZ[0];OutRunVR::GameSemantic::auxSemantic=0;
            }
        }
        return FinishNativeVehicleReplacement(&d,input,receipt);
    }
    R7StagedTransfer Transfer(){return R7TransferStagedVehicle(&d,slot,&stock[0],&stock[1],D3DTEXF_NONE);}
    R7AtomicPresentTicket Queue(){auto result=Transfer();assert(result.handled&&SUCCEEDED(result.hr));slot.producerPending=true;slot.frameId=slot.pendingFrameId=71;return R7CaptureAtomicPresent(71);}
    bool Complete(const R7AtomicPresentTicket& ticket){return R7CompleteAtomicPairAfterPresent(&d,ticket);}
    bool Publish(const R7AtomicPresentTicket& ticket){return PublishRenderFrame(OutRunVR::StereoSbsActive,ticket.frame,7,0,OutRunVR::StereoFailureNone,&FrameStereoMetadata,false,true,&ticket);}
    void LiveUnchanged(){assert(!stock[0].draws&&!stock[1].draws&&!stockZ[0].draws&&!stockZ[1].draws);}
    void Restored(){assert(d.rt==&stock[0]&&d.depth==&stockZ[0]&&!InternalStereoPass&&!R7VehicleStageInFlight);}
    ~Fixture(){for(unsigned i=0;i<2;++i)assert(!stock[i].refs&&!stockZ[i].refs&&!priv[i].refs&&!privZ[i].refs);}
};
int main(){unsigned cases=0;
    { Fixture f; D3DMATRIX v[2]{},p[2]{};
      f.input.acCamera=2;nativeEyesAvailable=false;
      for(int i=0;i<4;++i)acHead.m[i][i]=1;
      acHead.m[3][1]=3.f;
      FrameStereoMetadata.eyeOffset[0][0]=-.03f;FrameStereoMetadata.eyeOffset[1][0]=.03f;
      assert(R7PrepareVehicleEyeTransforms(f.input,v,p));
      assert(v[0].m[3][0]>v[1].m[3][0]&&v[0].m[3][1]==3.f);
      const auto raster=NativeVehicleStageRaster::Capture(f.input);
      f.input.acCamera=0;assert(!raster.Matches(f.input));
      assert(R7PrepareVehicleEyeTransforms(f.input,v,p));
      acHeadValid=false;assert(!R7PrepareVehicleEyeTransforms(f.input,v,p));
      acHeadValid=true;f.input.acCamera=1;assert(!R7PrepareVehicleEyeTransforms(f.input,v,p));
      nativeEyesAvailable=true; }

    // Same-Present/pose is insufficient: the live seed, native leaf, ordered
    // paint/glass phases, HUD tail and transport need one AC scene identity.
    // Real R7 admission, two-eye stage, copy and publish; D3D and GPU are spies.
    {
        using Phase=AcSceneWitness::Phase;
        unsigned published=0,blocked=0,reserved=0,conflicts=0;
        for(auto phase:{Phase::Start,Phase::Race,Phase::Goal})for(int cam:{0,1,2})
        for(int fault=0;fault<10;++fault){
            Fixture f;
            f.input.acCamera=cam;nativeEyesAvailable=cam==1&&phase==Phase::Race;
            expectAcWorld=!nativeEyesAvailable;acHead.m[3][1]=3.f;
            f.input.acScene={phase,f.input.player,912,cam,2};
            f.input.slot=FerrariModelSlot::GenericId;f.input.carId=7;
            f.input.includeDashboard=false;f.input.dashboardGeneration=0;
            R7AcSeedOwner=f.input.acScene;
            FrameStereoMetadata.eyeOffset[0][0]=-.03f;
            FrameStereoMetadata.eyeOffset[1][0]=.03f;
            if(fault==1)R7AcSeedOwner.phase=phase==Phase::Start?Phase::Race:Phase::Start;
            if(fault==2)++R7AcSeedOwner.camera;
            if(fault==3)++R7AcSeedOwner.player;
            if(fault==4)++R7AcSeedOwner.model;
            if(fault==5)R7AcSeedOwner.mode=(cam+1)%3;
            if(fault==6)R7AcSeedOwner={};
            if(fault==9)nativeEyesAvailable=!nativeEyesAvailable;
            auto result=f.OrderedNativeStage(34,+[](Fixture& scene,NativeVehicleStockReplay& receipt){
                assert(receipt.opaqueStaged&&receipt.glassStaged&&rawCalls==6&&receipt.AuxiliaryTail());
                OutRunVR::GameSemantic::auxSemantic=scene.input.acScene.phase==Phase::Goal?8u:2u;
                assert(R7NativeOrderedMainScreenAllowed());
                for(unsigned eye=0;eye<2;++eye){
                    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Primitive,{4,0,1}});
                    auto& d=scene.d;
                    d.rt=&scene.stock[eye];d.depth=&scene.stockZ[eye];
                    auto ticket=R7CaptureNativeStockOmission();
                    assert(ticket.owner==&receipt&&ticket.auxiliary);
                    auto hud=[&](){d.rt->pixels=77+eye;return S_OK;};
                    assert(R7ReplayInactiveEye(&d,eye,d.rt,d.depth,hud)==R7CandidateSeedResult::Seeded);
                    ticket.serial=R7AuxiliaryContentSerial;d.rt->pixels=13+eye;
                    R7CompleteNativeStockOmission(ticket,eye,S_OK);
                }
                scene.d.rt=&scene.stock[0];scene.d.depth=&scene.stockZ[0];
                OutRunVR::GameSemantic::auxSemantic=0;
            });
            if((fault>=1&&fault<=6)||fault==9){
                assert(result==IsolatedStageResult::Unavailable&&!rawCalls&&!copyCalls);
                if(fault==9)++conflicts;else ++blocked;
                f.LiveUnchanged();continue;
            }
            assert(result==IsolatedStageResult::Complete);
            auto ticket=f.Queue();
            assert(f.output[0].pixels==77&&f.output[1].pixels==78);
            auto reserve=R7PrepareAtomicStockReserve(&f.d,ticket);
            assert(ticket&&reserve&&R7SameTransportStereo(ticket.stereo,reserve.stereo));
            if(fault==7)++R7NativePublicationInput.acScene.camera;
            if(fault==8)R7NativePublicationInput.acAlternate=true;
            assert(R7PublishAtomicPairOrStock(&f.d,ticket,reserve,7,0));
            assert(f.slot.published==(!fault));
            assert(DirectTransportSlots[reserve.index].published==(fault!=0));
            if(fault)++reserved;else ++published;
            f.Restored();
        }
        assert(published==9&&blocked==54&&reserved==18&&conflicts==9);
        std::cout<<"AC_SCENE_R7_PAIR_PASS 9 ordered HUD pairs, 54 stale seeds, 18 stock reserves, 9 eye conflicts\n";
    }

    // Exact original game source routes use the actual R30/R33 caller bodies,
    // exact typed producer proofs and metadata getters. Fast-world uses the
    // independently verified stamp, not a fabricated requirement for raw WVP.
    for(unsigned route=0;route<7;++route)for(unsigned fault=0;fault<12;++fault){
        if((fault==8||fault==11)&&(route<4||route==6))continue;
        Fixture f;upperFault=0;upperStable=upperPair=upperStock=upperPrivate=0;
        NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.orderedStage=receipt.opaqueStaged=receipt.glassStaged=true;
        receipt.opened=receipt.closed=3;receipt.physicalEntries=3;receipt.omitted[0]=receipt.omitted[1]=1;
        ScopedNativeVehicleStockReplay native(receipt);
        const bool fast=route==6;
        OutRunVR::GameSemantic::auxSemantic=fast?4:route<2?6:route<4?1:3;
        f.d.fvf=0x142;f.d.scissor={10,10,790,590};f.d.resetClipOnRt=true;
        const bool perRegister=route%2==0&&!fast;
        auto newWriter=[&](){
            if(fast)++OutRunVRRenderer::LastVerifiedWvpGeneration;
            else ++OutRunVR::GameSemantic::rawHudGeneration;
            f.d.wvp[0]=77;
        };
        if(fault==1)f.d.onWvpWrite=+[](IDirect3DDevice9* d){
            d->onWvpWrite=nullptr;++OutRunVR::GameSemantic::rawHudGeneration;
            ++OutRunVRRenderer::LastVerifiedWvpGeneration;d->wvp[0]=77;
        };
        if(fault==6){
            if(fast)OutRunVRRenderer::LastVerifiedWvpValid=false;
            else OutRunVRRenderer::LastGameWvpWriteValid=false;
        }
        // A verified-world pass is not dependent on a valid raw game record.
        if(fast&&fault!=6)OutRunVRRenderer::LastGameWvpWriteValid=false;
        if(fault==7)upperFault=41;
        if(fault==10)f.d.onWvpWrite=+[](IDirect3DDevice9* d){
            d->onWvpWrite=nullptr;++mockTopDraw;
        };
        if(fault==11)upperFault=43;
        if(fault==8&&route>=4&&!fast)upperFault=42;
        auto draw=[&](){
            return R30SafeCandidateRaw(&f.d,[&](){
                bool right=f.d.rt==&f.stock[1]||f.d.rt==&f.priv[1];
                unsigned eye=right?1u:0u;
                if(f.d.rt==&f.priv[eye]){
                    ++upperPrivate;
                }else{
                    assert(f.d.rt==&f.stock[eye]);++upperStock;
                    if(fault==2&&!right)newWriter();
                    if(fault==3&&right)newWriter();
                    if(fault==4&&right){
                        f.d.onWvpWrite=+[](IDirect3DDevice9* d){
                            d->onWvpWrite=nullptr;++OutRunVR::GameSemantic::rawHudGeneration;
                            ++OutRunVRRenderer::LastVerifiedWvpGeneration;d->wvp[0]=77;
                        };
                    }
                    if((fault==9||fault==11)&&right)f.d.onWvpRead=+[](IDirect3DDevice9* d){
                        d->onWvpRead=nullptr;
                        d->onRtRead=+[](IDirect3DDevice9* dev,UINT slot){
                            if(slot!=0)return;
                            dev->onRtRead=nullptr;
                            if(upperFault!=43)++mockTopDraw;
                            else OutRunVR::GameSemantic::marker.exactOrdinalEyeCant=true;
                        };
                    };
                    if(fault==5&&right)f.d.onWvpRead=+[](IDirect3DDevice9* d){
                        d->onWvpRead=nullptr;
                        d->onRtRead=+[](IDirect3DDevice9* dev,UINT slot){
                            if(slot!=0)return;
                            dev->onRtRead=nullptr;++OutRunVR::GameSemantic::rawHudGeneration;
                            ++OutRunVRRenderer::LastVerifiedWvpGeneration;dev->wvp[0]=77;
                        };
                    };
                }
                return S_OK;
            },{NativeAuxiliaryRasterKind::PrimitiveUP,{4,2,32}},true);
        };
        bool handled=false;HRESULT hr=E_FAIL;
        if(fast){auto a=R33TryFastWorld(&f.d,draw,"verified-fast");handled=a.owned;hr=a.hr;}
        else if(perRegister){auto a=R30TryScreenSpaceFovDraw(&f.d,draw,"exact-R30");handled=a.handled;hr=a.hr;}
        else {
            const auto kind=route<2?R32ReviewScreenSpaceKind::ExactLensCentreWorld:
                route<4?R32ReviewScreenSpaceKind::ExactCarBaseShadowWorld:R32ReviewScreenSpaceKind::ProjectedWorldMarker2D;
            auto a=R33TryHud(&f.d,kind,draw,"exact-R33");handled=a.owned;hr=a.hr;
        }
        OutRunVR::GameSemantic::auxSemantic=0;
        assert(!receipt.outerRasterScopes);
        if(fault==0){
            assert(handled&&SUCCEEDED(hr)&&upperStock==2&&upperStable==1&&upperPair==1&&f.d.wvp[0]==0);
        }else if(fault==6){
            assert(!handled&&!upperStock&&!upperStable);
        }else if(fault==8){
            assert(!upperStock&&!upperStable);
        }else if(fault==9||fault==11){
            assert(handled&&SUCCEEDED(hr)&&upperStock==2&&!upperStable&&!upperPair&&FrameRightDrawFailed);
            assert(f.d.wvp[0]==0&&!receipt.Ready());
        }else if(fault==10){
            assert(handled&&FAILED(hr)&&!upperStock&&!upperStable&&FrameRightDrawFailed);
            assert(f.d.wvp[0]==0&&!receipt.Ready());
        }else{
            assert(handled&&FAILED(hr)&&!upperStable&&!upperPair&&FrameRightDrawFailed);
            assert(f.d.wvp[0]==77);
            if(fault==1||fault==7)assert(!upperStock);
            if(fault==2)assert(upperStock==1);
            if(fault>=3&&fault<=5)assert(upperStock==2);
            if(fault==1&&perRegister)assert(f.d.wvpWrites==1);
        }
        f.Restored();++cases;
    }

    // Complete R30 F11, including real asymmetric eye projection setup, the
    // actual raw-candidate route (generic overlay must NOT gain admission),
    // and independent stock proof after candidate rejection.
    for(unsigned fault=0;fault<10;++fault){
        Fixture f;upperFault=fault;upperStable=upperPair=upperStock=upperPrivate=0;
        FrameStereoMetadata.eyeFov[0]={-.9f,.8f,.8f,-.8f};
        FrameStereoMetadata.eyeFov[1]={-.8f,.9f,.8f,-.8f};
        NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.orderedStage=receipt.opaqueStaged=receipt.glassStaged=true;
        receipt.opened=receipt.closed=3;receipt.physicalEntries=3;receipt.omitted[0]=receipt.omitted[1]=1;
        ScopedNativeVehicleStockReplay native(receipt);
        OutRunVR::GameSemantic::auxSemantic=5;OutRunVR::GameSemantic::ExternalOverlaySemanticDepth=1;
        f.d.f11Mode=true;f.d.fvf=D3DFVF_XYZ|D3DFVF_DIFFUSE|D3DFVF_TEX1;
        for(auto& m:f.d.transforms)m=R29OwnerIdentityMatrix();
        auto& proj=f.d.transforms[D3DTS_PROJECTION];
        proj.m[0][0]=2.f/800.f;proj.m[1][1]=-2.f/600.f;
        proj.m[3][0]=-1.f;proj.m[3][1]=1.f;
        const auto original=proj;
        f.d.scissor={40,40,760,560};const auto clip=f.d.scissor;
        if(fault==1)f.d.projectionNoOpAt=1;
        if(fault==7)f.d.onProjectionRead=+[](IDirect3DDevice9* d){d->onProjectionRead=nullptr;UpperRetire();};
        if(fault==8)ExternalAtomicReplayEpoch=0;
        if(fault==9)f.d.onProjectionWrite=+[](IDirect3DDevice9* d){
            d->onProjectionWrite=nullptr;OutRunVR::GameSemantic::ExternalOverlaySemanticDepth=0;
        };
        const auto attempt=R30TryExternalImGuiIndexed(&f.d,D3DPT_TRIANGLELIST,0,0,4,0,2);
        OutRunVR::GameSemantic::ExternalOverlaySemanticDepth=0;OutRunVR::GameSemantic::auxSemantic=0;
        assert(!receipt.outerRasterScopes);
        std::cerr<<"F11 fault "<<fault<<" handled "<<attempt.handled<<" hr "<<attempt.hr<<" stock "<<upperStock<<" stable "<<upperStable<<" projReads "<<f.d.projectionReads<<" projWrites "<<f.d.projectionWrites<<" failed "<<FrameRightDrawFailed<<"\n";
        if(fault==0||fault==8){
            assert(attempt.handled&&SUCCEEDED(attempt.hr)&&upperStock==2&&upperStable==1);
            assert(!std::memcmp(&original,&proj,sizeof(proj))&&!std::memcmp(&clip,&f.d.scissor,sizeof(clip)));
            assert(!upperPrivate&&!FrameRightDrawFailed);
        }else if(fault==1){assert(!attempt.handled&&!upperStock&&!upperStable);}
        else if(fault==5){assert(attempt.handled&&SUCCEEDED(attempt.hr)&&upperStock==2&&!upperStable&&FrameRightDrawFailed);}
        else{
            assert(attempt.handled&&FAILED(attempt.hr)&&!upperStable);
            if(fault==3||fault==4)assert(upperStock==1);
            if(fault==7)assert(!upperStock&&!f.d.projectionWrites);
            if(fault==9)assert(!upperStock&&f.d.projectionWrites==1&&FrameRightDrawFailed);
        }
        if(fault==8)assert(f.d.projectionReads==1);
        ++cases;
    }
    // Shader HUD actual bodies: generic, +TIME and exact native HUD. Same
    // production private/stock raster callbacks and owner restore functions.
    for(unsigned route=0;route<2;++route)for(unsigned fault=0;fault<14;++fault){
        Fixture f;upperFault=0;upperStable=upperPair=upperStock=upperPrivate=0;
        NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.orderedStage=receipt.opaqueStaged=receipt.glassStaged=true;
        receipt.opened=receipt.closed=3;receipt.physicalEntries=3;receipt.omitted[0]=receipt.omitted[1]=1;
        ScopedNativeVehicleStockReplay native(receipt);
        OutRunVR::GameSemantic::rawHudGeneration=101;
        OutRunVR::GameSemantic::auxSemantic=fault==9?7:2;
        f.d.scissor={10,10,790,590};const auto clip=f.d.scissor;
        f.d.resetClipOnRt=true;
        if(fault==3)f.d.onWvpWrite=+[](IDirect3DDevice9* d){d->onWvpWrite=nullptr;OutRunVR::GameSemantic::auxSemantic=9;};
        if(fault==4)f.d.onWvpWrite=+[](IDirect3DDevice9* d){d->onWvpWrite=nullptr;UpperRetire();};
        if(fault==5)ExternalAtomicReplayEpoch=0;
        if(fault==8){if(!route)f.d.wvpFailAt=1;else r32BatchFail=true;}
        if(fault==10)f.d.onWvpWrite=+[](IDirect3DDevice9* d){
            d->onWvpWrite=nullptr;++OutRunVR::GameSemantic::rawHudGeneration;d->wvp[0]=77;
        };
        auto draw=[&](){
            return R30SafeCandidateRaw(&f.d,[&](){
                bool right=f.d.rt==&f.stock[1]||f.d.rt==&f.priv[1];
                unsigned eye=right?1u:0u;
                if(f.d.rt==&f.priv[eye]){
                    ++upperPrivate;
                    if(fault==1&&right)return E_FAIL;
                }else{
                    assert(f.d.rt==&f.stock[eye]);++upperStock;
                    if(fault==2&&right)f.d.wvpReadMismatch=true;
                    if(fault==6&&!right)OutRunVR::GameSemantic::auxSemantic=9;
                    if(fault==7&&right)f.d.onWvpRead=+[](IDirect3DDevice9* d){d->onWvpRead=nullptr;ExternalAtomicReplayEpoch=0;};
                    if(fault==11&&!right){++OutRunVR::GameSemantic::rawHudGeneration;f.d.wvp[0]=77;}
                    if(fault==13&&right)f.d.onWvpRead=+[](IDirect3DDevice9* d){
                        d->onWvpRead=nullptr;
                        d->onRtRead=+[](IDirect3DDevice9* dev,UINT slot){
                            if(slot!=0)return;
                            dev->onRtRead=nullptr;++OutRunVR::GameSemantic::rawHudGeneration;dev->wvp[0]=77;
                        };
                    };
                    if(fault==12&&right){
                        f.d.onWvpWrite=+[](IDirect3DDevice9* d){
                            d->onWvpWrite=nullptr;++OutRunVR::GameSemantic::rawHudGeneration;d->wvp[0]=77;
                        };
                    }
                }
                return S_OK;
            },{NativeAuxiliaryRasterKind::PrimitiveUP,{4,2,32}},true);
        };
        bool handled=false;HRESULT hr=E_FAIL;
        if(!route){auto result=R30TryScreenSpaceFovDraw(&f.d,draw,"shader-R30");handled=result.handled;hr=result.hr;}
        else {auto result=R33TryHud(&f.d,R32ReviewScreenSpaceKind::Hud2D,draw,"shader-R33");handled=result.owned;hr=result.hr;}
        r32BatchFail=false;OutRunVR::GameSemantic::auxSemantic=0;
        assert(!receipt.outerRasterScopes);
        std::cerr<<"HUD route "<<route<<" fault "<<fault<<" handled "<<handled<<" hr "<<hr<<" stock "<<upperStock<<" private "<<upperPrivate<<" stable "<<upperStable<<" pair "<<upperPair<<" failed "<<FrameRightDrawFailed<<" ready "<<receipt.Ready()<<"\n";
        if(fault==0||fault==1||fault==5||fault==7||fault==9){
            assert(handled&&SUCCEEDED(hr)&&upperStock==2&&upperStable==1&&upperPair==1);
            assert((fault==5||!std::memcmp(&clip,&f.d.scissor,sizeof(clip)))&&f.d.wvp[0]==0);
            assert(!FrameRightDrawFailed);
            if(fault==0||fault==9)assert(upperPrivate==2&&receipt.Ready());
            if(fault==1||fault==7)assert(!receipt.Ready());
        }else if(fault==8){assert(!handled&&!upperStock&&!upperStable);}
        else if(fault==6){assert(handled&&upperStock==1&&!upperStable&&FrameRightDrawFailed);}
        else{
            assert(handled&&FAILED(hr)&&!upperStable&&!upperPair);
            if(fault==3||fault==4||fault==10)assert(!upperStock);
            if(fault>=10)assert(f.d.wvp[0]==77&&FrameRightDrawFailed);
            if(fault==10&&!route)assert(f.d.wvpWrites==1);
        }
        ++cases;
    }

    // Original writer changes during the actual whole vehicle stage must
    // cancel both private eyes without reviving the previous c64 snapshot.
    for(unsigned fault=0;fault<5;++fault){
        Fixture f;
        if(fault<3)rawWriterAt=1+fault*4;
        if(fault==3)f.input.nativeCurrent=[](const ExternalVehicleStageInput&) noexcept{
            OutRunVR::InternalWvp::NoteOriginalWrite();return true;
        };
        if(fault==4)f.input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept{
            OutRunVR::InternalWvp::NoteOriginalWrite();return true;
        };
        const auto result=fault<3?f.Stage():f.NativeStage();
        assert(result==IsolatedStageResult::Unavailable&&!R7NativeCompletedVehicle.present);
        if(fault<3){assert(rawCalls==1+fault*4&&f.d.wvp[0]==77&&!ExternalAtomicReplayEpoch);}
        else assert(!rawCalls);
        f.Restored();++cases;
    }

    // Whole ordered replacement + real upper shadow and passenger calls
    // through the existing raw candidate owner and atomic Present reserve.
    static unsigned tailFault=0;
    for(unsigned fault=0;fault<5;++fault){
        Fixture f;upperFault=0;tailFault=fault;upperStable=upperPair=upperStock=upperPrivate=0;
        f.d.fvf=0x142;
        useActualR31=true;R31EyeCache={};R31WorldCache={};R31FastWorldCandidates=0;R31BlockedVerifiedGeneration=0;
        const auto stage=f.OrderedNativeStage(33,+[](Fixture& f,NativeVehicleStockReplay& receipt){
            assert(receipt.AuxiliaryTail()&&receipt.opaqueStaged&&receipt.glassStaged);
            for(unsigned semantic:{1u,4u}){
                OutRunVR::GameSemantic::auxSemantic=semantic;
                if(semantic==4){
                    for(unsigned i=0;i<4;++i)f.d.wvp[i*5]=1;
                    std::memcpy(OutRunVRRenderer::LastVerifiedWvp,f.d.wvp,sizeof(f.d.wvp));
                }
                auto draw=[&](){
                    return R30SafeCandidateRaw(&f.d,[&](){
                        const bool right=f.d.rt==&f.stock[1]||f.d.rt==&f.priv[1];
                        unsigned eye=right?1u:0u;
                        const bool isolated=f.d.rt==&f.priv[eye];
                        if(isolated){
                            ++upperPrivate;
                            if(tailFault==1&&semantic==4&&right)return E_FAIL;
                            f.d.rt->pixels=20*semantic+eye;
                        }else{
                            assert(f.d.rt==&f.stock[eye]);++upperStock;
                            f.d.rt->pixels=10*semantic+eye;
                            if(tailFault==2&&semantic==4&&right) {
                                OutRunVR::InternalWvp::NoteOriginalWrite();
                                f.d.wvp[0]=77;
                            }
                            if(tailFault==4&&semantic==4&&right)
                                f.d.onWvpRead=+[](IDirect3DDevice9* dev){
                                    dev->onWvpRead=nullptr;OutRunVR::InternalWvp::NoteOriginalWrite();dev->wvp[0]=77;
                                };
                        }
                        return S_OK;
                    },{NativeAuxiliaryRasterKind::PrimitiveUP,{4,2,32}},true);
                };
                R32ReviewOwnedResult a=semantic==1?
                    R33TryHud(&f.d,R32ReviewScreenSpaceKind::ExactCarBaseShadowWorld,draw,"stage-shadow"):
                    R33TryFastWorld(&f.d,draw,"stage-passenger");
                assert(a.owned);
                if(semantic==1||tailFault==0||tailFault==3)assert(SUCCEEDED(a.hr));
                assert(!receipt.outerRasterScopes);
                if(FAILED(a.hr))break;
            }
            OutRunVR::GameSemantic::auxSemantic=0;
        });
        useActualR31=false;
        assert(R31EyeCache.valid&&R31WorldCache.valid);
        assert(f.stock[0].pixels==40);
        if(!fault||fault==3){
            assert(stage==IsolatedStageResult::Complete&&!FrameRightDrawFailed);
            auto primary=f.Queue();auto reserve=R7PrepareAtomicStockReserve(&f.d,primary);
            assert(primary&&reserve&&f.output[0].pixels==80&&f.output[1].pixels==81);
            assert(f.reserveOutput[0].pixels==40&&f.reserveOutput[1].pixels==41);
            if(fault==3)++bodyGeneration;
            assert(R7PublishAtomicPairOrStock(&f.d,primary,reserve,7,0));
            assert(f.slot.published==(fault==0)&&DirectTransportSlots[1].published==(fault==3));
        }else{
            assert(stage!=IsolatedStageResult::Complete&&!R7CaptureAtomicPresent(71));
            assert(!f.slot.published);
            if(fault==2||fault==4)assert(f.d.wvp[0]==77&&FrameRightDrawFailed);
        }
        f.Restored();++cases;
    }

    // Integrate the actual ordered vehicle stage, actual shader HUD caller,
    // native tail receipt, two-eye transfer, reserve EVENT and descriptor.
    for(unsigned route=0;route<2;++route)for(unsigned fault=0;fault<4;++fault){
        Fixture f;upperRoute=route;upperFault=fault;upperStable=upperPair=upperStock=upperPrivate=0;
        OutRunVR::GameSemantic::rawHudGeneration=101;
        const auto stage=f.OrderedNativeStage(33,+[](Fixture& f,NativeVehicleStockReplay& receipt){
            assert(receipt.AuxiliaryTail()&&receipt.opaqueStaged&&receipt.glassStaged);
            OutRunVR::GameSemantic::auxSemantic=2;
            auto draw=[&](){
                return R30SafeCandidateRaw(&f.d,[&](){
                    bool right=f.d.rt==&f.stock[1]||f.d.rt==&f.priv[1];unsigned eye=right?1u:0u;
                    if(f.d.rt==&f.priv[eye]){
                        ++upperPrivate;if(upperFault==1&&right)return E_FAIL;
                        f.d.rt->pixels=7+eye;
                    }else{
                        assert(f.d.rt==&f.stock[eye]);++upperStock;f.d.rt->pixels=3+eye;
                        if(upperFault==2&&right)f.d.wvpReadMismatch=true;
                    }return S_OK;
                },{NativeAuxiliaryRasterKind::PrimitiveUP,{4,2,32}},true);
            };
            bool owned=false;HRESULT hr=E_FAIL;
            if(upperRoute==0){auto a=R30TryScreenSpaceFovDraw(&f.d,draw,"stage-R30");owned=a.handled;hr=a.hr;}
            else {auto a=R33TryHud(&f.d,R32ReviewScreenSpaceKind::Hud2D,draw,"stage-R33");owned=a.owned;hr=a.hr;}
            assert(owned&&SUCCEEDED(hr)==(upperFault!=2)&&upperStock==2&&!receipt.outerRasterScopes);
            OutRunVR::GameSemantic::auxSemantic=0;
        });
        assert(f.stock[0].pixels==3&&f.stock[1].pixels==4);
        std::cerr<<"STAGE route "<<route<<" fault "<<fault<<" result "<<static_cast<unsigned>(stage)<<" failed "<<FrameRightDrawFailed<<"\n";
        if(fault==0||fault==3){
            assert(stage==IsolatedStageResult::Complete&&!FrameRightDrawFailed);
            auto primary=f.Queue();auto reserve=R7PrepareAtomicStockReserve(&f.d,primary);
            assert(primary&&reserve&&f.output[0].pixels==7&&f.output[1].pixels==8);
            assert(f.reserveOutput[0].pixels==3&&f.reserveOutput[1].pixels==4);
            if(fault==3)++bodyGeneration;
            assert(R7PublishAtomicPairOrStock(&f.d,primary,reserve,7,0));
            assert(f.slot.published==(fault==0)&&DirectTransportSlots[1].published==(fault==3));
        }else if(fault==1){
            assert(stage==IsolatedStageResult::Unavailable&&!FrameRightDrawFailed);
            assert(!ExternalAtomicReplayEpoch);
            assert(ResolveDirectTransport(&f.d,71));
            assert(!R7CaptureAtomicPresent(71));
            f.event.AddRef();
            const bool completed=DirectTransportFrameReadyAfterPresent(71);
            f.event.Release();
            assert(completed&&PublishRenderFrame(OutRunVR::StereoSbsActive,71,7,0,
                OutRunVR::StereoFailureNone,&FrameStereoMetadata,false,true));
            assert(f.slot.published&&f.output[0].pixels==3&&f.output[1].pixels==4);
        }else{
            assert(stage==IsolatedStageResult::Unavailable&&FrameRightDrawFailed);
            assert(!R7CaptureAtomicPresent(71)&&!f.slot.published);
        }
        f.Restored();++cases;
    }
    // Actual complete upper R33 fast-world and R30 XYZRHW functions,
    // including real R29/R32 ownership, raw candidate FIFO and stock fallback.
    for(unsigned route=0;route<2;++route)for(unsigned fault=0;fault<17;++fault){
        if(route==1&&(fault==4||fault==5||fault==9||fault>=12))continue;
        Fixture f;upperFault=fault;upperStable=upperPair=upperStock=upperPrivate=0;
        NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.orderedStage=receipt.opaqueStaged=receipt.glassStaged=true;
        receipt.opened=receipt.closed=3;receipt.physicalEntries=3;
        receipt.omitted[0]=receipt.omitted[1]=1;
        ScopedNativeVehicleStockReplay native(receipt);
        OutRunVR::GameSemantic::auxSemantic=2;
        f.d.scissor.left=23;f.d.scissor.right=773;f.d.resetClipOnRt=true;
        const auto clip=f.d.scissor;
        if(fault==3&&route==0)f.d.onViewportRead=+[](IDirect3DDevice9* d){d->onViewportRead=nullptr;UpperRetireDraw(d);};
        if(fault==10)ExternalAtomicReplayEpoch=0;
        const auto initialClipReads=f.d.clipReads,initialWvpReads=f.d.wvpReads;
        bool stockClipOk=true;
        auto draw=[&](){
            return R30SafeCandidateRaw(&f.d,[&](){
                const bool right=f.d.rt==&f.stock[1]||f.d.rt==&f.priv[1];
                const unsigned eye=right?1u:0u;
                if(f.d.rt==&f.priv[eye]){
                    ++upperPrivate;
                    if((fault==1||fault==12)&&right)return E_FAIL;
                    if(fault==7&&right){UpperRetireDraw(&f.d);return E_FAIL;}
                }else{
                    assert(f.d.rt==&f.stock[eye]);++upperStock;
                    stockClipOk=stockClipOk&&!std::memcmp(&f.d.scissor,&clip,sizeof(RECT));
                    if(fault==6&&!right){UpperRetireDraw(&f.d);return S_OK;}
                    if(fault==11&&!right){f.d.retireOnRt=true;upperRetiredWrites={f.d.rtWrites+1,f.d.depthWrites,f.d.viewportWrites,f.d.wvpWrites,f.d.scissorWrites};}
                    if(fault==8&&right){UpperRetireDraw(&f.d);return S_OK;}
                    if((fault==9||fault==12)&&right)f.d.wvpReadMismatch=true;
                    if(fault==13&&right)f.d.onWvpRead=+[](IDirect3DDevice9* d){d->onWvpRead=nullptr;ExternalAtomicReplayEpoch=0;};
                    if(fault==3&&route==1&&!right)f.d.onViewportRead=+[](IDirect3DDevice9* d){d->onViewportRead=nullptr;UpperRetireDraw(d);};
                    if(fault==14&&!right)f.d.vp.X=17;
                    if(fault==15&&right)f.d.wvpReadFail=true;
                    if(fault==16&&right)f.d.onWvpRead=+[](IDirect3DDevice9* d){d->onWvpRead=nullptr;d->rt=&*RightEyeSurface;};
                    if(fault==2&&right)return E_FAIL;
                }
                return S_OK;
            },{NativeAuxiliaryRasterKind::PrimitiveUP,{4,2,32}},true);
        };
        HRESULT hr=E_FAIL;
        if(route==0){const auto r=R33TryFastWorld(&f.d,draw,"upper-R33");assert(r.owned);hr=r.hr;}
        else {R30XyzrhwState state{};state.viewport=f.d.vp;state.stereo=FrameStereoMetadata;
              hr=R30ExecuteXyzrhwStereo(&f.d,state,draw,draw,"upper-R30");}
        OutRunVR::GameSemantic::auxSemantic=0;
        assert(!receipt.outerRasterScopes);
        if(fault==0||fault==1||fault==2||fault==10||fault==13){
            assert(hr==S_OK&&upperStock==2&&f.d.rt==&f.stock[0]&&f.d.depth==&f.stockZ[0]);
            if(fault!=10)assert(stockClipOk&&!std::memcmp(&f.d.scissor,&clip,sizeof(RECT)));
            assert(upperStable==(fault!=2)&&upperPair==(fault!=2));
            if(fault==0)assert(upperPrivate==2&&receipt.Ready());
            if(fault==1){assert(upperPrivate==2&&!receipt.Ready()&&!FrameRightDrawFailed);if(!route)assert(f.d.wvpReads==initialWvpReads+1);}
            if(fault==2)assert(!receipt.Ready()&&FrameRightDrawFailed);
            if(fault==13)assert(!receipt.Ready()&&!FrameRightDrawFailed&&f.d.wvpReads==initialWvpReads+1);
            if(fault==10)assert(!upperPrivate&&f.d.clipReads==initialClipReads&&f.d.wvpReads==initialWvpReads);
        }else if(fault==14){
            assert(hr==S_OK&&upperStock==1&&!upperStable&&!upperPair&&FrameRightDrawFailed&&!receipt.Ready());
        }else{
            assert(FAILED(hr)&&!upperStable&&!upperPair&&(!receipt.Ready()||receipt.key.present!=PresentEpoch||receipt.key.resource!=ExternalAtomicCandidates.generation));
            if(fault==3||fault==4||fault==5){assert(upperStock==(route==1?1u:0u));if(!route)assert(!f.d.rtWrites);}
            if(fault==6)assert(upperStock==1);
            if(fault==3||fault==6||fault==7||fault==8){const std::array<unsigned,5> now={f.d.rtWrites,f.d.depthWrites,f.d.viewportWrites,f.d.wvpWrites,f.d.scissorWrites};assert(now==upperRetiredWrites);}
            if(fault==11){const std::array<unsigned,5> now={f.d.rtWrites,f.d.depthWrites,f.d.viewportWrites,f.d.wvpWrites,f.d.scissorWrites};assert(now==upperRetiredWrites);}
        }
        if(route==0&&(fault==0||fault==1||fault==2||fault==10))assert(f.d.wvp[0]==0);
        ++cases;
    }
    // Complete actual R29 outer callback. Same-frame capture failure keeps
    // raw fallback, while capture/draw/restore retirement cannot dispatch
    // or report success for a successor frame.
    for(unsigned fault=0;fault<5;++fault){
        Fixture f;R22GameScissor={};R22ReplayGeneration=0;R22InternalReplayDepth=0;
        struct Context{IDirect3DDevice9* d;unsigned fault,active=0,draw=0;};
        Context c{&f.d,fault};
        if(fault==1){f.d.rasterCaptureRetireAt=1;f.d.rasterCaptureRetireMode=1;}
        if(fault==4)f.d.clipReadFail=true;
        const auto active=+[](void* p) noexcept{auto& c=*static_cast<Context*>(p);++c.active;if(c.fault==2)UpperRetire();};
        const auto draw=+[](void* p) noexcept->HRESULT{auto& c=*static_cast<Context*>(p);++c.draw;if(c.fault==3)UpperRetire();return S_OK;};
        const auto hr=R29OwnerRunRasterReplayGuardCallback(&f.d,"upper-guard",active,&c,draw,&c);
        assert(SUCCEEDED(hr)==(fault==0||fault==4));
        assert(c.draw==unsigned(fault==0||fault==3||fault==4));
        if(fault==1||fault==4)assert(!c.active);
        ++cases;
    }

    for(unsigned fault=0;fault<7;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.orderedStage=receipt.opaqueStaged=receipt.glassStaged=true;
        receipt.opened=receipt.closed=3;receipt.physicalEntries=3;
        receipt.omitted[0]=receipt.omitted[1]=1;
        ScopedNativeVehicleStockReplay native(receipt);
        if(fault==6)ExternalAtomicReplayEpoch=0;
        R29OwnerEyeScope scope;
        assert(scope.CaptureClip(&f.d,f.d.vp));
        float constants[16]{};constants[0]=19;
        const auto reads=f.d.wvpReads;
        if(fault==1)f.d.wvpReadMismatch=true;
        if(fault==2)f.d.wvpReadFail=true;
        if(fault==3)ExternalAtomicReplayEpoch=0;
        if(fault==4)f.d.onWvpRead=+[](IDirect3DDevice9* d){d->onWvpRead=nullptr;UpperRetire();};
        const bool wvp=scope.RestoreWvp(&f.d,constants);
        assert(wvp==(fault==0||fault==3||fault==5||fault==6));
        assert(f.d.wvpReads==reads+unsigned(fault!=6));
        if(fault==5)f.d.rt=&f.stock[1];
        const bool restored=scope.Complete(wvp,&f.d,&f.stock[0],&f.stockZ[0],f.d.vp,false);
        assert(restored==(fault==0||fault==3||fault==6));
        assert(!receipt.outerRasterScopes);
        ++cases;
    }

    // Actual whole-vehicle caller: a physical boundary during private
    // RT0/Z install must restore the still-owned partial graph, without
    // raster or publication. An unrelated successor graph is untouched.
    for(unsigned depthPhase=0;depthPhase<2;++depthPhase)
        for(unsigned mode=0;mode<2;++mode)for(unsigned fault=0;fault<6;++fault){
            Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
            static unsigned at,retire,injection;at=depthPhase;retire=mode;injection=fault;
            f.d.onPrivateBind=+[](IDirect3DDevice9* d,bool depth){
                if(depth!=bool(at))return;
                d->onPrivateBind=nullptr;
                if(retire)++PresentEpoch;else ++R7CandidateBoundarySerial;
                ExternalAtomicReplayEpoch=0;
                if(injection==1)d->rt=RightEyeSurface;
                if(injection==2)d->depth=RightEyeDepth;
                if(injection==3)d->aux=&unexpectedAux;
                if(injection==4)d->vp.Width=640;
                if(injection==5)ExternalAtomicReplayEpoch=PresentEpoch;
            };
            assert(f.Stage()==IsolatedStageResult::Unavailable&&!rawCalls&&!restoreErrors);
            assert(!f.Transfer().handled&&!copyCalls);
            if(!fault)f.Restored();
            else {
                assert(f.d.rtWrites==1&&f.d.depthWrites==1+depthPhase);
                assert(f.d.rt==(fault==1?&f.stock[1]:&f.priv[0]));
                assert(f.d.depth==(fault==2?&f.stockZ[1]:(depthPhase?&f.privZ[0]:nullptr)));
                assert(f.d.aux==(fault==3?&unexpectedAux:nullptr));
                assert(f.d.vp.Width==(fault==4?640u:800u));
            }
            assert(ExternalAtomicReplayEpoch==(fault==5?PresentEpoch:0u));
            f.LiveUnchanged();++cases;
        }
    // Real two-eye clear seed: retirement while detaching the first
    // eye's private Z for the second eye must not strand its RT0.
    for(unsigned mode=0;mode<2;++mode)for(unsigned fault=0;fault<7;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        unsigned draws=0,binds=0;
        InternalPassScope pass;
        const auto result=R7SeedInactivePair(ExternalAtomicCandidates,&f.d,&f.stock[0],&f.stockZ[0],
            [&](IDirect3DSurface9* a){return SetRenderTargetHook.stdcall<HRESULT>(&f.d,0u,a);},
            [&](IDirect3DSurface9* a){
                const auto hr=SetDepthStencilSurfaceHook.stdcall<HRESULT>(&f.d,a);
                if(++binds==3){
                    assert(f.d.rt==&f.priv[0]&&!f.d.depth);
                    if(mode)++PresentEpoch;else ++R7CandidateBoundarySerial;
                    ExternalAtomicReplayEpoch=fault==5?PresentEpoch:0;
                    if(fault==1)f.d.rt=&f.stock[1];
                    if(fault==2)f.d.depth=&f.stockZ[1];
                    if(fault==3)f.d.aux=&unexpectedAux;
                    if(fault==4)f.d.vp.Width=640;
                    if(fault==6)++ExternalAtomicCandidates.generation;
                }
                return hr;
            },
            [&](){++draws;assert(f.d.rt==&f.priv[0]&&f.d.depth==&f.privZ[0]);return S_OK;},
            0,2,true,false,true);
        assert(draws==1&&result==(fault==6?R7CandidateSeedResult::DirtyRestore:R7CandidateSeedResult::Unavailable));
        if(!fault)assert(f.d.rt==&f.stock[0]&&f.d.depth==&f.stockZ[0]&&binds==5);
        else {
            assert(binds==3&&f.d.rtWrites==1);
            assert(f.d.rt==(fault==1?&f.stock[1]:&f.priv[0]));
            assert(f.d.depth==(fault==2?&f.stockZ[1]:nullptr));
            assert(f.d.aux==(fault==3?&unexpectedAux:nullptr));
        }
        assert(!f.Transfer().handled&&!copyCalls);++cases;
    }
    // The actual D3D9 RT0 setter may reset the viewport. With partial
    // native geometry the exact full-target rectangle is not a successor.
    for(unsigned eye=0;eye<2;++eye)for(unsigned fault=0;fault<5;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        f.d.rt=&f.stock[eye];f.d.depth=&f.stockZ[eye];
        f.d.vp.Width=640;f.d.scissor.right=640;
        unsigned draws=0;
        InternalPassScope pass;
        const auto result=R7SeedInactivePair(ExternalAtomicCandidates,&f.d,&f.stock[eye],&f.stockZ[eye],
            [&](IDirect3DSurface9* a){
                const auto hr=SetRenderTargetHook.stdcall<HRESULT>(&f.d,0u,a);
                if(a==&f.priv[eye]){
                    f.d.vp={};f.d.scissor={};
                    ++R7CandidateBoundarySerial;ExternalAtomicReplayEpoch=fault==3?PresentEpoch:0;
                    if(fault==1)f.d.vp.Width=799;
                    if(fault==2)f.d.scissor.right=799;
                    if(fault==4)f.d.aux=&unexpectedAux;
                }
                return hr;
            },
            [&](IDirect3DSurface9* a){return SetDepthStencilSurfaceHook.stdcall<HRESULT>(&f.d,a);},
            [&](){++draws;return S_OK;},eye,1,false,false,true);
        assert(result==R7CandidateSeedResult::Unavailable&&!draws);
        if(!fault)assert(f.d.rt==&f.stock[eye]&&f.d.depth==&f.stockZ[eye]&&f.d.vp.Width==640&&f.d.scissor.right==640);
        else assert(f.d.rt==&f.priv[eye]&&!f.d.depth&&f.d.rtWrites==1);
        assert(!f.Transfer().handled&&!copyCalls);++cases;
    }
    // Exercise the actual native queue begin/end caller, not just the
    // StageNativeVehicleQueueBoundary helper. Intermediate operations
    // perform no extra vehicle draw but must check the immutable owner.
    for(unsigned closing=0;closing<2;++closing)for(unsigned fault=0;fault<9;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.orderedStage=true;receipt.opaqueStaged=fault!=4;
        receipt.opened=closing?2:1;receipt.closed=1;receipt.group=closing;
        receipt.stageContext=&f;
        receipt.stageBoundary=[](void* context,NativeVehicleStockReplay& r,bool before) noexcept{
            auto& x=*static_cast<Fixture*>(context);
            return StageNativeVehicleQueueBoundary(&x.d,x.input,r,before);
        };
        ScopedNativeVehicleStockReplay scope(receipt);
        if(fault==1){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
        if(fault==2){++R7CandidateBoundarySerial;ExternalAtomicReplayEpoch=PresentEpoch;}
        if(fault==3)++f.input.nativeFrame;
        if(fault==5)ExternalAtomicReplayEpoch=0;
        if(fault==6)FrameStereoMetadata.eyeFov[1].angleLeft+=0.125f;
        if(fault==7)ExternalAtomicCandidates.simultaneousTargets=2;
        if(fault==8)FrameStereoMetadata.valid=false;
        if(closing)receipt.CloseAtBoundary(true);else receipt.OpenAtBoundary(true);
        assert(receipt.failed==bool(fault)&&!rawCalls);
        assert(receipt.opened==2&&receipt.closed==(closing?2u:1u));
        assert(ExternalAtomicReplayEpoch==(fault>=3?0u:PresentEpoch));
        if(fault)assert(!receipt.StockOnly()&&!receipt.Ready()&&!f.Transfer().handled&&!copyCalls);
        ++cases;
    }
    // Callback at the actual intermediate ordered boundary can retire
    // its owner while returning true; never certify the successor frame.
    for(unsigned fault=0;fault<4;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.orderedStage=true;receipt.opaqueStaged=true;receipt.opened=receipt.closed=1;
        ScopedNativeVehicleStockReplay scope(receipt);
        static unsigned mutation;mutation=fault;
        receipt.stereoCurrent=[](const NativeVehicleStereoWitness&) noexcept {
            if(mutation==1){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
            if(mutation==2)++R7AuxiliaryContentSerial;
            if(mutation==3)ExternalAtomicReplayEpoch=0;
            return true;
        };
        assert(StageNativeVehicleQueueBoundary(&f.d,f.input,receipt,true)==(!fault));
        assert(receipt.failed==bool(fault)&&!rawCalls);
        assert(ExternalAtomicReplayEpoch==(fault>=2?0u:PresentEpoch));
        ++cases;
    }
    // The first opaque stage uses the admission pair, not a fresh pose
    // or native inverse sampled after the original leaf starts.
    for(unsigned fault=0;fault<4;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.orderedStage=true;receipt.stageContext=&f;
        receipt.stageBoundary=[](void* context,NativeVehicleStockReplay& r,bool before) noexcept{
            auto& x=*static_cast<Fixture*>(context);
            return StageNativeVehicleQueueBoundary(&x.d,x.input,r,before);
        };
        ScopedNativeVehicleStockReplay scope(receipt);
        if(fault==1)nativeEyes[1][12]=0.08f;
        if(fault==2)FrameStereoMetadata.eyeFov[0].angleLeft-=0.125f;
        if(fault==3)ExternalAtomicCandidates.simultaneousTargets=2;
        receipt.OpenAtBoundary(true);
        assert(receipt.opaqueStaged==(!fault)&&receipt.failed==bool(fault));
        assert(rawCalls==(fault?0u:8u));
        if(fault)assert(!ExternalAtomicReplayEpoch&&!receipt.StockOnly());
        f.Restored();f.LiveUnchanged();++cases;
    }
    // Exercise real omission and auxiliary receipt callers with one
    // admitted witness. The original stock submissions are not suppressed.
    for(unsigned mode=0;mode<3;++mode)for(unsigned fault=0;fault<5;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.model=2;receipt.orderedStage=true;receipt.stageContext=&f;
        receipt.stageBoundary=[](void* context,NativeVehicleStockReplay& r,bool before) noexcept{
            auto& x=*static_cast<Fixture*>(context);
            return StageNativeVehicleQueueBoundary(&x.d,x.input,r,before);
        };
        ScopedNativeVehicleStockReplay scope(receipt);
        receipt.OpenAtBoundary(true);
        assert(receipt.opaqueStaged&&rawCalls==8);
        auto mutate=[&](){
            if(fault==1||fault==4)FrameStereoMetadata.eyeFov[1].angleLeft+=0.125f;
            if(fault==2)ExternalAtomicCandidates.simultaneousTargets=2;
            if(fault==3)FrameStereoMetadata.valid=false;
        };
        if(mode==0){
            ScopedNativeVehiclePhysical p(true);
            auto ticket=R7CaptureNativeStockOmission();assert(ticket.owner==&receipt);
            mutate();
            if(fault==4){assert(!receipt.StereoCurrent());FrameStereoMetadata.eyeFov[1].angleLeft-=0.125f;}
            ++f.stock[0].draws;
            R7CompleteNativeStockOmission(ticket,0,S_OK);
            assert(receipt.omitted[0]==unsigned(!fault));
            if(fault)assert(receipt.failed&&!ExternalAtomicReplayEpoch);
        }else if(mode==1){
            // Close a balanced original body entry then test the actual
            // independent producer ticket in the intervening native gap.
            {ScopedNativeVehiclePhysical p(true);
             for(unsigned eye=0;eye<2;++eye){
                auto ticket=R7CaptureNativeStockOmission();assert(ticket.owner);
                ++f.stock[eye].draws;R7CompleteNativeStockOmission(ticket,eye,S_OK);
             }}
            receipt.CloseAtBoundary(true);assert(receipt.AuxiliaryGap());
            OutRunVR::GameSemantic::auxSemantic=1;
            ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Primitive,{4,0,1}});
            const R7NativeAuxiliaryStamp stamp{};
            const auto token=stamp.ReservePhysical();assert(token);
            mutate();
            if(fault==4){assert(!stamp.Current());FrameStereoMetadata.eyeFov[1].angleLeft-=0.125f;}
            assert(stamp.RecordShared(token)==(!fault));
            assert(receipt.sharedAuxiliary==unsigned(!fault));
            if(fault)assert(!receipt.StereoCurrent()&&!R7NativeOrderedMainScreenAllowed());
            OutRunVR::GameSemantic::auxSemantic=0;
        }else{
            ScopedNativeVehiclePhysical p(true);
            R7NativeOuterRasterScope outer;
            assert(outer.Active()&&outer.Current());
            mutate();
            if(fault==4){assert(!outer.Current());FrameStereoMetadata.eyeFov[1].angleLeft-=0.125f;}
            outer.Complete(true);
            assert(!receipt.outerRasterScopes&&receipt.failed==bool(fault));
            if(fault)assert(!ExternalAtomicReplayEpoch);
        }
        assert(rawCalls==8&&f.stock[0].pixels==1&&f.stock[1].pixels==1);
        f.Restored();++cases;
    }
    // A whole-vehicle stage must keep the original MRT layout from
    // admission through both eyes, not silently snapshot a changed layout.
    for(unsigned fault=0;fault<3;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        if(fault==1)f.d.onViewportRead=+[](IDirect3DDevice9* d){
            d->onViewportRead=nullptr;ExternalAtomicCandidates.simultaneousTargets=1;
        };
        if(fault==2)f.input.nativeCurrent=[](const ExternalVehicleStageInput&) noexcept {
            ExternalAtomicCandidates.simultaneousTargets=1;return true;
        };
        const auto result=f.Stage();
        if(!fault){assert(result==IsolatedStageResult::Complete&&rawCalls);f.Restored();}
        else {assert(result!=IsolatedStageResult::Complete&&!rawCalls&&!ExternalAtomicReplayEpoch);
            assert(!f.d.rtWrites&&!f.d.depthWrites&&!f.Transfer().handled);}
        ++cases;
    }
    // Direct seed, not only the A2 wrapper: pin capability before the
    // first physical read and refuse a narrowed graph even during Release.
    for(unsigned fault=0;fault<6;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        if(fault==1)f.d.onRtRead=+[](IDirect3DDevice9* d,UINT slot){
            if(slot==0){d->onRtRead=nullptr;ExternalAtomicCandidates.simultaneousTargets=1;}
        };
        if(fault==2)f.d.onViewportRead=+[](IDirect3DDevice9* d){
            d->onViewportRead=nullptr;ExternalAtomicCandidates.simultaneousTargets=1;
        };
        if(fault==3)f.d.onRtRead=+[](IDirect3DDevice9* d,UINT slot){
            if(slot==1){d->onRtRead=nullptr;ExternalAtomicCandidates.simultaneousTargets=1;}
        };
        unsigned rasters=0;
        const auto result=[&](){
            InternalPassScope guard;
            return R7SeedInactivePair(ExternalAtomicCandidates,&f.d,&f.stock[0],&f.stockZ[0],
            [&](IDirect3DSurface9* s){return SetRenderTargetHook.stdcall<HRESULT>(&f.d,0u,s);},
            [&](IDirect3DSurface9* s){return SetDepthStencilSurfaceHook.stdcall<HRESULT>(&f.d,s);},
            [&](){++rasters;
                if(fault==4)ExternalAtomicCandidates.simultaneousTargets=1;
                if(fault==5)f.stock[0].onZeroRelease=+[](){ExternalAtomicCandidates.simultaneousTargets=1;};
                return S_OK;
            },0,1,false,false,true);
        }();
        assert(result==(fault?R7CandidateSeedResult::DirtyRestore:R7CandidateSeedResult::Seeded));
        assert(rasters==unsigned(!fault||fault>=4));
        if(fault>=1&&fault<=3)assert(!f.d.rtWrites&&!f.d.depthWrites);
        if(!fault||fault==5)f.Restored();
        if(fault==4)assert(f.d.rt==&f.priv[0]&&f.d.rtWrites==1&&f.d.depthWrites==2);
        assert(!f.stock[0].refs&&!f.stockZ[0].refs);++cases;
    }
    // A reentrant Release must not erase observed MRT-layout drift or
    // allow a read-only stock omission to claim a clean physical graph.
    for(unsigned fault=0;fault<4;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        if(fault==1)f.stock[0].onZeroRelease=+[](){ExternalAtomicCandidates.simultaneousTargets=1;};
        if(fault==2)f.stock[0].onZeroRelease=+[](){++R7CandidateBoundarySerial;};
        if(fault==3){
            f.d.onRtRead=+[](IDirect3DDevice9* d,UINT slot){
                if(!slot){d->onRtRead=nullptr;ExternalAtomicCandidates.simultaneousTargets=1;}
            };
            f.stock[0].onZeroRelease=+[](){ExternalAtomicCandidates.simultaneousTargets=2;};
        }
        unsigned rasters=0;
        const auto result=R7SeedInactivePair(ExternalAtomicCandidates,&f.d,&f.stock[0],&f.stockZ[0],
            [&](IDirect3DSurface9* s){return SetRenderTargetHook.stdcall<HRESULT>(&f.d,0u,s);},
            [&](IDirect3DSurface9* s){return SetDepthStencilSurfaceHook.stdcall<HRESULT>(&f.d,s);},
            [&](){++rasters;return S_OK;},0,1,false,true,true);
        assert(result==(fault==0?R7CandidateSeedResult::Seeded:
            fault==2?R7CandidateSeedResult::Unavailable:R7CandidateSeedResult::DirtyRestore));
        assert(!rasters&&!f.d.rtWrites&&!f.d.depthWrites&&!f.stock[0].refs&&!f.stockZ[0].refs);
        f.Restored();++cases;
    }
    // A validator may invalidate or replace the pose while preserving the
    // integer pose latch and native frame key. Do not begin the mesh pass.
    for(unsigned fault=0;fault<3;++fault){
        Fixture f;
        if(fault==1)f.input.nativeCurrent=[](const ExternalVehicleStageInput&) noexcept{
            FrameStereoMetadata.valid=false;return true;};
        if(fault==2)f.input.nativeCurrent=[](const ExternalVehicleStageInput&) noexcept{
            ++FrameStereoMetadata.poseSequence;return true;};
        const auto result=f.Stage();
        assert(result==(fault?IsolatedStageResult::Unavailable:IsolatedStageResult::Complete));
        if(fault)assert(!rawCalls&&!ExternalAtomicReplayEpoch&&!f.Transfer().handled);
        else assert(rawCalls==10);
        f.Restored();f.LiveUnchanged();++cases;
    }
    // A stale/no-op material bind must veto the physical DIP, not only the
    // completed pair. Exercise the body, nested dashboard and glass on
    // both eyes using the actual R7 stage callback.
    for(unsigned fault=0;fault<=10;++fault){
        Fixture f;GlobalGpu().materialFaultAt=fault;
        const auto result=f.Stage();
        assert(result==(fault?IsolatedStageResult::Unavailable:IsolatedStageResult::Complete));
        assert(rawCalls==(fault?fault-1:10));
        assert(GlobalGpu().materialChecks==(fault?fault:10));
        if(fault)assert(!ExternalAtomicReplayEpoch&&!f.Transfer().handled);
        f.Restored();f.LiveUnchanged();++cases;
    }
    // A first-output getter may corrupt material without changing any RT
    // pointer. The actual raster thunk must see that mutation before DIP.
    for(bool ordered:{false,true})for(unsigned fault:{0u,1u,4u,10u}){
        Fixture f;GlobalGpu().materialGraphFaultAt=fault;
        const auto result=ordered?f.OrderedNativeStage(34):f.Stage();
        assert(result==(fault?IsolatedStageResult::Unavailable:IsolatedStageResult::Complete));
        assert(rawCalls==(fault?fault-1:10));
        assert(GlobalGpu().materialChecks==(fault?fault:10));
        if(fault){
            assert(GlobalGpu().materialGraphChanged&&!ExternalAtomicReplayEpoch&&!f.Transfer().handled);
            if(ordered)assert(f.stock[0].draws==3&&f.stock[1].draws==3);
        }
        f.Restored();if(!ordered)f.LiveUnchanged();++cases;
    }
    // The material proof can succeed while the other GPU owner is retired
    // synchronously. Do not issue a DIP with an obsolete whole-vehicle key.
    for(unsigned fault=1;fault<=10;++fault){
        Fixture f;GlobalGpu().materialRetireAt=fault;
        assert(f.Stage()==IsolatedStageResult::Unavailable);
        assert(rawCalls==fault-1&&GlobalGpu().materialChecks==fault);
        assert(!ExternalAtomicReplayEpoch&&!f.Transfer().handled);
        f.Restored();f.LiveUnchanged();++cases;
    }
    // Native queue ordered opaque/dashboard/glass path: stock body draws
    // must survive a material proof failure at any private mesh.
    for(unsigned fault=1;fault<=10;++fault){
        Fixture f;GlobalGpu().materialFaultAt=fault;
        assert(f.OrderedNativeStage(34)==IsolatedStageResult::Unavailable);
        assert(rawCalls==fault-1&&GlobalGpu().materialChecks==fault);
        assert(f.stock[0].draws==3&&f.stock[1].draws==3);
        assert(!ExternalAtomicReplayEpoch&&!f.Transfer().handled);
        f.Restored();++cases;
    }
    // Dirty material restoration after the nested dashboard or final
    // body/glass must poison either eye before candidate publication.
    for(unsigned fault:{4u,5u,9u,10u}){
        Fixture f;GlobalGpu().materialRestoreFaultAt=fault;
        assert(f.Stage()==IsolatedStageResult::DirtyRestore);
        assert(rawCalls==fault&&restoreErrors==1);
        assert(!ExternalAtomicReplayEpoch&&!f.Transfer().handled);
        f.Restored();f.LiveUnchanged();++cases;
    }
    // Actual ordered queue API must preserve dirty (not clean decline)
    // diagnostics at each opaque/dashboard/glass owner boundary.
    for(unsigned fault:{2u,4u,6u,8u,9u,10u}){
        Fixture f;GlobalGpu().materialRestoreFaultAt=fault;
        assert(f.OrderedNativeStage(34)==IsolatedStageResult::DirtyRestore);
        assert(rawCalls==fault&&restoreErrors==1);
        assert(!ExternalAtomicReplayEpoch&&!f.Transfer().handled);
        f.Restored();++cases;
    }
    // Outer restore must pin the original capacity before the first
    // physical getter, including a hidden MRT on a narrowed layout.
    for(unsigned fault=0;fault<5;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        if(fault==1||fault==2)f.d.onViewportRead=+[](IDirect3DDevice9* d){
            d->onViewportRead=nullptr;ExternalAtomicCandidates.simultaneousTargets=1;
        };
        if(fault==2)f.d.aux=&unexpectedAux;
        if(fault==3)f.stock[0].onZeroRelease=+[](){ExternalAtomicCandidates.simultaneousTargets=1;};
        if(fault==4)f.stockZ[0].onZeroRelease=+[](){ExternalAtomicCandidates.simultaneousTargets=1;};
        assert(R7VerifyNativeOuterRestore(&f.d,&f.stock[0],&f.stockZ[0],f.d.vp,1)==(!fault));
        assert(!f.stock[0].refs&&!f.stockZ[0].refs&&!unexpectedAux.refs);
        assert(!f.d.rtWrites&&!f.d.depthWrites);++cases;
    }
    // Real ResolveDirectTransport must distinguish asset-only rejection
    // from shared eye-sample corruption, including callbacks during the
    // stock fallback copy. Pose-only loss must not poison the device generation.
    for(unsigned fault=0;fault<5;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
        if(fault==1)FrameStereoMetadata.effectiveEyePosition[1][0]+=0.125f;
        if(fault==2){
            f.input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {
                FrameStereoMetadata.eyeOffset[1][0]+=0.125f;return false;};
            R7NativePublicationInput=f.input;R7NativePublicationRaster=NativeVehicleStageRaster::Capture(f.input);
        }
        if(fault==3||fault==4)++bodyGeneration;
        if(fault==4)copyStereoDriftAt=1;
        const bool ok=ResolveDirectTransport(&f.d,71);
        assert(ok==(fault==0||fault==3));
        if(fault==0)assert(f.slot.producerPending&&R7CaptureAtomicPresent(71));
        if(fault==3)assert(f.slot.producerPending&&!R7CaptureAtomicPresent(71));
        if(fault==1||fault==2||fault==4){
            assert(FrameStereoIncomplete&&!f.slot.published&&!f.slot.producerPending);
            assert(!R7StagedTransportFaultGeneration&&!ExternalAtomicReplayEpoch);
            assert(copyCalls==(fault==4?1u:0u));
        }
        ++cases;
    }
    // The full latched eye sample must survive the native queue and both
    // copies, fence completion and final descriptor, even at the same pose ID.
    for(unsigned fault=0;fault<4;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        if(fault==1)f.input.nativeCurrent=[](const ExternalVehicleStageInput&) noexcept {
            FrameStereoMetadata.eyeOffset[1][0]+=0.125f;return true;};
        if(fault==2)f.input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {
            FrameStereoMetadata.effectiveEyeOrientation[1][0]+=0.125f;return true;};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt)==(fault==0||fault==3));
        if(fault==3){
            FrameStereoMetadata.effectiveEyePosition[1][0]+=0.125f;
            assert(!receipt.StereoCurrent());
            FrameStereoMetadata.effectiveEyePosition[1][0]-=0.125f;
            assert(!receipt.StereoCurrent());
        }
        assert(!rawCalls);++cases;
    }
    for(unsigned fault=0;fault<4;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
        if(fault==1)FrameStereoMetadata.eyeOrientation[1][0]+=0.125f;
        if(fault>=2)copyStereoDriftAt=fault-1;
        auto result=f.Transfer();
        if(!fault)assert(result.handled&&SUCCEEDED(result.hr)&&copyCalls==2);
        else if(fault==1)assert(!result.handled&&!copyCalls);
        else assert(result.handled&&FAILED(result.hr)&&!f.slot.atomicPresentEpoch&&!f.slot.published);
        ++cases;
    }
    for(unsigned fault=0;fault<5;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
        auto primary=f.Queue();auto reserve=R7PrepareAtomicStockReserve(&f.d,primary);
        assert(primary&&reserve&&R7SameTransportStereo(primary.stereo,reserve.stereo));
        if(fault==1)FrameStereoMetadata.effectiveEyePosition[1][0]+=0.125f;
        if(fault==2){++FrameStereoPoseSequence;++FrameStereoMetadata.poseSequence;}
        if(fault==3)onFencePoll=+[](){onFencePoll=nullptr;FrameStereoMetadata.eyeOffset[1][0]+=0.125f;};
        if(fault==4)++bodyGeneration;
        assert(R7PublishAtomicPairOrStock(&f.d,primary,reserve,7,0)==(fault==0||fault==4));
        assert(f.slot.published==(fault==0));
        assert(DirectTransportSlots[reserve.index].published==(fault==4));
        ++cases;
    }
    {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
     auto ticket=f.Queue();assert(f.Complete(ticket));
     auto other=FrameStereoMetadata;other.effectiveEyePosition[0][0]+=0.125f;
     assert(!PublishRenderFrame(OutRunVR::StereoSbsActive,ticket.frame,7,0,
        OutRunVR::StereoFailureNone,&other,false,true,&ticket)&&!f.slot.published);
     assert(f.Publish(ticket));++cases;}
    // Same pose sequence with different asymmetric FOV is not the same
    // projection. Decline before stock omission or stop at the first
    // private draw that invalidates the original stage.
    for(unsigned fault=0;fault<3;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        if(fault==1)f.input.nativeCurrent=[](const ExternalVehicleStageInput&) noexcept {
            FrameStereoMetadata.eyeFov[0].angleLeft-=0.125f;return true;
        };
        if(fault==2)f.input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {
            FrameStereoMetadata.eyeFov[1].angleLeft+=0.125f;return true;
        };
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt)==(!fault));
        assert(!rawCalls&&!f.d.rtWrites);++cases;
    }
    for(unsigned draw=0;draw<=10;++draw){
        Fixture f;rawFovDriftAt=draw;
        const auto result=f.Stage();
        assert(result==(draw?IsolatedStageResult::Unavailable:IsolatedStageResult::Complete));
        assert(rawCalls==(draw?draw:10u));f.Restored();f.LiveUnchanged();
        if(draw)assert(!ExternalAtomicReplayEpoch&&!f.Transfer().handled);
        ++cases;
    }
    for(unsigned fault=0;fault<3;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
        if(fault==1)f.input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {
            FrameStereoMetadata.eyeFov[0].angleLeft-=0.125f;return true;
        };
        if(fault==2)f.input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {
            ExternalAtomicCandidates.simultaneousTargets=2;return true;
        };
        // Preserve the exact immutable callback identity in this focused
        // publication test; callback side effects must still veto the pair.
        R7NativePublicationInput=f.input;
        R7NativePublicationRaster=NativeVehicleStageRaster::Capture(f.input);
        assert(R7StagedVehicleCurrent(&f.d)==(!fault));++cases;
    }
    // The exact completed stage projection/layout is the authority at
    // every later publication check, not the latest metadata snapshot.
    for(unsigned fault=0;fault<4;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
        if(fault==1)FrameStereoMetadata.eyeFov[1].angleLeft+=0.125f;
        if(fault==2)ExternalAtomicCandidates.simultaneousTargets=2;
        if(fault==3)R7StagedVehicleStereo.valid=false;
        assert(R7StagedVehicleCurrent(&f.d)==(!fault));
        if(fault)assert(!f.Transfer().handled&&!copyCalls);
        else assert(f.Transfer().handled&&copyCalls==2);
        ++cases;
    }
    for(unsigned fault=0;fault<3;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);auto ticket=f.Queue();
        if(fault==1)FrameStereoMetadata.eyeFov[0].angleLeft-=0.125f;
        if(fault==2)ExternalAtomicCandidates.simultaneousTargets=2;
        assert(f.Complete(ticket)==(!fault)&&!f.slot.published);
        if(!fault)assert(f.Publish(ticket));
        else assert(!f.Publish(ticket)&&!f.slot.published);
        ++cases;
    }
    // Actual stage StateBlock and seed restoration are independent
    // obligations. After a successor changes physical RT/Z/MRT/geometry,
    // neither may overwrite it. Even the same graph may be owned by an
    // admitted successor. Recover only an unchanged, unclaimed old graph.
    for(unsigned admitted=0;admitted<2;++admitted)
    for(unsigned epoch=0;epoch<2;++epoch)for(unsigned fault=0;fault<6;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        rawSuccessor=1;rawSuccessorFault=fault;rawSuccessorEpoch=epoch;
        rawSuccessorAdmitted=admitted!=0;
        const auto result=f.Stage();
        assert(result==IsolatedStageResult::Unavailable&&rawCalls==1);
        assert(ExternalAtomicReplayEpoch==(admitted?PresentEpoch:0)&&!restoreErrors&&!f.slot.published);
        assert(stateRestoreAttempts==unsigned(!fault&&!admitted));
        if(!fault&&!admitted)f.Restored();
        else {
            assert(f.d.rt==(fault==1?&f.stock[1]:&f.priv[0]));
            assert(f.d.depth==(fault==2?&f.stockZ[1]:&f.privZ[0]));
            assert(f.d.aux==(fault==3?&unexpectedAux:nullptr));
            assert(f.d.vp.Width==(fault==4?640u:800u)&&f.d.scissor.right==(fault==5?640:800));
            assert(f.d.rtWrites==1&&f.d.depthWrites==2&&f.d.viewportWrites==1&&f.d.scissorWrites==1);
        }
        assert(!f.Transfer().handled&&!copyCalls);f.LiveUnchanged();++cases;
    }
    // Real raw entrypoint: candidate retirement before the stock call
    // cannot revoke a new receipt or submit an old draw into a new graph.
    for(unsigned eye=0;eye<2;++eye)for(unsigned epoch=0;epoch<2;++epoch)for(unsigned fault=0;fault<3;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        f.d.rt=&f.stock[eye];f.d.depth=&f.stockZ[eye];
        unsigned privateDraws=0,stockDraws=0;
        auto draw=[&](){
            if(f.d.rt==&f.priv[eye]){
                ++privateDraws;
                if(epoch)++PresentEpoch;else ++R7CandidateBoundarySerial;
                ExternalAtomicReplayEpoch=PresentEpoch;
                if(fault==1){f.d.rt=&f.stock[1-eye];f.d.depth=&f.stockZ[1-eye];}
                if(fault==2){f.d.vp.Width=640;f.d.scissor.right=640;}
            }else ++stockDraws;
            return S_OK;
        };
        const auto result=R7ExecuteRawCandidateVb(&f.d,draw,false,false);
        assert(result==E_FAIL&&privateDraws==1&&!stockDraws&&!restoreErrors);
        assert(ExternalAtomicReplayEpoch==PresentEpoch);
        // The successor is already admitted (ExternalAtomicReplayEpoch==PresentEpoch).
        // Even an identical private graph now belongs to it; never restore
        // the previous frame's stock RT/Z into that graph.
        if(!fault)assert(f.d.rt==&f.priv[eye]&&f.d.depth==&f.privZ[eye]);
        if(fault==1)assert(f.d.rt==&f.stock[1-eye]&&f.d.depth==&f.stockZ[1-eye]);
        if(fault==2)assert(f.d.rt==&f.priv[eye]&&f.d.vp.Width==640&&f.d.scissor.right==640);
        ++cases;
    }
    // Actual ordered body/dashboard/glass stage followed by native HUD
    // UP raw replay and the real pair transport gate. The GPU mesh and
    // sampler are mocked, but the UP owner, both RT/Z transactions, FIFO
    // receipts and pair copy are the actual production functions.
    for(unsigned indexed=0;indexed<2;++indexed)for(unsigned fault=0;fault<7;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.model=2;receipt.orderedStage=true;receipt.stageContext=&f;
        receipt.stageBoundary=[](void* ctx,NativeVehicleStockReplay& r,bool before) noexcept {
            auto& v=*static_cast<Fixture*>(ctx);
            return StageNativeVehicleQueueBoundary(&v.d,v.input,r,before);
        };
        IDirect3DVertexBuffer9 vb{},newVb{};IDirect3DIndexBuffer9 ib{},newIb{};
        unsigned privCalls=0,stockCalls=0;
        {
            ScopedNativeVehicleStockReplay owner(receipt);
            for(unsigned group=0;group<3;++group){
                receipt.OpenAtBoundary(true);
                {ScopedNativeVehiclePhysical p(true);
                 for(unsigned eye=0;eye<2;++eye){
                    auto ticket=R7CaptureNativeStockOmission();assert(ticket.owner);
                    ++f.stock[eye].draws;++f.stockZ[eye].draws;
                    R7CompleteNativeStockOmission(ticket,eye,S_OK);
                 }}
                receipt.CloseAtBoundary(true);
            }
            assert(receipt.AuxiliaryTail()&&rawCalls==10);
            OutRunVR::GameSemantic::auxSemantic=2;
            for(unsigned eye=0;eye<2;++eye){
                f.d.rt=&f.stock[eye];f.d.depth=&f.stockZ[eye];
                f.d.stream=&vb;f.d.indices=&ib;f.d.streamOffset=16;f.d.streamStride=32;
                f.d.streamRestoreFail=eye&&fault==4;
                f.d.indexRestoreFail=eye&&fault==5&&indexed;
                ScopedNativeAuxiliaryRasterShape shape({indexed?NativeAuxiliaryRasterKind::IndexedUP:
                    NativeAuxiliaryRasterKind::PrimitiveUP,{4,1,32}});
                auto hud=[&](){
                    assert(f.d.stream==&vb&&f.d.indices==&ib);
                    f.d.stream=nullptr;if(indexed)f.d.indices=nullptr;
                    if(f.d.rt==&f.priv[eye]){
                        ++privCalls;f.d.rt->pixels=70+eye;
                        if(eye&&((fault>=1&&fault<=3)||fault==6)){
                            if(fault==1)++PresentEpoch;else ++R7CandidateBoundarySerial;
                            ExternalAtomicReplayEpoch=fault==6?0:PresentEpoch;
                            if(fault!=3){f.d.stream=&newVb;f.d.indices=&newIb;f.d.streamOffset=7;f.d.streamStride=24;}
                        }
                    }else{++stockCalls;f.d.rt->pixels=30+eye;}
                    return S_OK;
                };
                const bool reject=eye&&fault&&!(fault==5&&!indexed);
                const auto hr=R7ExecuteRawCandidateVb(&f.d,hud,true,indexed);
                assert(hr==(reject?E_FAIL:S_OK));
                if(reject&&(fault<=3||fault==6)){
                    assert(ExternalAtomicReplayEpoch==(fault==6?0:PresentEpoch)&&!restoreErrors);
                    assert(f.d.stream==(fault==3?nullptr:&newVb));
                    assert(f.d.indices==(fault==3?(indexed?nullptr:&ib):&newIb));
                }
                if(reject)break;
            }
            f.d.rt=&f.stock[0];f.d.depth=&f.stockZ[0];
            OutRunVR::GameSemantic::auxSemantic=0;
        }
        const bool success=!fault||(fault==5&&!indexed);
        const auto result=FinishNativeVehicleReplacement(&f.d,f.input,receipt);
        assert((result==IsolatedStageResult::Complete)==success);
        assert(privCalls==2&&stockCalls==(success?2u:1u));
        auto transfer=f.Transfer();
        assert(transfer.handled==success);
        if(success)assert(SUCCEEDED(transfer.hr)&&f.output[0].pixels==70&&f.output[1].pixels==71&&copyCalls==2);
        else assert(!copyCalls);
        assert(!vb.refs&&!ib.refs&&!newVb.refs&&!newIb.refs);++cases;
    }
    // A geometry getter can change attachments after the first readback.
    // Both isolated eyes must refuse physical raster before it escapes.
    for(unsigned eye=0;eye<2;++eye)for(unsigned fault=1;fault<=3;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        MockGpu::lateAttachmentFault=fault;MockGpu::lateAttachmentDraw=eye*5;
        assert(f.Stage()==IsolatedStageResult::Unavailable);
        assert(rawCalls==eye*5&&!ExternalAtomicReplayEpoch&&!restoreErrors);
        assert(!f.d.aux&&!unexpectedAux.refs);
        f.Restored();f.LiveUnchanged();assert(!f.Transfer().handled);
        assert(!copyCalls&&!f.slot.published);
        ++cases;
    }
    {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
     assert(f.Transfer().handled&&copyCalls==2);++cases;}
    // Admission callback can replace the second callback or the sample
    // before Begin has finished. Never call a replaced/null predicate.
    for(unsigned fault=0;fault<3;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        static ExternalVehicleStageInput* mutableInput;mutableInput=&f.input;
        static unsigned mutation;mutation=fault;
        f.input.nativeCurrent=[](const ExternalVehicleStageInput&) noexcept {
            if(mutation==1)mutableInput->publishCurrent=nullptr;
            if(mutation==2)mutableInput->dashboard.rpm=123.f;
            return true;
        };
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt)==(!fault));
        assert(!rawCalls&&!copyCalls);++cases;
    }
    // Transfer admission must not accept a different same-key publication
    // input installed by the publication callback itself.
    for(unsigned fault=0;fault<5;++fault){
        Fixture f;
        static unsigned mutation;mutation=fault;
        static bool armed;armed=false;
        static unsigned nested;nested=0;
        f.input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {
            if(armed){
                if(mutation==1)R7NativePublicationInput.dashboard.rpm=123.f;
                if(mutation==2)R7NativePublicationInput.publishCurrent=nullptr;
                if(mutation==4){
                    ++nested;
                    assert(!R7StagedVehicleCurrent(ExternalAtomicCandidates.device));
                }
            }
            return true;
        };
        assert(f.NativeStage()==IsolatedStageResult::Complete);
        armed=true;
        if(fault==3)R7NativePublicationInput.dashboard.speedKph=88.f;
        auto tr=f.Transfer();
        const bool accepted=!fault||fault==4;
        assert(tr.handled==accepted&&copyCalls==(accepted?2u:0u)&&!f.slot.published);
        assert((nested!=0)==(fault==4));
        ++cases;
    }
    // The ordered stock leaf can finish successfully yet lose its
    // physical raster during the final native publication validator.
    for(unsigned fault=0;fault<7;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        static unsigned mutation;mutation=fault;
        static bool once;once=false;
        f.input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {
            if(once||!R7NativeCompletedVehicle.present)return true;
            once=true;auto* d=ExternalAtomicCandidates.device;
            if(mutation==1)d->rt=RightEyeSurface;
            if(mutation==2)d->depth=RightEyeDepth;
            if(mutation==3)d->aux=&unexpectedAux;
            if(mutation==4)d->vp.Width=640;
            if(mutation==5)d->scissor.right=640;
            if(mutation==6){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
            return mutation!=2;
        };
        const auto result=f.OrderedNativeStage(33);
        assert(once);
        const bool dirty=fault>=1&&fault<=5;
        assert(result==(!fault?IsolatedStageResult::Complete:
            dirty?IsolatedStageResult::DirtyRestore:IsolatedStageResult::Unavailable));
        assert(restoreErrors==unsigned(dirty));
        assert((ExternalAtomicReplayEpoch==PresentEpoch)==(!fault||fault==6));
        if(!fault)assert(f.Transfer().handled&&copyCalls==2);
        else assert(!f.Transfer().handled&&!copyCalls);
        ++cases;
    }
    // The callback returns before Finish's final physical readback.
    // A getter in that readback must not transfer a provisional pair.
    for(unsigned fault=0;fault<2;++fault){
        Fixture f;
        static Fixture* active;active=&f;
        static bool mutated;mutated=fault!=0;
        static unsigned nested;nested=0;
        f.input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {
            if(R7NativeCompletedVehicle.present&&R7NativeFinishInFlight){
                auto* d=ExternalAtomicCandidates.device;
                d->onViewportRead=+[](IDirect3DDevice9* dev){
                    dev->onViewportRead=nullptr;
                    ++nested;
                    assert(R7NativeFinishInFlight);
                    assert(!R7StagedVehicleCurrent(dev));
                    assert(!active->Transfer().handled&&!copyCalls&&!fenceCalls);
                    if(mutated)++R7AuxiliaryContentSerial;
                };
            }
            return true;
        };
        const auto result=f.OrderedNativeStage(33);
        assert(nested==1&&!R7NativeFinishInFlight&&!copyCalls);
        // The serial changes inside the physical graph proof, so the
        // actual restore owner reports dirty rather than clean decline.
        assert(result==(fault?IsolatedStageResult::DirtyRestore:IsolatedStageResult::Complete));
        assert(restoreErrors==fault);
        assert(f.Transfer().handled==!fault&&copyCalls==(fault?0u:2u));
        ++cases;
    }
    // Candidate-only native publication validation can synchronously
    // start an active query, stateblock recording or Reset. Such a
    // candidate cannot be copied or certified even when its pose is valid.
    for(unsigned when=0;when<2;++when)for(unsigned fault=0;fault<5;++fault){
        Fixture f;
        static unsigned injection;injection=fault;
        static bool armed;armed=false;
        f.input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {
            if(armed&&R7NativeCompletedVehicle.present){
                if(injection==1)ActiveOcclusionQueries=1;
                if(injection==2)OcclusionQueryTrackingUnavailable=true;
                if(injection==3)OutRunVR::State::StateBlockTracker::recording=true;
                if(injection==4)R7CandidateResetInFlight=true;
            }
            return true;
        };
        armed=when==0;
        const auto result=f.OrderedNativeStage(33);
        assert(result==((!when&&fault)?IsolatedStageResult::Unavailable:IsolatedStageResult::Complete));
        assert(!restoreErrors&&!copyCalls);
        if(when)armed=true;
        if(!when)R7CandidateResetInFlight=false;
        const auto transfer=f.Transfer();
        assert(transfer.handled==(!fault||(when&&fault==4)));
        if(when&&fault==4)assert(FAILED(transfer.hr));
        assert(copyCalls==(fault?0u:2u));
        ActiveOcclusionQueries=0;OcclusionQueryTrackingUnavailable=false;
        OutRunVR::State::StateBlockTracker::recording=false;R7CandidateResetInFlight=false;
        ++cases;
    }
    // Native admission itself is a physical callback boundary. A
    // recursive stage must not draw a second body, and an early graph
    // mutation (including geometry) must never be adopted as stock state.
    for(unsigned fault=0;fault<8;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        static Fixture* active;active=&f;
        static unsigned mutation;mutation=fault;
        static bool once;once=false;
        f.input.nativeCurrent=[](const ExternalVehicleStageInput&) noexcept {
            if(once)return true;
            once=true;
            auto& f=*active;
            if(mutation==1)f.d.rt=&f.stock[1];
            if(mutation==2)f.d.depth=&f.stockZ[1];
            if(mutation==3)f.d.aux=&unexpectedAux;
            if(mutation==4)f.d.vp.Width=640;
            if(mutation==5)f.d.scissor.right=640;
            if(mutation==6){
                assert(StageExternalVehiclePair(&f.d,f.input)==IsolatedStageResult::Unavailable);
                assert(!rawCalls);
            }
            if(mutation==7){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
            return mutation!=2;
        };
        const auto result=f.Stage();
        const bool complete=!fault||fault==6;
        const bool dirty=fault>=1&&fault<=5;
        assert(result==(complete?IsolatedStageResult::Complete:
            dirty?IsolatedStageResult::DirtyRestore:IsolatedStageResult::Unavailable));
        assert(rawCalls==(complete?10u:0u)&&restoreErrors==unsigned(dirty));
        assert((ExternalAtomicReplayEpoch==PresentEpoch)==(complete||fault==7));
        if(!complete){assert(!f.Transfer().handled&&!copyCalls);}
        else {f.Restored();assert(f.Transfer().handled&&copyCalls==2);}
        ++cases;
    }
    // Recursive admission is declined without modifying the inner receipt.
    {Fixture f;NativeVehicleStockReplay receipt{};
     static Fixture* active;active=&f;
     static bool nested;nested=false;
     f.input.nativeCurrent=[](const ExternalVehicleStageInput&) noexcept {
        if(!nested){nested=true;NativeVehicleStockReplay inner{};inner.model=42;
            assert(!BeginNativeVehicleReplacement(&active->d,active->input,inner)&&inner.model==42);}
        return true;
     };
     assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt)&&nested&&!rawCalls);++cases;}
    // Begin's actual two validators may decline without touching the
    // original graph, but cannot change it and authorize stock omission.
    for(unsigned fault=0;fault<5;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        static unsigned mutation;mutation=fault;
        f.input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {
            auto* d=ExternalAtomicCandidates.device;
            if(mutation==1)d->rt=RightEyeSurface;
            if(mutation==2)d->vp.Width=640;
            if(mutation==3)d->scissor.right=640;
            if(mutation==4){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
            return mutation!=1;
        };
        NativeVehicleStockReplay receipt{};receipt.model=42;
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt)==(!fault));
        assert(!rawCalls&&!copyCalls&&restoreErrors==unsigned(fault>=1&&fault<=3));
        assert((ExternalAtomicReplayEpoch==PresentEpoch)==(!fault||fault==4));
        if(fault)assert(receipt.model==42);
        ++cases;
    }
    // Actual Begin: an unrecorded c64 mutation in either validator is
    // dirty even on a declined callback. A recorded new writer is not
    // restored by the obsolete admission. Recursive staging is declined.
    for(unsigned fault=0;fault<8;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};receipt.model=42;
        static unsigned mutation;mutation=fault;
        static Fixture* active;active=&f;
        f.input.nativeCurrent=[](const ExternalVehicleStageInput&) noexcept {
            if(mutation==1||mutation==2)active->d.wvp[0]+=2;
            if(mutation==6){OutRunVR::InternalWvp::NoteOriginalWrite();active->d.wvp[0]=77;}
            if(mutation==4){
                assert(StageExternalVehiclePair(&active->d,active->input)==IsolatedStageResult::Unavailable);
                assert(!rawCalls);
            }
            return mutation!=2;
        };
        f.input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {
            if(mutation==3)active->d.wvp[0]+=2;
            if(mutation==5){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
            return true;
        };
        if(fault==7)f.d.onViewportRead=+[](IDirect3DDevice9* d){d->onViewportRead=nullptr;d->wvp[0]+=2;};
        const bool ok=!fault||fault==4;
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt)==ok);
        assert(!rawCalls&&!copyCalls&&restoreErrors==unsigned((fault>=1&&fault<=3)||fault==7));
        assert((ExternalAtomicReplayEpoch==PresentEpoch)==(ok||fault==5||fault==6));
        if(!ok)assert(receipt.model==42);
        ++cases;
    }
    // The real ordered queue caller must stop staging when a validator
    // mutates the stock graph before opaque or glass. A clean leaf reaches
    // the real transfer; a failed leaf retains both native stock eyes.
    for(unsigned phase=0;phase<2;++phase)for(unsigned fault=0;fault<4;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        static unsigned at,mutation;at=phase;mutation=fault;
        static bool once;once=false;
        f.input.nativeCurrent=[](const ExternalVehicleStageInput&) noexcept {
            auto* replay=ActiveNativeVehicleStockReplay;
            if(once||!replay||replay->closed!=(at?3u:0u))return true;
            once=true;auto* d=ExternalAtomicCandidates.device;
            if(mutation==1)d->rt=RightEyeSurface;
            if(mutation==2)d->depth=RightEyeDepth;
            if(mutation==3)d->scissor.right=640;
            return mutation!=2;
        };
        const auto result=f.OrderedNativeStage(33);
        assert(once&&result==(fault?IsolatedStageResult::DirtyRestore:IsolatedStageResult::Complete));
        assert(rawCalls==(fault?(phase?8u:0u):10u));
        assert(f.stock[0].draws==3&&f.stock[1].draws==3);
        if(fault){assert(restoreErrors==1&&!ExternalAtomicReplayEpoch&&!f.Transfer().handled&&!copyCalls);}
        else {f.Restored();assert(f.Transfer().handled&&copyCalls==2);}
        ++cases;
    }
    // The final native callback runs outside the private pass. Whether
    // it admits or declines the native selection, a changed stock RT/Z
    // must be dirty, never a clean fallback or transferable pair.
    for(unsigned fault=0;fault<2;++fault){
        Fixture f;
        f.input.nativeCurrent=fault==0?
            +[](const ExternalVehicleStageInput&) noexcept {
                if(rawCalls==10&&!InternalStereoPass){ExternalAtomicCandidates.device->rt=RightEyeSurface;return false;}
                return true;
            }:
            +[](const ExternalVehicleStageInput&) noexcept {
                if(rawCalls==10&&!InternalStereoPass){ExternalAtomicCandidates.device->depth=RightEyeDepth;return true;}
                return true;
            };
        assert(f.Stage()==IsolatedStageResult::DirtyRestore);
        assert(rawCalls==10&&restoreErrors==1&&!ExternalAtomicReplayEpoch);
        f.LiveUnchanged();assert(!f.Transfer().handled&&!copyCalls&&!f.slot.published);
        ++cases;
    }
    // Actual main-eye consumer and final transfer owner. A sampler-side
    // escape after native staging cannot transfer the candidate pair.
    for(unsigned eye=0;eye<2;++eye)for(unsigned fault=0;fault<4;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        assert(f.NativeStage()==IsolatedStageResult::Complete);
        f.d.rt=&f.stock[eye];f.d.depth=&f.stockZ[eye];
        mainSamplerOutputFault=fault;
        unsigned draws=0;auto draw=[&](){
            assert(f.d.rt==&f.priv[eye]&&f.d.depth==&f.privZ[eye]&&!f.d.aux);
            ++draws;return S_OK;};
        const auto result=R7ReplayInactiveDraw(&f.d,eye,&f.stock[eye],&f.stockZ[eye],draw,false,false);
        mainSamplerOutputFault=0;
        assert(result==(fault?R7CandidateSeedResult::Unavailable:R7CandidateSeedResult::Seeded));
        assert(draws==unsigned(!fault)&&f.d.rt==&f.stock[eye]&&f.d.depth==&f.stockZ[eye]&&!f.d.aux);
        f.d.rt=&f.stock[0];f.d.depth=&f.stockZ[0];
        if(fault){assert(!f.Transfer().handled&&!copyCalls&&!f.slot.published);}
        else {assert(f.Transfer().handled&&copyCalls==2);}
        ++cases;
    }
    // A late live capture mutation must not be overwritten by a private
    // bind, nor allow a raw stock Clear/Draw into an unrelated attachment.
    for(unsigned eye=0;eye<2;++eye)for(unsigned fault=0;fault<3;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        assert(f.NativeStage()==IsolatedStageResult::Complete);
        f.d.rt=&f.stock[eye];f.d.depth=&f.stockZ[eye];
        if(fault==1)f.d.scissorReadRt=&f.priv[1-eye];
        if(fault==2)f.d.scissorReadDepth=&f.privZ[1-eye];
        f.d.scissorReadDelay=1;
        const auto before=f.d.rtWrites;
        unsigned stock=0,priv=0;
        auto draw=[&](){
            if(f.d.rt==&f.priv[eye])++priv;else ++stock;
            return S_OK;};
        const auto hr=R7ExecuteRawCandidateVb(&f.d,draw,false,false,D3DCLEAR_TARGET,true,17);
        assert(hr==(fault?E_FAIL:S_OK));
        assert(stock==unsigned(!fault)&&priv==unsigned(!fault));
        if(fault)assert(f.d.rtWrites==before&&!ExternalAtomicReplayEpoch);
        f.d.rt=&f.stock[0];f.d.depth=&f.stockZ[0];
        if(fault)assert(!f.Transfer().handled&&!copyCalls);
        else assert(f.Transfer().handled&&copyCalls==2);
        ++cases;
    }
    // The actual omission read-only proof and final outer restore must
    // also reject a viewport callback that changes the live graph.
    for(unsigned fault=0;fault<4;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        static unsigned injected;injected=fault;
        f.d.onViewportRead=+[](IDirect3DDevice9* d){
            d->onViewportRead=nullptr;
            if(injected==1)d->rt=RightEyeSurface;
            if(injected==2)d->depth=RightEyeDepth;
            if(injected==3)d->aux=&unexpectedAux;
        };
        assert(R7VerifyNativeOuterRestore(&f.d,&f.stock[0],&f.stockZ[0],f.d.vp,1)==(!fault));
        f.d.rt=&f.stock[0];f.d.depth=&f.stockZ[0];f.d.aux=nullptr;
        f.d.scissorReadDelay=2;
        f.d.scissorReadRt=fault==1?&f.stock[1]:nullptr;
        f.d.scissorReadDepth=fault==2?&f.stockZ[1]:nullptr;
        f.d.scissorReadAux=fault==3?&unexpectedAux:nullptr;
        auto never=[](){assert(false);return E_FAIL;};
        const auto writes=f.d.rtWrites;
        const auto result=R7ReplayInactiveEye(&f.d,0,&f.stock[0],&f.stockZ[0],never,true);
        assert(result==(fault?R7CandidateSeedResult::DirtyRestore:R7CandidateSeedResult::Seeded));
        assert(f.d.rtWrites==writes);
        if(fault)assert(!ExternalAtomicReplayEpoch);
        f.d.rt=&f.stock[0];f.d.depth=&f.stockZ[0];f.d.aux=nullptr;
        ++cases;
    }
    // A physical frame boundary at the write-mask getter retires the
    // original command, even if its stock graph remains unchanged.
    // Never issue the old stock/private DIP into that new frame.
    for(unsigned fault=0;fault<5;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        assert(f.NativeStage()==IsolatedStageResult::Complete);
        LastMainDepthClearStamp.flags=D3DCLEAR_ZBUFFER;
        static unsigned injection;injection=fault;
        if(fault)onDepthMaskRead=+[](IDirect3DDevice9* d){
            ++R7CandidateBoundarySerial;ExternalAtomicReplayEpoch=0;
            if(injection==2)d->rt=RightEyeSurface;
            if(injection==3)d->depth=RightEyeDepth;
            if(injection==4)d->aux=&unexpectedAux;
        };
        unsigned stock=0,priv=0;
        auto draw=[&](){if(f.d.rt==&f.priv[0])++priv;else ++stock;return S_OK;};
        assert(R7ExecuteRawCandidateVb(&f.d,draw)==(fault?E_FAIL:S_OK));
        assert(priv==unsigned(!fault)&&stock==unsigned(!fault));
        LastMainDepthClearStamp.flags=0;f.d.rt=&f.stock[0];f.d.depth=&f.stockZ[0];f.d.aux=nullptr;
        if(fault)assert(!ExternalAtomicReplayEpoch&&!f.Transfer().handled);
        else assert(f.Transfer().handled&&copyCalls==2);
        ++cases;
    }
    // A seed's own pre-bind proof must read depth after the last MRT
    // getter. A false-success live Z capture cannot become private work.
    for(unsigned fault=0;fault<2;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        if(fault){
            f.d.scissorReadDelay=2;
            f.d.corruptDepthAfterScissor=true;
        }
        unsigned calls=0;
        auto draw=[&](){++calls;return S_OK;};
        const auto result=R7ReplayInactiveEye(&f.d,0,&f.stock[0],&f.stockZ[0],draw);
        assert(result==(fault?R7CandidateSeedResult::DirtyRestore:R7CandidateSeedResult::Seeded));
        assert(calls==unsigned(!fault));
        f.d.depth=&f.stockZ[0];f.d.aux=nullptr;
        ++cases;
    }
    // Saved live COM references outlive the private raster and restore.
    // Their final Release can change the physical target before stock IO.
    for(unsigned eye=0;eye<2;++eye)for(unsigned fault=0;fault<6;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        assert(f.NativeStage()==IsolatedStageResult::Complete);
        f.d.rt=&f.stock[eye];f.d.depth=&f.stockZ[eye];
        static unsigned selected,mutation;selected=eye;mutation=fault;
        unsigned priv=0,stock=0;
        auto draw=[&](){
            if(f.d.rt==&f.priv[eye]){
                ++priv;
                if(fault)f.stock[eye].onZeroRelease=+[](){
                    auto* d=ExternalAtomicCandidates.device;
                    if(mutation==1)d->rt=ExternalAtomicCandidates.eyes[1-selected].color;
                    if(mutation==2)d->depth=ExternalAtomicCandidates.eyes[1-selected].depth;
                    if(mutation==3)d->aux=&unexpectedAux;
                    if(mutation==4)d->vp.MinZ=0.25f;
                    if(mutation==5)--d->scissor.right;
                };
                if(fault==3)return E_FAIL;
            }else ++stock;
            return S_OK;
        };
        const auto hr=R7ExecuteRawCandidateVb(&f.d,draw,false,false);
        assert(hr==(fault?E_FAIL:S_OK)&&priv==1&&stock==unsigned(!fault));
        f.d.rt=&f.stock[0];f.d.depth=&f.stockZ[0];f.d.aux=nullptr;
        if(fault)assert(!ExternalAtomicReplayEpoch&&!f.Transfer().handled&&!copyCalls);
        else assert(f.Transfer().handled&&copyCalls==2);
        ++cases;
    }
    // R22 actual outer raster restore: no stale writes after Reset,
    // including Reset from viewport/scissor setters and nested replay.
    for(unsigned fault=0;fault<6;++fault){
        Fixture f;
        {
            R22ReplayScope scope(&f.d);assert(scope.stateValid);
            R22InternalViewportTouched=true;R22InternalRasterTouched=true;
            if(fault==1)++ExternalAtomicCandidates.generation;
            if(fault==2)f.d.retireOnViewport=true;
            if(fault==3)f.d.retireOnScissor=true;
            if(fault==4){++ExternalAtomicCandidates.generation;R22ReplayScope nested(&f.d);assert(!nested.stateValid);}
            if(fault==5)f.d.rejectViewportWidth=f.d.vp.Width;
        }
        assert(!R22InternalReplayDepth&&!R22ReplayGeneration&&!R22GameScissor.Valid());
        assert(f.d.viewportWrites==(fault!=1&&fault!=4?1u:0u));
        assert(f.d.scissorWrites==(fault==0||fault==3||fault==5?1u:0u));
        assert(f.d.scissorEnableWrites==(fault==0||fault==5?1u:0u));
        ++cases;
    }
    // Present and physical chain retirement, independent of generation.
    for(unsigned mode:{1u,2u})for(unsigned fault=0;fault<5;++fault){
        Fixture f;const auto generation=ExternalAtomicCandidates.generation;
        {
            R22ReplayScope scope(&f.d);assert(scope.stateValid);
            R22InternalViewportTouched=true;R22InternalRasterTouched=true;
            if(fault==1||fault==4){
                if(mode==1)++PresentEpoch;else ++R7CandidateBoundarySerial;
                if(fault==4){R22ReplayScope nested(&f.d);assert(!nested.stateValid);}
            }
            if(fault==2)f.d.frameRetireOnViewport=mode;
            if(fault==3)f.d.frameRetireOnScissor=mode;
        }
        assert(ExternalAtomicCandidates.generation==generation);
        assert(!R22InternalReplayDepth&&!R22ReplayGeneration&&!R22GameScissor.Valid());
        assert(f.d.viewportWrites==unsigned(fault==0||fault==2||fault==3));
        assert(f.d.scissorWrites==unsigned(fault==0||fault==3));
        assert(f.d.scissorEnableWrites==unsigned(fault==0));++cases;
    }
    // Real production capture cannot assemble a snapshot across frames.
    for(unsigned mode:{1u,2u,3u})for(unsigned phase=0;phase<=3;++phase){
        Fixture f;f.d.rasterCaptureRetireAt=phase;f.d.rasterCaptureRetireMode=mode;
        {
            R22ReplayScope scope(&f.d);
            assert(scope.stateValid==!phase&&scope.Current()==!phase);
            if(phase)assert(!R22GameScissor.Valid());
            R22InternalViewportTouched=true;R22InternalRasterTouched=true;
        }
        assert(f.d.rasterCaptureReads==(phase?phase:3u));
        assert(f.d.viewportWrites==unsigned(!phase)&&f.d.scissorWrites==unsigned(!phase)&&f.d.scissorEnableWrites==unsigned(!phase));
        ++cases;
    }
    // R32 actual restore owner, including skipped full viewport, depthless,
    // batch failure recovery, generation retirement and native c64 readback.
    for(unsigned fault=0;fault<10;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.orderedStage=receipt.opaqueStaged=receipt.glassStaged=true;
        receipt.opened=receipt.closed=3;receipt.physicalEntries=3;
        receipt.omitted[0]=receipt.omitted[1]=1;
        ScopedNativeVehicleStockReplay owner(receipt);
        R29OwnerEyeScope outer;float saved[16];for(unsigned i=0;i<16;++i)saved[i]=float(i+1);
        auto vp=f.d.vp;auto* depth=fault==1?nullptr:&f.stockZ[0];
        f.d.rt=&f.stock[1];f.d.depth=fault==1?nullptr:&f.stockZ[1];
        f.d.retireOnRt=fault==3;f.d.retireOnDepth=fault==4;
        r32BatchFail=fault==5||fault==6;f.d.wvpFailAt=fault==6?2:0;
        f.d.wvpReadFail=fault==7;f.d.wvpReadMismatch=fault==8;
        if(fault==9)++ExternalAtomicCandidates.generation;
        bool ok=false;
        {InternalPassScope guard;ok=R32RestoreRightPassState(&f.d,&f.stock[0],depth,vp,saved,true,fault==1,fault==2,outer);}
        assert(ok==(fault<3||fault==5));
        if(fault==1)assert(!f.d.depthWrites);
        if(fault==2)assert(!f.d.viewportWrites);
        if(fault==3)assert(!f.d.depthWrites&&!f.d.viewportWrites&&!f.d.wvpWrites);
        if(fault==4)assert(!f.d.viewportWrites&&!f.d.wvpWrites);
        if(fault==5||fault==6)assert(f.d.wvpWrites==4);
        if(fault==9)assert(!f.d.rtWrites&&!f.d.depthWrites&&!f.d.viewportWrites&&!f.d.wvpWrites);
        outer.Complete(ok,&f.d,&f.stock[0],depth,vp);
        assert(!receipt.outerRasterScopes&&receipt.Ready()==ok);
        r32BatchFail=false;++cases;
    }
    // Native upper eye owner executes the same physical clip service as
    // R30/R33 and the R32 restore bridge. Simulate RT-reset clip loss,
    // candidate-only decline, driver no-op, physical retirement and null Z.
    for(bool depthless:{false,true})for(unsigned fault=0;fault<10;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.orderedStage=receipt.opaqueStaged=receipt.glassStaged=true;
        receipt.opened=receipt.closed=3;receipt.physicalEntries=3;
        receipt.omitted[0]=receipt.omitted[1]=1;
        if(depthless){f.d.depth=nullptr;TrackedDepthStencil=nullptr;}
        f.d.scissor.left=20;f.d.scissor.right=780;
        const auto clip=f.d.scissor;const auto vp=f.d.vp;
        const auto frame=R7EyeStateFrame();
        f.d.resetClipOnRt=fault!=1;
        {
            ScopedNativeVehicleStockReplay native(receipt);
            R29OwnerEyeScope outer;
            assert(outer.NativeActive()&&!receipt.Ready());
            if(fault==2)f.d.clipReadFail=true;
            if(fault==3){f.d.scissorReadDelay=1;f.d.scissorReadRt=&f.stock[1];}
            const bool captured=outer.CaptureClip(&f.d,vp);
            assert(captured==(fault!=3));
            if(fault==3){outer.Complete(false);assert(!f.d.rtWrites&&!f.d.scissorWrites);++cases;continue;}
            f.d.clipReadFail=false;
            if(fault==2)assert(!ExternalAtomicReplayEpoch);
            if(fault==4)ExternalAtomicReplayEpoch=0;
            const unsigned before=f.d.scissorWrites;
            bool right=false,restored=false;
            {
                InternalPassScope guard;
                assert(R29OwnerCallOriginalSetRenderTarget(&f.d,0,&f.stock[1])==S_OK);
                if(!depthless)assert(R29OwnerCallOriginalSetDepthStencilSurface(&f.d,&f.stockZ[1])==S_OK);
                if(fault==5)f.d.clipSetNoOp=true;
                if(fault==6)f.d.clipSetFail=true;
                if(fault==7)f.d.frameRetireOnScissor=1;
                if(fault==8){f.d.aux=&unexpectedAux;ExternalAtomicCandidates.simultaneousTargets=2;}
                right=outer.ApplyClip(&f.d,&f.stock[1],depthless?nullptr:&f.stockZ[1],vp);
                assert(right==(fault<5||fault==9));
                if(right&&fault!=2)assert(!std::memcmp(&f.d.scissor,&clip,sizeof(clip)));
                if(fault==7){
                    const auto writes=f.d.scissorWrites;
                    assert(!outer.Restore(&f.d,&f.stock[0],depthless?nullptr:&f.stockZ[0],vp,nullptr,false,depthless));
                    assert(f.d.scissorWrites==writes&&f.d.rt==&f.stock[1]&&R7EyeStateFrame()!=frame);
                }else{
                    f.d.clipSetNoOp=f.d.clipSetFail=false;f.d.aux=nullptr;
                    restored=R32RestoreRightPassState(&f.d,&f.stock[0],depthless?nullptr:&f.stockZ[0],vp,nullptr,false,depthless,false,outer);
                    assert(restored&&f.d.rt==&f.stock[0]);
                    if(fault!=2)assert(!std::memcmp(&f.d.scissor,&clip,sizeof(clip)));
                }
            }
            if(fault==9)--f.d.scissor.right;
            outer.Complete(right&&restored,&f.d,&f.stock[0],depthless?nullptr:&f.stockZ[0],vp);
            assert(!receipt.outerRasterScopes);
            assert(receipt.Ready()==(fault<2));
            if(fault==0)assert(f.d.scissorWrites-before==2);
            if(fault==1||fault==2)assert(f.d.scissorWrites==before);
        }
        ++cases;
    }
    // Ordinary v0.03 path never captures or installs the optional clip.
    {Fixture f;R29OwnerEyeScope outer;const auto reads=f.d.clipReads,writes=f.d.scissorWrites;
     assert(outer.CaptureClip(&f.d,f.d.vp)&&outer.ApplyClip(&f.d,&f.stock[0],&f.stockZ[0],f.d.vp));
     assert(f.d.clipReads==reads&&f.d.scissorWrites==writes);outer.Complete(true);++cases;}
    // Actual top-level ClearDest with retained scene Z and physical
    // color/depth Clear: reset clip on both RT switches, preserve both
    // candidate/stock eyes, and reject no-op restore or reentrant retirement.
    for(unsigned mode=0;mode<3;++mode)for(unsigned fault=0;fault<7;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.model=2;receipt.orderedStage=receipt.opaqueStaged=receipt.glassStaged=true;
        receipt.opened=receipt.closed=3;receipt.physicalEntries=3;receipt.omitted[0]=receipt.omitted[1]=1;
        if(!mode)f.d.depth=TrackedDepthStencil=nullptr;
        f.d.resetClipOnRt=true;
        f.d.scissor.left=10;f.d.scissor.right=790;
        ClearHook={};ClearHook.expected=f.d.scissor;
        const auto z0=f.privZ[0].draws,z1=f.privZ[1].draws;
        ClearHook.failPrivateRight=fault==1;ClearHook.mutateStockRight=fault==2;ClearHook.retireRight=fault==3;
        if(fault==4)f.d.clipSetNoOp=true;
        if(fault==5)f.d.clipSetFail=true;
        ClearHook.dirtyPrivateLeft=fault==6;
        // No-op/failing setters also affect seed restoration, so no
        // assumption about how many private calls escape in those cases.
        ScopedNativeVehicleStockReplay owner(receipt);
        const DWORD flags=D3DCLEAR_TARGET|(mode==2?D3DCLEAR_ZBUFFER:0);
        const auto hr=ClearDest(&f.d,0,nullptr,flags,37,0.25f,0);
        if(fault==0){assert(hr==S_OK&&receipt.Ready()&&ClearHook.privateCalls==2&&ClearHook.stockCalls==2);
            assert(f.priv[0].pixels==37&&f.priv[1].pixels==37&&f.stock[0].pixels==37&&f.stock[1].pixels==37);}
        else{assert(!receipt.Ready()||!ExternalAtomicReplayEpoch||fault==3);}
        if(fault!=3)assert(!receipt.openRasterTicket);
        if(fault==6)assert(hr==E_FAIL&&ClearHook.privateCalls==1&&!ClearHook.stockCalls&&receipt.failed);
        if(fault<=2){assert(f.d.rt==&f.stock[0]&&f.d.depth==(mode?&f.stockZ[0]:nullptr)&&
            !std::memcmp(&f.d.scissor,&ClearHook.expected,sizeof(RECT)));
            if(fault==1)assert(hr==S_OK&&ClearHook.stockCalls==2&&!ExternalAtomicReplayEpoch);
            if(fault==2)assert(!ExternalAtomicReplayEpoch);}
        if(mode!=2)assert(f.privZ[0].draws==z0&&f.privZ[1].draws==z1);
        else if(!fault)assert(f.privZ[0].draws==z0+1&&f.privZ[1].draws==z1+1);
        ++cases;
    }
    // Actual split-TU R29 bridge and R7 restore. A stale generation never
    // writes saved RT/Z/viewport; native publication waits for final readback.
    for(unsigned fault=0;fault<8;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.orderedStage=receipt.opaqueStaged=receipt.glassStaged=true;
        receipt.opened=receipt.closed=3;receipt.physicalEntries=3;
        receipt.omitted[0]=receipt.omitted[1]=1;
        ScopedNativeVehicleStockReplay owner(receipt);
        const auto vp=f.d.vp;
        auto* depth=fault==1?nullptr:&f.stockZ[0];
        {
            R29OwnerEyeScope outer;
            assert(outer.Current()&&outer.NativeActive()&&!receipt.Ready());
            f.d.rt=&f.stock[1];f.d.depth=fault==1?nullptr:&f.stockZ[1];
            if(fault==2)++ExternalAtomicCandidates.generation;
            if(fault==3)f.d.depthBindNoOp=true;
            if(fault==4)f.d.rejectViewportWidth=vp.Width;
            bool restored=false;
            {InternalPassScope guard;restored=outer.Restore(&f.d,&f.stock[0],depth,vp,nullptr,false,fault==1);}
            assert(restored==(fault!=2&&fault!=4));
            if(fault==2)assert(f.d.rt==&f.stock[1]&&f.d.depth==&f.stockZ[1]);
            if(fault==5)f.d.aux=&f.priv[0],ExternalAtomicCandidates.simultaneousTargets=2;
            if(fault==6)++R7AuxiliaryContentSerial;
            const auto serial=outer.ContentSerial();
            if(fault==6)++R7AuxiliaryContentSerial;
            if(fault!=7)outer.Complete(restored&&outer.ReadbackCurrent(serial),&f.d,&f.stock[0],depth,vp);
        }
        assert(!receipt.outerRasterScopes);
        if(fault<2)assert(receipt.Ready()&&ExternalAtomicReplayEpoch==PresentEpoch);
        else assert(receipt.failed&&!receipt.Ready());
        ++cases;
    }
    // Actual generation-aware restore: independent c64 recovery after
    // ordinary failure, but no additional RT/Z/viewport/constant writes
    // after a physical callback retires the resource generation.
    for(unsigned fault=0;fault<7;++fault){
        Fixture f;R29OwnerEyeScope outer;
        assert(!outer.NativeActive()&&outer.Current());
        float saved[16];for(unsigned i=0;i<16;++i)saved[i]=float(i+1);
        auto vp=f.d.vp;
        if(fault==1)f.d.retireOnRt=true;
        if(fault==2)f.d.retireOnDepth=true;
        if(fault==3)f.d.wvpFailAt=2;
        if(fault==4)f.d.wvpRetireAt=2;
        if(fault==5)f.d.retireOnRt=true;
        if(fault==6)++ExternalAtomicCandidates.generation;
        bool ok=false;
        {InternalPassScope guard;
         ok=fault>=3&&fault<=4?outer.RestoreWvp(&f.d,saved):
            outer.Restore(&f.d,&f.stock[0],&f.stockZ[0],vp,saved,true,fault==5);}
        assert(ok==(fault==0));
        if(!fault)assert(f.d.rtWrites==1&&f.d.depthWrites==1&&f.d.viewportWrites==1&&f.d.wvpWrites==4);
        if(fault==1||fault==5)assert(f.d.rtWrites==1&&!f.d.depthWrites&&!f.d.viewportWrites&&!f.d.wvpWrites);
        if(fault==2)assert(f.d.rtWrites==1&&f.d.depthWrites==1&&!f.d.viewportWrites&&!f.d.wvpWrites);
        if(fault==3)assert(f.d.wvpWrites==4&&f.d.wvp[0]==1&&f.d.wvp[4]==0&&f.d.wvp[8]==9&&f.d.wvp[12]==13);
        if(fault==4)assert(f.d.wvpWrites==2&&f.d.wvp[8]==0&&f.d.wvp[12]==0);
        if(fault==6)assert(!f.d.rtWrites&&!f.d.depthWrites&&!f.d.viewportWrites&&!f.d.wvpWrites);
        outer.Complete(ok);++cases;
    }
    // Same resource generation does not imply the same physical frame.
    for(unsigned mode:{1u,2u})for(unsigned route:{0u,1u,2u})for(unsigned phase:{0u,1u,2u,3u}){
        Fixture f;R29OwnerEyeScope outer;
        float saved[16]{};auto vp=f.d.vp;
        const auto generation=ExternalAtomicCandidates.generation;
        if(phase==1){if(mode==1)++PresentEpoch;else ++R7CandidateBoundarySerial;}
        if(phase==2)f.d.frameRetireOnRt=mode;
        if(phase==3)f.d.frameRetireOnDepth=mode;
        bool ok=false;
        {InternalPassScope guard;
         ok=route==2?R32RestoreRightPassState(&f.d,&f.stock[0],&f.stockZ[0],vp,saved,true,false,false,outer):
            outer.Restore(&f.d,&f.stock[0],&f.stockZ[0],vp,saved,true,route==1);}
        const bool retired=phase!=0&&(route!=1||phase!=3);
        assert(ok==!retired&&outer.Current()==!retired);
        assert(ExternalAtomicCandidates.generation==generation);
        if(phase==1)assert(!f.d.rtWrites&&!f.d.depthWrites&&!f.d.viewportWrites&&!f.d.wvpWrites);
        if(phase==2)assert(f.d.rtWrites==1&&!f.d.depthWrites&&!f.d.viewportWrites&&!f.d.wvpWrites);
        if(phase==3&&route!=1)assert(f.d.rtWrites==1&&f.d.depthWrites==1&&!f.d.viewportWrites&&!f.d.wvpWrites);
        outer.Complete(ok);++cases;
    }
    // Retired native scope must not decrement or fail a successor receipt,
    // including a reused replay object with a different physical frame key.
    for(unsigned mode:{1u,2u})for(bool reuse:{false,true}){
        Fixture f;NativeVehicleStockReplay receipt{},next{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.orderedStage=receipt.opaqueStaged=receipt.glassStaged=true;
        receipt.opened=receipt.closed=3;receipt.physicalEntries=3;
        receipt.omitted[0]=receipt.omitted[1]=1;
        ScopedNativeVehicleStockReplay owner(receipt);
        R29OwnerEyeScope outer;assert(outer.NativeActive()&&outer.Current());
        assert(receipt.outerRasterScopes==1);
        if(mode==1)++PresentEpoch;else ++R7CandidateBoundarySerial;
        ExternalAtomicReplayEpoch=PresentEpoch;
        NativeVehicleStockReplay* successor=reuse?&receipt:&next;
        *successor=receipt;
        successor->key.present=PresentEpoch;successor->key.boundary=R7CandidateBoundarySerial;
        successor->outerRasterScopes=2;successor->failed=false;
        {
            // Model a successor installed after the old native callback
            // has retired, not a deliberately forbidden nested replay scope.
            ActiveNativeVehicleStockReplay=successor;
            assert(!outer.Current()&&!outer.NativeCurrent());
            outer.Complete(true,&f.d,&f.stock[0],&f.stockZ[0],f.d.vp);
            assert(!successor->failed&&successor->outerRasterScopes==2);
            assert(ExternalAtomicReplayEpoch==PresentEpoch);
            ActiveNativeVehicleStockReplay=&receipt;
        }
        ++cases;
    }
    // Actual split stream/IB readback, including failed getters that
    // still return COM references. Null stream does not compare stale stride.
    for(unsigned fault=0;fault<9;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.orderedStage=receipt.opaqueStaged=receipt.glassStaged=true;
        receipt.opened=receipt.closed=3;receipt.physicalEntries=3;
        receipt.omitted[0]=receipt.omitted[1]=1;
        ScopedNativeVehicleStockReplay owner(receipt);
        IDirect3DVertexBuffer9 vb{},other{};IDirect3DIndexBuffer9 ib{},otherIb{};
        f.d.stream=fault==1?nullptr:fault==2?&other:&vb;
        f.d.indices=fault==5?&otherIb:&ib;
        f.d.streamOffset=fault==3?8:4;f.d.streamStride=fault==4?16:32;
        f.d.streamReadFail=fault==6;f.d.indexReadFail=fault==7;
        R29OwnerEyeScope outer;
        if(fault==8)++PresentEpoch;
        const bool ok=R30VerifyNativeStreamRestore(&f.d,outer,fault==1?nullptr:&vb,4,32,true,&ib);
        assert(ok==(fault<2));
        outer.Complete(ok);
        assert(!vb.refs&&!other.refs&&!ib.refs&&!otherIb.refs&&!receipt.outerRasterScopes);
        assert(receipt.Ready()==(fault<2));
        ++cases;
    }
    // Actual outer scope blocks a balanced leaf until the physical restore.
    for(unsigned fault=0;fault<9;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.orderedStage=receipt.opaqueStaged=receipt.glassStaged=true;
        receipt.opened=receipt.closed=3;receipt.physicalEntries=3;
        receipt.omitted[0]=receipt.omitted[1]=1;
        ScopedNativeVehicleStockReplay owner(receipt);
        assert(receipt.Ready());
        const auto saved=f.d.vp;
        {
            R7NativeOuterRasterScope outer;
            assert(outer.Active()&&receipt.outerRasterScopes==1&&!receipt.Ready());
            if(fault==1)f.d.rt=&f.stock[1];
            if(fault==2)f.d.depth=&f.stockZ[1];
            if(fault==3)f.d.vp.MaxZ=0.5f;
            if(fault==4){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
            if(fault==5){R7NativeOuterRasterScope inner;assert(receipt.outerRasterScopes==2);inner.Complete(true);assert(!receipt.Ready());}
            if(fault==6)receipt.Open(true);
            const auto serial=R7AuxiliaryContentSerial;
            if(fault==8)++R7AuxiliaryContentSerial;
            if(fault!=7)outer.Complete(outer.ReadbackCurrent(serial),&f.d,&f.stock[0],&f.stockZ[0],saved);
        }
        assert(!receipt.outerRasterScopes);
        if(fault==0||fault==5)assert(receipt.Ready()&&ExternalAtomicReplayEpoch==PresentEpoch);
        else if(fault==4)assert(receipt.failed&&ExternalAtomicReplayEpoch==PresentEpoch);
        else assert(receipt.failed&&!receipt.Ready()&&!ExternalAtomicReplayEpoch);
        ++cases;
    }
    // Actual R26-safe caller preserves physical draw shape through a
    // same-eye burst, exact stock callback and the native leaf FIFO.
    for(unsigned fault=0;fault<5;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.orderedStage=receipt.opaqueStaged=receipt.glassStaged=true;
        receipt.opened=receipt.closed=3;receipt.physicalEntries=3;
        receipt.omitted[0]=receipt.omitted[1]=1;
        ScopedNativeVehicleStockReplay owner(receipt);
        OutRunVR::GameSemantic::auxSemantic=2;
        unsigned stock=0,priv=0;
        if(fault==4)ExternalAtomicReplayEpoch=0;
        {
            R7NativeOuterRasterScope outer;
            for(unsigned eye=0;eye<2;++eye){
                f.d.rt=&f.stock[eye];f.d.depth=&f.stockZ[eye];
                for(unsigned call=0;call<2;++call){
                    auto draw=[&](){
                        if(f.d.rt==&f.priv[eye])++priv;
                        else {assert(f.d.rt==&f.stock[eye]);++stock;}
                        return S_OK;
                    };
                    auto kind=eye&&fault==1?NativeAuxiliaryRasterKind::IndexedUP:NativeAuxiliaryRasterKind::PrimitiveUP;
                    unsigned stride=eye&&fault==2?24u:32u;
                    unsigned count=eye&&fault==3&&call==1?3u:2u;
                    assert(R30SafeCandidateRaw(&f.d,draw,{kind,{4,count,stride}},true)==S_OK);
                    assert(!ActiveNativeAuxiliaryRasterShape.Known());
                }
            }
            f.d.rt=&f.stock[0];f.d.depth=&f.stockZ[0];
            outer.Complete(true,&f.d,&f.stock[0],&f.stockZ[0],f.d.vp);
        }
        OutRunVR::GameSemantic::auxSemantic=0;
        assert(stock==4);
        if(!fault)assert(priv==4&&receipt.Ready()&&receipt.auxiliary[0]==2&&receipt.auxiliary[1]==2);
        else if(fault==4)assert(!priv&&!ExternalAtomicReplayEpoch);
        else assert(receipt.failed&&!receipt.Ready()&&!ExternalAtomicReplayEpoch);
        ++cases;
    }
    // Actual native outer readback: success HRESULT from a no-op restore
    // is insufficient. Prove LEFT attachment identities including null Z.
    for(unsigned fault=0;fault<10;++fault){
        Fixture f;const auto saved=f.d.vp;
        auto* expectedDepth=fault==1?nullptr:&f.stockZ[0];
        if(fault==1)f.d.depth=nullptr;
        if(fault==2)f.d.rt=&f.stock[1];
        if(fault==3)f.d.depth=&f.stockZ[1];
        if(fault==4)f.d.vp.Width=799;
        if(fault==5)f.d.vp.MinZ=0.25f;
        if(fault==6)f.d.depthReadFail=true;
        if(fault==7)++ExternalAtomicCandidates.generation;
        if(fault==8)f.d.depth=nullptr;
        if(fault==9){ExternalAtomicCandidates.simultaneousTargets=2;f.d.aux=&f.priv[0];}
        assert(R7VerifyNativeOuterRestore(&f.d,&f.stock[0],expectedDepth,saved,1)==(fault<2));
        f.d.rt=&f.stock[0];f.d.depth=&f.stockZ[0];f.d.vp=saved;f.d.aux=nullptr;
        assert(!f.stock[0].refs&&!f.stock[1].refs&&!f.stockZ[0].refs&&!f.stockZ[1].refs&&!f.priv[0].refs);
        ++cases;
    }
    for(unsigned fault=0;fault<33;++fault){
        Fixture f;auto r=f.OrderedNativeStage(fault);
        if(fault==29||fault==30)assert(rawCalls==8);
        if(fault==31||fault==32)assert(rawCalls==10);
        if(fault>=25&&fault<=27)assert(rawCalls==8);
        if(fault==28)assert(rawCalls==10);
        if(fault>=19&&fault<=23)assert(rawCalls==8);
        if(fault==24)assert(rawCalls==10);
        assert((r==IsolatedStageResult::Complete)==(!fault||fault==8||fault==12||fault==16));
        if(!fault){
            assert(f.stock[0].draws==5&&f.stock[1].draws==5);
            assert(f.priv[0].draws==7&&f.priv[1].draws==7);
            auto t=f.Transfer();assert(t.handled&&SUCCEEDED(t.hr));
            assert(f.output[0].pixels==7&&f.output[1].pixels==8&&rawCalls==10);
        }else if(fault==16){
            auto tr=f.Transfer();assert(tr.handled&&SUCCEEDED(tr.hr)&&f.output[0].pixels==7&&f.output[1].pixels==8);
        }else if(fault==8||fault==12){
            auto tr=f.Transfer();assert(tr.handled&&SUCCEEDED(tr.hr)&&rawCalls==10);
            if(fault==8)assert(f.d.vp.Width==640&&f.d.scissor.right==640);
            else assert(f.priv[0].draws==6&&f.priv[1].draws==6&&
                f.stock[0].draws==4&&f.stock[1].draws==4);
        }else assert(!f.Transfer().handled&&!ExternalAtomicReplayEpoch);
        f.Restored();++cases;
    }
    // Mixed graph evidence at the native receipt boundary, followed by
    // real split stage, actual final copy, EVENT and descriptor writer.
    for(unsigned fault=0;fault<19;++fault){
        Fixture f;const auto result=f.MixedReceiptStage(fault);
        if((fault>=1&&fault<=4)||fault==7||fault==8||fault==11||fault==12||fault>=15){
            assert(result==IsolatedStageResult::Unavailable&&!ExternalAtomicReplayEpoch);
            assert(!f.Transfer().handled&&!copyCalls&&!fenceCalls);++cases;continue;
        }
        assert(result==IsolatedStageResult::Complete&&rawCalls==10);
        if(fault==5||fault==14)fenceRevoke=1;
        auto primary=f.Queue();auto reserve=R7PrepareAtomicPresentFallback(&f.d,primary);
        assert(reserve&&R7PublishAtomicPairOrStock(&f.d,primary,reserve,7,0));
        assert(f.slot.published==(fault!=5&&fault!=14)&&DirectTransportSlots[1].published==(fault==5||fault==14));
        if(fault!=5&&fault!=14)assert(f.output[0].pixels==41&&f.output[1].pixels==42);
        else assert(f.reserveOutput[0].pixels==11&&f.reserveOutput[1].pixels==12);
        assert(testRing.slots[2].frameId==71);
        if(fault==6||fault==10||fault==14)assert(!f.d.depth&&!TrackedDepthStencil&&RightEyeDepth==&f.stockZ[1]);
        else f.Restored();
        ++cases;
    }
    for(unsigned fault=6;fault<=17;++fault){
        Fixture f;
        const auto result=f.NativeStage(fault);
        assert((result==IsolatedStageResult::Complete)==(fault==6||fault==9||fault==12||fault==16));
        if(fault==6||fault==9||fault==12||fault==16){f.Restored();auto t=f.Transfer();assert(t.handled&&SUCCEEDED(t.hr));}
        else assert(!f.Transfer().handled&&!ExternalAtomicReplayEpoch);
        ++cases;
    }
    {Fixture f;ExternalAtomicCandidates.sceneTransferInFlight=true;
     NativeVehicleStockReplay receipt{};assert(!BeginNativeVehicleReplacement(&f.d,f.input,receipt));
     assert(f.Stage()==IsolatedStageResult::Unavailable&&!rawCalls);++cases;}
    {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
     ExternalAtomicCandidates.sceneTransferInFlight=true;
     assert(!f.Transfer().handled&&!copyCalls);++cases;}
    {Fixture f;bodyAdmission=false;NativeVehicleStockReplay receipt{};
     assert(!BeginNativeVehicleReplacement(&f.d,f.input,receipt));
     assert(f.Stage()==IsolatedStageResult::Unavailable&&!rawCalls);++cases;}
    {Fixture f;dashAdmission=false;NativeVehicleStockReplay receipt{};
     assert(!BeginNativeVehicleReplacement(&f.d,f.input,receipt));
     assert(f.Stage()==IsolatedStageResult::Unavailable&&!rawCalls);++cases;}
    {Fixture f;dashAdmission=false;f.input.includeDashboard=false;f.input.dashboardGeneration=0;
     NativeVehicleStockReplay receipt{};
     assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
     assert(f.Stage()==IsolatedStageResult::Complete&&rawCalls==6);++cases;}
    // The actual production stock queue bridge retains the receipt across
    // the physical queue callback. A mode failure immediately retires R7.
    for(unsigned fault=0;fault<5;++fault){
        Fixture f;NativeVehicleStockReplay receipt{},other{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.orderedStage=true;receipt.stageContext=&f;
        receipt.stageBoundary=[](void* context,NativeVehicleStockReplay& r,bool before) noexcept{
            auto& x=*static_cast<Fixture*>(context);
            return StageNativeVehicleQueueBoundary(&x.d,x.input,r,before);
        };
        ScopedNativeVehicleStockReplay owner(receipt);unsigned opens=0,closes=0;
        ExecuteNativeQueueBegin([](){return true;},[&](){++opens;
            if(fault==2){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
            if(fault==3)ActiveNativeVehicleStockReplay=&other;
        },[&](){return fault!=1&&fault!=2;});
        assert(opens==1&&rawCalls==8);
        if(fault==3)ActiveNativeVehicleStockReplay=&receipt;
        if(fault==4){
            {ScopedNativeVehiclePhysical physical(false);}
            assert(receipt.failed&&!ExternalAtomicReplayEpoch);
        }
        if(!fault){
            {ScopedNativeVehiclePhysical physical(true);
             for(unsigned eye=0;eye<2;++eye){
                 auto token=R7CaptureNativeStockOmission();assert(token.owner==&receipt);
                 R7CompleteNativeStockOmission(token,eye,S_OK);
             }}
        }
        ExecuteNativeQueueEnd([](){return true;},[&](){++closes;});
        assert(closes==1&&receipt.failed==bool(fault)&&!other.opened&&!other.closed);
        assert(ExternalAtomicReplayEpoch==(fault==2||!fault?PresentEpoch:0u));
        f.Restored();++cases;
    }
    // Admission/completion and the actual independent producer ticket
    // cannot be carried across a callback that installs a successor frame.
    for(unsigned route=0;route<5;++route)for(unsigned fault=0;fault<4;++fault){
        Fixture f;NativeVehicleStockReplay receipt{},other{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        ScopedNativeVehicleStockReplay owner(receipt);
        receipt.Open(true);receipt.EnterPhysical(true);
        OutRunVR::GameSemantic::auxSemantic=route?2:0;
        ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Primitive,{4,0,1}});
        R7NativeOmissionTicket ticket{};
        if(route==1)ticket=R7CaptureNativeStockOmission();
        const R7NativeAuxiliaryStamp stamp{};
        if(route==1)assert(ticket.owner==&receipt);
        const auto token=route==3?stamp.ReservePhysical():0;
        if(route==3)assert(token);
        static unsigned mutation;mutation=fault;
        static NativeVehicleStockReplay* successor;successor=&other;
        static bool once;once=false;
        receipt.stereoCurrent=[](const NativeVehicleStereoWitness&) noexcept{
            if(once)return true;
            once=true;
            if(mutation==1){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
            if(mutation==2){++R7CandidateBoundarySerial;ExternalAtomicReplayEpoch=PresentEpoch;}
            if(mutation==3)ActiveNativeVehicleStockReplay=successor;
            return true;
        };
        if(route==0)assert(bool(R7CaptureNativeStockOmission().owner)==!fault);
        if(route==1){R7CompleteNativeStockOmission(ticket,0,S_OK);assert(receipt.auxiliary[0]==unsigned(!fault));}
        if(route==2)assert(stamp.Current()==!fault);
        if(route==3)assert(stamp.RecordShared(token)==!fault);
        if(route==4){R7NativeOuterRasterScope outer;assert(outer.Active()==!fault);outer.Complete(true);}
        assert(!other.omitted[0]&&!other.auxiliary[0]&&!other.outerRasterScopes);
        if(fault==1||fault==2)assert(ExternalAtomicReplayEpoch==PresentEpoch);
        ActiveNativeVehicleStockReplay=&receipt;
        OutRunVR::GameSemantic::auxSemantic=0;++cases;
    }
    // Shadow, HUD, marker and passenger commands are not body omissions.
    for(unsigned semantic=1;semantic<=4;++semantic){
        Fixture f;NativeVehicleStockReplay replay{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,replay));
        ScopedNativeVehicleStockReplay scope(replay);replay.Open(true);replay.EnterPhysical(true);
        OutRunVR::GameSemantic::auxSemantic=semantic;
        for(unsigned eye=0;eye<2;++eye){
            const auto ticket=R7CaptureNativeStockOmission();
            assert(ticket.owner==&replay&&ticket.auxiliary);
            R7CompleteNativeStockOmission(ticket,eye,S_OK);
            assert(!replay.omitted[eye]&&replay.auxiliary[eye]==1&&!replay.failed);
        }
        OutRunVR::GameSemantic::auxSemantic=0;
        for(unsigned eye=0;eye<2;++eye){
            const auto ticket=R7CaptureNativeStockOmission();assert(ticket.owner==&replay);
            R7CompleteNativeStockOmission(ticket,eye,S_OK);
        }
        replay.LeavePhysical();replay.Close(true);
        assert(!replay.failed&&replay.omitted[0]==1&&replay.omitted[1]==1);++cases;
    }
    for(unsigned semantic=5;semantic<=6;++semantic){
        Fixture f;NativeVehicleStockReplay replay{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,replay));
        ScopedNativeVehicleStockReplay scope(replay);replay.Open(true);replay.EnterPhysical(true);
        OutRunVR::GameSemantic::auxSemantic=semantic;
        assert(!R7CaptureNativeStockOmission().owner&&replay.failed&&!ExternalAtomicReplayEpoch);
        OutRunVR::GameSemantic::auxSemantic=0;
        replay.LeavePhysical();replay.Close(true);++cases;
    }
    // An omission proof from another native queue entry, owner, or
    // presentation may never be credited to the active transaction.
    for(unsigned fault=0;fault<5;++fault){
        Fixture f;NativeVehicleStockReplay replay{},other{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,replay));
        ScopedNativeVehicleStockReplay scope(replay);
        replay.Open(true);replay.EnterPhysical(true);
        const auto ticket=R7CaptureNativeStockOmission();assert(ticket.owner==&replay);
        if(fault==1)++replay.physicalEntries;
        if(fault==2)++replay.opened;
        if(fault==3)++R7CandidateBoundarySerial;
        if(fault==4){other=replay;ActiveNativeVehicleStockReplay=&other;}
        R7CompleteNativeStockOmission(ticket,0,S_OK);
        if(!fault)assert(replay.omitted[0]==1&&!replay.failed);
        else assert(!replay.omitted[0]&&!other.omitted[0]&&
            (fault==3?ExternalAtomicReplayEpoch==PresentEpoch:!ExternalAtomicReplayEpoch));
        if(fault==4)ActiveNativeVehicleStockReplay=&replay;
        ++cases;
    }
    // A copied completion ticket must never stand for another physical draw.
    for(unsigned fault=0;fault<3;++fault){
        Fixture f;NativeVehicleStockReplay replay{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,replay));
        ScopedNativeVehicleStockReplay owner(replay);replay.Open(true);replay.EnterPhysical(true);
        OutRunVR::GameSemantic::auxSemantic=2;
        ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Primitive,{4,0,1}});
        const auto ticket=R7CaptureNativeStockOmission();assert(ticket.owner==&replay&&ticket.token);
        if(fault==1){assert(!R7CaptureNativeStockOmission().owner&&replay.failed);}
        else {
            R7CompleteNativeStockOmission(ticket,0,S_OK);
            if(fault==2){const auto copy=ticket;R7CompleteNativeStockOmission(copy,0,S_OK);}
            else{
                const auto next=R7CaptureNativeStockOmission();
                assert(next.token!=ticket.token);
                R7CompleteNativeStockOmission(next,1,S_OK);
            }
        }
        replay.LeavePhysical();replay.Close(true);
        assert(replay.failed==bool(fault));
        if(!fault)assert(replay.auxiliary[0]==1&&replay.auxiliary[1]==1);
        if(fault==2)assert(replay.auxiliary[0]==1&&!ExternalAtomicReplayEpoch);
        OutRunVR::GameSemantic::auxSemantic=0;++cases;
    }
    {Fixture f;NativeVehicleStockReplay receipt{};
     assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
     ScopedNativeVehicleStockReplay scope(receipt);receipt.Open(true);receipt.EnterPhysical(true);
     const auto ticket=R7CaptureNativeStockOmission();
     assert(ticket.owner==&receipt&&!receipt.omitted[0]);
     R7CompleteNativeStockOmission(ticket,0,E_FAIL);
     assert(receipt.failed&&!receipt.omitted[0]&&!ExternalAtomicReplayEpoch);++cases;}
    {Fixture f;assert(f.Stage()==IsolatedStageResult::Complete&&rawCalls==10);
     assert(f.priv[0].draws==5&&f.priv[1].draws==5&&f.privZ[0].draws==5&&f.privZ[1].draws==5);
     const unsigned order[]{0,0,1,1,2,0,0,1,1,2};
     assert(stageTagCount==10&&std::memcmp(stageTags,order,sizeof(order))==0);
     f.LiveUnchanged();f.Restored();auto t=f.Transfer();assert(t.handled&&SUCCEEDED(t.hr)&&!t.copyFailed&&f.output[0].pixels==2&&f.output[1].pixels==2&&fenceCalls==1&&f.slot.nativeVehicle.Same(R7NativeCompletedVehicle));++cases;}
    for(unsigned failure=1;failure<=10;++failure)for(unsigned mode=0;mode<3;++mode){
        Fixture f;if(mode==0)rawFail=failure;if(mode==1)rawReset=failure;if(mode==2)rawPresent=failure;
        const auto r=f.Stage();assert(r!=IsolatedStageResult::Complete&&rawCalls==failure);
        if(mode!=1)assert(!ExternalAtomicReplayEpoch);
        if(mode!=1)f.Restored();
        if(mode==1)assert(r==IsolatedStageResult::DirtyRestore&&restoreErrors==0&&!FrameRightDrawFailed);
        f.LiveUnchanged();assert(!f.Transfer().handled&&!fenceCalls);++cases;
    }
    // Asset retirement without a renderer epoch change invalidates the
    // entire private pair but does not itself retire live attachments.
    for(unsigned asset=0;asset<2;++asset){
        {Fixture f;++(asset?dashGeneration:bodyGeneration);NativeVehicleStockReplay receipt{};
         assert(!BeginNativeVehicleReplacement(&f.d,f.input,receipt));
         assert(f.Stage()==IsolatedStageResult::Unavailable&&!rawCalls);++cases;}
        for(unsigned draw=1;draw<=10;++draw){
            Fixture f;retireDashboard=asset!=0;rawAssetRetire=draw;
            assert(f.Stage()==IsolatedStageResult::Unavailable&&rawCalls==draw&&!ExternalAtomicReplayEpoch);
            f.Restored();f.LiveUnchanged();assert(!f.Transfer().handled);++cases;
        }
        {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
         ++(asset?dashGeneration:bodyGeneration);assert(!f.Transfer().handled&&!copyCalls);++cases;}
        for(unsigned copy=1;copy<=2;++copy){
            Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
            retireDashboard=asset!=0;copyAssetRetire=copy;
            auto result=f.Transfer();assert(result.handled&&SUCCEEDED(result.hr)&&
                f.output[0].pixels==1&&f.output[1].pixels==1&&fenceCalls==1);
            assert(!f.slot.nativeVehicle.Same(f.slot.nativeVehicle));++cases;
        }
    }
    {Fixture f;f.input.includeDashboard=false;f.input.dashboardGeneration=0;++dashGeneration;
     assert(f.Stage()==IsolatedStageResult::Complete&&rawCalls==6);++cases;}
    {Fixture f;overlayDirty=true;assert(f.Stage()==IsolatedStageResult::DirtyRestore&&rawCalls==4&&restoreErrors==1);f.Restored();++cases;}
    {Fixture f;assert(f.Stage()==IsolatedStageResult::Complete);assert(f.Stage()==IsolatedStageResult::Unavailable&&rawCalls==10&&!f.Transfer().handled);++cases;}
    {Fixture f;assert(f.Stage()==IsolatedStageResult::Complete);allowPublication=false;R7NativeCompletedVehicle={};assert(!f.Transfer().handled&&!copyCalls);++cases;}
    for(unsigned fault=1;fault<=2;++fault){
        Fixture f;assert(f.Stage()==IsolatedStageResult::Complete);copyFail=fault;
        auto t=f.Transfer();assert(t.handled&&SUCCEEDED(t.hr)&&f.output[0].pixels==1&&f.output[1].pixels==1&&fenceCalls==1&&!f.slot.nativeVehicle.Same(f.slot.nativeVehicle));
        f.LiveUnchanged();++cases;
    }
    // A successful candidate EVENT with late admission revocation is
    // fenced but never publishable. Use the actual pre-Present fallback
    // owner and publish only both stock eyes, or retain the previous frame.
    for(unsigned mode=0;mode<4;++mode){
        Fixture f;assert(f.Stage()==IsolatedStageResult::Complete);fenceRevoke=1;
        if(mode==3)issueFailAt=1;
        if(mode==3){auto tr=f.Transfer();assert(tr.handled&&FAILED(tr.hr)&&!tr.copyFailed&&f.slot.atomicCopyQuarantined&&fenceCalls==1);++cases;continue;}
        auto primary=f.Queue();assert(primary&&primary.nativeVehicle.Same(primary.nativeVehicle)&&!ExternalAtomicReplayEpoch);
        assert(!f.slot.atomicCopyQuarantined&&!f.slot.published&&fenceCalls==1);
        if(mode)DirectTransportSlots[1].atomicCopyQuarantined=true;
        if(mode==2)pollFault=1;
        auto reserve=R7PrepareAtomicPresentFallback(&f.d,primary);
        const bool ok=R7PublishAtomicPairOrStock(&f.d,primary,reserve,7,0);
        assert(ok==(mode!=2));
        if(mode==0){assert(reserve&&DirectTransportSlots[1].published&&!f.slot.published);
            assert(f.reserveOutput[0].pixels==1&&f.reserveOutput[1].pixels==1);}
        if(mode==1){assert(!reserve&&!primary.nativeVehicle.Same(primary.nativeVehicle)&&f.slot.published);
            assert(f.output[0].pixels==1&&f.output[1].pixels==1);}
        if(mode==2)assert(!reserve&&!f.slot.published&&!DirectTransportSlots[1].published&&copyCalls==2);
        ++cases;
    }
    {Fixture f;overlayGlass=true;assert(f.Stage()==IsolatedStageResult::Complete&&rawCalls==10);f.Restored();f.LiveUnchanged();++cases;}
    {Fixture f;f.input.includeDashboard=false;f.input.dashboardGeneration=0;assert(f.Stage()==IsolatedStageResult::Complete&&rawCalls==6);++cases;}
    {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);publishValid=false;
     assert(!f.Transfer().handled&&!copyCalls);++cases;}
    {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);R7NativePublicationInput.nativeFrame++;
     assert(!f.Transfer().handled&&!copyCalls);++cases;}
    {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);FrameStereoMetadata.valid=false;
     assert(!f.Transfer().handled&&!copyCalls);++cases;}
    {Fixture f;nativeEyes[1][12]=0.f;assert(f.Stage()==IsolatedStageResult::Unavailable&&!rawCalls);++cases;}
    {Fixture f;nativeEyesAvailable=false;assert(f.Stage()==IsolatedStageResult::Unavailable&&!rawCalls);++cases;}
    {Fixture f;FrameStereoMetadata.poseSequence=8;assert(f.Stage()==IsolatedStageResult::Unavailable&&!rawCalls);++cases;}
    // Decline before stock omission if transform/material order is invalid.
    for(unsigned fault=0;fault<5;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        if(fault==0)nativeEyes[1][12]=0.f;
        if(fault==1)nativeEyesAvailable=false;
        if(fault==2)FrameStereoMetadata.poseSequence=8;
        if(fault==3)dashAdmission=false;
        if(fault==4)f.input.world.m[0][0]=std::nanf("");
        assert(!BeginNativeVehicleReplacement(&f.d,f.input,receipt)&&!rawCalls);
        assert(ExternalAtomicReplayEpoch==PresentEpoch);
        f.LiveUnchanged();f.Restored();++cases;
    }
    // Stop immediately on a driver callback changing clip state in either eye.
    for(unsigned draw=1;draw<=10;++draw)for(unsigned fault=0;fault<2;++fault){
        Fixture f;if(fault)scissorAt=draw;else viewportAt=draw;
        const auto vp=f.d.vp;const auto clip=f.d.scissor;
        assert(f.Stage()==IsolatedStageResult::Unavailable&&rawCalls==draw&&!ExternalAtomicReplayEpoch);
        assert(std::memcmp(&vp,&f.d.vp,sizeof(vp))==0&&std::memcmp(&clip,&f.d.scissor,sizeof(clip))==0);
        f.Restored();f.LiveUnchanged();assert(!f.Transfer().handled);++cases;
    }
    // A late secondary RT read must not certify an earlier Z.
    // Run through both actual base and R9 physical bind callers, then
    // through the real staged candidate transfer.
    for(unsigned owner=0;owner<2;++owner)for(unsigned fault=0;fault<4;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        assert(f.NativeStage()==IsolatedStageResult::Complete);
        auto bind=owner?SetDepthStencilSurfaceDestR9:SetDepthStencilSurfaceDest;
        if(fault==1)f.d.onRtRead=+[](IDirect3DDevice9* d,UINT slot){
            if(slot==1){d->onRtRead=nullptr;d->depth=nullptr;}
        };
        if(fault==2)onTrackedReplace=+[](){ExternalAtomicCandidates.device->depth=nullptr;};
        if(fault==3)onTrackedReplace=+[](){ExternalAtomicCandidates.device->aux=&unexpectedAux;};
        // Even a repeated identical bind needs the real final proof.
        assert(bind(&f.d,&f.stockZ[0])==S_OK);
        assert(f.d.depthWrites>0&&TrackedDepthStencil==&f.stockZ[0]);
        f.d.depth=&f.stockZ[0];f.d.aux=nullptr;
        if(fault)assert(!ExternalAtomicReplayEpoch&&!f.Transfer().handled&&!copyCalls);
        else assert(ExternalAtomicReplayEpoch==PresentEpoch&&f.Transfer().handled&&copyCalls==2);
        ++cases;
    }
    // Actual whole-vehicle draw: mutate Z in a late MRT getter after
    // the private geometry read. No private DIP may touch stock/no Z.
    for(unsigned fault=0;fault<2;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        if(fault){MockGpu::lateAttachmentFault=4;MockGpu::lateAttachmentDraw=0;}
        const auto result=f.Stage();
        assert(result==(fault?IsolatedStageResult::Unavailable:IsolatedStageResult::Complete));
        assert(rawCalls==(fault?0u:10u));
        if(fault)assert(!ExternalAtomicReplayEpoch&&!f.Transfer().handled);
        f.Restored();f.LiveUnchanged();++cases;
    }
    // Actual game depth binding -> isolated main draw -> later native Z
    // or final descriptor. No private or live depth writes while detached.
    for(unsigned owner=0;owner<2;++owner)for(unsigned fault=0;fault<8;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
        auto bind=owner?SetDepthStencilSurfaceDestR9:SetDepthStencilSurfaceDest;
        const auto oldDepth=f.privZ[0].draws,oldRightDepth=f.privZ[1].draws;
        const auto oldSync=RightDepthSynchronized,oldStencil=RightStencilSynchronized;
        if(fault==1)f.d.depthReadFail=true;
        if(fault==2)f.d.depthBindNoOp=true;
        if(!owner&&(fault==1||fault==2))f.stockZ[1].AddRef(); // R7 fallback releases owning ref
        assert(bind(&f.d,nullptr)==S_OK);
        if(fault==1||fault==2){
            assert(!ExternalAtomicReplayEpoch&&!TrackedDepthStencil);
            assert(owner?RightEyeDepth==&f.stockZ[1]:!RightEyeDepth);
            // A failed/no-op depth bind leaves the stock physical graph
            // unproved. Transfer must fail closed rather than allow legacy
            // stock copy to proceed against an unknown attachment.
            const auto transfer=f.Transfer();
            assert(transfer.handled&&FAILED(transfer.hr)&&transfer.copyFailed&&
                !copyCalls&&!fenceCalls&&FrameRightDrawFailed&&FrameStereoIncomplete);
            ++cases;continue;
        }
        assert(!TrackedDepthStencil&&!f.d.depth&&!R7EffectiveRightEyeDepth()&&RightEyeDepth==&f.stockZ[1]);
        assert(RightDepthSynchronized==oldSync&&RightStencilSynchronized==oldStencil);
        NativeVehicleStockReplay newLeaf{};
        assert(!BeginNativeVehicleReplacement(&f.d,f.input,newLeaf));
        for(unsigned eye=0;eye<2;++eye){
            f.d.rt=&f.stock[eye];f.d.depth=nullptr;
            if(fault==3&&eye)f.d.depthReadFail=true;
            if(fault==4&&eye)f.d.depth=&f.stockZ[1];
            if(fault==5&&eye)ExternalAtomicCandidates.provenLiveLeases[1].depth=nullptr;
            auto draw=[&](){assert(f.d.rt==&f.priv[eye]&&!f.d.depth);f.d.rt->pixels=23+eye;return S_OK;};
            const auto result=R7ReplayInactiveDraw(&f.d,eye,&f.stock[eye],nullptr,draw,false,false);
            if(eye&&(fault>=3&&fault<=5)){assert(result==R7CandidateSeedResult::Unavailable);break;}
            assert(result==R7CandidateSeedResult::Seeded&&!f.d.depth&&f.d.rt==&f.stock[eye]);
            f.d.rt->pixels=13+eye; // stock operation retains its physical null Z
        }
        f.d.rt=&f.stock[0];f.d.depth=nullptr;f.d.depthReadFail=false;
        assert(f.privZ[0].draws==oldDepth&&f.privZ[1].draws==oldRightDepth);
        if(fault>=3&&fault<=5){assert(!ExternalAtomicReplayEpoch&&!f.Transfer().handled);++cases;continue;}
        if(fault==6){
            assert(bind(&f.d,&f.stockZ[0])==S_OK);
            assert(TrackedDepthStencil==&f.stockZ[0]&&R7EffectiveRightEyeDepth()==&f.stockZ[1]);
            assert(RightDepthSynchronized==oldSync&&RightStencilSynchronized==oldStencil);
            for(unsigned eye=0;eye<2;++eye){
                f.d.rt=&f.stock[eye];f.d.depth=&f.stockZ[eye];
                auto draw=[&](){assert(f.d.depth==&f.privZ[eye]);++f.d.depth->draws;return S_OK;};
                assert(R7ReplayInactiveDraw(&f.d,eye,&f.stock[eye],&f.stockZ[eye],draw,false,false)==R7CandidateSeedResult::Seeded);
            }
            f.d.rt=&f.stock[0];f.d.depth=&f.stockZ[0];
            assert(f.privZ[0].draws==oldDepth+1&&f.privZ[1].draws==oldRightDepth+1);
        }
        if(fault==7)fenceRevoke=1;
        auto primary=f.Queue();auto reserve=R7PrepareAtomicPresentFallback(&f.d,primary);
        assert(reserve&&R7PublishAtomicPairOrStock(&f.d,primary,reserve,7,0));
        assert(f.slot.published==(fault!=7)&&DirectTransportSlots[1].published==(fault==7));
        if(fault==7)assert(f.reserveOutput[0].pixels==13&&f.reserveOutput[1].pixels==14);
        else assert(f.output[0].pixels==23&&f.output[1].pixels==24);
        ++cases;
    }
    // Real raw R29/R30 owner: candidate + exact original stock call
    // on each eye, depthless Color Clear and invalid physical Z inputs.
    for(unsigned fault=0;fault<7;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
        const auto z0=f.privZ[0].draws,z1=f.privZ[1].draws;
        assert(SetDepthStencilSurfaceDestR9(&f.d,nullptr)==S_OK);
        unsigned privateCalls=0,stockCalls=0;
        for(unsigned eye=0;eye<2;++eye){
            f.d.rt=&f.stock[eye];f.d.depth=nullptr;
            if(eye&&fault==2)f.d.depthReadFail=true;
            if(eye&&fault==3)f.d.depth=&f.stockZ[eye];
            if(eye&&fault==4)f.d.mutateDepthAt=f.d.depthReads+1; // raw admission read
            if(eye&&fault==5)f.d.mutateDepthAt=f.d.depthReads+2; // isolated capture read
            DWORD flags=fault==1?D3DCLEAR_TARGET:eye&&fault==6?D3DCLEAR_ZBUFFER:0;
            auto draw=[&](){
                if(f.d.rt==&f.priv[eye]){assert(!f.d.depth);++privateCalls;f.d.rt->pixels=37+eye;}
                else {assert(f.d.rt==&f.stock[eye]);++stockCalls;f.d.rt->pixels=17+eye;}
                return S_OK;
            };
            assert(R7ExecuteRawCandidateVb(&f.d,draw,false,false,flags)==S_OK);
        }
        f.d.rt=&f.stock[0];f.d.depth=nullptr;f.d.depthReadFail=false;
        assert(stockCalls==2&&privateCalls==(fault<=1?2u:1u));
        assert(f.privZ[0].draws==z0&&f.privZ[1].draws==z1);
        if(fault<=1){
            auto primary=f.Queue();auto reserve=R7PrepareAtomicPresentFallback(&f.d,primary);
            assert(reserve&&R7PublishAtomicPairOrStock(&f.d,primary,reserve,7,0));
            assert(f.output[0].pixels==37&&f.output[1].pixels==38);
        }else assert(!ExternalAtomicReplayEpoch&&!f.Transfer().handled);
        ++cases;
    }
    // Both installed base/R9 callbacks must delegate raw Z binds through
    // the auxiliary owner without changing the ordinary game shadow.
    for(unsigned upper=0;upper<2;++upper){
        Fixture f;
        auto bind=upper?SetDepthStencilSurfaceDestR9:SetDepthStencilSurfaceDest;
        const auto before=rawAuxDepthCalls,writes=f.d.depthWrites;
        auto* const shadow=TrackedDepthStencil;
        {InternalPassScope pass;assert(bind(&f.d,nullptr)==S_OK);}
        assert(rawAuxDepthCalls==before+1&&f.d.depthWrites==writes+1&&!f.d.depth&&TrackedDepthStencil==shadow);
        assert(!InternalStereoPass);++cases;
    }
    // Actual raw Clear receipt in the post-glass native leaf. Both
    // physical stock eyes execute even when candidate admission fails.
    for(bool bound:{false,true})for(unsigned fault=0;fault<15;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.model=2;receipt.orderedStage=true;receipt.opaqueStaged=true;
        receipt.glassStaged=fault!=4;receipt.opened=receipt.closed=fault==4?1:3;
        receipt.omitted[0]=receipt.omitted[1]=1;receipt.physicalEntries=3;
        const auto z0=f.privZ[0].draws,z1=f.privZ[1].draws;
        unsigned privateCalls=0,stockCalls=0;
        {
            ScopedNativeVehicleStockReplay owner(receipt);
            if(!bound)assert(SetDepthStencilSurfaceDestR9(&f.d,nullptr)==S_OK);
            for(unsigned eye=0;eye<2;++eye){
                f.d.rt=&f.stock[eye];f.d.depth=bound?&f.stockZ[eye]:nullptr;
                f.d.vp.Width=eye&&fault==3?700:800;
                if(eye&&fault==11)f.d.vp.MinZ=0.25f;
                const DWORD color=eye&&fault==2?0x11223345u:0x11223344u;
                auto draw=[&](){
                    if(f.d.rt==&f.priv[eye]){assert(f.d.depth==(bound?&f.privZ[eye]:nullptr));++privateCalls;return S_OK;}
                    assert(f.d.rt==&f.stock[eye]);++stockCalls;
                    if(eye&&fault==5)R7InvalidateSealedContent();
                    if(eye&&fault==6)return E_FAIL;
                    if(eye&&fault==8)f.d.vp.MaxZ=0.75f;
                    if(eye&&fault==9){ExternalAtomicCandidates.simultaneousTargets=2;f.d.aux=&f.priv[0];}
                    if(eye&&fault==10)++f.d.scissor.left;
                    // The returned scissor remains correct, but its getter
                    // changes a physical binding after the stock Clear.
                    if(eye&&fault>=12){
                        ExternalAtomicCandidates.simultaneousTargets=2;
                        f.d.scissorReadDelay=1;
                        if(fault==12)f.d.scissorReadRt=&f.stock[0];
                        if(fault==13)f.d.scissorReadDepth=&f.stockZ[0];
                        if(fault==14)f.d.scissorReadAux=&f.priv[0];
                    }
                    return S_OK;
                };
                const auto hr=R7ExecuteRawCandidateVb(&f.d,draw,false,false,
                    eye&&fault==7?D3DCLEAR_ZBUFFER:D3DCLEAR_TARGET,fault!=1,color);
                assert(hr==(eye&&fault==6?E_FAIL:S_OK));
            }
            if(!fault)assert(receipt.Ready()&&receipt.auxiliary[0]==1&&receipt.auxiliary[1]==1&&
                !receipt.openRasterTicket&&!receipt.pendingAuxCount&&ExternalAtomicReplayEpoch==PresentEpoch);
            else assert(!ExternalAtomicReplayEpoch&&!receipt.Ready());
        }
        assert(stockCalls==2&&privateCalls==(!fault||fault==2||fault==3||fault==5||fault==6||fault>=8||(bound&&fault==7)?2u:fault==7?1u:0u));
        assert(f.privZ[0].draws==z0&&f.privZ[1].draws==z1);
        ++cases;
    }
    // The actual raw owner compares all participating Clear values.
    // No depth reconstruction or discard provenance is inferred.
    for(unsigned mode=0;mode<3;++mode)for(unsigned fault=0;fault<6;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.orderedStage=receipt.opaqueStaged=receipt.glassStaged=true;
        receipt.opened=receipt.closed=3;receipt.physicalEntries=3;
        receipt.omitted[0]=receipt.omitted[1]=1;
        ScopedNativeVehicleStockReplay owner(receipt);
        unsigned stock=0,priv=0;
        const DWORD flags=mode==0?D3DCLEAR_ZBUFFER:mode==1?
            (D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER):(D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL);
        for(unsigned eye=0;eye<2;++eye){
            f.d.rt=&f.stock[eye];f.d.depth=&f.stockZ[eye];
            const auto physicalFlags=eye&&fault==3?D3DCLEAR_TARGET:flags;
            const float z=eye&&fault==1?0.75f:0.25f;
            const DWORD stencil=eye&&fault==2?17u:3u;
            const DWORD color=eye&&fault==4?33u:19u;
            auto draw=[&](){
                const bool isolated=f.d.rt==&f.priv[eye];
                assert(f.d.depth==(isolated?&f.privZ[eye]:&f.stockZ[eye]));
                if(isolated)++priv;else ++stock;
                if(physicalFlags&D3DCLEAR_TARGET)f.d.rt->pixels=color;
                if(physicalFlags&(D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL))++f.d.depth->draws;
                return S_OK;
            };
            assert(R7ExecuteRawCandidateVb(&f.d,draw,false,false,physicalFlags,
                !(eye&&fault==5),color,z,stencil)==S_OK);
        }
        const bool match=!fault||(fault==2&&mode!=2)||(fault==4&&mode!=1);
        assert(receipt.Ready()==match&&(ExternalAtomicReplayEpoch==PresentEpoch)==match);
        assert(stock==2&&priv==(fault==5?1u:2u));
        ++cases;
    }
    // Actual raw native tail: stock draw S_OK alone cannot consume a
    // ticket after changing a physical binding or viewport.
    for(unsigned fault=0;fault<8;++fault){
        Fixture f;NativeVehicleStockReplay receipt{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
        receipt.model=2;receipt.orderedStage=receipt.opaqueStaged=receipt.glassStaged=true;
        receipt.opened=receipt.closed=3;receipt.omitted[0]=receipt.omitted[1]=1;receipt.physicalEntries=3;
        unsigned privateCalls=0,stockCalls=0;
        {
            ScopedNativeVehicleStockReplay owner(receipt);
            OutRunVR::GameSemantic::auxSemantic=2;
            for(unsigned eye=0;eye<2;++eye){
                f.d.rt=&f.stock[eye];f.d.depth=&f.stockZ[eye];
                ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Primitive,{4,0,1}});
                auto draw=[&](){
                    if(f.d.rt==&f.priv[eye]){++privateCalls;return S_OK;}
                    assert(f.d.rt==&f.stock[eye]);++stockCalls;
                    if(eye&&fault==1)f.d.rt=&f.stock[0];
                    if(eye&&fault==2)f.d.depth=&f.stockZ[0];
                    if(eye&&fault==3)f.d.vp.MinZ=0.25f;
                    if(eye&&fault==4){ExternalAtomicCandidates.simultaneousTargets=2;f.d.aux=&f.priv[0];}
                    if(eye&&fault==5)--f.d.scissor.right;
                    if(eye&&fault==6){f.d.scissorReadDelay=1;f.d.scissorReadRt=&f.stock[0];}
                    if(eye&&fault==7){f.d.scissorReadDelay=1;f.d.scissorReadDepth=&f.stockZ[0];}
                    return S_OK;
                };
                assert(R7ExecuteRawCandidateVb(&f.d,draw)==S_OK);
            }
            OutRunVR::GameSemantic::auxSemantic=0;
            if(!fault)assert(receipt.Ready()&&receipt.auxiliary[0]==1&&receipt.auxiliary[1]==1&&ExternalAtomicReplayEpoch==PresentEpoch);
            else assert(receipt.failed&&!ExternalAtomicReplayEpoch&&!receipt.Ready());
        }
        assert(stockCalls==2&&privateCalls==2);++cases;
    }
    // An unclassified main auxiliary draw must not pass the leaf FIFO
    // without a physical ticket.
    {Fixture f;NativeVehicleStockReplay receipt{};
     assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
     receipt.orderedStage=receipt.opaqueStaged=receipt.glassStaged=true;
     receipt.opened=receipt.closed=3;
     ScopedNativeVehicleStockReplay owner(receipt);
     unsigned draws=0;auto draw=[&](){++draws;return S_OK;};
     assert(R7ExecuteRawCandidateVb(&f.d,draw)==S_OK);
     assert(draws==1&&receipt.failed&&!ExternalAtomicReplayEpoch);++cases;}
    // A reentrant content mutation during the upper depth binding
    // readback must not authorize an unproven retained main null Z.
    {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
     f.d.mutateDepthRead=true;assert(SetDepthStencilSurfaceDestR9(&f.d,nullptr)==S_OK);
     assert(!ExternalAtomicReplayEpoch&&!TrackedDepthStencil);
     // Every depth read still mutates the content serial. The stock witness
     // cannot establish a stable physical graph either: do not fall through
     // to the legacy transport or issue a producer EVENT.
     const auto transfer=f.Transfer();
     assert(transfer.handled&&FAILED(transfer.hr)&&transfer.copyFailed&&
         !copyCalls&&!fenceCalls&&FrameRightDrawFailed&&FrameStereoIncomplete);
     ++cases;}
    // Native FIFO must reject a depthless versus depth-bound mismatch.
    {NativeAuxiliaryInputGraph a{},b{};a.captured=b.captured=true;
     a.mainDepthAbsent=true;assert(!a.Same(b));b.mainDepthAbsent=true;assert(a.Same(b));++cases;}
    // The real split-stage early screen gate must reject depthless HUD
    // between opaque and glass even if the surface transition is valid.
    {Fixture f;NativeVehicleStockReplay receipt{};
     assert(BeginNativeVehicleReplacement(&f.d,f.input,receipt));
     receipt.model=2;receipt.orderedStage=true;receipt.opaqueStaged=true;
     ScopedNativeVehicleStockReplay scope(receipt);
     assert(SetDepthStencilSurfaceDest(&f.d,nullptr)==S_OK&&ExternalAtomicReplayEpoch==PresentEpoch);
     unsigned calls=0;auto draw=[&](){++calls;return S_OK;};
     assert(R7ReplayInactiveDraw(&f.d,0,&f.stock[0],nullptr,draw,false,false)==R7CandidateSeedResult::Unavailable);
     assert(!calls&&!ExternalAtomicReplayEpoch&&!f.d.depth);++cases;}
    // A real native publication callback is not a transport ownership
    // check. Retire the destination at successive candidate validations.
    for(unsigned fault=1;fault<=7;++fault){
        Fixture f;
        static unsigned calls,retire;calls=0;retire=0;
        f.input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {
            if(retire&&++calls==retire)DirectTransportSlots[0].leftHandle=DirectTransportSlots[1].leftHandle;
            return true;
        };
        assert(f.NativeStage()==IsolatedStageResult::Complete);
        calls=0;retire=fault;
        auto tr=f.Transfer();assert(tr.handled&&FAILED(tr.hr)&&!f.slot.published&&!f.slot.producerPending);
        assert(copyCalls==(fault<=3?0u:fault<=5?1u:2u)&&!fenceCalls);
        assert(f.stock[0].pixels==1&&f.stock[1].pixels==1);++cases;
    }
    // Reject aliases before either candidate or stock physical write.
    for(unsigned fault=0;fault<8;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
        if(fault==0)f.slot.leftSurface=f.slot.rightSurface;
        if(fault==1)f.slot.leftHandle=f.slot.rightHandle;
        if(fault==2)f.slot.leftSurface=&f.stock[0];
        if(fault==3)f.slot.rightSurface=&f.priv[1];
        if(fault==4)f.slot.leftSurface=&f.stockZ[0];
        if(fault==5)f.slot.leftSurface=DirectTransportSlots[1].leftSurface;
        if(fault==6)f.slot.rightHandle=DirectTransportSlots[1].rightHandle;
        if(fault==7)f.slot.fence=DirectTransportSlots[1].fence;
        auto tr=f.Transfer();assert(tr.handled&&FAILED(tr.hr)&&!copyCalls&&!fenceCalls);
        assert(f.stock[0].pixels==1&&f.stock[1].pixels==1);++cases;
    }
    // The exact fenced destination must survive through the descriptor,
    // including changes made without a generation increment.
    for(unsigned stage=0;stage<2;++stage)for(unsigned fault=0;fault<5;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);auto ticket=f.Queue();
        if(stage)assert(f.Complete(ticket));
        if(fault==0)f.slot.leftSurface=&f.reserveOutput[0];
        if(fault==1)f.slot.rightSurface=&f.reserveOutput[1];
        if(fault==2)f.slot.leftHandle=&f.reserveOutput[0];
        if(fault==3)f.slot.rightHandle=&f.reserveOutput[1];
        if(fault==4)f.slot.fence=&f.reserveEvent;
        assert(!(stage?f.Publish(ticket):f.Complete(ticket))&&!f.slot.published);
        assert(testRing.slots[2].frameId==0);++cases;
    }
    // Actual A4 begin/finish and stock-only decision with A2/A3.
    for(unsigned fault=0;fault<=5;++fault){
        Fixture f;const auto r=f.NativeStage(fault);
        assert(f.stock[0].draws==3&&f.stock[1].draws==3);
        if(fault==0){
            assert(r==IsolatedStageResult::Complete&&rawCalls==10);
            auto t=f.Transfer();assert(t.handled&&SUCCEEDED(t.hr)&&f.output[0].pixels==2&&f.output[1].pixels==2);
            RetireRepeatedNativeVehicle(f.input.player);
            assert(!f.Transfer().handled&&!ExternalAtomicReplayEpoch);
        }else{
            assert(r==IsolatedStageResult::Unavailable&&!rawCalls&&!f.Transfer().handled);
        }
        ++cases;
    }
    {Fixture f;NativeVehiclePmtConsumerReady=false;assert(std::strcmp(NativeVehicleReplacementBlockReason(),"NATIVE_PMT_CONSUMER_MISSING")==0);assert(f.NativeStage()==IsolatedStageResult::Unavailable&&!rawCalls);++cases;}
    {Fixture f;assert(NativeVehicleReplacementBlockReason()==nullptr);ExternalAtomicReplayEpoch=0;
     assert(std::strcmp(NativeVehicleReplacementBlockReason(),"PRIVATE_SCENE_NOT_SEEDED_OR_REVOKED")==0);
     assert(f.NativeStage()==IsolatedStageResult::Unavailable&&!rawCalls);++cases;}
    {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);assert(f.Transfer().handled&&f.slot.nativeVehicle.Same(R7NativeCompletedVehicle));
     ExternalAtomicReplayEpoch=0;assert(!f.Transfer().handled&&!f.slot.nativeVehicle.Same(f.slot.nativeVehicle));++cases;}
    for(unsigned fault=0;fault<=7;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);auto ticket=f.Queue();
        pollFault=fault;assert(f.Complete(ticket)==(fault==0));
        assert(!f.slot.published&&f.slot.atomicFenceComplete==(fault==0)&&!f.event.refs);
        if(fault==0){assert(!f.slot.producerPending&&f.slot.frameId==71);assert(f.Publish(ticket)&&f.slot.published);}
        if(fault==1||fault==2)assert(f.slot.producerPending&&DirectTransportFenceTimeouts==1);
        if(fault==3||fault==5||fault==6)assert(!f.slot.producerPending&&!f.slot.frameId);
        if(fault==4||fault==7)assert(f.slot.producerPending&&f.slot.frameId==71);
        ++cases;
    }
    {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);auto ticket=f.Queue();
     ++bodyGeneration;assert(!f.Complete(ticket)&&!fencePolls&&f.slot.producerPending&&!f.slot.published);++cases;}
    {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);auto ticket=f.Queue();
     ActiveDirectTransportSlot=1;assert(!f.Complete(ticket)&&!fencePolls&&!f.slot.published);++cases;}
    {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);copyFail=2;auto ticket=f.Queue();
     assert(!f.slot.nativeVehicle.Same(f.slot.nativeVehicle));++bodyGeneration;
     assert(f.Complete(ticket)&&!f.slot.published&&f.Publish(ticket)&&f.slot.published&&f.output[0].pixels==1&&f.output[1].pixels==1);++cases;}
    for(unsigned fault=0;fault<5;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);auto ticket=f.Queue();
        assert(!f.Publish(ticket)&&f.Complete(ticket)&&!f.slot.published);
        if(fault==1)++bodyGeneration;
        if(fault==2)++dashGeneration;
        if(fault==3)ExternalAtomicReplayEpoch=0;
        if(fault==4)ActiveDirectTransportSlot=1;
        assert(f.Publish(ticket)==(fault==0)&&f.slot.published==(fault==0));++cases;
    }
    // A slot can retain the exact handles, frame and fence while its
    // native vehicle receipt changes during validation or EVENT readback.
    for(unsigned phase=0;phase<3;++phase)for(unsigned fault=0;fault<2;++fault){
        Fixture f;static bool mutate;mutate=false;
        f.input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {
            if(mutate)++DirectTransportSlots[0].nativeVehicle.player;
            return true;
        };
        assert(f.NativeStage()==IsolatedStageResult::Complete);
        auto ticket=f.Queue();
        if(phase==2)assert(f.Complete(ticket));
        if(fault&&phase==1)onFencePoll=+[](){onFencePoll=nullptr;++DirectTransportSlots[0].nativeVehicle.player;};
        if(fault&&phase!=1)mutate=true;
        const bool ok=phase==2?R7AuthorizeAtomicDescriptor(&f.d,ticket,7):f.Complete(ticket);
        assert(ok==!fault&&!f.slot.published);
        assert(f.slot.nativeVehicle.player==ticket.nativeVehicle.player+unsigned(fault));
        assert(f.slot.frameId==ticket.frame);
        assert(f.slot.producerPending==(fault&&phase!=2));
        assert(f.slot.atomicFenceComplete==(!fault||phase==2));
        assert(!f.event.refs);++cases;
    }
    // A stock ticket must not certify a newly attached candidate key.
    for(unsigned fault=0;fault<2;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
        copyFail=2;auto ticket=f.Queue();
        assert(!ticket.nativeVehicle.Same(ticket.nativeVehicle));
        if(fault)onFencePoll=+[](){onFencePoll=nullptr;DirectTransportSlots[0].nativeVehicle=R7NativeCompletedVehicle;};
        assert(f.Complete(ticket)==!fault&&!f.slot.published);
        assert(f.slot.producerPending==bool(fault)&&f.slot.atomicFenceComplete==!fault);
        assert(f.slot.nativeVehicle.Same(R7NativeCompletedVehicle)==bool(fault));
        ++cases;
    }
    {Fixture f;R7ExpectedPhysicalPresentScope scope(&f.d,true);NativeVehicleStockReplay receipt{};
     assert(!BeginNativeVehicleReplacement(&f.d,f.input,receipt)&&f.Stage()==IsolatedStageResult::Unavailable&&!rawCalls);++cases;}
    {Fixture f;NativeVehicleStockReplay receipt{};
     f.input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {++R7CandidateBoundarySerial;return true;};
     assert(!BeginNativeVehicleReplacement(&f.d,f.input,receipt));++cases;}
    {Fixture f;f.input.nativeCurrent=[](const ExternalVehicleStageInput&) noexcept {++R7CandidateBoundarySerial;return true;};
     assert(f.Stage()==IsolatedStageResult::Unavailable&&!rawCalls);++cases;}
    {Fixture f;assert(!R7ExpectedPhysicalPresentDevice);{R7ExpectedPhysicalPresentScope scope(&f.d,true);
     assert(R7ExpectedPhysicalPresentDevice==&f.d);{R7ExpectedPhysicalPresentScope inner(&f.d,false);
     assert(!R7ExpectedPhysicalPresentDevice);}assert(R7ExpectedPhysicalPresentDevice==&f.d);}
     assert(!R7ExpectedPhysicalPresentDevice);++cases;}
    // Reclaim only exact producer and host GPU-completion ownership.
    // Actual classic, R13 and R32 physical copy paths reject host/probe
    // retirement before the first copy, or between LEFT and RIGHT.
    for(unsigned owner=0;owner<3;++owner)for(unsigned fault=0;fault<3;++fault){
        Fixture f;
        if(fault==1)probeCurrent=false;
        if(fault==2)copyProbeLossAt=1;
        const bool ok=owner==0?ResolveDirectTransport(&f.d,69):
            owner==1?ResolveDirectTransportR13(&f.d,69):R32ResolveDirectTransport(&f.d,69,[]{return false;});
        assert(ok==(fault==0)&&copyCalls==(fault==0?2u:fault==1?0u:1u));
        if(fault)assert(!f.slot.producerPending&&!f.slot.published);
        ++cases;
    }
    // An EVENT-complete atomic pair is not publishable for a retired host.
    {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
     auto ticket=f.Queue();assert(f.Complete(ticket));probeCurrent=false;
     assert(!f.Publish(ticket)&&!f.slot.published);++cases;}
    // Old global consumed IDs never authorize published reuse.
    for(unsigned fault=0;fault<16;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);auto primary=f.Queue();
        auto& backup=DirectTransportSlots[1];
        const bool published=fault<8||fault==15;
        backup.published=published;backup.frameId=39;
        backup.producerPending=fault!=0;backup.pendingFrameId=fault!=0?39:0;
        ackFrame[1]=39;
        if(fault==1)ackFrame[1]=38;
        if(fault==2)ackFault=1;
        if(fault==3)ackFault=2;
        if(fault==4)ackFault=3;
        if(fault==5)R7AtomicReserveAckReader.store(nullptr);
        if(fault==6)pollFault=1;
        if(fault==7)pollFault=2;
        if(fault==9)pollFault=1;
        if(fault==10)pollFault=2;
        if(fault==11)pollFault=4;
        if(fault==12)backup.leftHandle=f.slot.leftHandle;
        if(fault==13)backup.rightSurface=&f.priv[1];
        if(fault==14)backup.pendingFrameId=71;
        shared.hostDirectConsumedFrameId=100;
        const auto result=R7PrepareAtomicStockReserve(&f.d,primary);
        const bool ok=fault==0||fault==8||fault==15;
        assert(bool(result)==ok);
        assert(copyCalls==(ok?4u:2u)&&!f.reserveEvent.refs);
        if(ok){
            assert(backup.frameId==71&&backup.producerPending&&!backup.published);
            ++bodyGeneration;
            assert(R7PublishAtomicPairOrStock(&f.d,primary,result,7,0)&&backup.published);
        }else if(fault==7||fault==10)assert(backup.atomicCopyQuarantined);
        else if(published)assert(backup.published);
        if(fault==1||fault==2||fault==4||fault==5)assert(!fencePolls);
        shared.hostDirectConsumedFrameId=0;++cases;
    }
    // An incompatible main Z bind enters the real descriptor/reuse owner.
    // Silent graph mutation must poison the frame; a reset must not write
    // synchronization flags belonging to its successor.
    for(unsigned fault=0;fault<3;++fault){
        Fixture f;StereoResourcesReady=true;RightDepthSynchronized=RightStencilSynchronized=true;
        IDirect3DSurface9 foreign;
        if(fault==1)foreign.onGetDesc=+[](){ExternalAtomicCandidates.device->depth=nullptr;};
        if(fault==2)foreign.onGetDesc=+[](){++ExternalAtomicCandidates.generation;RightDepthSynchronized=RightStencilSynchronized=true;};
        assert(SetDepthStencilSurfaceDest(&f.d,&foreign)==S_OK);
        assert(TrackedDepthStencil==&foreign&&!ExternalAtomicReplayEpoch);
        if(fault==1)assert(FrameStereoIncomplete&&FrameRightDrawFailed&&!RightDepthSynchronized&&!RightStencilSynchronized);
        if(fault==2)assert(RightDepthSynchronized&&RightStencilSynchronized);
        if(!fault)assert(!RightDepthSynchronized&&!FrameStereoIncomplete);
        ++cases;
    }
    // Retire the complete ring before any COM Release callback can
    // install successor slots. Never clear a new slot during old cleanup.
    for(unsigned fault=0;fault<2;++fault){
        Fixture f;
        f.event.AddRef();f.reserveEvent.AddRef();
        for(auto& surface:f.output)surface.AddRef();
        for(auto& surface:f.reserveOutput)surface.AddRef();
        if(fault)onFenceRelease=+[](){
            onFenceRelease=nullptr;
            for(const auto& slot:DirectTransportSlots)assert(!slot.fence&&!slot.leftSurface&&!slot.rightSurface);
            DirectTransportSlots[1].leftSurface=&unexpectedAux;
            DirectTransportSlots[1].frameId=99;DirectTransportSlots[1].published=true;
        };
        ReleaseDirectTransportSlotObjects();
        assert(!f.event.refs&&!f.reserveEvent.refs);
        for(auto& surface:f.output)assert(!surface.refs);
        for(auto& surface:f.reserveOutput)assert(!surface.refs);
        assert(DirectTransportSlots[1].frameId==(fault?99u:0u));
        assert(DirectTransportSlots[1].published==bool(fault));
        ++cases;
    }
    // Actual depth allocation: the output stays local on failure, reset,
    // tracked-source Release and a nested allocation with identical owner.
    for(unsigned fault=0;fault<7;++fault){
        Fixture f;bool retired=false;
        f.stockZ[1].AddRef();
        if(fault==1)f.d.depthCreateFail=true;
        if(fault==2)f.d.depthCreateNull=true;
        if(fault==3)f.stockZ[1].onZeroRelease=+[](){++ExternalAtomicCandidates.generation;};
        if(fault==4)f.d.onDepthCreate=+[](IDirect3DDevice9* d){++PresentEpoch;RightEyeDepth=&unexpectedAux;d->depthAllocation.onZeroRelease=nullptr;};
        if(fault==5)f.stockZ[0].onZeroRelease=+[](){++R7CandidateBoundarySerial;RightEyeDepth=&unexpectedAux;};
        if(fault==6)f.d.onDepthCreate=+[](IDirect3DDevice9* d){assert(CreateRightDepthForTracked(d));};
        const bool ok=CreateRightDepthForTracked(&f.d,&retired);
        assert(ok==(fault==0)&&retired==(fault>=3));
        assert(!f.stockZ[0].refs&&!f.stockZ[1].refs);
        if(fault==0||fault==6){assert(RightEyeDepth==&f.d.depthAllocation&&f.d.depthAllocation.refs==1);ReleaseCom(RightEyeDepth);}
        else if(fault>=4)assert(RightEyeDepth==&unexpectedAux&&!f.d.depthAllocation.refs);
        else assert(!RightEyeDepth&&!f.d.depthAllocation.refs);
        ++cases;
    }
    // Even a classic fallback resolver must use the dedicated GPU ACK
    // for a prior atomic publication, not a high global consumed ID.
    for(unsigned owner=0;owner<3;++owner)for(unsigned fault=0;fault<3;++fault){
        Fixture f;
        auto& slot=f.slot;slot.frameId=39;slot.published=true;slot.atomicPresentEpoch=8;
        DirectTransportSlots[1].atomicCopyQuarantined=true;
        shared.hostDirectConsumedFrameId=100;
        if(fault==0)ackFrame[0]=39;
        if(fault==2){slot.frameId=0xffffffffu;ackFrame[0]=0;}
        const bool ok=owner==0?ResolveDirectTransport(&f.d,69):
            owner==1?ResolveDirectTransportR13(&f.d,69):R32ResolveDirectTransport(&f.d,69,[]{return false;});
        assert(ok==(fault==0));
        if(fault)assert(slot.published&&!copyCalls&&!fenceCalls);
        else assert(slot.producerPending&&slot.frameId==69&&!slot.published);
        shared.hostDirectConsumedFrameId=0;++cases;
    }
    // An unpublished failed spare with a real pending EVENT is reusable
    // on completion, but never with a mismatched published frame.
    for(unsigned fault=0;fault<4;++fault){
        Fixture f;auto& slot=DirectTransportSlots[1];
        slot.producerPending=true;slot.pendingFrameId=39;
        if(fault==1)pollFault=1;
        if(fault==2)slot.published=true;
        if(fault==3)onFenceRelease=+[](){onFenceRelease=nullptr;DirectTransportSlots[1].atomicStereo.poseSequence=123;};
        const HRESULT hr=R29OwnerPollDirectTransportSlotProducer(1);
        assert(hr==(fault?S_FALSE:S_OK)&&slot.producerPending==bool(fault)&&!f.reserveEvent.refs);
        assert(fencePolls==unsigned(fault!=2));++cases;
    }
    // Exact reserve receipt survives neither ACK owner replacement nor
    // candidate-key substitution at the producer release boundary.
    for(unsigned fault=0;fault<3;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);auto primary=f.Queue();
        auto& backup=DirectTransportSlots[1];
        backup.published=true;backup.frameId=39;backup.pendingFrameId=39;backup.producerPending=true;
        ackFrame[1]=39;
        if(fault==1)onFenceRelease=+[](){onFenceRelease=nullptr;R7AtomicReserveAckReader.store(nullptr);};
        if(fault==2)onFenceRelease=+[](){onFenceRelease=nullptr;DirectTransportSlots[1].nativeVehicle=R7NativeCompletedVehicle;};
        const auto result=R7PrepareAtomicStockReserve(&f.d,primary);
        assert(bool(result)==(fault==0));
        assert(copyCalls==(fault==0?4u:2u)&&!f.reserveEvent.refs);
        if(fault)assert(backup.published&&backup.frameId==39&&backup.producerPending);
        ++cases;
    }
    {
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);auto primary=f.Queue();
        auto& backup=DirectTransportSlots[1];backup.published=true;backup.frameId=39;
        backup.pendingFrameId=39;backup.producerPending=true;ackFrame[1]=39;
        IDirect3DSurface9 extra[2];Event extraEvent;
        auto& next=DirectTransportSlots[2];next={&extra[0],&extra[1],&extraEvent,true,false};
        next.leftHandle=&extra[0];next.rightHandle=&extra[1];next.frameId=40;ackFrame[2]=40;
        pollFault=1;
        onFenceRelease=+[](){onFenceRelease=nullptr;ackFrame[2]=0;};
        assert(!R7PrepareAtomicStockReserve(&f.d,primary)&&ackReads==2&&next.published&&next.frameId==40);
        assert(copyCalls==2&&!f.reserveEvent.refs);++cases;
    }
    for(unsigned stock=0;stock<2;++stock)for(unsigned fault=0;fault<3;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
        if(stock)copyFail=2;
        auto ticket=f.Queue();assert(f.Complete(ticket));
        if(fault)descriptorFault=fault+4;
        assert(f.Publish(ticket)==(fault==0)&&f.slot.published==(fault==0));
        assert(f.slot.atomicFenceComplete&&!f.slot.producerPending);
        ++cases;
    }
    for(unsigned stock=0;stock<2;++stock)for(unsigned fault=0;fault<3;++fault){
        Fixture f;if(!stock)assert(f.NativeStage()==IsolatedStageResult::Complete);
        if(fault==1)onFenceRelease=+[](){onFenceRelease=nullptr;DirectTransportSlots[0].pendingFrameId=99;};
        if(fault==2)onFenceRelease=+[](){onFenceRelease=nullptr;DirectTransportSlots[0].atomicStereo.poseSequence=99;};
        const bool ok=ResolveDirectTransport(&f.d,71);
        assert(ok==(fault==0)&&!f.event.refs);
        if(fault==1)assert(f.slot.pendingFrameId==99&&!f.slot.producerPending);
        if(fault==2)assert(f.slot.atomicStereo.poseSequence==99&&!f.slot.producerPending);
        ++cases;
    }
    // A reentrant native finish must not relabel a fresh stock copy
    // with the old unpublished atomic candidate's receipt.
    {
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
        auto prior=f.Queue();f.slot.producerPending=false;f.slot.pendingFrameId=0;
        f.slot.atomicFenceComplete=true;
        assert(f.slot.nativeVehicle.Same(prior.nativeVehicle));
        DirectTransportSlots[1].atomicCopyQuarantined=true;
        R7NativeFinishInFlight=true;
        assert(ResolveDirectTransport(&f.d,69)&&f.slot.producerPending&&f.slot.frameId==69);
        assert(!f.slot.nativeVehicle.Same(f.slot.nativeVehicle)&&!f.slot.atomicPresentEpoch&&!f.slot.atomicFenceComplete);
        assert(f.output[0].pixels==1&&f.output[1].pixels==1);
        R7NativeFinishInFlight=false;++cases;
    }
    // If an isolated spare's copy or EVENT fails, a second free slot can
    // preserve stock fallback; the failed slot is not exposed or recycled.
    for(unsigned fault=0;fault<3;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);auto primary=f.Queue();
        IDirect3DSurface9 extra[2];Event extraEvent;
        auto& extraSlot=DirectTransportSlots[2];extraSlot={&extra[0],&extra[1],&extraEvent,false,false};
        extraSlot.leftHandle=&extra[0];extraSlot.rightHandle=&extra[1];
        if(fault==0)issueFailAt=2;else copyFail=3;
        if(fault==2)copyFailSecond=4;
        auto result=R7PrepareAtomicStockReserve(&f.d,primary);
        assert(result&&result.index==(fault==1?1u:2u)&&!extraEvent.refs);
        if(fault==0)assert(DirectTransportSlots[1].atomicCopyQuarantined);
        if(fault==2)assert(DirectTransportSlots[1].producerPending&&!DirectTransportSlots[1].frameId&&!DirectTransportSlots[1].atomicCopyQuarantined);
        ++bodyGeneration;
        assert(R7PublishAtomicPairOrStock(&f.d,primary,result,7,0));
        ++cases;
    }
    // The pre-Present caller must either own an independent stock reserve,
    // rewrite a completed private primary to stock, or retain the last frame.
    for(unsigned fault=0;fault<9;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);auto primary=f.Queue();
        auto& backup=DirectTransportSlots[1];backup.published=true;backup.frameId=40;
        if(fault==1)pollFault=1;
        if(fault==2)pollFault=2;
        if(fault==3)pollFault=4;
        if(fault==4)copyFail=3;
        if(fault==5)issueFailAt=2;
        if(fault==6)copyMutationAt=3;
        if(fault==7)++bodyGeneration;
        if(fault==8)ackFrame[1]=40;
        const auto reserve=R7PrepareAtomicPresentFallback(&f.d,primary);
        const bool stock=fault==0||fault==7;
        assert(bool(reserve)==(fault==8));
        assert(primary.nativeVehicle.Same(primary.nativeVehicle)==!stock);
        if(stock){
            assert(f.output[0].pixels==1&&f.output[1].pixels==1&&fenceCalls==2&&f.slot.producerPending);
            assert(R7PublishAtomicPairOrStock(&f.d,primary,reserve,7,0)&&f.slot.published);
        }else if(fault==8){
            assert(R7PublishAtomicPairOrStock(&f.d,primary,reserve,7,0)&&f.slot.published);
        }else{
            assert(!R7PublishAtomicPairOrStock(&f.d,primary,reserve,7,0)&&!f.slot.published&&backup.published);
            if(fault==1)assert(f.slot.producerPending&&!f.slot.atomicCopyQuarantined);
            if(fault==2||fault==4||fault==5||fault==6)assert(f.slot.atomicCopyQuarantined);
        }
        assert(!f.event.refs&&!f.reserveEvent.refs);++cases;
    }
    // A stale direct call cannot erase the active pair ticket or its fence.
    for(unsigned fault=0;fault<3;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);auto primary=f.Queue();
        if(fault==1){f.slot.producerPending=false;f.slot.published=true;}
        if(fault==2){f.slot.producerPending=false;f.slot.atomicCopyQuarantined=true;}
        assert(FAILED(f.Transfer().hr)&&copyCalls==2&&fenceCalls==1&&
            f.slot.nativeVehicle.Same(primary.nativeVehicle)&&f.slot.atomicPresentEpoch==primary.epoch&&
            f.slot.atomicTransportGeneration==primary.generation&&f.slot.frameId==primary.frame);
        ++cases;
    }
    // A stale reserve ticket must not authorize a live candidate descriptor.
    for(unsigned fault=0;fault<4;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);auto primary=f.Queue();
        auto reserve=R7PrepareAtomicStockReserve(&f.d,primary);assert(reserve);
        auto& backup=DirectTransportSlots[1];
        if(fault==0)backup.pendingFrameId=72;
        if(fault==1)backup.atomicCopyQuarantined=true;
        if(fault==2)backup.nativeVehicle=primary.nativeVehicle;
        if(fault==3)backup.atomicRasterSerial++;
        assert(!R7PublishAtomicPairOrStock(&f.d,primary,reserve,7,0)&&!f.slot.published&&!fencePolls);
        ++cases;
    }
    // Actual reservation and final selector: one published pair, never mix eyes.
    for(unsigned fault=0;fault<7;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
        auto primary=f.Queue();auto backup=R7PrepareAtomicStockReserve(&f.d,primary);
        assert(backup&&backup.index==1&&copyCalls==4&&fenceCalls==2);
        assert(f.reserveOutput[0].pixels==1&&f.reserveOutput[1].pixels==1);
        auto& reserve=DirectTransportSlots[1];
        assert(!f.slot.published&&!reserve.published&&reserve.producerPending);
        if(fault==1)++bodyGeneration;
        if(fault==2)++dashGeneration;
        if(fault==3)descriptorRevocation=1;
        if(fault==4)R7InvalidateSealedContent();
        if(fault==5)++R7CandidateBoundarySerial;
        if(fault==6)++DirectTransportGeneration;
        const bool ok=R7PublishAtomicPairOrStock(&f.d,primary,backup,7,0);
        assert(ok==(fault<4));
        assert(f.slot.published==(fault==0));
        assert(reserve.published==(fault>=1&&fault<=3));
        assert(!f.event.refs&&!f.reserveEvent.refs);++cases;
    }
    for(unsigned fault=0;fault<6;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);auto primary=f.Queue();
        auto& backup=DirectTransportSlots[1];
        if(fault==0)backup.published=true;
        if(fault==1)backup.producerPending=true;
        if(fault==2)backup.atomicCopyQuarantined=true;
        if(fault==3)backup.leftSurface=f.slot.leftSurface;
        if(fault==4)issueFailAt=2;
        if(fault==5)copyMutationAt=3;
        assert(!R7PrepareAtomicStockReserve(&f.d,primary));
        if(fault<4)assert(copyCalls==2&&fenceCalls==1);
        if(fault==4)assert(backup.atomicCopyQuarantined&&backup.producerPending);
        if(fault==5)assert(!backup.atomicCopyQuarantined&&backup.producerPending&&!backup.frameId);
        assert(!f.slot.published);++cases;
    }
    {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);auto primary=f.Queue();
     auto backup=R7PrepareAtomicStockReserve(&f.d,primary);assert(backup);
     ++bodyGeneration;pollFault=1;
     assert(!R7PublishAtomicPairOrStock(&f.d,primary,backup,7,0)&&!f.slot.published&&!DirectTransportSlots[1].published&&fakeTicks==1);++cases;}
    // A stalled candidate and stock backup share the same bounded grace.
    {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);auto primary=f.Queue();
     auto backup=R7PrepareAtomicStockReserve(&f.d,primary);assert(backup);pollFault=1;
     assert(!R7PublishAtomicPairOrStock(&f.d,primary,backup,7,0)&&fakeTicks==1&&fencePolls==3);++cases;}
    {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);copyMutationAt=1;
     assert(FAILED(f.Transfer().hr)&&!f.slot.nativeVehicle.Same(f.slot.nativeVehicle));++cases;}
    {Fixture f;auto initial=R7SubmittedRasterSerial;R7InvalidateSealedContent();
     assert(ExternalAtomicReplayEpoch==PresentEpoch&&R7SubmittedRasterSerial==initial);++cases;}
    for(unsigned reset=1;reset<=4;++reset){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);copyResetAt=reset;
        if(reset<=2){auto t=f.Transfer();assert(t.handled&&FAILED(t.hr)&&f.slot.atomicCopyQuarantined);}
        else {auto primary=f.Queue();assert(!R7PrepareAtomicStockReserve(&f.d,primary));}
        assert(copyCalls==reset&&!f.event.refs&&!f.reserveEvent.refs);
        for(auto& x:f.output)assert(!x.refs);
        for(auto& x:f.reserveOutput)assert(!x.refs);
        for(auto& x:f.stock)assert(!x.refs);
        for(auto& x:f.priv)assert(!x.refs);
        ++cases;
    }
    {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
     assert(ResolveDirectTransport(&f.d,71)&&R7CaptureAtomicPresent(71)&&f.slot.producerPending);++cases;}
    for(unsigned reset=1;reset<=2;++reset){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);copyResetAt=reset;
        assert(!ResolveDirectTransport(&f.d,71)&&!f.slot.producerPending&&!R7StagedTransportFaultGeneration);++cases;
    }
    {Fixture f;copyResetAt=1;assert(!ResolveDirectTransport(&f.d,71)&&copyCalls==1&&!f.slot.producerPending);++cases;}
    {Fixture f;f.slot.producerPending=true;f.slot.frameId=f.slot.pendingFrameId=42;pollFault=4;
     assert(!ResolveDirectTransport(&f.d,71)&&f.slot.producerPending&&!copyCalls&&!f.event.refs);++cases;}
    for(unsigned fault=0;fault<=4;++fault){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);auto ticket=f.Queue();assert(f.Complete(ticket));
        descriptorFault=fault;
        const bool ok=f.Publish(ticket);assert(ok==(fault==0)&&f.slot.published==ok);
        const auto& desc=testRing.slots[2];
        assert(desc.frameId==(ok?71u:0u)&&!(desc.sequence&1u));
        if(ok)assert((desc.flags&OutRunVR::RenderFrameDirectGpuTransport)&&desc.reserved[OutRunVR::RenderFrameDirectSlotIndex]==0);
        ++cases;
    }
    for(unsigned route=0;route<2;++route)for(unsigned reset=0;reset<=2;++reset){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);copyResetAt=reset;
        bool ok=route?SUCCEEDED(R29OwnerCopyDirectTransportEyesAndIssueFence(&f.d,0,BackBuffer,RightEyeSurface).hr):ResolveDirectTransportR13(&f.d,71);
        assert(ok==!reset);if(reset)assert(!f.slot.producerPending&&!R13DirectCopyPathRejected);++cases;
    }
    {Fixture f;f.slot.producerPending=true;f.slot.frameId=f.slot.pendingFrameId=42;pollFault=4;
     assert(FAILED(R29OwnerPollDirectTransportSlotProducer(0))&&f.slot.producerPending&&!f.event.refs);++cases;}
    // Exact producer receipt on actual R7/R13/R29/R32 callers and
    // post-Present legacy gate. Same query pointer is not the same EVENT.
    for(unsigned route=0;route<5;++route)for(unsigned fault=0;fault<3;++fault){
        Fixture f;f.slot.producerPending=true;f.slot.frameId=f.slot.pendingFrameId=42;
        auto replace=+[](){auto& slot=DirectTransportSlots[0];slot.frameId=slot.pendingFrameId=43;};
        if(fault==1)onFencePoll=replace;
        if(fault==2)onFenceRelease=replace;
        bool ready=false;
        if(route==0)ready=R29OwnerPollDirectTransportSlotProducer(0)==S_OK;
        if(route==1)ready=ResolveDirectTransport(&f.d,43);
        if(route==2)ready=ResolveDirectTransportR13(&f.d,43);
        if(route==3)ready=R32ResolveDirectTransport(&f.d,43,[]{return false;});
        if(route==4)ready=DirectTransportFrameReadyAfterPresent(42);
        if(route==0||route==4){
            assert(ready==!fault);
            assert(f.slot.producerPending==bool(fault));
            assert(f.slot.frameId==(fault?43u:route==4?42u:0u));
            assert(f.slot.published==(!fault&&route==4));
        }else if(fault){
            assert(f.slot.producerPending&&f.slot.frameId==43&&f.slot.pendingFrameId==43);
            assert(!f.slot.published&&!R13DirectCopyPathRejected&&!R32DirectCopyPathRejected);
        }else assert(ready);
        assert(!f.event.refs);
        onFencePoll=onFenceRelease=nullptr;++cases;
    }
    // A depthless native HUD/clear can revoke its content serial without
    // retiring the physical owner. Recover the old live MRT graph even
    // though its private raster may never be published.
    for(unsigned fault=0;fault<5;++fault){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;
        f.d.depth=TrackedDepthStencil=nullptr;
        auxRestoreFail=fault==3;
        unsigned rasters=0;
        InternalPassScope guard;
        const auto result=R7SeedInactivePair(ExternalAtomicCandidates,&f.d,&f.stock[0],nullptr,
            [&](IDirect3DSurface9* a){return SetRenderTargetHook.stdcall<HRESULT>(&f.d,0u,a);},
            [&](IDirect3DSurface9* a){return SetDepthStencilSurfaceHook.stdcall<HRESULT>(&f.d,a);},
            [&](){
                ++rasters;assert(f.d.rt==&f.priv[0]&&!f.d.depth);
                if(fault)++R7AuxiliaryContentSerial;
                if(fault==2||fault==3)f.d.aux=&unexpectedAux;
                if(fault==4){lateRestoreAux=true;rawCalls=1;}
                return S_OK;
            },0,1,false,false,true,[](IDirect3DDevice9* d,UINT slot) noexcept{
                return SetRenderTargetHook.stdcall<HRESULT>(d,slot,static_cast<IDirect3DSurface9*>(nullptr));
            },nullptr,nullptr,true);
        assert(rasters==1);
        assert(result==(fault==0?R7CandidateSeedResult::Seeded:
            fault==3?R7CandidateSeedResult::DirtyRestore:R7CandidateSeedResult::Unavailable));
        assert(f.d.rt==&f.stock[0]&&!f.d.depth);
        assert(f.d.aux==(fault==3?&unexpectedAux:nullptr));
        assert(auxRestoreCalls==unsigned(fault>=2)&&!unexpectedAux.refs);
        assert(!f.stockZ[0].draws&&!f.privZ[0].draws);++cases;
    }
    // Private-stage MRT escape is recovered before stock RT0/depth.
    // A failed detach remains dirty, never an eligible stock continuation.
    for(unsigned at=1;at<=10;++at)for(unsigned fail=0;fail<2;++fail){
        Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;auxAt=at;auxRestoreFail=fail!=0;
        assert(f.Stage()==(fail?IsolatedStageResult::DirtyRestore:IsolatedStageResult::Unavailable));
        assert(rawCalls==at&&restoreErrors==fail&&auxRestoreCalls==1);
        assert(!unexpectedAux.refs&&!ExternalAtomicReplayEpoch&&f.d.aux==(fail?&unexpectedAux:nullptr));
        f.LiveUnchanged();f.Restored();assert(!f.Transfer().handled);++cases;
    }
    {Fixture f;ExternalAtomicCandidates.simultaneousTargets=2;lateRestoreAux=true;
     assert(f.Stage()==IsolatedStageResult::Unavailable&&rawCalls==5&&!restoreErrors&&auxRestoreCalls==1);
     assert(!f.d.aux&&!unexpectedAux.refs);f.Restored();f.LiveUnchanged();++cases;}
    for(unsigned at=1;at<=10;++at){
        Fixture f;rawMutationAt=at;
        assert(f.NativeStage()==IsolatedStageResult::Unavailable&&rawCalls==at&&!restoreErrors);
        assert(!ExternalAtomicReplayEpoch&&!f.Transfer().handled);
        f.Restored();assert(f.stock[0].draws==3&&f.stock[1].draws==3);
        assert(f.stock[0].pixels==1&&f.stock[1].pixels==1);++cases;
    }
    {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete&&!auxRestoreCalls);
     auto transfer=f.Transfer();assert(transfer.handled&&SUCCEEDED(transfer.hr));++cases;}
    {Fixture f;restoreMismatch=true;
     assert(f.Stage()==IsolatedStageResult::DirtyRestore&&rawCalls==5&&restoreErrors==1&&!ExternalAtomicReplayEpoch);++cases;}
    for(unsigned reset=0;reset<=2;++reset){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);copyResetAt=reset;
        const bool ok=R32ResolveDirectTransport(&f.d,71,[]{return false;});
        assert(ok==!reset&&!R32DirectCopyPathRejected);
        assert(f.slot.producerPending==ok);++cases;
    }
    {Fixture f;f.slot.producerPending=true;f.slot.frameId=f.slot.pendingFrameId=42;pollFault=7;
     assert(!R32ResolveDirectTransport(&f.d,71,[]{return false;})&&!R32DirectCopyPathRejected&&f.slot.producerPending);++cases;}
    for(unsigned at=1;at<=2;++at){
        Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);copyRecreateAt=at;
        assert(!R32ResolveDirectTransport(&f.d,71,[]{return false;})&&!R32DirectCopyPathRejected&&!f.slot.producerPending);
        copyRecreateAt=0;++cases;
    }
    {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
     assert(FAILED(R29OwnerSubmitDirectTransportFrame(&f.d,0,71,3,PresentEpoch,R7CandidateBoundarySerial,false,0,BackBuffer,RightEyeSurface).hr)&&!copyCalls);
     assert(FAILED(R29OwnerSubmitDirectTransportFrame(&f.d,0,71,4,PresentEpoch,R7CandidateBoundarySerial,true,42,BackBuffer,RightEyeSurface).hr)&&!copyCalls);
     assert(SUCCEEDED(R29OwnerSubmitDirectTransportFrame(&f.d,0,71,4,PresentEpoch,R7CandidateBoundarySerial,false,0,BackBuffer,RightEyeSurface).hr)&&f.slot.producerPending&&f.slot.frameId==71);++cases;}
    {Fixture f;assert(f.NativeStage()==IsolatedStageResult::Complete);
     R32DirectCopyPathRejected=true;R32RejectedTransportGeneration=3;
     assert(R32ResolveDirectTransport(&f.d,71,[]{return false;})&&!R32DirectCopyPathRejected&&f.slot.producerPending);++cases;}
    std::cout<<"R7_ACTUAL_ISOLATED_STAGE_TRANSPORT_PASS "<<cases<<"\n";
}
'''
depth_bind_support=r'''
template<class Bind>HRESULT R7ExecuteAuxiliaryDepthBind(IDirect3DDevice9*,IDirect3DSurface9* requested,bool auxiliary,Bind&& bind,R7IndependentStockRaster* witness){
 if(InternalStereoPass)++rawAuxDepthCalls;
 const HRESULT hr=bind();if(auxiliary&&witness&&SUCCEEDED(hr))witness->depth=requested;return hr;
}
'''
with tempfile.TemporaryDirectory() as temp:
    cpp=Path(temp)/"stage.cpp";exe=Path(temp)/"stage"
    r31_fixture=r'''
constexpr std::uint64_t LiveWvpValidationInterval=16;
namespace OutRunVR::D3D9 {bool LiveVertexShaderMatches(IDirect3DDevice9*,std::uintptr_t){return true;}}
bool R30SupportCurrentShaderEpoch(std::uintptr_t& s,std::uint64_t& epoch){return R29OwnerCurrentShaderEpoch(s,epoch);}
bool R30SupportValidateVerifiedWvp(IDirect3DDevice9* d,const float*,float* live){return SUCCEEDED(d->GetVertexShaderConstantF(64,live,4));}
bool R30SupportGetVerifiedProjection(float* out,std::uint32_t& g,std::uint32_t& p){
 std::uintptr_t s=0;std::uint64_t serial=0;
 if(!OutRunVRRenderer::GetLastVerifiedWvpStamp(g,p,s,serial))return false;
 D3DMATRIX projection{};for(unsigned i=0;i<4;++i)projection.m[i][i]=1;
 std::memcpy(out,&projection,sizeof(projection));return true;
}
float R30SupportWorldScale(){return 1;}
bool R30SupportMatrixFinite(const D3DMATRIX& m){return MatrixFinite(m);}
bool R30SupportGetInverseProjection(const D3DMATRIX& m,D3DMATRIX& inv){inv=m;return true;} // fixture uses identity projection
D3DMATRIX R30SupportMatrixFromQuaternionTranslation(const float*,const float* v,float scale){
 D3DMATRIX m{};for(unsigned i=0;i<4;++i)m.m[i][i]=1;
 for(unsigned i=0;i<3;++i)m.m[3][i]=v[i]*scale;
 return m;
}
D3DMATRIX R30SupportInverseRigid(const D3DMATRIX& m){
 auto inv=m;for(unsigned i=0;i<3;++i)inv.m[3][i]=-m.m[3][i];return inv;
}
D3DMATRIX R30SupportProjectionFromFov(const D3DMATRIX& m,const OutRunVR::SharedFov& f){return ProjectionFromFov(m,f);}
D3DMATRIX R30SupportMultiplyMatrix(const D3DMATRIX& a,const D3DMATRIX& b){return MultiplyMatrix(a,b);}
D3DMATRIX R30SupportTransposeMatrix(const D3DMATRIX& m){D3DMATRIX t{};for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j)t.m[i][j]=m.m[j][i];return t;}
'''
    cpp.write_text(stub+types+gpu_stub+seed+seal+revoke+native_predicate+graph_verify+scene_transfer_scope+independent_witness+native_replay_eye+actual_up+native_omit+wvp_restore+right_restore+owner_decl+owner_impl+split_stream+safe_raw+stock_copy+transfer+resolve+completion+publisher+ring_release+right_depth_allocate+depth_bind_support+depth_bind+r9_depth_bind+actual_publish+select+stage+native_api+r13_resolve+r29_poll+r29_copy+r32_support+r22_restore_support+r22_capture+r22_restore+r32_restore_support+r32_restore+r32_resolve+clear_support+upper_clear+upper_support+r31_fixture+r31_fields+r31_build+upper_guard+upper_callback+upper_r33+rank_capture+upper_r30+upper_f11+upper_shader_r30+upper_shader_r33+stock_wait+stock_completion+cases)
    subprocess.run(["g++","-std=c++17","-O2","-Wall","-Wextra","-Werror","-pedantic","-I",str(root),str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

# Exercise the actual production nested dashboard boundary, not a duplicate
# implementation. The mock deliberately leaves dashboard state installed even
# when its Apply reports success; no glass may use the old body cache.
pipeline=gpu[gpu.index("auto configureMeshPipeline="):gpu.index("float eye[4]{};",gpu.index("auto configureMeshPipeline="))]
for required in ("SetTransform(D3DTS_WORLD,&world)", "SetTransform(D3DTS_VIEW,&view)",
                 "SetTransform(D3DTS_PROJECTION,&projection)", "pbrShaders_.BindGuarded",
                 "SetSamplerState(1,D3DSAMP_MAXMIPLEVEL", "SetSamplerState(2,D3DSAMP_MAXMIPLEVEL",
                 "ConfigureExternalRasterCoverage", "ConfigureExternalTextureRouting"):
    assert required in pipeline
assert "if(SUCCEEDED(hr)&&!configureMeshPipeline())hr=E_FAIL;" in pipeline
a=gpu.index("          if(pass==1u&&between){")
interleave=gpu[a:gpu.index("          for(unsigned order=",a)]
a=gpu.index("        std::array<float,16> stockWvp{};")
interleave_wvp=gpu[a:gpu.index("        if(isolated&&(!current()||",a)]
interleave_stub=r'''
#include <array>
#include <cassert>
#include <cstring>
#include <iostream>
using HRESULT=int;constexpr int S_OK=0,E_FAIL=-1;bool SUCCEEDED(int x){return x>=0;}
struct Between {void* context;bool (*draw)(void*,bool&);};
struct TextureCache {bool valid=true;void Invalidate(){valid=false;}};
struct Input {int fault,calls=0,setup=0;bool live=true;int world=99;
 std::array<float,16> wvp{};
 HRESULT GetVertexShaderConstantF(unsigned start,float* out,unsigned count){
  assert(start==64&&count==4);std::memcpy(out,wvp.data(),sizeof(wvp));return S_OK;}
};
int main(){unsigned cases=0;for(int fault=0;fault<8;++fault){
 Input in{fault};int world=7,lastWorld=42;unsigned lastMaterial=3;
 bool passBound=true,interleaveDirty=false,interleaveFailed=false,configuredGlass=false,lastGlass=false,isolated=true;TextureCache textureBinding;HRESULT hr=S_OK;
 auto current=[&](){return in.live;};
 auto restorable=current;
 auto writerCurrent=[](){return true;}; // native writer changes exercised by whole-mesh probe below
 auto* device=&in;
''' + interleave_wvp + r'''
 assert(SUCCEEDED(device->GetVertexShaderConstantF(64,stockWvp.data(),4)));
 if(fault==6)in.wvp[0]=77.f;
 Between b{&in,[](void* ctx,bool& dirty){auto& i=*static_cast<Input*>(ctx);++i.calls;i.world=99;
  if(i.fault==2)dirty=true;
  if(i.fault==3)i.live=false;
  if(i.fault==7)i.wvp[0]=77.f;
  return i.fault!=1;}};
 auto* between=&b;
 auto configureMeshPipeline=[&](){++in.setup;if(in.fault==4)return false;in.world=world;
  if(in.fault==5)in.live=false;
  return current();};
 unsigned glass=0,glassCount=1;
 for(unsigned pass=1;pass<2&&SUCCEEDED(hr);++pass){
'''
interleave_end=r'''
 ++glass;
 }
 assert(in.calls==int(fault!=6));assert(in.setup==int(fault==0||fault==4||fault==5));
 assert(glass==unsigned(fault==0));assert(interleaveFailed==((fault>=1&&fault<=3)||fault>=6));
 assert(interleaveDirty==(fault==2));
 if(!fault){assert(lastWorld==world&&in.world==world&&lastMaterial==~0u&&passBound&&configuredGlass&&lastGlass&&!textureBinding.valid&&hr==S_OK);}
 else assert(hr==E_FAIL);
 ++cases;
 }std::cout<<"INTERLEAVE_REBIND_PASS "<<cases<<"\n";}
'''
with tempfile.TemporaryDirectory() as temp:
    cpp=Path(temp)/"interleave.cpp";exe=Path(temp)/"interleave"
    cpp.write_text(interleave_stub+interleave+interleave_end)
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-pedantic",str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

# Compile the production material cache itself. A successful/no-op setter
# and a repeated material cache hit cannot certify the physical texture.
alias=(root/"src/vr/game/external_car_texture_alias.hpp").read_text()
a=alias.index("template<class Resource>\nstruct ExternalTextureBindCache")
cache=alias[a:alias.index("// A D3DSBT_ALL Apply",a)]
material_test=r'''
#include <array>
#include <cassert>
#include <iostream>
struct Texture {};
''' + cache + r'''
int main(){
    unsigned cases=0;
    for(unsigned mask:{1u,7u})for(unsigned fault=0;fault<9;++fault){
        ExternalTextureBindCache<Texture> c;Texture a,b,foreign;
        Texture* physical[3]{&foreign,&foreign,&foreign};
        bool live=true;unsigned writes=0,reads=0;
        auto current=[&](){return live;};
        auto setter=[&](unsigned slot,Texture* expected){
            ++writes;if(!(fault==1&&slot==0))physical[slot]=expected;return true;
        };
        assert(c.Bind(0,&a,true,current,setter));
        assert(c.Bind(0,&a,true,current,setter)); // redundant write elided
        if(mask==7){
            assert(c.Bind(1,&b,true,current,setter));
            if(fault!=2)assert(c.Bind(2,nullptr,true,current,setter));
        }
        if(fault==3)physical[0]=&foreign;
        if(fault==4&&mask==7)physical[2]=&foreign;
        if(fault==5)c.Invalidate();
        if(fault==6)live=false;
        auto read=[&](unsigned slot,Texture* expected){
            ++reads;if(fault==7)return false;
            const bool match=physical[slot]==expected;
            if(fault==8)live=false;
            return match;
        };
        const bool valid=c.Verify(mask,current,read);
        assert(valid==(fault==0||(mask==1&&(fault==2||fault==4))));
        assert(writes==(mask==1?1u:fault==2?2u:3u));
        assert(reads<=(mask==1?1u:3u));++cases;
    }
    ExternalTextureBindCache<Texture> c;
    assert(!c.Verify(3,[]{return true;},[](unsigned,Texture*){return true;}));
    std::cout<<"EXTERNAL_MATERIAL_BINDING_PASS "<<cases+1<<"\n";
}
'''
with tempfile.TemporaryDirectory() as temp:
    cpp=Path(temp)/"material.cpp";exe=Path(temp)/"material"
    cpp.write_text(material_test)
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-pedantic",str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

# Exercise the production stock texture witness, including null maps,
# failed/no-op corrective setters and COM release reentrancy.
a=alias.index("enum class ExternalTextureRestoreResult")
witness=alias[a:alias.index("// A raw DIP consumes",a)]
restore_test=r'''
#include <array>
#include <cassert>
#include <iostream>
''' + witness + r'''
struct Texture {unsigned refs=0; void (*onRelease)()=nullptr; void Release(){assert(refs);--refs;if(onRelease){auto fn=onRelease;onRelease=nullptr;fn();}}};
static Texture* physical[3];static Texture foreign;static bool live;
int main(){
 using Result=ExternalTextureRestoreResult;
 unsigned cases=0;
 for(unsigned fault=0;fault<11;++fault){
  Texture a,b;physical[0]=&a;physical[1]=nullptr;physical[2]=&b;live=true;
  unsigned reads=0,writes=0; bool finishing=false;
  auto current=[](){return live;};
  auto get=[&](unsigned slot,Texture** out){++reads;*out=physical[slot];if(*out)++(*out)->refs;
   if(!finishing&&fault==1&&slot==2)return false;
   if(!finishing&&fault==2&&slot==1)live=false;
   if(finishing&&fault==6&&slot==0)live=false;
   return true;};
  auto set=[&](unsigned slot,Texture* p){++writes;if(fault==5)return false;if(fault!=4)physical[slot]=p;return true;};
  ExternalTextureRestoreWitness<Texture> witness;
  bool captured=witness.Capture(current,get);
  if(fault==1||fault==2){assert(!captured&&!a.refs&&!b.refs&&!writes);++cases;continue;}
  assert(captured&&witness.Verify(current,get));
  if(fault==3||fault==4||fault==5){physical[0]=&foreign;physical[1]=&foreign;}
  if(fault==7)b.onRelease=+[](){physical[0]=&foreign;};
  if(fault==8)live=false;
  if(fault==9)physical[1]=&foreign;
  if(fault==10)physical[2]=nullptr;
  finishing=true;
  const auto result=witness.Finish(current,get,set);
  assert(result==(fault==0?Result::Exact:(fault==3||fault==9||fault==10)?Result::Repaired:Result::Dirty));
  assert(!a.refs&&!b.refs&&!foreign.refs);
  if(fault==0||fault==6||fault==8)assert(!writes);
  if(fault==3||fault==9||fault==10)assert(physical[0]==&a&&!physical[1]&&physical[2]==&b);
  ++cases;
 }
 std::cout<<"EXTERNAL_TEXTURE_RESTORE_WITNESS_PASS "<<cases<<"\n";
}
'''
with tempfile.TemporaryDirectory() as temp:
    cpp=Path(temp)/"restore.cpp";exe=Path(temp)/"restore"
    cpp.write_text(restore_test)
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-pedantic",str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

# Actual geometry witness, including stale raw DIP bindings and original
# StateBlock restore mismatches. Compile the same production template.
a=alias.index("template<class VB,class IB>\nstruct ExternalGeometryIdentity")
geometry=alias[a:alias.index("// Independently own the stock shader",a)]
geometry_test=r'''
#include <cassert>
#include <iostream>
enum class ExternalTextureRestoreResult { Exact, Repaired, Dirty };
''' + geometry + r'''
struct Buffer {unsigned refs=0;void Release(){assert(refs);--refs;}};
int main(){
 using ID=ExternalGeometryIdentity<Buffer,Buffer>;using Result=ExternalTextureRestoreResult;
 unsigned count=0;
 for(unsigned fault=0;fault<12;++fault){
  Buffer vb,ib,other; ID stock{&vb,&ib,8,32,0x40000002u,0x80000001u}, physical=stock;
  bool current=true,finishing=false;unsigned writes=0;
  auto live=[&](){return current;};
  auto stream=[&](Buffer** p,unsigned* o,unsigned* s){*p=physical.vertex;if(*p)++(*p)->refs;*o=physical.offset;*s=physical.stride;return !(fault==1&&!finishing);};
  auto index=[&](Buffer** p){*p=physical.index;if(*p)++(*p)->refs;if(fault==2&&!finishing)current=false;return true;};
  auto freq=[&](unsigned slot,unsigned* p){*p=slot?physical.freq1:physical.freq0;return true;};
  auto restore=[&](const ID& expected){++writes;if(fault==9)return false;if(fault!=10)physical=expected;return true;};
  ExternalGeometryRestoreWitness<Buffer,Buffer> w;
  bool captured=w.Capture(live,stream,index,freq);
  if(fault==1||fault==2){assert(!captured&&!vb.refs&&!ib.refs&&!writes);++count;continue;}
  assert(captured&&w.Verify(live,stream,index,freq));finishing=true;
  if(fault==3)physical.vertex=&other;
  if(fault==4)physical.index=&other;
  if(fault==5)physical.offset=0;
  if(fault==6)physical.stride=64;
  if(fault==7)physical.freq0=1;
  if(fault==8)physical.freq1=1;
  if(fault==9||fault==10)physical.index=nullptr;
  if(fault==11)current=false;
  assert(VerifyExternalGeometry(stock,live,stream,index,freq)==(fault==0));
  auto result=w.Finish(live,stream,index,freq,restore);
  assert(result==(fault==0?Result::Exact:fault<9?Result::Repaired:Result::Dirty));
  assert(!vb.refs&&!ib.refs&&!other.refs);
  if(fault==0||fault==11)assert(!writes);else assert(writes==1);
  ++count;
 }
 std::cout<<"EXTERNAL_GEOMETRY_WITNESS_PASS "<<count<<"\n";
}
'''
with tempfile.TemporaryDirectory() as temp:
    cpp=Path(temp)/"geometry.cpp";exe=Path(temp)/"geometry"
    cpp.write_text(geometry_test)
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-pedantic",str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

# Actual shader/declaration/FVF owner, including partial capture and no-op
# restoration. Extract the production template, not a policy replica.
a=alias.index("// Independently own the stock shader")
pipeline=alias[a:alias.index("// Restore every acquired owner",a)]
a=alias.index("// Recover each independent binding")
binding_recovery=alias[a:alias.index("// A raw DIP consumes",a)]
pipeline_test=r'''
#include <cassert>
#include <iostream>
#include <cstdint>
using DWORD=std::uint32_t;
enum class ExternalTextureRestoreResult { Exact, Repaired, Dirty };
''' + binding_recovery + pipeline + r'''
struct Resource {unsigned refs=0;void Release(){assert(refs);--refs;}};
struct Device {
 Resource *v=nullptr,*p=nullptr,*decl=nullptr,*fvfDecl=nullptr;DWORD fvf=0;unsigned fault=0,writes=0;bool live=true;
 int get(Resource* a,Resource** b){*b=a;if(a)++a->refs;return 0;}
 int GetVertexShader(Resource** b){return get(v,b);}
 int GetPixelShader(Resource** b){get(p,b);return fault==1?-1:0;}
 int GetVertexDeclaration(Resource** b){return get(decl,b);}
 int GetFVF(DWORD* b){*b=fvf;if(fault==2)live=false;return 0;}
 int SetVertexShader(Resource* a){++writes;if(fault==12)live=false;if(fault==8)return -1;if(fault!=9)v=a;return 0;}
 int SetPixelShader(Resource* a){++writes;p=a;return 0;}
 int SetFVF(DWORD a){++writes;fvf=a;decl=fvfDecl;return 0;}
 int SetVertexDeclaration(Resource* a){++writes;decl=a;fvf=0;return 0;}
};
int main(){using W=ExternalPipelineRestoreWitness<Resource,Resource,Resource>;using R=ExternalTextureRestoreResult;
 for(unsigned fault=0;fault<13;++fault){Resource v,p,d,foreign;Device dev{&v,&p,&d,&d,fault==10?0u:274u};dev.fault=fault;W w;auto current=[&](){return dev.live;};
  const bool cap=w.Capture(current,&dev);if(fault==1||fault==2){assert(!cap&&!v.refs&&!p.refs&&!d.refs);continue;}
  assert(cap&&w.Verify(current,&dev));
  if(fault==3||fault==8||fault==9||fault==12)dev.v=&foreign;
  if(fault==8||fault==12)dev.p=nullptr,dev.decl=&foreign;
  if(fault==4)dev.p=nullptr;
  if(fault==5||fault==10)dev.decl=&foreign;
  if(fault==6)dev.fvf=0;
  if(fault==7)dev.live=false;
  if(fault==11)dev.fvfDecl=&foreign,dev.decl=&foreign;
  assert(w.Verify(current,&dev)==(fault==0));
  assert(w.Finish(current,&dev)==(fault==0?R::Exact:(fault>=3&&fault<=6)||fault==10?R::Repaired:R::Dirty));
  assert(!v.refs&&!p.refs&&!d.refs&&!foreign.refs);if(fault==0||fault==7)assert(!dev.writes);
  if(fault==8)assert(dev.writes==3&&dev.v==&foreign&&dev.p==&p&&dev.decl==&d);
  if(fault==12)assert(dev.writes==1&&!dev.live&&!dev.p&&dev.decl==&foreign);
 }std::cout<<"EXTERNAL_PIPELINE_WITNESS_PASS 13\n";
}
'''
with tempfile.TemporaryDirectory() as temp:
    cpp=Path(temp)/"pipeline.cpp";exe=Path(temp)/"pipeline"
    cpp.write_text(pipeline_test)
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-pedantic",str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

# The real final restore coordinator must not certify separately restored
# owners if a later owner changed an earlier binding.
a=alias.index("// Restore every acquired owner")
joint=alias[a:alias.index("} // namespace",a)]
joint_test=r'''
#include <cassert>
#include <cstdint>
#include <iostream>
enum class ExternalTextureRestoreResult { Exact, Repaired, Dirty };
''' + joint + r'''
int main(){using R=ExternalTextureRestoreResult;unsigned cases=0;
 for(unsigned fault=0;fault<9;++fault){
  bool live=true;unsigned g=1,t=2,p=3,calls=0,reads=0;
  auto current=[&](){return live;};
  auto geometry=[&](){assert(calls++==0);return fault==1?R::Dirty:R::Exact;};
  auto textures=[&](){assert(calls++==1);if(fault==2)g=9;return fault==3?R::Repaired:R::Exact;};
  auto pipeline=[&](){assert(calls++==2);if(fault==4)t=9;if(fault==5)g=9;if(fault==6)live=false;if(fault==7)p=9;return fault==8?R::Dirty:R::Exact;};
  auto verify=[&](){++reads;return g==1&&t==2&&p==3;};
  assert(FinishExternalStockState(current,geometry,textures,pipeline,verify)==(fault==0));
  assert(calls==3&&reads==unsigned(fault!=6));++cases;
 }std::cout<<"EXTERNAL_JOINT_RESTORE_PASS "<<cases<<"\n";
}
'''
with tempfile.TemporaryDirectory() as temp:
    cpp=Path(temp)/"joint.cpp";exe=Path(temp)/"joint"
    cpp.write_text(joint_test)
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-pedantic",str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

# Actual retained stock owners: later shader recovery can alter geometry or
# material slots. A bounded second sweep must use retained original refs,
# but may never promote a repaired result to a clean receipt.
retained_test=r'''
#include <array>
#include <cassert>
#include <cstdint>
#include <iostream>
''' + witness + geometry + pipeline + joint + r'''
struct Resource {
 unsigned refs=0;void (*onLastRelease)()=nullptr;
 void Release(){assert(refs);--refs;if(!refs&&onLastRelease){auto f=onLastRelease;onLastRelease=nullptr;f();}}
};
using Geo=ExternalGeometryIdentity<Resource,Resource>;
using W=ExternalPipelineRestoreWitness<Resource,Resource,Resource>;
struct Device {
 Resource *vs=nullptr,*ps=nullptr,*decl=nullptr;
 std::uint32_t fvf=0;
 Resource* texture=nullptr;Geo geo{};
 bool live=true,mutated=false;unsigned fault=0,writes=0,geometryWrites=0,textureWrites=0;
 int get(Resource* a,Resource** b){assert(live);*b=a;if(a)++a->refs;return 0;}
 int GetVertexShader(Resource** b){return get(vs,b);}
 int GetPixelShader(Resource** b){return get(ps,b);}
 int GetVertexDeclaration(Resource** b){return get(decl,b);}
 int GetFVF(std::uint32_t* b){assert(live);*b=fvf;return 0;}
 int SetVertexShader(Resource* a){assert(live);++writes;vs=a;return 0;}
 int SetPixelShader(Resource* a){
  assert(live);++writes;
  if(!mutated){mutated=true;
   if(fault==1||fault==3)geo.index=nullptr;
   if(fault==2)texture=nullptr;
   if(fault==4)live=false;
  }
  if(fault==3)return -1;
  ps=a;return 0;
 }
 int SetFVF(std::uint32_t a){assert(live);++writes;fvf=a;return 0;}
 int SetVertexDeclaration(Resource* a){assert(live);++writes;decl=a;fvf=0;return 0;}
};
Device* active=nullptr;
int main(){
 for(unsigned fault=0;fault<7;++fault){
  Resource v,p,d,vb,ib,tex;Device dev;
  dev.vs=&v;dev.ps=&p;dev.decl=&d;dev.texture=&tex;dev.geo={&vb,&ib,8,32,1,1};dev.fault=fault;
  active=&dev;
  ExternalGeometryRestoreWitness<Resource,Resource> geometryOwner;
  ExternalTextureRestoreWitness<Resource> textureOwner;W pipelineOwner;
  auto current=[&](){return dev.live;};
  auto stream=[&](Resource** out,unsigned* off,unsigned* stride){*off=dev.geo.offset;*stride=dev.geo.stride;return dev.get(dev.geo.vertex,out)>=0;};
  auto index=[&](Resource** out){return dev.get(dev.geo.index,out)>=0;};
  auto freq=[&](unsigned slot,unsigned* value){assert(dev.live);*value=slot?dev.geo.freq1:dev.geo.freq0;return true;};
  auto get=[&](unsigned slot,Resource** out){return dev.get(slot?nullptr:dev.texture,out)>=0;};
  auto set=[&](unsigned slot,Resource* value){assert(dev.live&&!slot&&value==&tex&&tex.refs);++dev.textureWrites;dev.texture=value;return true;};
  auto restore=[&](const Geo& expected){
   assert(dev.live&&vb.refs&&ib.refs);++dev.geometryWrites;
   if(fault!=6||dev.geometryWrites>1)dev.geo=expected;
   return true;
  };
  assert(geometryOwner.Capture(current,stream,index,freq)&&textureOwner.Capture(current,get)&&pipelineOwner.Capture(current,&dev));
  const auto geom=geometryOwner.Identity();const auto textures=textureOwner.Identity();const auto pipe=pipelineOwner.Identity();
  if(fault>=1&&fault<=4)dev.ps=nullptr;
  if(fault==5)tex.onLastRelease=+[](){active->geo.index=nullptr;};
  if(fault==6)dev.geo.index=nullptr;
  unsigned releases=0;
  const bool ok=FinishExternalStockStateRetained(current,
   [&](){return geometryOwner.Recover(current,stream,index,freq,restore);},
   [&](){return textureOwner.Recover(current,get,set);},
   [&](){return pipelineOwner.Recover(current,&dev);},
   [&](){return VerifyExternalGeometry(geom,current,stream,index,freq)&&
     ExternalTextureRestoreWitness<Resource>::VerifyIdentity(textures,current,get)&&
     W::VerifyIdentity(pipe,current,&dev);},
   [&](){++releases;geometryOwner.ReleaseCapture();textureOwner.ReleaseCapture();pipelineOwner.ReleaseCapture();});
  assert(ok==(fault==0)&&releases==1&&!v.refs&&!p.refs&&!d.refs&&!vb.refs&&!ib.refs&&!tex.refs);
  if(fault==0)assert(!dev.writes&&!dev.geometryWrites&&!dev.textureWrites);
  if(fault==1||fault==3)assert(dev.geo.index==&ib&&dev.geometryWrites==1);
  if(fault==2)assert(dev.texture==&tex&&dev.textureWrites==1);
  if(fault==3)assert(!dev.ps);
  if(fault==4)assert(!dev.live&&dev.writes==2&&!dev.geometryWrites&&!dev.textureWrites);
  if(fault==5)assert(!dev.geo.index&&!dev.geometryWrites);
  if(fault==6)assert(dev.geo.index==&ib&&dev.geometryWrites==2);
 }
 std::cout<<"EXTERNAL_RETAINED_CROSS_OWNER_PASS 7\n";
}
'''
with tempfile.TemporaryDirectory() as temp:
    cpp=Path(temp)/"retained.cpp";exe=Path(temp)/"retained"
    cpp.write_text(retained_test)
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-pedantic",str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

# A failed independent geometry/pipeline setter must not skip later repairs.
# Retirement is the only reason to stop writing the remaining stale state.
binding_test=r'''
#include <cassert>
#include <iostream>
''' + binding_recovery + r'''
int main(){
 unsigned cases=0;
 for(unsigned fail=0;fail<5;++fail)for(unsigned retire=0;retire<5;++retire){
  bool live=true;unsigned calls=0,mask=0;
  auto current=[&](){return live;};
  auto setter=[&](unsigned n){assert(live);++calls;mask|=1u<<(n-1);if(retire==n)live=false;return fail!=n;};
  const bool ok=RestoreExternalBindings(current,[&](){return setter(1);},[&](){return setter(2);},[&](){return setter(3);},[&](){return setter(4);});
  assert(ok==(!fail&&!retire));assert(calls==(retire?retire:4));assert(mask==((1u<<calls)-1u));++cases;
 }
 {unsigned calls=0;assert(!RestoreExternalBindings([](){return false;},[&](){++calls;return true;}));assert(!calls);++cases;}
 std::cout<<"EXTERNAL_BINDING_RECOVERY_PASS "<<cases<<"\n";
}
'''
with tempfile.TemporaryDirectory() as temp:
    cpp=Path(temp)/"binding.cpp";exe=Path(temp)/"binding"
    cpp.write_text(binding_test)
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-pedantic",str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

# Compile the actual constant-bank witness used by the isolated PBR draw.
with tempfile.TemporaryDirectory() as temp:
    cpp=Path(temp)/"pbr_constants.cpp";exe=Path(temp)/"pbr_constants"
    cpp.write_text(r'''#include "external_car_pbr_constants.hpp"
#include <cassert>
#include <iostream>
using namespace OutRunVR::DinoSidecar;
struct Device {
 ExternalPbrConstantState state; bool live=true;unsigned fault=0,reads=0,writes=0;
 int GetVertexShaderConstantF(unsigned start,float* dst,unsigned count){assert(start==0&&count==15);++reads;std::memcpy(dst,state.vertex.data(),60*sizeof(float));return fault==1?-1:0;}
 int GetPixelShaderConstantF(unsigned start,float* dst,unsigned count){assert(start==0&&count==2);++reads;std::memcpy(dst,state.pixel.data(),8*sizeof(float));if(fault==2)live=false;return fault==3?-1:0;}
 int SetVertexShaderConstantF(unsigned start,const float* src,unsigned count){assert(start==0&&count==15&&live);++writes;if(fault==6)return -1;if(fault!=7)std::memcpy(state.vertex.data(),src,60*sizeof(float));if(fault==8)live=false;return 0;}
 int SetPixelShaderConstantF(unsigned start,const float* src,unsigned count){assert(start==0&&count==2&&live);++writes;if(fault!=9)std::memcpy(state.pixel.data(),src,8*sizeof(float));return fault==9?-1:0;}
};
int main(){for(unsigned fault=0;fault<11;++fault){Device d;d.state.vertex[16]=1;d.state.vertex[32]=2;d.state.vertex[48]=3;d.state.pixel[7]=4;ExternalPbrConstantState stock;auto current=[&](){return d.live;};d.fault=fault;const bool captured=stock.Capture(current,&d);if(fault>=1&&fault<=3){assert(!captured&&!d.writes);continue;}assert(captured&&stock.Verify(current,&d));if(fault==4)d.state.vertex[32]=5;if(fault==5)d.state.pixel[7]=6;if(fault>=6&&fault<=9){d.state.vertex[48]=7;d.state.pixel[7]=8;}if(fault==10)d.live=false;assert(stock.Verify(current,&d)==(fault==0));assert(stock.Finish(current,&d)==(fault==0));assert(d.writes==(fault==0||fault==10?0u:fault==8?1u:2u));if(fault==4||fault==5)assert(stock.Same(d.state));if(fault==6||fault==7)assert(d.state.pixel==stock.pixel&&d.state.vertex!=stock.vertex);if(fault==8)assert(!d.live&&d.state.pixel!=stock.pixel);if(fault==9)assert(d.state.vertex==stock.vertex&&d.state.pixel!=stock.pixel);}
 std::cout<<"EXTERNAL_PBR_CONSTANT_STATE_PASS 11\n";
}
''')
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-pedantic",
        "-I",str(root/"src/vr/game"),str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

# Exact physical depth/alpha and fixed-transform state banks from the
# production isolated mesh owner. Repaired values never certify a pair.
with tempfile.TemporaryDirectory() as temp:
    cpp=Path(temp)/"physical_state.cpp";exe=Path(temp)/"physical_state"
    cpp.write_text(r'''#include "external_car_pbr_constants.hpp"
#include <cassert>
#include <iostream>
using namespace OutRunVR::DinoSidecar;
using Bank=ExternalPhysicalStateBank<unsigned,unsigned,12>;
struct Matrix {float m[4][4]{};};
using Transforms=ExternalPhysicalStateBank<unsigned,Matrix,3>;
int main(){
 unsigned cases=0;
 for(unsigned fault=0;fault<9;++fault){
  Bank stock; for(unsigned i=0;i<12;++i)stock.keys[i]=i;
  std::array<unsigned,12> physical{1,1,4,8,9,0,1,2,3,1,15,1};
  const auto before=physical;
  bool live=true,capturing=true;unsigned writes=0;
  auto current=[&](){return live;};
  auto read=[&](unsigned key,unsigned* value){
   assert(live);*value=physical[key];
   if(fault==1&&capturing&&key==5)return false;
   if(fault==2&&capturing&&key==7)live=false;
   if(fault==7&&!capturing&&key==1)return false;
   return true;
  };
  auto write=[&](unsigned key,unsigned value){
   assert(live);++writes;
   if(fault==5&&key==1)return false;
   if(fault!=6||key!=1)physical[key]=value;
   if(fault==8&&key==1)live=false;
   return true;
  };
  bool cap=stock.Capture(current,read);capturing=false;
  if(fault==1||fault==2){assert(!cap&&!writes);++cases;continue;}
  assert(cap);
  Bank glass=stock;glass.values[1]=0;glass.values[5]=1;
  physical=glass.values;
  assert(glass.Verify(current,read)==(fault!=7));
  if(fault==3){physical[1]=1;assert(!glass.Verify(current,read));physical[1]=0;}
  if(fault==4){physical[5]=0;assert(!glass.Verify(current,read));physical[5]=1;}
  assert(!stock.Recover(current,read,write));
  assert(writes==(fault==8?1u:2u));
  assert(stock.Verify(current,read)==(fault<5));
  if(fault<5)assert(physical==before);
  if(fault==5||fault==6)assert(physical[1]==0&&physical[5]==0);
  ++cases;
 }
 for(unsigned fault=0;fault<4;++fault){
  Transforms stock{{0,1,2},{}};
  std::array<Matrix,3> actual{};
  for(unsigned i=0;i<3;++i)actual[i].m[3][0]=float(i+1);
  bool live=true;unsigned writes=0;
  auto current=[&](){return live;};
  auto read=[&](unsigned i,Matrix* value){assert(live);*value=actual[i];return true;};
  auto write=[&](unsigned i,const Matrix& value){assert(live);++writes;if(fault==2&&i==0){live=false;return false;}actual[i]=value;return true;};
  assert(stock.Capture(current,read)&&stock.Verify(current,read));
  Transforms eye=stock;eye.values[0].m[3][0]=7.f;eye.values[1].m[3][0]=0.06f;
  actual=eye.values;
  if(fault==1)actual[1].m[3][0]=0.f;
  if(fault==3)actual[2].m[2][0]=1.f;
  assert(eye.Verify(current,read)==(fault==0||fault==2));
  assert(!stock.Recover(current,read,write));
  assert(writes==(fault==2?1u:fault==3?3u:2u));
  assert(stock.Verify(current,read)==(fault!=2));++cases;
 }
 std::cout<<"EXTERNAL_PHYSICAL_RASTER_STATE_PASS "<<cases<<"\n";
}
''')
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-pedantic",
        "-I",str(root/"src/vr/game"),str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)


# Compile the actual sampling/routing descriptor and D3D getter/setter
# lambdas from DrawNativeScene, not a parallel policy implementation.
with tempfile.TemporaryDirectory() as temp:
    import re
    mesh=(root/"src/vr/game/dino_external_d3d9.hpp").read_text()
    start=mesh.index("        struct SamplerKey")
    end=mesh.index("        auto expectWorldConstants",start)
    sampling=mesh[start:end]
    names=sorted(set(re.findall(r"\bD3D(?:SAMP_|TSS_|TADDRESS_|TEXF_|TA_|TOP_|TTFF_)\w+",sampling)))
    enums="enum : unsigned { "+",".join(f"{name}={i+1}" for i,name in enumerate(names))+" };"
    cpp=Path(temp)/"sampling_state.cpp";exe=Path(temp)/"sampling_state"
    cpp.write_text(r'''#include "external_car_pbr_constants.hpp"
#include <cassert>
#include <iostream>
using namespace OutRunVR::DinoSidecar;
using DWORD=unsigned;
using D3DSAMPLERSTATETYPE=unsigned;
using D3DTEXTURESTAGESTATETYPE=unsigned;
constexpr DWORD FALSE=0;
''' + enums + r'''
bool SUCCEEDED(int hr){return hr>=0;}
struct Device {
 std::array<std::array<DWORD,64>,3> samplers{},routing{};
 unsigned reads=0,writes=0,fault=0;
 bool live=true;
 int GetSamplerState(unsigned slot,unsigned key,DWORD* out){
  assert(live);++reads;*out=samplers[slot][key];
  if(fault==1&&slot==0&&key==D3DSAMP_MINFILTER)return -1;
  if(fault==2&&slot==0&&key==D3DSAMP_MINFILTER)live=false;
  return 0;
 }
 int SetSamplerState(unsigned slot,unsigned key,DWORD v){
  assert(live);++writes;
  if(fault==3&&key==D3DSAMP_MINFILTER)return -1;
  samplers[slot][key]=v;
  if(fault==4&&key==D3DSAMP_MINFILTER)live=false;
  return 0;
 }
 int GetTextureStageState(unsigned stage,unsigned key,DWORD* out){
  assert(live);++reads;*out=routing[stage][key];return 0;
 }
 int SetTextureStageState(unsigned stage,unsigned key,DWORD v){
  assert(live);++writes;routing[stage][key]=v;return 0;
 }
};
int main(){
 unsigned cases=0;
 for(bool witnessPbr:{false,true})for(unsigned fault=0;fault<8;++fault){
  constexpr bool acVisual=false; // legacy state matrix; AC has a separate four-slot fixture
  Device physical;auto* device=&physical;
  auto current=[&](){return physical.live;};
''' + sampling + r'''
  physical.fault=fault;
  const bool captured=stockSampling.Capture(current,readSampling);
  if(fault==1||fault==2){assert(!captured&&!physical.writes);++cases;continue;}
  assert(captured&&physical.reads==(witnessPbr?24u:8u));
  assert(stockRouting.Capture(current,readRouting));
  for(unsigned i=0;i<meshSampling.activeCount;++i){
   auto k=meshSampling.keys[i];physical.samplers[k.slot][k.state]=meshSampling.values[i];
  }
  for(unsigned i=0;i<meshRouting.activeCount;++i){
   auto k=meshRouting.keys[i];physical.routing[k.stage][k.state]=meshRouting.values[i];
  }
  assert(meshSampling.Verify(current,readSampling)&&meshRouting.Verify(current,readRouting));
  if(fault==5){physical.samplers[0][D3DSAMP_MAXMIPLEVEL]=7;assert(!meshSampling.Verify(current,readSampling));}
  if(fault==6){physical.routing[1][D3DTSS_COLOROP]=99;assert(!meshRouting.Verify(current,readRouting));}
  if(fault==7){
   physical.samplers[2][D3DSAMP_SRGBTEXTURE]=1;
   assert(meshSampling.Verify(current,readSampling)==!witnessPbr);
  }
  assert(!stockSampling.Recover(current,readSampling,writeSampling));
  if(fault==4){assert(!physical.live);++cases;continue;}
  assert(!stockRouting.Recover(current,readRouting,writeRouting));
  assert(stockRouting.Verify(current,readRouting));
  assert(stockSampling.Verify(current,readSampling)==(fault!=3));
  ++cases;
 }
 // Active range must fail before reading or writing an invalid stage.
 ExternalPhysicalStateBank<unsigned,unsigned,1> invalid;invalid.activeCount=2;
 auto current=[](){return true;};
 auto read=[](unsigned,unsigned*){assert(false);return false;};
 auto write=[](unsigned,unsigned){assert(false);return false;};
 assert(!invalid.Capture(current,read)&&!invalid.Verify(current,read)&&!invalid.Recover(current,read,write));
 std::cout<<"EXTERNAL_PHYSICAL_SAMPLING_STATE_PASS "<<cases+1<<"\n";
}
''')
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-pedantic",
        "-I",str(root/"src/vr/game"),str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)


# Extract the real DrawNativeScene capture/restore block, with every physical
# getter and retained COM owner. A partial snapshot always fails closed, but
# successfully acquired prefixes must be repaired and never write unknown state.
with tempfile.TemporaryDirectory() as temp:
    import re
    mesh=(root/"src/vr/game/dino_external_d3d9.hpp").read_text()
    alias=(root/"src/vr/game/external_car_texture_alias.hpp").read_text()
    lo=mesh.index("        ExternalTextureRestoreWitness<IDirect3DBaseTexture9> stockTextures;")
    hi=mesh.index("        IDirect3DStateBlock9* saved=nullptr;",lo)
    capture=mesh[lo:hi]
    owners=alias[alias.index("enum class ExternalTextureRestoreResult"):alias.index("} // namespace OutRunVR::DinoSidecar")]
    names=sorted(set(re.findall(r"\bD3D(?:RS_|TS_|ZB_|CMP_|BLENDOP_|BLEND_|COLORWRITEENABLE_|VBF_|FILL_|CULL_|SAMP_|TADDRESS_|TEXF_|TSS_|TA_|TOP_|TTFF_)\w+",capture)))
    enums="enum : unsigned { "+",".join(f"{name}={i+1}" for i,name in enumerate(names))+" };"
    cpp=Path(temp)/"capture_prefix.cpp";exe=Path(temp)/"capture_prefix"
    cpp.write_text(r'''#include "../d3d9/internal_wvp_write.hpp"
#include "external_car_pbr_constants.hpp"
#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <iostream>
namespace OutRunVR::DinoSidecar {
''' + owners + r'''
}
using namespace OutRunVR::DinoSidecar;
using DWORD=unsigned;
using D3DRENDERSTATETYPE=unsigned;
using D3DTRANSFORMSTATETYPE=unsigned;
using D3DSAMPLERSTATETYPE=unsigned;
using D3DTEXTURESTAGESTATETYPE=unsigned;
constexpr DWORD FALSE=0,TRUE=1;
''' + enums + r'''
bool SUCCEEDED(int hr){return hr>=0;}bool FAILED(int hr){return hr<0;}
struct D3DMATRIX {float m[4][4]{};};
bool ExternalCarPbrNormalMatrix(const float*,float*){return true;}
struct Resource {unsigned refs=0;void Release(){assert(refs);--refs;}};
using IDirect3DBaseTexture9=Resource;
using IDirect3DVertexBuffer9=Resource;
using IDirect3DIndexBuffer9=Resource;
using IDirect3DVertexShader9=Resource;
using IDirect3DPixelShader9=Resource;
using IDirect3DVertexDeclaration9=Resource;
struct Device {
 std::array<Resource,9> objects{};
 std::array<Resource*,8> binding{};
 std::array<unsigned,1200> value{};
 std::array<D3DMATRIX,128> matrices{};
 std::array<float,60> vs{};
 std::array<float,16> nativeWvp{};
 unsigned wvpReads=0;
 std::array<float,8> ps{};
 std::array<bool,1200> seen{};
 bool capturing=true,rasterLive=true,restoreLive=true,cross=false,crossed=false;
 unsigned faultAt=0,faultMode=0,reads=0,writes=0,failedId=1200;
 static constexpr unsigned raster(unsigned k){return 32+k;}
 static constexpr unsigned transform(unsigned k){return 160+k;}
 static constexpr unsigned sampling(unsigned slot,unsigned k){return 320+slot*128+k;}
 static constexpr unsigned routing(unsigned stage,unsigned k){return 720+stage*128+k;}
 static constexpr unsigned streamOffset=14,streamStride=15;
 Device(){
  for(unsigned i=0;i<binding.size();++i)binding[i]=&objects[i];
  binding[1]=nullptr;
  for(unsigned i=0;i<value.size();++i)value[i]=1000+i;
  value[10]=0; // declaration path, not an FVF cache
  for(unsigned i=0;i<matrices.size();++i)matrices[i].m[0][0]=float(i+1);
  vs[0]=11.f;ps[0]=12.f;
 }
 void corrupt(unsigned id){
  if(id<=4||id==7||id==8||id==9){
   unsigned slot=id<=4?id:id-2;binding[slot]=&objects[8];
  }else if(id==11)vs[0]=777.f;
  else if(id==12)ps[0]=888.f;
  else if(id>=160&&id<288)matrices[id-160].m[0][0]=999.f;
  else value[id]=999999;
 }
 int step(unsigned id){
  assert(restoreLive);
  if(!capturing)return 0;
  if(++reads!=faultAt){seen[id]=true;return 0;}
  failedId=id;capturing=false;
  for(unsigned target:{0u,3u,5u,7u,11u,raster(D3DRS_ZENABLE),
      transform(D3DTS_WORLD),sampling(0,D3DSAMP_ADDRESSU),routing(0,D3DTSS_RESULTARG)})
   if(seen[target])corrupt(target);
  corrupt(id);
  // FVF and declaration are a coupled unit: a failed FVF read makes the
  // declaration unsafe to restore even though its COM reference is retained.
  if(id==10)corrupt(9);
  if(faultMode==1){rasterLive=false;return 0;}
  if(faultMode==2){rasterLive=restoreLive=false;return -1;}
  return -1;
 }
 void write(unsigned id){
  assert(restoreLive&&seen[id]);++writes;
 }
 void afterWrite(){if(faultMode==3)restoreLive=false;}
 int get(unsigned id,unsigned slot,Resource** out){
  *out=binding[slot];if(*out)++(*out)->refs;return step(id);
 }
 int set(unsigned id,unsigned slot,Resource* p){
  write(id);assert(!p||p->refs);
  binding[slot]=p;
  if(id==7&&cross&&!crossed){crossed=true;corrupt(0);corrupt(3);}
  afterWrite();return 0;
 }
 int scalar(unsigned id,DWORD* out){*out=value[id];return step(id);}
 int scalarSet(unsigned id,DWORD v){write(id);value[id]=v;afterWrite();return 0;}
 int GetTexture(unsigned slot,Resource** out){return get(slot,slot,out);}
 int SetTexture(unsigned slot,Resource* p){return set(slot,slot,p);}
 int GetStreamSource(unsigned slot,Resource** out,unsigned* off,unsigned* stride){
  assert(slot==0);*off=value[streamOffset];*stride=value[streamStride];return get(3,3,out);
 }
 int SetStreamSource(unsigned slot,Resource* p,unsigned off,unsigned stride){
  assert(slot==0);value[streamOffset]=off;value[streamStride]=stride;return set(3,3,p);
 }
 int GetIndices(Resource** out){return get(4,4,out);}
 int SetIndices(Resource* p){return set(4,4,p);}
 int GetStreamSourceFreq(unsigned slot,unsigned* out){return scalar(5+slot,out);}
 int SetStreamSourceFreq(unsigned slot,unsigned v){return scalarSet(5+slot,v);}
 int GetVertexShader(Resource** out){return get(7,5,out);}
 int GetPixelShader(Resource** out){return get(8,6,out);}
 int GetVertexDeclaration(Resource** out){return get(9,7,out);}
 int GetFVF(DWORD* out){return scalar(10,out);}
 int SetVertexShader(Resource* p){return set(7,5,p);}
 int SetPixelShader(Resource* p){return set(8,6,p);}
 int SetVertexDeclaration(Resource* p){assert(seen[10]);value[10]=0;return set(9,7,p);}
 int SetFVF(DWORD v){assert(seen[9]);return scalarSet(10,v);}
 int GetVertexShaderConstantF(unsigned start,float* out,unsigned count){
  if(start==64){assert(count==4&&restoreLive);++wvpReads;
   std::memcpy(out,nativeWvp.data(),sizeof(nativeWvp));return 0;}
  assert(!start&&count==15);std::memcpy(out,vs.data(),sizeof(float)*vs.size());return step(11);
 }
 int GetPixelShaderConstantF(unsigned start,float* out,unsigned count){
  assert(!start&&count==2);std::memcpy(out,ps.data(),sizeof(float)*ps.size());return step(12);
 }
 int SetVertexShaderConstantF(unsigned start,const float* src,unsigned count){
  assert(!start&&count==15);write(11);std::memcpy(vs.data(),src,sizeof(float)*vs.size());afterWrite();return 0;
 }
 int SetPixelShaderConstantF(unsigned start,const float* src,unsigned count){
  assert(!start&&count==2);write(12);std::memcpy(ps.data(),src,sizeof(float)*ps.size());afterWrite();return 0;
 }
 int GetRenderState(unsigned k,DWORD* out){return scalar(raster(k),out);}
 int SetRenderState(unsigned k,DWORD v){return scalarSet(raster(k),v);}
 int GetTransform(unsigned k,D3DMATRIX* out){*out=matrices[k];return step(transform(k));}
 int SetTransform(unsigned k,const D3DMATRIX* v){write(transform(k));matrices[k]=*v;afterWrite();return 0;}
 int GetSamplerState(unsigned slot,unsigned k,DWORD* out){return scalar(sampling(slot,k),out);}
 int SetSamplerState(unsigned slot,unsigned k,DWORD v){return scalarSet(sampling(slot,k),v);}
 int GetTextureStageState(unsigned stage,unsigned k,DWORD* out){return scalar(routing(stage,k),out);}
 int SetTextureStageState(unsigned stage,unsigned k,DWORD v){return scalarSet(routing(stage,k),v);}
 bool exact(unsigned id) const {
  if(id<=4||id==7||id==8||id==9){
   unsigned slot=id<=4?id:id-2;
   return binding[slot]==(slot==1?nullptr:&objects[slot]);
  }
  if(id==11)return vs[0]==11.f;
  if(id==12)return ps[0]==12.f;
  if(id>=160&&id<288)return matrices[id-160].m[0][0]==float(id-160+1);
  return value[id]==(id==10?0u:1000u+id);
 }
};
struct GpuDrawResult {struct {bool stateMayBeDirty=false,stateRestored=false;} receipt;};
GpuDrawResult runCapture(Device* device,bool pbrReady_,bool applyFault=false){
 struct {bool acVisual=false;} cpu_;
 GpuDrawResult result{};
 const bool isolated=true;
 const auto originalWriter=OutRunVR::InternalWvp::Serial();
 auto writerCurrent=[&](){return !isolated||originalWriter==OutRunVR::InternalWvp::Serial();};
 auto current=[&](){return device->rasterLive&&device->restoreLive;};
 auto restorable=[&](){return device->restoreLive;};
 D3DMATRIX world{},view{},projection{};
''' + capture + r'''
 // The actual success-path restore closure is also compiled and exercised.
 (void)expectRaster;(void)expectWorldConstants;
 device->capturing=false;
 if(applyFault){device->corrupt(0);device->corrupt(7);}
 result.receipt.stateRestored=restoreWholeStockState()&&verifyStockWvp();
 result.receipt.stateMayBeDirty=!result.receipt.stateRestored;
 return result;
}
int main(){
 unsigned cases=0;
 for(bool pbr:{false,true}){
  const unsigned last=pbr?75u:57u;
  for(unsigned fault:{0u,1u,3u,5u,7u,9u,11u,14u,16u,41u,44u,50u,57u,75u}){
   if(fault>last)continue;
   Device d;d.faultAt=fault;
   const auto result=runCapture(&d,pbr);
   assert(result.receipt.stateMayBeDirty==bool(fault));
   assert(result.receipt.stateRestored==!fault);
   for(auto& object:d.objects)assert(!object.refs);
   if(fault){
    assert(d.failedId<d.seen.size()&&!d.seen[d.failedId]);
    assert(!d.exact(d.failedId));
    for(unsigned id=0;id<d.seen.size();++id)
     if(d.seen[id]&&!(id==9&&d.failedId==10))assert(d.exact(id));
    if(d.failedId==10)assert(!d.exact(9));
   }else assert(!d.writes&&d.reads==last&&d.wvpReads==2);
   ++cases;
  }
  // Loss of raster permission without loss of restoration still repairs
  // the captured prefix. Reset/owner retirement never writes stale values.
  for(unsigned mode:{1u,2u,3u}){
   Device d;d.faultAt=11;d.faultMode=mode;
   const auto result=runCapture(&d,pbr);
   assert(result.receipt.stateMayBeDirty&&!result.receipt.stateRestored);
   for(auto& object:d.objects)assert(!object.refs);
   if(mode==1)assert(!d.rasterLive&&d.restoreLive&&d.exact(0)&&d.exact(3)&&d.exact(7));
   if(mode==2)assert(!d.restoreLive&&!d.writes);
   if(mode==3)assert(!d.restoreLive&&d.writes==1);
   ++cases;
  }
  // Later shader restoration can change an earlier geometry/texture bank.
  // The bounded retry must keep all original references through both sweeps.
  for(bool partial:{false,true}){
   Device d;d.cross=true;
   if(partial)d.faultAt=11;
   const auto result=runCapture(&d,pbr,!partial);
   assert(result.receipt.stateMayBeDirty&&!result.receipt.stateRestored);
   assert(d.crossed&&d.exact(0)&&d.exact(3)&&d.exact(7));
   for(auto& object:d.objects)assert(!object.refs);
   ++cases;
  }
 }
 std::cout<<"EXTERNAL_ACTUAL_CAPTURE_PREFIX_PASS "<<cases<<"\n";
}
''')
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-pedantic",
        "-Wno-unused-variable","-Wno-unused-but-set-variable",
        "-I",str(root/"src/vr/game"),str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)


# Execute the entire real DrawNativeScene member (not a reimplementation of
# its draw loop) and actual PBR shader bind methods with a D3D9 state mock.
# Resources are preinstalled; real upload, native caller and hardware are
# deliberately outside this fixture. Two eye phases use the same production
# body/dashboard call pattern, including nested and ordered composition.
with tempfile.TemporaryDirectory() as temp:
    import re
    mesh=(root/"src/vr/game/dino_external_d3d9.hpp").read_text()
    shader=(root/"src/vr/game/dino_external_pbr_shader.hpp").read_text()
    draw=mesh[mesh.index("    bool CollectIsolatedGlass("):mesh.index("\n};\ninline GpuOwner& GlobalGpu()")]
    mesh_type=mesh[mesh.index("    struct GpuMesh {"):mesh.index("    Model cpu_{};")]
    dashboard=mesh[mesh.index("    const DashboardBinding* DashboardFor("):mesh.index("\npublic:\n    explicit GpuOwner")]
    types=mesh[mesh.index("enum class FerrariModelSlot"):mesh.index("class GpuOwner final")]
    pbr=shader[shader.index("    template<class Current>\n    HRESULT SetWorldGuarded("):shader.rindex("\n};")]
    names=sorted(set(re.findall(r"\bD3D(?:RS_|TS_|ZB_|CMP_|BLENDOP_|BLEND_|COLORWRITEENABLE_|VBF_|FILL_|CULL_|SAMP_|TADDRESS_|TEXF_|TSS_|TA_|TOP_|TTFF_|FVF_|SBT_|PT_)\w+",draw+pbr)))
    # Unique tokens; bitmask FVF and color flags retain their OR semantics.
    enums="enum : unsigned { "+",".join(f"{name}={i+1}" for i,name in enumerate(names))+" };"
    cpp=Path(temp)/"whole_draw.cpp";exe=Path(temp)/"whole_draw"
    cpp.write_text(r'''#include "../d3d9/internal_wvp_write.hpp"
#include "external_car_texture_alias.hpp"
#include "external_car_native_stock_replay.hpp"
#include "external_car_pbr_constants.hpp"
#include "external_car_draw_order.hpp"
#include "external_car_ac_glass_face.hpp"
#include "external_car_pbr_eye_math.hpp"
#include "external_car_pbr_normal_math.hpp"
#include "external_car_stereo_retry.hpp"
#include "dino_external_original_car_gate.hpp"
#include <cassert>
#include <iostream>
using HRESULT=int;using DWORD=unsigned;using UINT=unsigned;
using D3DRENDERSTATETYPE=unsigned;using D3DTRANSFORMSTATETYPE=unsigned;
using D3DSAMPLERSTATETYPE=unsigned;using D3DTEXTURESTAGESTATETYPE=unsigned;
constexpr HRESULT S_OK=0,E_FAIL=-1;
constexpr DWORD FALSE=0,TRUE=1;
''' + enums + r'''
bool SUCCEEDED(int hr){return hr>=0;}bool FAILED(int hr){return hr<0;}
struct D3DMATRIX {float m[4][4]{};};
#define _34 m[2][3]
struct Resource {unsigned refs=0,id=0;void Release(){assert(refs);--refs;}};
using IDirect3DBaseTexture9=Resource;using IDirect3DTexture9=Resource;
using IDirect3DVertexBuffer9=Resource;using IDirect3DIndexBuffer9=Resource;
using IDirect3DVertexShader9=Resource;using IDirect3DPixelShader9=Resource;
using IDirect3DVertexDeclaration9=Resource;
struct Physical {
 Resource *vb=nullptr,*ib=nullptr,*vs=nullptr,*ps=nullptr,*decl=nullptr;
 unsigned offset=0,stride=0,fvf=0;
 std::array<unsigned,2> freq{1,1};
 std::array<Resource*,3> tex{};
 std::array<DWORD,128> raster{};
 std::array<D3DMATRIX,128> matrix{};
 std::array<std::array<DWORD,128>,3> sample{},route{};
 std::array<float,272> vc{};std::array<float,8> pc{};
 bool Same(const Physical& b) const {
  return vb==b.vb&&ib==b.ib&&vs==b.vs&&ps==b.ps&&decl==b.decl&&offset==b.offset&&stride==b.stride&&
   fvf==b.fvf&&freq==b.freq&&tex==b.tex&&raster==b.raster&&sample==b.sample&&route==b.route&&
   vc==b.vc&&pc==b.pc&&!std::memcmp(matrix.data(),b.matrix.data(),sizeof(matrix));
 }
};
struct IDirect3DDevice9;
struct IDirect3DStateBlock9 {
 IDirect3DDevice9* device;Physical saved{};
 HRESULT Capture();HRESULT Apply();void Release(){delete this;}
};
struct IDirect3DDevice9 {
 Physical p{};Resource fvfDecl{0,99};
 unsigned reads=0,writes=0,rasterWrites=0,samplerWrites=0,textureWrites=0,blocks=0,applies=0;
 unsigned failWrite=0,noOpState=0,retireWrite=0,failApply=0,writerApply=0;
 bool live=true,allowRaster=true,allowRestore=true,failCreate=false;
 int read(){assert(live);++reads;return S_OK;}
 int write(){assert(live);++writes;
  if(writes==retireWrite){live=allowRaster=allowRestore=false;return E_FAIL;}
  return writes==failWrite?E_FAIL:S_OK;
 }
 template<class T> int get(T x,T* out){*out=x;return read();}
 int getRef(Resource* x,Resource** out){*out=x;if(x)++x->refs;return read();}
 template<class T> int set(T& dst,const T& x){const int hr=write();if(SUCCEEDED(hr))dst=x;return hr;}
 int GetTexture(unsigned i,Resource** out){return getRef(p.tex[i],out);}
 int SetTexture(unsigned i,Resource* x){++textureWrites;return set(p.tex[i],x);}
 int GetStreamSource(unsigned,Resource** out,unsigned* o,unsigned* s){*o=p.offset;*s=p.stride;return getRef(p.vb,out);}
 int SetStreamSource(unsigned,Resource* x,unsigned o,unsigned s){int hr=set(p.vb,x);if(SUCCEEDED(hr)){p.offset=o;p.stride=s;}return hr;}
 int GetIndices(Resource** out){return getRef(p.ib,out);}
 int SetIndices(Resource* x){return set(p.ib,x);}
 int GetStreamSourceFreq(unsigned i,unsigned* out){return get(p.freq[i],out);}
 int SetStreamSourceFreq(unsigned i,unsigned x){return set(p.freq[i],x);}
 int GetVertexShader(Resource** out){return getRef(p.vs,out);}
 int GetPixelShader(Resource** out){return getRef(p.ps,out);}
 int GetVertexDeclaration(Resource** out){return getRef(p.decl,out);}
 int GetFVF(DWORD* out){return get(p.fvf,out);}
 int SetVertexShader(Resource* x){return set(p.vs,x);}
 int SetPixelShader(Resource* x){return set(p.ps,x);}
 int SetVertexDeclaration(Resource* x){int hr=set(p.decl,x);if(SUCCEEDED(hr))p.fvf=0;return hr;}
 int SetFVF(DWORD x){int hr=set(p.fvf,x);if(SUCCEEDED(hr))p.decl=&fvfDecl;return hr;}
 int GetRenderState(unsigned i,DWORD* out){return get(p.raster[i],out);}
 int SetRenderState(unsigned i,DWORD x){++rasterWrites;if(noOpState==i)return write();return set(p.raster[i],x);}
 int GetTransform(unsigned i,D3DMATRIX* out){return get(p.matrix[i],out);}
 int SetTransform(unsigned i,const D3DMATRIX* x){return set(p.matrix[i],*x);}
 int GetSamplerState(unsigned i,unsigned k,DWORD* out){return get(p.sample[i][k],out);}
 int SetSamplerState(unsigned i,unsigned k,DWORD x){++samplerWrites;return set(p.sample[i][k],x);}
 int GetTextureStageState(unsigned i,unsigned k,DWORD* out){return get(p.route[i][k],out);}
 int SetTextureStageState(unsigned i,unsigned k,DWORD x){return set(p.route[i][k],x);}
 int GetVertexShaderConstantF(unsigned i,float* out,unsigned count){std::memcpy(out,p.vc.data()+4*i,16*count);return read();}
 int GetPixelShaderConstantF(unsigned i,float* out,unsigned count){std::memcpy(out,p.pc.data()+4*i,16*count);return read();}
 int SetVertexShaderConstantF(unsigned i,const float* src,unsigned count){int hr=write();if(SUCCEEDED(hr))std::memcpy(p.vc.data()+4*i,src,16*count);return hr;}
 int SetPixelShaderConstantF(unsigned i,const float* src,unsigned count){int hr=write();if(SUCCEEDED(hr))std::memcpy(p.pc.data()+4*i,src,16*count);return hr;}
 int CreateStateBlock(unsigned,IDirect3DStateBlock9** out){assert(live);++blocks;*out=new IDirect3DStateBlock9{this,{}};return failCreate?E_FAIL:S_OK;}
 int DrawIndexedPrimitive(unsigned,unsigned,unsigned,unsigned,unsigned,unsigned){assert(false);return E_FAIL;}
};
HRESULT IDirect3DStateBlock9::Capture(){assert(device->live);saved=device->p;return S_OK;}
HRESULT IDirect3DStateBlock9::Apply(){
 assert(device->live);++device->applies;
 if(device->applies==device->failApply){device->p=saved;device->p.raster[D3DRS_ZWRITEENABLE]=999;return E_FAIL;}
 device->p=saved;
 if(device->applies==device->writerApply){OutRunVR::InternalWvp::NoteOriginalWrite();device->p.vc[256]=77;}
 return S_OK;
}
namespace OutRunVR::GameSemantic {struct ScopedExternalVehicleSemantic {~ScopedExternalVehicleSemantic(){}};}
namespace OutRunVR::DinoSidecar {
struct ScopedExternalPbrStereo {ScopedExternalPbrStereo(Resource*,Resource*){}};
bool RuntimeExternalCarAtomicStageReady(){return false;}
struct PbrShaders {
 Resource *vs_=nullptr,*ps_=nullptr;
 Resource* VertexShader() const{return vs_;}
 Resource* PixelShader() const{return ps_;}
''' + pbr + r'''
};
''' + types + r'''
class TestOwner {
 bool UsesKn5Cockpit() const noexcept{return false;} // OVC mock, never a desktop AC owner
''' + mesh_type + r'''
 Model cpu_{};ExternalTextureAliasPlan textureAliases_{};
 std::vector<GpuMesh> meshes_;
 std::vector<Resource*> textures_,normals_,orms_;
 std::vector<bool> ormLuminance_;
 PbrShaders pbrShaders_{};
 bool pbrReady_=false,gpuBusy_=false;unsigned gpuRetirementDepth_=0;
 IDirect3DDevice9* owner_=nullptr;std::uint64_t gpuGeneration_=1;
 struct GpuOperation {bool& busy;explicit GpuOperation(bool& flag):busy(flag){busy=true;}~GpuOperation(){busy=false;}};
 enum class Preparation {Ready};Preparation preparation_=Preparation::Ready;
 SidecarRole role_=SidecarRole::Vehicle;
 ExternalStereoRetryPolicy stereoRetry_;ExternalIsolatedRetryPolicy isolatedRetry_;
 bool EnsureResources(IDirect3DDevice9*){assert(false);return false;}
 void QuarantineFailedSubmission(IDirect3DDevice9*){assert(false);}
''' + dashboard + r'''
public:
 std::array<Resource,16> resource{};
 TestOwner(IDirect3DDevice9* d,bool pbr,bool dashboardOwner):pbrReady_(pbr),owner_(d),
  role_(dashboardOwner?SidecarRole::DashboardOverlay:SidecarRole::Vehicle){
  for(unsigned i=0;i<resource.size();++i)resource[i].id=(dashboardOwner?100:0)+i;
  textures_={&resource[0],&resource[1]};normals_={&resource[2],nullptr};orms_={&resource[3],nullptr};
  textureAliases_.albedo={0,1};textureAliases_.normal={0,1};textureAliases_.orm={0,1};
  ormLuminance_={false,false};cpu_.pbrMaterials.resize(2);
  cpu_.pbrMaterials[0].normal.dds={1};cpu_.pbrMaterials[0].orm.dds={1};
  pbrShaders_.vs_=&resource[4];pbrShaders_.ps_=&resource[5];
  if(dashboardOwner){
   DashboardBinding b{};b.inputMax=100.f;b.angleMaxRad=1.f;cpu_.dashboardBindings.push_back(b);
   meshes_.push_back({&resource[6],&resource[7],3,3,0,0,false,{0,0,0}});
  }else {
   meshes_.push_back({&resource[6],&resource[7],3,3,0,-1,false,{0,0,0}});
   meshes_.push_back({&resource[8],&resource[9],3,3,0,-1,false,{0,0,0}});
   meshes_.push_back({&resource[10],&resource[11],3,3,1,-1,true,{0,0,1}});
   meshes_.push_back({&resource[12],&resource[13],3,3,1,-1,true,{0,0,4}});
  }
 }
 void Retire(){++gpuGeneration_;owner_=nullptr;}
 void RemoveGlass(){meshes_.erase(meshes_.begin()+2,meshes_.end());}
 void AddSkippedGlass(){for(unsigned i=0;i<64;++i)meshes_.push_back(meshes_[2]);}
 void OverflowPlan(){while(meshes_.size()<=MaxGroups)meshes_.push_back(meshes_[0]);}
 unsigned LegacyCooldown()const{return stereoRetry_.remaining;}
 unsigned PrivateCooldown()const{return isolatedRetry_.remaining;}
 void AdmitPrivate(){assert(isolatedRetry_.AllowSeed(9));}
 void CorruptMaterial(unsigned fault){
  if(fault==0)meshes_[1].material=MaxMaterials;
  if(fault==1)cpu_.pbrMaterials.clear();
  if(fault==2)ormLuminance_.clear();
  if(fault==3)meshes_[1].indexCount=4;
  if(fault==4)meshes_[1].vb=nullptr;
 }
''' + draw + r'''
};
}
using namespace OutRunVR::DinoSidecar;
struct Context {
 IDirect3DDevice9* d;TestOwner* body;TestOwner* dash;
 D3DMATRIX world,view,projection;DashboardTelemetry telemetry{50.f,3000.f,2,true};
 IsolatedEyeRaster raster{};
 unsigned calls=0,raw=0,faultAt=0,fault=0,admissionChecks=0;bool pbr=false;
 std::vector<unsigned> order;
 Context(IDirect3DDevice9* dev,TestOwner* b,TestOwner* ds,bool usePbr):d(dev),body(b),dash(ds),pbr(usePbr){
  for(unsigned i=0;i<4;++i)world.m[i][i]=view.m[i][i]=projection.m[i][i]=1.f;
  projection.m[2][3]=1.f;
  raster={this,[](void* x) noexcept {auto& c=*static_cast<Context*>(x);++c.admissionChecks;return c.d->allowRaster;},
   [](void* x) noexcept {auto& c=*static_cast<Context*>(x);return c.d->allowRestore;},
   [](void* x,UINT v,UINT n,void* mat,IsolatedEyeRaster::MaterialCheck check) noexcept -> HRESULT {
    auto& c=*static_cast<Context*>(x);auto& p=c.d->p;
    assert(v==3&&n==1&&check);
    ++c.calls;
    if(c.calls==c.faultAt){
     if(c.fault==1)p.sample[0][D3DSAMP_MINFILTER]=999;
     if(c.fault==2)p.raster[D3DRS_ZWRITEENABLE]=999;
     if(c.fault==3)p.tex[0]=nullptr;
     if(c.fault==4)p.vc[16]=999;
     if(c.fault==5)p.route[0][D3DTSS_RESULTARG]=999;
     if(c.fault==6)return E_FAIL;
     if(c.fault==7){OutRunVR::InternalWvp::NoteOriginalWrite();p.vc[256]=77;}
    }
    if(!check(mat))return E_FAIL;
    const unsigned id=p.vb->id;const bool glass=id==10||id==12;
    assert(p.raster[D3DRS_ZWRITEENABLE]==(glass?FALSE:TRUE));
    assert(p.raster[D3DRS_ALPHABLENDENABLE]==(glass?TRUE:FALSE));
    assert(p.raster[D3DRS_SRCBLEND]==D3DBLEND_SRCALPHA&&p.raster[D3DRS_DESTBLEND]==D3DBLEND_INVSRCALPHA);
    assert(p.freq[0]==1&&p.freq[1]==1&&p.tex[0]);
    if(c.pbr){assert(p.vs&&p.ps);assert((p.tex[1]!=nullptr)==!glass);}
    else assert(!p.vs&&!p.ps);
    if(id==106)assert(p.matrix[D3DTS_WORLD].m[0][1]!=0.f);
    c.order.push_back(id);++c.raw;return S_OK;
   }};
 }
 GpuDrawResult draw(TestOwner& o,IsolatedMeshPass phase,const IsolatedMeshInterleave* inter=nullptr){
  return o.DrawNativeScene(d,world,view,projection,telemetry,0,12,7,0,&raster,phase,inter);
 }
};
int main(){
 unsigned cases=0;
 for(bool pbr:{false,true})for(bool ordered:{false,true})for(unsigned eye=0;eye<2;++eye){
  IDirect3DDevice9 d;Resource stock{0,200};d.p.vb=d.p.ib=d.p.vs=d.p.ps=d.p.decl=&stock;
  d.p.tex={&stock,nullptr,&stock};d.p.freq={3,4};
  const auto before=d.p;TestOwner body(&d,pbr,false),dash(&d,pbr,true);Context c(&d,&body,&dash,pbr);
  c.view.m[3][0]=eye?0.06f:0.f;
  IsolatedMeshInterleave inter{&c,[](void* x,bool& dirty) noexcept{
   auto& c=*static_cast<Context*>(x);auto r=c.draw(*c.dash,IsolatedMeshPass::All);dirty=r.receipt.stateMayBeDirty;return r.isolatedEyeComplete;
  }};
  if(ordered){
   assert(c.draw(body,IsolatedMeshPass::OpaqueOnly).isolatedEyeComplete);
   assert(d.p.Same(before));
   assert(c.draw(dash,IsolatedMeshPass::All).isolatedEyeComplete);
   assert(d.p.Same(before));
   assert(c.draw(body,IsolatedMeshPass::GlassOnly).isolatedEyeComplete);
  }else assert(c.draw(body,IsolatedMeshPass::All,&inter).isolatedEyeComplete);
  assert(c.order==std::vector<unsigned>({6,8,106,12,10})&&d.p.Same(before));
  assert(d.blocks==(ordered?3u:2u)&&d.applies==d.blocks);
  assert(d.samplerWrites==(pbr?72u:24u)); // three setups, one per mesh phase
  assert(d.rasterWrites==81u); // exact 27 state writes per setup
  assert(d.textureWrites==(pbr?9u:3u)); // three distinct material phases, not five DIPs
  assert(!stock.refs&&!d.fvfDecl.refs);
  for(auto& res:body.resource)assert(!res.refs);
  for(auto& res:dash.resource)assert(!res.refs);
  ++cases;
 }
 for(bool pbr:{false,true})for(unsigned fault=1;fault<=6;++fault){
  if((fault==4&&!pbr)||(fault==5&&pbr))continue;
  for(unsigned at:{1u,3u,5u}){
   IDirect3DDevice9 d;Resource stock{0,200};d.p.decl=&stock;const auto before=d.p;
   TestOwner body(&d,pbr,false),dash(&d,pbr,true);Context c(&d,&body,&dash,pbr);
   c.fault=fault;c.faultAt=at;
   IsolatedMeshInterleave inter{&c,[](void* x,bool& dirty) noexcept{
    auto& c=*static_cast<Context*>(x);auto r=c.draw(*c.dash,IsolatedMeshPass::All);dirty=r.receipt.stateMayBeDirty;return r.isolatedEyeComplete;
   }};
   const auto result=c.draw(body,IsolatedMeshPass::All,&inter);
   assert(!result.isolatedEyeComplete&&!result.receipt.stateMayBeDirty&&c.raw==at-1&&d.p.Same(before));
   assert(!stock.refs&&!d.fvfDecl.refs);for(auto& res:body.resource)assert(!res.refs);for(auto& res:dash.resource)assert(!res.refs);
   ++cases;
  }
 }
 for(bool pbr:{false,true})for(unsigned fault=0;fault<4;++fault){
  IDirect3DDevice9 d;Resource stock{0,200};d.p.decl=&stock;const auto before=d.p;
  TestOwner body(&d,pbr,false),dash(&d,pbr,true);Context c(&d,&body,&dash,pbr);
  if(fault==0)d.failWrite=12;
  if(fault==1)d.noOpState=D3DRS_ZENABLE;
  if(fault==2)d.retireWrite=12;
  if(fault==3)d.failApply=1;
  const auto result=c.draw(body,IsolatedMeshPass::OpaqueOnly);
  assert(!result.isolatedEyeComplete);
  if(fault==2)assert(!d.live&&d.writes==12&&!d.applies&&result.receipt.stateMayBeDirty);
  else {assert(d.p.Same(before));assert(result.receipt.stateMayBeDirty==(fault==3));}
  assert(c.raw==(fault==3?2u:0u));assert(!stock.refs&&!d.fvfDecl.refs);
  for(auto& res:body.resource)assert(!res.refs);
  ++cases;
 }
 for(unsigned fault=0;fault<5;++fault){
  IDirect3DDevice9 d;Resource stock{0,200};d.p.decl=&stock;const auto before=d.p;
  TestOwner body(&d,true,false),dash(&d,true,true);Context c(&d,&body,&dash,true);
  body.CorruptMaterial(fault);
  auto result=c.draw(body,IsolatedMeshPass::OpaqueOnly);
  assert(!result.isolatedEyeComplete&&!result.receipt.stateMayBeDirty&&d.p.Same(before));
  assert(c.raw==((fault==1||fault==2)?0u:1u));
  assert(!stock.refs&&!d.fvfDecl.refs);for(auto& res:body.resource)assert(!res.refs);
  ++cases;
 }
 // The opaque-only pass must not query admission for excluded glass.
 for(bool pbr:{false,true}){
  unsigned checks=0;
  for(bool many:{false,true}){
   IDirect3DDevice9 d;TestOwner body(&d,pbr,false),dash(&d,pbr,true);Context c(&d,&body,&dash,pbr);
   if(many)body.AddSkippedGlass();
   assert(c.draw(body,IsolatedMeshPass::OpaqueOnly).isolatedEyeComplete&&c.raw==2);
   if(many)assert(c.admissionChecks==checks);else checks=c.admissionChecks;
   ++cases;
  }
  {IDirect3DDevice9 d;TestOwner body(&d,pbr,false),dash(&d,pbr,true);Context c(&d,&body,&dash,pbr);
   body.RemoveGlass();
   IsolatedMeshInterleave inter{&c,[](void* x,bool& dirty) noexcept{
    auto& c=*static_cast<Context*>(x);auto r=c.draw(*c.dash,IsolatedMeshPass::All);dirty=r.receipt.stateMayBeDirty;return r.isolatedEyeComplete;
   }};
   assert(c.draw(body,IsolatedMeshPass::All,&inter).isolatedEyeComplete);
   assert(c.order==std::vector<unsigned>({6,8,106})&&d.blocks==2&&d.rasterWrites==54&&d.samplerWrites==(pbr?48u:16u));
   ++cases;
  }
  {IDirect3DDevice9 d;TestOwner body(&d,pbr,false),dash(&d,pbr,true);Context c(&d,&body,&dash,pbr);
   body.OverflowPlan();assert(!c.draw(body,IsolatedMeshPass::All).isolatedEyeComplete&&!d.blocks&&!c.raw);++cases;}
  {IDirect3DDevice9 d;TestOwner body(&d,pbr,false),dash(&d,pbr,true);Context c(&d,&body,&dash,pbr);
   body.AdmitPrivate();d.failCreate=true;
   const auto result=c.draw(body,IsolatedMeshPass::OpaqueOnly);
   assert(!result.isolatedEyeComplete&&result.receipt.stateRestored&&!result.receipt.stateMayBeDirty);
   assert(!body.LegacyCooldown()&&body.PrivateCooldown()==120&&!c.raw);++cases;}
 }
 // Actual whole mesh state-block restore must never Apply a stale c64 snapshot.
 for(bool pbr:{false,true})for(unsigned fault=0;fault<4;++fault){
  IDirect3DDevice9 d;Resource stock{0,200};d.p.decl=&stock;
  TestOwner body(&d,pbr,false),dash(&d,pbr,true);Context c(&d,&body,&dash,pbr);
  if(fault<3){c.fault=7;c.faultAt=fault+1;}else d.writerApply=1;
  IsolatedMeshInterleave inter{&c,[](void* x,bool& dirty) noexcept{
   auto& c=*static_cast<Context*>(x);auto r=c.draw(*c.dash,IsolatedMeshPass::All);dirty=r.receipt.stateMayBeDirty;return r.isolatedEyeComplete;
  }};
  const auto result=c.draw(body,IsolatedMeshPass::All,&inter);
  assert(!result.isolatedEyeComplete&&result.receipt.stateMayBeDirty&&d.p.vc[256]==77);
  assert(d.applies==unsigned(fault==3)&&c.raw==(fault<3?fault:3));
  assert(!stock.refs&&!d.fvfDecl.refs);
  for(auto& res:body.resource)assert(!res.refs);
  for(auto& res:dash.resource)assert(!res.refs);
  ++cases;
 }
 std::cout<<"EXTERNAL_ACTUAL_WHOLE_MESH_DRAW_PASS "<<cases<<"\n";
}
''')
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-pedantic",
        "-I",str(root/"src/vr/game"),str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)