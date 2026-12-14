#!/usr/bin/env python3
"""Actual R7 standalone auxiliary creation/fill/copy owner, with D3D9 mocks."""
from pathlib import Path
import subprocess,tempfile,re
s=Path("src/vr/d3d9/stereo_renderer_r7.inc").read_text()
a=s.index("constexpr GUID R7AuxiliaryCreationGuid")
b=s.index("// UpdateSurface can upload",a)
seal=s[s.index("void R7InvalidateSealedContent()"):s.index("void RevokeDepthClearReplayBeforeLeftDraw(")]
sem=Path("src/vr/game/render_semantics.hpp").read_text()
cmd=sem[sem.index("    struct PhysicalDrawCommand final"):sem.index("    // An ambiguous screen draw")]
native_header=Path("src/vr/game/external_car_native_stock_replay.hpp").read_text()
transaction=Path("src/vr/game/external_car_isolated_transaction.hpp").read_text()
native_types="\n".join((transaction.replace('#pragma once',''),native_header.replace('#pragma once','').replace('#include "external_car_isolated_transaction.hpp"',''),""))
semantic=r'''namespace OutRunVR::GameSemantic {
 enum class RenderScope : std::uint8_t { None,SceneEffect,SkyGlow,WorldParticle,WorldBillboard,ProjectedWorldMarker2D,ProjectedScreenEffect2D,ReflectionCube,ScreenOverlay2D,ScreenHud,WorldSky };
 enum class ProducerToken : std::uint8_t { None,CarBaseShadow,OutRunHudText,RankMarkerSprani,LensFlareCentre };
 constexpr bool CanReprojectFiniteResultHudPlane(RenderScope,ProducerToken){return false;}
 // The actual production command predicates are appended here.
}
'''+ "namespace OutRunVR::GameSemantic {\n"+cmd+r'''
 PhysicalDrawCommand currentCommand{};
 PhysicalDrawCommand CapturePhysicalDrawCommand(){return currentCommand;}
}
namespace OutRunVR::QuestCockpitV2 {
 bool passenger=false;bool ExactPassengerRenderActive(){return passenger;}
}
'''
main_replay=s[s.index("        bool R7NativeStockOnlyDraw()"):s.index("        // Raw R29/R30 owners")]
raw_replay=s[s.index("        struct R7NativeMainClearReceipt"):s.index("\t\tbool RestoreRightPassState(")]
rt_hook=s[s.index("        HRESULT __stdcall SetRenderTargetDest("):s.index("\t\tHRESULT __stdcall QueryIssueDest(")]
explicit_hooks=s[s.index("        HRESULT __stdcall CandidateReadbackDest("):s.index("        void ReleaseStereoResources()\n",s.index("        HRESULT __stdcall CandidateReadbackDest("))]
unmirrored=s[s.index("        template<class Call>\n        HRESULT R7ExecuteUnmirroredGameRaster("):s.index("\t\tbool ViewportCoversStereoBackbuffer(")]
# The normal Draw/Clear functions are large; assert that both actual entry
# points retire the pending graph before candidate capture, not afterwards.
normal_draw=s[s.index("HRESULT ExecuteStereoDraw("):s.index("if(StereoWanted()&&!TargetIsBackBuffer())",s.index("HRESULT ExecuteStereoDraw("))]
normal_clear=s[s.index("HRESULT __stdcall ClearDest("):s.index("const auto admissionGeneration=",s.index("HRESULT __stdcall ClearDest("))]
assert "if(R7RetirePendingRawSceneDepth(device))return drawCall();" in normal_draw
assert "if(candidateVb&&R7TryNormalIndependentDepthDraw(device,drawCall,nativeDepthResult))return nativeDepthResult;" in normal_draw
assert "if(R7RetirePendingRawSceneDepth(device))" in normal_clear
assert "if(R7TryNormalFirstIndependentRaster(device,auxClear,sceneClear,false,flags,count==0&&!rects,color,z,stencil))" in s
native_semantics=s[s.index("        bool R7NativeNonBodyCommand("):s.index("        bool R7CandidateOffscreenRasterAdmission(")]
# Exercise the real admission predicate alongside the deliberately narrower
# fixture's existing admission stub. The rest of the fixture stays unchanged.
actual_admission=s[s.index("        bool R7CandidateOffscreenRasterAdmission("):s.index("        bool R7CandidateDisjointOffscreenRaster(",s.index("        bool R7CandidateOffscreenRasterAdmission("))].replace("R7CandidateOffscreenRasterAdmission(","ActualOffscreenAdmission(")
admission_support=r'''
bool R7CandidateResetInFlight=false,R7VehicleStageInFlight=false;
OutRunVR::DinoSidecar::IsolatedVehicleKey R7StagedVehicle{},R7NativeCompletedVehicle{};
bool TargetIsBackBuffer(){return TrackedRenderTarget==BackBuffer;}
bool R7RetainedMainDepthPair() noexcept;
'''
actual_seed=s[s.index("enum class R7CandidateSeedResult"):s.index("// A successful seed is ONLY")]
actual_eye=s[s.index("bool R7RetainedMainDepthPair()"):s.index("// Narrow shared-source owner:")]
# The mixed MRT/INTZ path now runs the actual main-eye transaction. The
# older narrow sampler unit cases still use the intentionally small stub.
# Keep the actual retained main-depth resume helper for the real Z hook.
actual_eye=actual_eye.replace("R7ReplayInactiveEye(","ActualReplayInactiveEye(")
main_stub=r'''
bool useActualMainSeed=false;
std::pair<std::uint64_t,std::uint64_t> R7EyeStateFrame() noexcept{return {PresentEpoch,R7CandidateBoundarySerial};}
IDirect3DSurface9* R7EffectiveRightEyeDepth() noexcept{return TrackedDepthStencil?RightEyeDepth:nullptr;}
'''+actual_seed+actual_eye+r'''
template<class Draw>
R7CandidateSeedResult R7ReplayInactiveEye(IDirect3DDevice9* d,unsigned eye,IDirect3DSurface9* color,IDirect3DSurface9* depth,Draw& draw,bool stockOnly,bool depthless=false){
 if(useActualMainSeed)return ActualReplayInactiveEye(d,eye,color,depth,draw,stockOnly,depthless);
 if(ExternalAtomicReplayEpoch!=PresentEpoch||eye>=2)return R7CandidateSeedResult::Unavailable;
 if(stockOnly)return R7CandidateSeedResult::Seeded;
 auto* savedRt=d->rt[0];auto* savedZ=d->depth;
 IDirect3DSurface9* savedMrt[3]{d->rt[1],d->rt[2],d->rt[3]};
 const auto savedVp=d->vp;const auto savedClip=d->clip;
 d->rt[0]=ExternalAtomicCandidates.eyes[eye].color;
 d->depth=depth?ExternalAtomicCandidates.eyes[eye].depth:nullptr;
 d->rt[1]=d->rt[2]=d->rt[3]=nullptr;
 const auto hr=draw();
 d->rt[0]=savedRt;d->depth=savedZ;
 for(unsigned i=0;i<3;++i)d->rt[i+1]=savedMrt[i];
 d->vp=savedVp;d->clip=savedClip;
 return SUCCEEDED(hr)?R7CandidateSeedResult::Seeded:R7CandidateSeedResult::Unavailable;
}
'''
# Extract the production mesh member, owner-local fields and shader setters.
# The same device below owns mesh state and auxiliary targets.
gpu=Path("src/vr/game/dino_external_d3d9.hpp").read_text()
shader=Path("src/vr/game/dino_external_pbr_shader.hpp").read_text()
mesh_draw=gpu[gpu.index("    bool CollectIsolatedGlass("):gpu.index("\n};\ninline GpuOwner& GlobalGpu()")]
mesh_type=gpu[gpu.index("    struct GpuMesh {"):gpu.index("    Model cpu_{};")]
mesh_dashboard=gpu[gpu.index("    const DashboardBinding* DashboardFor("):gpu.index("\npublic:\n    explicit GpuOwner")]
pbr=shader[shader.index("    template<class Current>\n    HRESULT SetWorldGuarded("):shader.rindex("\n};")]
known={"D3DRS_ZENABLE","D3DRS_STENCILENABLE","D3DRS_COLORWRITEENABLE","D3DRS_COLORWRITEENABLE1","D3DRS_COLORWRITEENABLE2","D3DRS_COLORWRITEENABLE3","D3DPT_TRIANGLELIST",
       "D3DCOLORWRITEENABLE_RED","D3DCOLORWRITEENABLE_GREEN","D3DCOLORWRITEENABLE_BLUE","D3DCOLORWRITEENABLE_ALPHA"}
names=sorted(set(re.findall(r"\bD3D(?:RS_|TS_|ZB_|CMP_|BLENDOP_|BLEND_|COLORWRITEENABLE_|VBF_|FILL_|CULL_|SAMP_|TADDRESS_|TEXF_|TSS_|TA_|TOP_|TTFF_|FVF_|SBT_|PT_)\w+",mesh_draw+pbr))-known)
mesh_enums="enum : unsigned { "+",".join(f"{name}={i+200}" for i,name in enumerate(names))+" };\n"
stub=r'''
#define __stdcall
#include <cassert>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <iostream>
using HRESULT=int;using UINT=unsigned;using DWORD=unsigned;using BOOL=int;using INT=int;
using HANDLE=void*;using D3DFORMAT=unsigned;using D3DMULTISAMPLE_TYPE=unsigned;using LONG=int;
using D3DCOMPOSERECTSOP=unsigned;using D3DCOLOR=unsigned;using D3DTEXTUREFILTERTYPE=unsigned;
constexpr BOOL FALSE=0,TRUE=1;
using D3DPOOL=unsigned;constexpr DWORD D3DUSAGE_RENDERTARGET=1,D3DPOOL_DEFAULT=0,D3DMULTISAMPLE_NONE=0;
constexpr HRESULT S_OK=0,E_FAIL=-1,D3DERR_NOTFOUND=-2;
bool FAILED(HRESULT hr){return hr<0;}bool SUCCEEDED(HRESULT hr){return hr>=0;}
struct GUID{unsigned a;unsigned short b,c;unsigned char d[8];};
constexpr GUID IID_IDirect3DDevice9{1,0,0,{}},IID_IDirect3DTexture9{2,0,0,{}};
struct RECT{int left=0,top=0,right=800,bottom=600;};
struct D3DRECT{};struct D3DRECTPATCH_INFO{};struct D3DTRIPATCH_INFO{};
struct D3DSURFACE_DESC{UINT Width=800,Height=600;DWORD Usage=1;D3DPOOL Pool=0;D3DMULTISAMPLE_TYPE MultiSampleType=0;D3DFORMAT Format=1;DWORD MultiSampleQuality=0;};
struct D3DVIEWPORT9{UINT X=0,Y=0,Width=800,Height=600;float MinZ=0,MaxZ=1;};
constexpr DWORD D3DRS_ZENABLE=7,D3DRS_STENCILENABLE=52,D3DRS_COLORWRITEENABLE=168,D3DZB_FALSE=0;
constexpr DWORD D3DRS_COLORWRITEENABLE1=190,D3DRS_COLORWRITEENABLE2=191,D3DRS_COLORWRITEENABLE3=192;
constexpr DWORD D3DCLEAR_TARGET=1,D3DCLEAR_ZBUFFER=2,D3DCLEAR_STENCIL=4,D3DUSAGE_DEPTHSTENCIL=2,D3DDMAPSAMPLER=256,D3DRTYPE_TEXTURE=3,D3DRTYPE_CUBETEXTURE=4,D3DRTYPE_VOLUMETEXTURE=5;
constexpr D3DFORMAT D3DFMT_D16=80,D3DFMT_D32=71,D3DFMT_D24X8=77,D3DFMT_D24S8=75,D3DFMT_D24X4S4=79,D3DFMT_D15S1=73,D3DFMT_D24FS8=83;
bool FormatHasStencil(D3DFORMAT f){return f==D3DFMT_D24S8||f==D3DFMT_D24X4S4||f==D3DFMT_D15S1||f==D3DFMT_D24FS8;}
struct IDirect3DVertexBuffer9{unsigned refs=0,kind=0,owner=0;void Release();};
struct IDirect3DIndexBuffer9{unsigned refs=0;void Release();};
struct IDirect3DVertexShader9{unsigned refs=0;void Release(){assert(refs);--refs;}};
struct IDirect3DPixelShader9{unsigned refs=0;void Release(){assert(refs);--refs;}};
struct IDirect3DVertexDeclaration9{unsigned refs=0;void Release(){assert(refs);--refs;}};
IDirect3DVertexBuffer9 vb;IDirect3DIndexBuffer9 ib;
struct IDirect3DSurface9{
 std::uint64_t id=0,textureId=0,depthTextureId=0;unsigned refs=0;bool tagFail=false;unsigned pixels=0,edge=0;D3DSURFACE_DESC desc{};bool textureParent=false,containerFail=false;
 void (*onAdd)()=nullptr;
 void AddRef(){++refs;if(onAdd){auto cb=onAdd;onAdd=nullptr;cb();}}void Release();
 HRESULT GetContainer(const GUID&,void**);
 void (*onDesc)()=nullptr;
 HRESULT GetDesc(D3DSURFACE_DESC* d){*d=desc;if(onDesc)onDesc();return S_OK;}
 HRESULT SetPrivateData(const GUID& guid,const void* p,DWORD n,DWORD){assert(n==8);if(tagFail)return E_FAIL;auto& value=guid.a==0xb7e28f62?textureId:guid.a==0x8f26c185?depthTextureId:id;std::memcpy(&value,p,8);return S_OK;}
 HRESULT GetPrivateData(const GUID& guid,void* p,DWORD* n){auto value=guid.a==0xb7e28f62?textureId:guid.a==0x8f26c185?depthTextureId:id;if(!value)return E_FAIL;std::memcpy(p,&value,8);*n=8;return S_OK;}
};
IDirect3DSurface9 left,right,ld,rd,cl,cr,czl,czr,aux,unknown,third,fourth,fifth,sixth,depthOnlyRt,privateCopies[8],auxZ,auxZ2,firstSharedZ,privateZ[8];
bool depthTagged=false;bool R7ReadDepthRetention(IDirect3DSurface9* p,std::uint64_t& tag) noexcept{tag=0;return depthTagged&&(p==&auxZ||p==&auxZ2||p==&firstSharedZ);}
struct IDirect3DBaseTexture9{unsigned refs=0;DWORD type=D3DRTYPE_TEXTURE;DWORD GetType(){return type;}void AddRef(){++refs;}void Release();};
struct D3DVOLUME_DESC{DWORD Usage=0;};
struct IDirect3DDevice9;
struct IDirect3DTexture9:IDirect3DBaseTexture9{
 UINT count=1;bool getFail=false,descFail=false,wrongDevice=false;DWORD usage=0;IDirect3DSurface9* level=&aux;
 HRESULT GetDevice(IDirect3DDevice9** out);
 HRESULT GetLevelDesc(UINT,D3DSURFACE_DESC* d){d->Usage=usage;return descFail?E_FAIL:S_OK;}
 UINT GetLevelCount(){return count;}
 HRESULT GetSurfaceLevel(UINT i,IDirect3DSurface9** p){assert(i==0);*p=level;++level->refs;return getFail?E_FAIL:S_OK;}
} texture,material,secondTexture,thirdTexture,fourthTexture,fifthTexture,sixthTexture,privateTextures[8],depthTexture,depthTexture2,privateDepthTextures[8];
struct IDirect3DCubeTexture9:IDirect3DBaseTexture9{DWORD usage=0;HRESULT GetLevelDesc(UINT,D3DSURFACE_DESC* d){d->Usage=usage;return S_OK;}} cube;
struct IDirect3DVolumeTexture9:IDirect3DBaseTexture9{DWORD usage=0;HRESULT GetLevelDesc(UINT,D3DVOLUME_DESC* d){d->Usage=usage;return S_OK;}} volume;
struct D3DDEVICE_CREATION_PARAMETERS{UINT AdapterOrdinal=0,DeviceType=1;};
struct D3DDISPLAYMODE{D3DFORMAT Format=1;};
struct IDirect3D9{
 unsigned refs=0,checks=0;bool unsupported=false;
 HRESULT GetAdapterDisplayMode(UINT,D3DDISPLAYMODE* mode){*mode={};return S_OK;}
 HRESULT CheckDeviceFormat(UINT,UINT,D3DFORMAT,DWORD usage,DWORD type,D3DFORMAT format){
  ++checks;assert(usage==D3DUSAGE_DEPTHSTENCIL&&type==D3DRTYPE_TEXTURE&&format==0x5a544e49u);
  return unsupported?E_FAIL:S_OK;
 }
} api;
''' + mesh_enums + r'''
using D3DRENDERSTATETYPE=unsigned;using D3DTRANSFORMSTATETYPE=unsigned;
using D3DSAMPLERSTATETYPE=unsigned;using D3DTEXTURESTAGESTATETYPE=unsigned;
constexpr DWORD D3DCOLORWRITEENABLE_RED=1,D3DCOLORWRITEENABLE_GREEN=2,D3DCOLORWRITEENABLE_BLUE=4,D3DCOLORWRITEENABLE_ALPHA=8;
struct D3DMATRIX {float m[4][4]{};};
#define _34 m[2][3]
struct MeshPhysical {
 IDirect3DVertexShader9* vs=nullptr;IDirect3DPixelShader9* ps=nullptr;IDirect3DVertexDeclaration9* decl=nullptr;
 DWORD fvf=0;std::array<UINT,2> freq{1,1};std::array<DWORD,512> raster{};
 std::array<D3DMATRIX,512> matrix{};std::array<std::array<DWORD,512>,3> sample{},route{};
 std::array<float,272> vc{};std::array<float,8> pc{};
 bool Same(const MeshPhysical& b)const{
  return vs==b.vs&&ps==b.ps&&decl==b.decl&&fvf==b.fvf&&freq==b.freq&&raster==b.raster&&
   sample==b.sample&&route==b.route&&vc==b.vc&&pc==b.pc&&!std::memcmp(matrix.data(),b.matrix.data(),sizeof(matrix));
 }
};
struct MeshSnapshot {
 MeshPhysical p{};std::array<IDirect3DBaseTexture9*,21> textures{};
 IDirect3DVertexBuffer9* vb=nullptr;IDirect3DIndexBuffer9* ib=nullptr;
 UINT offset=0,stride=0;DWORD z=0,stencil=0,colorMask=0;
 bool Same(const MeshSnapshot& b)const{return p.Same(b.p)&&textures==b.textures&&vb==b.vb&&ib==b.ib&&
  offset==b.offset&&stride==b.stride&&z==b.z&&stencil==b.stencil&&colorMask==b.colorMask;}
};
struct IDirect3DStateBlock9;
bool AuxRenderTargetActive[3]{};
struct IDirect3DDevice9{
 MeshPhysical mesh{};IDirect3DVertexDeclaration9 fvfDecl{};
 unsigned meshBlocks=0,meshApplies=0,failMeshApply=0;
 unsigned writerCapture=0,writerApply=0,writerRelease=0,silentApply=0,silentRelease=0;
 void NativeWvp(){OutRunVR::InternalWvp::NoteOriginalWrite();mesh.vc[256]=77.f;}
 template<class T>HRESULT getMeshRef(T* value,T** out){*out=value;if(value)++value->refs;return S_OK;}
 HRESULT GetStreamSourceFreq(UINT slot,UINT* value){*value=mesh.freq[slot];return S_OK;}
 HRESULT SetStreamSourceFreq(UINT slot,UINT value){mesh.freq[slot]=value;return S_OK;}
 HRESULT GetVertexShader(IDirect3DVertexShader9** out){return getMeshRef(mesh.vs,out);}
 HRESULT GetPixelShader(IDirect3DPixelShader9** out){return getMeshRef(mesh.ps,out);}
 HRESULT GetVertexDeclaration(IDirect3DVertexDeclaration9** out){return getMeshRef(mesh.decl,out);}
 HRESULT GetFVF(DWORD* out){*out=mesh.fvf;return S_OK;}
 HRESULT SetVertexShader(IDirect3DVertexShader9* value){mesh.vs=value;return S_OK;}
 HRESULT SetPixelShader(IDirect3DPixelShader9* value){mesh.ps=value;return S_OK;}
 HRESULT SetVertexDeclaration(IDirect3DVertexDeclaration9* value){mesh.decl=value;mesh.fvf=0;return S_OK;}
 HRESULT SetFVF(DWORD value){mesh.fvf=value;mesh.decl=&fvfDecl;return S_OK;}
 HRESULT GetTransform(UINT key,D3DMATRIX* out){*out=mesh.matrix[key];return S_OK;}
 HRESULT SetTransform(UINT key,const D3DMATRIX* value){mesh.matrix[key]=*value;return S_OK;}
 HRESULT GetSamplerState(UINT slot,UINT key,DWORD* out){*out=mesh.sample[slot][key];return S_OK;}
 HRESULT SetSamplerState(UINT slot,UINT key,DWORD value){mesh.sample[slot][key]=value;return S_OK;}
 HRESULT GetTextureStageState(UINT slot,UINT key,DWORD* out){*out=mesh.route[slot][key];return S_OK;}
 HRESULT SetTextureStageState(UINT slot,UINT key,DWORD value){mesh.route[slot][key]=value;return S_OK;}
 HRESULT GetVertexShaderConstantF(UINT i,float* out,UINT n){assert((i+n<=15)||(i==64&&n==4));std::memcpy(out,mesh.vc.data()+4*i,16*n);return S_OK;}
 HRESULT GetPixelShaderConstantF(UINT i,float* out,UINT n){assert(i+n<=2);std::memcpy(out,mesh.pc.data()+4*i,16*n);return S_OK;}
 HRESULT SetVertexShaderConstantF(UINT i,const float* src,UINT n){assert(i+n<=15);std::memcpy(mesh.vc.data()+4*i,src,16*n);return S_OK;}
 HRESULT SetPixelShaderConstantF(UINT i,const float* src,UINT n){assert(i+n<=2);std::memcpy(mesh.pc.data()+4*i,src,16*n);return S_OK;}
 HRESULT CreateStateBlock(UINT,IDirect3DStateBlock9** out);
 HRESULT DrawIndexedPrimitive(UINT,UINT,UINT,UINT,UINT,UINT){assert(false);return E_FAIL;}
 MeshSnapshot CaptureMesh()const{
  MeshSnapshot snap{};snap.p=mesh;std::copy(std::begin(samples),std::end(samples),snap.textures.begin());
  snap.vb=stream;snap.ib=indices;snap.offset=offset;snap.stride=stride;snap.z=z;snap.stencil=stencil;snap.colorMask=colorMask;return snap;
 }
 void ApplyMesh(const MeshSnapshot& snap){
  mesh=snap.p;std::copy(snap.textures.begin(),snap.textures.end(),std::begin(samples));
  stream=snap.vb;indices=snap.ib;offset=snap.offset;stride=snap.stride;z=snap.z;stencil=snap.stencil;colorMask=snap.colorMask;
 }
 HRESULT GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS* cp){*cp={};return S_OK;}
 HRESULT GetDirect3D(IDirect3D9** out){*out=&api;++api.refs;return S_OK;}
 IDirect3DSurface9* rt[4]{&left,nullptr,nullptr,nullptr};
 IDirect3DSurface9* depth=nullptr;DWORD z=0,stencil=0,colorMask=15;bool depthFail=false,colorMaskFail=false,colorMaskSetFail=false;
 HRESULT GetDepthStencilSurface(IDirect3DSurface9** p){*p=depth;if(depth)++depth->refs;return depthFail?E_FAIL:depth?S_OK:D3DERR_NOTFOUND;}
 HRESULT GetRenderState(DWORD state,DWORD* p){*p=state==D3DRS_ZENABLE?z:state==D3DRS_COLORWRITEENABLE?colorMask:state==D3DRS_STENCILENABLE?stencil:mesh.raster[state];return state==D3DRS_COLORWRITEENABLE&&colorMaskFail?E_FAIL:S_OK;}
 unsigned sets=0,failSet=0,skipSet=0;void (*onSet)()=nullptr;
 HRESULT SetTexture(DWORD slot,IDirect3DBaseTexture9* p){const unsigned i=slot<16?slot:slot-D3DDMAPSAMPLER+16;
  ++sets;if(sets!=skipSet)samples[i]=p;if(onSet)onSet();return sets==failSet?E_FAIL:S_OK;}
 D3DVIEWPORT9 vp{};RECT clip{};unsigned refs=0;
 IDirect3DBaseTexture9* samples[21]{};int failSlot=-1;void (*onSample)()=nullptr;
 HRESULT GetTexture(DWORD slot,IDirect3DBaseTexture9** out){
  const unsigned i=slot<16?slot:slot-D3DDMAPSAMPLER+16;assert(i<21);
  *out=samples[i];if(*out)++(*out)->refs;
  if(onSample)onSample();
  return int(i)==failSlot?E_FAIL:S_OK;
 }
 IDirect3DVertexBuffer9* stream=&vb;IDirect3DIndexBuffer9* indices=&ib;UINT offset=16,stride=32;
 bool failStreamGet=false,failIndexGet=false,failStreamSet=false,failIndexSet=false,skipStreamSet=false,skipIndexSet=false;
 HRESULT SetRenderState(DWORD state,DWORD value){
  if(state==D3DRS_COLORWRITEENABLE){if(colorMaskSetFail)return E_FAIL;colorMask=value;}
  else if(state==D3DRS_ZENABLE)z=value;
  else if(state==D3DRS_STENCILENABLE)stencil=value;
  else mesh.raster[state]=value;
  return S_OK;
 }
 void (*onStreamGet)()=nullptr;void (*onIndexGet)()=nullptr;
 HRESULT GetStreamSource(UINT,IDirect3DVertexBuffer9** out,UINT* o,UINT* s){*out=stream;if(*out)++(*out)->refs;*o=offset;*s=stride;if(onStreamGet)onStreamGet();return failStreamGet?E_FAIL:S_OK;}
 HRESULT GetIndices(IDirect3DIndexBuffer9** out){*out=indices;if(*out)++(*out)->refs;if(onIndexGet)onIndexGet();return failIndexGet?E_FAIL:S_OK;}
 unsigned streamSets=0,indexSets=0;void (*onStreamSet)()=nullptr;void (*onIndexSet)()=nullptr;
 HRESULT SetStreamSource(UINT,IDirect3DVertexBuffer9* v,UINT o,UINT s){++streamSets;if(!skipStreamSet){stream=v;offset=o;stride=s;}if(onStreamSet)onStreamSet();return failStreamSet?E_FAIL:S_OK;}
 HRESULT SetIndices(IDirect3DIndexBuffer9* i){++indexSets;if(!skipIndexSet)indices=i;if(onIndexSet)onIndexSet();return failIndexSet?E_FAIL:S_OK;}
 unsigned binds=0,failBind=0,skipBind=0;unsigned viewportSets=0,failViewport=0;
 void (*onAttachmentBind)(unsigned,IDirect3DSurface9*)=nullptr;
 void (*onViewport)()=nullptr;
 void (*onScissorRead)()=nullptr;
 unsigned depthCreates=0,depthCreateOffset=0,depthBinds=0,failDepthBind=0;bool failDepthCreate=false,aliasDepth=false,badDepthDesc=false;
 HRESULT CreateDepthStencilSurface(UINT w,UINT h,D3DFORMAT f,D3DMULTISAMPLE_TYPE m,DWORD q,BOOL discard,IDirect3DSurface9** out,HANDLE*){assert(!discard);if(failDepthCreate)return E_FAIL;assert(depthCreates+depthCreateOffset<8);auto* p=aliasDepth?depth:&privateZ[depthCreates+depthCreateOffset];++depthCreates;p->desc={w,h,D3DUSAGE_DEPTHSTENCIL,D3DPOOL_DEFAULT,m,f,q};if(badDepthDesc)++p->desc.Width;p->AddRef();*out=p;return S_OK;}
 HRESULT SetViewport(const D3DVIEWPORT9* v){++viewportSets;vp=*v;if(onViewport)onViewport();return viewportSets==failViewport?E_FAIL:S_OK;}
 HRESULT SetScissorRect(const RECT* r){clip=*r;return S_OK;}
 HRESULT GetViewport(D3DVIEWPORT9* v){*v=vp;return S_OK;}
 HRESULT GetScissorRect(RECT* r){*r=clip;if(onScissorRead)onScissorRead();return S_OK;}
 HRESULT StretchRect(IDirect3DSurface9*,const RECT*,IDirect3DSurface9*,const RECT*,D3DTEXTUREFILTERTYPE);
 unsigned rtGets=0;
 HRESULT GetRenderTarget(UINT slot,IDirect3DSurface9** out){++rtGets;*out=rt[slot];if(*out){++(*out)->refs;return S_OK;}return D3DERR_NOTFOUND;}
} game,other;
struct IDirect3DStateBlock9{
 IDirect3DDevice9* device;MeshSnapshot saved{};unsigned blockId=0;
 HRESULT Capture(){saved=device->CaptureMesh();if(blockId==device->writerCapture)device->NativeWvp();return S_OK;}
 HRESULT Apply(){
  device->ApplyMesh(saved);
  ++device->meshApplies;
  if(device->meshApplies==device->writerApply)device->NativeWvp();
  if(device->meshApplies==device->silentApply)device->mesh.vc[256]=99.f;
  if(device->meshApplies==device->failMeshApply){device->mesh.raster[D3DRS_ZWRITEENABLE]^=1;return E_FAIL;}
  return S_OK;
 }
 void Release(){if(blockId==device->writerRelease)device->NativeWvp();if(blockId==device->silentRelease)device->mesh.vc[256]=99.f;delete this;}
};
HRESULT IDirect3DDevice9::CreateStateBlock(UINT,IDirect3DStateBlock9** out){++meshBlocks;*out=new IDirect3DStateBlock9{this,{},meshBlocks};return S_OK;}
using IDirect3DDevice9Ex=IDirect3DDevice9;
HRESULT IDirect3DTexture9::GetDevice(IDirect3DDevice9** out){*out=wrongDevice?&other:&game;++(*out)->refs;return S_OK;}
HRESULT IDirect3DSurface9::GetContainer(const GUID& g,void** out){
 *out=nullptr;
 if(containerFail)return E_FAIL;
 if(textureParent&&g.a==IID_IDirect3DTexture9.a){
  auto* parent=this==&unknown?&secondTexture:this==&third?&thirdTexture:this==&fourth?&fourthTexture:this==&fifth?&fifthTexture:this==&sixth?&sixthTexture:&texture;
  if(this==&auxZ)parent=&depthTexture;
  if(this==&auxZ2)parent=&depthTexture2;
  for(unsigned n=0;n<8;++n){if(this==&privateCopies[n])parent=&privateTextures[n];if(this==&privateZ[n])parent=&privateDepthTextures[n];}
  *out=parent;++parent->refs;return S_OK;}
 if(!textureParent&&g.a==IID_IDirect3DDevice9.a){*out=&game;++game.refs;return S_OK;}
 return E_FAIL;
}
template<class T>void ReleaseCom(T*& p){if(p){assert(p->refs);--p->refs;p=nullptr;}}
void (*onSurfaceRelease)(IDirect3DSurface9*)=nullptr;
void (*onTextureFinalRelease)(IDirect3DBaseTexture9*)=nullptr;
void (*onTypedDepthRelease)(IDirect3DTexture9*)=nullptr;
void ReleaseCom(IDirect3DTexture9*& p){
 if(p){auto* saved=p;assert(p->refs);--p->refs;p=nullptr;
  if(onTypedDepthRelease)onTypedDepthRelease(saved);}
}
void ReleaseCom(IDirect3DBaseTexture9*& p){
 if(p){auto* saved=p;assert(p->refs);--p->refs;p=nullptr;
  if(!saved->refs&&onTextureFinalRelease)onTextureFinalRelease(saved);}
}
void (*onVbFinalRelease)()=nullptr;void (*onIbFinalRelease)()=nullptr;
void ReleaseCom(IDirect3DVertexBuffer9*& p){
 if(p){auto* saved=p;assert(p->refs);--p->refs;p=nullptr;if(!saved->refs&&onVbFinalRelease)onVbFinalRelease();}
}
void ReleaseCom(IDirect3DIndexBuffer9*& p){
 if(p){auto* saved=p;assert(p->refs);--p->refs;p=nullptr;if(!saved->refs&&onIbFinalRelease)onIbFinalRelease();}
}
void ReleaseCom(IDirect3DSurface9*& p){
 if(p){auto* saved=p;assert(p->refs);--p->refs;p=nullptr;if(onSurfaceRelease)onSurfaceRelease(saved);}
}
void IDirect3DSurface9::Release(){auto* p=this;ReleaseCom(p);}
void IDirect3DBaseTexture9::Release(){auto* p=this;ReleaseCom(p);}
void IDirect3DVertexBuffer9::Release(){auto* p=this;ReleaseCom(p);}
void IDirect3DIndexBuffer9::Release(){auto* p=this;ReleaseCom(p);}
auto* BackBuffer=&left;auto* RightEyeSurface=&right;auto* TrackedDepthStencil=&ld;auto* RightEyeDepth=&rd;
IDirect3DSurface9* TrackedRenderTarget=&left;
void R7ForgetSharedSurface(IDirect3DDevice9*,IDirect3DSurface9*) noexcept;
extern bool InternalStereoPass;
bool R7CandidateDisjointOffscreenRaster(IDirect3DDevice9* d,bool ownedTransfer=false) noexcept{ (void)ownedTransfer;
 if(InternalStereoPass||d!=&game||(d->rt[0]!=&aux&&d->rt[0]!=&unknown))return false;
 R7ForgetSharedSurface(d,d->rt[0]);for(unsigned i=1;i<4;++i)if(d->rt[i])R7ForgetSharedSurface(d,d->rt[i]);return true;
}
struct R7AtomicCandidatePair{struct Eye{IDirect3DSurface9* color;IDirect3DSurface9* depth;};
 D3DSURFACE_DESC colorDesc{};
 Eye provenLiveLeases[2]{{&left,&ld},{&right,&rd}};
 Eye eyes[2]{{&cl,&czl},{&cr,&czr}};
 IDirect3DSurface9* provenLiveColor[2]{&left,&right},*provenLiveDepth[2]{&ld,&rd};
 struct SceneCopy{IDirect3DSurface9* stock=nullptr,*mirror=nullptr;std::uint64_t id=0,epoch=0,boundary=0,serial=0;IDirect3DTexture9* stockTexture=nullptr,*mirrorTexture=nullptr;IDirect3DSurface9* stockDepth=nullptr,*mirrorDepth=nullptr;std::uint64_t depthSerial=0;IDirect3DTexture9* stockDepthTexture=nullptr,*mirrorDepthTexture=nullptr;std::uint64_t depthTextureId=0,depthTextureEpoch=0;bool colorValid=true;} sceneCopies[8]{};
 struct SharedSample{std::uint64_t id=0,epoch=0,boundary=0;IDirect3DSurface9* surface=nullptr;std::uint64_t generation=0,revision=0;IDirect3DTexture9* parent=nullptr;D3DSURFACE_DESC descriptor{};} sharedSamples[8]{};
 void ClearSharedSamples(){for(auto& e:sharedSamples)e={};}bool sceneTransferInFlight=false;
 IDirect3DDevice9* device=&game;std::uint64_t generation=1;UINT simultaneousTargets=4;DWORD sceneSamplerMask=0x1fffff;
} ExternalAtomicCandidates;
std::atomic<bool> StereoBaseCallbacksArmed{true};
std::uint64_t PresentEpoch=9,ExternalAtomicReplayEpoch=9,R7CandidateBoundarySerial=0,FrameStereoPoseSequence=7;
std::uint64_t R7SubmittedRasterEpoch=0,R7SubmittedRasterSerial=0,R7AuxiliaryContentSerial=0;
bool R7AuxiliaryCreationCovered=true,R7AuxiliaryTextureCovered=true,R7CandidateReadbackCovered=true,InternalStereoPass=false;
bool FrameStereoIncomplete=false,FrameRightDrawFailed=false;
bool RightDepthSynchronized=true,RightStencilSynchronized=true;
bool IsGameDevice(IDirect3DDevice9* d){return d==&game;}
struct Stamp{unsigned invalidations=0;void Invalidate(){++invalidations;} void OnPotentialWrite(DWORD){} void OnBindingChange(bool changed){if(changed)Invalidate();}} LastMainDepthClearStamp;
struct InternalPassScope{bool old=InternalStereoPass;InternalPassScope(){InternalStereoPass=true;}~InternalPassScope(){InternalStereoPass=old;}};
std::atomic<bool> OcclusionQueryTrackingUnavailable{false};std::atomic<int> ActiveOcclusionQueries{0};
bool ActualOffscreenAdmission(IDirect3DDevice9*,IDirect3DSurface9*,bool,bool,bool) noexcept;
bool R7CandidateOffscreenRasterAdmission(IDirect3DDevice9* d,IDirect3DSurface9* t,bool mrt=false,bool ownedTransfer=false,bool rawStock=false){
 if(rawStock)return ActualOffscreenAdmission(d,t,mrt,ownedTransfer,true);
 return ExternalAtomicCandidates.sceneTransferInFlight==ownedTransfer&&d==&game&&d->rt[0]==t&&TrackedRenderTarget==t&&d->depth==TrackedDepthStencil;
}
struct RtHook{explicit operator bool()const{return true;}template<class H>H stdcall(IDirect3DDevice9* d,UINT slot,IDirect3DSurface9* rt){++d->binds;if(d->binds!=d->skipBind)d->rt[slot]=rt;d->vp={};d->clip={};if(d->onAttachmentBind)d->onAttachmentBind(slot,rt);return d->binds==d->failBind?E_FAIL:S_OK;}} SetRenderTargetHook;
struct DsHook{explicit operator bool()const{return true;}template<class H>H stdcall(IDirect3DDevice9* d,IDirect3DSurface9* z){++d->depthBinds;d->depth=z;if(d->onAttachmentBind)d->onAttachmentBind(4,z);return d->depthBinds==d->failDepthBind?E_FAIL:S_OK;}} SetDepthStencilSurfaceHook;
unsigned creates=0,copies=0,fills=0,composes=0,copyFail=0,copyReentry=0;
bool createFail=false,fillFail=false,fillReentry=false,delegateBase=false,privateCreate=false;unsigned privateAlloc=0,depthTextureAlloc=0;bool createSecondStockDepth=false;
bool cleanPrivateAllocationFailure=false;
void R7InvalidateSealedContent() noexcept;
void RevokeDepthClearReplayBeforeLeftDraw(IDirect3DDevice9* d,bool=false){if(IsGameDevice(d))R7InvalidateSealedContent();}
HRESULT __stdcall R7AuxiliaryCreateDest(IDirect3DDevice9*,UINT,UINT,D3DFORMAT,D3DMULTISAMPLE_TYPE,DWORD,BOOL,IDirect3DSurface9**,HANDLE*);
struct CreateHook{
 template<class H> H stdcall(IDirect3DDevice9*,UINT,UINT,D3DFORMAT,D3DMULTISAMPLE_TYPE,DWORD,BOOL,IDirect3DSurface9** out,HANDLE*){
  ++creates;if(out){if(privateCreate){assert(privateAlloc<8);*out=&privateCopies[privateAlloc++];++(*out)->refs;}else *out=&aux;}return createFail?E_FAIL:S_OK;
 }
} CandidateAuxCreateHook;
struct CreateExHook{
 template<class H> H stdcall(IDirect3DDevice9* d,UINT w,UINT h,D3DFORMAT f,D3DMULTISAMPLE_TYPE m,DWORD q,BOOL,IDirect3DSurface9** out,HANDLE*,DWORD){
  ++creates;if(delegateBase)R7AuxiliaryCreateDest(d,w,h,f,m,q,0,out,nullptr);
  else if(out)*out=&aux;
  return createFail?E_FAIL:S_OK;
 }
} CandidateAuxCreateExHook;
void (*onPrivateTextureCreate)()=nullptr;
struct TextureCreateHook{
 template<class H> H stdcall(IDirect3DDevice9* d,UINT w,UINT h,UINT,DWORD usage,D3DFORMAT f,D3DPOOL,IDirect3DTexture9** out,HANDLE*){
  ++creates;
  if(privateCreate&&onPrivateTextureCreate)onPrivateTextureCreate();
  if(privateCreate&&createFail&&cleanPrivateAllocationFailure){if(out)*out=nullptr;return E_FAIL;}
  if(usage==D3DUSAGE_DEPTHSTENCIL&&f==0x5a544e49u){
   if(privateCreate&&createFail)return E_FAIL;
   auto* tex=privateCreate?&privateDepthTextures[depthTextureAlloc]:createSecondStockDepth?&depthTexture2:&depthTexture;
   auto* level=privateCreate?&privateZ[depthTextureAlloc++]:createSecondStockDepth?&auxZ2:&auxZ;
   tex->level=level;tex->usage=usage;level->textureParent=true;
   level->desc={w,h,usage,D3DPOOL_DEFAULT,0,f,0};
   if(privateCreate)++tex->refs;
   if(out)*out=tex;
   return createFail?E_FAIL:S_OK;
  }
  if(delegateBase){IDirect3DSurface9* level=nullptr;R7AuxiliaryCreateDest(d,w,h,f,0,0,0,&level,nullptr);}
  if(privateCreate){assert(privateAlloc<8);auto n=privateAlloc++;auto& p=privateTextures[n];p.level=&privateCopies[n];p.usage=1;p.level->textureParent=true;++p.refs;if(out)*out=&p;}
  else{aux.textureParent=true;texture.usage=1;if(out)*out=&texture;}
  return createFail?E_FAIL:S_OK;
 }
} CandidateAuxTextureCreateHook;
unsigned uploads=0;bool uploadReentry=false;void (*nestedUpload)()=nullptr;
struct TextureUpdateHook{
 template<class H> H stdcall(IDirect3DDevice9*,IDirect3DBaseTexture9*,IDirect3DBaseTexture9*){
  ++uploads;if(uploadReentry&&nestedUpload)nestedUpload();return E_FAIL;
 }
} CandidateAuxTextureUpdateHook;
struct ComposeHook{
 template<class H> H stdcall(IDirect3DDevice9*,IDirect3DSurface9*,IDirect3DSurface9*,IDirect3DVertexBuffer9*,UINT,IDirect3DVertexBuffer9*,D3DCOMPOSERECTSOP,INT,INT){++composes;return E_FAIL;}
} CandidateAuxComposeHook;
struct PatchHook{unsigned calls=0;template<class H,class T>H stdcall(IDirect3DDevice9*,UINT,const float*,const T*){++calls;return E_FAIL;}} CandidateAuxRectPatchHook,CandidateAuxTriPatchHook;
unsigned fillCallbackAt=0;void (*onFill)()=nullptr;
struct FillHook{
 template<class H> H stdcall(IDirect3DDevice9*,IDirect3DSurface9* d,const RECT*,D3DCOLOR color){
  ++fills;if(fills==fillCallbackAt&&onFill)onFill();if(fillReentry)R7InvalidateSealedContent();if(fillFail)return E_FAIL;d->pixels=color;return S_OK;
 }
} ColorFillHook;
unsigned copyCallbackAt=0;void (*onCopy)()=nullptr;
struct CopyHook{
 template<class H> H stdcall(IDirect3DDevice9*,IDirect3DSurface9* src,const RECT*,IDirect3DSurface9* dst,const RECT* rect,D3DTEXTUREFILTERTYPE){
  ++copies;if(copies==copyReentry)R7InvalidateSealedContent();if(copies==copyCallbackAt&&onCopy)onCopy();
  if(copies==copyFail)return E_FAIL;
  dst->pixels=src->pixels;if(!rect)dst->edge=src->edge;return S_OK;
 }
} StretchRectHook;
struct POINT{LONG x=0,y=0;};
unsigned readbacks=0,surfaceUploads=0;
bool explicitFail=false;
struct ReadbackHook{
 template<class H>H stdcall(IDirect3DDevice9*,IDirect3DSurface9* source,IDirect3DSurface9* dest){
  ++readbacks;if(explicitFail)return E_FAIL;dest->pixels=source->pixels;return S_OK;
 }
} CandidateReadbackHook;
struct SurfaceUploadHook{
 template<class H>H stdcall(IDirect3DDevice9*,IDirect3DSurface9* source,const RECT*,IDirect3DSurface9* dest,const POINT*){
  ++surfaceUploads;if(explicitFail)return E_FAIL;dest->pixels=source->pixels;return S_OK;
 }
} UpdateSurfaceHook;
HRESULT IDirect3DDevice9::StretchRect(IDirect3DSurface9* src,const RECT* a,IDirect3DSurface9* dst,const RECT* b,D3DTEXTUREFILTERTYPE filter){
 return StretchRectHook.stdcall<HRESULT>(this,src,a,dst,b,filter);
}
'''
# Share the production whole-vehicle mesh member, stage and sparse MRT/INTZ
# owners on one physical device. Resource upload and COM are still mocked.
gpu_types=gpu[gpu.index("enum class FerrariModelSlot"):gpu.index("class GpuOwner")]
eye_proof=Path("src/vr/game/external_car_eye_transform_proof.hpp").read_text().replace("#pragma once","")
stage=s[s.index("bool R7PrepareVehicleEyeTransforms("):s.index("void R7SetDirectResetRasterOwner(",s.index("bool R7PrepareVehicleEyeTransforms("))]
outer=s[s.index("bool R7VerifyNativeOuterRestore("):s.index("        // Candidate-only sampler verification")]
resource_current=s[s.index("bool R7VehicleResourcesCurrent("):s.index("R7StagedTransfer R7TransferStagedVehicle(")]
stock_copy=s[s.index("template<class Current>\n        HRESULT StretchDirectEye("):s.index("bool EnsureDirectTransportResources(")]
transport_head=s[s.index("template<class T> struct R7TransferLease"):s.index("bool R7VehicleResourcesCurrent(")]
transfer=s[s.index("R7StagedTransfer R7TransferStagedVehicle("):s.index("bool ResolveDirectTransport(")]
tickets=s[s.index("struct R7AtomicPresentTicket {"):s.index("struct R7ExpectedPhysicalPresentScope {")]
completion=s[s.index("bool R7CompleteAtomicPairAfterPresent("):s.index("bool DirectTransportFrameReadyAfterPresent(")]
publisher=s[s.index("bool PublishRenderFrame("):s.index("// Select at most one complete descriptor.")]
select=s[s.index("bool R7PublishAtomicPairOrStock("):s.index("void R7RetireDirectResetFrameIdentity()",s.index("bool R7PublishAtomicPairOrStock("))]
ordered_support=r'''
#include <cmath>
#include <array>
using TestFov=OutRunVR::SharedFov;
OutRunVRRenderer::LatchedStereoFrame FrameStereoMetadata,R7StagedVehicleStereo;
UINT R7StagedVehicleTargets=0;
using NativeEyeMatrices=float[2][16];NativeEyeMatrices nativeEyes{};
const NativeEyeMatrices* GetQuestNativeEyePairForPresent(std::uint32_t pose){return pose==FrameStereoPoseSequence?&nativeEyes:nullptr;}
// This fixture is OVC-only. A non-cockpit AC branch here is a regression,
// not permission to substitute an identity head transform.
const D3DMATRIX* GetQuestHeadInverseForPresent(std::uint32_t){assert(false);return nullptr;}
D3DMATRIX MatrixFromQuaternionTranslation(const float*,const float*,float){assert(false);return {};}
D3DMATRIX InverseRigid(const D3DMATRIX&){assert(false);return {};}
namespace Settings {float VRWorldScale=1.f,VRStereoDepth=1.f;}
bool MatrixFinite(const D3DMATRIX& m){for(auto& row:m.m)for(float f:row)if(!std::isfinite(f))return false;return true;}
D3DMATRIX MultiplyMatrix(const D3DMATRIX& a,const D3DMATRIX& b){
 D3DMATRIX m{};for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j)for(unsigned k=0;k<4;++k)m.m[i][j]+=a.m[i][k]*b.m[k][j];return m;}
D3DMATRIX ProjectionFromFov(const D3DMATRIX& base,const TestFov& fov){auto m=base;m.m[2][0]=fov.angleLeft;return m;}
namespace Settings {bool VRExternalFerrariTest=true,VRF50ExternalModel=false,VRDirectGpuOnly=true;}
namespace OutRunVR::State::StateBlockTracker {bool Recording(){return false;}}
bool R7NativeFinishInFlight=false,R7CandidatePresentBoundaryCovered=true,R7CandidateResetBoundaryCovered=true;
IDirect3DDevice9* R7ExpectedPhysicalPresentDevice=nullptr;
bool HostDirectTransportReady(){return true;}
bool GameplayActive(){return true;}
bool AnyAuxRenderTargetActive(){return false;}
std::uint64_t R7TrackedRtBindSerial=0,R7TrackedDepthBindSerial=0;
bool TrackedStencilFormatKnown=false,StereoResourcesReady=false,FirstMainDepthReuseLogged=false;
bool FrameHadDuplicatedDraw=false,FrameHadWorldStereo=false;
namespace spdlog {template<class... T>void info(T&&...){}}
template<class T>void PoisonFrame(T){assert(false);}
bool CreateRightDepthForTracked(IDirect3DDevice9*,bool*){assert(false);return false;}
void (*onShadowReplace)()=nullptr;
template<class Current>bool ReplaceSurfaceRef(IDirect3DSurface9*& slot,IDirect3DSurface9* value,Current current){
 if(!current())return false;
 const auto old=slot;
 slot=value; // Mock globals hold identities, not independent owning references.
 if(old!=value&&onShadowReplace){auto cb=onShadowReplace;onShadowReplace=nullptr;cb();}
 return current()&&slot==value;
}
unsigned orderedRestoreErrors=0,orderedRaw=0,orderedFailAt=0,orderedSilentWvpAt=0,orderedTags[24]{};
bool orderedOverlayGlass=false;unsigned orderedGlassOwners[24]{},orderedGlassLayout=0;
bool orderedPbr=false;
void NoteRestoreFailure(const char*){++orderedRestoreErrors;}
constexpr int D3DPT_TRIANGLELIST=4;
struct OrderedDrawHook{
 explicit operator bool()const{return true;}
 template<class H>H stdcall(IDirect3DDevice9* d,int,int,UINT,UINT,UINT,UINT){
  assert(InternalStereoPass&&d->rt[0]&&(d->rt[0]==&cl||d->rt[0]==&cr));
  assert(d->depth==(d->rt[0]==&cl?&czl:&czr)&&!d->rt[1]&&!d->rt[2]&&!d->rt[3]);
  assert(d->stream&&d->indices&&d->samples[0]);
  const unsigned phase=d->stream->kind;
  const bool rightEye=d->rt[0]==&cr;
  assert(d->mesh.matrix[D3DTS_VIEW].m[3][0]==(rightEye?0.06f:0.f));
  assert(d->mesh.matrix[D3DTS_PROJECTION].m[2][0]==(rightEye?1.f:-1.f));
  assert(d->z==D3DZB_TRUE&&d->mesh.raster[D3DRS_ZWRITEENABLE]==static_cast<DWORD>(phase==2?FALSE:TRUE));
  assert(d->mesh.raster[D3DRS_ALPHABLENDENABLE]==static_cast<DWORD>(phase==2?TRUE:FALSE));
  if(orderedPbr){
   assert(d->mesh.vs&&d->mesh.ps&&d->mesh.vc[28]==(rightEye?0.06f:0.f));
   assert((d->samples[1]!=nullptr)==(phase!=2)&&(d->samples[2]!=nullptr)==(phase!=2));
  }else assert(!d->mesh.vs&&!d->mesh.ps);
  assert(orderedRaw<24);orderedGlassOwners[orderedRaw]=d->stream->owner;orderedTags[orderedRaw++]=phase;
  if(orderedRaw==orderedSilentWvpAt)d->mesh.vc[256]=99.f;
  if(orderedRaw==orderedFailAt)return E_FAIL;
  ++d->rt[0]->pixels;
  if(phase!=2)++d->depth->pixels;
  return S_OK;
 }
} DrawIndexedPrimitiveHook;
namespace OutRunVR::GameSemantic {struct ScopedExternalVehicleSemantic {~ScopedExternalVehicleSemantic(){}};}
namespace OutRunVR::DinoSidecar {
struct ScopedExternalPbrStereo {ScopedExternalPbrStereo(IDirect3DVertexShader9*,IDirect3DPixelShader9*){}};
bool RuntimeExternalCarAtomicStageReady(){return false;}
struct PbrShaders{
 IDirect3DVertexShader9* vs_=nullptr;IDirect3DPixelShader9* ps_=nullptr;
 IDirect3DVertexShader9* VertexShader()const{return vs_;}
 IDirect3DPixelShader9* PixelShader()const{return ps_;}
''' + pbr + r'''
};
''' + gpu_types + r'''
class OrderedGpu {
 bool UsesKn5Cockpit() const noexcept{return false;}
''' + mesh_type + r'''
 Model cpu_{};ExternalTextureAliasPlan textureAliases_{};
 std::vector<GpuMesh> meshes_;
 std::vector<IDirect3DTexture9*> textures_,normals_,orms_;
 std::vector<bool> ormLuminance_;
 PbrShaders pbrShaders_{};
 bool pbrReady_=false,gpuBusy_=false;unsigned gpuRetirementDepth_=0;
 IDirect3DDevice9* owner_=&game;std::uint64_t gpuGeneration_=1;
 struct GpuOperation{bool& busy;explicit GpuOperation(bool& flag):busy(flag){busy=true;}~GpuOperation(){busy=false;}};
 enum class Preparation{Ready};Preparation preparation_=Preparation::Ready;
 SidecarRole role_;
 ExternalStereoRetryPolicy stereoRetry_;ExternalIsolatedRetryPolicy isolatedRetry_;
 bool EnsureResources(IDirect3DDevice9*){assert(false);return false;}
 void QuarantineFailedSubmission(IDirect3DDevice9*){assert(false);}
 std::array<IDirect3DVertexBuffer9,3> buffers{};
 std::array<IDirect3DIndexBuffer9,3> indices{};
 std::array<IDirect3DTexture9,4> maps{};
 IDirect3DVertexShader9 vertexShader{};IDirect3DPixelShader9 pixelShader{};
''' + mesh_dashboard + r'''
public:
 explicit OrderedGpu(SidecarRole role):role_(role){}
 void Init(bool usePbr){
  assert(RefsBalanced());pbrReady_=usePbr;cpu_={};meshes_.clear();
  textures_={&maps[0],&maps[1]};normals_={&maps[2],nullptr};orms_={&maps[3],nullptr};
  textureAliases_.albedo={0,1};textureAliases_.normal={0,1};textureAliases_.orm={0,1};
  ormLuminance_={false,false};cpu_.pbrMaterials.resize(2);
  cpu_.pbrMaterials[0].normal.dds={1};cpu_.pbrMaterials[0].orm.dds={1};
  pbrShaders_.vs_=&vertexShader;pbrShaders_.ps_=&pixelShader;
  const bool dashboard=role_==SidecarRole::DashboardOverlay;
  if(dashboard){DashboardBinding binding{};binding.inputMax=100.f;binding.angleMaxRad=1.f;cpu_.dashboardBindings.push_back(binding);}
  for(unsigned i=0;i<(dashboard?(orderedOverlayGlass?3u:2u):3u);++i){
   const bool glass=dashboard?orderedOverlayGlass&&i>=1:i==2;buffers[i].kind=glass?2u:dashboard?1u:0u;
   buffers[i].owner=dashboard?1u:0u;
   meshes_.push_back({&buffers[i],&indices[i],3,3,glass?1u:0u,dashboard&&i==0?0:-1,glass,{0,0,dashboard&&glass?(orderedGlassLayout==1?(i==1?3.f:2.f):orderedGlassLayout==2?(i==1?1.f:0.5f):(i==1?2.f:0.5f)):1.f}});
  }
  isolatedRetry_.Reset();assert(isolatedRetry_.AllowSeed(PresentEpoch));
 }
 bool RefsBalanced()const{
  if(vertexShader.refs||pixelShader.refs)return false;
  for(const auto& b:buffers)if(b.refs)return false;
  for(const auto& i:indices)if(i.refs)return false;
  for(const auto& m:maps)if(m.refs)return false;
  return true;
 }
 bool HasGlassMeshes()const{return role_==SidecarRole::Vehicle||orderedOverlayGlass;}
 void BreakGlassPlan(){for(auto& m:meshes_)if(m.glass){m.vb=nullptr;break;}}
 bool ReadyForCandidateSeed(IDirect3DDevice9* d,FerrariModelSlot,unsigned char)const{return d==owner_&&!gpuBusy_;}
 bool IsolatedCandidateSeedAdmitted(std::uint64_t epoch)const{return isolatedRetry_.Admitted(epoch);}
 bool CandidateResourceCurrent(IDirect3DDevice9* d,FerrariModelSlot,unsigned char,
    std::uint64_t generation,std::uint64_t epoch)const{return generation==gpuGeneration_&&d==owner_&&IsolatedCandidateSeedAdmitted(epoch);}
 unsigned HasEmbeddedSpeedAndRpm()const{return 0;}unsigned EmbeddedGearMask()const{return 0;}
''' + mesh_draw + r'''
};
OrderedGpu& GlobalGpu(){static OrderedGpu body{SidecarRole::Vehicle};return body;}
OrderedGpu& GlobalDashboardGpu(){static OrderedGpu dashboard{SidecarRole::DashboardOverlay};return dashboard;}
}
OutRunVR::DinoSidecar::AcSceneWitness R7AcSeedOwner{};
OutRunVR::DinoSidecar::ExternalVehicleStageInput R7NativePublicationInput{};
OutRunVR::DinoSidecar::NativeVehicleStageRaster R7NativePublicationRaster{};
'''+eye_proof+resource_current+stage
transport_support=r'''
constexpr HRESULT S_FALSE=1,D3DERR_INVALIDCALL=-3;
constexpr D3DTEXTUREFILTERTYPE D3DTEXF_NONE=0;
constexpr DWORD D3DISSUE_END=1;
unsigned transportFault=0,transportIssues=0,transportPolls=0,descriptorCalls=0;
std::uint32_t DirectTransportGeneration=4;
bool R7VerifiedInteropCurrent(){return true;}
bool DirectTransportResourcesReady=true;
unsigned DirectTransportWidth=800,DirectTransportHeight=600,DirectTransportFormat=21,DirectTransportFenceTimeouts=0;
D3DSURFACE_DESC BackBufferDesc{};
std::uint64_t ticks=0;
std::uint64_t GetTickCount64(){return ticks;}
void Sleep(unsigned){++ticks;}
struct Event{
 unsigned refs=0,index=0;
 void AddRef(){++refs;}
 void Release(){assert(refs);--refs;
  if(!refs&&((index==0&&transportFault==13&&transportPolls)||
    (index==1&&transportFault==20&&transportIssues==2&&!transportPolls)||
    (index==0&&transportFault==21&&transportIssues==1&&!transportPolls)))game.NativeWvp();
 }
 HRESULT Issue(DWORD){++transportIssues;
  if(index==0&&transportFault==1)ExternalAtomicReplayEpoch=0;
  if(index==0&&transportFault==10)game.NativeWvp();
  if(index==1&&transportFault==11)game.depth=&rd;
  return S_OK;}
 HRESULT GetData(void*,unsigned,unsigned){
  ++transportPolls;assert(refs);
  if(index==0&&transportFault==12)game.NativeWvp();
  if(index==0&&transportFault==2)return S_FALSE;
  if(index==0&&transportFault==3)ExternalAtomicReplayEpoch=0;
  if(index==0&&transportFault==4)FrameStereoMetadata.eyeOffset[1][0]+=0.125f;
  return S_OK;
 }
};
struct DirectTransportSlot{
 IDirect3DSurface9 *leftSurface=nullptr,*rightSurface=nullptr;Event* fence=nullptr;
 bool published=false,producerPending=false;
 OutRunVR::DinoSidecar::IsolatedVehicleKey nativeVehicle{};
 std::uint64_t atomicPresentEpoch=0;std::uint32_t atomicTransportGeneration=0,frameId=0,pendingFrameId=0;
 bool atomicFenceComplete=false,atomicCopyQuarantined=false;
 std::uint64_t atomicBoundary=0,atomicRasterSerial=0,atomicNativeWriter=0;void* leftHandle=nullptr;void* rightHandle=nullptr;
 OutRunVRRenderer::LatchedStereoFrame atomicStereo{};
};
std::array<DirectTransportSlot,OutRunVR::RenderFrameRingSize> DirectTransportSlots{};
unsigned ActiveDirectTransportSlot=0;
bool FrameIdAtOrAfter(std::uint32_t a,std::uint32_t b){return static_cast<std::int32_t>(a-b)>=0;}
void R7ReportNativePair(const OutRunVR::DinoSidecar::IsolatedVehicleKey&,const char*,HRESULT){}
struct LARGE_INTEGER{std::int64_t QuadPart=0;};
LONG InterlockedIncrement(volatile LONG* p){return ++*p;}
void MemoryBarrier(){}
void QueryPerformanceCounter(LARGE_INTEGER* p){p->QuadPart=42;}
std::uint32_t GetCurrentProcessId(){return 123;}
OutRunVR::SharedRenderFrameRing testRing{};
auto* RenderFrameRing=&testRing;bool RenderFrameRingClaimed=true;
std::uint32_t RenderFrameRunGeneration=17;
bool EnsureRenderFrameState(){return RenderFrameRingClaimed;}
void WriteGameBuildTag(OutRunVR::SharedRenderFrameState&){}
void WriteGameMirrorClientRect(OutRunVR::SharedRenderFrameState&){
 ++descriptorCalls;
 if(transportFault==5&&descriptorCalls==1)ExternalAtomicReplayEpoch=0;
 if(transportFault==6&&descriptorCalls==1)R7InvalidateSealedContent();
 if(transportFault==14&&descriptorCalls==1)game.NativeWvp();
}
namespace OutRunVRRenderer {unsigned GetActiveCadenceRequestId() noexcept{return 0;}}
namespace OutRunVR::Pacing {bool Enabled(){return false;}void StampPublished(SharedRenderFrameState&,std::int64_t,bool){}}
'''+stock_copy+transport_head+transfer+tickets+completion+publisher+select
cases=r'''
void reset(){
 for(auto& active:AuxRenderTargetActive)active=false;
 game.mesh={};game.meshBlocks=game.meshApplies=game.failMeshApply=0;
 game.writerCapture=game.writerApply=game.writerRelease=game.silentApply=game.silentRelease=0;
 useActualMainSeed=false;
 ExternalAtomicReplayEpoch=PresentEpoch=9;R7CandidateBoundarySerial=0;ExternalAtomicCandidates.generation=1;ExternalAtomicCandidates.sceneSamplerMask=0x1fffff;ExternalAtomicCandidates.simultaneousTargets=4;
 readbacks=surfaceUploads=0;explicitFail=false;LastMainDepthClearStamp={};onShadowReplace=nullptr;
 RightDepthSynchronized=RightStencilSynchronized=true;
 ExternalAtomicCandidates.ClearSharedSamples();ExternalAtomicCandidates.sceneTransferInFlight=false;game.depth=TrackedDepthStencil=nullptr;game.z=game.stencil=0;game.depthFail=false;game.colorMask=15;game.colorMaskFail=game.colorMaskSetFail=false;
 for(auto& c:ExternalAtomicCandidates.sceneCopies){ReleaseCom(c.stock);ReleaseCom(c.mirror);ReleaseCom(c.stockTexture);ReleaseCom(c.mirrorTexture);ReleaseCom(c.stockDepth);ReleaseCom(c.mirrorDepth);ReleaseCom(c.stockDepthTexture);ReleaseCom(c.mirrorDepthTexture);c={};}
 api={};privateCreate=false;privateAlloc=depthTextureAlloc=0;for(auto& c:privateCopies)c={};
 R7AuxiliaryFill={};R7RawSceneDepthPending={};R7AuxiliaryContentSerial=0;R7AuxiliaryTextureCovered=R7AuxiliaryCreationCovered=R7CandidateReadbackCovered=true;
 texture={};material={};secondTexture={};thirdTexture={};fourthTexture={};fifthTexture={};sixthTexture={};for(auto& t:privateTextures)t={};depthTexture={};depthTexture2={};createSecondStockDepth=false;for(auto& t:privateDepthTextures)t={};uploads=0;game.sets=game.failSet=game.skipSet=0;game.onSet=nullptr;uploadReentry=false;nestedUpload=nullptr;
 for(auto& v:game.samples)v=nullptr;
 game.failSlot=-1;game.onSample=nullptr;
 InternalStereoPass=FrameStereoIncomplete=FrameRightDrawFailed=false;StereoBaseCallbacksArmed=true;
 aux={};unknown={};third={};fourth={};fifth={};sixth={};depthOnlyRt={};auxZ={};auxZ2={};firstSharedZ={};depthTagged=false;game.rt[0]=TrackedRenderTarget=&left;game.rt[1]=game.rt[2]=game.rt[3]=nullptr;
 for(auto& z:privateZ){z={};}
 game.depthCreates=game.depthCreateOffset=game.depthBinds=game.failDepthBind=0;game.failDepthCreate=game.aliasDepth=game.badDepthDesc=false;
 game.stream=&vb;game.indices=&ib;game.offset=16;game.stride=32;
 game.streamSets=game.indexSets=0;game.onStreamSet=game.onIndexSet=nullptr;
 game.onStreamGet=game.onIndexGet=nullptr;
 game.failStreamGet=game.failIndexGet=game.failStreamSet=game.failIndexSet=game.skipStreamSet=game.skipIndexSet=false;
 onVbFinalRelease=onIbFinalRelease=nullptr;
 game.onViewport=nullptr;game.onScissorRead=nullptr;game.onAttachmentBind=nullptr;game.vp={};game.clip={};game.binds=game.failBind=game.skipBind=game.viewportSets=game.failViewport=0;OcclusionQueryTrackingUnavailable=false;ActiveOcclusionQueries=0;
 copyCallbackAt=fillCallbackAt=0;onCopy=onFill=nullptr;creates=copies=fills=composes=copyFail=copyReentry=0;createFail=fillFail=fillReentry=delegateBase=false;cleanPrivateAllocationFailure=false;
 cl.pixels=cr.pixels=left.pixels=right.pixels=0;
}
void create(){
 IDirect3DSurface9* out=nullptr;
 assert(R7AuxiliaryCreateDest(&game,800,600,1,0,0,0,&out,nullptr)==S_OK&&out==&aux&&aux.id);
}
int main(){
 unsigned cases=0;
 // A successful sampler getter can change the actual output graph without
 // changing the tracked graph or generation. Only the unchanged graph wins.
 for(unsigned fault=0;fault<8;++fault){
  reset();game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=&third;
  game.depth=TrackedDepthStencil=&auxZ;
  auto& c=ExternalAtomicCandidates.sceneCopies[0];
  c.stockTexture=&texture;texture.AddRef();
  static unsigned injection;injection=fault;
  game.onSample=+[](){
   game.onSample=nullptr;
   if(injection==1)game.rt[0]=&unknown;
   if(injection==2)game.rt[2]=&unknown;
   if(injection==3)game.depth=&auxZ2;
   if(injection==4)++R7AuxiliaryContentSerial;
   if(injection==5)TrackedDepthStencil=&auxZ2;
   if(injection==6)InternalStereoPass=true;
   if(injection==7)++ExternalAtomicCandidates.generation;
  };
  assert(ActualOffscreenAdmission(&game,nullptr)==(!fault));
  game.onSample=nullptr;TrackedDepthStencil=&ld;reset();assert(!texture.refs&&!aux.refs&&!auxZ.refs&&!third.refs);++cases;
 }
 // Depth-clear receipt must name the actual post-getter RT/MRT/Z graph.
 for(unsigned fault=0;fault<4;++fault){
  reset();create();game.rt[0]=TrackedRenderTarget=&aux;
  game.depth=TrackedDepthStencil=&auxZ;depthTagged=true;
  auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;
  const auto proof=R7CaptureAuxiliaryClear(&game,0,nullptr,D3DCLEAR_TARGET);
  assert(proof.Current());
  static unsigned mutation;mutation=fault;
  game.onScissorRead=+[](){
   game.onScissorRead=nullptr;
   if(mutation==1)game.rt[0]=&unknown;
   if(mutation==2)game.rt[2]=&third;
   if(mutation==3)game.depth=&auxZ2;
  };
  IDirect3DSurface9* identity=nullptr;
  assert(R7CaptureAuxiliaryDepthClear(&game,proof,D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL,identity)==(!fault));
  assert(identity==(fault?nullptr:&auxZ));
  TrackedDepthStencil=&ld;reset();++cases;
 }
 // Exercise the actual depth-only Clear caller: a changed physical RT
 // cannot be recovered by an obsolete Clear into that unknown target.
 for(unsigned fault=0;fault<3;++fault){
  reset();create();game.rt[0]=TrackedRenderTarget=&aux;
  game.depth=TrackedDepthStencil=&auxZ;depthTagged=true;
  auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,D3DCLEAR_TARGET,[]{return S_OK;})==S_OK);
  assert(R7AuxiliaryFill.Current());
  static unsigned mutation;mutation=fault;
  game.onScissorRead=+[](){
   game.onScissorRead=nullptr;
   if(mutation==1)game.rt[0]=&left;
   if(mutation==2)++ExternalAtomicCandidates.generation;
  };
  unsigned calls=0;
  auto clear=[&](){
   ++calls;
   assert(ExternalAtomicReplayEpoch==(fault==1?0:PresentEpoch));
   game.rt[0]=&aux;
   return S_OK;
  };
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL,clear)==(fault?E_FAIL:S_OK));
  assert(calls==unsigned(!fault));
  assert(R7AuxiliaryFill.Current()==(!fault));
  TrackedDepthStencil=&ld;reset();++cases;
 }
 for(unsigned mask=0;mask<64;++mask){
  reset();IDirect3DSurface9* out=nullptr;HANDLE handle=nullptr;
  delegateBase=mask&1;createFail=mask&2;R7AuxiliaryCreationCovered=!(mask&4);
  StereoBaseCallbacksArmed=!(mask&8);aux.tagFail=mask&16;
  const DWORD usage=(mask&32)?1:0;
  auto hr=R7AuxiliaryCreateExDest(&game,800,600,1,0,0,0,&out,nullptr,usage);
  assert(hr==(createFail?E_FAIL:S_OK)&&creates==1u+unsigned(delegateBase));
  assert(bool(aux.id)==(!(mask&62)));
  reset();out=nullptr;
  const BOOL lock=mask&1;HANDLE* shared=(mask&2)?&handle:nullptr;
  createFail=mask&4;R7AuxiliaryCreationCovered=!(mask&8);StereoBaseCallbacksArmed=!(mask&16);aux.tagFail=mask&32;
  hr=R7AuxiliaryCreateDest(&game,800,600,1,0,0,lock,&out,shared);
  assert(hr==(createFail?E_FAIL:S_OK)&&bool(aux.id)==(!mask));cases+=2;
 }
 for(unsigned fault=0;fault<14;++fault){
  reset();create();RECT partial{};
  if(fault==1)game.rt[2]=&aux;
  if(fault==2)fillFail=true;
  if(fault==3)fillReentry=true;
  if(fault==4)InternalStereoPass=true;
  if(fault==5)R7CandidateReadbackCovered=false;
  if(fault==6)aux.id=0;
  auto hr=ColorFillDest(&game,&aux,fault==7?&partial:nullptr,123);
  assert(hr==(fillFail?E_FAIL:S_OK)&&fills==1);
  if(fault==8)R7InvalidateSealedContent();
  if(fault==9)++R7CandidateBoundarySerial;
  if(fault==10)++ExternalAtomicCandidates.generation;
  if(fault==11)++PresentEpoch;
  if(fault==12)++aux.id;
  if(fault==13)game.rt[3]=&aux;
  if(fault==11)ExternalAtomicReplayEpoch=PresentEpoch;
  assert(StretchRectDest(&game,&aux,nullptr,&left,nullptr,0)==S_OK);
  assert(copies==(fault?1u:2u));
  assert(ExternalAtomicReplayEpoch==(fault?0u:PresentEpoch));
  if(!fault){
   assert(cl.pixels==123&&left.pixels==123);
   assert(StretchRectDest(&game,&aux,nullptr,&right,nullptr,0)==S_OK);
   assert(copies==4&&cr.pixels==123&&right.pixels==123&&ExternalAtomicReplayEpoch==PresentEpoch);
  }
  cases++;
 }
 for(unsigned fault=1;fault<=4;++fault){
  reset();create();assert(ColorFillDest(&game,&aux,nullptr,42)==S_OK);
  if(fault<=2)copyFail=fault;else copyReentry=fault-2;
  const auto hr=StretchRectDest(&game,&aux,nullptr,&right,nullptr,0);
  assert(hr==(fault==1?E_FAIL:S_OK)&&!ExternalAtomicReplayEpoch);
  assert(copies==((fault==1||fault==3)?1u:2u));cases++;
 }
 reset();create();assert(ColorFillDest(&game,&aux,nullptr,42)==S_OK);
 assert(R7AuxiliaryComposeDest(&game,&left,&aux,nullptr,1,nullptr,0,0,0)==E_FAIL);
 assert(composes==1&&!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());cases++;
 // A mono receipt must re-prove actual Z and every MRT after acquiring RT0.
 for(unsigned fault=0;fault<4;++fault){
  reset();create();game.rt[0]=TrackedRenderTarget=&aux;
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[]{return S_OK;})==S_OK);
  assert(R7AuxiliaryFill.Current());
  if(fault==1)game.depth=&auxZ;
  if(fault==2)game.rt[2]=&unknown;
  if(fault==3)onSurfaceRelease=+[](IDirect3DSurface9* p){
   if(p==&aux){onSurfaceRelease=nullptr;game.depth=&auxZ;}
  };
  assert(R7AuxiliaryBoundCurrent(&game,R7AuxiliaryFill)==(!fault));
  assert(!onSurfaceRelease);reset();++cases;
 }
 // Actual full bound Clear -> physical RT0 transition -> shared copy.
 for(unsigned fault=0;fault<18;++fault){
  reset();create();game.rt[0]=TrackedRenderTarget=&aux;D3DRECT rect{};
  if(fault==1)game.vp.Width=400;
  if(fault==2)game.clip.right=400;
  if(fault==3)game.rt[1]=&unknown;
  if(fault==4)aux.id=0;
  if(fault==5)InternalStereoPass=true;
  if(fault==6)R7AuxiliaryCreationCovered=false;
  if(fault==7)TrackedRenderTarget=&unknown;
  if(fault==8)R7CandidateReadbackCovered=false;
  unsigned clears=0;
  R7InvalidateSealedContent();
  auto hr=R7ExecuteAuxiliaryClear(&game,fault==9?1:0,fault==9?&rect:nullptr,
      fault==10?2:1,[&](){
    ++clears;aux.pixels=88;
    if(fault==11)++R7AuxiliaryContentSerial;
    if(fault==12)game.clip.right=400;
    return fault==13?E_FAIL:S_OK;
  });
  assert(clears==1&&hr==(fault==13?E_FAIL:S_OK));
  if(fault>=1&&fault<=13)assert(!R7AuxiliaryFill.Current());
  else assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.awaitingUnbind);
  assert(!R7SharedAuxiliarySource(&game,&aux));
  if(fault==14)R7InvalidateSealedContent();
  InternalStereoPass=false;
  auto bind=[&](){
   game.rt[0]=TrackedRenderTarget=&left;game.rt[1]=nullptr;
   if(fault==15)++R7AuxiliaryContentSerial;
   return fault==16?E_FAIL:S_OK;
  };
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,bind)==(fault==16?E_FAIL:S_OK));
  if(fault==17)R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=TrackedRenderTarget=&aux;return S_OK;});
  if(fault==17)game.rt[0]=TrackedRenderTarget=&left;
  assert(StretchRectDest(&game,&aux,nullptr,&left,nullptr,0)==S_OK);
  assert(copies==(fault?1u:2u));
  assert(ExternalAtomicReplayEpoch==(fault?0u:PresentEpoch));++cases;
 }
 // Full independent copy/resolve propagates proof to another tagged RT.
 for(unsigned fault=0;fault<7;++fault){
  reset();create();assert(ColorFillDest(&game,&aux,nullptr,61)==S_OK);
  unknown.id=++R7AuxiliaryCreationId;RECT partial{};
  if(fault==1)unknown.id=0;
  if(fault==2)game.rt[2]=&unknown;
  if(fault==3)copyFail=1;
  if(fault==4)copyReentry=1;
  const auto hr=StretchRectDest(&game,&aux,fault==5?&partial:nullptr,
      &unknown,fault==6?&partial:nullptr,0);
  assert(hr==(fault==3?E_FAIL:S_OK)&&copies==1);
  game.rt[2]=nullptr;
  assert(StretchRectDest(&game,&unknown,nullptr,&right,nullptr,0)==S_OK);
  assert(copies==(fault?2u:3u)&&ExternalAtomicReplayEpoch==(fault?0u:PresentEpoch));
  if(!fault)assert(cr.pixels==61&&right.pixels==61);
  ++cases;
 }
 for(unsigned patch=0;patch<2;++patch){
  reset();create();assert(ColorFillDest(&game,&aux,nullptr,33)==S_OK);
  const HRESULT hr=patch?R7AuxiliaryTriPatchDest(&game,1,nullptr,nullptr):
      R7AuxiliaryRectPatchDest(&game,1,nullptr,nullptr);
  assert(hr==E_FAIL&&!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());++cases;
 }
 // Texture level ownership, full initialization, both-eye consumption,
 // disabled coverage, shared/mip/dynamic/failed creation and uploads.
 for(unsigned fault=0;fault<19;++fault){
  reset();IDirect3DTexture9* out=nullptr;HANDLE handle=nullptr;
  delegateBase=true;
  if(fault==1)texture.count=2;
  if(fault==2)texture.getFail=true;
  if(fault==3)aux.desc.Usage=2;
  if(fault==4)aux.desc.Pool=1;
  if(fault==5)aux.desc.MultiSampleType=1;
  if(fault==6)aux.desc.Width=400;
  if(fault==7)aux.tagFail=true;
  if(fault==8)R7AuxiliaryTextureCovered=false;
  if(fault==9)createFail=true;
  if(fault==10)InternalStereoPass=true;
  if(fault==17)aux.containerFail=true;
  const auto hr=R7AuxiliaryTextureCreateDest(&game,800,600,fault==11?0:1,
      fault==12?3:1,1,fault==13?1:0,&out,fault==14?&handle:nullptr);
  assert(hr==(fault==9?E_FAIL:S_OK)&&creates==2&&!aux.id&&!aux.refs);
  assert(bool(aux.textureId)==(fault==0||fault==15||fault==16||fault==18));
  if(fault==18){aux.textureId=0;aux.id=++R7AuxiliaryCreationId;}
  InternalStereoPass=false;
  assert(ColorFillDest(&game,&aux,nullptr,55)==S_OK);
  if(fault==15)assert(R7AuxiliaryTextureUpdateDest(&game,&texture,&texture)==E_FAIL&&uploads==1);
  if(fault==16){uploadReentry=true;nestedUpload=[](){ColorFillDest(&game,&aux,nullptr,77);};
      assert(R7AuxiliaryTextureUpdateDest(&game,&texture,&texture)==E_FAIL&&uploads==1);}
  assert(StretchRectDest(&game,&aux,nullptr,&left,nullptr,0)==S_OK);
  assert(copies==(fault?1u:2u)&&ExternalAtomicReplayEpoch==(fault?0u:PresentEpoch));
  if(!fault){assert(StretchRectDest(&game,&aux,nullptr,&right,nullptr,0)==S_OK&&copies==4);
      assert(cl.pixels==55&&cr.pixels==55);}
  ++cases;
 }
 // Same source path through bound Clear and target transition for RTT.
 reset();IDirect3DTexture9* out=nullptr;
 assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
 game.rt[0]=TrackedRenderTarget=&aux;
 assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[]{aux.pixels=81;return S_OK;})==S_OK);
 assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=TrackedRenderTarget=&left;return S_OK;})==S_OK);
 assert(StretchRectDest(&game,&aux,nullptr,&right,nullptr,0)==S_OK&&copies==2&&cr.pixels==81);++cases;
 // Actual production mono producer: full color -> depth-only clear ->
 // several stock draws -> one RT0 unbind -> two candidate composites.
 // Decline all dependent/ambiguous sampling and failed/nested writes.
 for(bool raw:{false,true})for(unsigned fault=0;fault<19;++fault){
  reset();IDirect3DTexture9* rtTex=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&rtTex,nullptr)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[]{aux.pixels=10;return S_OK;})==S_OK);
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,2,[]{return S_OK;})==S_OK&&R7AuxiliaryFill.Current());
  game.samples[0]=&material;
  if(fault==1)material.usage=1;
  if(fault==2)material.usage=2;
  if(fault==3)material.type=99;
  if(fault==4)material.descFail=true;
  if(fault==5)game.failSlot=20;
  if(fault==6){game.samples[20]=&texture;texture.usage=1;}
  if(fault==7)game.rt[2]=&unknown;
  if(fault==8)++aux.textureId;
  if(fault==9)game.onSample=[](){R7InvalidateSealedContent();};
  if(fault==16)game.onSample=[](){++ExternalAtomicCandidates.generation;};
  if(fault==17)game.onSample=[](){game.onSample=nullptr;game.rt[0]=TrackedRenderTarget=&left;};
  unsigned draws=0;
  auto draw=[&](){++draws;++aux.pixels;
   if(fault==10)++R7AuxiliaryContentSerial;
   if(fault==11)game.samples[16]=&texture,texture.usage=1;
   if(fault==12)++R7CandidateBoundarySerial;
   if(fault==13)++ExternalAtomicCandidates.generation;
   if(fault==18)game.onSample=[](){game.onSample=nullptr;
     R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[]{aux.pixels=99;return S_OK;});};
   return fault==14?E_FAIL:S_OK;
  };
  const auto hr=R7ExecuteAuxiliaryRaster(&game,draw,raw,fault!=15);
  // A sampler getter which redirects RT0 before the independent stock
  // raster must veto that physical draw, just like owner retirement.
  assert(hr==((fault==14||fault==16||fault==17)?E_FAIL:S_OK)&&draws==unsigned(fault!=16&&fault!=17));
  game.onSample=nullptr;game.rt[2]=nullptr;
  if(!fault){assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.awaitingUnbind);
   assert(R7ExecuteAuxiliaryRaster(&game,draw,raw)==S_OK&&draws==2&&R7AuxiliaryFill.Current());}
  else assert(!R7AuxiliaryFill.Current());
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=TrackedRenderTarget=&left;return S_OK;})==S_OK);
  assert(StretchRectDest(&game,&aux,nullptr,&left,nullptr,0)==S_OK);
  assert(copies==(fault?1u:2u));
  if(!fault){assert(StretchRectDest(&game,&aux,nullptr,&right,nullptr,0)==S_OK&&copies==4);
    assert(cl.pixels==12&&cr.pixels==12);}
  assert(!material.refs&&!texture.refs&&!aux.refs);++cases;
 }
 // Actual scene-dependent standalone copy preserves eye identity.
 for(unsigned fault=0;fault<12;++fault){
  reset();create();privateCreate=true;left.pixels=10;cl.pixels=20;right.pixels=30;cr.pixels=40;
  if(fault==1)createFail=true;
  if(fault==2)copyFail=1;
  if(fault==3)copyFail=2;
  if(fault==4)copyReentry=1;
  if(fault==5)copyReentry=2;
  if(fault==6)aux.textureParent=true;
  const auto hr=StretchRectDest(&game,&left,nullptr,&aux,nullptr,0);
  assert(hr==(fault==2?E_FAIL:S_OK));
  if(fault>=1&&fault<=6){assert(!ExternalAtomicReplayEpoch);++cases;continue;}
  assert(copies==2&&aux.pixels==10&&privateCopies[0].pixels==20&&ExternalAtomicReplayEpoch==PresentEpoch);
  if(fault==7)R7InvalidateSealedContent();
  if(fault==8)++aux.id;
  if(fault==9)copyFail=4;
  if(fault==10)copyReentry=3;
  auto* dst=fault==11?&right:&left;
  assert(StretchRectDest(&game,&aux,nullptr,dst,nullptr,0)==S_OK);
  assert(ExternalAtomicReplayEpoch==(fault?0u:PresentEpoch));
  if(!fault){assert(copies==4&&left.pixels==10&&cl.pixels==20);
    assert(StretchRectDest(&game,&aux,nullptr,&left,nullptr,0)==S_OK&&copies==6);}
  ++cases;
 }
 // Two independent source snapshots may be produced and consumed in
 // interleaved order. No eye sees the other's private scene pixels.
 reset();create();unknown.id=++R7AuxiliaryCreationId;privateCreate=true;
 left.pixels=11;cl.pixels=21;right.pixels=31;cr.pixels=41;
 assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
 assert(StretchRectDest(&game,&right,nullptr,&unknown,nullptr,0)==S_OK);
 assert(StretchRectDest(&game,&aux,nullptr,&left,nullptr,0)==S_OK);
 assert(StretchRectDest(&game,&unknown,nullptr,&right,nullptr,0)==S_OK);
 assert(copies==8&&privateAlloc==2&&cl.pixels==21&&cr.pixels==41&&ExternalAtomicReplayEpoch==PresentEpoch);
 // Refill same exact stock destination reuses private allocation.
 cl.pixels=22;assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
 assert(privateAlloc==2&&privateCopies[0].pixels==22&&ExternalAtomicReplayEpoch==PresentEpoch);
 assert(StretchRectDest(&game,&aux,nullptr,&unknown,nullptr,0)==S_OK);
 assert(!ExternalAtomicReplayEpoch&&copies==11);++cases;
 // Real RTT copy -> private sampler substitution -> stock restoration.
 for(unsigned fault=0;fault<28;++fault){
  reset();IDirect3DTexture9* rtt=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&rtt,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;left.pixels=11;cl.pixels=21;
  if(fault==1)createFail=true;
  if(fault==2)copyFail=2;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  if(fault==1||fault==2){assert(!ExternalAtomicReplayEpoch);++cases;continue;}
  assert(copies==2&&privateAlloc==1&&aux.pixels==11&&privateCopies[0].pixels==21);
  assert(ExternalAtomicCandidates.sceneCopies[0].stockTexture==&texture);
  assert(ExternalAtomicCandidates.sceneCopies[0].mirrorTexture==&privateTextures[0]);
  game.samples[0]=&texture;game.samples[20]=&texture;game.samples[4]=&material;
  if(fault==3)++PresentEpoch,ExternalAtomicReplayEpoch=PresentEpoch;
  if(fault==4)++aux.textureId;
  if(fault==5)game.failSlot=20;
  if(fault==6)game.failSet=1;
  if(fault==7)game.failSet=3;
  if(fault==8)material.usage=1;
  if(fault==9){assert(ColorFillDest(&game,&aux,nullptr,99)==S_OK);assert(!ExternalAtomicReplayEpoch);}
  if(fault==10){assert(R7AuxiliaryTextureUpdateDest(&game,&texture,&texture)==E_FAIL);assert(!ExternalAtomicReplayEpoch);}
  if(fault==13){cube.type=D3DRTYPE_CUBETEXTURE;cube.usage=0;game.samples[2]=&cube;}
  if(fault==14){cube.type=D3DRTYPE_CUBETEXTURE;cube.usage=1;game.samples[2]=&cube;}
  if(fault==15){volume.type=D3DRTYPE_VOLUMETEXTURE;volume.usage=0;game.samples[3]=&volume;}
  if(fault==16){volume.type=D3DRTYPE_VOLUMETEXTURE;volume.usage=2;game.samples[3]=&volume;}
  if(fault==17)game.rt[2]=&aux;
  if(fault==18)game.rt[3]=&privateCopies[0];
  if(fault==19)privateTextures[0].wrongDevice=true;
  if(fault==20)privateTextures[0].level=&unknown;
  if(fault==21)texture.wrongDevice=true;
  if(fault==22)++privateCopies[0].desc.Width;
  if(fault==23)game.onSet=[](){game.onSet=nullptr;++aux.textureId;};
  if(fault==24)game.onSet=[](){game.onSet=nullptr;privateTextures[0].wrongDevice=true;};
  if(fault==25)game.onSet=[](){game.onSet=nullptr;++ExternalAtomicCandidates.sceneCopies[0].serial;};
  // Serial changes caused by ordinary main-eye replay do not mutate the texture.
  R7InvalidateSealedContent();
  bool dirty=false;unsigned draws=0;
  auto draw=[&](){++draws;assert(game.samples[0]==&privateTextures[0]&&game.samples[20]==&privateTextures[0]&&game.samples[4]==&material);
   if(fault==26)++aux.textureId;
   if(fault==27)privateTextures[0].level=&unknown;
   return fault==12?E_FAIL:S_OK;};
  game.rtGets=0;
  const auto hr=R7ExecuteSceneSamplerDraw(&game,fault==11?1u:0u,draw,dirty);
  // Duplicate pixel/vertex sampler bindings share one exact physical MRT scan.
  if(fault==0)assert(game.rtGets==4*ExternalAtomicCandidates.simultaneousTargets);
  assert(hr==((fault==0||fault==13||fault==15)?S_OK:E_FAIL));
  assert(draws==unsigned(fault==0||fault==7||fault==12||fault==13||fault==15||fault==26||fault==27));
  assert(dirty==(fault==7));
  assert(game.samples[0]==&texture&&game.samples[20]==&texture&&game.samples[4]==&material);
  assert(texture.refs==1&&privateTextures[0].refs==1&&material.refs==0&&!cube.refs&&!volume.refs);
  ++cases;
 }
 // A detached shared RTT must retain the exact published revision across
 // a different sampler's physical substitution, including ordinary draws
 // without a native input graph receipt.
 for(unsigned fault=0;fault<9;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;game.rt[0]=TrackedRenderTarget=&aux;
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[]{aux.pixels=11;return S_OK;})==S_OK);
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
  TrackedRenderTarget=&left;
  assert(R7SharedInputIdentity(&aux).Valid());
  unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;privateCreate=true;
  assert(StretchRectDest(&game,&left,nullptr,&unknown,nullptr,0)==S_OK);
  game.samples[0]=&texture;game.samples[1]=&secondTexture;game.samples[20]=&texture;
  if(fault==1)game.onSet=[](){game.onSet=nullptr;for(auto& e:ExternalAtomicCandidates.sharedSamples)if(e.surface==&aux)++e.revision;};
  if(fault==2)game.onSet=[](){game.onSet=nullptr;texture.wrongDevice=true;};
  if(fault==3)game.onSet=[](){game.onSet=nullptr;++aux.textureId;};
  game.samples[5]=&material;
  unsigned draws=0;bool dirty=false;
  auto draw=[&](){++draws;assert(game.samples[0]==&texture&&game.samples[20]==&texture);
   if(fault==4)ExternalAtomicCandidates.ClearSharedSamples();
   if(fault>=5){
    static unsigned mode;mode=fault;
    onTextureFinalRelease=+[](IDirect3DBaseTexture9* p){
     if(p!=&material)return;
     onTextureFinalRelease=nullptr;
     if(mode==5)texture.wrongDevice=true;
     if(mode==6)++aux.textureId;
     if(mode==7)privateTextures[0].level=&aux;
     if(mode==8)game.rt[3]=&aux;
    };
   }
   return S_OK;};
  assert(R7ExecuteSceneSamplerDraw(&game,0,draw,dirty)==(fault?E_FAIL:S_OK)&&!dirty);
  assert(draws==unsigned(!fault||fault>=4)&&game.samples[0]==&texture&&game.samples[1]==&secondTexture&&game.samples[20]==&texture);
  onTextureFinalRelease=nullptr;reset();++cases;
 }
 // The actual native stock sampler lease retains canonical content
 // until the last stock callback, not merely the sampler pointer.
 for(unsigned fault=0;fault<9;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;game.rt[0]=TrackedRenderTarget=&aux;
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[]{aux.pixels=11;return S_OK;})==S_OK);
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
  TrackedRenderTarget=&left;
  unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;privateCreate=true;
  assert(StretchRectDest(&game,&left,nullptr,&unknown,nullptr,0)==S_OK);
  game.samples[0]=&texture;game.samples[1]=&secondTexture;game.samples[20]=&texture;
  game.samples[5]=&material;
  R7NativeStockSamplerIdentity stock;bool dirty=false;
  auto draw=[](){return S_OK;};
  assert(R7ExecuteSceneSamplerDraw(&game,0,draw,dirty,false,nullptr,nullptr,0,nullptr,&stock)==S_OK&&!dirty&&stock.Captured());
  if(fault==1)for(auto& e:ExternalAtomicCandidates.sharedSamples)if(e.surface==&aux)++e.revision;
  if(fault==2)++ExternalAtomicCandidates.sceneCopies[0].serial;
  static unsigned mode;mode=fault;
  if(fault>=3)onTextureFinalRelease=+[](IDirect3DBaseTexture9* p){
   if(p!=&material)return;
   onTextureFinalRelease=nullptr;
   if(mode==3){for(auto& e:ExternalAtomicCandidates.sharedSamples)if(e.surface==&aux)++e.revision;}
   else if(mode==4)++ExternalAtomicCandidates.sceneCopies[0].serial;
   else if(mode==5)texture.wrongDevice=true;
   else if(mode==6)++aux.textureId;
   else if(mode==7)privateTextures[0].level=&aux;
   else if(mode==8)game.rt[3]=&aux;
  };
  stock.Finish();
  assert(!stock.Captured()&&!material.refs&&ExternalAtomicReplayEpoch==(fault?0:PresentEpoch));
  assert(game.samples[0]==&texture&&game.samples[1]==&secondTexture&&game.samples[20]==&texture);
  onTextureFinalRelease=nullptr;reset();++cases;
 }
 // Two independent RTTs preserve distinct eye pixels and parent leases.
 reset();IDirect3DTexture9* sceneTex=nullptr;
 assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&sceneTex,nullptr)==S_OK);
 texture.usage=1;unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
 secondTexture.level=&unknown;secondTexture.usage=1;privateCreate=true;
 left.pixels=12;cl.pixels=22;right.pixels=32;cr.pixels=42;
 assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
 assert(StretchRectDest(&game,&right,nullptr,&unknown,nullptr,0)==S_OK);
 assert(privateAlloc==2&&privateCopies[0].pixels==22&&privateCopies[1].pixels==42);
 for(unsigned eye=0;eye<2;++eye){
  game.samples[0]=eye?&secondTexture:&texture;
  bool dirty=false;
  auto draw=[&](){assert(game.samples[0]==&privateTextures[eye]);return S_OK;};
  R7InvalidateSealedContent();
  assert(R7ExecuteSceneSamplerDraw(&game,eye,draw,dirty)==S_OK&&!dirty);
  assert(game.samples[0]==(eye?&secondTexture:&texture));++cases;
 }
 // Unsupported special sampler classes do not veto ordinary pixel draws.
 ExternalAtomicCandidates.sceneSamplerMask=0xffff;game.failSlot=20;
 game.samples[0]=&texture;
 bool dirty=false;auto pixel=[&](){assert(game.samples[0]==&privateTextures[0]);return S_OK;};
 assert(R7ExecuteSceneSamplerDraw(&game,0,pixel,dirty)==S_OK&&!dirty);++cases;
 // Generation retirement during a getter vetoes subsequent stock IO.
 game.onSample=[](){++ExternalAtomicCandidates.generation;};
 assert(R7ExecuteSceneSamplerDraw(&game,0,pixel,dirty)==E_FAIL&&dirty);++cases;
 // Same physical stock RTT is produced by alternating real eye copies.
 for(unsigned fault=0;fault<8;++fault){
  reset();IDirect3DTexture9* rtt=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&rtt,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;left.pixels=10;cl.pixels=20;right.pixels=30;cr.pixels=40;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  game.samples[0]=&texture;bool dirty=false;unsigned draws=0;
  auto leftDraw=[&](){++draws;assert(game.samples[0]==&privateTextures[0]);return S_OK;};
  auto rightDraw=[&](){++draws;assert(game.samples[0]==&privateTextures[1]);return S_OK;};
  assert(R7ExecuteSceneSamplerDraw(&game,0,leftDraw,dirty)==S_OK&&!dirty);
  if(fault==1)copyFail=3;
  if(fault==2)copyFail=4;
  if(fault==3)copyReentry=3;
  if(fault==4)copyReentry=4;
  RECT part{0,0,100,100};
  const auto hr=StretchRectDest(&game,&right,nullptr,&aux,fault==5?&part:nullptr,0);
  assert(hr==(fault==1?E_FAIL:S_OK));
  if(fault>=1&&fault<=5){assert(!ExternalAtomicReplayEpoch);assert(draws==1);++cases;continue;}
  assert(privateAlloc==2&&aux.pixels==30&&privateCopies[0].pixels==20&&privateCopies[1].pixels==40);
  assert(!ExternalAtomicCandidates.sceneCopies[0].epoch&&ExternalAtomicCandidates.sceneCopies[1].epoch==PresentEpoch);
  assert(R7ExecuteSceneSamplerDraw(&game,0,leftDraw,dirty)==E_FAIL&&!dirty&&draws==1);
  assert(R7ExecuteSceneSamplerDraw(&game,1,rightDraw,dirty)==S_OK&&!dirty&&draws==2);
  assert(game.samples[0]==&texture&&texture.refs==2);
  if(fault==6){
   assert(StretchRectDest(&game,&aux,nullptr,&right,nullptr,0)==S_OK&&ExternalAtomicReplayEpoch==PresentEpoch);
   assert(StretchRectDest(&game,&aux,nullptr,&left,nullptr,0)==S_OK&&!ExternalAtomicReplayEpoch);
  }else{
   left.pixels=50;cl.pixels=60;
   assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK&&privateAlloc==2);
   assert(!ExternalAtomicCandidates.sceneCopies[1].epoch);
   assert(R7ExecuteSceneSamplerDraw(&game,0,leftDraw,dirty)==S_OK&&!dirty&&privateCopies[0].pixels==60);
   assert(R7ExecuteSceneSamplerDraw(&game,1,rightDraw,dirty)==E_FAIL&&!dirty);
   if(fault==7){ExternalAtomicCandidates.sceneTransferInFlight=true;
     assert(R7ExecuteSceneSamplerDraw(&game,0,leftDraw,dirty)==E_FAIL&&!dirty);}
  }
  ++cases;
 }
 // Independently rendered mono RTT: full physical clear -> static raster
 // -> unbind -> two private draws using unchanged stock texture.
 for(unsigned fault=0;fault<13;++fault){
  reset();IDirect3DTexture9* rtt=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&rtt,nullptr)==S_OK);
  texture.usage=1;game.rt[0]=TrackedRenderTarget=&aux;
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[]{aux.pixels=100;return S_OK;})==S_OK);
  if(fault==1||fault==2||fault==3)game.depth=&ld;
  if(fault==12)game.depth=TrackedDepthStencil=&auxZ;
  if(fault==1)game.z=1;
  if(fault==2)game.stencil=1;
  if(fault==3)game.depthFail=true;
  if(fault==4)material.usage=1;
  game.samples[0]=&material;
  auto draw=[](){++aux.pixels;return S_OK;};
  assert(R7ExecuteAuxiliaryRaster(&game,draw,false)==S_OK);
  game.depth=TrackedDepthStencil=nullptr;game.depthFail=false;
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=TrackedRenderTarget=&left;return S_OK;})==S_OK);
  game.samples[0]=&texture;bool dirty=false;unsigned draws=0;
  if(fault==5)++aux.textureId;
  if(fault==6)game.rt[1]=&aux;
  if(fault==7){RECT part{};assert(ColorFillDest(&game,&aux,&part,2)==S_OK);}
  if(fault==8)assert(R7AuxiliaryTextureUpdateDest(&game,&texture,&texture)==E_FAIL);
  if(fault==9){assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=TrackedRenderTarget=&aux;return S_OK;})==S_OK);game.rt[0]=TrackedRenderTarget=&left;}
  if(fault==10)++PresentEpoch,ExternalAtomicReplayEpoch=PresentEpoch;
  if(fault==11){secondTexture.usage=1;secondTexture.level=&unknown;game.samples[0]=&secondTexture;}
  auto consume=[&](){++draws;assert(game.samples[0]==&texture&&aux.pixels==101);return S_OK;};
  bool expect=fault==0||fault==12;
  for(unsigned eye=0;eye<2;++eye){
   R7InvalidateSealedContent();
   assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==(expect?S_OK:E_FAIL)&&!dirty);
  }
  assert(draws==(expect?2u:0u)&&!game.sets&&!texture.refs&&!aux.refs);++cases;
 }
 // Physical draw callbacks may change unrelated sampler bindings even
 // without replacement, on failure, or during a failed SetTexture.
 for(unsigned fault=0;fault<7;++fault){
  reset();game.samples[4]=&material;bool dirty=false;unsigned draws=0;
  if(fault>=4){
   IDirect3DTexture9* rtt=nullptr;
   assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&rtt,nullptr)==S_OK);
   texture.usage=1;privateCreate=true;
   assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
   game.samples[0]=&texture;
  }
  if(fault==2)game.failSet=1;
  if(fault==3)game.skipSet=1;
  if(fault==5){game.failSet=1;game.onSet=[](){
   if(game.sets==1)game.samples[4]=&secondTexture;
  };}
  if(fault==6)game.skipSet=2;
  auto draw=[&](){++draws;game.samples[4]=&secondTexture;
   return fault==1?E_FAIL:S_OK;};
  assert(R7ExecuteSceneSamplerDraw(&game,0,draw,dirty)==E_FAIL);
  assert(draws==unsigned(fault!=5));
  assert(dirty==(fault==2||fault==3||fault==6));
  if(fault!=3)assert(game.samples[4]==&material);
  if(fault>=4&&fault!=6)assert(game.samples[0]==&texture);
  assert(!material.refs&&!secondTexture.refs);
  ++cases;
 }
 // Two actual mono producers with a chained sampler dependency.
 for(unsigned fault=0;fault<9;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.usage=1;secondTexture.level=&unknown;
  assert(ColorFillDest(&game,&aux,nullptr,10)==S_OK);
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=TrackedRenderTarget=&unknown;return S_OK;})==S_OK);
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[]{unknown.pixels=1;return S_OK;})==S_OK);
  game.samples[0]=&texture;
  if(fault==1)++aux.textureId;
  if(fault==2)game.samples[0]=&secondTexture;
  if(fault==3)game.depth=&ld,game.z=1;
  auto raster=[](){unknown.pixels=20;return S_OK;};
  assert(R7ExecuteAuxiliaryRaster(&game,raster,false)==S_OK);
  game.depth=nullptr;game.z=0;
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=TrackedRenderTarget=&left;return S_OK;})==S_OK);
  game.samples[0]=&texture;game.samples[1]=&secondTexture;
  if(fault==4){RECT partial{};assert(ColorFillDest(&game,&aux,&partial,99)==S_OK);}
  if(fault==5){RECT partial{};assert(ColorFillDest(&game,&unknown,&partial,99)==S_OK);}
  if(fault==6){assert(R7AuxiliaryTextureUpdateDest(&game,&texture,&texture)==E_FAIL);}
  if(fault==7){assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{return S_OK;})==S_OK);}
  if(fault==8){assert(StretchRectDest(&game,&aux,nullptr,&unknown,nullptr,0)==S_OK&&unknown.pixels==10);}
  bool dirty=false;unsigned draws=0;
  auto consume=[&](){++draws;assert(game.samples[0]==&texture&&game.samples[1]==&secondTexture);return S_OK;};
  const bool both=fault==0||fault==7||fault==8;
  assert(R7ExecuteSceneSamplerDraw(&game,0,consume,dirty)==(both?S_OK:E_FAIL)&&!dirty);
  // Mutation of one source never retroactively mutates a completed independent result.
  game.samples[0]=nullptr;
  const bool second=both||fault==4||fault==6;
  auto secondOnly=[&](){++draws;assert(game.samples[1]==&secondTexture);return S_OK;};
  assert(R7ExecuteSceneSamplerDraw(&game,1,secondOnly,dirty)==(second?S_OK:E_FAIL)&&!dirty);
  assert(draws==unsigned(both)+unsigned(second)&&!texture.refs&&!secondTexture.refs);++cases;
 }
 // A known upload destination only invalidates that producer. An
 // ordinary static texture upload does not touch either RTT; unknown
 // resource metadata and reentrant writes must clear all receipts.
 for(unsigned fault=0;fault<6;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;
  assert(ColorFillDest(&game,&aux,nullptr,13)==S_OK);
  assert(ColorFillDest(&game,&unknown,nullptr,23)==S_OK);
  auto* target=fault==0?&material:fault==1?&texture:fault==2?&secondTexture:&texture;
  if(fault==3)target->descFail=true;
  if(fault==4)target->getFail=true;
  if(fault==5){uploadReentry=true;nestedUpload=[](){ColorFillDest(&game,&unknown,nullptr,55);};}
  assert(R7AuxiliaryTextureUpdateDest(&game,&material,target)==E_FAIL);
  bool dirty=false;auto draw=[](){return S_OK;};
  game.samples[0]=&texture;
  assert(R7ExecuteSceneSamplerDraw(&game,0,draw,dirty)==((fault==0||fault==2)?S_OK:E_FAIL)&&!dirty);
  game.samples[0]=&secondTexture;
  assert(R7ExecuteSceneSamplerDraw(&game,1,draw,dirty)==((fault==0||fault==1)?S_OK:E_FAIL)&&!dirty);
  assert(!texture.refs&&!secondTexture.refs&&!aux.refs&&!unknown.refs);++cases;
 }
 // Real full color+depth/stencil initialization; only the retained
 // physical depth identity can feed an independent producer.
 for(unsigned fault=0;fault<9;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;auxZ.desc.Usage=2;auxZ.desc.Format=D3DFMT_D24S8;
  auxZ2.desc=auxZ.desc;depthTagged=fault!=1;
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=&auxZ;game.z=1;game.stencil=1;
  if(fault==2)auxZ.desc.Width=900;
  if(fault==3)auxZ.desc.Format=99;
  if(fault==4)game.depth=&ld;
  DWORD flags=1|2|(fault==5?0u:4u);
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,flags,[&](){aux.pixels=10;if(fault==6)game.depth=&auxZ2;return S_OK;})==S_OK);
  if(fault==7)game.depth=&auxZ2;
  if(fault==8)R7InvalidateSealedContent();
  auto raster=[](){aux.pixels=21;return S_OK;};
  assert(R7ExecuteAuxiliaryRaster(&game,raster,false)==S_OK);
  game.depth=TrackedDepthStencil=nullptr;
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=TrackedRenderTarget=&left;return S_OK;})==S_OK);
  game.samples[0]=&texture;bool dirty=false;unsigned draws=0;
  auto consume=[&](){++draws;assert(aux.pixels==21);return S_OK;};
  assert(R7ExecuteSceneSamplerDraw(&game,0,consume,dirty)==(fault?E_FAIL:S_OK)&&!dirty);
  assert(draws==unsigned(!fault)&&!auxZ.refs&&!auxZ2.refs);++cases;
 }
 // Two distinct scene-derived textures from the SAME eye survive and
 // substitute independently, including a duplicate sampler and restore failure.
 for(unsigned fault=0;fault<4;++fault){
  reset();IDirect3DTexture9* firstScene=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&firstScene,nullptr)==S_OK);
  texture.usage=1;unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;privateCreate=true;
  left.pixels=12;cl.pixels=22;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  left.pixels=13;cl.pixels=23;
  assert(StretchRectDest(&game,&left,nullptr,&unknown,nullptr,0)==S_OK);
  assert(privateAlloc==2&&privateCopies[0].pixels==22&&privateCopies[1].pixels==23);
  assert(ExternalAtomicCandidates.sceneCopies[0].stock==&aux&&ExternalAtomicCandidates.sceneCopies[2].stock==&unknown);
  if(fault==0){
   assert(StretchRectDest(&game,&aux,nullptr,&left,nullptr,0)==S_OK&&cl.pixels==22);
   assert(StretchRectDest(&game,&unknown,nullptr,&left,nullptr,0)==S_OK&&cl.pixels==23);
  }
  game.samples[0]=&texture;game.samples[1]=&secondTexture;game.samples[20]=&secondTexture;
  if(fault==2)++unknown.textureId;
  if(fault==3)game.failSet=2;
  bool dirty=false;unsigned draws=0;
  auto draw=[&](){++draws;assert(game.samples[0]==&privateTextures[0]&&game.samples[1]==&privateTextures[1]&&game.samples[20]==&privateTextures[1]);return S_OK;};
  assert(R7ExecuteSceneSamplerDraw(&game,fault==1?1u:0u,draw,dirty)==(fault?E_FAIL:S_OK));
  assert(draws==unsigned(!fault)&&!dirty);
  assert(game.samples[0]==&texture&&game.samples[1]==&secondTexture&&game.samples[20]==&secondTexture);
  ++cases;
 }
 // Same-eye scene RTT graph: physical copy, private copy, downstream
 // sampler and explicit composite; unsupported inputs must remain stock-only.
 for(unsigned fault=0;fault<9;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;privateCreate=true;
  left.pixels=14;cl.pixels=24;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  if(fault==1)++aux.textureId;
  if(fault==2)++R7CandidateBoundarySerial;
  if(fault==3)copyFail=3;
  if(fault==4)copyFail=4;
  if(fault==5)copyReentry=4;
  if(fault==6)game.rt[0]=&aux;
  if(fault==7)game.rt[1]=&unknown;
  RECT partial{0,0,100,100};
  assert(StretchRectDest(&game,&aux,nullptr,&unknown,fault==8?&partial:nullptr,0)==(fault==3?E_FAIL:S_OK));
  if(fault){assert(!ExternalAtomicReplayEpoch);++cases;continue;}
  assert(unknown.pixels==14&&privateCopies[1].pixels==24&&privateAlloc==2&&copies==4);
  assert(ExternalAtomicReplayEpoch==PresentEpoch);
  game.samples[0]=&texture;game.samples[1]=&secondTexture;
  bool dirty=false;auto draw=[&](){assert(game.samples[0]==&privateTextures[0]&&game.samples[1]==&privateTextures[1]);return S_OK;};
  assert(R7ExecuteSceneSamplerDraw(&game,0,draw,dirty)==S_OK&&!dirty);
  assert(game.samples[0]==&texture&&game.samples[1]==&secondTexture);
  assert(StretchRectDest(&game,&unknown,nullptr,&left,nullptr,0)==S_OK&&cl.pixels==24);
  assert(StretchRectDest(&game,&aux,nullptr,&left,nullptr,0)==S_OK&&cl.pixels==24);
  ++cases;
 }
 // Actual scene RTT raster/Clear transaction: stock and private pixels,
 // actual RT0/viewport/scissor and sampler restoration, no-depth only.
 for(unsigned fault=0;fault<15;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;privateCreate=true;
  left.pixels=14;cl.pixels=24;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  left.pixels=15;cl.pixels=25;
  assert(StretchRectDest(&game,&left,nullptr,&unknown,nullptr,0)==S_OK);
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=TrackedRenderTarget=&unknown;return S_OK;})==S_OK);
  game.vp={2,3,700,500};game.clip={4,5,600,400};
  game.samples[0]=&texture;TrackedDepthStencil=nullptr;
  if(fault==1)game.failBind=1;
  if(fault==2)game.failBind=2;
  if(fault==3)game.skipBind=1;
  if(fault==4)game.failSet=1;
  if(fault==5)game.samples[0]=&secondTexture;
  if(fault==6)game.depth=&auxZ;
  if(fault==7)game.rt[1]=&aux;
  if(fault==8)ActiveOcclusionQueries=1;
  if(fault==9)++unknown.textureId;
  if(fault==10)game.failViewport=2;
  bool dirty=false;HRESULT result=E_FAIL;unsigned original=0,replay=0;
  auto raster=[&](){
   if(game.rt[0]==&privateCopies[1]){++replay;assert(InternalStereoPass);if(fault!=11)assert(game.samples[0]==&privateTextures[0]);game.rt[0]->pixels+=privateCopies[0].pixels;if(fault==12){game.rt[1]=&aux;game.depth=&auxZ;}if(fault==13){++R7CandidateBoundarySerial;ExternalAtomicReplayEpoch=0;}if(fault==14)++ExternalAtomicCandidates.generation;}
   else{++original;assert(game.rt[0]==&unknown&&!InternalStereoPass);game.rt[0]->pixels+=aux.pixels;}
   return S_OK;
  };
  bool handled=R7TrySceneAuxiliaryRaster(&game,raster,fault==11,result,dirty);
  if(fault>=6&&fault<=9&&fault!=7){assert(!handled&&!dirty&&!original&&!replay);TrackedDepthStencil=&ld;++cases;continue;}
  assert(handled);
  if(fault==2||fault==10||fault==14){assert(dirty&&result==E_FAIL&&!original);if(fault!=14)assert(!ExternalAtomicReplayEpoch);}
  else if(fault==13){assert(!dirty&&result==E_FAIL&&!original&&replay==1&&!ExternalAtomicReplayEpoch);}
  else{assert(!dirty&&result==S_OK&&original==1);assert(game.rt[0]==&unknown&&game.samples[0]==(fault==5?&secondTexture:&texture));
   assert(game.vp.X==2&&game.clip.left==4);
   if(fault==0||fault==11){
    assert(replay==1&&unknown.pixels==29&&privateCopies[1].pixels==49&&ExternalAtomicReplayEpoch==PresentEpoch);
    assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=TrackedRenderTarget=&left;return S_OK;})==S_OK);
    assert(StretchRectDest(&game,&unknown,nullptr,&left,nullptr,0)==S_OK&&cl.pixels==49);
   }else if(fault==7){assert(!replay&&!ExternalAtomicReplayEpoch&&game.rt[1]==&aux&&!game.depth);}
   else if(fault==12){assert(replay==1&&!ExternalAtomicReplayEpoch&&!game.rt[1]&&!game.depth);}
   else assert(!replay&&!ExternalAtomicReplayEpoch);
  }
  TrackedDepthStencil=&ld;++cases;
 }
 // Private depth is initialized only by a physically complete clear;
 // keep exact content across successive raster operations and release leases.
 for(unsigned fault=0;fault<14;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;left.pixels=11;cl.pixels=21;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=&auxZ;
  auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;
  game.vp={};game.clip={};
  if(fault==1)depthTagged=false;
  if(fault==2)game.vp.Width=700;
  if(fault==3)game.clip.right=700;
  if(fault==4)game.failDepthCreate=true;
  if(fault==5)game.aliasDepth=true;
  if(fault==6)game.badDepthDesc=true;
  if(fault==7)game.failDepthBind=2;
  if(fault==8)game.failDepthBind=4;
  bool dirty=false;HRESULT hr=E_FAIL;unsigned stock=0,replay=0;
  auto clear=[&](){if(InternalStereoPass){++replay;assert(game.rt[0]==&privateCopies[0]&&game.depth==&privateZ[0]);}
    else{++stock;assert(game.rt[0]==&aux&&game.depth==&auxZ);}game.depth->pixels=10;return S_OK;};
  const bool handled=R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,fault==9?3u:7u,fault!=10);
  if((fault>=1&&fault<=6)||fault==9||fault==10){assert(!handled&&!dirty&&!stock&&!replay);TrackedDepthStencil=&ld;++cases;continue;}
  assert(handled);
  if(fault==7){assert(!dirty&&hr==S_OK&&stock==1&&!replay&&!ExternalAtomicReplayEpoch);}
  else if(fault==8){assert(dirty&&hr==E_FAIL&&!stock&&replay==1&&!ExternalAtomicReplayEpoch);}
  else{
    assert(!dirty&&hr==S_OK&&stock==1&&replay==1&&game.depthCreates==1);
    auto& c=ExternalAtomicCandidates.sceneCopies[0];
    assert(c.stockDepth==&auxZ&&c.mirrorDepth==&privateZ[0]&&c.depthSerial==R7AuxiliaryContentSerial);
    auto draw=[&](){assert(game.depth==(InternalStereoPass?&privateZ[0]:&auxZ));++game.depth->pixels;return S_OK;};
    if(fault==11)R7InvalidateSealedContent();
    if(fault==12){game.depth=TrackedDepthStencil=&auxZ2;auxZ2.desc=auxZ.desc;}
    if(fault==13)++R7CandidateBoundarySerial;
    const bool next=R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty);
    assert(next==(fault==0));
    if(fault==0){assert(hr==S_OK&&!dirty&&game.depthCreates==1&&auxZ.pixels==11&&privateZ[0].pixels==11);
      assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty)&&auxZ.pixels==12&&privateZ[0].pixels==12);
      assert(c.depthSerial==R7AuxiliaryContentSerial&&auxZ.refs==1&&privateZ[0].refs==1);}
  }
  TrackedDepthStencil=&ld;reset();assert(!auxZ.refs&&!privateZ[0].refs);++cases;
 }
 // Same-eye retained depth moves across verified RT0 binds without a
 // second Clear/allocation; different eye, stale serial, or failed raster
 // never publishes the transferred lease.
 for(unsigned fault=0;fault<8;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;left.pixels=11;cl.pixels=21;right.pixels=12;cr.pixels=22;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;
  assert(StretchRectDest(&game,fault==1?&right:&left,nullptr,&unknown,nullptr,0)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=&auxZ;
  auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;
  bool dirty=false;HRESULT hr=E_FAIL;
  auto clear=[](){game.depth->pixels=10;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true)&&!dirty&&hr==S_OK);
  auto& a=ExternalAtomicCandidates.sceneCopies[0];
  auto& b=ExternalAtomicCandidates.sceneCopies[fault==1?1:2];
  assert(a.depthSerial==R7AuxiliaryContentSerial&&game.depthCreates==1);
  auto bind=[&](IDirect3DSurface9* rt){
   return R7ExecuteAuxiliaryTargetBind(&game,0,[&](){game.rt[0]=TrackedRenderTarget=rt;return S_OK;},rt,true);
  };
  assert(bind(&unknown)==S_OK);
  if(fault==2)R7InvalidateSealedContent();
  if(fault==3)depthTagged=false;
  if(fault==4){game.depth=TrackedDepthStencil=&auxZ2;auxZ2.desc=auxZ.desc;}
  unsigned stock=0,replay=0;
  auto draw=[&](){
   if(InternalStereoPass){++replay;assert(game.depth==&privateZ[0]);}
   else{++stock;assert(game.depth==&auxZ);}
   ++game.depth->pixels;
   return (fault==5&&InternalStereoPass)||(fault==6&&!InternalStereoPass)?E_FAIL:S_OK;
  };
  const bool handled=R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty);
  if(fault>=1&&fault<=4){assert(!handled&&!dirty&&!stock&&!replay&&!b.depthSerial);}
  else if(fault==5||fault==6){
   assert(handled&&!dirty&&stock==1&&replay==1&&!ExternalAtomicReplayEpoch);
   assert(a.stockDepth==&auxZ&&!b.stockDepth&&!b.depthSerial);
  }else{
   assert(handled&&!dirty&&hr==S_OK&&stock==1&&replay==1&&game.depthCreates==1);
   assert(!a.stockDepth&&!a.mirrorDepth&&!a.depthSerial&&b.stockDepth==&auxZ&&
       b.mirrorDepth==&privateZ[0]&&b.depthSerial==R7AuxiliaryContentSerial);
   assert(auxZ.refs==1&&privateZ[0].refs==1&&auxZ.pixels==11&&privateZ[0].pixels==11);
   if(fault==7){
    assert(bind(&aux)==S_OK);
    assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty)&&!dirty&&hr==S_OK);
    assert(!b.stockDepth&&!b.depthSerial&&a.stockDepth==&auxZ&&a.depthSerial==R7AuxiliaryContentSerial);
    assert(stock==2&&replay==2&&game.depthCreates==1&&auxZ.pixels==12&&privateZ[0].pixels==12);
   }
  }
  TrackedDepthStencil=&ld;reset();assert(!auxZ.refs&&!privateZ[0].refs);++cases;
 }
 // Sparse MRT graph transitions retain one depth lease only when every
 // actual output remains a known same-eye producer.
 for(unsigned fault=0;fault<8;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;left.pixels=11;cl.pixels=21;right.pixels=12;cr.pixels=22;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;
  assert(StretchRectDest(&game,&left,nullptr,&unknown,nullptr,0)==S_OK);
  assert(StretchRectDest(&game,fault==1?&right:&left,nullptr,&third,nullptr,0)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=&auxZ;
  auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;
  bool dirty=false;HRESULT hr=E_FAIL;
  auto clear=[](){game.depth->pixels=20;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true)&&!dirty&&hr==S_OK);
  auto& a=ExternalAtomicCandidates.sceneCopies[0];
  auto& b=ExternalAtomicCandidates.sceneCopies[2];
  assert(a.depthSerial==R7AuxiliaryContentSerial);
  auto bind=[&](unsigned slot,IDirect3DSurface9* rt,bool inject=false){
   return R7ExecuteAuxiliaryTargetBind(&game,slot,[&](){
    if(!inject||fault!=4){game.rt[slot]=rt;if(!slot)TrackedRenderTarget=rt;}
    if(inject&&fault==3)game.rt[1]=&fourth;
    if(inject&&fault==5)++R7AuxiliaryContentSerial;
    return inject&&fault==6?E_FAIL:S_OK;
   },rt,true);
  };
  assert(bind(2,&unknown)==S_OK&&a.depthSerial==R7AuxiliaryContentSerial);
  auto* next=fault==2?&fourth:&third;
  const auto h=bind(3,next,true);
  assert(h==(fault==6?E_FAIL:S_OK));
  if(fault>=1&&fault<=6){
   assert(a.depthSerial!=R7AuxiliaryContentSerial&&!b.depthSerial);
  }else{
   assert(a.depthSerial==R7AuxiliaryContentSerial);
   assert(bind(2,nullptr)==S_OK&&a.depthSerial==R7AuxiliaryContentSerial);
   if(fault==7){assert(bind(0,&unknown)==S_OK&&a.depthSerial==R7AuxiliaryContentSerial);}
   unsigned stock=0,replay=0;
   auto draw=[&](){
    if(InternalStereoPass){
     ++replay;assert(game.rt[0]==&privateCopies[fault==7?1:0]&&game.rt[3]==&privateCopies[2]&&game.depth==&privateZ[0]);
    }else{++stock;assert(game.rt[0]==(fault==7?&unknown:&aux)&&game.rt[3]==&third&&game.depth==&auxZ);}
    assert(!game.rt[1]&&!game.rt[2]);++game.depth->pixels;return S_OK;
   };
   assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty)&&!dirty&&hr==S_OK);
   assert(stock==1&&replay==1&&game.depthCreates==1&&auxZ.pixels==21&&privateZ[0].pixels==21);
   assert((fault==7?b:a).depthSerial==R7AuxiliaryContentSerial);
   assert(bind(3,nullptr)==S_OK&&(fault==7?b:a).depthSerial==R7AuxiliaryContentSerial);
  }
  TrackedDepthStencil=&ld;reset();assert(!auxZ.refs&&!privateZ[0].refs);++cases;
 }
 // A new same-eye color RTT (including a sparse fresh secondary)
 // can be cleared without clearing an already-current retained depth.
 for(unsigned fault=0;fault<14;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;left.pixels=11;cl.pixels=21;right.pixels=12;cr.pixels=22;
  const bool rightEye=fault==10;
  assert(StretchRectDest(&game,rightEye?&right:&left,nullptr,&aux,nullptr,0)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=&auxZ;
  auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;
  bool dirty=false;HRESULT hr=E_FAIL;
  auto clear=[](){game.depth->pixels=30;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true)&&!dirty&&hr==S_OK);
  auto& a=ExternalAtomicCandidates.sceneCopies[rightEye?1:0];
  auto& b=ExternalAtomicCandidates.sceneCopies[rightEye?3:2];
  unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=TrackedRenderTarget=&unknown;return S_OK;},&unknown,true)==S_OK);
  assert(a.depthSerial==R7AuxiliaryContentSerial);
  if(fault==12)game.samples[0]=&texture;
  if(fault==13){
   // Inject an actual opposite-eye scene sample with matching provenance.
   third.textureParent=true;thirdTexture.level=&third;thirdTexture.usage=1;
   auto& other=ExternalAtomicCandidates.sceneCopies[1];
   other.stock=&third;third.AddRef();other.mirror=&privateCopies[3];privateCopies[3].AddRef();
   other.stockTexture=&thirdTexture;thirdTexture.AddRef();other.mirrorTexture=&privateTextures[3];privateTextures[3].AddRef();
   other.id=third.textureId;other.epoch=PresentEpoch;other.boundary=R7CandidateBoundarySerial;
   game.samples[0]=&thirdTexture;
  }
  if(fault==1)R7InvalidateSealedContent();
  if(fault==2)depthTagged=false;
  if(fault==3)unknown.textureId=0;
  if(fault==4)game.vp.Width=700;
  if(fault==5)game.samples[0]=&privateTextures[0];
  if(fault==6)createFail=true;
  if(fault==9||fault==11)game.rt[3]=&third;
  if(fault==11)third.textureId=0;
  unsigned stock=0,replay=0;
  auto colorClear=[&](){
   if(InternalStereoPass){++replay;assert(game.rt[0]==&privateCopies[1]&&game.depth==&privateZ[0]);
    if(fault==9)assert(game.rt[3]==&privateCopies[2]);}
   else{++stock;assert(game.rt[0]==&unknown&&game.depth==&auxZ);}
   game.rt[0]->pixels=40;if(game.rt[3])game.rt[3]->pixels=41;
   return (fault==7&&InternalStereoPass)||(fault==8&&!InternalStereoPass)?E_FAIL:S_OK;
  };
  const bool handled=R7TrySceneAuxiliaryRaster(&game,colorClear,true,hr,dirty,1,true);
  if((fault>=1&&fault<=6)||fault==11||fault==13){
   assert(!handled&&!dirty&&!stock&&!replay&&!b.stock);
  }else if(fault==7||fault==8){
   assert(handled&&!dirty&&stock==1&&replay==1&&!ExternalAtomicReplayEpoch&&!b.stock&&a.stockDepth==&auxZ);
  }else{
   assert(handled&&!dirty&&hr==S_OK&&stock==1&&replay==1&&game.depthCreates==1);
   assert(!a.stockDepth&&!a.depthSerial&&b.stock==&unknown&&b.stockDepth==&auxZ&&
      b.mirrorDepth==&privateZ[0]&&b.depthSerial==R7AuxiliaryContentSerial);
   assert(auxZ.pixels==30&&privateZ[0].pixels==30&&auxZ.refs==1&&privateZ[0].refs==1);
   auto draw=[](){++game.depth->pixels;return S_OK;};
   assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty)&&!dirty&&hr==S_OK);
   assert(auxZ.pixels==31&&privateZ[0].pixels==31&&game.depthCreates==1);
  }
  TrackedDepthStencil=&ld;reset();assert(!auxZ.refs&&!privateZ[0].refs);++cases;
 }
 // Production bind sequence builds fresh MRT graphs one slot at a time.
 // Only retained depth is carried; the first full Clear creates color.
 for(unsigned fault=0;fault<12;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;left.pixels=11;cl.pixels=21;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=&auxZ;
  auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;
  bool dirty=false;HRESULT hr=E_FAIL;
  auto clear=[](){game.depth->pixels=31;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true)&&!dirty);
  auto& a=ExternalAtomicCandidates.sceneCopies[0];
  unknown.textureParent=third.textureParent=fourth.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;fourthTexture.level=&fourth;
  secondTexture.usage=thirdTexture.usage=fourthTexture.usage=1;
  auto bind=[&](unsigned slot,IDirect3DSurface9* rt,bool inject=false){
   return R7ExecuteAuxiliaryTargetBind(&game,slot,[&](){
    if(!inject||fault!=4){game.rt[slot]=rt;if(!slot)TrackedRenderTarget=rt;}
    if(inject&&fault==5)game.rt[1]=&aux;
    if(inject&&fault==6)++R7AuxiliaryContentSerial;
    return inject&&fault==7?E_FAIL:S_OK;
   },rt,true);
  };
  assert(bind(0,&unknown)==S_OK&&a.depthSerial==R7AuxiliaryContentSerial);
  assert(bind(2,&third)==S_OK&&a.depthSerial==R7AuxiliaryContentSerial);
  if(fault==1)fourth.textureId=0;
  if(fault==2)fourth.desc.Usage=0;
  if(fault==3)fourth.desc.MultiSampleType=1;
  assert(bind(3,&fourth,true)==(fault==7?E_FAIL:S_OK));
  if(fault>=1&&fault<=7){assert(a.depthSerial!=R7AuxiliaryContentSerial);}
  else{
   assert(a.depthSerial==R7AuxiliaryContentSerial);
   if(fault==8){assert(bind(2,nullptr)==S_OK&&a.depthSerial==R7AuxiliaryContentSerial);}
   if(fault==9){assert(bind(2,&fourth)==S_OK&&a.depthSerial!=R7AuxiliaryContentSerial);}
   if(fault==10){
    assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ,true,[]{return S_OK;})==S_OK);
    assert(a.depthSerial==R7AuxiliaryContentSerial);
   }
   if(fault==11)R7InvalidateSealedContent();
   unsigned stock=0,replay=0;
   auto color=[&](){
    if(InternalStereoPass){++replay;assert(game.rt[0]==&privateCopies[1]&&game.rt[3]&&game.depth==&privateZ[0]);}
    else{++stock;assert(game.rt[0]==&unknown&&game.rt[3]==&fourth&&game.depth==&auxZ);}
    game.rt[0]->pixels=42;if(game.rt[2])game.rt[2]->pixels=43;game.rt[3]->pixels=44;return S_OK;
   };
   auto& b=ExternalAtomicCandidates.sceneCopies[2];
   if(fault==9||fault==11){
    assert(!R7TrySceneAuxiliaryRaster(&game,color,true,hr,dirty,1,true)&&!dirty&&!b.stock&&!stock&&!replay);
   }else{
    assert(R7TrySceneAuxiliaryRaster(&game,color,true,hr,dirty,1,true)&&!dirty&&hr==S_OK);
    assert(stock==1&&replay==1&&game.depthCreates==1&&b.stock==&unknown&&b.stockDepth==&auxZ&&
      b.depthSerial==R7AuxiliaryContentSerial&&!a.stockDepth&&auxZ.pixels==31&&privateZ[0].pixels==31);
   }
  }
  TrackedDepthStencil=&ld;reset();assert(!auxZ.refs&&!privateZ[0].refs);++cases;
 }
 // After an immediate private allocation decline, a deferred full
 // stock color Clear keeps the old depth lease and seeds on first raster.
 for(unsigned iteration=0;iteration<48;++iteration){
  const unsigned fault=iteration%24;const bool intz=iteration>=24;
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;
  if(intz)assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&first,nullptr)==S_OK);
  privateCreate=true;left.pixels=11;cl.pixels=21;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=&auxZ;
  if(!intz){auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;}
  bool dirty=false;HRESULT hr=E_FAIL;
  auto clear=[](){game.depth->pixels=32;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true)&&!dirty);
  auto& a=ExternalAtomicCandidates.sceneCopies[0];
  auto& b=ExternalAtomicCandidates.sceneCopies[2];
  unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;
  auto bind=[&](unsigned slot,IDirect3DSurface9* rt){
   return R7ExecuteAuxiliaryTargetBind(&game,slot,[&](){
    game.rt[slot]=rt;if(!slot)TrackedRenderTarget=rt;return S_OK;
   },rt,true);
  };
  assert(bind(0,&unknown)==S_OK);
  const bool mrt=fault==9||fault==10||(fault>=14&&fault<=17);
  if(mrt)assert(bind(3,&third)==S_OK);
  assert(a.depthSerial==R7AuxiliaryContentSerial);
  static unsigned privateClears;static bool detachedZ,freshZ;static IDirect3DSurface9* seedZ;
  privateClears=0;detachedZ=fault==18;freshZ=fault>=20;seedZ=detachedZ?nullptr:&privateZ[0];
  // The mock's INTZ texture and standalone Z allocators share privateZ[].
  // Use a distinct standalone slot when INTZ already owns privateZ[0].
  if(freshZ){seedZ=&privateZ[1];if(intz)game.depthCreateOffset=1;}
  auto seed=+[](IDirect3DDevice9* d,DWORD flags,D3DCOLOR c,float,DWORD)->HRESULT{
   assert(InternalStereoPass&&flags==(freshZ?7u:1u)&&d->depth==seedZ&&c==50);
   ++privateClears;for(auto* rt:d->rt)if(rt)rt->pixels=c;if(freshZ)d->depth->pixels=41;return S_OK;
  };
  unsigned stockClears=0;
  auto stockClear=[&](){++stockClears;assert(!InternalStereoPass&&game.depth==&auxZ);
   for(auto* rt:game.rt)if(rt)rt->pixels=50;
   if(fault==6)++R7AuxiliaryContentSerial;
   if(fault==7)game.rt[1]=&fourth;
   return fault==5?E_FAIL:S_OK;
  };
  createFail=true;cleanPrivateAllocationFailure=fault!=22;
  if(fault==23)onPrivateTextureCreate=+[](){++R7AuxiliaryContentSerial;};
  assert(!R7TrySceneAuxiliaryRaster(&game,stockClear,true,hr,dirty,1,true)&&!dirty&&!stockClears);
  createFail=cleanPrivateAllocationFailure=false;onPrivateTextureCreate=nullptr;
  if(fault>=22){
   // A failed call returning a texture or changing the frame is not clean.
   assert(!ExternalAtomicReplayEpoch&&!b.stock&&!privateClears);
   assert(!R7TryDeferredRetainedColorClear(&game,0,nullptr,1,stockClear,hr,dirty,seed,50,1.f,0));
   assert(!stockClears);
   TrackedDepthStencil=&ld;reset();assert(!auxZ.refs&&!privateZ[0].refs&&!depthTexture.refs&&!privateDepthTextures[0].refs);++cases;continue;
  }
  assert(ExternalAtomicReplayEpoch==PresentEpoch&&a.depthSerial==R7AuxiliaryContentSerial);
  if(fault==1)R7InvalidateSealedContent();
  if(fault==2)unknown.textureId=0;
  if(fault==3)game.vp.Width=700;
  if(fault==12)ActiveOcclusionQueries=1;
  if(fault==13)FrameStereoIncomplete=true;
  D3DRECT rect{};
  const bool handled=R7TryDeferredRetainedColorClear(&game,fault==4?1u:0u,fault==4?&rect:nullptr,
    fault==11?3u:1u,stockClear,hr,dirty,seed,50,1.f,0);
  if((fault>=1&&fault<=4)||(fault>=11&&fault<=13)){
   assert(!handled&&!dirty&&!stockClears&&!privateClears&&!b.stock);
  }else if(fault>=5&&fault<=7){
   // A failed stock Clear or content serial change revokes the candidate
   // without inventing a restore failure. A silent physical MRT change
   // during that same stock call is instead a dirty graph: the caller must
   // retire the frame, never repeat the already executed stock Clear.
   assert(handled&&stockClears==1&&!ExternalAtomicReplayEpoch&&!b.stock&&!privateClears);
   assert(!R7AuxiliaryFill.Current()&&a.depthSerial!=R7AuxiliaryContentSerial);
   if(fault==7){
    assert(dirty&&hr==S_OK&&FrameStereoIncomplete&&FrameRightDrawFailed);
    assert(!RightDepthSynchronized&&!RightStencilSynchronized&&game.rt[1]==&fourth);
   }else{
    assert(!dirty&&hr==(fault==5?E_FAIL:S_OK));
   }
  }else{
   assert(handled&&!dirty&&hr==S_OK&&stockClears==1&&!privateClears&&
     R7AuxiliaryFill.Current()&&R7AuxiliaryFill.deferredDepthOwner==1&&a.depthSerial==R7AuxiliaryContentSerial);
   assert(!R7DeferredGraphHasMonoColor(R7AuxiliaryFill));
   assert(R7AuxiliaryFill.deferredDepthTextureId==(intz?auxZ.depthTextureId:0));
   if(fault==8)assert(bind(0,&unknown)==S_OK&&R7AuxiliaryFill.Current());
   if(fault==9)assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ,true,[]{return S_OK;})==S_OK&&R7AuxiliaryFill.Current());
   if(fault==10)assert(bind(3,&third)==S_OK&&R7AuxiliaryFill.Current());
   if(fault>=14&&fault<=17){
    auto h=R7ExecuteAuxiliaryTargetBind(&game,3,[&](){
     if(fault==15)return E_FAIL;
     game.rt[3]=nullptr;
     if(fault==16)game.rt[2]=&third;
     if(fault==17){if(intz)++auxZ.depthTextureId;else auxZ.desc.Format=D3DFMT_D16;}
     return S_OK;
    },nullptr,true);
    assert(h==(fault==15?E_FAIL:S_OK));
    if(fault==14)assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.deferredFlags==1&&
      R7AuxiliaryFill.deferredDepthOwner==1&&!R7AuxiliaryFill.deferredColors[3]);
    else assert(!R7AuxiliaryFill.Current());
   }
   if(fault==18){
    assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
    TrackedDepthStencil=nullptr;game.samples[0]=&texture;
    assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.deferredFlags==1&&!R7AuxiliaryFill.deferredDepthOwner);
   }
   if(fault==19){assert(bind(0,&third)==S_OK);assert(!R7AuxiliaryFill.Current());}
   if(freshZ){
    auxZ2.desc=auxZ.desc;auxZ2.desc.Format=D3DFMT_D24S8;depthTagged=true;
    assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ2,true,[]{game.depth=&auxZ2;return S_OK;})==S_OK);
    TrackedDepthStencil=&auxZ2;game.samples[0]=&texture;
    assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.deferredFlags==1&&!R7AuxiliaryFill.deferredDepthOwner);
    assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,2,[]{return S_OK;},seed,0,0.5f,0)==S_OK);
    if(fault==20)assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,4,[]{auxZ2.pixels=41;return S_OK;},seed,0,0.5f,41)==S_OK);
    else{
     auto reject=[](){assert(false);return E_FAIL;};
     assert(!R7TrySceneAuxiliaryRaster(&game,reject,false,hr,dirty)&&!dirty&&!privateClears);
     TrackedDepthStencil=&ld;reset();++cases;continue;
    }
    assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.deferredFlags==7);
   }
   if((fault>=15&&fault<=17)||fault==19){
    auto reject=[](){assert(false);return E_FAIL;};
    assert(!R7TrySceneAuxiliaryRaster(&game,reject,false,hr,dirty)&&!dirty&&!privateClears);
    TrackedDepthStencil=&ld;reset();++cases;continue;
   }
   unsigned stock=0,replay=0;
   auto draw=[&](){if(InternalStereoPass){++replay;assert(game.depth==seedZ);}
    else{++stock;assert(game.depth==(detachedZ?nullptr:freshZ?&auxZ2:&auxZ));}
    assert(game.rt[0]->pixels==50);if(game.depth)++game.depth->pixels;return S_OK;};
   assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty)&&!dirty&&hr==S_OK);
   assert(stock==1&&replay==1&&privateClears==1&&stockClears==1&&game.depthCreates==unsigned(!intz)+unsigned(freshZ)&&depthTextureAlloc==unsigned(intz));
   if(freshZ){assert(b.stockDepth==&auxZ2&&b.mirrorDepth==seedZ&&auxZ2.pixels==42&&seedZ->pixels==42);}
   else if(detachedZ){assert(!b.stockDepth&&!b.mirrorDepth&&auxZ.pixels==32&&privateZ[0].pixels==32);}
   else{
    assert(auxZ.pixels==33&&privateZ[0].pixels==33&&b.stockDepth==&auxZ&&!a.stockDepth);
    if(intz){assert(b.stockDepthTexture==&depthTexture&&b.mirrorDepthTexture==&privateDepthTextures[0]&&
      b.depthTextureEpoch==PresentEpoch&&!a.stockDepthTexture&&!a.depthTextureEpoch);}
   }
  }
  TrackedDepthStencil=&ld;reset();assert(!auxZ.refs&&!privateZ[0].refs&&!depthTexture.refs&&!privateDepthTextures[0].refs);++cases;
 }
 // Fresh scene-dependent output: actual clear establishes both images
 // before any sampler consumer, including retained depth when present.
 for(unsigned fault=0;fault<10;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;left.pixels=11;cl.pixels=21;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&unknown;game.samples[0]=&texture;
  TrackedDepthStencil=nullptr;
  if(fault==1){game.depth=TrackedDepthStencil=&auxZ;auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;}
  if(fault==2)game.samples[0]=nullptr;
  if(fault==3)game.samples[0]=&privateTextures[0];
  if(fault==4)++aux.textureId;
  if(fault==5)game.vp.Width=700;
  if(fault==6)createFail=true;
  if(fault==7)game.failBind=1;
  if(fault==8)game.failBind=2;
  bool dirty=false;HRESULT hr=E_FAIL;unsigned stock=0,replay=0;
  auto clear=[&](){if(InternalStereoPass){++replay;assert(game.rt[0]==&privateCopies[1]);}else{++stock;assert(game.rt[0]==&unknown);}
    game.rt[0]->pixels=100;if(game.depth)game.depth->pixels=3;return S_OK;};
  const bool handled=R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,fault==1?7u:1u,fault!=9);
  if((fault>=2&&fault<=6)||fault==9){assert(!handled&&!dirty&&!stock&&!replay&&!ExternalAtomicCandidates.sceneCopies[2].stock);TrackedDepthStencil=&ld;++cases;continue;}
  assert(handled);
  if(fault==7)assert(!dirty&&hr==S_OK&&stock==1&&!replay&&!ExternalAtomicReplayEpoch);
  else if(fault==8)assert(dirty&&hr==E_FAIL&&!stock&&replay==1&&!ExternalAtomicReplayEpoch);
  else{
    assert(!dirty&&hr==S_OK&&stock==1&&replay==1&&ExternalAtomicReplayEpoch==PresentEpoch);
    auto& c=ExternalAtomicCandidates.sceneCopies[2];
    assert(c.stock==&unknown&&c.mirror==&privateCopies[1]&&c.stockTexture==&secondTexture&&c.mirrorTexture==&privateTextures[1]);
    assert(c.depthSerial==(fault==1?R7AuxiliaryContentSerial:0u));
    auto draw=[&](){game.rt[0]->pixels+=InternalStereoPass?privateCopies[0].pixels:aux.pixels;return S_OK;};
    assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty)&&!dirty&&hr==S_OK);
    assert(unknown.pixels==111&&privateCopies[1].pixels==121);
    game.rt[0]=TrackedRenderTarget=&left;game.depth=TrackedDepthStencil=nullptr;
    assert(StretchRectDest(&game,&unknown,nullptr,&left,nullptr,0)==S_OK&&cl.pixels==121);
  }
  TrackedDepthStencil=&ld;reset();assert(!unknown.refs&&!secondTexture.refs&&!privateCopies[1].refs&&!privateTextures[1].refs);++cases;
 }
 // Clear-before-sampler: actual stock clear receipt seeds private target
 // once, on the first eye-specific draw, without re-clearing stock.
 for(unsigned fault=0;fault<14;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;left.pixels=11;cl.pixels=21;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&unknown;TrackedDepthStencil=nullptr;
  const bool withDepth=fault==1||fault==8||fault==11||fault==12||fault==13;
  if(withDepth){game.depth=TrackedDepthStencil=&auxZ;auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;}
  const DWORD flags=withDepth?7u:1u;
  auto seed=+[](IDirect3DDevice9* d,DWORD f,D3DCOLOR c,float z,DWORD st)->HRESULT{
    assert(InternalStereoPass&&d->rt[0]==&privateCopies[1]&&c==100&&z==0.25f&&st==3);
    if(f&1){d->rt[0]->pixels=c;}if(f&2){d->depth->pixels=st;}return S_OK;};
  auto stockClear=[&](){assert(!InternalStereoPass);unknown.pixels=100;if(withDepth)auxZ.pixels=3;return S_OK;};
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,flags,stockClear,seed,100,0.25f,3)==S_OK);
  assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.deferredClear);
  if(fault==2)R7InvalidateSealedContent();
  if(fault==3)++unknown.textureId;
  if(fault==4)game.vp.Width=700;
  if(fault==5)createFail=true;
  if(fault==6)game.failBind=1;
  if(fault==7)game.failBind=2;
  if(fault==8)depthTagged=false;
  if(fault==9)assert(R7ExecuteAuxiliaryRaster(&game,[]{unknown.pixels+=1;return S_OK;},true)==S_OK);
  if(fault==10)assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{return S_OK;},&unknown,true)==S_OK);
  if(fault==11||fault==12||fault==13){
   assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ,true,[&](){
    if(fault==13){game.depth=&auxZ2;}return fault==12?E_FAIL:S_OK;})==(fault==12?E_FAIL:S_OK));
  }
  game.samples[0]=&texture;
  unsigned stock=0,replay=0;bool dirty=false;HRESULT hr=E_FAIL;
  auto draw=[&](){if(InternalStereoPass)++replay;else ++stock;
    game.rt[0]->pixels+=InternalStereoPass?privateCopies[0].pixels:aux.pixels;
    if(game.depth){++game.depth->pixels;}return S_OK;};
  const bool handled=R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty);
  if(fault==0||fault==1||fault==10||fault==11){
    assert(handled&&!dirty&&hr==S_OK&&stock==1&&replay==1);
    assert(unknown.pixels==111&&privateCopies[1].pixels==121);
    if(withDepth)assert(auxZ.pixels==4&&privateZ[0].pixels==4);
    assert(ExternalAtomicCandidates.sceneCopies[2].stock==&unknown);
  }else if(fault==6)assert(handled&&!dirty&&stock==1&&!replay&&!ExternalAtomicReplayEpoch);
  else if(fault==7)assert(handled&&dirty&&!stock&&replay==1&&!ExternalAtomicReplayEpoch);
  else assert(!handled&&!dirty&&!stock&&!replay&&!ExternalAtomicCandidates.sceneCopies[2].stock);
  TrackedDepthStencil=&ld;reset();++cases;
 }
 // Proven binding-only transitions preserve private non-discard depth;
 // any false success, unexpected MRT, reentry or write denies retention.
 for(unsigned fault=0;fault<7;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;left.pixels=11;cl.pixels=21;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=&auxZ;
  auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;
  auto clear=[&](){game.rt[0]->pixels=10;game.depth->pixels=3;return S_OK;};
  bool dirty=false;HRESULT hr=E_FAIL;
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true)&&!dirty&&hr==S_OK);
  auto& c=ExternalAtomicCandidates.sceneCopies[0];
  assert(c.depthSerial==R7AuxiliaryContentSerial);
  auto bindRt=[&](IDirect3DSurface9* target){
   auto h=R7ExecuteAuxiliaryTargetBind(&game,0,[&](){
    if(fault!=1){game.rt[0]=target;}if(fault==2){++R7AuxiliaryContentSerial;}
    return fault==3?E_FAIL:S_OK;},target,true);
   if(h==S_OK){TrackedRenderTarget=target;}return h;};
  if(fault==4)game.rt[1]=&unknown;
  bindRt(&unknown);
  game.rt[1]=nullptr;
  if(fault==5)R7InvalidateSealedContent();
  if(fault==6){
   auto old=R7AuxiliaryContentSerial;
   assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ2,true,[&](){game.depth=&auxZ2;return S_OK;})==S_OK);
   TrackedDepthStencil=&auxZ2;assert(c.depthSerial==R7AuxiliaryContentSerial&&old!=c.depthSerial);
   assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ,true,[&](){game.depth=&auxZ;return S_OK;})==S_OK);
   TrackedDepthStencil=&auxZ;
  }
  if(fault==0||fault==6)assert(c.depthSerial==R7AuxiliaryContentSerial);
  else assert(c.depthSerial!=R7AuxiliaryContentSerial);
  game.rt[0]=TrackedRenderTarget=&unknown;
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[&](){game.rt[0]=&aux;return S_OK;},&aux,true)==S_OK);
  TrackedRenderTarget=&aux;
  auto draw=[&](){++game.depth->pixels;return S_OK;};
  const bool handled=R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty);
  if(fault==0||fault==6){assert(handled&&!dirty&&auxZ.pixels==4&&privateZ[0].pixels==4);}
  else assert(!handled&&!dirty&&auxZ.pixels==3);
  TrackedDepthStencil=&ld;reset();++cases;
 }
 // Real scene UP replay restores input before the single stock call.
 for(unsigned fault=0;fault<11;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;left.pixels=11;cl.pixels=21;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;TrackedDepthStencil=nullptr;
  const bool indexed=fault!=0;
  game.failStreamGet=fault==2;game.failIndexGet=fault==3;
  game.failStreamSet=fault==4;game.failIndexSet=fault==5;
  game.skipStreamSet=fault==6;game.skipIndexSet=fault==7;
  bool dirty=false;HRESULT hr=E_FAIL;unsigned stock=0,replay=0;
  auto draw=[&](){assert(game.stream==&vb&&game.offset==16&&game.stride==32&&game.indices==&ib);
    if(InternalStereoPass){++replay;
     if(fault==8)onVbFinalRelease=+[](){onVbFinalRelease=nullptr;game.stream=nullptr;};
     if(fault==9)onIbFinalRelease=+[](){onIbFinalRelease=nullptr;game.indices=nullptr;};
     if(fault==10)onVbFinalRelease=+[](){onVbFinalRelease=nullptr;};
    }else{++stock;}
    game.stream=nullptr;if(indexed){game.indices=nullptr;}return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty,0,false,true,indexed));
  if(fault<2||fault==10){assert(!dirty&&hr==S_OK&&stock==1&&replay==1&&!game.stream&&game.indices==(indexed?nullptr:&ib));}
  else if(fault<4){assert(!dirty&&hr==S_OK&&stock==1&&!replay&&!ExternalAtomicReplayEpoch);}
  else assert(dirty&&hr==E_FAIL&&!stock&&replay==1&&!ExternalAtomicReplayEpoch);
  assert(!vb.refs&&!ib.refs);TrackedDepthStencil=&ld;reset();++cases;
 }
 // Same-eye MRT: retained outputs, fresh secondary full clear, depth
 // lease, indexed UP, alias and feedback rejection, dirty restoration.
 for(unsigned fault=0;fault<12;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;left.pixels=11;cl.pixels=21;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;
  const bool fresh=fault==1||fault==2||fault==3||fault==9;
  const bool depth=fault==2||fault==3;
  if(!fresh){
    auto* source=fault==4?&right:&left;
    assert(StretchRectDest(&game,source,nullptr,&unknown,nullptr,0)==S_OK);
  }
  game.rt[0]=TrackedRenderTarget=&aux;
  game.rt[2]=fault==5?&aux:&unknown;
  TrackedDepthStencil=nullptr;
  if(depth){game.depth=TrackedDepthStencil=&auxZ;auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;}
  if(fault==6)game.samples[3]=&secondTexture;
  if(fault==7)game.failBind=1;
  if(fault==8)game.failBind=6; // first restoration detach after 5 private binds
  if(fault==9)createFail=true;
  if(fault==10)game.skipBind=5; // false-success secondary private bind
  if(fault==11)game.samples[3]=&material;
  bool dirty=false;HRESULT hr=E_FAIL;unsigned stock=0,replay=0;
  const bool up=fault==11;
  auto draw=[&](){
   if(InternalStereoPass){
    ++replay;assert(game.rt[0]==&privateCopies[0]&&game.rt[2]==&privateCopies[1]&&!game.rt[1]&&!game.rt[3]);
    if(depth)assert(game.depth==&privateZ[0]);
   }else{
    ++stock;assert(game.rt[0]==&aux&&game.rt[2]==&unknown&&!game.rt[1]&&!game.rt[3]);
    if(depth)assert(game.depth==&auxZ);
   }
   game.rt[0]->pixels=51;game.rt[2]->pixels=52;if(game.depth)game.depth->pixels=53;
   if(up){assert(game.stream==&vb&&game.indices==&ib);game.stream=nullptr;game.indices=nullptr;}
   return S_OK;
  };
  const bool handled=R7TrySceneAuxiliaryRaster(&game,draw,fresh,hr,dirty,depth?7u:1u,true,up,up);
  if(fault==4||fault==5||fault==9){assert(!handled&&!dirty&&!stock&&!replay);}
  else if(fault==8){assert(handled&&dirty&&hr==E_FAIL&&!stock&&replay==1);}
  else if(fault==6||fault==7||fault==10){assert(handled&&!dirty&&hr==S_OK&&stock==1&&!replay&&!ExternalAtomicReplayEpoch);}
  else{
   assert(handled&&!dirty&&hr==S_OK&&stock==1&&replay==1&&ExternalAtomicReplayEpoch==PresentEpoch);
   assert(unknown.pixels==52&&privateCopies[1].pixels==52);
   auto& second=ExternalAtomicCandidates.sceneCopies[2];
   assert(second.stock==&unknown&&second.mirror==&privateCopies[1]&&second.serial==R7AuxiliaryContentSerial);
   if(depth){assert(privateZ[0].pixels==53&&auxZ.pixels==53);
     assert(ExternalAtomicCandidates.sceneCopies[0].depthSerial==R7AuxiliaryContentSerial);}
   if(fault==3){
     auto& primary=ExternalAtomicCandidates.sceneCopies[0];
     assert(R7ExecuteAuxiliaryTargetBind(&game,2,[]{game.rt[2]=&unknown;return S_OK;},&unknown,true)==S_OK);
     assert(primary.depthSerial==R7AuxiliaryContentSerial);
     assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&aux;return S_OK;},&aux,true)==S_OK);
     assert(primary.depthSerial==R7AuxiliaryContentSerial);
     assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ,true,[]{game.depth=&auxZ;return S_OK;})==S_OK);
     assert(primary.depthSerial==R7AuxiliaryContentSerial);
     assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty)&&!dirty&&hr==S_OK&&stock==2&&replay==2);
     // Driver success with a changed secondary slot cannot carry depth.
     assert(R7ExecuteAuxiliaryTargetBind(&game,2,[]{game.rt[2]=nullptr;return S_OK;},&unknown,true)==S_OK);
     assert(primary.depthSerial!=R7AuxiliaryContentSerial);
     game.rt[2]=&unknown;
     assert(!R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty)&&!dirty&&stock==2&&replay==2);
   }
  }
  TrackedDepthStencil=&ld;reset();assert(!aux.refs&&!unknown.refs&&!privateCopies[0].refs&&!privateCopies[1].refs&&!privateTextures[0].refs&&!privateTextures[1].refs&&!vb.refs&&!ib.refs);++cases;
 }
 // Fresh MRT graph: a preexisting scene sampler identifies the eye,
 // and three fresh color attachments share one full-clear transaction.
 for(unsigned fault=0;fault<6;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;left.pixels=11;cl.pixels=21;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  unknown.textureParent=third.textureParent=fourth.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;fourthTexture.level=&fourth;
  secondTexture.usage=thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&unknown;game.rt[1]=&third;game.rt[3]=&fourth;
  game.samples[0]=&texture;TrackedDepthStencil=nullptr;
  if(fault==1)third.textureId=0;
  if(fault==2)fourth.desc.Width=799;
  if(fault==3)game.samples[0]=nullptr;
  if(fault==4)game.samples[3]=&thirdTexture;
  unsigned stock=0,replay=0;bool dirty=false;HRESULT hr=E_FAIL;
  auto clear=[&](){
   if(InternalStereoPass){++replay;assert(game.rt[0]==&privateCopies[1]&&game.rt[1]==&privateCopies[2]&&game.rt[3]==&privateCopies[3]);}
   else{++stock;assert(game.rt[0]==&unknown&&game.rt[1]==&third&&game.rt[3]==&fourth);}
   game.rt[0]->pixels=31;game.rt[1]->pixels=32;game.rt[3]->pixels=33;
   return S_OK;
  };
  const bool handled=R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,1,true);
  if(fault>=1&&fault<=3){assert(!handled&&!dirty&&!stock&&!replay);}
  else{
   assert(handled&&!dirty&&hr==S_OK&&stock==1&&replay==1&&ExternalAtomicReplayEpoch==PresentEpoch);
   assert(ExternalAtomicCandidates.sceneCopies[2].stock==&unknown&&ExternalAtomicCandidates.sceneCopies[4].stock==&third&&ExternalAtomicCandidates.sceneCopies[6].stock==&fourth);
   if(fault==4){ // sample from a bound secondary: no candidate draw
    assert(R7TrySceneAuxiliaryRaster(&game,clear,false,hr,dirty)&&!dirty&&stock==2&&replay==1&&!ExternalAtomicReplayEpoch);
   }else{
    auto draw=[&](){
     if(InternalStereoPass){++replay;assert(game.samples[0]==&privateTextures[0]);}
     else{++stock;assert(game.samples[0]==&texture);}
     for(unsigned slot:{0u,1u,3u})game.rt[slot]->pixels+=InternalStereoPass?21:11;
     if(fault==5&&InternalStereoPass)game.rt[2]=&aux;
     return S_OK;
    };
    assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty)&&!dirty&&stock==2&&replay==2);
    assert(game.rt[0]==&unknown&&game.rt[1]==&third&&!game.rt[2]&&game.rt[3]==&fourth);
    assert(third.pixels==43&&fourth.pixels==44);
    if(fault==5)assert(!ExternalAtomicReplayEpoch);
    else assert(privateCopies[2].pixels==53&&privateCopies[3].pixels==54&&ExternalAtomicReplayEpoch==PresentEpoch);
   }
  }
  TrackedDepthStencil=&ld;reset();assert(!third.refs&&!fourth.refs&&!thirdTexture.refs&&!fourthTexture.refs);
  for(unsigned n=0;n<4;++n)assert(!privateCopies[n].refs&&!privateTextures[n].refs);
  ++cases;
 }
 // Deferred MRT Clear uses the exact sparse physical graph. Split
 // depth/stencil clears can be merged only before any intervening write.
 for(unsigned fault=0;fault<24;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  privateCreate=true;left.pixels=11;cl.pixels=21;right.pixels=12;cr.pixels=22;
  const bool rightEye=fault==12;
  assert(StretchRectDest(&game,rightEye?&right:&left,nullptr,&aux,nullptr,0)==S_OK);
  const bool single=fault==16||fault==23;
  unknown.textureParent=third.textureParent=fourth.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;fourthTexture.level=&fourth;
  secondTexture.usage=thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&unknown;
  if(!single){game.rt[1]=&third;game.rt[3]=&fourth;}
  const bool withDepth=fault==1||fault==2||fault==3||fault==4||fault==10||fault==16||fault==18||fault==19||fault==20||fault==23;
  TrackedDepthStencil=nullptr;
  if(withDepth){
   game.depth=TrackedDepthStencil=&auxZ;auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;
   auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;
  }
  if(fault==21)fourth.desc.Width=799;
  if(fault==22)third.textureId=0;
  static unsigned seedCalls;static bool seedFails,seedSingle,seedDepth;static float privateDepth;
  seedCalls=0;seedFails=fault==14;seedSingle=single;seedDepth=withDepth;privateDepth=-1.0f;
  auto seed=+[](IDirect3DDevice9* d,DWORD flags,D3DCOLOR c,float z,DWORD st)->HRESULT{
   assert(InternalStereoPass&&d->rt[0]==&privateCopies[1]&&!d->rt[2]);
   assert(d->rt[1]==(seedSingle?nullptr:&privateCopies[2])&&d->rt[3]==(seedSingle?nullptr:&privateCopies[3]));
   assert(flags==(seedDepth?7u:1u)&&c==70);
   ++seedCalls;
   if(seedFails)return E_FAIL;
   for(auto* rt:d->rt)if(rt)rt->pixels=c;
   if(seedDepth){assert(d->depth==&privateZ[0]&&z==0.125f&&st==9);privateDepth=z;d->depth->pixels=st;}
   return S_OK;
  };
  unsigned stockClears=0;float stockDepth=-1.0f;
  auto clear=[&](DWORD flags,D3DCOLOR color,float z,DWORD st,bool fail=false,bool partial=false){
   D3DRECT rect{};
   return R7ExecuteAuxiliaryClear(&game,partial?1u:0u,partial?&rect:nullptr,flags,[&](){
    assert(!InternalStereoPass&&game.rt[0]==&unknown);++stockClears;
    if(fail)return E_FAIL;
    if(flags&1)for(auto* rt:game.rt)if(rt)rt->pixels=color;
    if(flags&2)stockDepth=z;
    if(flags&4)game.depth->pixels=st;
    return S_OK;
   },seed,color,z,st);
  };
  if(fault==2||fault==3||fault==18||fault==23){
   if(fault==3)assert(clear(2,0,0.125f,0)==S_OK);
   assert(clear(1,70,0.9f,0)==S_OK);
   if(fault==18)R7InvalidateSealedContent();
   if(fault!=3){
    assert(clear(2,0,0.5f,0)==S_OK);
    assert(clear(2,0,0.125f,0)==S_OK);
   }
   assert(clear(4,0,0.8f,9)==S_OK);
  }else if(fault==4)assert(clear(3,70,0.125f,0)==S_OK);
  else if(fault==16)assert(clear(6,0,0.125f,9)==S_OK);
  else if(fault==20)assert(clear(1,70,0.125f,9)==S_OK);
  else assert(clear(withDepth?7u:1u,70,0.125f,9)==S_OK);
  if(fault==5)assert(clear(1,80,0,0,false,true)==S_OK);
  if(fault==6)++third.textureId;
  if(fault==7)game.rt[3]=nullptr;
  if(fault==8){
   assert(R7ExecuteAuxiliaryTargetBind(&game,1,[]{game.rt[1]=nullptr;return S_OK;},&third,true)==S_OK);
   game.rt[1]=&third;
  }
  if(fault==9)++ExternalAtomicCandidates.generation;
  if(fault==10)assert(clear(2,0,0.25f,0,true)==E_FAIL);
  if(fault==13)createFail=true;
  if(fault==3||fault==15){
   assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{return S_OK;},&unknown,true)==S_OK);
   assert(R7ExecuteAuxiliaryTargetBind(&game,1,[]{return S_OK;},&third,true)==S_OK);
   assert(R7ExecuteAuxiliaryTargetBind(&game,2,[]{return S_OK;},nullptr,true)==S_OK);
   if(withDepth)assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ,true,[]{return S_OK;})==S_OK);
   assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.deferredGraphSlots==4);
  }
  if(fault==16||fault==17){
   assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
   TrackedRenderTarget=&left;
   assert(!R7SharedAuxiliarySource(&game,&unknown));
   // A full independent MRT color Clear can now publish just the
   // physically detached primary; a depth-only deferred seed cannot.
   bool detachedPrimary=false;
   for(const auto& e:ExternalAtomicCandidates.sharedSamples){
    detachedPrimary|=e.surface==&unknown;
    assert(e.surface!=&third&&e.surface!=&fourth);
   }
   assert(detachedPrimary==(fault==17));
  }
  if(fault==19){
   auxZ2.desc=auxZ.desc;game.depth=TrackedDepthStencil=&auxZ2;
  }
  if(fault!=11)game.samples[0]=&texture;
  unsigned stock=0,replay=0;bool dirty=false;HRESULT hr=E_FAIL;
  auto draw=[&](){
   if(InternalStereoPass){
    ++replay;assert(seedCalls==1&&game.samples[0]==&privateTextures[0]);
    assert(game.rt[0]==&privateCopies[1]&&(!withDepth||privateDepth==0.125f));
   }else{++stock;assert(game.rt[0]==&unknown);}
   for(auto* rt:game.rt)if(rt)rt->pixels+=InternalStereoPass?(rightEye?22:21):(rightEye?12:11);
   if(game.depth)++game.depth->pixels;
   return S_OK;
  };
  const bool handled=R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty);
  const bool good=fault==0||fault==1||fault==2||fault==3||fault==12||fault==15||fault==23;
  if(good){
   assert(handled&&!dirty&&hr==S_OK&&stock==1&&replay==1&&seedCalls==1&&ExternalAtomicReplayEpoch==PresentEpoch);
   assert(unknown.pixels==(rightEye?82u:81u)&&privateCopies[1].pixels==(rightEye?92u:91u));
   const unsigned primary=rightEye?3u:2u;
   assert(ExternalAtomicCandidates.sceneCopies[primary].stock==&unknown);
   if(!single)assert(ExternalAtomicCandidates.sceneCopies[primary+2].stock==&third&&ExternalAtomicCandidates.sceneCopies[primary+4].stock==&fourth);
   if(withDepth)assert(stockDepth==0.125f&&auxZ.pixels==10&&privateZ[0].pixels==10);
  }else if(fault==14){
   assert(handled&&!dirty&&hr==S_OK&&stock==1&&!replay&&seedCalls==1&&!ExternalAtomicReplayEpoch);
  }else{
   assert(!handled&&!dirty&&!stock&&!replay&&!seedCalls);
   assert(!ExternalAtomicCandidates.sceneCopies[2].stock&&!ExternalAtomicCandidates.sceneCopies[4].stock);
  }
  assert(stockClears>=1);
  TrackedDepthStencil=&ld;reset();
  assert(!unknown.refs&&!third.refs&&!fourth.refs&&!auxZ.refs&&!privateZ[0].refs);
  for(unsigned n=0;n<4;++n)assert(!privateCopies[n].refs&&!privateTextures[n].refs);
  ++cases;
 }
 // Capacity is bounded: the fifth same-eye standalone producer
 // must execute stock exactly once, retire candidate, and keep taint leases.
 {
  reset();IDirect3DSurface9* targets[5]{};IDirect3DSurface9 extra[5]{};
  for(unsigned i=0;i<5;++i){targets[i]=&extra[i];extra[i].id=++R7AuxiliaryCreationId;}
  privateCreate=true;
  for(unsigned i=0;i<4;++i){
   left.pixels=10+i;cl.pixels=20+i;
   assert(StretchRectDest(&game,&left,nullptr,targets[i],nullptr,0)==S_OK);
   assert(privateCopies[i].pixels==20+i&&ExternalAtomicReplayEpoch==PresentEpoch);
  }
  for(unsigned i=0;i<4;++i){
   assert(StretchRectDest(&game,targets[i],nullptr,&left,nullptr,0)==S_OK);
   assert(cl.pixels==20+i);
  }
  assert(StretchRectDest(&game,&left,nullptr,targets[4],nullptr,0)==S_OK);
  assert(copies==17&&privateAlloc==4&&!ExternalAtomicReplayEpoch);
  assert(R7SceneAuxiliarySource(targets[3])==6);
  reset();for(auto& e:extra)assert(!e.refs);++cases;
 }
 // Explicit mutation of a later scene slot cannot leak stale pixels.
 for(unsigned fault=0;fault<2;++fault){
  reset();create();unknown.id=++R7AuxiliaryCreationId;privateCreate=true;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  assert(StretchRectDest(&game,&left,nullptr,&unknown,nullptr,0)==S_OK);
  if(fault==0)assert(ColorFillDest(&game,&unknown,nullptr,99)==S_OK);
  else assert(StretchRectDest(&game,&unknown,nullptr,&right,nullptr,0)==S_OK);
  assert(!ExternalAtomicReplayEpoch);++cases;
 }
 // Five physical graph checkpoints: initial, pre-stock, post-stock /
 // pre-private, post-private, post-Release. Each combines detachment
 // with the stock graph witness; no separate MRT source scan.
 reset();IDirect3DTexture9* first=nullptr;
 assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
 texture.usage=1;unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
 secondTexture.level=&unknown;secondTexture.usage=1;
 assert(ColorFillDest(&game,&aux,nullptr,15)==S_OK);
 assert(ColorFillDest(&game,&unknown,nullptr,25)==S_OK);
 game.rtGets=0;
 assert(StretchRectDest(&game,&aux,nullptr,&left,nullptr,0)==S_OK&&cl.pixels==15&&copies==2);
 assert(game.rtGets==5*ExternalAtomicCandidates.simultaneousTargets);
 assert(StretchRectDest(&game,&unknown,nullptr,&right,nullptr,0)==S_OK&&cr.pixels==25&&copies==4);
 assert(game.rtGets==10*ExternalAtomicCandidates.simultaneousTargets);
 ++cases;
 // A source can become attached during stock submission. Never replay
 // that source, even when it was independently initialized earlier.
 for(unsigned fault=0;fault<3;++fault){
  reset();IDirect3DTexture9* tex=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&tex,nullptr)==S_OK);
  texture.usage=1;
  assert(ColorFillDest(&game,&aux,nullptr,42)==S_OK);
  copyCallbackAt=copies+1;
  if(fault==1)onCopy=+[](){game.rt[2]=&aux;};
  if(fault==2)onCopy=+[](){game.depth=&aux;};
  const unsigned before=copies;
  assert(StretchRectDest(&game,&aux,nullptr,&left,nullptr,0)==S_OK);
  assert(copies==before+(fault?1u:2u));
  assert(bool(ExternalAtomicReplayEpoch)==!fault);
  if(fault)assert(FrameStereoIncomplete);
  onCopy=nullptr;reset();++cases;
 }
 // Independent sparse MRT producer: full Clear, raw/base raster,
 // verified depth transition and sequential detach into both eyes.
 for(bool raw:{false,true})for(unsigned fault=0;fault<21;++fault){
  reset();TrackedDepthStencil=nullptr;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;third.textureParent=fourth.textureParent=true;
  third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[1]=&third;game.rt[3]=&fourth;
  if(fault==1)third.textureId=0;
  if(fault==2)game.rt[3]=&third;
  if(fault==3)fourth.desc.Width=799;
  if(fault==4)game.clip.right=799;
  unsigned clears=0,draws=0;
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[&](){
    ++clears;for(auto* rt:game.rt)if(rt)rt->pixels=10;return S_OK;
  })==S_OK&&clears==1);
  assert(bool(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.independentSlots)==(fault==0||fault>=5));
  if(fault==5)game.samples[0]=&thirdTexture; // feedback is not independent
  if(fault==6)++fourth.textureId;
  if(fault==7)game.onSample=[](){R7InvalidateSealedContent();};
  auto draw=[&](){++draws;for(auto* rt:game.rt)if(rt)++rt->pixels;return fault==8?E_FAIL:S_OK;};
  assert(R7ExecuteAuxiliaryRaster(&game,draw,raw)==(fault==8?E_FAIL:S_OK)&&draws==1);
  game.onSample=nullptr;game.samples[0]=nullptr;
  if(fault==2)game.rt[3]=&fourth;
  const bool produced=fault==0||fault>=9;
  assert(bool(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.independentSlots)==produced);
  if(produced){
   auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;
   assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ,true,[&](){
     if(fault!=9)game.depth=&auxZ;
     return S_OK;
   })==S_OK);
   TrackedDepthStencil=game.depth;
   assert(R7AuxiliaryFill.Current()==(fault!=9));
   if(fault!=9){
    game.z=1;
    if(fault!=10)assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,2|4,[]{return S_OK;})==S_OK);
    assert(R7ExecuteAuxiliaryRaster(&game,draw,raw)==S_OK&&draws==2);
   }
  }
  // Production hooks supply requested identity; detach the sparse slots
  // before RT0. False-success, failed bind and unexpected replacement
  // cannot manufacture a receipt.
  auto detach=[&](UINT slot,IDirect3DSurface9* next,bool change,bool fail=false){
   const auto hr=R7ExecuteAuxiliaryTargetBind(&game,slot,[&](){
    if(change)game.rt[slot]=next;
    return fail?E_FAIL:S_OK;
   },next,true);
   if(!slot)TrackedRenderTarget=game.rt[0];
   return hr;
  };
  if(fault==18)third.desc.Width=799;
  if(fault==19)thirdTexture.wrongDevice=true;
  if(fault==11||(fault>=15&&fault<=17)){
   assert(detach(0,&left,true)==S_OK);
   assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.independentReplacement==&left);
   if(fault==15)R7InvalidateSealedContent(); // intervening physical raster boundary
   if(fault==16)assert(detach(0,&left,true)==S_OK); // redundant main RT bind
   if(fault==17)assert(detach(0,&right,true)==S_OK); // second RT0 switch unsupported
   assert(detach(1,nullptr,true)==S_OK);
  }else if(fault==12)assert(detach(1,nullptr,false)==S_OK);
  else if(fault==13)assert(detach(1,nullptr,true,true)==E_FAIL);
  else if(fault==14)assert(detach(1,&unknown,true)==S_OK);
  else assert(detach(1,nullptr,true)==S_OK);
  if(fault==12||fault==14)game.rt[1]=nullptr;
  assert(detach(3,nullptr,true)==S_OK);
  assert(detach(0,&left,true)==S_OK);
  if(fault==20)fourth.desc.Width=799;
  game.samples[0]=&texture;game.samples[1]=&thirdTexture;game.samples[2]=&fourthTexture;
  bool dirty=false;unsigned consumers=0;
  auto consume=[&](){++consumers;assert(aux.pixels==12&&third.pixels==12&&fourth.pixels==12);return S_OK;};
  const bool accepted=fault==0||fault==11||fault==16;
  for(unsigned eye=0;eye<2;++eye)
   assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==(accepted?S_OK:E_FAIL)&&!dirty);
  assert(consumers==(accepted?2u:0u)&&!texture.refs&&!thirdTexture.refs&&!fourthTexture.refs);
  TrackedDepthStencil=&ld;++cases;
 }
 // Real mono producer: verified redundant RT0 bind, depth switch,
 // then a fresh depth clear and both-eye sampler consumption.
 for(unsigned fault=0;fault<10;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;game.rt[0]=TrackedRenderTarget=&aux;TrackedDepthStencil=nullptr;
  auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[]{aux.pixels=11;return S_OK;})==S_OK);
  cube.type=D3DRTYPE_CUBETEXTURE;cube.usage=fault==1?1:0;
  volume.type=D3DRTYPE_VOLUMETEXTURE;volume.usage=fault==2?2:0;
  game.samples[0]=&cube;game.samples[1]=&volume;
  auto raster=[](){++aux.pixels;return S_OK;};
  assert(R7ExecuteAuxiliaryRaster(&game,raster,false)==S_OK);
  assert(R7AuxiliaryFill.Current()==(fault!=1&&fault!=2));
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[&](){
    if(fault==3)game.rt[0]=&left;
    return fault==4?E_FAIL:S_OK;
  },&aux,true)==(fault==4?E_FAIL:S_OK));
  if(fault==3)game.rt[0]=&aux;
  const bool beforeDepth=fault!=1&&fault!=2&&fault!=3&&fault!=4;
  assert(R7AuxiliaryFill.Current()==beforeDepth);
  game.depth=nullptr;TrackedDepthStencil=nullptr;
  assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ,true,[&](){
    if(fault!=5)game.depth=&auxZ;
    return fault==6?E_FAIL:S_OK;
  })==(fault==6?E_FAIL:S_OK));
  TrackedDepthStencil=game.depth;
  const bool afterDepth=beforeDepth&&fault!=5&&fault!=6;
  assert(R7AuxiliaryFill.Current()==afterDepth);
  game.z=1;
  if(afterDepth){
    assert(!R7AuxiliaryFill.depth&&!R7AuxiliaryFill.depthFlags);
    if(fault!=7)assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,2|4,[]{return S_OK;})==S_OK);
    assert(R7ExecuteAuxiliaryRaster(&game,raster,false)==S_OK);
  }
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[&](){
    if(fault!=8)game.rt[0]=&left;
    return fault==9?E_FAIL:S_OK;
  },&left,true)==(fault==9?E_FAIL:S_OK));
  TrackedRenderTarget=game.rt[0];
  if(fault==8)game.rt[0]=TrackedRenderTarget=&left;
  game.samples[0]=&texture;game.samples[1]=nullptr;
  bool dirty=false;unsigned draws=0;
  auto consume=[&](){++draws;return S_OK;};
  const bool admitted=afterDepth&&fault<7;
  for(unsigned eye=0;eye<2;++eye)
    assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==(admitted?S_OK:E_FAIL)&&!dirty);
  assert(draws==(admitted?2u:0u)&&!cube.refs&&!volume.refs&&!texture.refs);TrackedDepthStencil=&ld;++cases;
 }
 // Actual main-eye caller delegates to the same checked UP input owner.
 // The attachment owner is mocked here; actual input and sampler calls
 // are extracted production functions.
 for(unsigned fault=0;fault<14;++fault){
  reset();const bool indexed=fault!=0;
  game.failStreamGet=fault==2;game.failIndexGet=fault==3;
  game.failStreamSet=fault==4;game.failIndexSet=fault==5;
  game.skipStreamSet=fault==6;game.skipIndexSet=fault==7;
  unsigned draws=0;
  auto draw=[&](){
   ++draws;game.stream=nullptr;if(indexed)game.indices=nullptr;
   if(fault==8){++PresentEpoch;ExternalAtomicReplayEpoch=0;}
   if(fault==10)onVbFinalRelease=+[](){onVbFinalRelease=nullptr;game.stream=nullptr;};
   if(fault==11)onIbFinalRelease=+[](){onIbFinalRelease=nullptr;game.indices=nullptr;};
   if(fault==12){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
   if(fault==13)onIbFinalRelease=+[](){onIbFinalRelease=nullptr;};
   return fault==9?E_FAIL:S_OK;
  };
  R7NativeOmissionTicket pending{};
  const auto result=R7ReplayInactiveDraw(&game,0,&left,&ld,draw,true,indexed,true,&pending);
  if(fault<2||fault==13){assert(result==R7CandidateSeedResult::Seeded&&draws==1);}
  else if(fault<4){assert(result==R7CandidateSeedResult::Unavailable&&!draws&&!ExternalAtomicReplayEpoch);}
  else if(fault<8||fault==10||fault==11){assert(result==R7CandidateSeedResult::DirtyRestore&&draws==1&&!ExternalAtomicReplayEpoch);}
  else{assert(result==R7CandidateSeedResult::Unavailable&&draws==1);
   assert(ExternalAtomicReplayEpoch==(fault==12?PresentEpoch:0));}
  if(fault==12)assert(!game.stream&&!game.indices);
  else{
   if(fault!=6&&fault!=10)assert(game.stream==&vb&&game.offset==16&&game.stride==32);
   if(fault!=7&&fault!=11)assert(game.indices==&ib);
  }
  assert(!vb.refs&&!ib.refs&&!pending.owner);++cases;
 }
 // The exact native shadow producer can initialize and raster once
 // while its native body queue is open. Ownership drift during the
 // physical call must never publish that output as an independent input.
 for(unsigned fault=0;fault<6;++fault){
  reset();TrackedDepthStencil=nullptr;
  using namespace OutRunVR::DinoSidecar;
  using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;third.textureParent=true;third.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;thirdTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=&third;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
  {
   ScopedNativeVehicleStockReplay owner(replay);replay.Open(true);
   unsigned clears=0,draws=0;
   assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[&](){
    ++clears;aux.pixels=10;third.pixels=20;
    if(fault==1)currentCommand={};
    if(fault==2)++replay.physicalEntries;
    return S_OK;
   })==S_OK&&clears==1);
   assert(R7AuxiliaryFill.Current()==(fault!=1&&fault!=2));
   if(fault!=1&&fault!=2){
    auto draw=[&](){++draws;++aux.pixels;++third.pixels;
     if(fault==3)currentCommand={};
     if(fault==4)++replay.physicalEntries;
     if(fault==5)R7CandidateReadbackCovered=false;
     return S_OK;};
    assert(R7ExecuteAuxiliaryRaster(&game,draw,false)==S_OK&&draws==1);
   }
   assert(R7AuxiliaryFill.Current()==(fault==0));
   replay.Close(true);
  }
  assert(R7ExecuteAuxiliaryTargetBind(&game,2,[]{game.rt[2]=nullptr;return S_OK;},nullptr,true)==S_OK);
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
  TrackedRenderTarget=&left;game.samples[0]=&texture;game.samples[1]=&thirdTexture;
  bool dirty=false;unsigned draws=0;
  auto composite=[&](){++draws;assert(aux.pixels==11&&third.pixels==21);return S_OK;};
  for(unsigned eye=0;eye<2;++eye)
   assert(R7ExecuteSceneSamplerDraw(&game,eye,composite,dirty)==(fault==0?S_OK:E_FAIL)&&!dirty);
  assert(draws==(fault==0?2u:0u));currentCommand={};TrackedDepthStencil=&ld;++cases;
 }
 // A duplicate retained entry for the SAME eye is ambiguous. A legal
 // alternating stock RTT across different eyes is covered above.
 {
  reset();IDirect3DTexture9* rtt=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&rtt,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  auto& c=ExternalAtomicCandidates.sceneCopies[0];
  auto& duplicate=ExternalAtomicCandidates.sceneCopies[2];
  duplicate=c;
  game.samples[0]=&texture;
  unsigned draws=0;bool dirty=false;auto consume=[&](){++draws;return S_OK;};
  assert(R7ExecuteSceneSamplerDraw(&game,0,consume,dirty)==E_FAIL&&!dirty&&!draws);
  duplicate={};assert(R7ExecuteSceneSamplerDraw(&game,0,consume,dirty)==S_OK&&!dirty&&draws==1);
  ++cases;
 }
 // Actual native body omission and non-body composite use the real
 // native owner, R7 main-eye caller, and actual multi-RTT sampler consumer.
 for(unsigned fault=0;fault<18;++fault){
  reset();TrackedDepthStencil=nullptr;
  using namespace OutRunVR::DinoSidecar;
  using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;third.textureParent=true;third.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;thirdTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=&third;
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[]{aux.pixels=10;third.pixels=20;return S_OK;})==S_OK);
  assert(R7ExecuteAuxiliaryTargetBind(&game,2,[]{game.rt[2]=nullptr;return S_OK;},nullptr,true)==S_OK);
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
  TrackedRenderTarget=&left;game.samples[0]=&texture;game.samples[1]=&thirdTexture;
  if(fault==8)++third.textureId;
  if(fault==9)ActiveOcclusionQueries=1;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  currentCommand={};OutRunVR::QuestCockpitV2::passenger=false;
  if(fault==1||fault==10)currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
  if(fault==2||fault==8||fault==9||fault==11||fault>=12)currentCommand={RenderScope::ScreenHud,ProducerToken::OutRunHudText};
  if(fault==3)OutRunVR::QuestCockpitV2::passenger=true;
  if(fault==4)currentCommand={RenderScope::ProjectedWorldMarker2D,ProducerToken::RankMarkerSprani,&replay,1,true};
  if(fault==5)currentCommand={RenderScope::ScreenOverlay2D,ProducerToken::None};
  if(fault==6)currentCommand={RenderScope::WorldBillboard,ProducerToken::LensFlareCentre,nullptr,0,false,1};
  if(fault==7)replay.key.pose=8;
  unsigned candidateDraws=0,stockDraws=0;
  auto candidate=[&](){++candidateDraws;assert(game.samples[0]==&texture&&game.samples[1]==&thirdTexture);
   assert(aux.pixels==10&&third.pixels==20);return S_OK;};
  {
   ScopedNativeVehicleStockReplay owner(replay);replay.Open(true);
   // Exact non-body may run between owned entries; body requires entry.
   if(fault!=10)replay.EnterPhysical(true);
   if(fault==12)game.onSample=[](){OutRunVR::GameSemantic::currentCommand={};};
   if(fault==13)game.onSample=[](){++OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay->physicalEntries;};
   for(unsigned eye=0;eye<2;++eye){
    R7NativeOmissionTicket ticket{};
    const auto result=R7ReplayInactiveDraw(&game,eye,eye?&right:&left,eye?&rd:&ld,candidate,false,false,true,&ticket);
    const bool success=fault<=4||fault==10||fault==11||fault>=14;
    const bool reached=success&&!(eye&&fault>=14&&fault<=15);
    assert(result==(reached?R7CandidateSeedResult::Seeded:R7CandidateSeedResult::Unavailable));
    if(fault==15&&!eye)currentCommand={};
    ++stockDraws;R7CompleteNativeStockOmission(ticket,eye,fault==14&&!eye?E_FAIL:S_OK);
    assert(bool(ticket.owner)==(reached&&fault!=10));
    if(fault==16&&!eye)currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
    if(fault==17&&!eye)currentCommand={RenderScope::ScreenHud,ProducerToken::OutRunHudText};
   }
   if(fault!=10)replay.LeavePhysical();
   replay.Close(true);
  }
  const bool preserved=(fault>=1&&fault<=4)||fault==10||fault==11||fault>=14;
  assert(candidateDraws==(fault==14||fault==15?1u:preserved?2u:0u)&&stockDraws==2);
  assert(replay.omitted[0]==unsigned(fault==0)&&replay.omitted[1]==unsigned(fault==0));
  const bool paired=(fault>=1&&fault<=4)||fault==11||fault==17;
  assert(replay.auxiliary[0]==unsigned(paired||fault==16)&&replay.auxiliary[1]==unsigned(paired));
  if(fault!=10)assert(replay.failed==!(fault==0||paired));
  assert(!texture.refs&&!thirdTexture.refs);
  game.onSample=nullptr;currentCommand={};OutRunVR::QuestCockpitV2::passenger=false;TrackedDepthStencil=&ld;++cases;
 }
 // Ordered queue stage preserves native 3D producers, but declines a
 // screen composite before glass. Real main replay and both explicit copy
 // paths must leave the original physical submission available.
 for(unsigned fault=0;fault<10;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=true;replay.opaqueStaged=fault!=7;replay.glassStaged=fault==0||fault==6||fault==9;
  const bool admitted=fault==0||fault==6||fault==7||fault==9;
  currentCommand=fault<4?PhysicalDrawCommand{RenderScope::ScreenHud,ProducerToken::OutRunHudText}:PhysicalDrawCommand{};
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;
  if(fault==2||fault==4||fault==6||fault==7)assert(ColorFillDest(&game,&aux,nullptr,72)==S_OK);
  if(fault==3||fault==5){left.pixels=11;cl.pixels=21;
   assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);}
  {
   ScopedNativeVehicleStockReplay owner(replay);
   assert(R7NativeOrderedMainScreenAllowed(true)==admitted);
   assert(R7NativeOrderedMainScreenAllowed(false,true)==admitted);
   if(fault<2){
    unsigned privateCalls=0;auto draw=[&](){++privateCalls;return S_OK;};
    auto result=R7ReplayInactiveDraw(&game,0,&left,&ld,draw,false,false);
    assert(result==(fault?R7CandidateSeedResult::Unavailable:R7CandidateSeedResult::Seeded));
    assert(privateCalls==unsigned(!fault));
   }else if(fault<8){
    const auto before=copies;
    assert(StretchRectDest(&game,&aux,nullptr,&left,nullptr,0)==S_OK);
    assert(copies==before+(admitted?2u:1u));
   }else{
    const auto before=fills;
    assert(ColorFillDest(&game,&left,nullptr,73)==S_OK);
    assert(fills==before+(admitted?2u:1u));
   }
  }
  assert((ExternalAtomicReplayEpoch==PresentEpoch)==admitted);
  currentCommand={};reset();++cases;
 }
 // Hold original COM identities across private and stock submissions.
 for(unsigned fault=0;fault<7;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  currentCommand={RenderScope::ScreenHud,ProducerToken::OutRunHudText};
  game.samples[0]=&material;
  {
   ScopedNativeVehicleStockReplay owner(replay);replay.Open(true);replay.EnterPhysical(true);
   ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Primitive,{4,0,1}});
   auto draw=[](){return S_OK;};
   R7NativeOmissionTicket ticket{};
   R7NativeStockSamplerIdentity identity;
   assert(R7ReplayInactiveDraw(&game,0,&left,&ld,draw,false,false,true,&ticket,&identity)==R7CandidateSeedResult::Seeded);
   assert(ticket.owner&&identity.mask&&material.refs==1);
   if(fault==1)game.samples[0]=&texture;
   if(fault==2)game.samples[1]=&material;
   if(fault==3)game.failSlot=0;
   if(fault==5)R7InvalidateSealedContent();
   assert(identity.Verify()==(fault==0||fault==4||fault==6));
   if(fault==4)game.samples[0]=nullptr;
   if(fault==6)R7InvalidateSealedContent();
   identity.Finish();
   R7CompleteNativeStockOmission(ticket,0,S_OK);
   assert(replay.auxiliary[0]==unsigned(!fault));
   assert(!material.refs&&!texture.refs);
   replay.LeavePhysical();replay.Close(true);
  }
  currentCommand={};++cases;
 }
 // Main-eye actual receipt sequence with exact API shapes.
 for(unsigned fault=0;fault<6;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  currentCommand={RenderScope::ScreenHud,ProducerToken::OutRunHudText};
  unsigned draws=0;
  auto draw=[&](){++draws;return S_OK;};
  {
   ScopedNativeVehicleStockReplay owner(replay);replay.Open(true);replay.EnterPhysical(true);
   for(unsigned n=0;n<4;++n){
    const unsigned eye=n/2;
    if(n==3&&fault==3)break;
    const unsigned ordinal=n%2;
    const unsigned start=fault==1&&eye?(1-ordinal)*3:ordinal*3;
    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Primitive,{4,start,1}});
    R7NativeOmissionTicket ticket{};
    auto result=R7ReplayInactiveDraw(&game,eye,eye?&right:&left,eye?&rd:&ld,draw,false,false,true,&ticket);
    if(!ExternalAtomicReplayEpoch)break;
    assert(result==R7CandidateSeedResult::Seeded&&ticket.owner);
    if(n==2&&fault==4)currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
    if(n==2&&fault==5)ActiveNativeAuxiliaryRasterShape.args[1]++;
    R7CompleteNativeStockOmission(ticket,eye,n==2&&fault==2?E_FAIL:S_OK);
    if(replay.failed)break;
   }
   replay.LeavePhysical();replay.Close(true);
  }
  assert(replay.failed==bool(fault));
  if(!fault)assert(draws==4&&replay.auxiliary[0]==2&&replay.auxiliary[1]==2&&!replay.pendingAuxCount);
  currentCommand={};++cases;
 }
 // A shared native auxiliary-only entry needs one real independently
 // initialized raster, not a fabricated left/right receipt.
 for(unsigned fault=0;fault<8;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[]{aux.pixels=10;return S_OK;})==S_OK);
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  currentCommand={RenderScope::ScreenHud,ProducerToken::OutRunHudText};
  unsigned draws=0;
  {
   ScopedNativeVehicleStockReplay owner(replay);replay.Open(true);replay.EnterPhysical(true);
   ScopedNativeAuxiliaryRasterShape shape(fault==4?NativeAuxiliaryRasterShape{}:
       NativeAuxiliaryRasterShape{NativeAuxiliaryRasterKind::Primitive,{4,0,1}});
   if(fault==1)game.samples[0]=&texture;
   if(fault==5)assert(replay.ReserveRasterTicket());
   auto draw=[&](){++draws;++aux.pixels;
    if(fault==2)currentCommand={};
    if(fault==3)return E_FAIL;
    if(fault==6)game.depth=&auxZ;
    if(fault==7)R7InvalidateSealedContent();
    return S_OK;};
   assert(R7ExecuteAuxiliaryRaster(&game,draw,false)==(fault==3?E_FAIL:S_OK));
   if(fault>=6)assert(replay.failed&&!ExternalAtomicReplayEpoch&&!replay.sharedAuxiliary);
   replay.LeavePhysical();replay.Close(true);
  }
  assert(draws==1&&replay.sharedAuxiliary==unsigned(!fault)&&replay.failed==bool(fault));
  assert(!replay.auxiliary[0]&&!replay.auxiliary[1]);
  if(!fault){
   assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
   TrackedRenderTarget=&left;game.samples[0]=&texture;bool dirty=false;
   auto composite=[&](){assert(game.samples[0]==&texture&&aux.pixels==11);return S_OK;};
   assert(R7ExecuteSceneSamplerDraw(&game,0,composite,dirty)==S_OK&&!dirty);
   assert(R7ExecuteSceneSamplerDraw(&game,1,composite,dirty)==S_OK&&!dirty);
  }
  currentCommand={};TrackedDepthStencil=&ld;++cases;
 }
 // Native independent MRT producer: one physical draw, individual
 // detached shared inputs, no fabricated left/right raster count.
 for(unsigned fault=0;fault<8;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;third.textureParent=true;third.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;thirdTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=&third;game.depth=TrackedDepthStencil=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  currentCommand={RenderScope::ScreenHud,ProducerToken::OutRunHudText};
  unsigned draws=0;
  {
   ScopedNativeVehicleStockReplay owner(replay);replay.Open(true);replay.EnterPhysical(true);
   ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Primitive,{4,0,1}});
   assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[]{aux.pixels=10;third.pixels=20;return S_OK;})==S_OK);
   assert(R7AuxiliaryFill.independentSlots==4);
   if(fault==1)game.samples[0]=&thirdTexture;
   if(fault==2)++third.textureId;
   if(fault>=6)game.samples[5]=&material;
   static unsigned releaseFault;releaseFault=fault;
   auto draw=[&](){++draws;++aux.pixels;++third.pixels;
    if(fault==3)game.rt[2]=nullptr;
    if(fault==4)currentCommand={};
    if(fault>=6)onTextureFinalRelease=+[](IDirect3DBaseTexture9* p){
     if(p!=&material)return;
     onTextureFinalRelease=nullptr;
     if(releaseFault==6)game.samples[5]=nullptr;
    };
    return fault==5?E_FAIL:S_OK;};
   assert(R7ExecuteAuxiliaryRaster(&game,draw,false)==(fault==5?E_FAIL:S_OK));
   onTextureFinalRelease=nullptr;
   assert(!replay.openRasterTicket);
   replay.LeavePhysical();replay.Close(true);
  }
  const bool accepted=!fault||fault==7;
  assert(draws==1&&replay.sharedAuxiliary==unsigned(accepted)&&replay.failed==!accepted);
  if(fault>=6)assert(!material.refs&&game.samples[5]==(fault==6?nullptr:&material));
  assert(!replay.auxiliary[0]&&!replay.auxiliary[1]);
  if(!fault){
   assert(R7ExecuteAuxiliaryTargetBind(&game,2,[]{game.rt[2]=nullptr;return S_OK;},nullptr,true)==S_OK);
   assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
   TrackedRenderTarget=&left;game.samples[0]=&texture;game.samples[1]=&thirdTexture;
   game.samples[20]=&texture;
   R7AuxiliaryFillProof inputs{aux.textureId,PresentEpoch,ExternalAtomicCandidates.generation,
      R7CandidateBoundarySerial,R7AuxiliaryContentSerial,false,true};
   R7NativeStockSamplerIdentity retainedInputs;
   game.rtGets=0;
   assert(R7AuxiliaryRasterInputsIndependent(&game,inputs,&retainedInputs));
   assert(game.rtGets==ExternalAtomicCandidates.simultaneousTargets&&retainedInputs.mask);
   game.rtGets=0;
   assert(R7AuxiliaryRasterInputsIndependent(&game,inputs,&retainedInputs,true));
   assert(game.rtGets==ExternalAtomicCandidates.simultaneousTargets);
   for(auto& e:ExternalAtomicCandidates.sharedSamples)if(e.surface==&aux)++e.revision;
   assert(!R7AuxiliaryRasterInputsIndependent(&game,inputs,&retainedInputs,true));
   for(auto& e:ExternalAtomicCandidates.sharedSamples)if(e.surface==&aux)--e.revision;
   assert(R7AuxiliaryRasterInputsIndependent(&game,inputs,&retainedInputs,true));
   game.samples[20]=&thirdTexture;
   assert(!R7AuxiliaryRasterInputsIndependent(&game,inputs,&retainedInputs,true));
   game.samples[20]=&texture;retainedInputs.Release();
   game.rt[3]=&third;
   assert(!R7AuxiliaryRasterInputsIndependent(&game,inputs));
   game.rt[3]=nullptr;game.samples[20]=nullptr;
   bool dirty=false;auto composite=[&](){assert(aux.pixels==11&&third.pixels==21);return S_OK;};
   assert(R7ExecuteSceneSamplerDraw(&game,0,composite,dirty)==S_OK&&!dirty);
   assert(R7ExecuteSceneSamplerDraw(&game,1,composite,dirty)==S_OK&&!dirty);
  }
  currentCommand={};TrackedDepthStencil=&ld;reset();++cases;
 }
 // Native shadow/HUD offscreen raster: two separately seeded exact eye
 // outputs, physical/private draw and restore, followed by entry closure.
 for(unsigned fault=0;fault<6;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;unknown.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;secondTexture.level=&unknown;secondTexture.usage=1;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  assert(StretchRectDest(&game,&right,nullptr,&unknown,nullptr,0)==S_OK);
  TrackedDepthStencil=nullptr;game.depth=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
  unsigned stock=0,mirrored=0;bool dirty=false;HRESULT hr=E_FAIL;
  {
   ScopedNativeVehicleStockReplay owner(replay);replay.Open(true);replay.EnterPhysical(true);
   for(unsigned eye=0;eye<2;++eye){
    if(eye&&fault==1)break;
    game.rt[0]=TrackedRenderTarget=eye&&fault!=2?&unknown:&aux;
    if(eye&&fault==3)currentCommand={RenderScope::ScreenHud,ProducerToken::OutRunHudText};
    auto draw=[&](){assert(replay.openRasterTicket);
      if(InternalStereoPass)++mirrored;else ++stock;
      if(eye&&fault==5&&!InternalStereoPass)assert(!replay.ReserveRasterTicket());
      return eye&&fault==4&&!InternalStereoPass?E_FAIL:S_OK;};
    assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty)&&!dirty);
    assert(hr==(eye&&fault==4?E_FAIL:S_OK));
    assert(!replay.openRasterTicket);
   }
   replay.LeavePhysical();replay.Close(true);
  }
  assert(replay.auxiliary[0]==1&&replay.auxiliary[1]==unsigned(!fault));
  assert(replay.failed==bool(fault)&&stock==(fault==1?1u:2u)&&mirrored==stock);
  currentCommand={};TrackedDepthStencil=&ld;++cases;
 }
 // Actual offscreen per-eye outputs, consecutive physical submissions.
 for(unsigned fault=0;fault<3;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;unknown.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;secondTexture.level=&unknown;secondTexture.usage=1;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  assert(StretchRectDest(&game,&right,nullptr,&unknown,nullptr,0)==S_OK);
  TrackedDepthStencil=nullptr;game.depth=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
  unsigned stock=0,mirrored=0;bool dirty=false;HRESULT hr=E_FAIL;
  {
   ScopedNativeVehicleStockReplay owner(replay);replay.Open(true);replay.EnterPhysical(true);
   for(unsigned n=0;n<4;++n){
    const unsigned eye=n/2,ordinal=n%2;
    game.rt[0]=TrackedRenderTarget=eye?&unknown:&aux;
    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,
       fault==1&&eye?(1-ordinal)*3:ordinal*3,1}});
    auto draw=[&](){if(InternalStereoPass)++mirrored;else ++stock;
      return n==2&&fault==2&&!InternalStereoPass?E_FAIL:S_OK;};
    assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty)&&!dirty);
    assert(!replay.openRasterTicket);
    if(!ExternalAtomicReplayEpoch)break;
   }
   replay.LeavePhysical();replay.Close(true);
  }
  assert(replay.failed==bool(fault));
  if(!fault)assert(stock==4&&mirrored==4&&replay.auxiliary[0]==2&&replay.auxiliary[1]==2);
  currentCommand={};TrackedDepthStencil=&ld;++cases;
 }
 // Real inter-queue producer graph: scene copy, private offscreen
 // raster and exact matching between model groups. The next queue may
 // not consume a pending left-eye receipt or match it in a later entry.
 for(unsigned fault=0;fault<5;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;unknown.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;secondTexture.level=&unknown;secondTexture.usage=1;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=true;replay.opaqueStaged=true;
  currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
  unsigned stock=0,mirrored=0;bool dirty=false;HRESULT hr=E_FAIL;
  {
   ScopedNativeVehicleStockReplay owner(replay);replay.Open(true);
   {ScopedNativeVehiclePhysical body(true);++replay.omitted[0];++replay.omitted[1];}
   replay.Close(true);assert(replay.AuxiliaryGap());
   for(unsigned eye=0;eye<2;++eye){
    if(eye&&fault==1)break;
    assert(StretchRectDest(&game,eye?&right:&left,nullptr,eye?&unknown:&aux,nullptr,0)==S_OK);
    if(!ExternalAtomicReplayEpoch)break;
    game.rt[0]=TrackedRenderTarget=eye?&unknown:&aux;TrackedDepthStencil=nullptr;game.depth=nullptr;
    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,
      {4,0,0,12,eye&&fault==2?3u:0u,1}});
    auto draw=[&](){assert(replay.openRasterTicket);
      if(InternalStereoPass)++mirrored;else ++stock;
      if(eye&&fault==3&&!InternalStereoPass)currentCommand={};
      return eye&&fault==4&&!InternalStereoPass?E_FAIL:S_OK;};
    assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty)&&!dirty);
    assert(hr==(eye&&fault==4?E_FAIL:S_OK));
    assert(!replay.openRasterTicket);
    game.rt[0]=TrackedRenderTarget=&left;
   }
   replay.Open(true);
   if(!fault){assert(!replay.failed&&!replay.pendingAuxCount&&replay.auxiliary[0]==2&&replay.auxiliary[1]==2);}
   else assert(replay.failed);
   replay.Close(true);
  }
  assert(stock==(fault==1?1u:2u)&&mirrored==stock);
  currentCommand={};TrackedDepthStencil=&ld;reset();++cases;
 }
 // Post-glass native tail: actual shared HUD copy and ColorFill
 // are paired until the leaf finishes, including color/rectangle identity.
 for(unsigned fault=0;fault<9;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;assert(ColorFillDest(&game,&aux,nullptr,72)==S_OK);
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=true;replay.opaqueStaged=replay.glassStaged=true;
  replay.opened=replay.closed=3;replay.physicalEntries=1;replay.omitted[0]=replay.omitted[1]=1;
  {
   ScopedNativeVehicleStockReplay owner(replay);assert(replay.AuxiliaryTail());
   for(unsigned eye=0;eye<2;++eye){
    if(eye&&fault==1)break;
    auto* live=eye?&right:&left;
    if(eye&&fault==5){right.desc.Width=640;cr.desc.Width=640;}
    if(eye&&fault==6)cr.desc.Format=2;
    if(eye&&fault==7){copyCallbackAt=copies+1;onCopy=[](){ExternalAtomicCandidates.eyes[1].color=&cl;};}
    const auto before=copies;
    assert(StretchRectDest(&game,&aux,nullptr,live,nullptr,0)==S_OK);
    assert(!replay.openRasterTicket);
    if(eye&&fault>=5&&fault<=7){
     assert(!ExternalAtomicReplayEpoch&&copies==before+(fault==5?2u:1u));
     break;
    }
    if(!ExternalAtomicReplayEpoch)break;
    RECT part{0,0,100,100};if(eye&&fault==3)part.right=101;
    if(eye&&fault==8){right.desc.Width=640;cr.desc.Width=640;}
    if(eye&&fault==4)fillFail=true;
    assert(ColorFillDest(&game,live,&part,eye&&fault==2?74:73)==(eye&&fault==4?E_FAIL:S_OK));
    assert(!replay.openRasterTicket);
   }
  }
  assert(replay.Ready()==(!fault));
  if(!fault)assert(replay.auxiliary[0]==2&&replay.auxiliary[1]==2&&cl.pixels==73&&cr.pixels==73);
  assert(!cl.refs&&!cr.refs);
  right.desc={};cr.desc={};ExternalAtomicCandidates.eyes[1].color=&cr;
  currentCommand={};reset();++cases;
 }
 // Native scene-derived partial copies preserve the already initialized
 // untouched pixels on both physical and private attachments.
 for(unsigned fault=0;fault<9;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;
  left.pixels=11;left.edge=12;cl.pixels=21;cl.edge=22;
  right.pixels=31;right.edge=32;cr.pixels=41;cr.edge=42;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  left.pixels=13;cl.pixels=23;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
  if(fault==1)currentCommand={};
  if(fault==2)copyCallbackAt=3;
  if(fault==3)copyCallbackAt=4;
  if(fault==2||fault==3)onCopy=[](){currentCommand={};};
  if(fault==4)copyFail=4;
  if(fault==5)copyReentry=3;
  if(fault==6)ActiveOcclusionQueries=1;
  if(fault==7)++aux.textureId;
  RECT part{0,0,100,100};
  {
   ScopedNativeVehicleStockReplay owner(replay);replay.Open(true);
   assert(StretchRectDest(&game,fault==8?&right:&left,nullptr,&aux,&part,0)==S_OK);
   assert(!replay.openRasterTicket);
   replay.Close(true);
  }
  assert(aux.pixels==(fault==8?31u:13u)&&aux.edge==12);
  assert((ExternalAtomicReplayEpoch==PresentEpoch)==(fault==0));
  assert(copies==(fault==0||fault==3||fault==4?4u:3u));
  if(!fault){
   assert(privateAlloc==1&&privateCopies[0].pixels==23&&privateCopies[0].edge==22);
   game.samples[0]=&texture;bool dirty=false;unsigned draws=0;
   auto draw=[&](){++draws;assert(game.samples[0]==&privateTextures[0]);return S_OK;};
   currentCommand={};assert(R7ExecuteSceneSamplerDraw(&game,0,draw,dirty)==S_OK&&!dirty&&draws==1);
  }
  currentCommand={};++cases;
 }
 // Actual native physical copy/resolve graph: each eye seeds an
 // independent RTT and composites it back to that eye in FIFO order.
 for(unsigned fault=0;fault<10;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;unknown.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;secondTexture.level=&unknown;secondTexture.usage=1;
  left.pixels=11;cl.pixels=21;right.pixels=31;cr.pixels=41;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  currentCommand={RenderScope::ScreenHud,ProducerToken::OutRunHudText};
  {
   ScopedNativeVehicleStockReplay owner(replay);
   for(unsigned group=0;group<3;++group){
    replay.Open(true);
    {ScopedNativeVehiclePhysical body(true);++replay.omitted[0];++replay.omitted[1];}
    if(group==2){
     ScopedNativeVehiclePhysical copyOwner(true);
     for(unsigned eye=0;eye<2;++eye){
      auto* live=eye?&right:&left;auto* output=eye?&unknown:&aux;
      if(eye&&fault==1)break;
      if(eye&&fault==2){copyFail=copies+2;}
      if(eye&&fault==3){copyCallbackAt=copies+1;onCopy=[](){currentCommand={};};}
      if(eye&&fault==4){copyCallbackAt=copies+1;onCopy=[](){assert(!ActiveNativeVehicleStockReplay->ReserveRasterTicket());};}
      if(eye&&fault==8){output->desc.Width=640;privateCopies[privateAlloc].desc.Width=640;}
      if(eye&&fault==9){output->desc.Format=2;privateCopies[privateAlloc].desc.Format=2;}
      const auto before=copies;
      assert(StretchRectDest(&game,live,nullptr,output,nullptr,eye&&fault==5?1:0)==S_OK);
      assert(!replay.openRasterTicket);
      if(eye&&fault>=8)assert(copies==before+2&&replay.failed&&!ExternalAtomicReplayEpoch);
      if(!ExternalAtomicReplayEpoch)break;
      RECT part{0,0,100,100};if(eye&&fault==6)part.right=101;
      if(eye&&fault==7){copyCallbackAt=copies+2;onCopy=[](){++R7CandidateBoundarySerial;};}
      assert(StretchRectDest(&game,output,nullptr,live,&part,0)==S_OK);
      if(!(eye&&fault==7))assert(!replay.openRasterTicket);
     }
    }
    replay.Close(true);
   }
  }
  assert(replay.Ready()==(!fault));
  if(!fault){assert(copies==8&&replay.auxiliary[0]==2&&replay.auxiliary[1]==2);
   assert(left.pixels==11&&right.pixels==31&&cl.pixels==21&&cr.pixels==41);}
  currentCommand={};reset();++cases;
 }
 // Two independently seeded scene RTT routes: identical sampler slots
 // and copy rectangles are insufficient when the logical allocation differs.
 for(unsigned fault=0;fault<2;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;
  unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;
  left.pixels=11;cl.pixels=21;right.pixels=31;cr.pixels=41;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  assert(StretchRectDest(&game,&right,nullptr,&unknown,nullptr,0)==S_OK);
  assert(StretchRectDest(&game,&right,nullptr,&third,nullptr,0)==S_OK);
  NativeAuxiliaryInputGraph l{},r{};bool dirty=false;
  game.samples[0]=game.samples[20]=&texture;
  auto draw=[](){return S_OK;};
  assert(R7ExecuteSceneSamplerDraw(&game,0,draw,dirty,false,nullptr,nullptr,0,&l)==S_OK&&!dirty);
  game.samples[0]=game.samples[20]=fault?&thirdTexture:&secondTexture;
  assert(R7ExecuteSceneSamplerDraw(&game,1,draw,dirty,false,nullptr,nullptr,0,&r)==S_OK&&!dirty);
  assert(l.sceneRoles[0]==1&&l.sceneRoles[20]==1&&r.sceneRoles[0]==1+fault&&r.sceneRoles[20]==1+fault);
  assert(l.Same(r)==(!fault));
  game.samples[0]=game.samples[20]=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  currentCommand={RenderScope::ScreenHud,ProducerToken::OutRunHudText};
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);
   {ScopedNativeVehiclePhysical body(true);++replay.omitted[0];++replay.omitted[1];}
   {ScopedNativeVehiclePhysical copyOwner(true);
    const auto before=copies;
    assert(StretchRectDest(&game,&aux,nullptr,&left,nullptr,0)==S_OK);
    assert(StretchRectDest(&game,fault?&third:&unknown,nullptr,&right,nullptr,0)==S_OK);
    assert(copies==before+4&&left.pixels==11&&right.pixels==31);
   }
   replay.Close(true);
  }
  assert(replay.failed==bool(fault)&&bool(ExternalAtomicReplayEpoch)==(!fault));
  currentCommand={};reset();++cases;
 }
 // Shared HUD copy to live eyes: each physical copy is mirrored once,
 // paired with exact rectangle/filter, source role and content identity.
 for(unsigned fault=0;fault<8;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;
  assert(ColorFillDest(&game,&aux,nullptr,72)==S_OK);
  unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;
  if(fault==7)assert(ColorFillDest(&game,&unknown,nullptr,73)==S_OK);
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  currentCommand={RenderScope::ScreenHud,ProducerToken::OutRunHudText};
  {
   ScopedNativeVehicleStockReplay owner(replay);
   for(unsigned group=0;group<3;++group){
    replay.Open(true);
    {ScopedNativeVehiclePhysical body(true);++replay.omitted[0];++replay.omitted[1];}
    if(group==2){
     ScopedNativeVehiclePhysical copyOwner(true);
     for(unsigned eye=0;eye<2;++eye){
      if(eye&&fault==1)break;
      if(eye&&fault==2)copyFail=copies+2;
      if(eye&&fault==3){copyCallbackAt=copies+1;onCopy=[](){currentCommand={};};}
      if(eye&&fault==5){copyCallbackAt=copies+1;onCopy=[](){++aux.textureId;};}
      if(eye&&fault==6){copyCallbackAt=copies+2;onCopy=[](){++aux.textureId;};}
      RECT rect{0,0,100,100};if(eye&&fault==4)rect.right=101;
      assert(StretchRectDest(&game,eye&&fault==7?&unknown:&aux,nullptr,eye?&right:&left,&rect,0)==S_OK);
      if(!ExternalAtomicReplayEpoch)break;
     }
    }
    replay.Close(true);
   }
  }
  assert(replay.Ready()==(!fault));
  if(!fault)assert(copies==4&&replay.auxiliary[0]==1&&replay.auxiliary[1]==1&&
      left.pixels==72&&right.pixels==72&&cl.pixels==72&&cr.pixels==72);
  currentCommand={};reset();++cases;
 }
 // Binding receipt ownership must not cross a native command change.
 for(unsigned fault=0;fault<4;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;game.rt[0]=TrackedRenderTarget=&aux;TrackedDepthStencil=nullptr;
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[]{aux.pixels=10;return S_OK;})==S_OK);
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  currentCommand={RenderScope::ScreenHud,ProducerToken::OutRunHudText};
  {
   ScopedNativeVehicleStockReplay owner(replay);replay.Open(true);
   assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[&](){
    if(fault==1)currentCommand={};return S_OK;
   })==S_OK);
   if(fault==2)currentCommand={};
   assert(R7ExecuteAuxiliaryTargetBind(&game,0,[&](){
    game.rt[0]=&left;if(fault==3)++replay.physicalEntries;return S_OK;
   },&left,true)==S_OK);
   replay.Close(true);
  }
  TrackedRenderTarget=&left;game.samples[0]=&texture;currentCommand={};
  bool dirty=false;unsigned draws=0;auto draw=[&](){++draws;return S_OK;};
  assert(R7ExecuteSceneSamplerDraw(&game,0,draw,dirty)==(fault?E_FAIL:S_OK)&&!dirty);
  assert(draws==unsigned(!fault));TrackedDepthStencil=&ld;++cases;
 }
 // Alternate an actual full MRT clear across both eye producers while
 // retaining the exact color/depth allocations. The stock RTT can only
 // describe the latest physical producer; stale eye content cannot sample.
 for(unsigned fault=0;fault<10;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;
  left.pixels=11;cl.pixels=21;right.pixels=31;cr.pixels=41;
  unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  assert(StretchRectDest(&game,&left,nullptr,&unknown,nullptr,0)==S_OK);
  assert(StretchRectDest(&game,&left,nullptr,&third,nullptr,0)==S_OK);
  game.rt[0]=TrackedRenderTarget=&unknown;game.rt[2]=&third;
  const bool depth=fault==0||fault==8||fault==9;
  TrackedDepthStencil=nullptr;
  if(depth){game.depth=TrackedDepthStencil=&auxZ;auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;
    auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;}
  unsigned stock=0,replay=0,value=50;bool dirty=false;HRESULT hr=E_FAIL;
  auto clear=[&](){
   if(InternalStereoPass)++replay;else ++stock;
   game.rt[0]->pixels=value;game.rt[2]->pixels=value+1;
   if(game.depth)game.depth->pixels=value+2;
   return fault==7&&value==60&&InternalStereoPass?E_FAIL:S_OK;
  };
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,depth?7u:1u,true)&&!dirty&&hr==S_OK);
  assert(privateAlloc==3&&stock==1&&replay==1);
  assert(StretchRectDest(&game,&right,nullptr,&aux,nullptr,0)==S_OK);
  game.samples[0]=&texture;value=60;
  if(fault==1)game.vp.Width=700;
  if(fault==2)++unknown.textureId;
  if(fault==3)++third.textureId;
  if(fault==4)game.samples[0]=nullptr;
  if(fault==5)game.samples[1]=&privateTextures[0];
  if(fault==6)createFail=true;
  if(fault==9)depthTagged=false;
  const auto handled=R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,depth?7u:1u,true);
  auto& leftPrimary=ExternalAtomicCandidates.sceneCopies[2];
  auto& rightPrimary=ExternalAtomicCandidates.sceneCopies[3];
  auto& leftSecondary=ExternalAtomicCandidates.sceneCopies[4];
  auto& rightSecondary=ExternalAtomicCandidates.sceneCopies[5];
  if(fault==1||fault==2||fault==3||fault==5||fault==6||fault==9){
   assert(!handled&&!dirty&&stock==1&&replay==1&&!rightPrimary.stock&&!rightSecondary.stock);
  }else if(fault==7){
   assert(handled&&!dirty&&hr==S_OK&&stock==2&&replay==2&&!ExternalAtomicReplayEpoch);
   assert(!rightPrimary.stock&&!rightSecondary.stock);
  }else if(fault==4){
   // Without a current source eye, only the existing left owner can clear.
   assert(handled&&!dirty&&hr==S_OK&&stock==2&&replay==2&&privateAlloc==4);
   assert(leftPrimary.epoch==PresentEpoch&&!rightPrimary.stock);
  }else{
   assert(handled&&!dirty&&hr==S_OK&&stock==2&&replay==2&&privateAlloc==6);
   assert(!leftPrimary.epoch&&!leftSecondary.epoch&&rightPrimary.epoch==PresentEpoch&&rightSecondary.epoch==PresentEpoch);
   assert(privateCopies[4].pixels==60&&privateCopies[5].pixels==61);
   if(depth){
    assert(game.depthCreates==2&&rightPrimary.mirrorDepth==&privateZ[1]);
    // Real RT and Z bind hooks carry the live same-eye lease even
    // though the other eye still owns inactive allocations for both RTTs.
    assert(R7ExecuteAuxiliaryTargetBind(&game,2,[]{return S_OK;},&third,true)==S_OK);
    assert(rightPrimary.depthSerial==R7AuxiliaryContentSerial);
    assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{return S_OK;},&unknown,true)==S_OK);
    assert(rightPrimary.depthSerial==R7AuxiliaryContentSerial);
    assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ,true,[]{return S_OK;})==S_OK);
    assert(rightPrimary.depthSerial==R7AuxiliaryContentSerial&&!leftPrimary.depthSerial);
   }
   // The downstream raster sees the current right private source.
   auto draw=[&](){if(InternalStereoPass){assert(game.samples[0]==&privateTextures[3]);++replay;}
    else{assert(game.samples[0]==&texture);++stock;}++game.rt[0]->pixels;return S_OK;};
   assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty)&&!dirty&&hr==S_OK);
   assert(privateCopies[4].pixels==61&&unknown.pixels==61);
   // Switch back via a new real left source. Full clear reuses both old
   // left color surfaces and (if present) its own non-discard depth.
   assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
   value=70;
   assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,depth?7u:1u,true)&&!dirty&&hr==S_OK);
   assert(privateAlloc==6&&leftPrimary.epoch==PresentEpoch&&leftSecondary.epoch==PresentEpoch&&
       !rightPrimary.epoch&&!rightSecondary.epoch&&privateCopies[1].pixels==70&&privateCopies[2].pixels==71);
   if(depth)assert(game.depthCreates==2&&leftPrimary.mirrorDepth==&privateZ[0]&&privateZ[0].pixels==72);
   game.rt[0]=TrackedRenderTarget=&left;game.rt[2]=nullptr;game.depth=TrackedDepthStencil=nullptr;
   game.samples[0]=&secondTexture;game.samples[1]=&thirdTexture;
   unsigned composites=0;auto composite=[&](){++composites;assert(game.samples[0]==&privateTextures[1]&&game.samples[1]==&privateTextures[2]);return S_OK;};
   assert(R7ExecuteSceneSamplerDraw(&game,0,composite,dirty)==S_OK&&!dirty&&composites==1);
   assert(R7ExecuteSceneSamplerDraw(&game,1,composite,dirty)==E_FAIL&&!dirty&&composites==1);
  }
  TrackedDepthStencil=&ld;reset();assert(!aux.refs&&!unknown.refs&&!third.refs&&!auxZ.refs&&!privateZ[0].refs&&!privateZ[1].refs);++cases;
 }
 // A live retained depth lease may switch eyes ONLY with an explicit
 // opposite eye source and a full physical depth/stencil reset.
 for(unsigned fault=0;fault<8;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;
  left.pixels=11;cl.pixels=21;right.pixels=31;cr.pixels=41;
  unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  assert(StretchRectDest(&game,&right,nullptr,&unknown,nullptr,0)==S_OK);
  assert(StretchRectDest(&game,&left,nullptr,&third,nullptr,0)==S_OK);
  game.rt[0]=TrackedRenderTarget=&third;game.depth=TrackedDepthStencil=&auxZ;
  auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;
  unsigned stock=0,replay=0,value=40;bool dirty=false;HRESULT hr=E_FAIL;
  auto clear=[&](){if(InternalStereoPass)++replay;else ++stock;
    game.rt[0]->pixels=value;game.depth->pixels=value+1;return S_OK;};
  game.samples[0]=&texture;
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true)&&!dirty&&hr==S_OK);
  auto& a=ExternalAtomicCandidates.sceneCopies[2];
  auto& b=ExternalAtomicCandidates.sceneCopies[3];
  assert(a.depthSerial==R7AuxiliaryContentSerial&&a.mirrorDepth==&privateZ[0]);
  game.samples[0]=fault==5?nullptr:&secondTexture;value=50;
  if(fault==3)game.vp.Width=799;
  if(fault==4)game.failDepthCreate=true;
  if(fault==6)game.samples[1]=&texture;
  if(fault==7)game.failBind=game.binds+1;
  const DWORD flags=fault==1?3u:fault==2?1u:7u;
  const bool handled=R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,flags,true);
  if((fault>=1&&fault<=4)||fault==6){
   assert(!handled&&!dirty&&stock==1&&replay==1&&!b.stock&&a.depthSerial==R7AuxiliaryContentSerial);
  }else if(fault==7){
   assert(handled&&!dirty&&hr==S_OK&&stock==2&&replay==1&&!ExternalAtomicReplayEpoch&&!b.stock);
  }else if(fault==5){
   assert(handled&&!dirty&&hr==S_OK&&stock==2&&replay==2&&a.depthSerial==R7AuxiliaryContentSerial&&!b.stock);
   assert(game.depthCreates==1&&privateZ[0].pixels==51);
  }else{
   assert(handled&&!dirty&&hr==S_OK&&stock==2&&replay==2&&game.depthCreates==2);
   assert(!a.epoch&&!a.depthSerial&&b.epoch==PresentEpoch&&b.depthSerial==R7AuxiliaryContentSerial&&
      b.mirrorDepth==&privateZ[1]&&privateZ[1].pixels==51&&privateZ[0].pixels==41);
   game.samples[0]=&texture;value=60;
   assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true)&&!dirty&&hr==S_OK);
   assert(a.depthSerial==R7AuxiliaryContentSerial&&a.mirrorDepth==&privateZ[0]&&privateZ[0].pixels==61&&
       !b.epoch&&!b.depthSerial&&game.depthCreates==2&&privateAlloc==4);
  }
  TrackedDepthStencil=&ld;reset();assert(!auxZ.refs&&!privateZ[0].refs&&!privateZ[1].refs);++cases;
 }
 // Exact INTZ texture creation -> native depth producer -> physical
 // detach -> eye-specific depth sampler. Both texture parents and Z
 // surfaces remain owned until reset. No standalone Z is substituted.
 for(unsigned fault=0;fault<19;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;
  if(fault==1)depthTexture.wrongDevice=true;
  if(fault==18)api.unsupported=true;
  HANDLE shared=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,fault==2?2u:1u,D3DUSAGE_DEPTHSTENCIL,
      R7SampleableDepthFormat,0,&out,fault==3?&shared:nullptr)==S_OK&&out==&depthTexture);
  assert(bool(auxZ.depthTextureId)==(fault!=1&&fault!=2&&fault!=3&&fault!=18));
  assert(!api.refs&&api.checks==unsigned(fault!=1&&fault!=2&&fault!=3));
  if(fault==4)auxZ.depthTextureId=0;
  privateCreate=true;left.pixels=11;cl.pixels=21;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=&auxZ;
  unsigned stock=0,replay=0;bool dirty=false;HRESULT hr=E_FAIL;
  if(fault==6)createFail=true;
  if(fault==7)privateDepthTextures[0].wrongDevice=true;
  auto clear=[&](){if(InternalStereoPass)++replay;else ++stock;
    game.rt[0]->pixels=5;game.depth->pixels=77;return S_OK;};
  const bool handled=R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,fault==5?3u:7u,true);
  auto& c=ExternalAtomicCandidates.sceneCopies[0];
  if((fault>=1&&fault<=7)||fault==18){
   assert(!handled&&!dirty&&!stock&&!replay&&!c.stockDepthTexture&&!c.depthTextureEpoch);
   TrackedDepthStencil=&ld;reset();++cases;continue;
  }
  assert(handled&&!dirty&&hr==S_OK&&stock==1&&replay==1&&depthTextureAlloc==1&&!game.depthCreates);
  assert(c.stockDepthTexture==&depthTexture&&c.mirrorDepthTexture==&privateDepthTextures[0]&&
    c.stockDepth==&auxZ&&c.mirrorDepth==&privateZ[0]&&c.depthTextureId==auxZ.depthTextureId&&
    c.depthTextureEpoch==PresentEpoch&&auxZ.pixels==77&&privateZ[0].pixels==77);
  // Real same-eye depth raster and detach. Other main-eye serials must
  // not discard the immutable depth sample.
  auto drawDepth=[&](){++game.depth->pixels;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,drawDepth,false,hr,dirty)&&!dirty&&hr==S_OK);
  assert(auxZ.pixels==78&&privateZ[0].pixels==78&&depthTextureAlloc==1);
  assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
  TrackedDepthStencil=nullptr;
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
  TrackedRenderTarget=&left;R7InvalidateSealedContent();
  game.samples[0]=game.samples[16]=&depthTexture;
  if(fault==8)game.depth=&auxZ; // physical feedback despite null tracked Z
  if(fault==9)game.depth=&privateZ[0];
  if(fault==10)++auxZ.depthTextureId;
  if(fault==11)privateZ[0].desc.Format=D3DFMT_D24S8;
  if(fault==12)assert(R7AuxiliaryTextureUpdateDest(&game,&depthTexture,&material)==E_FAIL);
  if(fault==13)game.samples[0]=&privateDepthTextures[0];
  if(fault==14)game.failSet=1;
  if(fault==15)c.depthTextureEpoch=0;
  unsigned consumers=0;
  auto consume=[&](){++consumers;assert(game.samples[0]==&privateDepthTextures[0]&&
      game.samples[16]==&privateDepthTextures[0]&&privateZ[0].pixels==78);return S_OK;};
  const auto sampleHr=R7ExecuteSceneSamplerDraw(&game,0,consume,dirty);
  assert(sampleHr==(fault>=8&&fault<=15?E_FAIL:S_OK)&&!dirty);
  assert(consumers==unsigned(fault<8||fault>15));
  if(fault!=13)assert(game.samples[0]==&depthTexture&&game.samples[16]==&depthTexture);
  if(fault==0||fault>=16){
   assert(R7ExecuteSceneSamplerDraw(&game,1,consume,dirty)==E_FAIL&&!dirty&&consumers==1);
   // A new scene RTT may derive its eye solely from the exact depth
   // texture, without a color sampler.
   unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
   secondTexture.level=&unknown;secondTexture.usage=1;
   game.rt[0]=TrackedRenderTarget=&unknown;
   auto newClear=[](){game.rt[0]->pixels=9;return S_OK;};
   assert(R7TrySceneAuxiliaryRaster(&game,newClear,true,hr,dirty,1,true)&&!dirty&&hr==S_OK);
   auto newDraw=[&](){game.rt[0]->pixels+=InternalStereoPass?privateZ[0].pixels:auxZ.pixels;return S_OK;};
   assert(R7TrySceneAuxiliaryRaster(&game,newDraw,false,hr,dirty)&&!dirty&&hr==S_OK);
   assert(unknown.pixels==87&&privateCopies[1].pixels==87);
   if(fault==17){
    // A texture upload to the private parent also retires the epoch.
    assert(R7AuxiliaryTextureUpdateDest(&game,&material,&privateDepthTextures[0])==E_FAIL&&!ExternalAtomicReplayEpoch);
   }
  }
  game.depth=nullptr;TrackedDepthStencil=&ld;
  reset();assert(!auxZ.refs&&!privateZ[0].refs&&!depthTexture.refs&&!privateDepthTextures[0].refs);++cases;
 }
 // Depth-only tagged RT0: the color mirror remains uninitialized;
 // depth can be consumed after detach, while color is rejected until
 // the same eye receives a full color seed.
 for(unsigned fault=0;fault<15;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;left.pixels=11;cl.pixels=21;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&unknown;game.depth=TrackedDepthStencil=&auxZ;
  game.samples[0]=&texture;game.colorMask=0;
  unsigned stock=0,mirrored=0;bool dirty=false;HRESULT hr=E_FAIL;
  auto clear=[&](){if(InternalStereoPass)++mirrored;else ++stock;game.depth->pixels=77;return S_OK;};
  if(fault==1)game.samples[0]=nullptr;
  if(fault==2)game.vp.Width=799;
  if(fault==3)game.rt[2]=&third;
  const bool admitted=R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,fault==4?2u:6u,true);
  if(fault>=1&&fault<=4){assert(!admitted&&!dirty&&!stock&&!mirrored);TrackedDepthStencil=&ld;reset();++cases;continue;}
  assert(admitted&&!dirty&&hr==S_OK&&stock==1&&mirrored==1);
  auto& e=ExternalAtomicCandidates.sceneCopies[2];
  assert(e.stock==&unknown&&!e.colorValid&&e.depthTextureEpoch==PresentEpoch);
  assert(e.mirror->pixels==0&&e.mirrorDepth->pixels==77);
  if(fault==5)game.colorMask=15;
  if(fault==6)game.colorMaskFail=true;
  auto raster=[&](){if(InternalStereoPass)++mirrored;else ++stock;++game.depth->pixels;
    if((fault==7||fault==10)&&InternalStereoPass){game.colorMask=15;game.colorMaskSetFail=fault==10;}
    return S_OK;};
  const bool handled=R7TrySceneAuxiliaryRaster(&game,raster,false,hr,dirty);
  if(fault==5||fault==6){assert(!handled&&!dirty&&stock==1&&mirrored==1);TrackedDepthStencil=&ld;reset();++cases;continue;}
  if(fault==10){assert(handled&&dirty&&hr==E_FAIL&&stock==1&&mirrored==2&&!ExternalAtomicReplayEpoch);TrackedDepthStencil=&ld;reset();++cases;continue;}
  assert(handled&&!dirty&&hr==S_OK&&stock==2&&mirrored==2);
  if(fault==7){assert(!ExternalAtomicReplayEpoch&&!game.colorMask);TrackedDepthStencil=&ld;reset();++cases;continue;}
  assert(e.mirrorDepth->pixels==78&&e.mirror->pixels==0&&!e.colorValid);
  if(fault>=11){
   if(fault==11)game.vp.Width=799;
   if(fault==12)game.clip.right=799;
   if(fault==13)game.rt[2]=&third;
   auto partial=[](){assert(false);return E_FAIL;};
   assert(!R7TrySceneAuxiliaryRaster(&game,partial,true,hr,dirty,1,fault!=14)&&!dirty&&!e.colorValid);
   game.vp={};game.clip={};game.rt[2]=nullptr;
  }
  if(fault==9){
   game.colorMask=15;
   auto color=[](){game.rt[0]->pixels=91;return S_OK;};
   assert(R7TrySceneAuxiliaryRaster(&game,color,true,hr,dirty,1,true)&&!dirty&&hr==S_OK&&e.colorValid);
  }
  assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
  TrackedDepthStencil=nullptr;
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
  TrackedRenderTarget=&left;game.samples[0]=&depthTexture;
  unsigned consumed=0;auto depthConsume=[&](){++consumed;assert(game.samples[0]==e.mirrorDepthTexture);return S_OK;};
  assert(R7ExecuteSceneSamplerDraw(&game,0,depthConsume,dirty)==S_OK&&!dirty&&consumed==1);
  assert(R7ExecuteSceneSamplerDraw(&game,1,depthConsume,dirty)==E_FAIL&&!dirty&&consumed==1);
  game.samples[0]=&secondTexture;
  auto colorConsume=[&](){++consumed;assert(game.samples[0]==e.mirrorTexture);return S_OK;};
  assert(R7ExecuteSceneSamplerDraw(&game,0,colorConsume,dirty)==(fault==9?S_OK:E_FAIL)&&!dirty);
  assert(consumed==(fault==9?2u:1u));
  if(fault==8){assert(StretchRectDest(&game,&unknown,nullptr,&left,nullptr,0)==S_OK&&!ExternalAtomicReplayEpoch);}
  TrackedDepthStencil=&ld;reset();++cases;
 }
 // Mixed native compositor: both color and INTZ from one exact eye,
 // duplicate vertex input, late attachment alias, failed setter and Reset.
 for(unsigned eye=0;eye<2;++eye)for(unsigned fault=0;fault<14;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;
  assert(StretchRectDest(&game,eye?&right:&left,nullptr,&aux,nullptr,0)==S_OK);
  unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&unknown;game.depth=TrackedDepthStencil=&auxZ;
  game.samples[0]=&texture;
  bool dirty=false;HRESULT hr=E_FAIL;
  auto clear=[](){game.rt[0]->pixels=31;game.depth->pixels=47;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true)&&!dirty&&hr==S_OK);
  auto& e=ExternalAtomicCandidates.sceneCopies[2+eye];
  assert(e.colorValid&&e.depthTextureEpoch==PresentEpoch);
  assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
  TrackedDepthStencil=nullptr;
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
  TrackedRenderTarget=&left;
  game.samples[0]=&secondTexture;game.samples[1]=&depthTexture;game.samples[20]=&secondTexture;
  game.samples[5]=&material;
  game.sets=0;game.rtGets=0;
  if(fault==1)game.depth=&auxZ;
  if(fault==2)game.onSet=[](){if(game.sets==2)game.rt[3]=&unknown;};
  if(fault==3)game.onSet=[](){if(game.sets==2)game.depth=&auxZ;};
  if(fault==4)game.failSet=2;
  if(fault==5)game.onSet=[](){if(game.sets==2)++ExternalAtomicCandidates.generation;};
  if(fault==8)game.onSet=[](){game.onSet=nullptr;++auxZ.depthTextureId;};
  if(fault==9)game.onSet=[](){game.onSet=nullptr;depthTexture.wrongDevice=true;};
  unsigned draws=0;
  auto consume=[&](){++draws;assert(game.samples[0]==e.mirrorTexture&&game.samples[1]==e.mirrorDepthTexture&&
      game.samples[20]==e.mirrorTexture&&e.mirror->pixels==31&&e.mirrorDepth->pixels==47);
      if(fault==6)game.rt[3]=&unknown;
      if(fault==10)++auxZ.depthTextureId;
      if(fault>=11){
       static unsigned mode;mode=fault;
       onTextureFinalRelease=+[](IDirect3DBaseTexture9* p){
        if(p!=&material)return;
        onTextureFinalRelease=nullptr;
        if(mode==11)++auxZ.depthTextureId;
        if(mode==12)depthTexture.wrongDevice=true;
        if(mode==13)game.depth=&auxZ;
       };
      }
      return S_OK;};
  hr=R7ExecuteSceneSamplerDraw(&game,fault==7?1-eye:eye,consume,dirty);
  assert(hr==(fault?E_FAIL:S_OK)&&draws==unsigned(!fault||fault==6||fault>=10));
  assert(dirty==(fault==5));
  if(!fault){
   assert(game.rtGets==4*ExternalAtomicCandidates.simultaneousTargets);
   using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
   NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
   currentCommand={RenderScope::ScreenHud,ProducerToken::OutRunHudText};
   {
    ScopedNativeVehicleStockReplay owner(replay);replay.Open(true);replay.EnterPhysical(true);
    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Primitive,{4,0,1}});
    R7NativeOmissionTicket ticket{};
    auto candidate=R7ReplayInactiveDraw(&game,eye,eye?&right:&left,eye?&rd:&ld,
         consume,false,false,true,&ticket);
    assert(candidate==R7CandidateSeedResult::Seeded&&ticket.owner&&draws==2);
    assert(game.samples[0]==&secondTexture&&game.samples[1]==&depthTexture);
    R7CompleteNativeStockOmission(ticket,eye,S_OK);
    assert(replay.auxiliary[eye]==1&&!replay.auxiliary[1-eye]);
    replay.LeavePhysical();replay.Close(true);
   }
   currentCommand={};
  }
  if(fault!=5)assert(game.samples[0]==&secondTexture&&game.samples[1]==&depthTexture&&game.samples[20]==&secondTexture);
  onTextureFinalRelease=nullptr;game.onSet=nullptr;game.rt[3]=nullptr;game.depth=nullptr;TrackedDepthStencil=&ld;reset();++cases;
 }
 // Real offscreen shadow producer plus main-eye HUD consumer in one
 // native physical entry, with alternating full INTZ resets on the same
 // stock target. Each eye must prove the same logical sampler graph and
 // actual full-clear arguments (including color, Z and stencil).
 for(unsigned fault=0;fault<10;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  assert(StretchRectDest(&game,&right,nullptr,&unknown,nullptr,0)==S_OK);
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  bool dirty=false;HRESULT hr=E_FAIL;unsigned physical=0,privateDraws=0,composites=0;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   for(unsigned group=0;group<3;++group){
    replay.Open(true);
    {ScopedNativeVehiclePhysical body(true);
     currentCommand={};
     for(unsigned eye=0;eye<2;++eye){
      auto never=[](){assert(false);return E_FAIL;};
      R7NativeOmissionTicket ticket{};
      assert(R7ReplayInactiveDraw(&game,eye,eye?&right:&left,eye?&rd:&ld,never,false,false,true,&ticket)==R7CandidateSeedResult::Seeded);
      R7CompleteNativeStockOmission(ticket,eye,S_OK);
     }
    }
    if(group==2){
     ScopedNativeVehiclePhysical auxOwner(true);
     for(unsigned eye=0;eye<2;++eye){
      currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
      ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Primitive,{4,0,1}});
      game.rt[0]=TrackedRenderTarget=&third;game.depth=TrackedDepthStencil=&auxZ;
      game.samples[0]=eye?&secondTexture:&texture;game.samples[1]=game.samples[20]=nullptr;
      if(eye&&fault==1)game.samples[20]=&secondTexture;
      const unsigned value=30+eye*10;
      auto clear=[&](){game.rt[0]->pixels=value;game.depth->pixels=value+1;return S_OK;};
      const bool known=!(eye&&fault==9);
      const auto admitted=R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true,false,false,
          known,eye&&fault==6?12u:11u,eye&&fault==7?0.5f:1.0f,eye&&fault==8?2u:1u);
      if(eye&&fault==9){assert(!admitted&&!ExternalAtomicReplayEpoch&&!dirty);break;}
      assert(admitted&&!dirty&&hr==S_OK);
      if(eye&&fault>=6){assert(!ExternalAtomicReplayEpoch&&replay.failed);break;}
      auto& e=ExternalAtomicCandidates.sceneCopies[2+eye];
      auto shadow=[&](){
       if(InternalStereoPass){++privateDraws;assert(game.rt[0]==e.mirror&&game.depth==e.mirrorDepth);}
       else ++physical;
       ++game.rt[0]->pixels;++game.depth->pixels;
       return S_OK;};
      assert(R7TrySceneAuxiliaryRaster(&game,shadow,false,hr,dirty)&&!dirty&&hr==S_OK);
      if(eye&&fault==1){assert(!ExternalAtomicReplayEpoch);break;}
      assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
      TrackedDepthStencil=nullptr;
      assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
      TrackedRenderTarget=&left;
      game.samples[0]=&thirdTexture;game.samples[1]=eye&&fault==2?nullptr:&depthTexture;
      game.samples[20]=eye&&fault==3?nullptr:&thirdTexture;
      currentCommand={RenderScope::ScreenHud,ProducerToken::OutRunHudText};
      auto consume=[&](){++composites;
       assert(game.samples[0]==e.mirrorTexture&&e.mirror->pixels==value+1);
       if(!(eye&&fault==2))assert(game.samples[1]==e.mirrorDepthTexture&&e.mirrorDepth->pixels==value+2);
       if(eye&&fault==4)++ExternalAtomicCandidates.generation;
       return S_OK;};
      R7NativeOmissionTicket ticket{};
      auto result=R7ReplayInactiveDraw(&game,eye,eye?&right:&left,eye?&rd:&ld,
          consume,false,false,true,&ticket);
      if(eye&&fault==4){assert(result==R7CandidateSeedResult::DirtyRestore);break;}
      assert(result==R7CandidateSeedResult::Seeded&&ticket.inputs.captured);
      assert(ticket.inputs.color==(eye&&fault==3?1u:(1u|(1u<<20))));
      assert(ticket.inputs.depth==(eye&&fault==2?0u:2u));
      R7CompleteNativeStockOmission(ticket,eye,eye&&fault==5?E_FAIL:S_OK);
     }
    }
    replay.Close(true);
   }
  }
  assert(replay.Ready()==(!fault));
  if(!fault)assert(physical==2&&privateDraws==2&&composites==2&&replay.auxiliary[0]==3&&replay.auxiliary[1]==3);
  else assert(!ExternalAtomicReplayEpoch||fault==4);
  currentCommand={};game.depth=nullptr;TrackedDepthStencil=&ld;reset();++cases;
 }
 // Clear normalization and deferred initialization must distinguish
 // content, not ignored API arguments, and preserve the depth bit pattern.
 {
  using namespace OutRunVR::DinoSidecar;
  assert(R7SceneClearShape(1,42,0.0f,1).Same(R7SceneClearShape(1,42,1.0f,99)));
  assert(!R7SceneClearShape(2,0,0.0f,0).Same(R7SceneClearShape(2,0,-0.0f,0)));
  NativeAuxiliaryInputGraph a{},b{};
  a.initialization=R7SceneClearShape(7,42,1.0f,0);b.initialization=a.initialization;
  assert(a.Same(b));b.initialization=R7SceneClearShape(7,43,1.0f,0);assert(!a.Same(b));
  b.initialization={};assert(!a.Same(b));++cases;
 }
 // Producer-to-consumer outside native leaf: sampler parity must
 // survive physical MRT/INTZ restoration, not just the private draw.
 // A foreign output is never legal even when it is not a sampled source.
 for(unsigned fault=0;fault<10;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  third.textureParent=fourth.textureParent=true;
  third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&third;game.rt[2]=&fourth;game.depth=TrackedDepthStencil=&auxZ;
  game.samples[0]=&texture;game.samples[20]=&texture;game.samples[5]=&material;
  HRESULT hr=E_FAIL;bool dirty=false;
  auto clear=[](){game.rt[0]->pixels=31;game.rt[2]->pixels=41;game.depth->pixels=51;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true,false,false,true,0,1.0f,0)&&!dirty&&hr==S_OK);
  static unsigned injection;injection=fault;
  game.onViewport=+[](){
   if(game.rt[0]!=&third||game.depth!=&auxZ)return;
   game.onViewport=nullptr;
   if(injection==1)game.samples[0]=&material;
   if(injection==2)game.samples[20]=nullptr;
   if(injection==3)game.samples[5]=nullptr;
   if(injection==4)game.onSample=+[](){game.onSample=nullptr;game.rt[2]=&unknown;};
   if(injection==7||injection==8)game.onScissorRead=+[](){
    game.onScissorRead=nullptr;
    if(injection==7)game.rt[2]=&unknown;
    else game.depth=&auxZ2;
   };
  };
  if(fault==6||fault==9)game.onSet=+[](){
   if(game.rt[0]==&third||game.samples[0]==&texture)return;
   game.onSet=nullptr;
   if(injection==6)game.rt[2]=&unknown;
   else game.depth=&auxZ2;
  };
  unsigned stock=0,mirrored=0;
  auto draw=[&](){
   if(InternalStereoPass){++mirrored;assert(game.samples[0]!=&texture&&game.samples[20]!=&texture);
    assert(game.rt[2]!=&unknown&&game.depth!=&auxZ2);
    if(fault==5||fault==7||fault==8)return E_FAIL;}
   else {++stock;assert(game.rt[0]==&third&&game.rt[2]==&fourth&&game.depth==&auxZ);}
   ++game.rt[0]->pixels;++game.rt[2]->pixels;++game.depth->pixels;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty));
  const bool unsafeStock=fault==4||fault==7||fault==8;
  assert(mirrored==unsigned(fault!=6&&fault!=9)&&stock==unsigned(!unsafeStock)&&dirty==unsafeStock);
  assert(hr==(unsafeStock?E_FAIL:S_OK));
  assert((ExternalAtomicReplayEpoch==PresentEpoch)==(fault==0));
  game.onViewport=nullptr;game.onSample=nullptr;game.onSet=nullptr;game.onScissorRead=nullptr;
  if(!fault){
   auto& primary=ExternalAtomicCandidates.sceneCopies[2];
   auto& secondary=ExternalAtomicCandidates.sceneCopies[4];
   assert(primary.depthTextureEpoch==PresentEpoch&&secondary.colorValid);
   assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
   TrackedDepthStencil=nullptr;
   assert(R7ExecuteAuxiliaryTargetBind(&game,2,[]{game.rt[2]=nullptr;return S_OK;},nullptr,true)==S_OK);
   assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
   TrackedRenderTarget=&left;game.samples[0]=&thirdTexture;game.samples[1]=&depthTexture;game.samples[2]=&fourthTexture;game.samples[20]=&thirdTexture;
   unsigned consumed=0;auto consumer=[&](){++consumed;
    assert(game.samples[0]==primary.mirrorTexture&&game.samples[1]==primary.mirrorDepthTexture&&game.samples[2]==secondary.mirrorTexture&&game.samples[20]==primary.mirrorTexture);
    assert(primary.mirror->pixels==32&&primary.mirrorDepth->pixels==52&&secondary.mirror->pixels==42);return S_OK;};
   assert(R7ExecuteSceneSamplerDraw(&game,0,consumer,dirty)==S_OK&&!dirty&&consumed==1);
   assert(game.samples[0]==&thirdTexture&&game.samples[1]==&depthTexture&&game.samples[2]==&fourthTexture&&game.samples[20]==&thirdTexture);
  }
  TrackedDepthStencil=&ld;reset();assert(!third.refs&&!fourth.refs&&!auxZ.refs&&!texture.refs&&!material.refs&&!depthTexture.refs);++cases;
 }
 // Full Clear capture cannot certify a stale MRT/INTZ graph after a
 // successful geometry getter mutates the physical output.
 for(unsigned fault=0;fault<4;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;third.textureParent=fourth.textureParent=true;
  third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=&fourth;game.depth=TrackedDepthStencil=nullptr;
  static unsigned injection;injection=fault;
  game.onScissorRead=+[](){
   game.onScissorRead=nullptr;
   if(injection==1)game.rt[0]=&unknown;
   if(injection==2)game.rt[2]=&unknown;
   if(injection==3)game.depth=&auxZ;
  };
  const auto captured=R7CaptureIndependentMrt(&game);
  assert(captured.Current()==(!fault));
  game.onScissorRead=nullptr;TrackedDepthStencil=&ld;reset();++cases;
 }
 // Deferred Clear and mono Clear must also end with the captured
 // physical RT0/MRT/Z graph, not the earlier geometry-only proof.
 for(unsigned fault=0;fault<4;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  static unsigned mutation;mutation=fault;
  game.onScissorRead=+[](){
   game.onScissorRead=nullptr;
   if(mutation==1)game.rt[0]=&unknown;
   if(mutation==2)game.rt[2]=&unknown;
   if(mutation==3)game.depth=&auxZ;
  };
  const auto captured=R7CaptureAuxiliaryClear(&game,0,nullptr,D3DCLEAR_TARGET);
  assert(captured.Current()==(!fault));
  TrackedDepthStencil=&ld;reset();++cases;
 }
 for(unsigned fault=0;fault<4;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  third.textureParent=fourth.textureParent=true;
  third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&third;game.rt[2]=&fourth;game.depth=TrackedDepthStencil=&auxZ;
  static unsigned mutation;mutation=fault;
  game.onScissorRead=+[](){
   game.onScissorRead=nullptr;
   if(mutation==1)game.rt[0]=&unknown;
   if(mutation==2)game.rt[2]=&unknown;
   if(mutation==3)game.depth=&auxZ2;
  };
  const auto captured=R7CaptureDeferredClearGraph(&game);
  assert(captured.Current()==(!fault));
  TrackedDepthStencil=&ld;reset();++cases;
 }
 // A retained MRT/INTZ producer publishes its leases before releasing
 // the temporary mirror reference. Mutate stock only at that final
 // Release, not during the private draw or its initial restore proof.
 for(unsigned eye=0;eye<2;++eye)for(unsigned fault=0;fault<14;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;assert(StretchRectDest(&game,eye?&right:&left,nullptr,&aux,nullptr,0)==S_OK);
  third.textureParent=fourth.textureParent=true;
  third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&third;game.rt[2]=&fourth;game.depth=TrackedDepthStencil=&auxZ;
  game.samples[0]=&texture;
  HRESULT hr=E_FAIL;bool dirty=false;
  auto clear=[](){game.rt[0]->pixels=31;game.rt[2]->pixels=41;game.depth->pixels=51;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true,false,false,true,0,1.0f,0)&&!dirty&&hr==S_OK);
  static IDirect3DSurface9* releaseTarget;releaseTarget=ExternalAtomicCandidates.sceneCopies[2+eye].mirror;
  static unsigned mutation;mutation=fault;
  unsigned stock=0,mirrored=0;
  auto draw=[&](){
   if(InternalStereoPass)++mirrored;
   else {++stock;if(fault==13){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
    onSurfaceRelease=+[](IDirect3DSurface9* released){
    if(released!=releaseTarget)return;
    onSurfaceRelease=nullptr;
    if(mutation==1)game.rt[0]=&unknown;
    if(mutation==2)game.rt[2]=&unknown;
    if(mutation==3)game.depth=&auxZ2;
    if(mutation==4)--game.clip.right;
    if(mutation==5)game.vp.MinZ=0.25f;
    if(mutation==6){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
    if(mutation==7||(mutation>=8&&mutation<=12))R7InvalidateSealedContent();
    if(mutation==8)game.rt[0]=&unknown;
    if(mutation==9)game.rt[2]=&unknown;
    if(mutation==10)game.depth=&auxZ2;
    if(mutation==11)--game.clip.right;
    if(mutation==12)game.vp.MinZ=0.25f;
   };}
   ++game.rt[0]->pixels;++game.rt[2]->pixels;++game.depth->pixels;return S_OK;
  };
  assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty));
  assert(!onSurfaceRelease&&stock==1&&mirrored==1);
  const bool physicalFault=(fault>=1&&fault<=5)||(fault>=8&&fault<=12);
  assert(dirty==physicalFault&&hr==(physicalFault?E_FAIL:S_OK));
  assert((ExternalAtomicReplayEpoch==PresentEpoch)==(!fault||fault==6||fault==13));
  if(!fault){
   auto& primary=ExternalAtomicCandidates.sceneCopies[2+eye];
   auto& secondary=ExternalAtomicCandidates.sceneCopies[4+eye];
   assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
   TrackedDepthStencil=nullptr;
   assert(R7ExecuteAuxiliaryTargetBind(&game,2,[]{game.rt[2]=nullptr;return S_OK;},nullptr,true)==S_OK);
   assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
   TrackedRenderTarget=&left;
   game.samples[0]=&thirdTexture;game.samples[1]=&depthTexture;game.samples[2]=&fourthTexture;
   unsigned draws=0;auto consume=[&](){++draws;assert(game.samples[0]==primary.mirrorTexture&&
    game.samples[1]==primary.mirrorDepthTexture&&game.samples[2]==secondary.mirrorTexture);return S_OK;};
   assert(R7ReplayInactiveDraw(&game,eye,eye?&right:&left,nullptr,consume,false,false)==R7CandidateSeedResult::Seeded&&draws==1);
  }
  TrackedDepthStencil=&ld;reset();assert(!third.refs&&!fourth.refs&&!auxZ.refs);++cases;
 }
 // The actual native omission caller must not omit body or auxiliary
 // raster after a candidate was revoked, nor revoke a newer Present.
 for(unsigned fault=0;fault<4;++fault){
  reset();using namespace OutRunVR::DinoSidecar;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=true;replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay scope(replay);
   if(fault==3){replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
    assert(replay.AuxiliaryGap());ExternalAtomicReplayEpoch=0;
    assert(!R7CaptureNativeStockOmission().owner&&replay.failed);
   }else{
    replay.Open(true);ScopedNativeVehiclePhysical physical(true);
    if(fault==1)ExternalAtomicReplayEpoch=0;
    if(fault==2){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
    const auto ticket=R7CaptureNativeStockOmission();
    assert(bool(ticket.owner)==(!fault));
    if(!fault){R7CompleteNativeStockOmission(ticket,0,S_OK);const auto second=R7CaptureNativeStockOmission();
     assert(second.owner);R7CompleteNativeStockOmission(second,1,S_OK);}
    else assert(replay.failed);
    if(fault==2)assert(ExternalAtomicReplayEpoch==PresentEpoch);
   }
  }
  reset();++cases;
 }
 // Main-eye consumer has a stock identity even before native omission.
 // The physical readback can revoke the candidate without changing stock
 // samplers; a foreign attachment or viewport prevents the stock call.
 for(unsigned fault=0;fault<5;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  privateCreate=true;assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  game.depth=TrackedDepthStencil=&ld;game.samples[0]=&texture;
  game.samples[20]=&texture;game.samples[5]=&material;
  const auto vp=game.vp;
  R7NativeStockSamplerIdentity identity;
  unsigned privateDraws=0,stockDraws=0;
  auto consume=[&](){++privateDraws;assert(game.samples[0]==&privateTextures[0]&&game.samples[20]==&privateTextures[0]);return S_OK;};
  assert(R7ReplayInactiveDraw(&game,0,&left,&ld,consume,false,false,true,nullptr,&identity)==R7CandidateSeedResult::Seeded);
  assert(identity.Captured()&&privateDraws==1&&game.samples[0]==&texture);
  if(fault==1)game.samples[5]=nullptr;
  if(fault==2)game.onSample=+[](){game.onSample=nullptr;game.rt[2]=&unknown;};
  if(fault==3)game.onSample=+[](){game.onSample=nullptr;game.vp.Width=799;};
  if(fault==4)game.onSample=+[](){game.onSample=nullptr;++ExternalAtomicCandidates.generation;};
  const bool safe=R7VerifyStockSamplerBoundary(identity,&game,&left,&ld,vp,1);
  assert(safe==(fault<2));
  if(safe)++stockDraws;
  identity.Finish();
  assert(stockDraws==unsigned(fault<2));
  if(fault==1)assert(!ExternalAtomicReplayEpoch&&game.samples[5]==nullptr);
  if(!fault)assert(ExternalAtomicReplayEpoch==PresentEpoch&&game.samples[0]==&texture&&game.samples[20]==&texture);
  TrackedDepthStencil=&ld;reset();assert(!texture.refs&&!material.refs);++cases;
 }
 // Actual main-eye sampler transaction: a late output change that
 // is not a sampled source must decline before the private raster.
 for(unsigned eye=0;eye<2;++eye)for(unsigned fault=0;fault<4;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  privateCreate=true;
  auto* live=eye?&right:&left;auto* liveZ=eye?&rd:&ld;
  assert(StretchRectDest(&game,live,nullptr,&aux,nullptr,0)==S_OK);
  game.rt[0]=live;game.depth=liveZ;TrackedDepthStencil=&ld;
  game.samples[0]=&texture;
  static unsigned mutation;mutation=fault;
  game.onSet=+[](){
   if(game.samples[0]==&texture)return;
   game.onSet=nullptr;
   if(mutation==1)game.rt[0]=&unknown;
   if(mutation==2)game.depth=&auxZ2;
   if(mutation==3)game.rt[2]=&unknown;
  };
  unsigned draws=0;auto consume=[&](){++draws;return S_OK;};
  const auto result=R7ReplayInactiveDraw(&game,eye,live,liveZ,consume,false,false);
  assert(result==(fault?R7CandidateSeedResult::Unavailable:R7CandidateSeedResult::Seeded));
  assert(draws==unsigned(!fault)&&game.rt[0]==live&&game.depth==liveZ&&!game.rt[2]);
  assert((ExternalAtomicReplayEpoch==PresentEpoch)==(!fault)&&game.samples[0]==&texture);
  game.onSet=nullptr;reset();assert(!texture.refs);++cases;
 }
 // Actual gap/tail pipeline: a live scene copy, two MRTs plus INTZ,
 // native shadow, mixed-input downstream producer and main consumer.
 // After glass, an explicit output copy also belongs to the same FIFO.
 for(unsigned raw=0;raw<3;++raw)for(unsigned tail=0;tail<2;++tail)for(unsigned fault=0;fault<9;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;
  unknown.textureParent=third.textureParent=fourth.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;fourthTexture.level=&fourth;
  secondTexture.usage=thirdTexture.usage=fourthTexture.usage=1;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=true;replay.opaqueStaged=true;
  unsigned stock=0,mirrored=0,consumers=0;bool dirty=false;HRESULT hr=E_FAIL;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   auto body=[&](){replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);};
   body();if(tail){body();body();replay.glassStaged=true;assert(replay.AuxiliaryTail());}else assert(replay.AuxiliaryGap());
   for(unsigned eye=0;eye<2;++eye){
    if(eye&&fault==1)break;
    currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
    auto* live=eye?&right:&left;auto* source=eye?&unknown:&aux;
    for(auto& sample:game.samples)sample=nullptr;
    assert(StretchRectDest(&game,live,nullptr,source,nullptr,0)==S_OK);
    if(!ExternalAtomicReplayEpoch)break;
    game.rt[0]=TrackedRenderTarget=&third;game.rt[2]=&fourth;game.depth=TrackedDepthStencil=&auxZ;
    game.samples[0]=eye?&secondTexture:&texture;
    auto clear=[](){game.rt[0]->pixels=31;game.rt[2]->pixels=41;game.depth->pixels=51;return S_OK;};
    if(raw==2){
     unsigned clears=0;
     auto freshClear=[&](){++clears;return clear();};
     {InternalPassScope upper;
      assert(R7ExecuteRawCandidateVb(&game,freshClear,false,false,7,true,0,
          eye&&fault==2?0.5f:1.0f,0)==S_OK);}
     assert(clears==2&&!InternalStereoPass&&!ExternalAtomicCandidates.sceneTransferInFlight);
    }else assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true,false,false,true,
        0,!raw&&eye&&fault==2?0.5f:1.0f,0)&&!dirty&&hr==S_OK);
    if(!ExternalAtomicReplayEpoch)break;
    auto& primary=ExternalAtomicCandidates.sceneCopies[2+eye];
    auto& secondary=ExternalAtomicCandidates.sceneCopies[4+eye];
    assert(primary.depthTextureEpoch==PresentEpoch&&secondary.colorValid);
    if(raw==1){
     unsigned rawClears=0;
     auto rawClear=[&](){
      ++rawClears;
      assert((game.rt[0]==primary.mirror&&game.rt[2]==secondary.mirror&&game.depth==primary.mirrorDepth)||
             (game.rt[0]==&third&&game.rt[2]==&fourth&&game.depth==&auxZ));
      return clear();
     };
     {InternalPassScope upper;
      assert(R7ExecuteRawCandidateVb(&game,rawClear,false,false,7,true,0,
          eye&&fault==2?0.5f:1.0f,0)==S_OK);}
     assert(rawClears==2&&!InternalStereoPass&&!ExternalAtomicCandidates.sceneTransferInFlight);
     if(!ExternalAtomicReplayEpoch)break;
    }
    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
    // Same logical roles but different physical raster geometry must not
    // match a completed first-eye receipt. A partial viewport is legal for
    // a retained producer, so it reaches the actual private + stock owner.
    if(eye&&fault==5)game.vp.Width=799;
    if(eye&&fault==6)game.clip.right=799;
    if(eye&&fault==7)game.vp.MinZ=0.25f;
    static IDirect3DSurface9* retireOnRelease=nullptr;
    retireOnRelease=primary.mirror;
    auto shadow=[&](){
     if(game.rt[0]==primary.mirror){++mirrored;assert(InternalStereoPass&&game.rt[2]==secondary.mirror&&game.depth==primary.mirrorDepth);}
     else{
      ++stock;
      if(eye&&fault==8)onSurfaceRelease=+[](IDirect3DSurface9* surface){
       if(surface!=retireOnRelease)return;
       onSurfaceRelease=nullptr;
       R7InvalidateSealedContent();game.rt[2]=&unknown;
      };
     }
     ++game.rt[0]->pixels;++game.rt[2]->pixels;++game.depth->pixels;return S_OK;};
    if(raw){InternalPassScope upper;hr=R7ExecuteRawCandidateVb(&game,shadow);dirty=hr==E_FAIL;}
    else assert(R7TrySceneAuxiliaryRaster(&game,shadow,false,hr,dirty));
    assert(!InternalStereoPass&&!ExternalAtomicCandidates.sceneTransferInFlight);
    if(eye&&fault==8){
     assert(dirty&&hr==E_FAIL&&!onSurfaceRelease&&replay.failed&&!ExternalAtomicReplayEpoch);
     assert(stock==2&&mirrored==2&&!R7CaptureNativeStockOmission().owner);
     break;
    }
    assert(!dirty&&hr==S_OK);
    if(eye&&fault>=5){assert(!ExternalAtomicReplayEpoch&&replay.failed&&stock==2&&mirrored==2);break;}
    assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
    TrackedDepthStencil=nullptr;
    assert(R7ExecuteAuxiliaryTargetBind(&game,2,[]{game.rt[2]=nullptr;return S_OK;},nullptr,true)==S_OK);
    assert(R7ExecuteAuxiliaryTargetBind(&game,0,[&](){game.rt[0]=source;return S_OK;},source,true)==S_OK);
    TrackedRenderTarget=source;
    game.samples[0]=&thirdTexture;game.samples[1]=&depthTexture;
    game.samples[2]=&fourthTexture;game.samples[20]=&thirdTexture;
    // A new actual full-clear owner infers the eye from all three
    // detached inputs, including the duplicate vertex sampler.
    if(eye&&fault==4)game.depth=&auxZ;
    auto nextClear=[](){game.rt[0]->pixels=61;return S_OK;};
    bool handled=false;
    if(raw&&!(eye&&fault==4)){
     InternalPassScope upper;hr=R7ExecuteRawCandidateVb(&game,nextClear,false,false,1,true,61);handled=true;
    }else handled=R7TrySceneAuxiliaryRaster(&game,nextClear,true,hr,dirty,1,true,false,false,true,61);
    if(eye&&fault==4){assert(!handled&&!dirty);ExternalAtomicReplayEpoch=0;break;}
    assert(handled&&!dirty&&hr==S_OK&&ExternalAtomicReplayEpoch);
    assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
    // Main replay is a physical eye draw: restore exact live eye RT/Z,
    // with the tracked left identity and retained right depth as in R7.
    TrackedRenderTarget=&left;TrackedDepthStencil=&ld;
    game.rt[0]=live;game.depth=eye?&rd:&ld;
    if(eye&&fault==3)game.samples[2]=nullptr;
    if(tail)currentCommand={RenderScope::ScreenHud,ProducerToken::OutRunHudText};
    auto consume=[&](){++consumers;
     assert(game.samples[0]==primary.mirrorTexture&&game.samples[1]==primary.mirrorDepthTexture);
     if(!(eye&&fault==3))assert(game.samples[2]==secondary.mirrorTexture);
     assert(game.samples[20]==primary.mirrorTexture);
     assert(primary.mirror->pixels==32&&primary.mirrorDepth->pixels==52&&secondary.mirror->pixels==42);
     assert(game.rt[0]==ExternalAtomicCandidates.eyes[eye].color&&game.depth==ExternalAtomicCandidates.eyes[eye].depth);
     game.rt[0]->pixels=90+eye;
     return S_OK;};
    R7NativeOmissionTicket ticket{};
    assert(R7ReplayInactiveDraw(&game,eye,live,eye?&rd:&ld,consume,false,false,true,&ticket)==R7CandidateSeedResult::Seeded);
    assert(ticket.inputs.depth==2&&ticket.inputs.color==(eye&&fault==3?(1u|(1u<<20)):(5u|(1u<<20))));
    assert(ticket.inputs.sampledColor[1].width==800&&ticket.inputs.sampledDepth[1].format==R7SampleableDepthFormat);
    assert(ticket.inputs.sampledDepth[1].height==600&&ticket.inputs.sampledColor[1].format==third.desc.Format);
    assert(game.rt[0]==live&&game.depth==(eye?&rd:&ld));
    assert(game.samples[0]==&thirdTexture&&game.samples[1]==&depthTexture);
    assert(ExternalAtomicCandidates.eyes[eye].color->pixels==90+eye);
    R7CompleteNativeStockOmission(ticket,eye,S_OK);
    game.rt[0]=&left;game.depth=nullptr;TrackedDepthStencil=nullptr;
    if(!ExternalAtomicReplayEpoch)break;
    if(tail)assert(StretchRectDest(&game,&fourth,nullptr,live,nullptr,0)==S_OK);
    if(!ExternalAtomicReplayEpoch)break;
   }
   if(!tail){body();body();}
  }
  assert(replay.Ready()==(!fault));
  if(!fault)assert(stock==2&&mirrored==2&&consumers==2&&replay.auxiliary[0]==(tail?6u:5u)+unsigned(raw==1)&&replay.auxiliary[1]==replay.auxiliary[0]);
  currentCommand={};game.depth=nullptr;TrackedDepthStencil=&ld;reset();++cases;
 }
 // Internal offscreen admission is not a global bypass. A raw
 // callback needs a live native leaf, known stock target and its actual
 // tracked graph, and may not enter an already reserved private transfer.
 for(unsigned fault=0;fault<5;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=replay.glassStaged=true;
  replay.opened=replay.closed=3;replay.omitted[0]=replay.omitted[1]=1;replay.physicalEntries=3;
  currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
  unsigned draws=0;bool dirty=false;HRESULT hr=E_FAIL;
  auto draw=[&](){++draws;return S_OK;};
  {
   ScopedNativeVehicleStockReplay owner(replay);
   ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Primitive,{4,0,1}});
   if(fault==0)ActiveNativeVehicleStockReplay=nullptr;
   if(fault==1)game.rt[0]=TrackedRenderTarget=&unknown;
   if(fault==2)ExternalAtomicCandidates.sceneTransferInFlight=true;
   if(fault==3)game.rt[0]=ExternalAtomicCandidates.sceneCopies[0].mirror;
   if(fault==4)R7VehicleStageInFlight=true;
   {InternalPassScope upper;
    assert(!R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty,0,false,false,false,
        false,0,1.0f,0,true));}
   assert(!draws&&!dirty&&!InternalStereoPass);
   assert(ExternalAtomicCandidates.sceneTransferInFlight==(fault==2));
   ActiveNativeVehicleStockReplay=&replay;
   R7VehicleStageInFlight=false;
  }
  currentCommand={};reset();++cases;
 }
 // Raw consumer promotes an exact previously cleared sparse MRT/INTZ
 // graph. The earlier stock Clear runs once; only the private eye receives
 // the deferred initialization. No partial/stale/aliased seed may publish.
 for(bool colorClear:{false,true})for(unsigned fault=0;fault<(colorClear?7u:8u);++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&unknown;game.rt[3]=&third;
  game.depth=TrackedDepthStencil=&auxZ;
  static unsigned seeds;static bool failSeed,onlyDepth;seeds=0;failSeed=fault==6;onlyDepth=colorClear;
  auto seed=+[](IDirect3DDevice9* d,DWORD flags,D3DCOLOR c,float z,DWORD st)->HRESULT{
   assert(InternalStereoPass&&flags==(onlyDepth?6u:7u)&&(onlyDepth||c==70)&&z==0.25f&&st==9&&
      d->rt[0]==&privateCopies[1]&&d->rt[3]==&privateCopies[2]&&d->depth==&privateZ[0]);
   ++seeds;if(failSeed)return E_FAIL;
   if(flags&1)d->rt[0]->pixels=d->rt[3]->pixels=c;
   d->depth->pixels=st;return S_OK;
  };
  unsigned clears=0;
  auto clear=[&](DWORD flags,D3DCOLOR c,float z,DWORD st){
   return R7ExecuteAuxiliaryClear(&game,0,nullptr,flags,[&](){
    ++clears;if(flags&1)unknown.pixels=third.pixels=c;
    if(flags&4)auxZ.pixels=st;
    return S_OK;
   },seed,c,z,st);
  };
  if(!colorClear)assert(clear(1,70,1,0)==S_OK);
  assert(clear(2,0,0.25f,0)==S_OK);
  if(fault!=1)assert(clear(4,0,1,9)==S_OK);
  assert(clears==(fault==1?2u:3u)-unsigned(colorClear)&&R7AuxiliaryFill.Current());
  if(fault==2)++auxZ.depthTextureId;
  if(fault==3)game.rt[3]=nullptr;
  if(fault==4)R7InvalidateSealedContent();
  if(fault==5)createFail=true;
  if(fault==7)game.samples[1]=&depthTexture;
  game.samples[0]=&texture;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  unsigned stock=0,mirrored=0;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   assert(replay.AuxiliaryGap());
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
   auto draw=[&](){
    if(game.rt[0]==&unknown)++stock;
    else{++mirrored;assert((colorClear||game.samples[0]==&privateTextures[0])&&game.depth==&privateZ[0]);}
    if(colorClear){for(auto* rt:game.rt)if(rt)rt->pixels=70;}
    else{++game.rt[0]->pixels;++game.depth->pixels;}return S_OK;
   };
   {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,draw,false,false,colorClear?1u:0u,colorClear,70)==S_OK);}
   assert(!InternalStereoPass&&!ExternalAtomicCandidates.sceneTransferInFlight&&stock==1);
   auto& c=ExternalAtomicCandidates.sceneCopies[2];
   if(!fault){
    assert(seeds==1&&mirrored==1&&c.stock==&unknown&&c.depthTextureEpoch==PresentEpoch&&
       c.mirrorDepth->pixels==(colorClear?9u:10u)&&auxZ.pixels==(colorClear?9u:10u)&&ExternalAtomicReplayEpoch);
    assert(replay.auxiliary[0]==1&&replay.auxiliary[1]==0);
   }else{
    assert(!mirrored&&!c.stock&&!ExternalAtomicReplayEpoch);
    assert(seeds==unsigned(fault==6||fault==7));
   }
  }
  currentCommand={};TrackedDepthStencil=nullptr;game.depth=nullptr;reset();
  assert(!auxZ.refs&&!depthTexture.refs&&!privateDepthTextures[0].refs&&!privateZ[0].refs);++cases;
 }
 // Fresh raw Clear must prove complete coverage, creation identity,
 // same-eye input and the exact physical offscreen graph before allocation.
 for(unsigned fault=0;fault<7;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&unknown;game.rt[2]=&third;
  game.depth=TrackedDepthStencil=&auxZ;game.samples[0]=&texture;
  if(fault==0)game.vp.Width=799;
  if(fault==1)game.clip.right=799;
  if(fault==2)unknown.textureId=0;
  if(fault==3)game.samples[0]=nullptr;
  if(fault==4)game.rt[2]=ExternalAtomicCandidates.sceneCopies[0].mirror;
  if(fault==5)game.depth=&auxZ2;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  unsigned draws=0;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   auto clear=[&](){++draws;assert(game.rt[0]==&unknown);return S_OK;};
   {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,fault==6?3u:7u,true)==S_OK);}
   assert(draws==1&&!ExternalAtomicCandidates.sceneCopies[2].stock&&
       !ExternalAtomicCandidates.sceneTransferInFlight&&!InternalStereoPass);
   // With no scene input, the newly proven full independent clear is
   // a shared physical producer, not a per-eye scene receipt.
   if(fault==3)assert(ExternalAtomicReplayEpoch==PresentEpoch&&R7AuxiliaryFill.Current()&&
       R7AuxiliaryFill.samplerIndependent&&replay.sharedAuxiliary==1);
   else assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
  }
  currentCommand={};TrackedDepthStencil=nullptr;game.depth=nullptr;reset();++cases;
 }
 // Raw independent full Clear before any scene copy; the real normal
 // bind owner publishes each tagged RTT only after physical detach.
 for(unsigned fault=0;fault<8;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  third.textureParent=true;third.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;thirdTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=fault==7?nullptr:&third;
  game.depth=TrackedDepthStencil=nullptr;
  if(fault==1)game.vp.Width=799;
  if(fault==2)third.textureId=0;
  if(fault==3)game.samples[0]=&texture;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  unsigned clears=0;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   auto clear=[&](){++clears;aux.pixels=81;third.pixels=82;
       if(fault==4)game.rt[2]=&unknown;
       if(fault==5)++R7AuxiliaryContentSerial;
       return fault==6?E_FAIL:S_OK;};
   {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,1,true,81)==(fault==6?E_FAIL:S_OK));}
   assert(clears==1&&!InternalStereoPass&&!ExternalAtomicCandidates.sceneTransferInFlight);
   if(!fault||fault==7){
    assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&R7AuxiliaryFill.independentSlots==4);
    assert(!R7SharedInputIdentity(&aux).Valid());
    // Exercise the production normal hook: the raw owner retains the old
    // tracked RT until the physical SetRT completes and the outer hook
    // adopts its shadow. Updating TrackedRenderTarget inside the physical
    // callback is a dirty graph, not a valid normal handoff.
    const auto beforeBinds=game.binds;
    if(!fault){
     assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
     assert(game.binds==beforeBinds+1&&game.rt[2]==nullptr&&TrackedRenderTarget==&aux);
     assert(R7SharedInputIdentity(&third).Valid()&&!R7SharedInputIdentity(&aux).Valid());
    }
    assert(SetRenderTargetDest(&game,0,&left)==S_OK);
    assert(game.binds==beforeBinds+1+unsigned(!fault)&&game.rt[0]==&left&&TrackedRenderTarget==&left);
    assert(ExternalAtomicReplayEpoch==PresentEpoch&&!replay.failed&&!ExternalAtomicCandidates.sceneTransferInFlight);
    assert(R7SharedInputIdentity(&aux).Valid()&&(fault==7||R7SharedInputIdentity(&third).Valid()));
   }else assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
  }
  currentCommand={};reset();++cases;
 }
 // Actual native raw Clear -> Draw -> normal detach -> shared sampler
 // consumer. INTZ must retain its exact creation ID and full stencil seed.
 for(unsigned tail=0;tail<2;++tail)for(unsigned depthMode=0;depthMode<2;++depthMode)for(unsigned fault=0;fault<8;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  third.textureParent=true;third.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;thirdTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=&third;
  game.depth=TrackedDepthStencil=nullptr;
  if(depthMode){
   assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
   game.depth=TrackedDepthStencil=&auxZ;
  }
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  unsigned clears=0,draws=0;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   auto body=[&](){replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);};
   body();if(tail){body();body();replay.glassStaged=true;assert(replay.AuxiliaryTail());}else assert(replay.AuxiliaryGap());
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   auto clear=[&](){++clears;return S_OK;};
   {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,depthMode?(fault==6?3u:7u):1u,true)==S_OK);}
   assert(clears==1);
   if(depthMode&&fault==6){assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());}
   else {
    assert(R7AuxiliaryFill.Current()&&replay.sharedAuxiliary==1&&!replay.openRasterTicket);
    if(depthMode)assert(R7AuxiliaryFill.independentDepthTextureId!=0);
    if(fault==1)game.samples[0]=&texture;
    if(fault==2)++R7AuxiliaryContentSerial;
    if(fault==3)game.rt[2]=&unknown;
    if(fault==5&&depthMode)++auxZ.depthTextureId;
    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
    auto draw=[&](){++draws;aux.pixels=97;third.pixels=98;if(fault==4)game.rt[2]=&unknown;return S_OK;};
    {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,draw,false,false,0,true,0,1.0f,0,fault==7)==S_OK);}
    assert(draws==1&&!InternalStereoPass&&!ExternalAtomicCandidates.sceneTransferInFlight);
    const bool positive=!fault||(!depthMode&&(fault==5||fault==6));
    if(positive){
     assert(R7AuxiliaryFill.Current()&&replay.sharedAuxiliary==2&&!replay.openRasterTicket);
     const auto beforeRt=game.binds,beforeZ=game.depthBinds;
     if(depthMode){
      // A raw native INTZ producer cannot use the depthless normal
      // handoff while its original Z is still bound. The raw owner
      // detaches Z/MRT, restores main RT/Z, then the actual normal hooks
      // adopt the physical graph without changing shadows prematurely.
      {
       InternalPassScope upper;
       assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
       assert(!game.depth&&TrackedDepthStencil==&auxZ&&R7AuxiliaryFill.Current());
       assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
       assert(R7SharedInputIdentity(&third).Valid()&&!R7SharedInputIdentity(&aux).Valid());
       assert(SetRenderTargetDest(&game,0,&left)==S_OK);
       assert(SetDepthStencilSurfaceDest(&game,&ld)==S_OK);
      }
      assert(game.rt[0]==&left&&game.depth==&ld&&TrackedRenderTarget==&aux&&TrackedDepthStencil==&auxZ);
      assert(R7SharedInputIdentity(&aux).Valid()&&R7SharedInputIdentity(&third).Valid());
      assert(SetRenderTargetDest(&game,0,&left)==S_OK);
      assert(SetDepthStencilSurfaceDest(&game,&ld)==S_OK);
      assert(game.binds==beforeRt+3&&game.depthBinds==beforeZ+3);
     }else{
      assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
      assert(R7SharedInputIdentity(&third).Valid()&&!R7SharedInputIdentity(&aux).Valid());
      assert(SetRenderTargetDest(&game,0,&left)==S_OK);
      assert(SetDepthStencilSurfaceDest(&game,&ld)==S_OK);
      assert(game.binds==beforeRt+2&&game.depthBinds==beforeZ+1);
     }
     assert(game.rt[0]==TrackedRenderTarget&&TrackedRenderTarget==&left&&
         game.depth==TrackedDepthStencil&&TrackedDepthStencil==&ld&&!game.rt[2]);
     assert(ExternalAtomicReplayEpoch==PresentEpoch&&!replay.failed&&!ExternalAtomicCandidates.sceneTransferInFlight);
     assert(R7SharedInputIdentity(&aux).Valid()&&R7SharedInputIdentity(&third).Valid());
     assert(!R7SharedInputIdentity(&auxZ).Valid());
     assert(R7SharedSamplerTextureCurrent(&game,&texture));
     game.samples[0]=&texture;
     bool dirty=false;unsigned consumed=0;
     auto consume=[&](){++consumed;assert(game.samples[0]==&texture);return S_OK;};
     assert(R7ExecuteSceneSamplerDraw(&game,0,consume,dirty)==S_OK&&!dirty&&consumed==1);
    }else assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
   }
  }
  currentCommand={};reset();++cases;
 }
 // Native raw producer -> actual raw Z/MRT detach -> physical stock RT
 // restore, without altering the outer owner's tracked attachment shadows.
 for(unsigned tail=0;tail<2;++tail)for(unsigned fault=0;fault<14;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  third.textureParent=true;third.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;thirdTexture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=&third;
  game.depth=TrackedDepthStencil=&auxZ;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  unsigned binds=0;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   auto body=[&](){replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);};
   body();if(tail){body();body();replay.glassStaged=true;assert(replay.AuxiliaryTail());}else assert(replay.AuxiliaryGap());
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   auto clear=[](){return S_OK;};
   {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,7,true)==S_OK);}
   assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.rawIndependentOwner==&replay&&replay.sharedAuxiliary==1);
   {
    InternalPassScope upper;
    // A physically identical no-op may carry the receipt, not publish it.
    if(fault==1){
     assert(R7ExecuteAuxiliaryTargetBind(&game,2,[&](){++binds;return S_OK;},&third,true)==S_OK);
     assert(R7AuxiliaryFill.Current()&&!R7SharedInputIdentity(&third).Valid());
    }
    if(fault==2)++auxZ.depthTextureId;
    if(fault==3)game.rt[1]=&unknown;
    auto bindDepth=[&](){
     ++binds;
     if(fault!=4)game.depth=nullptr;
     if(fault==5)++R7AuxiliaryContentSerial;
     return fault==6?E_FAIL:S_OK;
    };
    const auto zh=R7ExecuteAuxiliaryDepthBind(&game,nullptr,false,bindDepth);
    assert(zh==(fault==6?E_FAIL:S_OK));
    if(fault>=2&&fault<=6){
     assert(!R7AuxiliaryFill.Current()&&!R7SharedInputIdentity(&third).Valid());
    }else {
     assert(R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.independentDepth&&
         !R7AuxiliaryFill.depthFlags&&!R7AuxiliaryFill.independentDepthTextureId&&TrackedDepthStencil==&auxZ);
     if(fault==7)third.textureId=0;
     if(fault==8)replay.key.pose++;
     if(fault==9)R7VehicleStageInFlight=true;
     if(fault==10)ExternalAtomicCandidates.sceneTransferInFlight=true;
     auto detach=[&](){
      ++binds;
      if(fault!=11)game.rt[2]=nullptr;
      if(fault==12)game.NativeWvp();
      if(fault==13)game.rt[1]=&unknown;
      return S_OK;
     };
     assert(R7ExecuteAuxiliaryTargetBind(&game,2,detach,nullptr,true)==S_OK);
     R7VehicleStageInFlight=false;ExternalAtomicCandidates.sceneTransferInFlight=false;
     if(fault<=1){
      assert(R7AuxiliaryFill.Current()&&R7SharedInputIdentity(&third).Valid()&&!R7SharedInputIdentity(&aux).Valid());
      assert(R7ExecuteAuxiliaryTargetBind(&game,0,[&](){
          ++binds;game.rt[0]=&left;game.vp.Width=640;game.clip.right=640;return S_OK;
      },&left,true)==S_OK);
      assert(R7SharedInputIdentity(&aux).Valid()&&R7SharedInputIdentity(&third).Valid());
      assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.independentReplacement==&left&&
          TrackedRenderTarget==&aux&&TrackedDepthStencil==&auxZ);
      assert(game.rt[0]==&left&&!game.depth&&!game.rt[2]&&game.vp.Width==640&&game.clip.right==640);
      assert(replay.sharedAuxiliary==1&&!replay.openRasterTicket&&!replay.failed);
     }else assert(!R7SharedInputIdentity(&third).Valid()&&!R7SharedInputIdentity(&aux).Valid());
    }
   }
   assert(binds==(fault>=2&&fault<=6?1u:fault<=1?3u+unsigned(fault==1):2u));
   assert(!InternalStereoPass&&!ExternalAtomicCandidates.sceneTransferInFlight);
   if(fault<=1){
    // The outer stock owner must restore its own shadow; only then may
    // main-eye consumption proceed. No fake tracking inside raw bind.
    TrackedRenderTarget=&left;TrackedDepthStencil=game.depth=&ld;
    game.samples[0]=&texture;game.samples[1]=&thirdTexture;
    assert(R7SharedSamplerTextureCurrent(&game,&texture)&&R7SharedSamplerTextureCurrent(&game,&thirdTexture));
    bool dirty=false;unsigned draws=0;
    auto consume=[&](){++draws;assert(game.samples[0]==&texture&&game.samples[1]==&thirdTexture);return S_OK;};
    assert(R7ExecuteSceneSamplerDraw(&game,0,consume,dirty)==S_OK&&!dirty&&draws==1);
   }
  }
  currentCommand={};reset();++cases;
 }
 // The real normal bind helpers rejoin the terminal raw graph without
 // borrowing an incorrect initial tracked RT/Z. Both ordering choices
 // and raw retained-main Z restore are covered.
 for(unsigned order=0;order<3;++order)for(unsigned fault=0;fault<5;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=&auxZ;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  unsigned binds=0;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   auto clear=[](){return S_OK;};
   {InternalPassScope upper;
    assert(R7ExecuteRawCandidateVb(&game,clear,false,false,7,true)==S_OK);
    assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,false,[&](){++binds;game.depth=nullptr;return S_OK;})==S_OK);
    assert(R7ExecuteAuxiliaryTargetBind(&game,0,[&](){++binds;game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
    if(order==2)assert(R7ExecuteAuxiliaryDepthBind(&game,&ld,false,[&](){++binds;game.depth=&ld;return S_OK;})==S_OK);
   }
   assert(R7AuxiliaryFill.Current()&&R7SharedInputIdentity(&aux).Valid()&&TrackedRenderTarget==&aux&&TrackedDepthStencil==&auxZ);
   if(order==2)assert(R7AuxiliaryFill.independentDepth==&ld&&!R7AuxiliaryFill.depthFlags);
   auto rt=[&](){
    R7IndependentStockRaster witness;
    assert(R7RawIndependentHandoffEligible(&game,0,&left));
    const auto h=R7ExecuteAuxiliaryTargetBind(&game,0,[&](){
     ++binds;if(fault==1)game.rt[0]=&unknown;else game.rt[0]=&left;
     if(fault==2)game.NativeWvp();
     if(fault==3)++R7AuxiliaryContentSerial;
     return fault==4?E_FAIL:S_OK;
    },&left,true,&witness);
    assert(h==(fault==4?E_FAIL:S_OK));
    if(SUCCEEDED(h))TrackedRenderTarget=&left;
    if(!fault)assert(witness.captured&&witness.Verify(&game,[]{return true;},true));
   };
   auto z=[&](){
    R7IndependentStockRaster witness;
    auto* requested=order==1?static_cast<IDirect3DSurface9*>(nullptr):&ld;
    assert(R7RawIndependentHandoffEligible(&game,4,requested));
    const auto h=R7ExecuteAuxiliaryDepthBind(&game,requested,true,[&](){
     ++binds;game.depth=requested;return S_OK;
    },&witness);
    assert(h==S_OK);TrackedDepthStencil=requested;
    assert(witness.captured&&witness.Verify(&game,[]{return true;},true));
   };
   if(order==1){z();rt();}
   else {rt();if(!fault)z();}
   if(!fault){
    assert(ExternalAtomicReplayEpoch==PresentEpoch&&R7SharedInputIdentity(&aux).Valid()&&!replay.failed);
    assert(game.rt[0]==TrackedRenderTarget&&game.depth==TrackedDepthStencil);
    assert(R7SharedSamplerTextureCurrent(&game,&texture));
    game.samples[0]=&texture;
    unsigned draws=0;bool dirty=false;
    auto consume=[&](){++draws;return S_OK;};
    assert(R7ExecuteSceneSamplerDraw(&game,0,consume,dirty)==S_OK&&!dirty&&draws==1);
   }else assert(!ExternalAtomicReplayEpoch&&!R7SharedInputIdentity(&aux).Valid());
   assert(!ExternalAtomicCandidates.sceneTransferInFlight&&!replay.openRasterTicket);
  }
  currentCommand={};reset();++cases;
 }
 // Actual R7 SetRenderTargetDest is also the R9 RT callback target.
 // The hook itself must preserve raw shadows, then adopt the normal
 // exact physical rebind without losing the already detached receipt.
 for(unsigned fault=0;fault<4;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   auto clear=[](){return S_OK;};
   {InternalPassScope upper;
    assert(R7ExecuteRawCandidateVb(&game,clear,false,false,1,true)==S_OK);
    assert(SetRenderTargetDest(&game,0,&left)==S_OK);
   }
   assert(game.rt[0]==&left&&TrackedRenderTarget==&aux&&R7SharedInputIdentity(&aux).Valid());
   const auto physical=game.binds;
   if(fault==1)game.failBind=physical+1;
   if(fault==2)game.onAttachmentBind=+[](unsigned,IDirect3DSurface9*){game.rt[0]=&unknown;};
   if(fault==3)game.onAttachmentBind=+[](unsigned,IDirect3DSurface9*){++R7AuxiliaryContentSerial;};
   assert(SetRenderTargetDest(&game,0,&left)==(fault==1?E_FAIL:S_OK));
   assert(game.binds==physical+1&&!ExternalAtomicCandidates.sceneTransferInFlight);
   if(!fault)assert(TrackedRenderTarget==&left&&R7SharedInputIdentity(&aux).Valid()&&R7SharedSamplerTextureCurrent(&game,&texture));
   else assert(!ExternalAtomicReplayEpoch&&!R7SharedInputIdentity(&aux).Valid());
  }
  currentCommand={};reset();++cases;
 }
 // A normal auxiliary raster may extend an exact retained INTZ producer
 // initialized by the raw native owner; a recycled creation tag may not.
 for(unsigned fault=0;fault<3;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=&auxZ;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   auto clear=[](){return S_OK;};
   {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,7,true)==S_OK);}
   assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.independentDepthTextureId);
   game.z=game.stencil=1;
   if(fault==1)++auxZ.depthTextureId;
   if(fault==2)R7AuxiliaryFill.depthFlags=2;
   ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
   unsigned draws=0;auto draw=[&](){++draws;return S_OK;};
   assert(R7ExecuteAuxiliaryRaster(&game,draw,false)==S_OK&&draws==1);
   if(!fault)assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&replay.sharedAuxiliary==2);
   else assert(!R7AuxiliaryFill.Current()||!R7AuxiliaryFill.samplerIndependent||!ExternalAtomicReplayEpoch);
  }
  currentCommand={};reset();++cases;
 }
 // Mixed raw/normal native graph: detached Z draw, early RT0 switch,
 // then verified remaining MRT detach and actual normal RT0 reconciliation.
 for(unsigned tail=0;tail<2;++tail)for(unsigned fault=0;fault<9;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  third.textureParent=true;third.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;thirdTexture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=&third;
  game.depth=TrackedDepthStencil=&auxZ;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  unsigned draws=0;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   auto body=[&](){replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);};
   body();if(tail){body();body();replay.glassStaged=true;assert(replay.AuxiliaryTail());}else assert(replay.AuxiliaryGap());
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   auto clear=[](){return S_OK;};
   {
    InternalPassScope upper;
    assert(R7ExecuteRawCandidateVb(&game,clear,false,false,7,true)==S_OK);
    assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,false,[&](){game.depth=nullptr;return S_OK;})==S_OK);
    assert(TrackedDepthStencil==&auxZ&&R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.independentDepth);
    if(fault==1)game.rt[2]=&unknown;
    if(fault==2)++replay.key.pose;
    if(fault==3)game.vp.Width=801;
    if(fault==4)game.depth=&auxZ;
    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
    auto draw=[&](){++draws;if(fault==5)game.NativeWvp();return S_OK;};
    assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK&&draws==1);
    if(fault>=1&&fault<=5){
     assert(!ExternalAtomicReplayEpoch&&!R7SharedInputIdentity(&aux).Valid());
    }else{
     assert(R7AuxiliaryFill.Current()&&replay.sharedAuxiliary==2&&!replay.openRasterTicket);
     assert(SetRenderTargetDest(&game,0,&left)==S_OK);
     assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.independentReplacement==&left&&
        R7SharedInputIdentity(&aux).Valid()&&!R7SharedInputIdentity(&third).Valid());
     assert(game.rt[2]==&third&&TrackedRenderTarget==&aux);
     if(fault==6){
      assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK&&draws==2);
      assert(!ExternalAtomicReplayEpoch&&!R7SharedInputIdentity(&third).Valid());
     }
     if(fault==7)++third.textureId;
    }
   }
   if(!fault||fault==7||fault==8){
    if(fault==8){
     InternalPassScope upper;assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
    }else assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
    if(fault==7)assert(!R7SharedInputIdentity(&third).Valid());
    else{
     assert(R7SharedInputIdentity(&third).Valid()&&R7SharedInputIdentity(&aux).Valid());
     assert(SetRenderTargetDest(&game,0,&left)==S_OK&&TrackedRenderTarget==&left);
     R7IndependentStockRaster witness;
     assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[&](){game.depth=nullptr;return S_OK;},&witness)==S_OK);
     TrackedDepthStencil=nullptr;
     assert(R7SharedSamplerTextureCurrent(&game,&texture)&&R7SharedSamplerTextureCurrent(&game,&thirdTexture));
     game.samples[0]=&texture;game.samples[1]=&thirdTexture;
     bool dirty=false;unsigned consumed=0;
     auto consume=[&](){++consumed;return S_OK;};
     assert(R7ExecuteSceneSamplerDraw(&game,0,consume,dirty)==S_OK&&!dirty&&consumed==1);
    }
   }
   assert(!ExternalAtomicCandidates.sceneTransferInFlight&&!replay.openRasterTicket);
  }
  currentCommand={};reset();++cases;
 }
 // Mixed normal takeover: raw depth detach -> optional normal MRT
 // detach while Z shadow is stale -> normal Z reconciliation -> actual
 // normal or raw early RT0 switch -> remaining MRT detach -> main Z.
 for(unsigned tail=0;tail<2;++tail)for(unsigned fault=0;fault<10;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  third.textureParent=true;third.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;thirdTexture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=&third;
  game.depth=TrackedDepthStencil=&auxZ;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  unsigned draws=0;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   auto body=[&](){replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);};
   body();if(tail){body();body();replay.glassStaged=true;assert(replay.AuxiliaryTail());}else assert(replay.AuxiliaryGap());
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   auto clear=[](){return S_OK;};
   {InternalPassScope upper;
    assert(R7ExecuteRawCandidateVb(&game,clear,false,false,7,true)==S_OK);
    assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,false,[&](){game.depth=nullptr;return S_OK;})==S_OK);
   }
   assert(TrackedDepthStencil==&auxZ&&R7AuxiliaryFill.Current());
   if(fault==1){
    assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
    assert(R7SharedInputIdentity(&third).Valid()&&!game.rt[2]&&TrackedDepthStencil==&auxZ);
   }
   // This is the actual normal bind helper; its outer callback owns the
   // tracked COM reference after success, not the raw helper.
   R7IndependentStockRaster zw;
   assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[&](){game.depth=nullptr;return S_OK;},&zw)==S_OK);
   TrackedDepthStencil=nullptr;
   assert(R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.independentDepth);
   // Both depth-shadow states permit bounded partial Draw, never a
   // partial initial Clear. A silent geometry/creation change retires it.
   game.vp.X=10;game.vp.Y=5;game.vp.Width=700;game.vp.Height=550;
   game.clip={12,8,690,540};
   if(fault==2)game.vp.Width=801;
   if(fault==3)game.clip.right=801;
   if(fault==4)++replay.key.pose;
   if(fault==5)game.rt[2]=&unknown;
   ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
   auto draw=[&](){++draws;if(fault==6)game.clip.right=689;return S_OK;};
   {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
   assert(draws==1);
   if(fault>=2&&fault<=6){
    assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
   }else{
    assert(R7AuxiliaryFill.Current()&&replay.sharedAuxiliary==2);
    if(fault==7){
     InternalPassScope upper;assert(SetRenderTargetDest(&game,0,&left)==S_OK);
    }
    assert(SetRenderTargetDest(&game,0,&left)==S_OK&&TrackedRenderTarget==&left);
    assert(R7SharedInputIdentity(&aux).Valid());
    if(fault!=1){
     assert(R7AuxiliaryFill.Current()&&game.rt[2]==&third);
     if(fault==8){
      // Main raw raster may still run stock but cannot acquire a
      // candidate eye, even if the physical MRT was silently removed.
      game.rt[2]=nullptr;
      const auto before=game.binds;
      {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
      assert(draws==2&&game.binds==before&&!ExternalAtomicReplayEpoch&&replay.failed);
     }else{
      if(fault==9)game.failBind=game.binds+1;
      assert(SetRenderTargetDest(&game,2,nullptr)==(fault==9?E_FAIL:S_OK));
      if(fault==9)assert(!ExternalAtomicReplayEpoch&&!R7SharedInputIdentity(&third).Valid());
     }
    }
    if(fault==0||fault==1||fault==7){
     assert(!game.rt[2]&&R7SharedInputIdentity(&third).Valid());
     R7IndependentStockRaster restore;
     assert(R7ExecuteAuxiliaryDepthBind(&game,&ld,true,[&](){game.depth=&ld;return S_OK;},&restore)==S_OK);
     TrackedDepthStencil=&ld;
     assert(game.depth==TrackedDepthStencil&&ExternalAtomicReplayEpoch==PresentEpoch);
     game.samples[0]=&texture;game.samples[1]=&thirdTexture;
     bool dirty=false;unsigned consumed=0;
     auto consume=[&](){++consumed;return S_OK;};
     assert(R7ExecuteSceneSamplerDraw(&game,0,consume,dirty)==S_OK&&!dirty&&consumed==1);
    }
   }
   assert(!ExternalAtomicCandidates.sceneTransferInFlight&&!replay.openRasterTicket);
  }
  currentCommand={};reset();++cases;
 }
 // Re-clear an owned depthless graph after raw Z detachment, with
 // either stale or reconciled Z shadow. Exact coverage and native owner
 // are required; a failed raster never earns a detached sampler receipt.
 for(unsigned shadow=0;shadow<2;++shadow)for(unsigned fault=0;fault<8;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  third.textureParent=true;third.textureId=++R7AuxiliaryCreationId;thirdTexture.level=&third;thirdTexture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=&third;game.depth=TrackedDepthStencil=&auxZ;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   assert(replay.AuxiliaryGap());
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   auto seed=[](){return S_OK;};
   {InternalPassScope upper;
    assert(R7ExecuteRawCandidateVb(&game,seed,false,false,7,true)==S_OK);
    assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,false,[&](){game.depth=nullptr;return S_OK;})==S_OK);
   }
   if(shadow){
    R7IndependentStockRaster zw;
    assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[&](){game.depth=nullptr;return S_OK;},&zw)==S_OK);
    TrackedDepthStencil=nullptr;
   }
   assert(R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.independentDepth);
   if(fault==1)game.vp.Width=799;
   if(fault==2)game.clip.right=799;
   if(fault==3)game.rt[2]=&unknown;
   if(fault==4)++replay.key.pose;
   unsigned calls=0;
   auto clear=[&](){++calls;if(fault==6)--game.clip.right;return fault==5?E_FAIL:S_OK;};
   HRESULT hr;
   {InternalPassScope upper;hr=R7ExecuteRawCandidateVb(&game,clear,false,false,fault==7?3:1,true,0,1.0f,0,true);}
   assert(hr==(fault==5?E_FAIL:S_OK)&&calls==1);
   assert(!replay.openRasterTicket&&!ExternalAtomicCandidates.sceneTransferInFlight);
   if(!fault){
    assert(R7AuxiliaryFill.Current()&&replay.sharedAuxiliary==2&&!R7AuxiliaryFill.depthFlags);
    {InternalPassScope upper;assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);}
    assert(R7SharedInputIdentity(&third).Valid());
    if(!shadow){R7IndependentStockRaster zw;assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[&](){game.depth=nullptr;return S_OK;},&zw)==S_OK);TrackedDepthStencil=nullptr;}
    assert(SetRenderTargetDest(&game,0,&left)==S_OK&&R7SharedInputIdentity(&aux).Valid());
   }else assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
  }
  currentCommand={};reset();++cases;
 }
 // Fresh secondary output adoption after actual raw Z detach.
 // Mixed normal/raw bind owners must wait for an exact full Clear;
 // no initialized sampler credit can be inherited from the old graph.
 for(unsigned normal=0;normal<2;++normal)for(unsigned fault=0;fault<10;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  third.textureParent=true;third.textureId=++R7AuxiliaryCreationId;thirdTexture.level=&third;thirdTexture.usage=1;
  fourth.textureParent=true;fourth.textureId=++R7AuxiliaryCreationId;fourthTexture.level=&fourth;fourthTexture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=&third;game.depth=TrackedDepthStencil=&auxZ;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   auto seed=[](){return S_OK;};
   {InternalPassScope upper;
    assert(R7ExecuteRawCandidateVb(&game,seed,false,false,7,true)==S_OK);
    assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,false,[&](){game.depth=nullptr;return S_OK;})==S_OK);
   }
   if(normal){
    R7IndependentStockRaster zw;assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[&](){game.depth=nullptr;return S_OK;},&zw)==S_OK);
    TrackedDepthStencil=nullptr;
   }
   if(fault==1)fourth.textureId=0;
   if(fault==2)fourthTexture.wrongDevice=true;
   if(fault==3)fourth.desc.Width=640;
   if(fault==4)game.skipBind=game.binds+1;
   if(fault==5)game.failBind=game.binds+1;
   const auto before=game.binds;
   HRESULT hr;
   if(normal)hr=SetRenderTargetDest(&game,3,&fourth);
   else {InternalPassScope upper;hr=SetRenderTargetDest(&game,3,&fourth);}
   assert(hr==(fault==5?E_FAIL:S_OK)&&game.binds==before+1);
   assert(!R7SharedInputIdentity(&fourth).Valid());
   if(fault>=1&&fault<=5){assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());}
   else {
    assert(R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent&&game.rt[3]==&fourth);
    unsigned calls=0;
    auto clear=[&](){++calls;if(fault==8)++fourth.textureId;return fault==9?E_FAIL:S_OK;};
    if(fault==6)game.vp.Width=799;
    if(fault==7){
     ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
     if(normal)hr=R7ExecuteAuxiliaryRaster(&game,clear,false);
     else {InternalPassScope upper;hr=R7ExecuteRawCandidateVb(&game,clear);}
    }else if(normal){
     // Exact normal ClearDest helper, then its stock-only fallback.
     if(!R7TryRawIndependentRaster(&game,clear,1,true,0,1.f,0,hr,false)){
      R7RetirePendingRawIndependentGraph(&game);hr=clear();
     }
    }else {InternalPassScope upper;hr=R7ExecuteRawCandidateVb(&game,clear,false,false,1,true,0,1.f,0,true);}
    assert(hr==(fault==9?E_FAIL:S_OK)&&calls==1&&!replay.openRasterTicket);
    if(!fault){
     assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&replay.sharedAuxiliary==2);
     {InternalPassScope upper;assert(SetRenderTargetDest(&game,3,nullptr)==S_OK);}
     assert(R7SharedInputIdentity(&fourth).Valid());
     assert(!R7SharedInputIdentity(&third).Valid());
     if(!normal){R7IndependentStockRaster zw;assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[&](){game.depth=nullptr;return S_OK;},&zw)==S_OK);TrackedDepthStencil=nullptr;}
     assert(SetRenderTargetDest(&game,0,&left)==S_OK);
     assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
     assert(R7SharedInputIdentity(&aux).Valid()&&R7SharedInputIdentity(&third).Valid());
     game.samples[0]=&fourthTexture;game.samples[1]=&thirdTexture;
     bool dirty=false;unsigned consumers=0;
     auto consume=[&](){++consumers;assert(game.samples[0]==&fourthTexture&&game.samples[1]==&thirdTexture);return S_OK;};
     for(unsigned eye=0;eye<2;++eye)assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==S_OK&&!dirty);
     assert(consumers==2);
    }else assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
   }
  }
  currentCommand={};reset();++cases;
 }
 // Pending native graph: multiple raw/normal additions, null-Z shadow
 // reconciliation and cancellation before Clear cannot publish stale pixels.
 for(unsigned mixed=0;mixed<2;++mixed)for(unsigned fault=0;fault<10;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  third.textureParent=fourth.textureParent=true;
  third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=&auxZ;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   auto seed=[](){return S_OK;};
   auto bind=[&](bool raw,UINT slot,IDirect3DSurface9* surface){
    if(raw){InternalPassScope upper;return SetRenderTargetDest(&game,slot,surface);}
    return SetRenderTargetDest(&game,slot,surface);
   };
   {InternalPassScope upper;
    assert(R7ExecuteRawCandidateVb(&game,seed,false,false,7,true)==S_OK);
    assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,false,[&](){game.depth=nullptr;return S_OK;})==S_OK);
   }
   assert(bind(true,2,&third)==S_OK&&R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent);
   if(mixed){
    R7IndependentStockRaster zw;
    assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[&](){game.depth=nullptr;return S_OK;},&zw)==S_OK);
    TrackedDepthStencil=nullptr;
    assert(R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent);
   }
   if(fault==1)fourth.textureId=0;
   if(fault==2)fourthTexture.wrongDevice=true;
   if(fault==3)game.skipBind=game.binds+1;
   if(fault==4)game.failBind=game.binds+1;
   if(fault==5)fourth.textureId=third.textureId;
   const auto before=game.binds;
   assert(bind(!mixed,3,&fourth)==(fault==4?E_FAIL:S_OK)&&game.binds==before+1);
   assert(!R7SharedInputIdentity(&third).Valid()&&!R7SharedInputIdentity(&fourth).Valid());
   if(fault>=1&&fault<=5)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
   else {
    assert(R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent);
    if(fault==6||fault==7){
     assert(bind(!mixed,2,nullptr)==S_OK&&R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent);
     assert(!R7SharedInputIdentity(&third).Valid());
     if(fault==7)assert(bind(!mixed,2,&third)==S_OK&&R7AuxiliaryFill.Current());
    }
    unsigned calls=0;HRESULT hr=E_FAIL;
    auto clear=[&](){++calls;return fault==9?E_FAIL:S_OK;};
    if(fault==8)game.clip.right=799;
    if(mixed){
     if(!R7TryRawIndependentRaster(&game,clear,1,true,0,1.f,0,hr,false)){
      R7RetirePendingRawIndependentGraph(&game);hr=clear();
     }
    }else {InternalPassScope upper;hr=R7ExecuteRawCandidateVb(&game,clear,false,false,1,true,0,1.f,0,true);}
    assert(calls==1&&hr==(fault==9?E_FAIL:S_OK)&&!replay.openRasterTicket);
    if(fault>=8)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
    else {
     assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&replay.sharedAuxiliary==2);
     assert(bind(true,3,nullptr)==S_OK&&R7SharedInputIdentity(&fourth).Valid());
     assert(!R7SharedInputIdentity(&third).Valid());
     if(fault!=6)assert(bind(true,2,nullptr)==S_OK&&R7SharedInputIdentity(&third).Valid());
     if(!mixed){R7IndependentStockRaster zw;assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[&](){game.depth=nullptr;return S_OK;},&zw)==S_OK);TrackedDepthStencil=nullptr;}
     assert(bind(false,0,&left)==S_OK&&R7SharedInputIdentity(&aux).Valid());
     game.samples[0]=&fourthTexture;if(fault!=6)game.samples[1]=&thirdTexture;
     unsigned consumers=0;bool dirty=false;
     auto consume=[&](){++consumers;return S_OK;};
     for(unsigned eye=0;eye<2;++eye)assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==S_OK&&!dirty);
     assert(consumers==2);
    }
   }
  }
  currentCommand={};reset();++cases;
 }
 // Replace occupied shared outputs and RT0 on the actual bind path.
 // The replacement is pending; raw RT0 keeps the exact old normal shadow
 // until the real normal SetRT0 rebind, never publishes either old output.
 for(unsigned raw=0;raw<2;++raw)for(unsigned primary=0;primary<2;++primary)for(unsigned fault=0;fault<10;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  third.textureParent=fourth.textureParent=true;
  third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=&third;game.depth=TrackedDepthStencil=&auxZ;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   auto seed=[](){return S_OK;};
   {InternalPassScope upper;
    assert(R7ExecuteRawCandidateVb(&game,seed,false,false,7,true)==S_OK);
    assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,false,[&](){game.depth=nullptr;return S_OK;})==S_OK);
   }
   if(!raw){R7IndependentStockRaster zw;assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[&](){game.depth=nullptr;return S_OK;},&zw)==S_OK);TrackedDepthStencil=nullptr;}
   auto* old=primary?&aux:&third;
   const unsigned slot=primary?0:2;
   auto bind=[&](bool rawBind,UINT index,IDirect3DSurface9* surface){
    if(rawBind){InternalPassScope upper;return SetRenderTargetDest(&game,index,surface);}
    return SetRenderTargetDest(&game,index,surface);
   };
   if(fault==1)fourth.textureId=0;
   if(fault==2)fourthTexture.wrongDevice=true;
   if(fault==3)fourth.textureId=old->textureId;
   if(fault==4)game.skipBind=game.binds+1;
   if(fault==5)game.failBind=game.binds+1;
   const auto before=game.binds;
   assert(bind(raw,slot,&fourth)==(fault==5?E_FAIL:S_OK)&&game.binds==before+1);
   assert(!R7SharedInputIdentity(old).Valid()&&!R7SharedInputIdentity(&fourth).Valid());
   if(fault>=1&&fault<=5)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
   else{
    assert(R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent);
    assert(R7AuxiliaryFill.independentColors[slot]==&fourth&&game.rt[slot]==&fourth);
    if(raw&&primary)assert(TrackedRenderTarget==old&&R7AuxiliaryFill.rawIndependentRtShadow==old);
    if(fault==6)game.vp.Width=799;
    if(fault==7)game.samples[0]=&fourthTexture;
    unsigned calls=0;HRESULT hr=E_FAIL;
    auto clear=[&](){++calls;if(fault==8)++fourth.textureId;return fault==9?E_FAIL:S_OK;};
    if(raw){InternalPassScope upper;hr=R7ExecuteRawCandidateVb(&game,clear,false,false,1,true,0,1.f,0,true);}
    else if(!R7TryRawIndependentRaster(&game,clear,1,true,0,1.f,0,hr,false)){
      R7RetirePendingRawIndependentGraph(&game);hr=clear();
    }
    assert(calls==1&&hr==(fault==9?E_FAIL:S_OK)&&!replay.openRasterTicket);
    if(fault>=6)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
    else{
     assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&replay.sharedAuxiliary==2);
     if(raw&&primary){
      assert(bind(false,0,&fourth)==S_OK&&TrackedRenderTarget==&fourth);
      assert(R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.rawIndependentRtShadow);
     }
     if(raw){R7IndependentStockRaster zw;assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[&](){game.depth=nullptr;return S_OK;},&zw)==S_OK);TrackedDepthStencil=nullptr;}
     assert(bind(true,2,nullptr)==S_OK);
     assert(bind(false,0,&left)==S_OK);
     assert(R7SharedInputIdentity(&fourth).Valid()&&!R7SharedInputIdentity(old).Valid());
     game.samples[0]=&fourthTexture;
     unsigned consumers=0;bool dirty=false;
     auto consume=[&](){++consumers;return S_OK;};
     for(unsigned eye=0;eye<2;++eye)assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==S_OK&&!dirty);
     assert(consumers==2);
    }
   }
  }
  currentCommand={};reset();++cases;
 }
 // Raw RT0 replacement: exact shadow reconciliation before/after full
 // clear, raw raster on the proven physical graph, and rejection of any
 // other binding while its normal RT0 identity is still unresolved.
 for(unsigned fault=0;fault<7;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  third.textureParent=fourth.textureParent=true;
  third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=&third;game.depth=TrackedDepthStencil=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   unsigned clears=0,draws=0;
   auto clear=[&](){++clears;return S_OK;};
   {InternalPassScope upper;
    assert(R7ExecuteRawCandidateVb(&game,clear,false,false,1,true)==S_OK);
    if(fault==6)game.onAttachmentBind=+[](UINT slot,IDirect3DSurface9* rt){
     if(!slot&&rt==&fourth){game.onAttachmentBind=nullptr;++fourth.textureId;}
    };
    assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
   }
   if(fault==6){assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current()&&replay.failed);}
   else {
    assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.rawIndependentRtShadow==&aux);
    if(fault==1){
     assert(SetRenderTargetDest(&game,0,&fourth)==S_OK&&TrackedRenderTarget==&fourth);
     assert(R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.rawIndependentRtShadow&&!R7AuxiliaryFill.samplerIndependent);
     HRESULT hr=E_FAIL;assert(R7TryRawIndependentRaster(&game,clear,1,true,0,1.f,0,hr,false)&&hr==S_OK);
    }else {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,1,true)==S_OK);}
    assert(clears==2&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent);
    if(fault==2){
     ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
     auto draw=[&](){++draws;return S_OK;};
     {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
     assert(draws==1&&replay.sharedAuxiliary==3&&R7AuxiliaryFill.Current());
    }
    if(fault==3){
     InternalPassScope upper;assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
    }else if(fault==4){
     InternalPassScope upper;assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ,false,[&](){game.depth=&auxZ;return S_OK;})==S_OK);
    }else if(fault==5){
     assert(SetRenderTargetDest(&game,0,&aux)==S_OK);
    }else {
     if(fault!=1)assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
     assert(TrackedRenderTarget==&fourth&&R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.rawIndependentRtShadow);
     assert(SetRenderTargetDest(&game,0,&left)==S_OK);
     assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
     assert(R7SharedInputIdentity(&fourth).Valid()&&R7SharedInputIdentity(&third).Valid()&&!R7SharedInputIdentity(&aux).Valid());
    }
    if(fault>=3)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current()&&!R7SharedInputIdentity(&fourth).Valid());
   }
   assert(!replay.openRasterTicket);
  }
  currentCommand={};TrackedDepthStencil=nullptr;game.depth=nullptr;reset();++cases;
 }
 // New native depth: physically attach creation-proven INTZ or retained
 // standalone Z to an initialized depthless graph. No color or Z credit
 // before a full clear; exact normal Z shadow handoff before/after clear.
 for(unsigned raw=0;raw<2;++raw)for(unsigned intz=0;intz<2;++intz)for(unsigned fault=0;fault<17;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  third.textureParent=true;third.textureId=++R7AuxiliaryCreationId;thirdTexture.level=&third;thirdTexture.usage=1;
  if(intz)assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  else{depthTagged=true;auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;}
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=&third;game.depth=TrackedDepthStencil=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   unsigned clears=0,draws=0,binds=0;
   auto clear=[&](){++clears;
    if(clears==2&&fault==13){if(intz)++auxZ.depthTextureId;else depthTagged=false;}
    if(clears==2&&fault==14)return E_FAIL;
    return S_OK;
   };
   auto bind=[&](bool rawBind,IDirect3DSurface9* z){
    auto physical=[&](){++binds;if(fault!=4||binds!=1)game.depth=z;return fault==5&&binds==1?E_FAIL:S_OK;};
    if(rawBind){InternalPassScope upper;return R7ExecuteAuxiliaryDepthBind(&game,z,false,physical);}
    R7IndependentStockRaster witness;
    auto hr=R7ExecuteAuxiliaryDepthBind(&game,z,true,physical,&witness);
    if(SUCCEEDED(hr))TrackedDepthStencil=z;
    return hr;
   };
   {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,1,true)==S_OK);}
   assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent);
   if(fault==1){depthTagged=false;auxZ.depthTextureId=0;}
   if(fault==2)auxZ.desc.Width=799;
   if(fault==3)auxZ.desc.Format=0;
   if(fault==6){if(intz)depthTexture.wrongDevice=true;else auxZ.containerFail=true;}
   if(fault==15&&intz)auxZ.depthTextureId=third.textureId;
   if(fault==15&&!intz)auxZ.desc.MultiSampleQuality=1;
   assert(bind(raw,&auxZ)==(fault==5?E_FAIL:S_OK)&&binds==1);
   assert(!R7SharedInputIdentity(&auxZ).Valid());
   if((fault>=1&&fault<=6)||fault==15)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
   else{
    assert(R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent&&
     R7AuxiliaryFill.rawIndependentDepthAdopted&&R7AuxiliaryFill.independentDepth==&auxZ&&
     !R7AuxiliaryFill.depth&&!R7AuxiliaryFill.depthFlags&&game.depth==&auxZ);
    if(raw)assert(!TrackedDepthStencil&&R7AuxiliaryFill.rawIndependentDepthShadowPending);
    if(raw&&fault==7){assert(bind(false,&auxZ)==S_OK&&R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.rawIndependentDepthShadowPending);}
    if(fault==8)game.vp.Width=799;
    if(fault==9){if(intz)++auxZ.depthTextureId;else depthTagged=false;}
    if(fault==10){
     assert(!raw||bind(false,&auxZ)==S_OK);
     assert(bind(false,nullptr)==S_OK&&R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent&&!R7AuxiliaryFill.independentDepth);
    }
    if(fault==11&&intz)game.samples[0]=&depthTexture;
    if(fault==11&&!intz)game.clip.right=799;
    HRESULT hr=E_FAIL;
    const DWORD flags=fault==12?3u:fault==10?1u:7u;
    if(raw&&fault!=7&&fault!=10){InternalPassScope upper;hr=R7ExecuteRawCandidateVb(&game,clear,false,false,flags,true);}
    else if(!R7TryRawIndependentRaster(&game,clear,flags,true,0,1.f,0,hr,false)){
      R7RetirePendingRawIndependentGraph(&game);hr=clear();
    }
    assert(hr==(fault==14?E_FAIL:S_OK)&&clears==2&&!replay.openRasterTicket);
    if(fault==8||fault==9||fault==11||fault==12||fault==13||fault==14)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
    else{
     assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&replay.sharedAuxiliary==2);
     if(fault!=10){
      assert(R7AuxiliaryFill.depth==&auxZ&&R7AuxiliaryFill.depthFlags==7-1);
      if(fault==16){
       // A new unproved depth cannot inherit the initialized graph.
       if(raw){InternalPassScope upper;assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ2,false,[&](){game.depth=&auxZ2;return S_OK;})==S_OK);}
       else {assert(bind(false,nullptr)==S_OK);assert(bind(true,&auxZ2)==S_OK);}
       assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current()&&!R7SharedInputIdentity(&aux).Valid());
      }else{
      if(raw&&fault!=7)assert(bind(false,&auxZ)==S_OK&&R7AuxiliaryFill.Current());
      ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
      auto draw=[&](){++draws;assert(game.depth==&auxZ);return S_OK;};
      {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
      assert(draws==1&&R7AuxiliaryFill.Current()&&replay.sharedAuxiliary==3);
      assert(bind(false,nullptr)==S_OK&&R7AuxiliaryFill.Current());
      }
     }
     if(fault!=16){
     {InternalPassScope upper;assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);}
     {InternalPassScope upper;assert(SetRenderTargetDest(&game,0,&left)==S_OK);}
     assert(SetRenderTargetDest(&game,0,&left)==S_OK);
     assert(R7SharedInputIdentity(&aux).Valid()&&R7SharedInputIdentity(&third).Valid()&&!R7SharedInputIdentity(&auxZ).Valid());
     game.samples[0]=&texture;game.samples[1]=&thirdTexture;
     unsigned consumers=0;bool dirty=false;
     auto consume=[&](){++consumers;return S_OK;};
     for(unsigned eye=0;eye<2;++eye)assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==S_OK&&!dirty);
     assert(consumers==2);
     }
    }
   }
  }
  currentCommand={};TrackedDepthStencil=nullptr;game.depth=nullptr;reset();++cases;
 }
 // Replace an occupied native Z, with old proof held across physical bind.
 // Raw replacement carries the actual previous normal shadow (not assumed null).
 for(unsigned raw=0;raw<2;++raw)for(unsigned intz=0;intz<2;++intz)for(unsigned fault=0;fault<14;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  if(intz)assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  else{auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;}
  depthTagged=true;auxZ2.desc=auxZ.desc;auxZ2.desc.Format=D3DFMT_D24S8;
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   unsigned clears=0,binds=0,draws=0;
   auto clear=[&](){++clears;return S_OK;};
   auto bind=[&](bool rawBind,IDirect3DSurface9* z){
    auto physical=[&](){++binds;
     if(binds==2&&fault==2)return E_FAIL;
     if(binds!=2||fault!=3)game.depth=z;
     if(binds==2&&fault==4)auxZ2.desc.Width=799;
     if(binds==2&&fault==5){if(intz)++auxZ.depthTextureId;else auxZ.containerFail=true;}
     return S_OK;
    };
    if(rawBind){InternalPassScope upper;return R7ExecuteAuxiliaryDepthBind(&game,z,false,physical);}
    R7IndependentStockRaster witness;
    auto hr=R7ExecuteAuxiliaryDepthBind(&game,z,true,physical,&witness);
    if(SUCCEEDED(hr))TrackedDepthStencil=z;
    return hr;
   };
   {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,1,true)==S_OK);}
   assert(bind(false,&auxZ)==S_OK&&R7AuxiliaryFill.Current());
   if(fault!=11){
    HRESULT hr=E_FAIL;assert(R7TryRawIndependentRaster(&game,clear,7,true,0,1.f,0,hr,false)&&hr==S_OK);
    assert(R7AuxiliaryFill.samplerIndependent&&R7AuxiliaryFill.depth==&auxZ);
   }
   if(fault==1)auxZ2.containerFail=true;
   if(fault==6)auxZ2.desc.Format=0;
   assert(bind(raw,&auxZ2)==(fault==2?E_FAIL:S_OK)&&binds==2);
   if(fault>=1&&fault<=6)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
   else{
    assert(R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent&&
     R7AuxiliaryFill.independentDepth==&auxZ2&&!R7AuxiliaryFill.depth&&!R7AuxiliaryFill.depthFlags);
    if(raw)assert(TrackedDepthStencil==&auxZ&&R7AuxiliaryFill.rawIndependentDepthShadowPending&&
     R7AuxiliaryFill.rawIndependentDepthShadow==&auxZ);
    if(raw&&fault==7)assert(bind(false,&auxZ2)==S_OK&&!R7AuxiliaryFill.rawIndependentDepthShadowPending);
    if(fault==8)auxZ2.desc.Width=799;
    if(fault==9)game.clip.right=799;
    HRESULT hr=E_FAIL;const DWORD flags=fault==10?3u:7u;
    if(raw&&fault!=7){InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,flags,true)==S_OK);}
    else if(!R7TryRawIndependentRaster(&game,clear,flags,true,0,1.f,0,hr,false)){R7RetirePendingRawIndependentGraph(&game);hr=clear();}
    if(fault>=8&&fault<=10)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
    else{
     assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&R7AuxiliaryFill.depth==&auxZ2);
     if(raw&&fault!=7)assert(bind(false,&auxZ2)==S_OK&&R7AuxiliaryFill.Current());
     if(fault==12||fault==13){game.vp.X=12;game.vp.Width=fault==12?700:800;game.clip.left=12;game.clip.right=700;}
     ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
     auto draw=[&](){++draws;assert(game.depth==&auxZ2);return S_OK;};
     {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
     if(fault==13){assert(draws==1&&!R7AuxiliaryFill.Current()&&!ExternalAtomicReplayEpoch);}
     else{
     assert(draws==1&&R7AuxiliaryFill.Current());
     assert(bind(false,nullptr)==S_OK&&R7AuxiliaryFill.Current());
     game.vp.X=0;game.vp.Width=800;game.clip.left=0;game.clip.right=800;
     {InternalPassScope upper;assert(SetRenderTargetDest(&game,0,&left)==S_OK);}
     assert(SetRenderTargetDest(&game,0,&left)==S_OK);
     assert(R7SharedInputIdentity(&aux).Valid()&&!R7SharedInputIdentity(&auxZ).Valid()&&!R7SharedInputIdentity(&auxZ2).Valid());
     game.samples[0]=&texture;unsigned consumers=0;bool dirty=false;
     auto consume=[&](){++consumers;return S_OK;};
     for(unsigned eye=0;eye<2;++eye)assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==S_OK&&!dirty);
     assert(consumers==2);
     }
    }
   }
   assert(!replay.openRasterTicket&&!auxZ.refs&&!auxZ2.refs);
  }
  currentCommand={};TrackedDepthStencil=nullptr;game.depth=nullptr;reset();++cases;
 }
 // Combined native raw RT0/Z transition: both exact shadow owners can
 // reconcile independently; full initialization precedes either eye consumer.
 for(unsigned order=0;order<2;++order)for(unsigned reconcile=0;reconcile<3;++reconcile)
 for(unsigned intz=0;intz<2;++intz)for(unsigned fault=0;fault<12;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  third.textureParent=fourth.textureParent=true;
  third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  if(intz)assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  else{depthTagged=true;auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;}
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=&third;game.depth=TrackedDepthStencil=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   unsigned clears=0,binds=0,draws=0;
   auto clear=[&](){++clears;if(clears==2&&fault==9)return E_FAIL;return S_OK;};
   auto bindZ=[&](bool rawBind,IDirect3DSurface9* z){
    auto physical=[&](){++binds;game.depth=z;return S_OK;};
    if(rawBind){InternalPassScope upper;return R7ExecuteAuxiliaryDepthBind(&game,z,false,physical);}
    R7IndependentStockRaster witness;
    auto hr=R7ExecuteAuxiliaryDepthBind(&game,z,true,physical,&witness);
    if(SUCCEEDED(hr))TrackedDepthStencil=z;
    return hr;
   };
   auto bindRT=[&](bool rawBind,IDirect3DSurface9* rt){
    if(rawBind){InternalPassScope upper;return SetRenderTargetDest(&game,0,rt);}
    return SetRenderTargetDest(&game,0,rt);
   };
   {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,1,true)==S_OK);}
   assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent);
   if(fault==1)auxZ.desc.Width=799;
   if(fault==2)fourth.textureId=0;
   if(fault==3&&intz)fourth.textureId=auxZ.depthTextureId;
   if(fault==3&&!intz)auxZ.containerFail=true;
   if(order){assert(bindZ(true,&auxZ)==S_OK);assert(bindRT(true,&fourth)==S_OK);}
   else{assert(bindRT(true,&fourth)==S_OK);assert(bindZ(true,&auxZ)==S_OK);}
   assert(binds==1&&game.depth==&auxZ&&game.rt[0]==&fourth);
   assert(!R7SharedInputIdentity(&aux).Valid()&&!R7SharedInputIdentity(&fourth).Valid());
   if(fault>=1&&fault<=3)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
   else{
    assert(R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent&&
     R7AuxiliaryFill.rawIndependentRtShadow==&aux&&R7AuxiliaryFill.rawIndependentDepthShadowPending&&
     R7AuxiliaryFill.independentDepth==&auxZ&&R7AuxiliaryFill.surface==&fourth&&!R7AuxiliaryFill.depthFlags);
    auto reconcileRT=[&](){assert(bindRT(false,&fourth)==S_OK&&TrackedRenderTarget==&fourth);};
    auto reconcileZ=[&](){assert(bindZ(false,&auxZ)==S_OK&&TrackedDepthStencil==&auxZ);};
    if(fault==4){assert(bindRT(false,&aux)==S_OK);}
    else if(fault==5){assert(bindZ(false,nullptr)==S_OK);}
    else if(fault==6){InternalPassScope upper;assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);}
    else{
     if(reconcile==0){reconcileRT();reconcileZ();}
     if(reconcile==1){reconcileZ();reconcileRT();}
     if(fault==7)game.vp.Width=799;
     if(fault==8){if(intz)++auxZ.depthTextureId;else depthTagged=false;}
     if(fault==10)game.clip.right=799;
     const DWORD flags=fault==11?3u:7u;HRESULT hr=E_FAIL;
     if(reconcile==2){InternalPassScope upper;hr=R7ExecuteRawCandidateVb(&game,clear,false,false,flags,true);}
     else if(!R7TryRawIndependentRaster(&game,clear,flags,true,0,1.f,0,hr,false)){
      R7RetirePendingRawIndependentGraph(&game);hr=clear();
     }
     assert(hr==(fault==9?E_FAIL:S_OK)&&clears==2);
     if(fault<7){
      assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&R7AuxiliaryFill.depth==&auxZ);
      ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
      auto draw=[&](){++draws;assert(game.depth==&auxZ&&game.rt[0]==&fourth);return S_OK;};
      {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
      assert(draws==1&&R7AuxiliaryFill.Current());
      if(reconcile==2){reconcileZ();reconcileRT();}
      assert(!R7AuxiliaryFill.rawIndependentRtShadow&&!R7AuxiliaryFill.rawIndependentDepthShadowPending);
      assert(bindZ(false,nullptr)==S_OK&&R7AuxiliaryFill.Current());
      {InternalPassScope upper;assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);}
      assert(bindRT(false,&left)==S_OK);
      assert(R7SharedInputIdentity(&fourth).Valid()&&R7SharedInputIdentity(&third).Valid()&&
       !R7SharedInputIdentity(&aux).Valid()&&!R7SharedInputIdentity(&auxZ).Valid());
      game.samples[0]=&fourthTexture;game.samples[1]=&thirdTexture;
      unsigned consumers=0;bool dirty=false;auto consume=[&](){++consumers;return S_OK;};
      for(unsigned eye=0;eye<2;++eye)assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==S_OK&&!dirty);
      assert(consumers==2);
     }
    }
    if(fault>=4)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current()&&!R7SharedInputIdentity(&fourth).Valid());
   }
   assert(!replay.openRasterTicket&&!auxZ.refs&&!fourth.refs);
  }
  currentCommand={};TrackedDepthStencil=nullptr;game.depth=nullptr;reset();++cases;
 }
 // Adopted-Z secondary MRT addition/replacement and exact slot reconciliation.
 for(unsigned raw=0;raw<2;++raw)for(unsigned intz=0;intz<2;++intz)
 for(unsigned occupied=0;occupied<2;++occupied)for(unsigned initialized=0;initialized<2;++initialized)
 for(unsigned fault=0;fault<17;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  third.textureParent=fourth.textureParent=true;
  third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  if(intz)assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  else{depthTagged=true;auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;}
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=occupied?&third:nullptr;
  game.depth=TrackedDepthStencil=nullptr;AuxRenderTargetActive[1]=occupied!=0;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   unsigned draws=0;
   auto clear=[](){return S_OK;};
   auto bindZ=[&](IDirect3DSurface9* z){
    R7IndependentStockRaster witness;
    auto hr=R7ExecuteAuxiliaryDepthBind(&game,z,true,[&](){game.depth=z;return S_OK;},&witness);
    if(SUCCEEDED(hr))TrackedDepthStencil=z;
    return hr;
   };
   auto bindRT=[&](bool rawBind,UINT slot,IDirect3DSurface9* rt){
    if(rawBind){InternalPassScope upper;return SetRenderTargetDest(&game,slot,rt);}
    return SetRenderTargetDest(&game,slot,rt);
   };
   {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,1,true)==S_OK);}
   assert(bindZ(&auxZ)==S_OK&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.rawIndependentDepthAdopted);
   if(initialized){
    HRESULT hr=E_FAIL;assert(R7TryRawIndependentRaster(&game,clear,7,true,0,1.f,0,hr,false)&&hr==S_OK);
   }
   if(fault==1)fourth.textureId=0;
   if(fault==2)fourthTexture.wrongDevice=true;
   if(fault==3)fourth.textureId=intz?auxZ.depthTextureId:aux.textureId;
   if(fault==4)game.skipBind=game.binds+1;
   if(fault==5)game.failBind=game.binds+1;
   if(fault==6)auxZ.desc.Width=799;
   if(fault==7)game.onAttachmentBind=+[](UINT slot,IDirect3DSurface9*){
     if(slot==2){game.onAttachmentBind=nullptr;auxZ.containerFail=true;++auxZ.depthTextureId;}
   };
   auto before=game.binds;
   assert(bindRT(raw,2,&fourth)==(fault==5?E_FAIL:S_OK)&&game.binds==before+1);
   assert(!R7SharedInputIdentity(&third).Valid()&&!R7SharedInputIdentity(&fourth).Valid());
   if(fault>=1&&fault<=7)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
   else{
    assert(R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent&&
     R7AuxiliaryFill.independentDepth==&auxZ&&R7AuxiliaryFill.independentColors[2]==&fourth&&
     !R7AuxiliaryFill.depth&&!R7AuxiliaryFill.depthFlags);
    if(raw)assert(bindRT(false,2,&fourth)==S_OK&&AuxRenderTargetActive[1]&&R7AuxiliaryFill.Current());
    if(fault==8){
     assert(bindRT(raw,2,nullptr)==S_OK&&R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent);
     assert(!R7SharedInputIdentity(&fourth).Valid());
     if(raw)assert(bindRT(false,2,nullptr)==S_OK&&!AuxRenderTargetActive[1]&&R7AuxiliaryFill.Current());
     assert(bindRT(false,2,&fourth)==S_OK&&R7AuxiliaryFill.Current());
    }
    if(fault==9)game.samples[0]=&fourthTexture;
    if(fault==10)game.vp.Width=799;
    HRESULT hr=E_FAIL;const DWORD flags=fault==11?3u:7u;
    if(raw){InternalPassScope upper;hr=R7ExecuteRawCandidateVb(&game,clear,false,false,flags,true);}
    else if(!R7TryRawIndependentRaster(&game,clear,flags,true,0,1.f,0,hr,false)){
     R7RetirePendingRawIndependentGraph(&game);hr=clear();
    }
    assert(hr==S_OK&&!replay.openRasterTicket);
    if(fault>=9&&fault<=11)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
    else{
     assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&R7AuxiliaryFill.depth==&auxZ);
     ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
     auto draw=[&](){++draws;assert(game.depth==&auxZ&&game.rt[2]==&fourth);return S_OK;};
     {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
     assert(draws==1&&R7AuxiliaryFill.Current());
     if(fault>=13){
      const DWORD repeatFlags=fault==14?3u:7u;
      if(fault==15)game.vp.Width=799;
      unsigned repeated=0;auto reclear=[&](){++repeated;return fault==16?E_FAIL:S_OK;};
      HRESULT rr=E_FAIL;
      if(!R7TryRawIndependentRaster(&game,reclear,repeatFlags,true,0,1.f,0,rr,false)){
       assert(R7RetirePendingRawIndependentGraph(&game,true));rr=reclear();
      }
      assert(repeated==1&&rr==(fault==16?E_FAIL:S_OK)&&!replay.openRasterTicket);
      if(fault==13)assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&R7AuxiliaryFill.depth==&auxZ);
      else assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current()&&!R7SharedInputIdentity(&fourth).Valid());
     }
     if(fault>=14){}
     else if(fault==12){
      game.onAttachmentBind=+[](UINT slot,IDirect3DSurface9*){if(slot==2){game.onAttachmentBind=nullptr;game.depth=nullptr;}};
      assert(bindRT(raw,2,nullptr)==S_OK&&!ExternalAtomicReplayEpoch&&!R7SharedInputIdentity(&fourth).Valid());
     }else{
      assert(bindRT(raw,2,nullptr)==S_OK&&R7AuxiliaryFill.Current()&&R7SharedInputIdentity(&fourth).Valid());
      if(raw)assert(bindRT(false,2,nullptr)==S_OK&&!AuxRenderTargetActive[1]&&R7AuxiliaryFill.Current());
      assert(bindZ(nullptr)==S_OK&&R7AuxiliaryFill.Current());
      {InternalPassScope upper;assert(SetRenderTargetDest(&game,0,&left)==S_OK);}
      assert(SetRenderTargetDest(&game,0,&left)==S_OK);
      assert(R7SharedInputIdentity(&aux).Valid()&&R7SharedInputIdentity(&fourth).Valid()&&
       !R7SharedInputIdentity(&third).Valid()&&!R7SharedInputIdentity(&auxZ).Valid());
      game.samples[0]=&texture;game.samples[1]=&fourthTexture;
      unsigned consumers=0;bool dirty=false;auto consume=[&](){++consumers;return S_OK;};
      for(unsigned eye=0;eye<2;++eye)assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==S_OK&&!dirty);
      assert(consumers==2);
     }
    }
   }
   assert(!replay.openRasterTicket&&!auxZ.refs&&!fourth.refs&&!third.refs);
  }
  currentCommand={};TrackedDepthStencil=nullptr;game.depth=nullptr;AuxRenderTargetActive[1]=false;reset();++cases;
 }
 // Raw adopted Z cancellation, null normal handoff, and dependent native raster.
 for(unsigned rawAdopt=0;rawAdopt<2;++rawAdopt)for(unsigned intz=0;intz<2;++intz)
 for(unsigned initialized=0;initialized<2;++initialized)for(unsigned primaryMode=0;primaryMode<3;++primaryMode)
 for(unsigned fault=0;fault<6;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  third.textureParent=fourth.textureParent=true;
  third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  if(intz)assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  else{depthTagged=true;auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;}
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=&third;
  game.depth=TrackedDepthStencil=nullptr;AuxRenderTargetActive[1]=true;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   auto clear=[](){return S_OK;};
   auto bindZ=[&](bool raw,IDirect3DSurface9* z,unsigned f=0){
    unsigned calls=0;
    auto call=[&](){++calls;if(f!=2)game.depth=z;if(f==3)game.rt[2]=&unknown;return f==1?E_FAIL:S_OK;};
    HRESULT hr;
    if(raw){InternalPassScope upper;hr=R7ExecuteAuxiliaryDepthBind(&game,z,false,call);}
    else{R7IndependentStockRaster witness;hr=R7ExecuteAuxiliaryDepthBind(&game,z,true,call,&witness);
     if(SUCCEEDED(hr))TrackedDepthStencil=z;}
    assert(calls==1);return hr;
   };
   auto rawRT=[&](IDirect3DSurface9* rt){InternalPassScope upper;return SetRenderTargetDest(&game,0,rt);};
   auto rawClear=[&](DWORD flags){InternalPassScope upper;return R7ExecuteRawCandidateVb(&game,clear,false,false,flags,true);};
   assert(rawClear(1)==S_OK);
   assert(bindZ(rawAdopt,&auxZ)==S_OK&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.rawIndependentDepthAdopted);
   if(primaryMode==1)assert(rawRT(&fourth)==S_OK&&R7AuxiliaryFill.Current());
   if(initialized)assert(rawClear(7)==S_OK&&R7AuxiliaryFill.samplerIndependent);
   assert(bindZ(true,nullptr,fault<4?fault:0)==(fault==1?E_FAIL:S_OK));
   if(fault>=1&&fault<=3)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
   else{
    assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent==bool(initialized)&&
      !R7AuxiliaryFill.independentDepth&&!R7AuxiliaryFill.rawIndependentDepthAdopted&&
      !R7AuxiliaryFill.depth&&!R7AuxiliaryFill.depthFlags&&!R7AuxiliaryFill.independentDepthTextureId&&
      R7AuxiliaryFill.rawIndependentDepthShadowPending==!rawAdopt&&
      R7AuxiliaryFill.rawIndependentDepthShadow==(rawAdopt?nullptr:&auxZ));
    assert(!R7SharedInputIdentity(&auxZ).Valid());
    if(primaryMode==2)assert(rawRT(&fourth)==S_OK&&R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent);
    auto* expected=primaryMode?&fourth:&aux;
    if(fault==4){
     assert(rawClear(3)==S_OK&&!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
    }else{
     assert(rawClear(1)==S_OK&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent);
     ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
     unsigned draws=0;
     auto draw=[&](){++draws;assert(game.rt[0]==expected&&!game.depth&&game.rt[2]==&third);return S_OK;};
     {InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
     assert(draws==1&&R7AuxiliaryFill.Current());
     if(fault==5){
      if(!rawAdopt){assert(R7RawIndependentHandoffEligible(&game,4,nullptr));assert(bindZ(false,nullptr,1)==E_FAIL);}
      else{auto fail=[](){return E_FAIL;};InternalPassScope upper;assert(R7ExecuteRawCandidateVb(&game,fail)==E_FAIL);}
      assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current()&&!R7SharedInputIdentity(expected).Valid());
     }else{
      if(primaryMode&&initialized)assert(SetRenderTargetDest(&game,0,expected)==S_OK&&R7AuxiliaryFill.Current());
      if(!rawAdopt){
       assert(R7RawIndependentHandoffEligible(&game,4,nullptr));
       assert(bindZ(false,nullptr)==S_OK&&R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.rawIndependentDepthShadowPending);
      }
      if(primaryMode&&!initialized)assert(SetRenderTargetDest(&game,0,expected)==S_OK&&R7AuxiliaryFill.Current());
      assert(!TrackedDepthStencil&&!game.depth);
      // Reattach a retained Z after null reconciliation; a new full Clear
      // is mandatory and no old color or depth receipt can leak through.
      assert(bindZ(false,&auxZ)==S_OK&&R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent);
      assert(rawClear(7)==S_OK&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.depth==&auxZ);
      assert(bindZ(false,nullptr)==S_OK&&R7AuxiliaryFill.Current());
      assert(SetRenderTargetDest(&game,0,&left)==S_OK);
      assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
      assert(R7SharedInputIdentity(expected).Valid()&&R7SharedInputIdentity(&third).Valid()&&
       !R7SharedInputIdentity(&auxZ).Valid()&&(!primaryMode||!R7SharedInputIdentity(&aux).Valid()));
      game.samples[0]=primaryMode?&fourthTexture:&texture;game.samples[1]=&thirdTexture;
      unsigned consumers=0;bool dirty=false;auto consume=[&](){++consumers;return S_OK;};
      for(unsigned eye=0;eye<2;++eye)assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==S_OK&&!dirty);
      assert(consumers==2);
     }
    }
   }
   assert(!replay.openRasterTicket&&!auxZ.refs&&!fourth.refs&&!third.refs);
  }
  currentCommand={};TrackedDepthStencil=nullptr;game.depth=nullptr;AuxRenderTargetActive[1]=false;reset();++cases;
 }
 // Actual mixed producer -> normal detachment -> retained main Z ->
 // physical LEFT/RIGHT passenger or depthless HUD shared-sampler replay.
 // Failures in candidate or stock raster must abandon their own ticket.
 for(unsigned combined=0;combined<4;++combined)for(unsigned hud=0;hud<2;++hud)for(unsigned fault=0;fault<5;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  third.textureParent=true;third.textureId=++R7AuxiliaryCreationId;thirdTexture.level=&third;thirdTexture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  fourth.textureParent=true;fourth.textureId=++R7AuxiliaryCreationId;fourthTexture.level=&fourth;fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=&third;game.depth=TrackedDepthStencil=combined?nullptr:&auxZ;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=replay.opaqueStaged=true;
  unsigned privateDraws=0,stockDraws=0;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   auto body=[&](){replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);};
   body();if(hud){body();body();replay.glassStaged=true;assert(replay.AuxiliaryTail());}
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   auto clear=[](){return S_OK;};
   {InternalPassScope upper;
    assert(R7ExecuteRawCandidateVb(&game,clear,false,false,combined?1u:7u,true)==S_OK);
    if(combined){
     if(combined==1)assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
     assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ,false,[&](){game.depth=&auxZ;return S_OK;})==S_OK);
     assert(R7ExecuteRawCandidateVb(&game,clear,false,false,7,true)==S_OK&&R7AuxiliaryFill.samplerIndependent);
    }else assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,false,[&](){game.depth=nullptr;return S_OK;})==S_OK);
   }
   if(combined){
    R7IndependentStockRaster adopt;
    assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ,true,[&](){game.depth=&auxZ;return S_OK;},&adopt)==S_OK);
    TrackedDepthStencil=&auxZ;
    if(combined==1)assert(SetRenderTargetDest(&game,0,&fourth)==S_OK&&R7AuxiliaryFill.Current());
    else{
     {InternalPassScope upper;assert(SetRenderTargetDest(&game,2,&fourth)==S_OK);}
     assert(SetRenderTargetDest(&game,2,&fourth)==S_OK&&R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent);
     HRESULT rr=E_FAIL;assert(R7TryRawIndependentRaster(&game,clear,7,true,0,1.f,0,rr,false)&&rr==S_OK);
    }
   }
   if(combined==3){
    {InternalPassScope upper;
     assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,false,[&](){game.depth=nullptr;return S_OK;})==S_OK);
     assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.rawIndependentDepthShadowPending);
     assert(R7ExecuteRawCandidateVb(&game,clear,false,false,1,true)==S_OK&&R7AuxiliaryFill.samplerIndependent);
    }
    assert(R7RawIndependentHandoffEligible(&game,4,nullptr));
   }
   R7IndependentStockRaster zw;
   assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[&](){game.depth=nullptr;return S_OK;},&zw)==S_OK);
   TrackedDepthStencil=nullptr;
   assert(SetRenderTargetDest(&game,0,&left)==S_OK);
   assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
   assert(R7SharedInputIdentity(combined==1?&fourth:&aux).Valid()&&R7SharedInputIdentity(combined>=2?&fourth:&third).Valid());
   if(combined)assert(!R7SharedInputIdentity(combined==1?&aux:&third).Valid()&&!R7SharedInputIdentity(&auxZ).Valid());
   if(!hud){
    R7IndependentStockRaster restore;
    assert(R7ExecuteAuxiliaryDepthBind(&game,&ld,true,[&](){game.depth=&ld;return S_OK;},&restore)==S_OK);
    TrackedDepthStencil=&ld;
   }
   game.vp={};game.clip={};game.samples[0]=combined==1?&fourthTexture:&texture;game.samples[1]=combined>=2?&fourthTexture:&thirdTexture;game.samples[20]=game.samples[0];
   OutRunVR::QuestCockpitV2::passenger=!hud;
   currentCommand=hud?PhysicalDrawCommand{RenderScope::ScreenHud,ProducerToken::OutRunHudText}:PhysicalDrawCommand{};
   ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
   for(unsigned eye=0;eye<2;++eye){
    game.rt[0]=eye?&right:&left;game.depth=hud?nullptr:eye?&rd:&ld;
    if(eye&&fault==4)game.samples[1]=nullptr;
    auto draw=[&](){
     const bool candidate=game.rt[0]==ExternalAtomicCandidates.eyes[eye].color;
     if(candidate){++privateDraws;assert(game.depth==(hud?nullptr:ExternalAtomicCandidates.eyes[eye].depth));}
     else {++stockDraws;assert(game.rt[0]==(eye?&right:&left));assert(game.depth==(hud?nullptr:eye?&rd:&ld));}
     assert(game.samples[0]==(combined==1?&fourthTexture:&texture)&&game.samples[20]==game.samples[0]);
     assert(game.samples[1]==(eye&&fault==4?nullptr:combined>=2?&fourthTexture:&thirdTexture));
     if(eye&&((fault==1&&candidate)||(fault==2&&!candidate)))return E_FAIL;
     if(eye&&fault==3&&!candidate)--game.clip.right;
     return S_OK;
    };
    HRESULT hr;{InternalPassScope upper;hr=R7ExecuteRawCandidateVb(&game,draw);}
    assert(hr==(eye&&fault==2?E_FAIL:S_OK));
    assert(!replay.openRasterTicket&&!ExternalAtomicCandidates.sceneTransferInFlight);
    if(!ExternalAtomicReplayEpoch)break;
   }
   assert(stockDraws==2&&privateDraws==2);
   if(!fault)assert(ExternalAtomicReplayEpoch==PresentEpoch&&replay.auxiliary[0]==1&&replay.auxiliary[1]==1&&!replay.failed);
   else assert(!ExternalAtomicReplayEpoch&&replay.failed);
   OutRunVR::QuestCockpitV2::passenger=false;
  }
  currentCommand={};reset();++cases;
 }
 // Raw depth-only RT0 permits a detached same-eye transfer but never
 // yields a color source or a color-valid FIFO receipt.
 for(bool standalone:{false,true})for(unsigned fault=0;fault<7;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  unknown.textureParent=third.textureParent=fourth.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;fourthTexture.level=&fourth;
  secondTexture.usage=thirdTexture.usage=fourthTexture.usage=1;privateCreate=true;
  auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;
  if(standalone){third.textureParent=false;third.id=++R7AuxiliaryCreationId;}
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=true;replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   auto body=[&](){replay.Open(true);{ScopedNativeVehiclePhysical leaf(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);};
   body();
   for(unsigned eye=0;eye<2;++eye){
    currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
    auto* live=eye?&right:&left;auto* source=eye?&unknown:&aux;
    auto* sample=eye?&secondTexture:&texture;
    game.rt[0]=TrackedRenderTarget=&left;game.depth=TrackedDepthStencil=nullptr;
    for(auto& t:game.samples)t=nullptr;
    assert(StretchRectDest(&game,live,nullptr,source,nullptr,0)==S_OK&&ExternalAtomicReplayEpoch);
    game.rt[0]=TrackedRenderTarget=&third;game.depth=TrackedDepthStencil=&auxZ;
    game.samples[0]=sample;game.colorMask=0;
    auto clear=[&](){game.depth->pixels=51;return S_OK;};
    {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,6,true,0,1.f,0)==S_OK);}
    auto& z=ExternalAtomicCandidates.sceneCopies[2+eye];
    assert(ExternalAtomicReplayEpoch&&z.stock==&third&&!z.colorValid&&z.mirrorDepth&&z.depthSerial==R7AuxiliaryContentSerial);
    const bool bad=eye&&fault;
    if(bad&&fault==1)game.colorMask=15;
    if(bad&&fault==2)game.colorMaskFail=true;
    if(bad&&fault==3)game.rt[2]=&fourth;
    if(bad&&fault==4)z.mirror->containerFail=true;
    if(bad&&fault==5)--z.depthSerial;
    const auto n=copies;
    {InternalPassScope raw;assert(StretchRectDest(&game,bad&&fault==6?&third:source,nullptr,&fourth,nullptr,0)==S_OK);}
    if(bad){assert(copies==n+1&&!ExternalAtomicReplayEpoch&&!z.colorValid);break;}
    assert(copies==n+2&&ExternalAtomicReplayEpoch&&!z.colorValid&&z.depthSerial==R7AuxiliaryContentSerial);
    const auto f=fills;
    {InternalPassScope raw;assert(ColorFillDest(&game,&fourth,nullptr,77)==S_OK);}
    assert(fills==f+2&&ExternalAtomicReplayEpoch&&!z.colorValid&&z.depthSerial==R7AuxiliaryContentSerial);
    game.samples[0]=&fourthTexture;
    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
    unsigned raster=0;auto draw=[&](){++raster;++game.depth->pixels;return S_OK;};
    {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
    assert(raster==2&&ExternalAtomicReplayEpoch&&!z.colorValid&&z.mirrorDepth->pixels==52);
    assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
    TrackedDepthStencil=nullptr;
    assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
    TrackedRenderTarget=&left;game.colorMask=15;
   }
   body();body();
  }
  if(!fault)assert(replay.Ready());
  currentCommand={};reset();++cases;
 }
 // Deferred full color seed with a retained depth-only Z whose physical
 // stock pointer was reused for the opposite eye. Stale allocation is
 // not an owner, and missing/ambiguous current provenance fails closed.
 for(bool intz:{false,true})for(unsigned fault=0;fault<3;++fault){
  reset();using namespace OutRunVR::DinoSidecar;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  if(intz)assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  else{auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;}
  unknown.textureParent=fourth.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;fourthTexture.level=&fourth;secondTexture.usage=fourthTexture.usage=1;
  third.id=++R7AuxiliaryCreationId;privateCreate=true;
  bool dirty=false;HRESULT hr=E_FAIL;
  for(unsigned eye=0;eye<2;++eye){
   auto* live=eye?&right:&left;auto* source=eye?&unknown:&aux;auto* sample=eye?&secondTexture:&texture;
   game.rt[0]=TrackedRenderTarget=&left;game.depth=TrackedDepthStencil=nullptr;
   game.samples[0]=nullptr;
   assert(StretchRectDest(&game,live,nullptr,source,nullptr,0)==S_OK&&ExternalAtomicReplayEpoch);
   game.rt[0]=TrackedRenderTarget=&third;game.depth=TrackedDepthStencil=&auxZ;
   game.samples[0]=sample;game.colorMask=0;
   auto zclear=[&](){game.depth->pixels=41+eye;return S_OK;};
   assert(R7TrySceneAuxiliaryRaster(&game,zclear,true,hr,dirty,6,true)&&!dirty&&hr==S_OK&&ExternalAtomicReplayEpoch);
  }
  auto& stale=ExternalAtomicCandidates.sceneCopies[2];auto& old=ExternalAtomicCandidates.sceneCopies[3];
  assert(stale.stockDepth==&auxZ&&old.stockDepth==&auxZ&&!stale.depthSerial&&old.depthSerial==R7AuxiliaryContentSerial);
  auto* retained=old.mirrorDepth;
  game.samples[0]=nullptr;
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&fourth;return S_OK;},&fourth,true)==S_OK);
  TrackedRenderTarget=&fourth;game.colorMask=15;
  assert(old.depthSerial==R7AuxiliaryContentSerial);
  if(fault==1)--old.depthSerial;
  if(fault==2){stale.depthSerial=R7AuxiliaryContentSerial;stale.epoch=PresentEpoch;}
  static unsigned seeds;seeds=0;
  auto deferred=+[](IDirect3DDevice9* d,DWORD flags,D3DCOLOR value,float,DWORD)->HRESULT{
   assert(InternalStereoPass&&flags==1&&value==77);++seeds;d->rt[0]->pixels=value;return S_OK;};
  unsigned calls=0;
  auto color=[&](){++calls;fourth.pixels=77;return S_OK;};
  const bool handled=R7TryDeferredRetainedColorClear(&game,0,nullptr,1,color,hr,dirty,deferred,77,1.f,0);
  if(fault){assert(!handled&&!calls&&!seeds);reset();++cases;continue;}
  assert(handled&&!dirty&&hr==S_OK&&calls==1&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.deferredDepthOwner==4);
  game.samples[0]=&secondTexture;
  unsigned draws=0;
  auto draw=[&](){++draws;assert(game.depth->pixels==42);++game.rt[0]->pixels;++game.depth->pixels;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty)&&!dirty&&hr==S_OK&&ExternalAtomicReplayEpoch);
  const auto& c=ExternalAtomicCandidates.sceneCopies[5];
  assert(seeds==1&&draws==2&&c.stock==&fourth&&c.colorValid&&c.mirrorDepth==retained&&!old.mirrorDepth&&
   c.mirror->pixels==78&&fourth.pixels==78&&retained->pixels==43&&auxZ.pixels==43);
  reset();++cases;
 }
 // Actual normal Z hook plus raw INTZ resume after complete detachment.
 // Any physical writer during an unresolved RT/Z handoff executes stock
 // exactly once, including failed calls and already-revoked candidates.
 for(unsigned fault=0;fault<26;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;privateCreate=true;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=true;replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical leaf(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
   game.rt[0]=TrackedRenderTarget=&unknown;game.depth=TrackedDepthStencil=&auxZ;
   game.samples[0]=&texture;
   auto clear=[](){game.rt[0]->pixels=10;game.depth->pixels=61;return S_OK;};
   {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,7,true,0,1.f,0)==S_OK);}
   auto& e=ExternalAtomicCandidates.sceneCopies[2];assert(e.depthSerial==R7AuxiliaryContentSerial&&e.depthTextureEpoch==PresentEpoch);
   game.samples[0]=nullptr;
   {InternalPassScope raw;assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);}
   assert(R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch);
   if(fault<8){
    assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
    assert(!R7RawSceneDepthPending.device&&!TrackedDepthStencil&&!game.depth&&ExternalAtomicReplayEpoch);
    if(fault==2)game.samples[20]=&depthTexture;
    if(fault==3)++R7AuxiliaryContentSerial;
    if(fault==4)game.failDepthBind=game.depthBinds+1;
    if(fault==5)game.onAttachmentBind=+[](unsigned slot,IDirect3DSurface9*){if(slot==4)game.depth=nullptr;};
    const auto before=game.depthBinds;
    {InternalPassScope raw;assert(SetDepthStencilSurfaceDest(&game,&auxZ)==(fault==4?E_FAIL:S_OK));}
    assert(game.depthBinds==before+1&&!TrackedDepthStencil);
    if(fault>=2&&fault<=5){
     assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7RawSceneDepthPending.device);
    }else{
     assert(game.depth==&auxZ&&R7RawSceneDepthPending.physicalDepth==&auxZ&&R7RawSceneDepthPending.device);
     assert(R7RawSceneDepthHandoffEligible(&game,&auxZ)&&e.depthSerial==R7AuxiliaryContentSerial);
     if(fault==6)game.samples[19]=e.mirrorDepthTexture;
     if(fault==7)++R7AuxiliaryContentSerial;
     const auto binds=game.depthBinds;
     assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK&&game.depthBinds==binds+1);
     assert(!R7RawSceneDepthPending.device&&TrackedDepthStencil==&auxZ&&game.depth==&auxZ);
     if(fault>=6)assert(!ExternalAtomicReplayEpoch&&replay.failed);
     else{
      assert(ExternalAtomicReplayEpoch&&e.depthSerial==R7AuxiliaryContentSerial&&!replay.failed);
      if(fault==1){
       game.samples[0]=&texture;
       unsigned draws=0;auto write=[&](){++draws;assert(game.depth->pixels==61);game.depth->pixels=62;return S_OK;};
       {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,write,false,false,7,true,0,1.f,0)==S_OK);}
       assert(draws==2&&game.depth==&auxZ&&e.mirrorDepth->pixels==62&&ExternalAtomicReplayEpoch);
       game.samples[0]=nullptr;
      }
      const unsigned expectedDepth=fault==1?62:61;
      {InternalPassScope raw;assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);}
      assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
      assert(SetRenderTargetDest(&game,0,&left)==S_OK);
      game.samples[0]=&depthTexture;bool dirty=false;unsigned draws=0;
      auto draw=[&](){++draws;assert(game.samples[0]==e.mirrorDepthTexture&&e.mirrorDepth->pixels==expectedDepth);return S_OK;};
      assert(R7ExecuteSceneSamplerDraw(&game,0,draw,dirty)==S_OK&&!dirty&&draws==1&&game.samples[0]==&depthTexture);
     }
    }
   }else{
    const unsigned route=(fault-8)%9;
    const bool failed=fault>=17;
    if(failed)ExternalAtomicReplayEpoch=0; // outer witness may retire first
    RightDepthSynchronized=RightStencilSynchronized=true;
    const auto stamp=LastMainDepthClearStamp.invalidations;
    const auto serial=R7AuxiliaryContentSerial;
    unsigned calls=0;
    HRESULT hr=E_FAIL;
    if(route==0){
     const auto n=copies;if(failed)copyFail=n+1;
     hr=StretchRectDest(&game,&left,nullptr,&third,nullptr,0);calls=copies-n;
    }else if(route==1){
     const auto n=fills;fillFail=failed;
     hr=ColorFillDest(&game,&third,nullptr,7);calls=fills-n;
    }else if(route==2){
     explicitFail=failed;hr=CandidateReadbackDest(&game,&left,&third);calls=readbacks;
    }else if(route==3){
     explicitFail=failed;hr=UpdateSurfaceDest(&game,&left,nullptr,&third,nullptr);calls=surfaceUploads;
    }else if(route==4){
     hr=R7AuxiliaryTextureUpdateDest(&game,&texture,&thirdTexture);calls=uploads;
    }else if(route==5){
     hr=R7AuxiliaryComposeDest(&game,&left,&third,&vb,1,&vb,0,0,0);calls=composes;
    }else if(route==6){
     const auto n=CandidateAuxRectPatchHook.calls;
     hr=R7AuxiliaryRectPatchDest(&game,0,nullptr,nullptr);calls=CandidateAuxRectPatchHook.calls-n;
    }else{
     auto draw=[&](){++calls;return failed?E_FAIL:S_OK;};
     if(route==7){InternalPassScope raw;hr=R7ExecuteRawCandidateVb(&game,draw);}
     else hr=R7ExecuteUnmirroredGameRaster(&game,draw,true,D3DCLEAR_ZBUFFER);
    }
    assert(calls==1&&hr==((failed||(route>=4&&route<=6))?E_FAIL:S_OK));
    if(R7RawSceneDepthPending.device||ExternalAtomicReplayEpoch||!replay.failed)std::cerr<<"pending writer failure fault="<<fault<<" route="<<route<<" pending="<<bool(R7RawSceneDepthPending.device)<<" epoch="<<ExternalAtomicReplayEpoch<<" failed="<<replay.failed<<std::endl;
    assert(!R7RawSceneDepthPending.device&&!ExternalAtomicReplayEpoch&&replay.failed);
    assert(!RightDepthSynchronized&&!RightStencilSynchronized&&LastMainDepthClearStamp.invalidations>stamp&&R7AuxiliaryContentSerial>serial);
    assert(!ExternalAtomicCandidates.sceneTransferInFlight);
   }
  }
  currentCommand={};reset();assert(!auxZ.refs&&!depthTexture.refs&&!privateDepthTextures[0].refs);++cases;
 }
 // Late normal shadow-reference callback must not resurrect a graph.
 // Verify both actual normal RT0 and depth hook, and preserve a successor
 // generation if a synchronous reference callback has retired this one.
 for(unsigned route=0;route<2;++route)for(unsigned fault=0;fault<5;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;privateCreate=true;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=true;replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical leaf(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
   game.rt[0]=TrackedRenderTarget=&unknown;game.depth=TrackedDepthStencil=&auxZ;
   game.samples[0]=&texture;
   auto clear=[](){game.rt[0]->pixels=10;game.depth->pixels=61;return S_OK;};
   {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,7,true,0,1.f,0)==S_OK);}
   auto& e=ExternalAtomicCandidates.sceneCopies[2];assert(e.depthSerial==R7AuxiliaryContentSerial&&e.depthTextureEpoch==PresentEpoch);
   game.samples[0]=nullptr;
   {InternalPassScope raw;assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);}
   assert(R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch);
   if(!route){
    assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK&&!R7RawSceneDepthPending.device);
    {InternalPassScope raw;assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);}
    assert(R7RawSceneDepthHandoffEligible(&game,&auxZ));
   }else{
    {InternalPassScope raw;assert(SetRenderTargetDest(&game,0,&third)==S_OK);}
    assert(R7RawSceneTargetHandoffEligible(&game,0,&third));
   }
   if(fault==1)onShadowReplace=+[](){++R7AuxiliaryContentSerial;};
   if(fault==2)onShadowReplace=+[](){game.NativeWvp();};
   if(fault==3)onShadowReplace=+[](){game.rt[0]=&fourth;};
   if(fault==4)onShadowReplace=+[](){++ExternalAtomicCandidates.generation;++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;};
   const auto n=route?game.binds:game.depthBinds;
   assert((route?SetRenderTargetDest(&game,0,&third):SetDepthStencilSurfaceDest(&game,&auxZ))==S_OK);
   assert((route?game.binds:game.depthBinds)==n+1);
   if(!fault){
    assert(ExternalAtomicReplayEpoch==PresentEpoch&&!replay.failed);
    if(route)assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
    assert(!R7RawSceneDepthPending.device&&e.depthSerial==R7AuxiliaryContentSerial);
   }else if(fault==4)assert(ExternalAtomicCandidates.generation==2&&PresentEpoch==10&&ExternalAtomicReplayEpoch==10&&!replay.failed);
   else assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7RawSceneDepthPending.device);
  }
  currentCommand={};reset();assert(!auxZ.refs&&!depthTexture.refs&&!privateDepthTextures[0].refs);++cases;
 }
 // Real RT hook: detached scene INTZ survives ordered raw RT0/sparse
 // MRT changes and exact normal reconciliation, in either shadow order.
 for(unsigned fault=0;fault<18;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;privateCreate=true;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=true;replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical leaf(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
   game.rt[0]=TrackedRenderTarget=&unknown;game.depth=TrackedDepthStencil=&auxZ;
   game.samples[0]=&texture;
   auto clear=[](){game.rt[0]->pixels=10;game.depth->pixels=61;return S_OK;};
   {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,7,true,0,1.f,0)==S_OK);}
   auto& e=ExternalAtomicCandidates.sceneCopies[2];assert(e.depthSerial==R7AuxiliaryContentSerial&&e.depthTextureEpoch==PresentEpoch);
   game.samples[0]=nullptr;
   {InternalPassScope raw;
    assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,false,[]{game.depth=nullptr;return S_OK;})==S_OK);
   }
   assert(R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch);
   auto rt=[&](bool raw,unsigned slot,IDirect3DSurface9* value){
    if(raw){InternalPassScope upper;return SetRenderTargetDest(&game,slot,value);}
    return SetRenderTargetDest(&game,slot,value);
   };
   auto z=[&](){
    auto h=R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;});
    if(SUCCEEDED(h))TrackedDepthStencil=nullptr;
    return h;
   };
   if(fault>=13&&fault<=15){
    assert(z()==S_OK&&!R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch);
    if(fault==14)game.samples[20]=&depthTexture;
    if(fault==15)assert(rt(false,0,&third)==S_OK&&ExternalAtomicReplayEpoch);
    unsigned binds=0;R7IndependentStockRaster witness;
    assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ,true,[&](){++binds;game.depth=&auxZ;return S_OK;},&witness)==S_OK);
    assert(binds==1&&!R7RawSceneDepthPending.device&&game.depth==&auxZ);
    TrackedDepthStencil=&auxZ;
    if(fault==13)assert(ExternalAtomicReplayEpoch&&e.depthSerial==R7AuxiliaryContentSerial&&!replay.failed);
    else assert(!ExternalAtomicReplayEpoch&&replay.failed);
   }else if(fault==10||fault==11){
    if(fault==11)game.samples[20]=&depthTexture;
    {InternalPassScope raw;assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ,false,[]{game.depth=&auxZ;return S_OK;})==S_OK);}
    assert(!R7RawSceneDepthPending.device&&game.depth==&auxZ);
    if(fault==10)assert(ExternalAtomicReplayEpoch&&e.depthSerial==R7AuxiliaryContentSerial&&!replay.failed);
    else assert(!ExternalAtomicReplayEpoch&&replay.failed);
   }else if(fault==12){
    // A raster in an unresolved shadow graph may only execute stock.
    assert(rt(true,0,&third)==S_OK&&ExternalAtomicReplayEpoch);
    unsigned draws=0;auto draw=[&](){++draws;return S_OK;};
    {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
    assert(draws==1&&!ExternalAtomicReplayEpoch&&replay.failed);
   }else{
    if(fault==3)thirdTexture.wrongDevice=true;
    if(fault==4)game.skipBind=game.binds+1;
    if(fault==5)game.failBind=game.binds+1;
    if(fault==6)game.onAttachmentBind=+[](unsigned,IDirect3DSurface9*){++R7AuxiliaryContentSerial;};
    const auto before=game.binds;
    const auto h=rt(true,0,fault==7?&right:&third);
    assert(h==(fault==5?E_FAIL:S_OK)&&game.binds==before+1);
    if(fault>=3&&fault<=7)assert(!ExternalAtomicReplayEpoch&&!R7RawSceneDepthPending.device&&replay.failed);
    else{
     assert(ExternalAtomicReplayEpoch&&R7RawSceneDepthPending.device&&game.rt[0]==&third&&TrackedRenderTarget==&unknown);
     // Recycled identity or a changed device is not the previous raw lease.
     if(fault>=16){
      if(fault==16)++third.textureId;else thirdTexture.wrongDevice=true;
      assert(rt(false,0,&third)==S_OK&&!ExternalAtomicReplayEpoch&&replay.failed);
     }else{
     // Bind an exact sparse slot, without a color receipt for the fresh target.
     assert(rt(true,2,&unknown)==S_OK&&ExternalAtomicReplayEpoch);
     if(fault==8){
      assert(rt(true,3,&unknown)==S_OK&&!ExternalAtomicReplayEpoch&&replay.failed);
     }else if(fault==9){
      assert(rt(false,0,&left)==S_OK&&!ExternalAtomicReplayEpoch&&replay.failed);
     }else{
      if(fault==1)assert(z()==S_OK&&R7RawSceneDepthPending.device);
      assert(rt(false,2,&unknown)==S_OK&&R7RawSceneDepthPending.device);
      assert(rt(false,0,&third)==S_OK&&TrackedRenderTarget==&third);
      if(fault!=1)assert(z()==S_OK);
      assert(!R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch&&e.depthSerial==R7AuxiliaryContentSerial);
      assert(rt(false,2,nullptr)==S_OK&&rt(false,0,&left)==S_OK);
      game.samples[0]=&depthTexture;
      bool dirty=false;unsigned draws=0;
      auto draw=[&](){++draws;assert(game.samples[0]==e.mirrorDepthTexture&&e.mirrorDepth->pixels==61);return S_OK;};
      assert(R7ExecuteSceneSamplerDraw(&game,0,draw,dirty)==S_OK&&!dirty&&draws==1&&game.samples[0]==&depthTexture);
     }
     }
    }
   }
  }
  currentCommand={};reset();assert(!auxZ.refs&&!depthTexture.refs&&!privateDepthTextures[0].refs);++cases;
 }
 // Actual raw native Z detach, exact normal null reconciliation and
 // subsequent main/HUD depth sampling. No raw shadow is an input receipt.
 for(unsigned fault=0;fault<12;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;privateCreate=true;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=true;replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical leaf(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
   game.rt[0]=TrackedRenderTarget=&unknown;game.depth=TrackedDepthStencil=&auxZ;
   game.samples[0]=&texture;
   auto clear=[](){game.rt[0]->pixels=10;game.depth->pixels=61;return S_OK;};
   {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,7,true,0,1.f,0)==S_OK);}
   auto& e=ExternalAtomicCandidates.sceneCopies[2];assert(e.depthSerial==R7AuxiliaryContentSerial&&e.depthTextureEpoch==PresentEpoch);
   game.samples[0]=nullptr;
   if(fault==3)e.mirrorDepthTexture->wrongDevice=true;
   if(fault==4)game.rt[2]=&third;
   unsigned rawBinds=0,normalBinds=0;
   if(fault>=10){
    unsigned noops=0;
    {InternalPassScope raw;assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ,false,[&](){
     ++noops;if(fault==11)game.depth=nullptr;return S_OK;
    })==S_OK);}
    assert(noops==1&&!R7RawSceneDepthPending.device);
    if(fault==11)assert(!ExternalAtomicReplayEpoch&&replay.failed);
    else assert(ExternalAtomicReplayEpoch&&e.depthSerial==R7AuxiliaryContentSerial&&game.depth==&auxZ);
   }else{
   HRESULT got=E_FAIL;
   {InternalPassScope raw;got=R7ExecuteAuxiliaryDepthBind(&game,nullptr,false,[&](){
    ++rawBinds;if(fault!=2)game.depth=nullptr;return fault==1?E_FAIL:S_OK;
   });}
   assert(rawBinds==1&&got==(fault==1?E_FAIL:S_OK));
   if(fault>=1&&fault<=4){assert(!ExternalAtomicReplayEpoch&&!R7RawSceneDepthPending.device&&replay.failed);}
   else{
    assert(R7RawSceneDepthHandoffEligible(&game,nullptr)&&TrackedDepthStencil==&auxZ&&!game.depth&&e.depthSerial==R7AuxiliaryContentSerial);
    if(fault==5){
     assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ,true,[&](){++normalBinds;game.depth=&auxZ;return S_OK;})==S_OK);
     assert(!ExternalAtomicReplayEpoch&&normalBinds==1&&replay.failed);
    }else if(fault==6){
     unsigned draws=0;auto draw=[&](){++draws;return S_OK;};
     {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
     assert(!ExternalAtomicReplayEpoch&&draws==1&&replay.failed);
    }else if(fault==7){
     assert(R7ExecuteAuxiliaryTargetBind(&game,0,[&](){++normalBinds;game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
     assert(!ExternalAtomicReplayEpoch&&normalBinds==1&&replay.failed);
    }else{
     if(fault==8)++R7AuxiliaryContentSerial;
     assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[&](){
      ++normalBinds;game.depth=nullptr;if(fault==9)e.mirrorDepthTexture->wrongDevice=true;return S_OK;
     })==S_OK);
     TrackedDepthStencil=nullptr;
     assert(normalBinds==1&&!R7RawSceneDepthPending.device);
     if(fault)assert(!ExternalAtomicReplayEpoch&&replay.failed);
     else{
      assert(ExternalAtomicReplayEpoch&&e.depthSerial==R7AuxiliaryContentSerial);
      assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
      TrackedRenderTarget=&left;game.samples[0]=&depthTexture;
      bool dirty=false;unsigned draws=0;auto draw=[&](){++draws;assert(game.samples[0]==e.mirrorDepthTexture&&e.mirrorDepth->pixels==61);return S_OK;};
      assert(R7ExecuteSceneSamplerDraw(&game,0,draw,dirty)==S_OK&&!dirty&&draws==1&&game.samples[0]==&depthTexture);
     }
    }
   }
   }
  }
  currentCommand={};reset();assert(!auxZ.refs&&!depthTexture.refs&&!privateDepthTextures[0].refs);++cases;
 }
 // Independent detached INTZ survives a color-only raster, a copy/fill
 // and even an opposite-eye overwrite of the original COLOR attachment.
 // The other eye must still prove a distinct stock depth parent.
 for(unsigned route=0;route<4;++route)for(unsigned fault=0;fault<7;++fault){
  reset();using namespace OutRunVR::DinoSidecar;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  createSecondStockDepth=true;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK&&out==&depthTexture2);
  createSecondStockDepth=false;
  unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;
  privateCreate=true;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  assert(StretchRectDest(&game,&right,nullptr,&unknown,nullptr,0)==S_OK);
  bool dirty=false;HRESULT hr=E_FAIL;
  for(unsigned eye=0;eye<2;++eye){
   game.rt[0]=TrackedRenderTarget=&third;
   game.depth=TrackedDepthStencil=eye?&auxZ2:&auxZ;
   game.samples[0]=eye?&secondTexture:&texture;
   auto clear=[&](){game.rt[0]->pixels=10+eye;game.depth->pixels=41+eye;return S_OK;};
   assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true)&&!dirty&&hr==S_OK&&ExternalAtomicReplayEpoch);
   assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
   TrackedDepthStencil=nullptr;
  }
  auto& a=ExternalAtomicCandidates.sceneCopies[2];auto& b=ExternalAtomicCandidates.sceneCopies[3];
  assert(!a.epoch&&a.depthTextureEpoch==PresentEpoch&&a.depthSerial&&b.epoch==PresentEpoch&&b.depthTextureEpoch==PresentEpoch);
  assert(a.mirrorDepthTexture!=b.mirrorDepthTexture&&a.stockDepthTexture==&depthTexture&&b.stockDepthTexture==&depthTexture2);
  game.samples[0]=nullptr;
  // Same-eye color-only writes cannot expire the detached depth or make
  // its stale bound serial current.
  if(route==0){
   auto draw=[&](){++game.rt[0]->pixels;return S_OK;};
   assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty)&&!dirty&&hr==S_OK);
  }else{
   assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
   TrackedRenderTarget=&left;
   if(route==1)assert(StretchRectDest(&game,&right,nullptr,&third,nullptr,0)==S_OK);
   else if(route==2){
    NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=true;replay.opaqueStaged=true;
    ScopedNativeVehicleStockReplay owner(replay);
    replay.Open(true);{ScopedNativeVehiclePhysical leaf(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
    assert(ColorFillDest(&game,&third,nullptr,77)==S_OK);
   }else{
    // Re-seed color for the first eye; this does not overwrite either Z.
    assert(StretchRectDest(&game,&left,nullptr,&third,nullptr,0)==S_OK);
   }
  }
  assert(ExternalAtomicReplayEpoch&&a.depthTextureEpoch==PresentEpoch&&b.depthTextureEpoch==PresentEpoch);
  assert(a.depthSerial!=R7AuxiliaryContentSerial&&b.depthSerial!=R7AuxiliaryContentSerial);
  game.rt[0]=TrackedRenderTarget=&left;
  for(unsigned eye=0;eye<2;++eye){
   auto& e=eye?b:a;auto& other=eye?a:b;
   auto* sample=eye?&depthTexture2:&depthTexture;
   game.samples[0]=game.samples[20]=sample;
   if(eye&&fault==1)game.samples[0]=other.stockDepthTexture;
   if(eye&&fault==2)e.mirrorDepthTexture->wrongDevice=true;
   if(eye&&fault==3)game.depth=e.stockDepth;
   if(eye&&fault==4)++e.stockDepth->depthTextureId;
   if(eye&&fault==5)e.depthTextureEpoch=0;
   if(eye&&fault==6){
    // An injected second active receipt for the exact same stock texture
    // must fail even when it belongs to the opposite eye.
    auto& duplicate=ExternalAtomicCandidates.sceneCopies[4];
    duplicate.stockDepth=e.stockDepth;e.stockDepth->AddRef();
    duplicate.mirrorDepth=&privateZ[7];privateZ[7].AddRef();
    duplicate.stockDepthTexture=e.stockDepthTexture;e.stockDepthTexture->AddRef();
    duplicate.mirrorDepthTexture=&privateDepthTextures[7];privateDepthTextures[7].AddRef();
    duplicate.depthTextureId=e.depthTextureId;duplicate.depthTextureEpoch=PresentEpoch;duplicate.depthSerial=e.depthSerial;
   }
   unsigned consumed=0;
   auto draw=[&](){++consumed;assert(game.samples[0]==e.mirrorDepthTexture&&game.samples[20]==e.mirrorDepthTexture&&e.mirrorDepth->pixels==41+eye);return S_OK;};
   auto got=R7ExecuteSceneSamplerDraw(&game,eye,draw,dirty);
   assert(!dirty&&got==(eye&&fault?E_FAIL:S_OK)&&consumed==unsigned(!eye||!fault));
   assert(game.samples[20]==sample&&game.samples[0]==(eye&&fault==1?other.stockDepthTexture:sample));
   game.depth=nullptr;
  }
  reset();assert(!auxZ.refs&&!auxZ2.refs&&!depthTexture.refs&&!depthTexture2.refs&&!privateDepthTextures[0].refs&&!privateDepthTextures[1].refs);++cases;
 }
 // Depth-only placeholder to initialized sparse MRT, then INTZ consumption
 // via the actual raw native shadow/passenger owners.
 // Normal RT0 transition carries an exact same-eye retained Z owned
 // by a different color receipt. Raw explicit writes and the next actual
 // raster must preserve and then transfer that ownership without a Clear.
 for(bool standalone:{false,true})for(unsigned fault=0;fault<8;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  unknown.textureParent=third.textureParent=fourth.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;fourthTexture.level=&fourth;
  secondTexture.usage=thirdTexture.usage=fourthTexture.usage=1;privateCreate=true;
  if(standalone){third.textureParent=false;third.id=++R7AuxiliaryCreationId;}
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=true;replay.opaqueStaged=true;
  unsigned physical=0,mirrored=0,consumed=0;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   auto body=[&](){replay.Open(true);{ScopedNativeVehiclePhysical leaf(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);};
   body();assert(replay.AuxiliaryGap());
   for(unsigned eye=0;eye<2;++eye){
    currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
    auto* live=eye?&right:&left;auto* first=eye?&unknown:&aux;
    auto* sample=eye?&secondTexture:&texture;
    game.rt[0]=TrackedRenderTarget=&left;game.depth=TrackedDepthStencil=nullptr;
    for(auto& t:game.samples)t=nullptr;
    assert(StretchRectDest(&game,live,nullptr,first,nullptr,0)==S_OK&&ExternalAtomicReplayEpoch);
    game.rt[0]=TrackedRenderTarget=&third;game.depth=TrackedDepthStencil=&auxZ;
    game.samples[0]=sample;game.colorMask=0;
    unsigned clears=0;
    auto clear=[&](){++clears;game.depth->pixels=51;return S_OK;};
    {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,6,true,0,1.f,0)==S_OK);}
    assert(clears==2&&ExternalAtomicReplayEpoch);
    auto& old=ExternalAtomicCandidates.sceneCopies[2+eye];
    auto& now=ExternalAtomicCandidates.sceneCopies[eye];
    auto* z=old.mirrorDepth;
    assert(z&&!old.colorValid&&old.depthSerial==R7AuxiliaryContentSerial&&!now.depthSerial);
    game.samples[0]=nullptr;
    assert(R7ExecuteAuxiliaryTargetBind(&game,0,[&](){game.rt[0]=first;return S_OK;},first,true)==S_OK);
    TrackedRenderTarget=first;game.colorMask=15;
    assert(old.depthSerial==R7AuxiliaryContentSerial&&now.serial!=R7AuxiliaryContentSerial);
    const bool bad=eye&&fault;
    if(bad&&fault==1)--old.depthSerial;
    if(bad&&fault==2)old.mirrorDepthTexture->wrongDevice=true;
    if(bad&&fault==3)++auxZ.depthTextureId;
    // A normal secondary RT bind is a non-writing transition. The old
    // placeholder is detached, but the same actual Z must stay owned.
    assert(R7ExecuteAuxiliaryTargetBind(&game,2,[]{game.rt[2]=&fourth;return S_OK;},&fourth,true)==S_OK);
    if(!bad||fault>=2)assert(old.depthSerial==R7AuxiliaryContentSerial);
    unsigned raster=0;
    auto seedColor=[&](){++raster;game.rt[0]->pixels=71;game.rt[2]->pixels=72;
     if(bad&&fault==6&&raster==2)onSurfaceRelease=+[](IDirect3DSurface9*){
      auto& c=ExternalAtomicCandidates.sceneCopies[1];
      if(c.mirrorDepthTexture){onSurfaceRelease=nullptr;c.mirrorDepthTexture->wrongDevice=true;}
     };
     return S_OK;};
    {InternalPassScope raw;
     if(bad&&fault==7){
      ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
      assert(R7ExecuteRawCandidateVb(&game,seedColor)==S_OK);
     }else assert(R7ExecuteRawCandidateVb(&game,seedColor,false,false,1,true,0,1.f,0)==S_OK);
    }
    if(bad&&(fault<=3||fault>=6)){
     assert(!ExternalAtomicReplayEpoch&&raster==(fault==6?2u:1u));
     if(fault==6)assert(!onSurfaceRelease&&now.mirrorDepth==z&&now.mirrorDepthTexture->wrongDevice);
     break;
    }
    assert(raster==2&&ExternalAtomicReplayEpoch&&now.mirrorDepth==z&&!old.mirrorDepth&&!old.colorValid);
    assert(now.depthSerial==R7AuxiliaryContentSerial&&z->pixels==51&&auxZ.pixels==51);
    auto& mrt=ExternalAtomicCandidates.sceneCopies[4+eye];
    assert(mrt.colorValid&&mrt.stock==&fourth&&mrt.mirror->pixels==72);
    assert(R7ExecuteAuxiliaryTargetBind(&game,2,[]{game.rt[2]=nullptr;return S_OK;},nullptr,true)==S_OK);
    game.samples[0]=&fourthTexture;
    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
    auto shadow=[&](){
     if(game.rt[0]==now.mirror){++mirrored;assert(game.depth==z&&game.samples[0]==mrt.mirrorTexture);}
     else{++physical;assert(game.rt[0]==first&&game.depth==&auxZ);}
     ++game.depth->pixels;return S_OK;
    };
    {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,shadow)==S_OK);}
    assert(ExternalAtomicReplayEpoch&&z->pixels==52&&auxZ.pixels==52);
    assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
    TrackedDepthStencil=nullptr;
    assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
    TrackedRenderTarget=&left;game.rt[0]=live;game.depth=eye?&rd:&ld;TrackedDepthStencil=&ld;
    game.samples[0]=sample;game.samples[1]=&depthTexture;
    if(bad&&fault==4)now.mirrorDepthTexture->wrongDevice=true;
    if(bad&&fault==5)game.samples[1]=now.mirrorDepthTexture;
    OutRunVR::QuestCockpitV2::passenger=true;currentCommand={};
    auto passenger=[&](){
     if(game.rt[0]==ExternalAtomicCandidates.eyes[eye].color){
      ++consumed;assert(game.samples[0]==now.mirrorTexture&&game.samples[1]==now.mirrorDepthTexture);
     }
     return S_OK;
    };
    {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,passenger)==S_OK);}
    OutRunVR::QuestCockpitV2::passenger=false;
    if(bad){assert(!ExternalAtomicReplayEpoch);break;}
    assert(ExternalAtomicReplayEpoch&&!replay.openRasterTicket);
   }
   body();body();
  }
  assert(replay.Ready()==!fault);
  if(!fault)assert(physical==2&&mirrored==2&&consumed==2&&replay.auxiliary[0]==5&&replay.auxiliary[1]==5);
  currentCommand={};onCopy=onFill=nullptr;onSurfaceRelease=nullptr;reset();++cases;
 }
 // Normal RT0 transition carries an exact same-eye retained Z owned
 // by a different color receipt. Raw explicit writes and the next actual
 // raster must preserve and then transfer that ownership without a Clear.
 for(bool intz:{false,true})for(unsigned fault=0;fault<6;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  if(intz)assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  else{auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;}
  unknown.textureParent=third.textureParent=fourth.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;fourthTexture.level=&fourth;
  secondTexture.usage=thirdTexture.usage=fourthTexture.usage=1;privateCreate=true;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=true;replay.opaqueStaged=true;
  unsigned physical=0,mirrored=0,consumed=0;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   auto body=[&](){replay.Open(true);{ScopedNativeVehiclePhysical leaf(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);};
   body();assert(replay.AuxiliaryGap());
   for(unsigned eye=0;eye<2;++eye){
    currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
    auto* live=eye?&right:&left;auto* first=eye?&unknown:&aux;
    auto* sample=eye?&secondTexture:&texture;
    game.rt[0]=TrackedRenderTarget=&left;game.depth=TrackedDepthStencil=nullptr;
    for(auto& t:game.samples)t=nullptr;
    assert(StretchRectDest(&game,live,nullptr,first,nullptr,0)==S_OK&&ExternalAtomicReplayEpoch);
    game.rt[0]=TrackedRenderTarget=&third;game.depth=TrackedDepthStencil=&auxZ;
    game.samples[0]=sample;
    unsigned clears=0;
    auto clear=[&](){++clears;game.rt[0]->pixels=31;game.depth->pixels=51;return S_OK;};
    {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,7,true,0,1.f,0)==S_OK);}
    assert(clears==2&&ExternalAtomicReplayEpoch);
    auto& old=ExternalAtomicCandidates.sceneCopies[2+eye];
    auto& now=ExternalAtomicCandidates.sceneCopies[eye];
    auto* z=old.mirrorDepth;
    assert(z&&old.depthSerial==R7AuxiliaryContentSerial&&!now.depthSerial);
    game.samples[0]=nullptr;
    assert(R7ExecuteAuxiliaryTargetBind(&game,0,[&](){game.rt[0]=first;return S_OK;},first,true)==S_OK);
    TrackedRenderTarget=first;
    assert(old.depthSerial==R7AuxiliaryContentSerial&&now.serial!=R7AuxiliaryContentSerial);
    const bool bad=eye&&fault;
    if(bad&&fault==1)--old.depthSerial;
    if(bad&&fault==2){if(intz)old.mirrorDepthTexture->wrongDevice=true;else z->desc.Usage=D3DUSAGE_RENDERTARGET;}
    if(bad&&fault==3)game.depth=&ld;
    auto n=copies;RECT crop{0,0,400,300},full{0,0,800,600};
    {InternalPassScope raw;assert(StretchRectDest(&game,&third,&crop,&fourth,&full,0)==S_OK);}
    if(bad&&fault<=3){assert(copies==n+1&&!ExternalAtomicReplayEpoch&&replay.failed);break;}
    assert(copies==n+2&&ExternalAtomicReplayEpoch&&old.depthSerial==R7AuxiliaryContentSerial&&now.serial==R7AuxiliaryContentSerial);
    auto f=fills;
    if(bad&&fault==5){fillCallbackAt=fills+2;onFill=+[](){++ExternalAtomicCandidates.sceneCopies[3].depthSerial;};}
    {InternalPassScope raw;assert(ColorFillDest(&game,bad&&fault==4?&third:&fourth,&crop,77)==S_OK);}
    if(bad){assert(fills==f+(fault==4?1u:2u)&&!ExternalAtomicReplayEpoch&&replay.failed);break;}
    assert(fills==f+2&&old.depthSerial==R7AuxiliaryContentSerial&&!now.depthSerial);
    auto& copy=ExternalAtomicCandidates.sceneCopies[4+eye];
    game.samples[0]=&fourthTexture;
    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
    auto shadow=[&](){
     if(game.rt[0]==now.mirror){++mirrored;assert(game.depth==z&&game.samples[0]==copy.mirrorTexture&&copy.mirror->pixels==77);}
     else{++physical;assert(game.rt[0]==first&&game.depth==&auxZ&&game.samples[0]==&fourthTexture);}
     ++game.rt[0]->pixels;++game.depth->pixels;return S_OK;
    };
    {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,shadow)==S_OK);}
    assert(ExternalAtomicReplayEpoch&&now.depthSerial==R7AuxiliaryContentSerial&&now.mirrorDepth==z&&!old.mirrorDepth&&!old.depthSerial);
    assert(z->pixels==52&&auxZ.pixels==52);
    assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
    TrackedDepthStencil=nullptr;
    assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
    TrackedRenderTarget=&left;game.rt[0]=live;game.depth=eye?&rd:&ld;TrackedDepthStencil=&ld;
    game.samples[0]=sample;game.samples[1]=intz?&depthTexture:nullptr;
    OutRunVR::QuestCockpitV2::passenger=true;currentCommand={};
    auto passenger=[&](){
     if(game.rt[0]==ExternalAtomicCandidates.eyes[eye].color){
      ++consumed;assert(game.samples[0]==now.mirrorTexture&&game.samples[1]==(intz?now.mirrorDepthTexture:nullptr));
     }
     return S_OK;
    };
    {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,passenger)==S_OK);}
    OutRunVR::QuestCockpitV2::passenger=false;
    assert(ExternalAtomicReplayEpoch&&!replay.openRasterTicket);
   }
   body();body();
  }
  assert(replay.Ready()==!fault);
  if(!fault)assert(physical==2&&mirrored==2&&consumed==2&&replay.auxiliary[0]==6&&replay.auxiliary[1]==6);
  currentCommand={};onCopy=onFill=nullptr;reset();++cases;
 }
 // Explicit transfer endpoints: full destination crop/scale seed,
 // frozen source/private parent and device, followed by real native consumer.
 for(bool raw:{false,true})for(unsigned route=0;route<3;++route)for(unsigned fault=0;fault<16;++fault){
  if(fault&&(route!=1||!raw)&&!(fault==1||fault==6||fault==9||fault==13))continue;
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  unknown.textureParent=third.textureParent=fourth.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;fourthTexture.level=&fourth;
  secondTexture.usage=thirdTexture.usage=fourthTexture.usage=1;privateCreate=true;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=true;replay.opaqueStaged=replay.glassStaged=true;
  replay.opened=replay.closed=3;replay.physicalEntries=1;replay.omitted[0]=replay.omitted[1]=1;
  unsigned consumed=0;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   currentCommand={RenderScope::ScreenHud,ProducerToken::OutRunHudText};
   game.depth=TrackedDepthStencil=&ld;
   for(unsigned eye=0;eye<2;++eye){
    auto* live=eye?&right:&left;auto* source=eye?&unknown:&aux;auto* target=eye?&fourth:&third;
    auto* sample=eye?&secondTexture:&texture;auto* targetSample=eye?&fourthTexture:&thirdTexture;
    auto* privateLive=ExternalAtomicCandidates.eyes[eye].color;live->pixels=11;privateLive->pixels=21;
    game.rt[0]=raw?live:&left;game.depth=raw?(eye?&rd:&ld):&ld;
    InternalStereoPass=raw;
    assert(StretchRectDest(&game,live,nullptr,source,nullptr,0)==S_OK&&ExternalAtomicReplayEpoch);
    auto& input=ExternalAtomicCandidates.sceneCopies[eye];
    // Freeze exact endpoint identities before the write. A source crop
    // can seed a fresh full destination; only partial destination is denied.
    RECT crop{10,10,400,300},full{0,0,800,600};
    const bool bad=eye&&fault;
    static IDirect3DTexture9* mutateTexture=nullptr;
    static IDirect3DSurface9* mutateSurface=nullptr;
    mutateTexture=input.mirrorTexture;mutateSurface=input.mirror;
    if(bad&&fault==1)input.mirrorTexture->wrongDevice=true;
    if(bad&&fault==2)input.mirrorTexture->level=target;
    if(bad&&fault==3)sample->wrongDevice=true;
    if(bad&&fault==4)targetSample->wrongDevice=true;
    if(bad&&fault==5)full.right=801;
    if(bad&&fault==6){copyCallbackAt=copies+1;onCopy=+[](){mutateTexture->wrongDevice=true;};}
    if(bad&&fault==7){copyCallbackAt=copies+2;onCopy=+[](){mutateSurface->desc.Width=799;};}
    if(bad&&fault==8){copyCallbackAt=copies+2;onCopy=+[](){onSurfaceRelease=+[](IDirect3DSurface9* p){
     if(p==mutateSurface){onSurfaceRelease=nullptr;mutateTexture->wrongDevice=true;}
    };};}
    if(bad&&fault==9)crop.right=801;
    if(bad&&fault==10){copyCallbackAt=copies+1;onCopy=+[](){mutateSurface->desc.Usage=D3DUSAGE_DEPTHSTENCIL;};}
    if(bad&&fault==11){copyCallbackAt=copies+2;onCopy=+[](){game.clip.right=7;copyFail=copies;};}
    if(bad&&fault==12){copyCallbackAt=copies+2;onCopy=+[](){privateTextures[privateAlloc-1].wrongDevice=true;};}
    if(bad&&fault==13){copyCallbackAt=copies+1;onCopy=+[](){++ExternalAtomicCandidates.sceneCopies[1].serial;};}
    if(bad&&fault==14){copyCallbackAt=copies+1;onCopy=+[](){++ExternalAtomicCandidates.sceneCopies[3].depthSerial;};}
    if(bad&&fault==15){copyCallbackAt=copies+2;onCopy=+[](){++ExternalAtomicCandidates.sceneCopies[1].serial;};}
    const auto n=copies;
    // 0: scene -> live, 1: scene -> fresh RTT, 2: scene -> fresh RTT
    // with implicit full destination. All route through actual StretchRectDest.
    assert(StretchRectDest(&game,source,&crop,route?target:live,route==2?nullptr:&full,0)==S_OK);
    if(bad){
     assert(!ExternalAtomicReplayEpoch&&!replay.openRasterTicket);
     assert(copies==n+((fault==7||fault==8||fault==11||fault==12||fault==15)?2u:1u));
     if(fault==11)assert(FrameStereoIncomplete&&FrameRightDrawFailed);
     break;
    }
    assert(copies==n+2&&ExternalAtomicReplayEpoch&&!replay.openRasterTicket);
    if(route){
     auto& output=ExternalAtomicCandidates.sceneCopies[2+eye];
     assert(output.colorValid&&output.stock==target&&output.mirror->pixels==21);
     assert(ColorFillDest(&game,target,&crop,77)==S_OK&&ExternalAtomicReplayEpoch);
     assert(output.mirror->pixels==77);
     game.samples[0]=game.samples[20]=targetSample;
    }else game.samples[0]=game.samples[20]=sample;
    InternalStereoPass=false;game.rt[0]=live;game.depth=eye?&rd:&ld;
    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
    auto draw=[&](){
     if(game.rt[0]==privateLive){
      ++consumed;auto& selected=ExternalAtomicCandidates.sceneCopies[(route?2u:0u)+eye];
      assert(game.samples[0]==selected.mirrorTexture&&game.samples[20]==selected.mirrorTexture);
      assert(selected.mirror->pixels==(route?77u:21u));
     }
     return S_OK;
    };
    {InternalPassScope rawDraw;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
    assert(ExternalAtomicReplayEpoch&&!replay.openRasterTicket&&game.rt[0]==live&&game.depth==(eye?&rd:&ld));
    assert(game.samples[0]==(route?targetSample:sample)&&game.samples[20]==game.samples[0]);
    game.samples[0]=game.samples[20]=nullptr;
   }
  }
  if(!fault)assert(replay.Ready()&&consumed==2&&replay.auxiliary[0]==(route?4u:3u)&&replay.auxiliary[1]==replay.auxiliary[0]);
  currentCommand={};onCopy=onFill=nullptr;onSurfaceRelease=nullptr;reset();++cases;
 }
 // Reuse a previously seeded RTT allocation with a partial write.
 // Preserve existing Z identity, and reject same-address receipt changes.
 for(unsigned fault=0;fault<5;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;
  cl.pixels=21;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  assert(StretchRectDest(&game,&aux,nullptr,&unknown,nullptr,0)==S_OK);
  auto& entry=ExternalAtomicCandidates.sceneCopies[2];
  auto* oldMirror=entry.mirror;auto* oldTexture=entry.mirrorTexture;
  const auto alloc=privateAlloc;const auto n=copies;
  RECT crop{0,0,400,300};
  if(fault){copyCallbackAt=copies+(fault==4?2u:1u);}
  if(fault==1)onCopy=+[](){++ExternalAtomicCandidates.sceneCopies[2].depthSerial;};
  if(fault==2)onCopy=+[](){++ExternalAtomicCandidates.sceneCopies[0].serial;};
  if(fault==3)onCopy=+[](){++ExternalAtomicCandidates.sceneCopies[2].serial;};
  if(fault==4)onCopy=+[](){onSurfaceRelease=+[](IDirect3DSurface9* p){
   if(p!=ExternalAtomicCandidates.sceneCopies[2].mirror)return;
   onSurfaceRelease=nullptr;++unknown.textureId;
  };};
  assert(StretchRectDest(&game,&aux,&crop,&unknown,&crop,0)==S_OK);
  assert(copies==n+((!fault||fault==4)?2u:1u)&&privateAlloc==alloc);
  assert(bool(ExternalAtomicReplayEpoch)==!fault);
  assert(entry.mirror==oldMirror&&entry.mirrorTexture==oldTexture);
  if(!fault){game.samples[0]=&secondTexture;bool dirty=false;unsigned draws=0;
   auto draw=[&](){++draws;assert(game.samples[0]==oldTexture);return S_OK;};
   assert(R7ExecuteSceneSamplerDraw(&game,0,draw,dirty)==S_OK&&!dirty&&draws==1);}
  onCopy=nullptr;onSurfaceRelease=nullptr;reset();++cases;
 }
 // Raw offscreen explicit writes preserve the bound same-eye MRT/Z
 // receipt and feed the actual native shadow and subsequent main consumer.
 for(unsigned mode=0;mode<3;++mode)for(bool mrt:{false,true})for(bool tail:{false,true})
 for(unsigned fault=0;fault<14;++fault){
  if(fault&&(!tail||(fault==13?mode!=1:mode!=2)||(fault==11?mrt:!mrt)))continue;
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  if(mode==2)assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  if(mode==1){auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;}
  privateCreate=true;unknown.textureParent=third.textureParent=fourth.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;fourthTexture.level=&fourth;
  secondTexture.usage=thirdTexture.usage=fourthTexture.usage=1;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=true;replay.opaqueStaged=true;
  unsigned physical=0,isolated=0,consumed=0;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   auto body=[&](){replay.Open(true);{ScopedNativeVehiclePhysical leaf(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);};
   body();if(tail){body();body();replay.glassStaged=true;}
   for(unsigned eye=0;eye<2;++eye){
    currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
    auto* live=eye?&right:&left;auto* source=eye?&unknown:&aux;
    auto* sample=eye?&secondTexture:&texture;
    for(auto& t:game.samples)t=nullptr;
    game.rt[0]=TrackedRenderTarget=&left;game.rt[2]=nullptr;game.depth=TrackedDepthStencil=nullptr;
    assert(StretchRectDest(&game,live,nullptr,source,nullptr,0)==S_OK&&ExternalAtomicReplayEpoch);
    game.rt[0]=TrackedRenderTarget=&third;game.rt[2]=mrt?&fourth:nullptr;
    game.depth=TrackedDepthStencil=mode?&auxZ:nullptr;game.samples[0]=sample;
    unsigned clears=0;
    auto clear=[&](){++clears;game.rt[0]->pixels=31;if(mrt)game.rt[2]->pixels=41;if(mode)game.depth->pixels=51;return S_OK;};
    {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,mode?7:1,true,0,1.f,0)==S_OK);}
    assert(clears==2&&ExternalAtomicReplayEpoch&&!replay.openRasterTicket);
    auto& primary=ExternalAtomicCandidates.sceneCopies[2+eye];
    auto& secondary=ExternalAtomicCandidates.sceneCopies[4+eye];
    assert(primary.colorValid&&primary.stock==&third&&(!mrt||secondary.stock==&fourth));
    assert(!mode||primary.depthSerial==R7AuxiliaryContentSerial);
    const bool bad=eye&&fault;
    if(bad&&fault==1)TrackedRenderTarget=&left;
    if(bad&&fault==2)game.rt[2]=&aux;
    if(bad&&fault==3)--primary.depthSerial;
    if(bad&&fault==4)++third.textureId;
    if(bad&&fault==5)primary.mirrorTexture->wrongDevice=true;
    if(bad&&fault==6)game.clip.right=799;
    if(bad&&fault==7){copyCallbackAt=copies+2;onCopy=+[](){game.clip.right=7;copyFail=copies;};}
    if(bad&&fault==9)++auxZ.depthTextureId;
    static IDirect3DSurface9* releasedZ=nullptr;releasedZ=primary.mirrorDepth;
    if(bad&&fault==12){copyCallbackAt=copies+2;onCopy=+[](){onSurfaceRelease=+[](IDirect3DSurface9* p){
     if(p==releasedZ){onSurfaceRelease=nullptr;game.rt[2]=&aux;}
    };};}
    if(bad&&fault==13)primary.mirrorDepth->desc.Usage=D3DUSAGE_RENDERTARGET;
    const auto n=copies;
    {
     InternalPassScope raw;
     // Re-copy the same detached source from its live eye while the
     // raw offscreen MRT/Z graph remains physically bound.
     assert(StretchRectDest(&game,live,nullptr,source,nullptr,0)==S_OK);
    }
    if(bad&&((fault<10&&fault!=8)||fault==12||fault==13)){
     assert(copies==n+((fault==6||fault==7||fault==12)?2u:1u)&&!ExternalAtomicReplayEpoch&&replay.failed);
     if(fault==7||fault==12)assert(FrameStereoIncomplete&&FrameRightDrawFailed);
     break;
    }
    assert(copies==n+2&&ExternalAtomicReplayEpoch&&!replay.openRasterTicket);
    assert(!mode||primary.depthSerial==R7AuxiliaryContentSerial);
    // A proven bound color can feed a distinct detached RTT, including
    // a fresh allocation, but never a fresh partial seed or bound write.
    auto* boundSource=mrt?&fourth:&third;
    auto* detached=mrt?source:&fourth;
    auto* detachedTexture=mrt?sample:&fourthTexture;
    auto& input=ExternalAtomicCandidates.sceneCopies[(mrt?0u:4u)+eye];
    const auto c0=copies;RECT region{0,0,100,100};
    const bool partial=mrt||(bad&&fault==11);
    {InternalPassScope raw;assert(StretchRectDest(&game,boundSource,partial?&region:nullptr,
        detached,partial?&region:nullptr,0)==S_OK);}
    if(bad&&fault==11){assert(copies==c0+1&&!ExternalAtomicReplayEpoch&&replay.failed);break;}
    assert(copies==c0+2&&ExternalAtomicReplayEpoch&&input.mirror->pixels==(mrt?41u:31u));
    assert(!mode||primary.depthSerial==R7AuxiliaryContentSerial);
    if(bad&&fault==8){fillCallbackAt=fills+2;onFill=+[](){game.clip.right=7;fillFail=true;};}
    const auto f=fills;
    {InternalPassScope raw;assert(ColorFillDest(&game,bad&&fault==10?&third:detached,&region,77)==S_OK);}
    if(bad){
     assert(fills==f+(fault==10?1u:2u)&&!ExternalAtomicReplayEpoch&&replay.failed);
     if(fault==8)assert(FrameStereoIncomplete&&FrameRightDrawFailed);
     break;
    }
    assert(fills==f+2&&ExternalAtomicReplayEpoch&&!replay.openRasterTicket&&input.mirror->pixels==77);
    assert(!mode||primary.depthSerial==R7AuxiliaryContentSerial);
    if(tail){
     const auto c=copies;
     {InternalPassScope raw;assert(StretchRectDest(&game,detached,nullptr,live,nullptr,0)==S_OK);
      assert(StretchRectDest(&game,boundSource,nullptr,live,nullptr,0)==S_OK);}
     assert(copies==c+4&&ExternalAtomicReplayEpoch&&!replay.openRasterTicket&&(!mode||primary.depthSerial==R7AuxiliaryContentSerial));
    }
    assert(game.rt[0]==&third&&game.rt[2]==(mrt?&fourth:nullptr)&&game.depth==(mode?&auxZ:nullptr));
    game.samples[0]=detachedTexture;
    {
     ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
     auto shadow=[&](){
      if(game.rt[0]==primary.mirror){
       ++isolated;assert(game.samples[0]==input.mirrorTexture&&input.mirror->pixels==77);
       assert(game.rt[2]==(mrt?secondary.mirror:nullptr)&&game.depth==(mode?primary.mirrorDepth:nullptr));
      }else{++physical;assert(game.rt[0]==&third&&game.samples[0]==detachedTexture);}
      ++game.rt[0]->pixels;if(mrt)++game.rt[2]->pixels;if(mode)++game.depth->pixels;return S_OK;
     };
     InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,shadow)==S_OK);
    }
    assert(ExternalAtomicReplayEpoch&&!replay.openRasterTicket);
    if(mode){assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);TrackedDepthStencil=nullptr;}
    if(mrt)assert(R7ExecuteAuxiliaryTargetBind(&game,2,[]{game.rt[2]=nullptr;return S_OK;},nullptr,true)==S_OK);
    assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
    TrackedRenderTarget=&left;TrackedDepthStencil=&ld;game.rt[0]=live;game.depth=eye?&rd:&ld;
    game.samples[0]=&thirdTexture;game.samples[1]=mode==2?&depthTexture:nullptr;
    game.samples[2]=mrt?&fourthTexture:nullptr;game.samples[20]=&thirdTexture;
    OutRunVR::QuestCockpitV2::passenger=!tail;
    currentCommand=tail?PhysicalDrawCommand{RenderScope::ScreenHud,ProducerToken::OutRunHudText}:PhysicalDrawCommand{};
    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
    auto consume=[&](){
     const bool privateEye=game.rt[0]==ExternalAtomicCandidates.eyes[eye].color;
     if(privateEye){
      ++consumed;assert(game.samples[0]==primary.mirrorTexture&&game.samples[20]==primary.mirrorTexture);
      assert(game.samples[1]==(mode==2?primary.mirrorDepthTexture:nullptr));
      assert(game.samples[2]==(mrt?secondary.mirrorTexture:nullptr));
      assert(primary.mirror->pixels==32&&(!mode||primary.mirrorDepth->pixels==52));
     }
     return S_OK;
    };
    {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,consume)==S_OK);}
    OutRunVR::QuestCockpitV2::passenger=false;
    assert(ExternalAtomicReplayEpoch&&!replay.openRasterTicket&&game.rt[0]==live&&game.depth==(eye?&rd:&ld));
   }
   if(!tail){body();body();}
  }
  assert(replay.Ready()==!fault);
  if(!fault)assert(physical==2&&isolated==2&&consumed==2&&replay.auxiliary[0]==(tail?9u:7u)&&replay.auxiliary[1]==replay.auxiliary[0]);
  currentCommand={};onCopy=onFill=nullptr;onSurfaceRelease=nullptr;reset();++cases;
 }
 // Raw explicit RTT producer -> fill -> same-eye consumer. The normal
 // tracked graph stays left while the raw physical owner selects either eye.
 for(unsigned partial=0;partial<2;++partial)for(unsigned fault=0;fault<8;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;unknown.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;secondTexture.level=&unknown;secondTexture.usage=1;
  left.pixels=11;cl.pixels=21;right.pixels=31;cr.pixels=41;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=true;replay.opaqueStaged=replay.glassStaged=true;
  replay.opened=replay.closed=3;replay.physicalEntries=1;replay.omitted[0]=replay.omitted[1]=1;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   currentCommand={RenderScope::ScreenHud,ProducerToken::OutRunHudText};
   game.depth=TrackedDepthStencil=&ld;
   for(unsigned eye=0;eye<2;++eye){
    auto* live=eye?&right:&left;auto* rt=eye?&unknown:&aux;
    auto* sample=eye?&secondTexture:&texture;
    InternalStereoPass=true;game.rt[0]=live;game.depth=eye?&rd:&ld;
    const bool bad=eye&&fault;
    if(bad&&fault==1)game.depth=&ld;
    if(bad&&fault==2)game.rt[1]=&fourth;
    if(bad&&fault==3)game.rt[0]=&left;
    const auto n=copies;
    assert(StretchRectDest(&game,live,nullptr,rt,nullptr,0)==S_OK);
    if(bad&&fault<=3){assert(copies==n+1&&!ExternalAtomicReplayEpoch&&replay.failed);break;}
    assert(copies==n+2&&ExternalAtomicReplayEpoch==PresentEpoch&&!replay.openRasterTicket);
    RECT region{0,0,100,100};
    if(bad&&fault==4)game.depth=&ld;
    if(bad&&fault==5){fillCallbackAt=fills+2;onFill=+[](){game.clip.right=7;fillFail=true;};}
    const auto f=fills;
    assert(ColorFillDest(&game,rt,partial?&region:nullptr,77)==S_OK);
    if(bad&&(fault==4||fault==5)){
     assert(fills==f+(fault==4?1u:2u)&&!ExternalAtomicReplayEpoch&&replay.failed);
     if(fault==5)assert(FrameStereoIncomplete&&FrameRightDrawFailed);
     break;
    }
    assert(fills==f+2&&ExternalAtomicReplayEpoch==PresentEpoch);
    game.samples[0]=sample;bool dirty=false;unsigned consumes=0;
    auto consume=[&](){++consumes;assert(game.samples[0]==&privateTextures[eye]);return S_OK;};
    assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==S_OK&&!dirty&&consumes==1);
    assert(game.samples[0]==sample);game.samples[0]=nullptr;
    if(bad&&fault==6)game.rt[0]=&left;
    if(bad&&fault==7){copyCallbackAt=copies+2;onCopy=+[](){game.clip.right=7;copyFail=copies;};}
    const auto c=copies;
    assert(StretchRectDest(&game,rt,nullptr,live,nullptr,0)==S_OK);
    if(bad){assert(copies==c+(fault==6?1u:2u)&&!ExternalAtomicReplayEpoch&&replay.failed);break;}
    assert(copies==c+2&&ExternalAtomicReplayEpoch==PresentEpoch&&!replay.openRasterTicket);
    assert(game.rt[0]==live&&game.depth==(eye?&rd:&ld));
   }
   if(!fault)assert(replay.Ready()&&replay.auxiliary[0]==3&&replay.auxiliary[1]==3&&cl.pixels==77&&cr.pixels==77);
  }
  currentCommand={};reset();++cases;
 }
 // Native scene-derived RTT fill -> exact eye copy and sampler consumer.
 for(unsigned partial=0;partial<2;++partial)for(unsigned fault=0;fault<17;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;unknown.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;secondTexture.level=&unknown;secondTexture.usage=1;
  left.pixels=11;left.edge=12;cl.pixels=21;cl.edge=22;
  right.pixels=31;right.edge=32;cr.pixels=41;cr.edge=42;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=true;replay.opaqueStaged=replay.glassStaged=true;
  replay.opened=replay.closed=3;replay.physicalEntries=1;replay.omitted[0]=replay.omitted[1]=1;
  {
   ScopedNativeVehicleStockReplay owner(replay);assert(replay.AuxiliaryTail());
   currentCommand={RenderScope::ScreenHud,ProducerToken::OutRunHudText};
   for(unsigned eye=0;eye<2;++eye){
    auto* live=eye?&right:&left;auto* rt=eye?&unknown:&aux;
    auto* sample=eye?&secondTexture:&texture;
    assert(StretchRectDest(&game,live,nullptr,rt,nullptr,0)==S_OK);
    assert(!replay.openRasterTicket&&ExternalAtomicReplayEpoch==PresentEpoch);
    RECT region{0,0,100,100};
    const bool bad=eye&&fault;
    if(bad&&fault==1)++rt->textureId;
    if(bad&&fault==2)privateTextures[eye].wrongDevice=true;
    if(bad&&fault==3)privateCopies[eye].desc.Width=799;
    if(bad&&fault==4)game.rt[2]=rt;
    if(bad&&fault==5)fillFail=true;
    if(bad&&fault==6){fillCallbackAt=fills+2;onFill=+[](){fillFail=true;};}
    if(bad&&fault==7){fillCallbackAt=fills+1;onFill=+[](){game.clip.right=7;};}
    if(bad&&fault==8){fillCallbackAt=fills+2;onFill=+[](){game.NativeWvp();};}
    if(bad&&fault==9){fillCallbackAt=fills+1;onFill=+[](){R7InvalidateSealedContent();};}
    if(bad&&fault==10)region.right=801;
    if(bad&&fault==11)region.right=101;
    if(bad&&fault==12){fillCallbackAt=fills+2;onFill=+[](){onSurfaceRelease=+[](IDirect3DSurface9* p){
     if(p==&privateCopies[1]){onSurfaceRelease=nullptr;game.rt[2]=&fourth;}
    };};}
    if(bad&&fault==13){fillCallbackAt=fills+1;onFill=+[](){fillFail=true;game.rt[2]=&fourth;};}
    if(bad&&fault==14){fillCallbackAt=fills+2;onFill=+[](){fillFail=true;game.clip.right=7;};}
    if(bad&&fault==15)ActiveOcclusionQueries=1;
    if(bad&&fault==16)ExternalAtomicCandidates.sceneCopies[1].colorValid=false;
    const auto before=fills;
    auto hr=ColorFillDest(&game,rt,partial||fault==10||fault==11?&region:nullptr,77);
    assert(hr==(bad&&(fault==5||fault==13)?E_FAIL:S_OK)&&!replay.openRasterTicket&&!ExternalAtomicCandidates.sceneTransferInFlight);
    assert(!R7SharedInputIdentity(rt).Valid());
    if(bad){
     assert(!ExternalAtomicReplayEpoch&&replay.failed);
     if(fault==13||fault==14)assert(FrameStereoIncomplete&&FrameRightDrawFailed);
     assert(fills==before+((fault==6||fault==8||fault==11||fault==12||fault==14)?2u:1u));
     break;
    }
    assert(fills==before+2&&ExternalAtomicReplayEpoch==PresentEpoch&&rt->pixels==77&&privateCopies[eye].pixels==77);
    assert(privateCopies[eye].edge==(eye?42u:22u));
    game.samples[0]=sample;game.samples[20]=sample;bool dirty=false;unsigned consumes=0;
    auto consume=[&](){++consumes;assert(game.samples[0]==&privateTextures[eye]&&game.samples[20]==&privateTextures[eye]);return S_OK;};
    assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==S_OK&&!dirty&&consumes==1);
    assert(game.samples[0]==sample&&game.samples[20]==sample);
    game.samples[0]=game.samples[20]=nullptr;
    assert(StretchRectDest(&game,rt,nullptr,live,nullptr,0)==S_OK);
    assert(ExternalAtomicReplayEpoch==PresentEpoch&&!replay.openRasterTicket);
   }
   if(!fault)assert(replay.Ready()&&replay.auxiliary[0]==3&&replay.auxiliary[1]==3&&cl.pixels==77&&cr.pixels==77);
  }
  currentCommand={};onSurfaceRelease=nullptr;onFill=nullptr;fillFail=false;reset();++cases;
 }
 // Shared HUD source joins the physical graph, even without substitution.
 for(unsigned fault=0;fault<3;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(ColorFillDest(&game,&aux,nullptr,72)==S_OK);
  game.samples[0]=&texture;game.samples[20]=&texture;
  if(fault==1)game.rt[2]=&aux;
  unsigned draws=0;bool dirty=false;
  auto draw=[&](){++draws;if(fault==2)game.rt[2]=&aux;return S_OK;};
  assert(R7ExecuteSceneSamplerDraw(&game,0,draw,dirty)==(fault?E_FAIL:S_OK)&&!dirty);
  assert(draws==unsigned(fault!=1)&&game.samples[0]==&texture&&game.samples[20]==&texture);
  game.rt[2]=nullptr;reset();++cases;
 }
 // Tagged standalone RT0 is a depth-only owner; it must not mint color.
 for(unsigned fault=0;fault<9;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  unknown.id=++R7AuxiliaryCreationId;
  game.rt[0]=TrackedRenderTarget=&unknown;game.depth=TrackedDepthStencil=&auxZ;
  game.samples[0]=&texture;game.colorMask=0;
  if(fault==1)unknown.id=0;
  if(fault==2)game.rt[2]=&third;
  if(fault==3)game.samples[0]=nullptr;
  if(fault==4)createFail=true;
  unsigned stock=0,mirrored=0;bool dirty=false;HRESULT hr=E_FAIL;
  auto clear=[&](){if(InternalStereoPass)++mirrored;else ++stock;game.depth->pixels=77;return S_OK;};
  const bool handled=R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,6,true);
  if(fault>=1&&fault<=4){assert(!handled&&!dirty&&!stock&&!mirrored);TrackedDepthStencil=&ld;reset();++cases;continue;}
  assert(handled&&!dirty&&hr==S_OK&&stock==1&&mirrored==1);
  auto& e=ExternalAtomicCandidates.sceneCopies[2];
  assert(e.stock==&unknown&&!e.stockTexture&&!e.mirrorTexture&&!e.colorValid&&e.mirrorDepth->pixels==77);
  if(fault==5)game.colorMask=15;
  if(fault==6)++unknown.id;
  if(fault==7)e.mirror->containerFail=true;
  auto draw=[&](){if(InternalStereoPass)++mirrored;else ++stock;++game.depth->pixels;return S_OK;};
  const bool raster=R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty);
  if(fault>=5&&fault<=7){assert(!raster&&!dirty&&stock==1&&mirrored==1);TrackedDepthStencil=&ld;reset();++cases;continue;}
  assert(raster&&!dirty&&stock==2&&mirrored==2&&e.mirrorDepth->pixels==78&&!e.colorValid);
  assert(!R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,1,true)&&!dirty&&!e.colorValid);
  assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
  TrackedDepthStencil=nullptr;
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
  TrackedRenderTarget=&left;game.samples[0]=&depthTexture;
  unsigned consumed=0;auto consume=[&](){++consumed;assert(game.samples[0]==e.mirrorDepthTexture);return S_OK;};
  assert(R7ExecuteSceneSamplerDraw(&game,0,consume,dirty)==S_OK&&!dirty&&consumed==1);
  assert(R7ExecuteSceneSamplerDraw(&game,1,consume,dirty)==E_FAIL&&!dirty&&consumed==1);
  if(fault==8)assert(StretchRectDest(&game,&unknown,nullptr,&left,nullptr,0)==S_OK&&!ExternalAtomicReplayEpoch);
  TrackedDepthStencil=&ld;reset();assert(!unknown.refs&&!auxZ.refs&&!depthTexture.refs);++cases;
 }
 // Partial first-graph seeds survive only exact physical no-op bindings.
 // Mode 0 has retained color but an unseeded replacement Z; mode 1 has
 // initialized Z but no color; mode 2 is a fully initialized depthless graph.
 for(bool rawBind:{false,true})for(unsigned mode=0;mode<3;++mode)
 for(unsigned slot:{0u,1u,2u,4u})for(unsigned fault=0;fault<10;++fault){
  if(fault==4&&(!rawBind||slot==0))continue;
  if((fault==5||fault==6)&&!rawBind)continue;
  if(fault==7&&mode!=0)continue;
  if(fault==8&&mode!=1)continue;
  if(fault==9&&(slot!=4||mode==2))continue;
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  if(mode!=2)assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  if(mode==0){createSecondStockDepth=true;
   assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);}
  third.textureParent=fourth.textureParent=true;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
   assert(SetRenderTargetDest(&game,2,&third)==S_OK);
   if(mode!=2)assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
   HRESULT hr=E_FAIL;
   unsigned clears=0,draws=0;
   auto seed=[&](){++clears;if(mode!=1){fourth.pixels=61;third.pixels=62;}if(mode!=2)auxZ.pixels=71;return S_OK;};
   assert(R7TryNormalFirstIndependentRaster(&game,seed,hr,false,mode==0?7u:mode==1?6u:1u,true,0,1.f,0)&&hr==S_OK);
   if(mode==0)assert(SetDepthStencilSurfaceDest(&game,&auxZ2)==S_OK);
   auto* z=mode==0?&auxZ2:mode==1?&auxZ:nullptr;
   auto prior=R7AuxiliaryFill;
   assert(prior.Current()&&prior.firstIndependentOrigin&&prior.samplerIndependent==(mode==2));
   assert(prior.firstIndependentColorRetained==(mode==0));
   assert(prior.depthFlags==(mode==1?6u:0u));
   auto bind=[&](){return slot==4?SetDepthStencilSurfaceDest(&game,z):
      SetRenderTargetDest(&game,slot,slot==0?&fourth:slot==2?&third:nullptr);};
   const auto binds=game.binds,depthBinds=game.depthBinds;
   if(fault==1){
    if(slot==0){game.vp.Width=400;game.clip.right=400;}
    else game.onAttachmentBind=+[](unsigned,IDirect3DSurface9*){game.onAttachmentBind=nullptr;game.vp.Width=400;};
   }
   if(fault==2)game.onAttachmentBind=+[](unsigned,IDirect3DSurface9*){game.onAttachmentBind=nullptr;game.mesh.vc[256]=99.f;};
   if(fault==3)game.onAttachmentBind=+[](unsigned,IDirect3DSurface9*){game.onAttachmentBind=nullptr;++fourth.textureId;};
   if(rawBind){InternalPassScope raw;assert(bind()==S_OK);}
   if(fault==4){assert(R7RawSceneDepthPending.device);game.vp.Width=400;game.clip.right=400;}
   if(fault==5){assert(R7RawSceneDepthPending.device);++replay.physicalEntries;}
   if(fault==6){assert(R7RawSceneDepthPending.device);game.mesh.vc[256]=99.f;}
   const bool normal=!rawBind||ExternalAtomicReplayEpoch;
   // Calibrate the last graph getter on the identical positive call.
   // Mutate geometry from its final Z Release, after the earlier
   // viewport/scissor witness and all shadow reference adoption.
   static unsigned finalRtGets[2][2]{},lateAt=0;
   static IDirect3DSurface9* lateZ=nullptr;
   static bool lateFired=false;
   game.rtGets=0;
   if(fault==9){
    lateAt=finalRtGets[unsigned(rawBind)][mode];lateZ=z;lateFired=false;assert(lateAt);
    onSurfaceRelease=+[](IDirect3DSurface9* p){
     if(p==lateZ&&game.rtGets==lateAt){
      onSurfaceRelease=nullptr;lateFired=true;game.vp.Width=400;game.clip.right=400;
     }
    };
   }
   if(normal)assert(bind()==S_OK);
   if(fault==0&&slot==4&&mode<2)finalRtGets[unsigned(rawBind)][mode]=game.rtGets;
   if(fault==9){assert(lateFired);onSurfaceRelease=nullptr;}
   assert((slot==4?game.depthBinds-depthBinds:game.binds-binds)==unsigned(rawBind)+unsigned(normal));
   if((fault&&fault<=6)||fault==9){assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());}
   else if(fault==7||fault==8){
    assert(R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent);
    // Neither retained color nor depth-only contents grants a general draw.
    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
    auto draw=[&](){++draws;return S_OK;};
    assert(R7TryNormalIndependentDepthDraw(&game,draw,hr)&&hr==S_OK&&draws==1);
    assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
   }
   else{
    assert(!R7RawSceneDepthPending.device&&R7AuxiliaryFill.Current()&&
      R7AuxiliaryFill.samplerIndependent==(mode==2)&&R7AuxiliaryFill.firstIndependentColorRetained==(mode==0)&&
      R7AuxiliaryFill.depth==prior.depth&&R7AuxiliaryFill.depthFlags==prior.depthFlags);
    if(mode==0){assert(fourth.pixels==61&&third.pixels==62&&!R7AuxiliaryFill.depth);
     auto zseed=[&](){++clears;auxZ2.pixels=72;return S_OK;};
     assert(R7TryNormalFirstIndependentRaster(&game,zseed,hr,false,6,true,0,1.f,0)&&hr==S_OK);}
    if(mode==1){assert(auxZ.pixels==71&&!R7AuxiliaryFill.samplerIndependent);
     auto colorseed=[&](){++clears;fourth.pixels=61;third.pixels=62;return S_OK;};
     assert(R7TryNormalFirstIndependentRaster(&game,colorseed,hr,false,1,true,0,1.f,0)&&hr==S_OK);}
    assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&R7AuxiliaryFill.depth==z);
    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::IndexedUP,{4,0,12,1,101,24}});
    auto draw=[&](){++draws;return S_OK;};
    assert(R7TryNormalIndependentDepthDraw(&game,draw,hr)&&hr==S_OK&&draws==1&&R7AuxiliaryFill.Current());
   }
  }
  game.onAttachmentBind=nullptr;currentCommand={};TrackedDepthStencil=&ld;reset();
  assert(!depthTexture.refs&&!depthTexture2.refs&&!auxZ.refs&&!auxZ2.refs);++cases;
 }
 // A real RT replacement/detach while only Z is initialized carries
 // the exact tagged or non-discard standalone Z, never a color receipt.
 for(bool standalone:{false,true})for(bool rawBind:{false,true})for(unsigned slot:{0u,1u,2u})for(unsigned fault=0;fault<10;++fault){
  if(fault==5&&!rawBind)continue;
  if(standalone&&fault>=7)continue;
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  if(standalone){auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;}
  else assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  for(auto* rt:{&unknown,&third,&fourth}){rt->textureParent=true;rt->textureId=++R7AuxiliaryCreationId;}
  secondTexture.level=&unknown;thirdTexture.level=&third;fourthTexture.level=&fourth;
  secondTexture.usage=thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
   assert(SetRenderTargetDest(&game,2,&third)==S_OK);
   assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
   HRESULT hr=E_FAIL;unsigned clears=0,draws=0;
   auto seed=[&](){++clears;auxZ.pixels=71;return S_OK;};
   assert(R7TryNormalFirstIndependentRaster(&game,seed,hr,false,6,true,0,1.f,0)&&hr==S_OK);
   assert(R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent&&R7AuxiliaryFill.depthFlags==6);
   auto* rt=slot==2?nullptr:&unknown;
   auto bind=[&](){return SetRenderTargetDest(&game,slot,rt);};
   if(fault==1)game.onAttachmentBind=+[](unsigned,IDirect3DSurface9*){
    game.onAttachmentBind=nullptr;if(depthTagged)depthTagged=false;else ++auxZ.depthTextureId;};
   if(fault==2){
    if(standalone)game.onAttachmentBind=+[](unsigned,IDirect3DSurface9*){game.onAttachmentBind=nullptr;auxZ.desc.Format=D3DFMT_D16;};
    else game.samples[20]=&depthTexture;
   }
   if(fault==3){if(slot!=2)unknown.desc.Width=799;else third.desc.Width=799;}
   if(fault==4){if(slot==0){game.vp.Width=400;game.clip.right=400;}
    else game.onAttachmentBind=+[](unsigned,IDirect3DSurface9*){game.onAttachmentBind=nullptr;game.vp.Width=400;};}
   if(rawBind){InternalPassScope raw;assert(bind()==S_OK);}
   if(fault==5){assert(R7RawSceneDepthPending.device);game.NativeWvp();}
   const bool normal=!rawBind||ExternalAtomicReplayEpoch;
   if(normal)assert(bind()==S_OK);
   if(fault&&fault<=5)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
   else{
    assert(!R7RawSceneDepthPending.device&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.rawFirstIndependent&&
      !R7AuxiliaryFill.samplerIndependent&&!R7AuxiliaryFill.firstIndependentColorRetained&&
      R7AuxiliaryFill.depth==&auxZ&&R7AuxiliaryFill.depthFlags==6&&auxZ.pixels==71);
    assert(!R7SharedInputIdentity(&fourth).Valid()&&!R7SharedInputIdentity(&third).Valid()&&
      !R7SharedInputIdentity(&unknown).Valid()&&!R7SharedInputIdentity(&auxZ).Valid());
    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::IndexedUP,{4,0,12,1,101,24}});
    auto draw=[&](){++draws;return S_OK;};
    if(fault==6){
     assert(R7TryNormalIndependentDepthDraw(&game,draw,hr)&&hr==S_OK&&draws==1&&!ExternalAtomicReplayEpoch);
    }else{
     auto color=[&](){++clears;return S_OK;};
     assert(R7TryNormalFirstIndependentRaster(&game,color,hr,false,1,true,0,1.f,0)&&hr==S_OK);
     assert(clears==2&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&
      R7AuxiliaryFill.depth==&auxZ&&auxZ.pixels==71);
     assert(R7TryNormalIndependentDepthDraw(&game,draw,hr)&&hr==S_OK&&draws==1&&R7AuxiliaryFill.Current());
     if(!standalone){
     assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
     if(fault>=7){
      const unsigned detachSlot=slot==2?0:2;
      auto* requested=detachSlot?nullptr:&left;
      const auto before=game.binds;
      if(fault==7)game.failBind=before+1;
      if(fault==8)game.skipBind=before+1;
      if(fault==9)game.onAttachmentBind=+[](unsigned,IDirect3DSurface9*){
       game.onAttachmentBind=nullptr;game.NativeWvp();};
      assert(SetRenderTargetDest(&game,detachSlot,requested)==(fault==7?E_FAIL:S_OK));
      assert(game.binds==before+1&&!ExternalAtomicReplayEpoch&&replay.failed);
      assert(!R7SharedInputIdentity(&fourth).Valid()&&!R7SharedInputIdentity(&third).Valid());
     }else{
     auto detachMrt=[&](){
      if(slot==1)assert(SetRenderTargetDest(&game,1,nullptr)==S_OK);
      if(slot!=2)assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
     };
     if(rawBind){InternalPassScope raw;detachMrt();}else detachMrt();
     assert(SetRenderTargetDest(&game,0,&left)==S_OK);
     auto* primary=slot==0?&unknown:&fourth;
     assert(R7SharedInputIdentity(primary).Valid()&&!R7SharedInputIdentity(&auxZ).Valid());
     if(slot!=2)assert(R7SharedInputIdentity(&third).Valid());
     game.samples[0]=slot==0?&secondTexture:&fourthTexture;
     if(slot==1){assert(R7SharedInputIdentity(&unknown).Valid());game.samples[20]=&secondTexture;}
     unsigned consumed=0;bool dirty=false;auto consume=[&](){++consumed;return S_OK;};
     for(unsigned eye=0;eye<2;++eye)assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==S_OK&&!dirty);
     assert(consumed==2);
     }}
    }
   }
  }
  game.onAttachmentBind=nullptr;currentCommand={};TrackedDepthStencil=&ld;reset();
  assert(!depthTexture.refs&&!auxZ.refs);++cases;
 }
 // Seeded first-graph no-op attachment binds preserve only exact prior content.
 for(bool rawBind:{false,true})for(unsigned route=0;route<3;++route)for(unsigned fault=0;fault<4;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  if(route!=0)assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  third.textureParent=fourth.textureParent=true;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
   assert(SetRenderTargetDest(&game,2,&third)==S_OK);
   if(route!=0)assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
   unsigned draws=0;
   auto seed=[&](){fourth.pixels=61;third.pixels=62;auxZ.pixels=71;return S_OK;};
   HRESULT hr=E_FAIL;
   assert(R7TryNormalFirstIndependentRaster(&game,seed,hr,false,route?7u:1u,true,0,1.f,0)&&hr==S_OK);
   assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent);
   auto* z=route?&auxZ:nullptr;
   auto bind=[&](){return route==2?SetDepthStencilSurfaceDest(&game,z):
      SetRenderTargetDest(&game,route==0?0u:2u,route==0?&fourth:&third);};
   if(fault==1)game.onAttachmentBind=+[](unsigned,IDirect3DSurface9*){
     game.onAttachmentBind=nullptr;++fourth.textureId;
   };
   if(fault==2)game.onAttachmentBind=+[](unsigned,IDirect3DSurface9*){
     game.onAttachmentBind=nullptr;game.NativeWvp();
   };
   if(fault==3)game.samples[20]=&thirdTexture;
   if(rawBind){InternalPassScope raw;assert(bind()==S_OK);}
   if(!rawBind||ExternalAtomicReplayEpoch)assert(bind()==S_OK);
   if(fault){assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());}
   else{
    assert(!R7RawSceneDepthPending.device&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&
      R7AuxiliaryFill.firstIndependentOrigin&&!R7AuxiliaryFill.rawFirstIndependent&&
      R7AuxiliaryFill.depth==z&&R7AuxiliaryFill.depthFlags==(route?6u:0u));
    assert(fourth.pixels==61&&third.pixels==62&&auxZ.pixels==71);
    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::PrimitiveUP,{4,1,24}});
    auto draw=[&](){++draws;return S_OK;};
    assert(R7TryNormalIndependentDepthDraw(&game,draw,hr)&&hr==S_OK&&draws==1&&R7AuxiliaryFill.Current());
   }
  }
  game.onAttachmentBind=nullptr;currentCommand={};TrackedDepthStencil=&ld;reset();
  assert(!depthTexture.refs&&!auxZ.refs);++cases;
 }
 // Complementary first-graph tagged/standalone Z detach and reattach
 // retains color only. The same allocation still needs a new depth seed.
 for(bool standalone:{false,true})for(bool rawBind:{false,true})for(unsigned fault=0;fault<17;++fault){
  if(fault==8&&!rawBind)continue;
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  if(standalone){depthTagged=true;auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;}
  else assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  third.textureParent=fourth.textureParent=true;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
   assert(SetRenderTargetDest(&game,2,&third)==S_OK);
   assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
   unsigned clears=0,draws=0;
   auto seed=[&](){++clears;fourth.pixels=61;third.pixels=62;auxZ.pixels=71;return S_OK;};
   HRESULT hr=E_FAIL;
   assert(R7TryNormalFirstIndependentRaster(&game,seed,hr,false,7,true,0,1.f,0)&&hr==S_OK);
   const auto binds=game.depthBinds;
   if(fault==5){if(standalone)depthTagged=false;else ++auxZ.depthTextureId;}
   if(fault==6)game.onAttachmentBind=+[](unsigned,IDirect3DSurface9*){
    game.onAttachmentBind=nullptr;if(depthTagged)depthTagged=false;else ++auxZ.depthTextureId;};
   if(fault==7)game.onAttachmentBind=+[](unsigned,IDirect3DSurface9*){
    game.onAttachmentBind=nullptr;game.vp.Width=400;};
   if(fault==9)game.failDepthBind=binds+1;
   if(rawBind){InternalPassScope raw;assert(SetDepthStencilSurfaceDest(&game,nullptr)==(fault==9?E_FAIL:S_OK));}
   if(fault==8){assert(R7RawSceneDepthPending.device);game.NativeWvp();}
   const bool normal=!rawBind||ExternalAtomicReplayEpoch;
   if(normal)assert(SetDepthStencilSurfaceDest(&game,nullptr)==(!rawBind&&fault==9?E_FAIL:S_OK));
   assert(game.depthBinds==binds+unsigned(normal)+unsigned(rawBind));
   if((fault>=5&&fault<=9)){
    assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current()&&!R7SharedInputIdentity(&fourth).Valid());
   }else{
   assert(!R7RawSceneDepthPending.device&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.firstIndependentOrigin&&
     R7AuxiliaryFill.samplerIndependent&&!R7AuxiliaryFill.independentDepth&&!R7AuxiliaryFill.depth&&!R7AuxiliaryFill.depthFlags);
   assert(!R7SharedInputIdentity(&auxZ).Valid());
   ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::PrimitiveUP,{4,1,24}});
   auto draw=[&](){++draws;return S_OK;};
   assert(R7TryNormalIndependentDepthDraw(&game,draw,hr)&&hr==S_OK&&draws==1&&R7AuxiliaryFill.Current());
   if(fault==10||fault>=12){
    if(rawBind){InternalPassScope raw;assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);}
    else assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
    // The outer tracked RT reference replacement is itself a COM boundary.
    // The detached RT0 receipt must not be visible from its callback.
    if(fault==12)onShadowReplace=+[](){assert(!R7SharedInputIdentity(&fourth).Valid());game.NativeWvp();};
    if(fault==13)onShadowReplace=+[](){assert(!R7SharedInputIdentity(&fourth).Valid());++fourth.textureId;};
    if(fault==14)onShadowReplace=+[](){assert(!R7SharedInputIdentity(&fourth).Valid());game.vp.Width=400;};
    if(fault==15)onShadowReplace=+[](){assert(!R7SharedInputIdentity(&fourth).Valid());++OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay->physicalEntries;};
    if(fault==16)onShadowReplace=+[](){assert(!R7SharedInputIdentity(&fourth).Valid());};
    assert(SetRenderTargetDest(&game,0,&left)==S_OK);
    if(fault>=12&&fault<=15){
     assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7SharedInputIdentity(&fourth).Valid()&&!R7SharedInputIdentity(&third).Valid());
    }else{
     assert(R7SharedInputIdentity(&fourth).Valid()&&R7SharedInputIdentity(&third).Valid()&&!R7SharedInputIdentity(&auxZ).Valid());
     game.samples[0]=&fourthTexture;game.samples[20]=&thirdTexture;
     unsigned consumed=0;bool dirty=false;auto consume=[&](){++consumed;return S_OK;};
     for(unsigned eye=0;eye<2;++eye)assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==S_OK&&!dirty);
     assert(consumed==2);
    }
   }else{
   if(fault==1){if(standalone)auxZ.desc.Width=799;else game.samples[20]=&depthTexture;}
   if(fault==2)game.onAttachmentBind=+[](unsigned slot,IDirect3DSurface9* z){
     if(slot==4&&z==&auxZ){game.onAttachmentBind=nullptr;if(depthTagged)depthTagged=false;else ++auxZ.depthTextureId;}
   };
   if(rawBind){InternalPassScope raw;assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);}
   if(!rawBind||ExternalAtomicReplayEpoch)assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
   if(fault==1||fault==2)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
   else{
    assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.firstIndependentColorRetained&&
      R7AuxiliaryFill.rawFirstIndependent&&!R7AuxiliaryFill.samplerIndependent&&
      R7AuxiliaryFill.independentDepth==&auxZ&&!R7AuxiliaryFill.depth&&!R7AuxiliaryFill.depthFlags);
    assert(fourth.pixels==61&&third.pixels==62&&auxZ.pixels==71);
    if(fault==3){
     assert(R7TryNormalIndependentDepthDraw(&game,draw,hr)&&hr==S_OK&&draws==2);
     assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
    }else{
     auto seedZ=[&](){++clears;auxZ.pixels=72;return S_OK;};
     assert(R7TryNormalFirstIndependentRaster(&game,seedZ,hr,false,fault==4?2u:6u,true,0,1.f,0)&&hr==S_OK);
     if(fault==4)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
     else{
      assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&R7AuxiliaryFill.depth==&auxZ);
      assert(fourth.pixels==61&&third.pixels==62&&auxZ.pixels==72&&clears==2);
      assert(R7TryNormalIndependentDepthDraw(&game,draw,hr)&&hr==S_OK&&draws==2&&R7AuxiliaryFill.Current());
      if(fault==11){
       assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
       assert(SetRenderTargetDest(&game,2,nullptr)==S_OK&&SetRenderTargetDest(&game,0,&left)==S_OK);
       assert(R7SharedInputIdentity(&fourth).Valid()&&R7SharedInputIdentity(&third).Valid());
       assert(!R7SharedInputIdentity(&auxZ).Valid());
      }
     }
    }
   }
   }}
  }
  game.onAttachmentBind=nullptr;currentCommand={};TrackedDepthStencil=&ld;reset();
  assert(!depthTexture.refs&&!auxZ.refs);++cases;
 }
 // Same-entry distinct tagged Z replacement retains only initialized colors.
 // Both normal and raw+normal paths use the actual binding hooks.
 for(bool rawReplace:{false,true})for(unsigned fault=0;fault<19;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  createSecondStockDepth=true;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  assert(auxZ.depthTextureId&&auxZ2.depthTextureId&&auxZ.depthTextureId!=auxZ2.depthTextureId);
  third.textureParent=fourth.textureParent=true;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
   assert(SetRenderTargetDest(&game,2,&third)==S_OK);
   assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
   unsigned clears=0,draws=0;
   auto seed=[&](){++clears;fourth.pixels=61;third.pixels=62;auxZ.pixels=71;return S_OK;};
   HRESULT hr=E_FAIL;
   assert(R7TryNormalFirstIndependentRaster(&game,seed,hr,false,7,true,0,1.f,0)&&hr==S_OK);
   assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent);
   if(fault==1)auxZ2.depthTextureId=auxZ.depthTextureId;
   if(fault==2)depthTexture2.wrongDevice=true;
   if(fault==3)game.samples[20]=&depthTexture2;
   if(fault==4)game.onAttachmentBind=+[](unsigned slot,IDirect3DSurface9* z){
    if(slot==4&&z==&auxZ2){game.onAttachmentBind=nullptr;
     onTypedDepthRelease=+[](IDirect3DTexture9* p){if(p==&depthTexture2){onTypedDepthRelease=nullptr;++auxZ2.depthTextureId;}};
    }
   };
   if(fault==5)onShadowReplace=+[](){
    onTypedDepthRelease=+[](IDirect3DTexture9* p){if(p==&depthTexture2){onTypedDepthRelease=nullptr;depthTexture2.level=&auxZ;}};
   };
   const auto binds=game.depthBinds;
   if(rawReplace){InternalPassScope raw;assert(SetDepthStencilSurfaceDest(&game,&auxZ2)==S_OK);}
   const bool normalBind=!rawReplace||ExternalAtomicReplayEpoch;
   if(normalBind)assert(SetDepthStencilSurfaceDest(&game,&auxZ2)==S_OK);
   assert(game.depthBinds==binds+unsigned(rawReplace)+unsigned(normalBind));
   if(fault>=1&&fault<=5){assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());}
   else{
    assert(!R7RawSceneDepthPending.device&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.rawFirstIndependent&&
      R7AuxiliaryFill.firstIndependentColorRetained&&!R7AuxiliaryFill.samplerIndependent&&
      R7AuxiliaryFill.independentDepth==&auxZ2&&!R7AuxiliaryFill.depth&&!R7AuxiliaryFill.depthFlags);
    assert(fourth.pixels==61&&third.pixels==62&&auxZ.pixels==71);
    if(fault==6){
     ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
     auto draw=[&](){++draws;return S_OK;};
     assert(R7TryNormalIndependentDepthDraw(&game,draw,hr)&&hr==S_OK&&draws==1);
     assert(!ExternalAtomicReplayEpoch&&replay.failed);
    }else{
     if(fault==7)onTypedDepthRelease=+[](IDirect3DTexture9* p){if(p==&depthTexture2){onTypedDepthRelease=nullptr;++auxZ2.depthTextureId;}};
     auto seedZ=[&](){++clears;auxZ2.pixels=72;
      if(fault==8)onTypedDepthRelease=+[](IDirect3DTexture9* p){if(p==&depthTexture2){onTypedDepthRelease=nullptr;depthTexture2.level=&auxZ;}};
      return S_OK;};
     assert(R7TryNormalFirstIndependentRaster(&game,seedZ,hr,false,fault==9?2u:6u,true,0,1.f,0)&&hr==S_OK);
     assert(clears==2&&fourth.pixels==61&&third.pixels==62&&auxZ.pixels==71);
     if(fault>=7&&fault<=9)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
     else{
      assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&!R7AuxiliaryFill.rawFirstIndependent&&
       !R7AuxiliaryFill.firstIndependentColorRetained&&R7AuxiliaryFill.depth==&auxZ2&&auxZ2.pixels==72);
      ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::PrimitiveUP,{4,1,24}});
      auto draw=[&](){++draws;
       if(fault==10)++auxZ2.depthTextureId;
       if(fault==12)fourth.desc.Width=799;
       if(fault==13)fourthTexture.wrongDevice=true;
       if(fault==14)thirdTexture.level=&fourth;
       return S_OK;};
      assert(R7TryNormalIndependentDepthDraw(&game,draw,hr)&&hr==S_OK&&draws==1);
      if(fault==10||(fault>=12&&fault<=14))assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
      else{
       assert(R7AuxiliaryFill.Current()&&replay.sharedAuxiliary==3);
       if(fault==11){
        // A color replacement invalidates retained initialization.
        assert(SetRenderTargetDest(&game,2,&aux)==S_OK);
        assert(!R7AuxiliaryFill.firstIndependentOrigin&&!R7AuxiliaryFill.samplerIndependent);
       }else{
        assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
        {InternalPassScope raw;assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);}
        if(fault==15)fourth.desc.Width=799;
        if(fault==16)fourthTexture.wrongDevice=true;
        assert(SetRenderTargetDest(&game,0,&left)==S_OK);
        if(fault==15||fault==16){assert(!ExternalAtomicReplayEpoch&&!R7SharedInputIdentity(&fourth).Valid());}
        else{
        assert(R7SharedInputIdentity(&fourth).Valid()&&R7SharedInputIdentity(&third).Valid()&&!R7SharedInputIdentity(&auxZ2).Valid());
        game.samples[0]=&fourthTexture;game.samples[20]=&thirdTexture;
        bool dirty=false;unsigned consumed=0;auto consume=[&](){++consumed;return S_OK;};
        if(fault==17)fourth.desc.Width=799;
        if(fault==18)fourthTexture.wrongDevice=true;
        for(unsigned eye=0;eye<2;++eye)assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==(fault>=17?E_FAIL:S_OK)&&!dirty);
        assert(consumed==(fault>=17?0u:2u));
        }
       }
      }
     }
    }
   }
  }
  onTypedDepthRelease=nullptr;currentCommand={};TrackedDepthStencil=&ld;reset();
  assert(!depthTexture.refs&&!depthTexture2.refs&&!auxZ.refs&&!auxZ2.refs);++cases;
 }
 // A first graph can be created and drawn without any raw shadow handoff.
 // All native shapes must use the same physical owner; initialized color
 // and retained Z stay bound until exact detach.
 for(unsigned route=0;route<3;++route)for(unsigned fault=0;fault<16;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  if(route==1)assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  if(route==2){auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D16;depthTagged=true;}
  third.textureParent=fourth.textureParent=true;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   auto* z=route?&auxZ:nullptr;
   const auto binds=game.binds;
   if(fault==1)game.skipBind=binds+1;
   if(fault==2)onShadowReplace=+[](){++fourth.textureId;};
   if(route==1&&fault!=1&&fault!=2)assert(SetDepthStencilSurfaceDest(&game,z)==S_OK);
   assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
   assert(game.binds==binds+1);
   if(fault==1||fault==2)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
   else{
    assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.rawFirstIndependent&&R7AuxiliaryFill.firstIndependentOrigin&&!R7RawSceneDepthPending.device);
    assert(SetRenderTargetDest(&game,2,&third)==S_OK);
    if(route==2)assert(SetDepthStencilSurfaceDest(&game,z)==S_OK);
    assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.independentDepth==z&&!R7AuxiliaryFill.samplerIndependent);
    unsigned clears=0,draws=0;
    auto clear=[&](){++clears;return S_OK;};
    HRESULT hr=E_FAIL;const DWORD flags=route==1?7u:route==2?3u:1u;
    assert(R7TryNormalFirstIndependentRaster(&game,clear,hr,false,flags,true,0,1.f,0)&&hr==S_OK);
    assert(hr==S_OK&&clears==1&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&R7AuxiliaryFill.firstIndependentOrigin);
    if(fault==3)game.samples[20]=&fourthTexture;
    if(fault==4){if(route==1)++auxZ.depthTextureId;else if(route==2)depthTagged=false;else ++fourth.textureId;}
    if(fault==5)++third.textureId;
    const NativeAuxiliaryRasterShape shapes[]{
     {NativeAuxiliaryRasterKind::Primitive,{4,0,1}},
     {NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}},
     {NativeAuxiliaryRasterKind::PrimitiveUP,{4,1,24}},
     {NativeAuxiliaryRasterKind::IndexedUP,{4,0,12,1,101,24}}};
    if(fault==10){game.vp.Width=400;game.clip.right=400;}
    auto draw=[&](){++draws;if(fault==6)++third.textureId;return fault==7?E_FAIL:S_OK;};
    {
     ScopedNativeAuxiliaryRasterShape shape(fault==8?NativeAuxiliaryRasterShape{}:shapes[fault%4]);
     if(fault==9)game.samples[0]=route==1?&depthTexture:&thirdTexture;
     hr=E_FAIL;assert(R7TryNormalIndependentDepthDraw(&game,draw,hr)&&hr==(fault==7?E_FAIL:S_OK));
    }
    assert(draws==1);
    if(fault>=3&&fault<=9)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
    else{
     assert(ExternalAtomicReplayEpoch&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.firstIndependentOrigin&&replay.sharedAuxiliary==2);
     assert(!R7SharedInputIdentity(&fourth).Valid()&&!R7SharedInputIdentity(&third).Valid());
     if(fault==12){
      // A non-overlapping full clear retains the other initialized plane.
      if(z){
       game.rt[0]->pixels=61;game.rt[2]->pixels=62;
       auto reclearZ=[&](){++clears;z->pixels=71;return S_OK;};
       assert(R7TryNormalFirstIndependentRaster(&game,reclearZ,hr,false,route==1?6u:2u,true,0,1.f,0)&&hr==S_OK);
       assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&game.rt[0]->pixels==61&&game.rt[2]->pixels==62);
      }
      auto reclearColor=[&](){++clears;game.rt[0]->pixels=81;game.rt[2]->pixels=82;return S_OK;};
      assert(R7TryNormalFirstIndependentRaster(&game,reclearColor,hr,false,1,true,0,1.f,0)&&hr==S_OK);
      assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&R7AuxiliaryFill.depth==z&&
       (!z||(z->pixels==71&&R7AuxiliaryFill.depthFlags==(route==1?6u:2u))));
      assert(clears==(z?3u:2u)&&replay.sharedAuxiliary==(z?4u:3u));
     }
     if(fault>=13){
      const DWORD badFlags=fault==13?1u:fault==14?0u:8u;
      // Even an inherited Draw shape cannot turn a zero-flag Clear into Draw.
      ScopedNativeAuxiliaryRasterShape inherited(shapes[0]);
      assert(R7TryNormalFirstIndependentRaster(&game,clear,hr,false,badFlags,fault!=13,0,1.f,0)&&hr==S_OK);
      assert(clears==2&&!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current()&&replay.failed&&replay.sharedAuxiliary==2);
     }else if(fault==11){
      assert(SetRenderTargetDest(&game,2,&aux)==S_OK);
      assert(!R7AuxiliaryFill.firstIndependentOrigin); // changed graph has no first-graph normal authority
     }else{
      // The fixture's SetRT hook resets geometry for every MRT slot.
      // Restore the full stock viewport/scissor explicitly before detach.
      if(fault==10){game.vp={};game.clip={};}
      if(z)assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
      {InternalPassScope raw;assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);}
      assert(SetRenderTargetDest(&game,0,&left)==S_OK);
      assert(R7SharedInputIdentity(&fourth).Valid()&&R7SharedInputIdentity(&third).Valid()&&!R7SharedInputIdentity(&auxZ).Valid());
      game.samples[0]=&fourthTexture;game.samples[20]=&thirdTexture;
      bool dirty=false;unsigned consumed=0;auto consume=[&](){++consumed;return S_OK;};
      for(unsigned eye=0;eye<2;++eye)assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==S_OK&&!dirty);
      assert(consumed==2);
     }
    }
   }
  }
  currentCommand={};TrackedDepthStencil=&ld;reset();++cases;
 }
 // First binding-only graph: direct normal transitions and a depth-only
 // producer before any color receipt. Raw native Draw must see zero masks.
 for(bool normalDraw:{false,true})for(unsigned fault=0;fault<22;++fault){
  if(normalDraw&&fault<9)continue;
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  for(auto* rt:{&unknown,&third,&fourth}){rt->textureParent=true;rt->textureId=++R7AuxiliaryCreationId;}
  secondTexture.level=&unknown;thirdTexture.level=&third;fourthTexture.level=&fourth;
  secondTexture.usage=thirdTexture.usage=fourthTexture.usage=1;
  auxZ.desc.Usage=auxZ2.desc.Usage=D3DUSAGE_DEPTHSTENCIL;
  auxZ.desc.Format=D3DFMT_D24S8;auxZ2.desc.Format=fault==18?D3DFMT_D16:D3DFMT_D24S8;depthTagged=true;
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   {InternalPassScope raw;assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
    assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);assert(SetRenderTargetDest(&game,2,&third)==S_OK);}
   assert(SetRenderTargetDest(&game,2,&third)==S_OK);
   assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
   assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
   auto pending=[&](){return R7AuxiliaryFill.Current()&&R7AuxiliaryFill.rawFirstIndependent&&
    !R7AuxiliaryFill.samplerIndependent&&!R7RawSceneDepthPending.device;};
   assert(pending());
   const auto binds=game.binds,depthBinds=game.depthBinds;
   if(fault==1)onShadowReplace=+[](){++unknown.textureId;};
   if(fault==2)game.failBind=binds+1;
   if(fault==3)game.skipBind=binds+1;
   if(fault==4)onSurfaceRelease=+[](IDirect3DSurface9* rt){
    if(rt==&fourth&&!rt->refs&&game.rt[0]==&unknown){onSurfaceRelease=nullptr;++unknown.textureId;}};
   if(fault==5)++replay.physicalEntries;
   assert(SetRenderTargetDest(&game,0,&unknown)==(fault==2?E_FAIL:S_OK));
   onSurfaceRelease=nullptr;assert(game.binds==binds+1);
   if(fault>=1&&fault<=5){assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());}
   else{
    assert(pending()&&TrackedRenderTarget==&unknown&&game.rt[0]==&unknown&&!fourth.refs);
    assert(SetRenderTargetDest(&game,0,&unknown)==S_OK&&pending());
    assert(SetRenderTargetDest(&game,2,nullptr)==S_OK&&pending());
    assert(SetRenderTargetDest(&game,2,&fourth)==S_OK&&pending());
    if(fault==6)auxZ2.desc.Width=799;
    if(fault==7)onShadowReplace=+[](){depthTagged=false;};
    if(fault==8)game.failDepthBind=game.depthBinds+1;
    assert(SetDepthStencilSurfaceDest(&game,&auxZ2)==(fault==8?E_FAIL:S_OK));
    assert(game.depthBinds==depthBinds+1);
    if(fault>=6&&fault<=8)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
    else{
     assert(pending()&&R7AuxiliaryFill.independentDepth==&auxZ2&&!auxZ.refs);
     assert(SetDepthStencilSurfaceDest(&game,&auxZ2)==S_OK&&pending());
     assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK&&pending());
     assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK&&pending());
     assert(SetDepthStencilSurfaceDest(&game,&auxZ2)==S_OK&&pending());
     assert(!R7SharedInputIdentity(&unknown).Valid()&&!R7SharedInputIdentity(&fourth).Valid());
     unsigned clears=0,draws=0;
     auto clear=[&](){++clears;return S_OK;};
     if(fault==9||fault>=10){
      DWORD zFlags=fault==9?2u:fault==18?2u:6u;
      if(fault==19)game.vp.Width=799;
      if(fault==20)game.samples[20]=&fourthTexture;
      HRESULT hr=E_FAIL;
      if(fault==21){
       if(!R7TryRawIndependentRaster(&game,clear,zFlags,true,0,1.f,0,hr,false)){
        R7RetirePendingRawIndependentGraph(&game,true);hr=clear();}
      }else{InternalPassScope raw;hr=R7ExecuteRawCandidateVb(&game,clear,false,false,zFlags,true);}
      assert(hr==S_OK&&clears==1);
      if(fault==9||fault==19||fault==20)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
      else{
       assert(pending()&&R7AuxiliaryFill.depth==&auxZ2&&R7AuxiliaryFill.depthFlags==zFlags&&replay.sharedAuxiliary==1);
       game.colorMask=fault==10?15:0;game.mesh.raster[D3DRS_COLORWRITEENABLE2]=fault==11?15:0;
       if(fault==12)game.colorMaskFail=true;
       if(fault==13)++replay.physicalEntries;
       if(fault==14)assert(SetDepthStencilSurfaceDest(&game,&auxZ2)==S_OK&&pending()&&R7AuxiliaryFill.depthFlags==zFlags);
       ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
       auto draw=[&](){++draws;if(fault==15)game.mesh.raster[D3DRS_COLORWRITEENABLE2]=15;
        if(fault==16)depthTagged=false;
        return S_OK;};
        if(normalDraw){HRESULT result=E_FAIL;assert(R7TryNormalIndependentDepthDraw(&game,draw,result)&&result==S_OK);}
       else{InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
       assert(draws==1);
       if(fault>=10&&fault<=16&&fault!=14)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
       else{
        assert(pending()&&R7AuxiliaryFill.depth==&auxZ2&&replay.sharedAuxiliary==2);
        assert(!R7SharedInputIdentity(&unknown).Valid()&&!R7SharedInputIdentity(&fourth).Valid());
        game.colorMask=15;game.mesh.raster[D3DRS_COLORWRITEENABLE2]=15;
        {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,1,true)==S_OK);}
        assert(clears==2&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&
         R7AuxiliaryFill.depth==&auxZ2&&R7AuxiliaryFill.depthFlags==zFlags&&replay.sharedAuxiliary==3);
        assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
        assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
        assert(SetRenderTargetDest(&game,0,&left)==S_OK);
        assert(R7SharedInputIdentity(&unknown).Valid()&&R7SharedInputIdentity(&fourth).Valid()&&
         !R7SharedInputIdentity(&auxZ2).Valid());
        game.samples[0]=&secondTexture;game.samples[20]=&fourthTexture;
        unsigned consumers=0;bool dirty=false;auto consume=[&](){++consumers;return S_OK;};
        for(unsigned eye=0;eye<2;++eye)assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==S_OK&&!dirty);
        assert(consumers==2);
       }
      }
     }else{
      {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,7,true)==S_OK);}
      assert(clears==1&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent);
     }
    }
   }
  }
  currentCommand={};TrackedDepthStencil=&ld;reset();++cases;
 }
 // First binding-only graph: repeated raw attachment changes, cancellation,
 // exact normal re-adoption and final-reference callbacks on displaced surfaces.
 for(unsigned fault=0;fault<16;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  for(auto* rt:{&unknown,&third,&fourth}){rt->textureParent=true;rt->textureId=++R7AuxiliaryCreationId;}
  secondTexture.level=&unknown;thirdTexture.level=&third;fourthTexture.level=&fourth;
  secondTexture.usage=thirdTexture.usage=fourthTexture.usage=1;
  auxZ.desc.Usage=auxZ2.desc.Usage=D3DUSAGE_DEPTHSTENCIL;
  auxZ.desc.Format=D3DFMT_D24S8;auxZ2.desc.Format=fault==10?D3DFMT_D16:fault==11?D3DFMT_D24X8:D3DFMT_D24S8;
  depthTagged=true;
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   auto* expectedZ=&auxZ;auto* expectedRt=&unknown;bool mrt=true;
   {
    InternalPassScope raw;
    if(fault!=1)assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
    assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
    game.onAttachmentBind=+[](unsigned slot,IDirect3DSurface9* rt){if(slot==0&&rt==&unknown)assert(fourth.refs>0);};
    if(fault==7)onSurfaceRelease=+[](IDirect3DSurface9* rt){
     if(rt==&fourth&&!rt->refs&&game.rt[0]==&unknown){onSurfaceRelease=nullptr;++unknown.textureId;}
    };
    assert(SetRenderTargetDest(&game,0,&unknown)==S_OK);
    game.onAttachmentBind=nullptr;onSurfaceRelease=nullptr;
    assert(!fourth.refs);
    if(fault==1)assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
    if(fault!=7){
     assert(R7RawSceneDepthPending.firstIndependent&&ExternalAtomicReplayEpoch);
     assert(SetRenderTargetDest(&game,2,&third)==S_OK);
     if(fault==14){game.onAttachmentBind=+[](unsigned slot,IDirect3DSurface9* rt){if(slot==2&&!rt)assert(third.refs>0);};
      assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);game.onAttachmentBind=nullptr;assert(!third.refs);
      assert(SetRenderTargetDest(&game,2,&fourth)==S_OK);}
     if(fault==2||fault==8||fault==9||fault==10||fault==11||fault==13){
      expectedZ=&auxZ2;
      if(fault==9)auxZ2.desc.Width=799;
      if(fault==13)depthTagged=false;
      if(fault==8)onSurfaceRelease=+[](IDirect3DSurface9* z){if(z==&auxZ&&!z->refs&&game.depth==&auxZ2){
       onSurfaceRelease=nullptr;depthTagged=false;}};
      if(fault!=9&&fault!=13)game.onAttachmentBind=+[](unsigned slot,IDirect3DSurface9* z){if(slot==4&&z==&auxZ2)assert(auxZ.refs>0);};
      assert(SetDepthStencilSurfaceDest(&game,&auxZ2)==S_OK);
      game.onAttachmentBind=nullptr;onSurfaceRelease=nullptr;assert(!auxZ.refs);
     }
     if(fault==3||fault==4){
      expectedZ=nullptr;assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
      if(fault==4){assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
       assert(SetRenderTargetDest(&game,0,&aux)==S_OK);expectedRt=&aux;mrt=false;}
     }
    }
   }
   const bool reject=fault==7||fault==8||fault==9||fault==13;
   if(reject){assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7RawSceneDepthPending.device);}
   else{
    assert(R7RawSceneDepthPending.firstIndependent&&ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
    assert(SetRenderTargetDest(&game,2,mrt?(fault==14?&fourth:&third):nullptr)==S_OK);
    if(R7RawSceneDepthPending.device)assert(SetRenderTargetDest(&game,0,expectedRt)==S_OK);
    if(R7RawSceneDepthPending.device)assert(SetDepthStencilSurfaceDest(&game,expectedZ)==S_OK);
    assert(!R7RawSceneDepthPending.device&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.rawFirstIndependent);
    if(fault==5||fault==6||fault==15){
     expectedZ=fault==5?&auxZ2:nullptr;
     {
      InternalPassScope raw;
      if(fault==15){assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);expectedRt=&fourth;expectedZ=&auxZ;}
      else assert(SetDepthStencilSurfaceDest(&game,expectedZ)==S_OK);
     }
     assert(R7RawSceneDepthPending.firstIndependent&&ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current());
     if(fault==15)assert(SetRenderTargetDest(&game,0,expectedRt)==S_OK);
     else assert(SetDepthStencilSurfaceDest(&game,expectedZ)==S_OK);
    }
    assert(!R7RawSceneDepthPending.device&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.rawFirstIndependent&&
     !R7AuxiliaryFill.samplerIndependent&&R7AuxiliaryFill.independentDepth==expectedZ);
    unsigned clears=0,draws=0;
    auto clear=[&](){++clears;return S_OK;};
    const DWORD flags=fault==12?1:expectedZ?(fault==10||fault==11?3:7):1;
    {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,flags,true)==S_OK);}
    assert(clears==1);
    if(fault==12)assert(!ExternalAtomicReplayEpoch&&replay.failed);
    else{
     assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&!R7AuxiliaryFill.rawFirstIndependent&&
      R7AuxiliaryFill.depth==expectedZ&&!R7AuxiliaryFill.independentDepthTextureId&&replay.sharedAuxiliary==1);
     ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
     auto draw=[&](){++draws;return S_OK;};
     {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
     assert(draws==1&&replay.sharedAuxiliary==2&&ExternalAtomicReplayEpoch);
     if(expectedZ)assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
     if(mrt){InternalPassScope raw;assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);}
     assert(SetRenderTargetDest(&game,0,&left)==S_OK);
     assert(R7SharedInputIdentity(expectedRt).Valid()&&!R7SharedInputIdentity(&auxZ).Valid()&&!R7SharedInputIdentity(&auxZ2).Valid());
     game.samples[0]=expectedRt==&aux?&texture:expectedRt==&fourth?&fourthTexture:&secondTexture;
     unsigned consumers=0;bool dirty=false;auto consume=[&](){++consumers;return S_OK;};
     for(unsigned eye=0;eye<2;++eye)assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==S_OK&&!dirty);
     assert(consumers==2);
    }
   }
  }
  currentCommand={};TrackedDepthStencil=&ld;reset();++cases;
 }
 // First independent standalone retained Z graph before any eye-specific color receipt.
 // Every actual shadow must reconcile before a shared full Clear.
 for(unsigned order=0;order<2;++order)for(unsigned fault=0;fault<16;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;
  third.textureParent=fourth.textureParent=true;
  third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   if(fault==1)fourth.textureId=0;
   if(fault==2)game.samples[20]=&fourthTexture;
   if(fault==3)depthTagged=false;
   if(fault==4)AuxRenderTargetActive[1]=true;
   {
    InternalPassScope raw;
    if(order)assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
    assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
    if(!order)assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
    assert(SetRenderTargetDest(&game,2,&third)==S_OK);
   }
   if(fault>=1&&fault<=4){
    assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7RawSceneDepthPending.device);
   }else{
    assert(R7RawSceneDepthPending.firstIndependent&&R7RawSceneDepthPending.freshStandaloneDepth&&!R7RawSceneDepthPending.freshDepthId&&ExternalAtomicReplayEpoch);
    assert(!R7AuxiliaryFill.Current()&&!R7SharedInputIdentity(&fourth).Valid()&&!replay.sharedAuxiliary);
    unsigned clears=0,draws=0;auto clear=[&](){++clears;return S_OK;};
    if(fault==5){
     InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,7,true)==S_OK);
     assert(clears==1&&!ExternalAtomicReplayEpoch&&replay.failed);
    }else{
     if(fault==6)onShadowReplace=+[](){++fourth.textureId;};
     if(fault==7)onShadowReplace=+[](){game.samples[20]=&fourthTexture;};
     if(order){
      assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
      assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
      assert(SetRenderTargetDest(&game,2,&third)==S_OK);
     }else{
      assert(SetRenderTargetDest(&game,2,&third)==S_OK);
      assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
      assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
     }
     if(fault==6||fault==7){assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7AuxiliaryFill.Current());}
     else{
      assert(!R7RawSceneDepthPending.device&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.rawFirstIndependent&&
       !R7AuxiliaryFill.samplerIndependent&&!R7AuxiliaryFill.depthFlags&&!replay.sharedAuxiliary);
      if(fault==8||fault==15)depthTagged=false;
      if(fault==9)game.samples[20]=&thirdTexture;
      if(fault==10)game.vp.Width=799;
      if(fault==11)game.clip.right=799;
      if(fault==12)++replay.physicalEntries;
      if(fault==13)++fourth.textureId;
      const DWORD flags=fault==14?3u:7u;
      HRESULT hr=E_FAIL;
      if(order){InternalPassScope raw;hr=R7ExecuteRawCandidateVb(&game,clear,false,false,flags,true);}
      else if(!R7TryRawIndependentRaster(&game,clear,flags,true,0,1.f,0,hr,false)){
       R7RetirePendingRawIndependentGraph(&game,true);hr=clear();
      }
      assert(hr==S_OK&&clears==1);
      if(fault>=8)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current()&&!replay.sharedAuxiliary);
      else{
       assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&!R7AuxiliaryFill.rawFirstIndependent&&
        R7AuxiliaryFill.depth==&auxZ&&!R7AuxiliaryFill.independentDepthTextureId&&replay.sharedAuxiliary==1);
       ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
       auto draw=[&](){++draws;game.rt[0]->pixels=81;game.rt[2]->pixels=82;return S_OK;};
       {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
       assert(draws==1&&replay.sharedAuxiliary==2&&R7AuxiliaryFill.Current());
       assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
       {InternalPassScope raw;assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);}
       assert(SetRenderTargetDest(&game,0,&left)==S_OK);
       assert(R7SharedInputIdentity(&fourth).Valid()&&R7SharedInputIdentity(&third).Valid()&&
        !R7SharedInputIdentity(&aux).Valid()&&!R7SharedInputIdentity(&auxZ).Valid());
       game.samples[0]=&fourthTexture;game.samples[20]=&thirdTexture;
       unsigned consumers=0;bool dirty=false;auto consume=[&](){++consumers;return S_OK;};
       for(unsigned eye=0;eye<2;++eye)assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==S_OK&&!dirty);
       assert(consumers==2);
      }
     }
    }
   }
  }
  currentCommand={};TrackedDepthStencil=&ld;reset();++cases;
 }
 // First independent raw graph before any eye-specific color receipt.
 // Every actual shadow must reconcile before a shared full Clear.
 for(unsigned order=0;order<2;++order)for(unsigned fault=0;fault<15;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  third.textureParent=fourth.textureParent=true;
  third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   if(fault==1)fourth.textureId=0;
   if(fault==2)game.samples[20]=&fourthTexture;
   if(fault==3)depthTexture.wrongDevice=true;
   if(fault==4)AuxRenderTargetActive[1]=true;
   {
    InternalPassScope raw;
    if(order)assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
    assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
    if(!order)assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
    assert(SetRenderTargetDest(&game,2,&third)==S_OK);
   }
   if(fault>=1&&fault<=4){
    assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7RawSceneDepthPending.device);
   }else{
    assert(R7RawSceneDepthPending.firstIndependent&&R7RawSceneDepthPending.freshDepthId&&ExternalAtomicReplayEpoch);
    assert(!R7AuxiliaryFill.Current()&&!R7SharedInputIdentity(&fourth).Valid()&&!replay.sharedAuxiliary);
    unsigned clears=0,draws=0;auto clear=[&](){++clears;return S_OK;};
    if(fault==5){
     InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,7,true)==S_OK);
     assert(clears==1&&!ExternalAtomicReplayEpoch&&replay.failed);
    }else{
     if(fault==6)onShadowReplace=+[](){++fourth.textureId;};
     if(fault==7)onShadowReplace=+[](){game.samples[20]=&fourthTexture;};
     if(order){
      assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
      assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
      assert(SetRenderTargetDest(&game,2,&third)==S_OK);
     }else{
      assert(SetRenderTargetDest(&game,2,&third)==S_OK);
      assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
      assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
     }
     if(fault==6||fault==7){assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7AuxiliaryFill.Current());}
     else{
      assert(!R7RawSceneDepthPending.device&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.rawFirstIndependent&&
       !R7AuxiliaryFill.samplerIndependent&&!R7AuxiliaryFill.depthFlags&&!replay.sharedAuxiliary);
      if(fault==8)++auxZ.depthTextureId;
      if(fault==9)game.samples[20]=&thirdTexture;
      if(fault==10)game.vp.Width=799;
      if(fault==11)game.clip.right=799;
      if(fault==12)++replay.physicalEntries;
      if(fault==13)++fourth.textureId;
      const DWORD flags=fault==14?3u:7u;
      HRESULT hr=E_FAIL;
      if(order){InternalPassScope raw;hr=R7ExecuteRawCandidateVb(&game,clear,false,false,flags,true);}
      else if(!R7TryRawIndependentRaster(&game,clear,flags,true,0,1.f,0,hr,false)){
       R7RetirePendingRawIndependentGraph(&game,true);hr=clear();
      }
      assert(hr==S_OK&&clears==1);
      if(fault>=8)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current()&&!replay.sharedAuxiliary);
      else{
       assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&!R7AuxiliaryFill.rawFirstIndependent&&
        R7AuxiliaryFill.depth==&auxZ&&replay.sharedAuxiliary==1);
       ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
       auto draw=[&](){++draws;game.rt[0]->pixels=81;game.rt[2]->pixels=82;return S_OK;};
       {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
       assert(draws==1&&replay.sharedAuxiliary==2&&R7AuxiliaryFill.Current());
       assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
       {InternalPassScope raw;assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);}
       assert(SetRenderTargetDest(&game,0,&left)==S_OK);
       assert(R7SharedInputIdentity(&fourth).Valid()&&R7SharedInputIdentity(&third).Valid()&&
        !R7SharedInputIdentity(&aux).Valid()&&!R7SharedInputIdentity(&auxZ).Valid());
       game.samples[0]=&fourthTexture;game.samples[20]=&thirdTexture;
       unsigned consumers=0;bool dirty=false;auto consume=[&](){++consumers;return S_OK;};
       for(unsigned eye=0;eye<2;++eye)assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==S_OK&&!dirty);
       assert(consumers==2);
      }
     }
    }
   }
  }
  currentCommand={};TrackedDepthStencil=&ld;reset();++cases;
 }
 // Native non-publication RT/Z handoff: the prospective graph must
 // stay private across the actual tracked-reference callback. Mutating
 // bound color/parent, depth retention/format or owner fails closed.
 for(bool standalone:{false,true})for(bool rawFirst:{false,true})for(unsigned route=0;route<3;++route)
 for(unsigned fault=0;fault<9;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  third.textureParent=fourth.textureParent=true;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  if(standalone){depthTagged=true;auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;}
  else assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.rt[2]=&third;game.depth=TrackedDepthStencil=nullptr;
  AuxRenderTargetActive[1]=true;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   auto clear=[](){return S_OK;};
   {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,1,true)==S_OK);}
   // route 0: attach independent Z; route 1: replace independent RT0;
   // route 2: raw terminal color publication followed by normal RT0 takeover.
   if(route==2){
    {InternalPassScope raw;assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);assert(SetRenderTargetDest(&game,0,&left)==S_OK);}
    assert(R7SharedInputIdentity(&aux).Valid()&&R7SharedInputIdentity(&third).Valid());
   }else if(rawFirst){
    InternalPassScope raw;
    assert((route==0?SetDepthStencilSurfaceDest(&game,&auxZ):SetRenderTargetDest(&game,0,&fourth))==S_OK);
   }
   // Test the callback at the normal COM shadow boundary, not at SetRT.
   onShadowReplace=+[](){assert(!R7AuxiliaryFill.Current()&&ExternalAtomicCandidates.sceneTransferInFlight);};
   if(fault==1)onShadowReplace=+[](){assert(!R7AuxiliaryFill.Current());game.NativeWvp();};
   if(fault==2)onShadowReplace=+[](){assert(!R7AuxiliaryFill.Current());++ActiveNativeVehicleStockReplay->physicalEntries;};
   if(fault==3)onShadowReplace=+[](){assert(!R7AuxiliaryFill.Current());game.vp.Width=400;};
   if(fault==4)onShadowReplace=+[](){assert(!R7AuxiliaryFill.Current());++R7AuxiliaryContentSerial;};
   if(route!=2){
    if(fault==5)onShadowReplace=+[](){assert(!R7AuxiliaryFill.Current());thirdTexture.wrongDevice=true;};
    if(fault==6)onShadowReplace=+[](){assert(!R7AuxiliaryFill.Current());game.samples[20]=&thirdTexture;};
    if(fault==7)onShadowReplace=+[](){assert(!R7AuxiliaryFill.Current());++third.textureId;};
    if(fault==8)onShadowReplace=+[](){assert(!R7AuxiliaryFill.Current());third.desc.Width=799;};
   }
   if(route==0&&fault==8)onShadowReplace=+[](){assert(!R7AuxiliaryFill.Current());auxZ.desc.Format=D3DFMT_D16;};
   const auto before=route==0?game.depthBinds:game.binds;
   assert((route==0?SetDepthStencilSurfaceDest(&game,&auxZ):SetRenderTargetDest(&game,0,route==1?&fourth:&left))==S_OK);
   assert((route==0?game.depthBinds:game.binds)==before+1&&!onShadowReplace&&!ExternalAtomicCandidates.sceneTransferInFlight);
   const bool bad=fault&& (route!=2||fault<=4);
   if(bad)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current()&&replay.failed&&
       !R7SharedInputIdentity(&aux).Valid()&&!R7SharedInputIdentity(&third).Valid());
   else{
    assert(R7AuxiliaryFill.Current());
    if(route!=2){
     HRESULT hr=E_FAIL;
     assert(!R7AuxiliaryFill.samplerIndependent);
     assert(R7TryRawIndependentRaster(&game,clear,route==0?7u:1u,true,0,1.f,0,hr,false)&&hr==S_OK);
     if(route==0)assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
     assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
     assert(SetRenderTargetDest(&game,0,&left)==S_OK);
    }
    assert(R7SharedInputIdentity(route==1?&fourth:&aux).Valid()&&R7SharedInputIdentity(&third).Valid()&&
       !R7SharedInputIdentity(&auxZ).Valid());
    game.samples[0]=route==1?&fourthTexture:&texture;game.samples[20]=&thirdTexture;
    unsigned consumers=0;bool dirty=false;auto consume=[&](){++consumers;return S_OK;};
    for(unsigned eye=0;eye<2;++eye)assert(R7ExecuteSceneSamplerDraw(&game,eye,consume,dirty)==S_OK&&!dirty);
    assert(consumers==2);
   }
  }
  currentCommand={};TrackedDepthStencil=nullptr;game.depth=nullptr;reset();
  assert(!auxZ.refs&&!third.refs&&!fourth.refs&&!depthTexture.refs);++cases;
 }
 // Binding-only first graph: a final ordinary hook witness can
 // reenter AFTER VerifyFreshDepth. Do not publish a stale prospective
 // depthless/standalone graph, even though it has not earned pixels yet.
 for(bool standalone:{false,true})for(unsigned fault=0;fault<5;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  fourth.textureParent=true;fourth.textureId=++R7AuxiliaryCreationId;
  fourthTexture.level=&fourth;fourthTexture.usage=1;
  auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical physical(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   if(standalone)assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
   onShadowReplace=+[](){assert(ExternalAtomicCandidates.sceneTransferInFlight&&!R7AuxiliaryFill.Current());};
   if(fault==1)onShadowReplace=+[](){game.onScissorRead=+[](){game.onScissorRead=nullptr;++fourth.textureId;};};
   if(fault==2)onShadowReplace=+[](){game.onScissorRead=+[](){game.onScissorRead=nullptr;fourthTexture.wrongDevice=true;};};
   if(fault==3)onShadowReplace=+[](){game.onScissorRead=+[](){game.onScissorRead=nullptr;game.samples[20]=&fourthTexture;};};
   if(fault==4)onShadowReplace=+[](){game.onScissorRead=+[](){game.onScissorRead=nullptr;if(game.depth)depthTagged=false;else game.NativeWvp();};};
   const auto before=game.binds;
   assert(SetRenderTargetDest(&game,0,&fourth)==S_OK&&game.binds==before+1&&!onShadowReplace&&!game.onScissorRead);
   assert(!ExternalAtomicCandidates.sceneTransferInFlight);
   if(fault)assert(!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.Current()&&replay.failed);
   else{
    assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.rawFirstIndependent);
    unsigned clears=0;HRESULT hr=E_FAIL;auto clear=[&](){++clears;return S_OK;};
    assert(R7TryNormalFirstIndependentRaster(&game,clear,hr,false,standalone?7u:1u,true,0,1.f,0)&&hr==S_OK&&clears==1);
    assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent);
    if(standalone)assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
    assert(SetRenderTargetDest(&game,0,&left)==S_OK&&R7SharedInputIdentity(&fourth).Valid());
   }
  }
  currentCommand={};TrackedDepthStencil=nullptr;game.depth=nullptr;reset();assert(!fourth.refs&&!auxZ.refs);++cases;
 }
 // First tagged INTZ graph without any detached depth receipt. Real raw
 // Z bind, normal shadow adoption, and raw full Clear/Draw are separate.
 for(unsigned fault=0;fault<11;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  third.textureParent=true;third.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;thirdTexture.usage=1;privateCreate=true;
  fourth.id=++R7AuxiliaryCreationId;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=true;replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical leaf(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
   assert(StretchRectDest(&game,&left,nullptr,&third,nullptr,0)==S_OK);
   auto& source=ExternalAtomicCandidates.sceneCopies[0];
   auto& secondary=ExternalAtomicCandidates.sceneCopies[2];
   assert(source.stock==&aux&&secondary.stock==&third);
   game.rt[0]=TrackedRenderTarget=&fourth;game.depth=TrackedDepthStencil=nullptr;
   game.rt[2]=&third;AuxRenderTargetActive[1]=true;
   game.samples[0]=&texture;game.colorMask=0;game.mesh.raster[D3DRS_COLORWRITEENABLE2]=0;
   if(fault==1)depthTexture.wrongDevice=true;
   if(fault==2)game.samples[20]=&depthTexture;
   if(fault==3)game.failDepthBind=game.depthBinds+1;
   if(fault==4)AuxRenderTargetActive[1]=false;
   const auto binds=game.depthBinds;
   {InternalPassScope raw;assert(SetDepthStencilSurfaceDest(&game,&auxZ)==(fault==3?E_FAIL:S_OK));}
   assert(game.depthBinds==binds+1);
   if(fault>=1&&fault<=4){
    assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7RawSceneDepthPending.device);
   }else{
    assert(R7RawSceneDepthPending.firstFresh&&R7RawSceneDepthPending.freshDepthId&&ExternalAtomicReplayEpoch);
    assert(!source.depthSerial&&!secondary.depthSerial);
    unsigned stock=0,priv=0;
    auto clear=[&](){if(game.depth==&auxZ)++stock;else ++priv;game.depth->pixels=71;return S_OK;};
    if(fault==5){
     {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,6,true,0,1.f,0)==S_OK);}
     assert(stock==1&&!priv&&!ExternalAtomicReplayEpoch&&replay.failed);
    }else{
     if(fault==6)onShadowReplace=+[](){++fourth.id;};
     if(fault==7)onShadowReplace=+[](){game.samples[20]=&depthTexture;};
     assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
     assert(!R7RawSceneDepthPending.device);
     if(fault==6||fault==7){assert(!ExternalAtomicReplayEpoch&&replay.failed);}
     else{
      assert(ExternalAtomicReplayEpoch&&!source.depthSerial&&!secondary.depthSerial);
      if(fault==9)game.samples[0]=nullptr;
      if(fault==10)secondary.colorValid=false;
      {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,fault==8?2u:6u,true,0,1.f,0)==S_OK);}
      if(fault>=8){assert(stock==1&&!priv&&!ExternalAtomicReplayEpoch);}
      else{
       auto& e=ExternalAtomicCandidates.sceneCopies[4];
       assert(stock==1&&priv==1&&e.stock==&fourth&&!e.colorValid&&e.stockDepth==&auxZ&&e.mirrorDepth->pixels==71);
       ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
       auto draw=[&](){
        if(game.depth==&auxZ){++stock;assert(game.samples[0]==&texture);}
        else{++priv;assert(game.samples[0]==source.mirrorTexture&&game.rt[2]==secondary.mirror);}
        ++game.depth->pixels;return S_OK;
       };
       {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
       assert(stock==2&&priv==2&&e.mirrorDepth->pixels==72&&e.depthSerial==R7AuxiliaryContentSerial);
      }
     }
    }
   }
  }
  TrackedDepthStencil=&ld;reset();++cases;
 }
 // Mixed current color domains: select physical sampler/MRT provenance
 // before the first raw RT0/MRT/Z graph, then adopt actual normal shadows.
 for(unsigned eye=0;eye<2;++eye)for(unsigned fault=0;fault<18;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;
  fourth.id=++R7AuxiliaryCreationId;depthOnlyRt.id=++R7AuxiliaryCreationId;privateCreate=true;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=true;replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical leaf(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
   assert(StretchRectDest(&game,&right,nullptr,&unknown,nullptr,0)==S_OK);
   assert(StretchRectDest(&game,eye?&right:&left,nullptr,&third,nullptr,0)==S_OK);
   auto& source=ExternalAtomicCandidates.sceneCopies[eye];
   auto& secondary=ExternalAtomicCandidates.sceneCopies[2+eye];
   assert(source.stock==(eye?&unknown:&aux)&&secondary.stock==&third&&ExternalAtomicReplayEpoch);
   game.rt[0]=TrackedRenderTarget=&depthOnlyRt;game.depth=TrackedDepthStencil=nullptr;
   auto* sample=eye?&secondTexture:&texture;auto* opposite=eye?&texture:&secondTexture;
   game.samples[0]=sample;game.colorMask=0;game.mesh.raster[D3DRS_COLORWRITEENABLE2]=0;
   if(fault==1)game.samples[0]=nullptr; // mixed with no physical witness
   if(fault==2)game.samples[20]=opposite; // both eyes sampled
   if(fault==3){game.rt[2]=&third;AuxRenderTargetActive[1]=true;game.samples[0]=opposite;}
   if(fault==4){game.rt[2]=&third;AuxRenderTargetActive[1]=true;game.samples[0]=&thirdTexture;}
   if(fault==5)source.colorValid=false;
   if(fault==6){game.rt[2]=&third;AuxRenderTargetActive[1]=true;game.samples[0]=nullptr;} // MRT only
   if(fault==7)game.samples[0]=source.mirrorTexture;
   if(fault==8)++source.stock->textureId;
   const auto binds=game.depthBinds;
   {
    InternalPassScope raw;
    if(fault>=13){
     assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
     assert(R7RawSceneDepthPending.firstFresh&&R7RawSceneDepthPending.sceneIndex%2==eye&&ExternalAtomicReplayEpoch);
     if(fault==15)++auxZ.depthTextureId;
     if(fault==16)game.samples[20]=opposite;
     assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
     if(fault!=15&&fault!=16){
      assert(R7RawSceneDepthPending.firstFresh&&ExternalAtomicReplayEpoch);
      assert(SetRenderTargetDest(&game,2,&third)==S_OK);
      if(fault==17)assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
     }
    }else{
     assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
     if(!fault||fault==6||fault>=9){
      assert(R7RawSceneDepthPending.firstFresh&&R7RawSceneDepthPending.sceneIndex%2==eye&&ExternalAtomicReplayEpoch);
      assert(SetRenderTargetDest(&game,2,&third)==S_OK);
      assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
     }
    }
   }
   if((fault>=1&&fault<=5)||fault==7||fault==8){
    assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7RawSceneDepthPending.device&&game.depthBinds==binds);
   }else if(fault==15||fault==16){
    assert(game.depthBinds==binds+1&&!ExternalAtomicReplayEpoch&&replay.failed&&!R7RawSceneDepthPending.device);
   }else{
    assert(game.depthBinds==binds+1&&R7RawSceneDepthPending.freshDepthId&&ExternalAtomicReplayEpoch);
    assert(!source.depthSerial&&!secondary.depthSerial);
    if(fault==9)onShadowReplace=+[](){++fourth.id;};
    if(fault==10)onShadowReplace=+[](){game.samples[20]=&depthTexture;};
    if(fault==11){ // a raster before any normal shadow adoption
     unsigned calls=0;auto op=[&](){++calls;return S_OK;};
     {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,op,false,false,6,true)==S_OK);}
     assert(calls==1&&!ExternalAtomicReplayEpoch&&replay.failed);
    }else{
     if(fault==14){
      assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
      assert(R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch);
      assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
     }
     assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
     assert(SetRenderTargetDest(&game,2,fault==17?nullptr:&third)==S_OK);
     assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
     if(fault==9||fault==10){assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7RawSceneDepthPending.device);}
     else{
      assert(!R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch);
      game.samples[0]=sample;
      unsigned stock=0,priv=0;
      auto clear=[&](){if(game.depth==&auxZ)++stock;else ++priv;game.depth->pixels=81;return S_OK;};
      {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,fault==12?2u:6u,true)==S_OK);}
      if(fault==12){assert(stock==1&&!priv&&!ExternalAtomicReplayEpoch);}
      else{
       auto& e=ExternalAtomicCandidates.sceneCopies[4+eye];
       assert(stock==1&&priv==1&&e.stock==&fourth&&!e.colorValid&&e.mirrorDepth->pixels==81);
       ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
       auto draw=[&](){
        if(game.depth==&auxZ){++stock;assert(game.samples[0]==sample);}
        else{++priv;assert(game.samples[0]==source.mirrorTexture&&game.rt[2]==(fault==17?nullptr:secondary.mirror));}
        ++game.depth->pixels;return S_OK;
       };
       {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
       assert(stock==2&&priv==2&&e.mirrorDepth->pixels==82&&e.depthSerial==R7AuxiliaryContentSerial);
      }
     }
    }
   }
  }
  TrackedDepthStencil=&ld;reset();++cases;
 }
 // Actual raw RT/Z hooks: a later distinct INTZ is binding-only until
 // both shadows adopt it and a complete private/stock Z/stencil Clear.
 for(unsigned fault=0;fault<15;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  createSecondStockDepth=true;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  createSecondStockDepth=false;
  unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;privateCreate=true;
  fourth.id=++R7AuxiliaryCreationId;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};replay.orderedStage=true;replay.opaqueStaged=true;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   replay.Open(true);{ScopedNativeVehiclePhysical leaf(true);++replay.omitted[0];++replay.omitted[1];}replay.Close(true);
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
   assert(StretchRectDest(&game,&left,nullptr,&third,nullptr,0)==S_OK);
   game.rt[0]=TrackedRenderTarget=&unknown;game.depth=TrackedDepthStencil=&auxZ;
   game.samples[0]=&texture;
   auto first=[](){game.rt[0]->pixels=10;game.depth->pixels=61;return S_OK;};
   {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,first,false,false,7,true,0,1.f,0)==S_OK);}
   auto& old=ExternalAtomicCandidates.sceneCopies[4];
   auto& secondary=ExternalAtomicCandidates.sceneCopies[2];
   assert(old.stock==&unknown&&old.depthSerial==R7AuxiliaryContentSerial&&secondary.stock==&third);
   game.samples[0]=nullptr;
   {
    InternalPassScope raw;
    assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
    assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
    assert(SetRenderTargetDest(&game,2,&third)==S_OK);
   }
   assert(R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch);
   if(fault>=10&&fault<=12){
    assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
    assert(SetRenderTargetDest(&game,2,&third)==S_OK);
    assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
    assert(!R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch);
    if(fault==11)AuxRenderTargetActive[1]=false; // mismatched sparse shadow
    if(fault==12)game.samples[20]=&depthTexture2;
   }
   auto historical=old.depthSerial;
   if(fault==1)depthTexture2.wrongDevice=true;
   if(fault==2)game.samples[20]=&depthTexture2;
   if(fault==3)game.failDepthBind=game.depthBinds+1;
   auto binds=game.depthBinds;
   {InternalPassScope raw;assert(SetDepthStencilSurfaceDest(&game,&auxZ2)==(fault==3?E_FAIL:S_OK));}
   assert(game.depthBinds==binds+1);
   if((fault>=1&&fault<=3)||fault==11||fault==12){
    assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7RawSceneDepthPending.device);
   }else{
    assert(R7RawSceneDepthPending.freshDepthId&&old.depthSerial==historical&&historical!=R7AuxiliaryContentSerial);
    if(fault==4)++auxZ2.depthTextureId;
    if(fault==13||fault==14){
     assert(SetRenderTargetDest(&game,2,&third)==S_OK);
     if(fault==13){
      onShadowReplace=+[](){++auxZ2.depthTextureId;};
      assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
     }else{
      assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
      onShadowReplace=+[](){game.samples[20]=&depthTexture2;};
      assert(SetDepthStencilSurfaceDest(&game,&auxZ2)==S_OK);
     }
     assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7RawSceneDepthPending.device);
    }else if(fault==5){
     unsigned stock=0;auto op=[&](){++stock;return S_OK;};
     {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,op,false,false,6,true)==S_OK);}
     assert(stock==1&&!ExternalAtomicReplayEpoch&&replay.failed);
    }else{
     if(fault==6||fault==10)assert(SetDepthStencilSurfaceDest(&game,&auxZ2)==S_OK);
     if(fault!=10){
      assert(SetRenderTargetDest(&game,2,&third)==S_OK);
      if(fault!=4)assert(ExternalAtomicReplayEpoch);
      assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
      if(fault!=6)assert(SetDepthStencilSurfaceDest(&game,&auxZ2)==S_OK);
     }
     if(fault==4){assert(!ExternalAtomicReplayEpoch&&replay.failed);}
     else{
      assert(!R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch&&old.depthSerial==historical);
      game.samples[0]=&depthTexture;game.colorMask=0;game.mesh.raster[D3DRS_COLORWRITEENABLE2]=0;
      if(fault==7)secondary.colorValid=false;
      unsigned stock=0,priv=0;
      auto clear=[&](){if(game.depth==&auxZ2)++stock;else ++priv;game.depth->pixels=71;return S_OK;};
      {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,fault==8?2u:6u,true,0,1.f,0)==S_OK);}
      if(fault==7||fault==8){assert(stock==1&&!priv&&!ExternalAtomicReplayEpoch);}
      else{
       auto& e=ExternalAtomicCandidates.sceneCopies[6];
       assert(stock==1&&priv==1&&e.stock==&fourth&&!e.colorValid&&e.stockDepth==&auxZ2&&e.mirrorDepth->pixels==71);
       assert(old.depthTextureEpoch==PresentEpoch&&old.mirrorDepth->pixels==61);
       ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
       auto draw=[&](){
        if(game.depth==&auxZ2){++stock;assert(game.samples[0]==&depthTexture);}
        else{++priv;assert(game.samples[0]==old.mirrorDepthTexture&&game.rt[2]==secondary.mirror);}
        ++game.depth->pixels;return S_OK;
       };
       {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
       assert(stock==2&&priv==2&&e.mirrorDepth->pixels==72&&e.depthSerial==R7AuxiliaryContentSerial);
       game.samples[0]=nullptr;
       if(fault==9)secondary.colorValid=false;
       {InternalPassScope raw;assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);}
       if(fault==9)assert(!ExternalAtomicReplayEpoch&&replay.failed);
       else{
        assert(R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch);
        assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
        assert(!R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch);
        assert(SetRenderTargetDest(&game,2,nullptr)==S_OK&&SetRenderTargetDest(&game,0,&left)==S_OK);
        game.samples[0]=&depthTexture;game.samples[1]=&depthTexture2;unsigned consumed=0;bool dirty=false;
        auto sample=[&](){++consumed;assert(game.samples[0]==old.mirrorDepthTexture&&game.samples[1]==e.mirrorDepthTexture);return S_OK;};
        assert(R7ExecuteSceneSamplerDraw(&game,0,sample,dirty)==S_OK&&!dirty&&consumed==1);
        assert(R7ExecuteSceneSamplerDraw(&game,1,sample,dirty)==E_FAIL&&consumed==1);
       }
      }
     }
    }
   }
  }
  currentCommand={};reset();++cases;
 }
 // Later distinct INTZ: depth-only placeholder with a retained sparse MRT.
 for(unsigned fault=0;fault<8;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  createSecondStockDepth=true;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  createSecondStockDepth=false;privateCreate=true;
  third.textureParent=true;third.textureId=++R7AuxiliaryCreationId;thirdTexture.level=&third;thirdTexture.usage=1;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  assert(StretchRectDest(&game,&left,nullptr,&third,nullptr,0)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=&auxZ;
  game.samples[0]=&thirdTexture;
  bool dirty=false;HRESULT hr=E_FAIL;
  auto initial=[&](){game.depth->pixels=25;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,initial,true,hr,dirty,7,true)&&!dirty&&hr==S_OK);
  auto& old=ExternalAtomicCandidates.sceneCopies[0];auto& secondary=ExternalAtomicCandidates.sceneCopies[2];
  assert(old.stockDepth==&auxZ&&old.depthTextureEpoch==PresentEpoch&&secondary.stock==&third&&secondary.colorValid);
  assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
  TrackedDepthStencil=nullptr;
  unknown.id=++R7AuxiliaryCreationId;
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&unknown;return S_OK;},&unknown,true)==S_OK);
  TrackedRenderTarget=&unknown;
  assert(R7ExecuteAuxiliaryTargetBind(&game,2,[]{game.rt[2]=&third;return S_OK;},&third,true)==S_OK);
  assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ2,true,[]{game.depth=&auxZ2;return S_OK;})==S_OK);
  TrackedDepthStencil=&auxZ2;game.samples[0]=&depthTexture;game.colorMask=0;
  game.mesh.raster[D3DRS_COLORWRITEENABLE2]=0;
  if(fault==1)game.vp.Width=799;
  if(fault==2)secondary.colorValid=false;
  if(fault==3)game.rt[2]=&fourth;
  const auto oldColor=third.pixels,privateColor=secondary.mirror->pixels;
  unsigned stock=0,mirrored=0;
  auto clear=[&](){if(InternalStereoPass)++mirrored;else ++stock;game.depth->pixels=77;return S_OK;};
  bool handled=R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,fault==4?2u:6u,true);
  if(fault>=1&&fault<=4){assert(!handled&&!dirty&&!stock&&!mirrored);TrackedDepthStencil=&ld;reset();++cases;continue;}
  assert(handled&&!dirty&&hr==S_OK&&stock==1&&mirrored==1);
  auto& e=ExternalAtomicCandidates.sceneCopies[4];
  assert(e.stock==&unknown&&!e.colorValid&&!e.stockTexture&&e.stockDepth==&auxZ2&&e.mirrorDepth->pixels==77);
  assert(old.depthTextureEpoch==PresentEpoch&&old.mirrorDepth->pixels==25);
  if(fault==5)game.mesh.raster[D3DRS_COLORWRITEENABLE2]=15;
  if(fault==6)game.colorMask=15;
  auto draw=[&](){if(InternalStereoPass){++mirrored;assert(game.rt[2]==secondary.mirror&&game.samples[0]==old.mirrorDepthTexture);
      if(fault==7)game.mesh.raster[D3DRS_COLORWRITEENABLE2]=15;
    }else ++stock;
    ++game.depth->pixels;return S_OK;};
  handled=R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty);
  if(fault==5||fault==6)assert(!handled&&!dirty&&stock==1&&mirrored==1);
  else if(fault==7)assert(handled&&!dirty&&hr==S_OK&&stock==2&&mirrored==2&&!ExternalAtomicReplayEpoch&&game.mesh.raster[D3DRS_COLORWRITEENABLE2]==0);
  else assert(handled&&!dirty&&hr==S_OK&&stock==2&&mirrored==2&&e.mirrorDepth->pixels==78&&e.depthSerial==R7AuxiliaryContentSerial&&!e.colorValid);
  assert(third.pixels==oldColor&&secondary.mirror->pixels==privateColor);
  TrackedDepthStencil=&ld;reset();++cases;
 }
 // Standalone RT0 before eye inference: replay only the exact full Z/stencil seed.
 for(unsigned fault=0;fault<6;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  privateCreate=true;assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  unknown.id=++R7AuxiliaryCreationId;
  game.rt[0]=TrackedRenderTarget=&unknown;game.depth=TrackedDepthStencil=&auxZ;
  auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;
  static unsigned seeds;seeds=0;
  auto seed=+[](IDirect3DDevice9* d,DWORD flags,D3DCOLOR,float z,DWORD st)->HRESULT{
    assert(InternalStereoPass&&flags==6&&z==0.5f&&st==7);++seeds;d->depth->pixels=st;return S_OK;};
  if(fault==3)game.rt[2]=&third;
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,fault==1?2u:6u,[]{auxZ.pixels=7;return S_OK;},
      seed,0,0.5f,7)==S_OK);
  if(fault==3)assert(!R7AuxiliaryFill.deferredGraphSlots);
  else assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.deferredStandalonePrimary);
  game.samples[0]=&texture;game.colorMask=fault==2?15u:0u;
  if(fault==4)++unknown.id;
  if(fault==5)R7InvalidateSealedContent();
  unsigned stock=0,mirrored=0;bool dirty=false;HRESULT hr=E_FAIL;
  auto draw=[&](){if(InternalStereoPass)++mirrored;else ++stock;++game.depth->pixels;return S_OK;};
  const bool handled=R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty);
  assert(handled==!fault&&!dirty);
  if(!fault){
   auto& e=ExternalAtomicCandidates.sceneCopies[2];
   assert(hr==S_OK&&stock==1&&mirrored==1&&seeds==1&&e.stock==&unknown&&!e.colorValid&&
       !e.stockTexture&&!e.mirrorTexture&&e.mirrorDepth->pixels==8&&auxZ.pixels==8);
  }else assert(!stock&&!mirrored&&!seeds);
  TrackedDepthStencil=&ld;reset();++cases;
 }
 // Clear-before-eye proof: a depth-only clear is retained as a deferred
 // physical receipt, then replayed only into the private depth attachment.
 for(unsigned fault=0;fault<6;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  privateCreate=true;assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&unknown;game.depth=TrackedDepthStencil=&auxZ;
  auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;
  static unsigned seeds;seeds=0;
  auto seed=+[](IDirect3DDevice9* d,DWORD flags,D3DCOLOR,float z,DWORD st)->HRESULT{
    assert(InternalStereoPass&&flags==6&&z==0.5f&&st==7);++seeds;d->depth->pixels=st;return S_OK;};
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,fault==1?2u:6u,[]{auxZ.pixels=7;return S_OK;},
      seed,0,0.5f,7)==S_OK&&R7AuxiliaryFill.Current());
  game.samples[0]=&texture;game.colorMask=fault==2?15u:0u;
  if(fault==3)R7InvalidateSealedContent();
  if(fault==4)++unknown.textureId;
  if(fault==5)game.vp.Width=799;
  unsigned stock=0,mirrored=0;bool dirty=false;HRESULT hr=E_FAIL;
  auto draw=[&](){if(InternalStereoPass)++mirrored;else ++stock;++game.depth->pixels;return S_OK;};
  const bool handled=R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty);
  assert(handled==!fault&&!dirty);
  if(!fault){
   auto& e=ExternalAtomicCandidates.sceneCopies[2];
   assert(hr==S_OK&&stock==1&&mirrored==1&&seeds==1&&e.stock==&unknown&&!e.colorValid&&
       e.depthSerial==R7AuxiliaryContentSerial&&e.mirrorDepth->pixels==8&&auxZ.pixels==8);
  }else assert(!stock&&!mirrored&&!seeds);
  TrackedDepthStencil=&ld;reset();++cases;
 }
 // Alternating eye-specific INTZ producers on the same stock Z:
 // full reset switches the live lease, stale opposite depth cannot sample,
 // and returning to the first eye reuses both texture and surface.
 for(unsigned fault=0;fault<5;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;
  unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  assert(StretchRectDest(&game,&right,nullptr,&unknown,nullptr,0)==S_OK);
  assert(StretchRectDest(&game,&left,nullptr,&third,nullptr,0)==S_OK);
  game.rt[0]=TrackedRenderTarget=&third;game.depth=TrackedDepthStencil=&auxZ;
  game.samples[0]=&texture;
  bool dirty=false;HRESULT hr=E_FAIL;unsigned value=10;
  auto clear=[&](){game.rt[0]->pixels=value;game.depth->pixels=value+1;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true)&&!dirty&&hr==S_OK);
  auto& a=ExternalAtomicCandidates.sceneCopies[2];auto& b=ExternalAtomicCandidates.sceneCopies[3];
  assert(a.depthTextureEpoch==PresentEpoch&&a.mirrorDepthTexture==&privateDepthTextures[0]);
  game.samples[0]=&secondTexture;value=20;
  if(fault==1)privateDepthTextures[1].wrongDevice=true;
  if(fault==2)++auxZ.depthTextureId;
  if(fault==3)game.failDepthBind=game.depthBinds+1;
  const auto handled=R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,fault==4?3u:7u,true);
  if(fault==1||fault==2||fault==4){
   assert(!handled&&!dirty&&!b.stock&&!b.depthTextureEpoch);
  }else if(fault==3){
   assert(handled&&!dirty&&hr==S_OK&&!ExternalAtomicReplayEpoch&&!b.stock);
  }else{
   assert(handled&&!dirty&&hr==S_OK&&depthTextureAlloc==2&&
     !a.depthTextureEpoch&&b.depthTextureEpoch==PresentEpoch&&b.mirrorDepthTexture==&privateDepthTextures[1]);
   // Detach the actual Z, then verify the exact right sample, not left.
   assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
   TrackedDepthStencil=nullptr;game.samples[0]=&depthTexture;
   unsigned consumers=0;
   auto consume=[&](){++consumers;assert(game.samples[0]==&privateDepthTextures[1]&&privateZ[1].pixels==21);return S_OK;};
   assert(R7ExecuteSceneSamplerDraw(&game,1,consume,dirty)==S_OK&&!dirty);
   assert(R7ExecuteSceneSamplerDraw(&game,0,consume,dirty)==E_FAIL&&!dirty&&consumers==1);
   assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ,true,[]{game.depth=&auxZ;return S_OK;})==S_OK);
   TrackedDepthStencil=&auxZ;game.samples[0]=&texture;value=30;
   assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true)&&!dirty&&hr==S_OK);
   assert(depthTextureAlloc==2&&a.depthTextureEpoch==PresentEpoch&&!b.depthTextureEpoch&&
      a.mirrorDepthTexture==&privateDepthTextures[0]&&privateZ[0].pixels==31);
  }
  game.depth=nullptr;TrackedDepthStencil=&ld;reset();
  assert(!auxZ.refs&&!privateZ[0].refs&&!privateZ[1].refs&&!depthTexture.refs&&
     !privateDepthTextures[0].refs&&!privateDepthTextures[1].refs&&!api.refs);++cases;
 }
 // Alternating real eye producers with different RT0s share only retired
 // same-eye Z storage. The new color+depth receipt needs a full Z/stencil seed.
 for(unsigned fault=0;fault<4;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;unknown.textureParent=third.textureParent=fourth.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;fourthTexture.level=&fourth;
  secondTexture.usage=thirdTexture.usage=fourthTexture.usage=1;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  assert(StretchRectDest(&game,&right,nullptr,&unknown,nullptr,0)==S_OK);
  game.rt[0]=TrackedRenderTarget=&third;game.depth=TrackedDepthStencil=&auxZ;
  game.samples[0]=&texture;
  bool dirty=false;HRESULT hr=E_FAIL;unsigned value=10,draws=0;
  auto clear=[&](){++draws;game.rt[0]->pixels=value;game.depth->pixels=value+1;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true)&&!dirty&&draws==2);
  auto& a=ExternalAtomicCandidates.sceneCopies[2];auto& b=ExternalAtomicCandidates.sceneCopies[3];
  auto* retained=a.mirrorDepthTexture;
  assert(retained==&privateDepthTextures[0]);
  game.samples[0]=&secondTexture;value=20;draws=0;
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true)&&!dirty&&draws==2);
  assert(depthTextureAlloc==2&&!a.depthSerial&&!a.depthTextureEpoch&&b.depthTextureEpoch==PresentEpoch);
  game.rt[0]=TrackedRenderTarget=&fourth;game.samples[0]=&texture;value=30;draws=0;
  if(fault==1)retained->wrongDevice=true;
  if(fault==2)retained->level=&privateZ[1];
  const bool handled=R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,fault==3?3u:7u,true);
  if(!handled)assert(clear()==S_OK);
  assert(!dirty&&depthTextureAlloc==2);
  auto& c=ExternalAtomicCandidates.sceneCopies[4];
  if(!fault){
   assert(handled&&hr==S_OK&&draws==2&&c.stock==&fourth&&c.mirrorDepthTexture==retained&&
       !a.stockDepth&&!a.mirrorDepthTexture&&!b.depthTextureEpoch&&c.depthTextureEpoch==PresentEpoch&&
       privateZ[0].pixels==31);
   assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
   TrackedDepthStencil=nullptr;
   assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
   TrackedRenderTarget=&left;game.samples[0]=&fourthTexture;game.samples[1]=&depthTexture;
   unsigned sampled=0;auto consume=[&](){++sampled;assert(game.samples[0]==c.mirrorTexture&&
       game.samples[1]==retained&&c.mirror->pixels==30&&privateZ[0].pixels==31);return S_OK;};
   assert(R7ExecuteSceneSamplerDraw(&game,0,consume,dirty)==S_OK&&!dirty&&sampled==1);
   assert(R7ExecuteSceneSamplerDraw(&game,1,consume,dirty)==E_FAIL&&!dirty&&sampled==1);
  }else assert(draws==1&&!c.stock&&!c.depthTextureEpoch&&a.mirrorDepthTexture==retained);
  game.depth=nullptr;TrackedDepthStencil=&ld;reset();
  assert(!auxZ.refs&&!privateZ[0].refs&&!privateZ[1].refs&&!depthTexture.refs&&
     !privateDepthTextures[0].refs&&!privateDepthTextures[1].refs);++cases;
 }
 // Actual bound Z endpoints must still be exact after private RT/Z bind.
 // Exercise both standalone non-discard and sampleable INTZ; a private
 // failure must restore stock and never repeat the original draw.
 for(unsigned tagged=0;tagged<2;++tagged)for(unsigned fault=0;fault<7;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  if(tagged)assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  else{auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;}
  privateCreate=true;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&unknown;game.depth=TrackedDepthStencil=&auxZ;
  game.samples[0]=&texture;
  bool dirty=false;HRESULT hr=E_FAIL;unsigned stock=0,isolated=0;
  auto seed=[](){game.depth->pixels=10;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,seed,true,hr,dirty,7,true)&&!dirty&&hr==S_OK);
  auto& c=ExternalAtomicCandidates.sceneCopies[2];
  assert(c.mirrorDepth==&privateZ[0]);
  static unsigned mode;static bool sampleable;mode=fault;sampleable=tagged!=0;
  game.onViewport=+[](){
   if(!InternalStereoPass||game.depth!=&privateZ[0])return;
   game.onViewport=nullptr;
   if(mode==1){if(sampleable)privateDepthTextures[0].wrongDevice=true;else privateZ[0].containerFail=true;}
   if(mode==2){if(sampleable)privateDepthTextures[0].level=&auxZ;else ++privateZ[0].desc.Width;}
   if(mode==3){if(sampleable)++auxZ.depthTextureId;else depthTagged=false;}
  };
  auto draw=[&](){
   if(InternalStereoPass){
    ++isolated;
    if(fault==4)++privateZ[0].desc.Width;
   }else{
    ++stock;
    if(fault==5)++privateZ[0].desc.Height;
    if(fault==6){if(tagged)depthTexture.wrongDevice=true;else depthTagged=false;}
   }
   return S_OK;
  };
  assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty)&&!dirty&&hr==S_OK);
  assert(stock==1&&isolated==unsigned(!fault||fault>=4)&&game.depth==&auxZ&&game.rt[0]==&unknown);
  assert((ExternalAtomicReplayEpoch==PresentEpoch)==(fault==0));
  assert((tagged?depthTextureAlloc:game.depthCreates)==1);
  game.onViewport=nullptr;game.depth=nullptr;TrackedDepthStencil=&ld;reset();++cases;
 }
 // A native ordered FIFO executes two distinct RT0 shadow producers and
 // their actual main-eye consumers, moving each eye's retired Z storage.
 // Pairing is based on the new logical producer role, not the old Z owner.
 for(unsigned tagged=0;tagged<2;++tagged)for(unsigned fault=0;fault<6;++fault){
  reset();useActualMainSeed=true;using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
  if(tagged)assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  else{auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;}
  if(fault>=3){
   if(tagged){createSecondStockDepth=true;assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);createSecondStockDepth=false;}
   else auxZ2.desc=auxZ.desc;
  }
  privateCreate=true;unknown.textureParent=third.textureParent=fourth.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;fourthTexture.level=&fourth;
  secondTexture.usage=thirdTexture.usage=fourthTexture.usage=1;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  assert(StretchRectDest(&game,&right,nullptr,&unknown,nullptr,0)==S_OK);
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  bool dirty=false;HRESULT hr=E_FAIL;unsigned stock=0,isolated=0,consumers=0;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   for(unsigned group=0;group<3;++group){
    replay.Open(true);
    {ScopedNativeVehiclePhysical body(true);
     currentCommand={};
     for(unsigned eye=0;eye<2;++eye){
      game.rt[0]=eye?&right:&left;game.depth=eye?&rd:&ld;
      TrackedRenderTarget=&left;TrackedDepthStencil=&ld;
      auto never=[](){assert(false);return E_FAIL;};R7NativeOmissionTicket ticket{};
      assert(R7ReplayInactiveDraw(&game,eye,eye?&right:&left,eye?&rd:&ld,never,false,false,true,&ticket)==R7CandidateSeedResult::Seeded);
      R7CompleteNativeStockOmission(ticket,eye,S_OK);
      assert(game.rt[0]==(eye?&right:&left)&&game.depth==(eye?&rd:&ld));
      game.rt[0]=&left;game.depth=TrackedDepthStencil=nullptr;
     }
    }
    if(group==2){
     ScopedNativeVehiclePhysical auxiliary(true);
     for(unsigned round=0;round<2&&!replay.failed;++round)for(unsigned eye=0;eye<2&&!replay.failed;++eye){
      currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
      ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Primitive,{4,0,1}});
      auto* rt=round?&fourth:&third;auto* sampler=round?&fourthTexture:&thirdTexture;
      game.rt[0]=TrackedRenderTarget=rt;game.depth=TrackedDepthStencil=round&&fault>=3?&auxZ2:&auxZ;
      // Incompatible retired storage is not a new receipt; use a fresh Z.
      if(round&&!eye&&fault==4)++privateZ[0].desc.Width;
      game.samples[0]=eye?&secondTexture:&texture;game.samples[1]=game.samples[20]=nullptr;
      const unsigned value=30+round*20+eye*10;
      unsigned seedStock=0,seedPrivate=0;
      auto clear=[&](){if(InternalStereoPass)++seedPrivate;else ++seedStock;game.rt[0]->pixels=value;game.depth->pixels=value+1;return S_OK;};
      if(round&&!eye&&fault==5)game.onViewport=+[](){
       if(!InternalStereoPass||game.depth!=&privateZ[0])return;
       game.onViewport=nullptr;
       // A stale allocation becoming a live receipt during bind cannot
       // be overwritten by the previously selected storage transaction.
       ExternalAtomicCandidates.sceneCopies[2].depthSerial=1;
      };
      if(round&&!eye&&fault==1){if(tagged)privateDepthTextures[0].wrongDevice=true;else privateZ[0].containerFail=true;}
      const bool handled=R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true,false,false,true,11,1.0f,1);
      if(round&&!eye&&fault==1){assert(!handled&&!dirty);replay.failed=true;break;}
      assert(handled&&!dirty&&hr==S_OK);
      if(round&&!eye&&fault==5){
       assert(seedStock==1&&!seedPrivate&&!ExternalAtomicReplayEpoch&&replay.failed);
       assert(ExternalAtomicCandidates.sceneCopies[2].stockDepth==&auxZ&&
           ExternalAtomicCandidates.sceneCopies[2].mirrorDepth==&privateZ[0]);
       break;
      }
      assert(seedStock==1&&seedPrivate==1);
      auto& c=ExternalAtomicCandidates.sceneCopies[2+2*round+eye];
      const unsigned expectedIndex=!round?eye:(fault==4?2u+eye:(fault==3&&eye?2u:eye));
      const unsigned expectedAlloc=!round?eye+1u:(fault==4?3u+eye:(fault==3?2u+eye:2u));
      assert(c.stock==rt&&c.mirrorDepth==&privateZ[expectedIndex]&&(tagged?depthTextureAlloc:game.depthCreates)==expectedAlloc);
      if(round&&fault<3)assert(!ExternalAtomicCandidates.sceneCopies[2+eye].stockDepth);
      if(round&&fault==3&&!eye)assert(!ExternalAtomicCandidates.sceneCopies[2].stockDepth);
      if(round&&fault>=3&&eye)assert(ExternalAtomicCandidates.sceneCopies[3].stockDepth==&auxZ);
      auto shadow=[&](){
       if(InternalStereoPass){++isolated;assert(game.depth==c.mirrorDepth&&game.rt[0]==c.mirror);}
       else ++stock;
       ++game.rt[0]->pixels;++game.depth->pixels;return S_OK;};
      assert(R7TrySceneAuxiliaryRaster(&game,shadow,false,hr,dirty)&&!dirty&&hr==S_OK);
      assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
      TrackedDepthStencil=nullptr;
      assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
      TrackedRenderTarget=&left;TrackedDepthStencil=&ld;
      game.rt[0]=eye?&right:&left;game.depth=eye?&rd:&ld;
      game.samples[0]=sampler;game.samples[1]=tagged?(round&&fault>=3?&depthTexture2:&depthTexture):nullptr;
      game.samples[20]=round&&eye&&fault==2?nullptr:sampler;
      currentCommand={RenderScope::ScreenHud,ProducerToken::OutRunHudText};
      auto consume=[&](){
       ++consumers;assert(game.rt[0]==ExternalAtomicCandidates.eyes[eye].color&&
           game.depth==ExternalAtomicCandidates.eyes[eye].depth);
       assert(game.samples[0]==c.mirrorTexture&&c.mirror->pixels==value+1);
       if(tagged)assert(game.samples[1]==c.mirrorDepthTexture&&c.mirrorDepth->pixels==value+2);
       return S_OK;};
      R7NativeOmissionTicket ticket{};
      assert(R7ReplayInactiveDraw(&game,eye,eye?&right:&left,eye?&rd:&ld,consume,false,false,true,&ticket)==R7CandidateSeedResult::Seeded);
      R7CompleteNativeStockOmission(ticket,eye,S_OK);
      assert(game.rt[0]==(eye?&right:&left)&&game.depth==(eye?&rd:&ld));
      game.rt[0]=&left;game.depth=TrackedDepthStencil=nullptr;
     }
    }
    replay.Close(true);
   }
  }
  assert(replay.Ready()==(!fault||fault==3||fault==4));
  if(!fault||fault==3||fault==4)assert(stock==4&&isolated==4&&consumers==4&&replay.auxiliary[0]==6&&replay.auxiliary[1]==6);
  currentCommand={};game.depth=nullptr;TrackedDepthStencil=&ld;reset();++cases;
 }
 // Deferred INTZ clear graph: split color/Z/stencil, exact no-op binds,
 // physical parent identity, actual private replay and downstream depth sampler.
 for(unsigned fault=0;fault<16;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;left.pixels=11;cl.pixels=21;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&unknown;game.rt[3]=&third;
  game.depth=TrackedDepthStencil=&auxZ;
  static unsigned seeds;static bool failSeed;seeds=0;failSeed=fault==9;
  auto seed=+[](IDirect3DDevice9* d,DWORD flags,D3DCOLOR c,float z,DWORD st)->HRESULT{
   assert(InternalStereoPass&&flags==7&&c==70&&z==0.25f&&st==9&&
      d->rt[0]==&privateCopies[1]&&d->rt[3]==&privateCopies[2]&&d->depth==&privateZ[0]);
   ++seeds;if(failSeed)return E_FAIL;
   d->rt[0]->pixels=d->rt[3]->pixels=c;d->depth->pixels=st;return S_OK;
  };
  auto clear=[&](DWORD flags,D3DCOLOR c,float z,DWORD st){
   return R7ExecuteAuxiliaryClear(&game,0,nullptr,flags,[&](){
    assert(!InternalStereoPass);
    if(flags&1)unknown.pixels=third.pixels=c;
    if(flags&4)auxZ.pixels=st;
    return S_OK;
   },seed,c,z,st);
  };
  if(fault==1)auxZ.depthTextureId=0;
  if(fault==2)depthTexture.wrongDevice=true;
  if(fault==3)game.vp.Width=799;
  assert(clear(1,70,1,0)==S_OK);
  assert(clear(2,0,0.25f,0)==S_OK);
  if(fault!=4)assert(clear(4,0,1,9)==S_OK);
  if(fault==0||fault>=5){
   assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.deferredGraphSlots==4&&
      R7AuxiliaryFill.deferredDepthTextureId==auxZ.depthTextureId);
   assert(R7ExecuteAuxiliaryTargetBind(&game,3,[]{return S_OK;},&third,true)==S_OK);
   assert(R7ExecuteAuxiliaryDepthBind(&game,&auxZ,true,[]{return S_OK;})==S_OK);
   assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.deferredDepthTextureId==auxZ.depthTextureId);
  }
  if(fault==5)++auxZ.depthTextureId;
  if(fault==6)depthTexture.wrongDevice=true;
  if(fault==7)game.rt[3]=nullptr;
  if(fault==8)createFail=true;
  if(fault==10)R7InvalidateSealedContent();
  if(fault==11)game.samples[1]=&depthTexture; // unproved bound-depth feedback
  if(fault>=12){
   static unsigned mode;mode=fault;
   game.onViewport=+[](){
    if(!InternalStereoPass||game.depth!=&privateZ[0])return;
    game.onViewport=nullptr;
    if(mode==12)privateDepthTextures[0].wrongDevice=true;
    if(mode==13)++privateZ[0].desc.Width;
    if(mode==14)++unknown.textureId;
    if(mode==15)++third.textureId;
   };
  }
  game.samples[0]=&texture;
  bool dirty=false;HRESULT hr=E_FAIL;unsigned stock=0,replay=0;
  auto draw=[&](){if(InternalStereoPass){++replay;assert(game.samples[0]==&privateTextures[0]);}
   else ++stock;
   game.rt[0]->pixels+=1;++game.depth->pixels;return S_OK;};
  bool handled=R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty);
  auto& c=ExternalAtomicCandidates.sceneCopies[2];
  if(fault==0){
   assert(handled&&!dirty&&hr==S_OK&&stock==1&&replay==1&&seeds==1&&
      c.depthTextureEpoch==PresentEpoch&&c.stockDepthTexture==&depthTexture&&
      c.mirrorDepthTexture==&privateDepthTextures[0]&&privateZ[0].pixels==10&&auxZ.pixels==10);
   assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
   TrackedDepthStencil=nullptr;game.samples[0]=&depthTexture;
   auto consume=[&](){assert(game.samples[0]==&privateDepthTextures[0]);return S_OK;};
   assert(R7ExecuteSceneSamplerDraw(&game,0,consume,dirty)==S_OK&&!dirty);
  }else if(fault==9||fault==11){
   assert(handled&&!dirty&&hr==S_OK&&stock==1&&!replay&&seeds==1&&!c.stock&&!ExternalAtomicReplayEpoch);
  }else if(fault>=12){
   assert(handled&&!dirty&&hr==S_OK&&stock==1&&!replay&&!seeds&&!c.stock&&!ExternalAtomicReplayEpoch);
  }else assert(!handled&&!dirty&&!stock&&!replay&&!seeds&&!c.stock);
  game.depth=nullptr;TrackedDepthStencil=&ld;reset();
  assert(!auxZ.refs&&!depthTexture.refs&&!privateDepthTextures[0].refs&&!privateZ[0].refs);++cases;
 }
 // Deferred graph continuation across actual RT/Z changes. The hook
 // updates tracked pointers AFTER the physical bind returns.
 for(unsigned fault=0;fault<18;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;left.pixels=11;cl.pixels=21;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  unknown.textureParent=third.textureParent=fourth.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;fourthTexture.level=&fourth;
  secondTexture.usage=thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&unknown;
  game.depth=TrackedDepthStencil=&auxZ;
  const bool removeMrt=fault==3||fault==12;
  if(removeMrt)game.rt[3]=&third;
  static unsigned seeds;static DWORD expectedFlags;static bool seedFails;seeds=0;seedFails=fault==16;
  expectedFlags=6;
  auto seed=+[](IDirect3DDevice9* d,DWORD flags,D3DCOLOR c,float z,DWORD st)->HRESULT{
   assert(InternalStereoPass&&flags==expectedFlags);
   ++seeds;if(seedFails)return E_FAIL;
   if(flags&1){assert(c==70);for(auto* rt:d->rt)if(rt)rt->pixels=c;}
   if(flags&2)assert(z==0.25f);
   if(flags&4){assert(st==9);d->depth->pixels=st;}
   return S_OK;
  };
  auto stockClear=[&](DWORD flags,D3DCOLOR c,float z,DWORD st){
   return R7ExecuteAuxiliaryClear(&game,0,nullptr,flags,[&](){
    assert(!InternalStereoPass);
    if(flags&1)for(auto* rt:game.rt)if(rt)rt->pixels=c;
    if(flags&4)game.depth->pixels=st;
    return S_OK;
   },seed,c,z,st);
  };
  const bool changeDepth=fault==1||fault==2||fault==10;
  const bool colorFirst=changeDepth||removeMrt||fault==13;
  assert(stockClear(colorFirst?7u:(fault==14?2u:fault==15?4u:6u),70,0.25f,9)==S_OK);
  auto bindRT=[&](unsigned slot,IDirect3DSurface9* rt){
   auto hr=R7ExecuteAuxiliaryTargetBind(&game,slot,[&](){
    if(fault==4)return E_FAIL;
    if(fault!=5)game.rt[slot]=rt;
    if(fault==6)game.rt[2]=&fourth;
    if(fault==7)++auxZ.depthTextureId;
    if(fault==8)R7InvalidateSealedContent();
    return S_OK;
   },rt,true);
   if(hr==S_OK&&!slot)TrackedRenderTarget=rt;
   return hr;
  };
  if(changeDepth){
   if(fault==1||fault==10){
    auxZ2.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ2.desc.Format=D3DFMT_D24S8;depthTagged=true;
   }
   auto* newDepth=fault==2?nullptr:&auxZ2;
   auto hr=R7ExecuteAuxiliaryDepthBind(&game,newDepth,true,[&](){
    game.depth=newDepth;
    if(fault==10)game.rt[3]=&fourth;
    return S_OK;
   });
   assert(hr==S_OK);TrackedDepthStencil=newDepth;
  }else if(removeMrt)assert(bindRT(3,nullptr)==S_OK);
  else if(fault==13)assert(bindRT(3,&third)==S_OK);
  else assert(bindRT(0,&third)==(fault==4?E_FAIL:S_OK));
  const bool invalid=(fault>=4&&fault<=8)||fault==10;
  if(invalid){
   assert(!R7AuxiliaryFill.Current()||!R7AuxiliaryFill.deferredGraphSlots||!R7AuxiliaryFill.deferredClear);
   game.depth=nullptr;TrackedDepthStencil=&ld;reset();++cases;continue;
  }
  assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.deferredGraphSlots==4);
  if(changeDepth)assert(R7AuxiliaryFill.deferredFlags==1);
  else if(removeMrt)assert(R7AuxiliaryFill.deferredFlags==7);
  else assert(R7AuxiliaryFill.deferredFlags==(fault==14?2u:fault==15?4u:6u));
  if(fault==12){assert(bindRT(3,&third)==S_OK);assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.deferredFlags==6);}
  if(fault==17)++third.textureId;
  if(fault==1)assert(stockClear(6,0,0.25f,9)==S_OK);
  if(fault==9)R7InvalidateSealedContent();
  if(fault==11)++auxZ.depthTextureId;
  game.samples[0]=&texture;
  bool dirty=false;HRESULT hr=E_FAIL;unsigned stock=0,replay=0;
  const bool immediate=(!changeDepth&&!removeMrt)||fault==12;
  const DWORD currentFlags=fault==14?5u:fault==15?3u:1u;
  expectedFlags=immediate?(fault==14?2u:fault==15?4u:6u):(fault==2?1u:7u);
  auto draw=[&](){
   if(InternalStereoPass)++replay;else ++stock;
   if(immediate){for(auto* rt:game.rt)if(rt)rt->pixels=70;if(currentFlags&4)game.depth->pixels=9;}
   else{++game.rt[0]->pixels;if(game.depth)++game.depth->pixels;}
   return S_OK;
  };
  const bool handled=R7TrySceneAuxiliaryRaster(&game,draw,immediate,hr,dirty,immediate?currentFlags:0u,immediate);
  if(fault==9||fault==11||fault==17)assert(!handled&&!dirty&&!seeds&&!stock&&!replay);
  else if(fault==16)assert(handled&&!dirty&&hr==S_OK&&seeds==1&&stock==1&&!replay&&!ExternalAtomicReplayEpoch&&!ExternalAtomicCandidates.sceneCopies[2].stock);
  else{
   assert(handled&&!dirty&&hr==S_OK&&seeds==1&&stock==1&&replay==1);
   auto& entry=ExternalAtomicCandidates.sceneCopies[2];
   assert(entry.stock==TrackedRenderTarget&&entry.epoch==PresentEpoch);
   assert(game.rt[0]==TrackedRenderTarget&&game.depth==TrackedDepthStencil);
   if(!changeDepth)assert(entry.stockDepthTexture==&depthTexture&&entry.depthTextureEpoch==PresentEpoch);
   if(fault==2)assert(!entry.stockDepth&&!entry.mirrorDepth);
  }
  game.depth=nullptr;TrackedDepthStencil=&ld;reset();
  assert(!auxZ.refs&&!auxZ2.refs&&!depthTexture.refs&&!privateDepthTextures[0].refs);++cases;
 }
 // Same shader slot graph is not evidence of the same shared HUD pixels.
 // A second independent RTT or a new publication of the same RTT must
 // fail matching, while an ordinary serial advance must not.
 for(unsigned fault=0;fault<3;++fault){
  reset();using namespace OutRunVR::DinoSidecar;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;
  assert(ColorFillDest(&game,&aux,nullptr,72)==S_OK);
  unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;
  if(fault==1)assert(ColorFillDest(&game,&unknown,nullptr,73)==S_OK);
  game.samples[0]=game.samples[20]=&texture;
  NativeAuxiliaryInputGraph first{},second{};bool dirty=false;
  auto draw=[](){return S_OK;};
  assert(R7ExecuteSceneSamplerDraw(&game,0,draw,dirty,false,nullptr,nullptr,0,&first)==S_OK);
  assert(first.shared==((1u<<20)|1u)&&first.sharedInputs[0].Valid()&&first.sharedInputs[0].Same(first.sharedInputs[20]));
  if(fault==1)game.samples[0]=game.samples[20]=&secondTexture;
  if(fault==2)assert(ColorFillDest(&game,&aux,nullptr,74)==S_OK);
  R7InvalidateSealedContent();
  assert(R7ExecuteSceneSamplerDraw(&game,1,draw,dirty,false,nullptr,nullptr,0,&second)==S_OK&&!dirty);
  assert(first.Same(second)==(!fault));
  reset();assert(!texture.refs&&!secondTexture.refs);++cases;
 }
 // Saved stock sampler cleanup can mutate a binding with no serial change.
 // Exercise both the private raster helper and its retained stock owner.
 for(unsigned fault=0;fault<6;++fault){
  reset();game.samples[0]=&material;game.samples[20]=&material;
  R7NativeStockSamplerIdentity identity;
  unsigned draws=0;bool dirty=false;
  auto draw=[&](){++draws;return S_OK;};
  static unsigned mutation;mutation=fault;
  onTextureFinalRelease=+[](IDirect3DBaseTexture9* p){
   if(p!=&material)return;
   onTextureFinalRelease=nullptr;
   if(mutation==1||mutation==3)game.samples[20]=nullptr;
   if(mutation==4){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
   if(mutation==5)game.failSlot=20;
  };
  const bool retained=fault>=2&&fault<=4;
  const auto hr=R7ExecuteSceneSamplerDraw(&game,0,draw,dirty,false,nullptr,nullptr,0,nullptr,retained?&identity:nullptr);
  assert(draws==1);
  assert(hr==((fault==1||fault==5)?E_FAIL:S_OK));
  assert(dirty==(fault==1||fault==5));
  if(retained){
   assert(identity.Captured()&&identity.Verify());
   identity.Finish();
   assert(!identity.Captured());
   assert((ExternalAtomicReplayEpoch==PresentEpoch)==(fault!=3));
  }
  onTextureFinalRelease=nullptr;reset();assert(!material.refs);++cases;
 }
 // A failed private allocation must not delegate stock into a graph
 // changed during CreateTexture or its temporary COM cleanup. Exercise
 // real sparse MRT + sampleable INTZ creation for both eyes.
 for(unsigned eye=0;eye<2;++eye)for(unsigned fault=0;fault<18;++fault){
  reset();using namespace OutRunVR::DinoSidecar;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;
  assert(StretchRectDest(&game,eye?&right:&left,nullptr,&aux,nullptr,0)==S_OK);
  third.textureParent=fourth.textureParent=true;
  third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&third;game.rt[2]=&fourth;game.depth=TrackedDepthStencil=&auxZ;
  game.samples[0]=&texture;
  static unsigned mutation;mutation=fault;
  static unsigned calls;calls=0;
  onPrivateTextureCreate=+[](){
   ++calls;if(calls!=(mutation==7?3u:1u))return;
   if(!mutation||mutation>=9)return;
   createFail=true;
   if(mutation==2)game.rt[0]=&unknown;
   if(mutation==3)game.rt[2]=&unknown;
   if(mutation==4)game.depth=&auxZ2;
   if(mutation==5)--game.clip.right;
   if(mutation==6)game.vp.MinZ=0.25f;
   if(mutation==7)game.depth=&auxZ2;
   if(mutation==8){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
  };
  if(fault>=10)game.onSample=+[](){
   game.onSample=nullptr;
   if(mutation==10||mutation==11)game.failSlot=0;
   if(mutation==11||mutation==12)game.rt[2]=&unknown;
   if(mutation==13)game.rt[0]=&unknown;
   if(mutation==14)game.depth=&auxZ2;
   if(mutation==15)--game.clip.right;
   if(mutation==16)game.vp.MinZ=0.25f;
   if(mutation==17){game.failSlot=0;++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
  };
  unsigned stock=0,mirrored=0;bool dirty=false;HRESULT hr=E_FAIL;
  auto clear=[&](){if(InternalStereoPass)++mirrored;else ++stock;
   game.rt[0]->pixels=31;game.rt[2]->pixels=41;game.depth->pixels=51;
   if(fault==9&&InternalStereoPass){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
   return S_OK;};
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=true;replay.opaqueStaged=true;
  replay.opened=replay.closed=1;
  {
   ScopedNativeVehicleStockReplay scope(replay);
   assert(replay.AuxiliaryGap());
   const bool handled=R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true,false,false,true,0,1.f,0);
   onPrivateTextureCreate=nullptr;game.onSample=nullptr;game.failSlot=-1;
   if(!fault){
    assert(handled&&!dirty&&hr==S_OK&&stock==1&&mirrored==1);
    assert(replay.auxiliary[eye]==1&&replay.pendingAuxCount==1&&!replay.openRasterTicket);
   }else if(fault==1||fault==10){
    assert(!handled&&!dirty&&!stock&&!mirrored);assert(clear()==S_OK&&stock==1);
   }else{
    const bool newFrame=fault==8||fault==9||fault==17;
    assert(handled&&dirty==!newFrame&&hr==E_FAIL&&!stock&&mirrored==unsigned(fault==9));
    assert((ExternalAtomicReplayEpoch==PresentEpoch)==newFrame);
    assert(!ExternalAtomicCandidates.sceneCopies[2+eye].stock);
    if(!newFrame)assert(replay.failed);
   }
   if(fault)assert(!replay.auxiliary[0]&&!replay.auxiliary[1]);
  }
  reset();assert(!third.refs&&!fourth.refs&&!auxZ.refs&&!depthTexture.refs);++cases;
 }
 // Shared/deferred producers and bind owners must reject silent c64
 // changes without a second stock call or stale constant upload.
 for(unsigned mode=0;mode<5;++mode)for(unsigned fault=0;fault<5;++fault){
  reset();create();game.rt[0]=TrackedRenderTarget=&aux;
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[]{return S_OK;})==S_OK);
  assert(R7AuxiliaryFill.Current());
  unsigned calls=0;
  auto mutate=[&](){
   ++calls;
   if(fault==1)game.mesh.vc[256]=99.f;
   if(fault==2)game.rt[3]=&fourth;
   if(fault==3)game.NativeWvp();
   if(fault==4){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
   return S_OK;
  };
  HRESULT hr=E_FAIL;
  if(mode==0)hr=R7ExecuteAuxiliaryClear(&game,0,nullptr,1,mutate);
  if(mode==1||mode==2)hr=R7ExecuteAuxiliaryRaster(&game,mutate,mode==2);
  if(mode==3)hr=R7ExecuteAuxiliaryDepthBind(&game,&auxZ,true,[&](){
   game.depth=&auxZ;return mutate();
  });
  if(mode==4)hr=R7ExecuteAuxiliaryTargetBind(&game,0,[&](){
   game.rt[0]=&left;return mutate();
  },&left,true);
  assert(hr==S_OK&&calls==1);
  assert(bool(ExternalAtomicReplayEpoch)==(fault==0||fault==4));
  assert(FrameStereoIncomplete==(fault==1||fault==2));
  if(fault==1)assert(game.mesh.vc[256]==99.f);
  if(fault==3)assert(game.mesh.vc[256]==77.f);
  if(fault==4)assert(ExternalAtomicReplayEpoch==PresentEpoch);
  reset();++cases;
 }
 // A same-writer mutation in a retained Z color Clear invalidates its
 // deferred receipt, without repeating the original raster.
 for(unsigned fault=0;fault<3;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=&auxZ;
  auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;
  bool dirty=false;HRESULT hr=E_FAIL;
  auto clear=[](){return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true)&&!dirty);
  unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=TrackedRenderTarget=&unknown;return S_OK;},&unknown,true)==S_OK);
  unsigned calls=0;auto stock=[&](){++calls;if(fault==1)game.mesh.vc[256]=99.f;
    if(fault==2){game.NativeWvp();}
    return S_OK;};
  auto seed=+[](IDirect3DDevice9*,DWORD,D3DCOLOR,float,DWORD)->HRESULT{return S_OK;};
  assert(R7TryDeferredRetainedColorClear(&game,0,nullptr,1,stock,hr,dirty,seed,50,1.f,0));
  assert(hr==S_OK&&calls==1&&dirty==(fault==1));
  assert(bool(ExternalAtomicReplayEpoch)==!fault);
  if(!fault)assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.deferredDepthOwner);
  else assert(!R7AuxiliaryFill.Current());
  reset();++cases;
 }
 // Old auxiliary fallback calls may not raster into a replacement Present.
 // Exercise the real Clear and base/raw Draw owners and both frame fences.
 for(unsigned mode=0;mode<3;++mode)for(unsigned fault=0;fault<3;++fault){
  reset();create();game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[]{return S_OK;})==S_OK);
  assert(R7AuxiliaryFill.Current());
  static unsigned mutation;mutation=fault;
  if(mode==0)game.onScissorRead=+[](){
   game.onScissorRead=nullptr;
   if(mutation==1){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
   if(mutation==2){++R7CandidateBoundarySerial;ExternalAtomicReplayEpoch=PresentEpoch;}
  };
  else game.onSample=+[](){
   game.onSample=nullptr;
   if(mutation==1){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
   if(mutation==2){++R7CandidateBoundarySerial;ExternalAtomicReplayEpoch=PresentEpoch;}
  };
  unsigned draws=0;auto draw=[&](){++draws;return S_OK;};
  const auto hr=mode==0?R7ExecuteAuxiliaryClear(&game,0,nullptr,1,draw):
     R7ExecuteAuxiliaryRaster(&game,draw,mode==2);
  assert(hr==(fault?E_FAIL:S_OK)&&draws==unsigned(!fault));
  assert(ExternalAtomicReplayEpoch==PresentEpoch);
  game.onSample=nullptr;game.onScissorRead=nullptr;reset();++cases;
 }
 // Independent stock fallback must not raster to a changed physical
 // output graph or geometry even when the frame key remains unchanged.
 for(unsigned mode=0;mode<3;++mode)for(unsigned fault=0;fault<6;++fault){
  reset();create();game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[]{return S_OK;})==S_OK);
  assert(R7AuxiliaryFill.Current());
  static unsigned change;change=fault;
  auto mutate=+[](){
   if(change==1)game.rt[0]=&unknown;
   if(change==2)game.rt[1]=&third;
   if(change==3)game.depth=&auxZ;
   if(change==4)++game.vp.X;
   if(change==5)--game.clip.right;
  };
  static void (*mutator)();mutator=mutate;
  if(mode==0){
   static unsigned reads;reads=0;
   game.onScissorRead=+[](){if(++reads==2){game.onScissorRead=nullptr;mutator();}};
  }else game.onSample=+[](){game.onSample=nullptr;mutator();};
  unsigned calls=0;auto stock=[&](){++calls;return S_OK;};
  const auto hr=mode==0?R7ExecuteAuxiliaryClear(&game,0,nullptr,1,stock):
      R7ExecuteAuxiliaryRaster(&game,stock,mode==2);
  assert(hr==(fault?E_FAIL:S_OK)&&calls==unsigned(!fault));
  assert((ExternalAtomicReplayEpoch==PresentEpoch)==!fault);
  reset();++cases;
 }
 // Deferred retained-Z clear must not escape into a new frame during
 // physical graph capture, including an otherwise eligible producer.
 for(unsigned fault=0;fault<3;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=&auxZ;
  auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;
  bool dirty=false;HRESULT hr=E_FAIL;
  auto clear=[](){return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true)&&!dirty);
  unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=TrackedRenderTarget=&unknown;return S_OK;},&unknown,true)==S_OK);
  static unsigned mutation;mutation=fault;
  game.onScissorRead=+[](){
   game.onScissorRead=nullptr;
   if(mutation==1){++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;}
   if(mutation==2){++R7CandidateBoundarySerial;ExternalAtomicReplayEpoch=PresentEpoch;}
  };
  unsigned calls=0;auto stock=[&](){++calls;return S_OK;};
  auto seed=+[](IDirect3DDevice9*,DWORD,D3DCOLOR,float,DWORD)->HRESULT{return S_OK;};
  assert(R7TryDeferredRetainedColorClear(&game,0,nullptr,1,stock,hr,dirty,seed,50,1.f,0));
  assert(!dirty&&hr==(fault?E_FAIL:S_OK)&&calls==unsigned(!fault));
  assert(ExternalAtomicReplayEpoch==PresentEpoch);
  if(!fault)assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.deferredDepthOwner);
  game.onScissorRead=nullptr;reset();++cases;
 }
 // A failed initial graph read cannot authorize a candidate even when
 // later readbacks succeed. Legacy mono still makes one stock call.
 for(unsigned mode=0;mode<3;++mode)for(unsigned fault=0;fault<3;++fault){
  reset();create();game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[]{return S_OK;})==S_OK);
  assert(R7AuxiliaryFill.Current());
  game.depthFail=fault==1;
  if(fault==2)ExternalAtomicReplayEpoch=0;
  unsigned calls=0;auto stock=[&](){++calls;game.depthFail=false;return S_OK;};
  const auto hr=mode==0?R7ExecuteAuxiliaryClear(&game,0,nullptr,1,stock):
     R7ExecuteAuxiliaryRaster(&game,stock,mode==2);
  assert(hr==S_OK&&calls==1);
  assert((ExternalAtomicReplayEpoch==PresentEpoch)==!fault);
  assert(R7AuxiliaryFill.Current()==!fault);
  reset();++cases;
 }
 // Retained-Z producer must preserve the original graph before fallback
 // as well as before the physical full-color clear.
 for(unsigned fault=0;fault<7;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=&auxZ;
  auxZ.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=D3DFMT_D24S8;depthTagged=true;
  bool dirty=false;HRESULT hr=E_FAIL;
  auto clear=[](){return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true)&&!dirty);
  unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;secondTexture.usage=1;
  assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=TrackedRenderTarget=&unknown;return S_OK;},&unknown,true)==S_OK);
  static unsigned change,reads;change=fault;reads=0;
  if(fault==6)game.depthFail=true;
  else game.onScissorRead=+[](){
   if(++reads!=2)return;
   game.onScissorRead=nullptr;
   if(change==1)game.rt[0]=&third;
   if(change==2)game.rt[1]=&third;
   if(change==3)game.depth=&auxZ2;
   if(change==4)++game.vp.X;
   if(change==5)--game.clip.right;
  };
  unsigned calls=0;auto stock=[&](){++calls;return S_OK;};
  auto seed=+[](IDirect3DDevice9*,DWORD,D3DCOLOR,float,DWORD)->HRESULT{return S_OK;};
  const bool handled=R7TryDeferredRetainedColorClear(&game,0,nullptr,1,stock,hr,dirty,seed,50,1.f,0);
  assert(handled==(fault!=6));
  assert(dirty==(fault>=1&&fault<=5));
  assert(calls==unsigned(!fault));
  assert((ExternalAtomicReplayEpoch==PresentEpoch)==!fault);
  if(!fault)assert(hr==S_OK&&R7AuxiliaryFill.Current()&&R7AuxiliaryFill.deferredDepthOwner);
  else if(fault!=6)assert(hr==E_FAIL);
  game.depthFail=false;game.onScissorRead=nullptr;reset();++cases;
 }
 // The retained-depth fast rejection cannot probe or invalidate an
 // ordinary stock clear when no exact retained depth lease exists.
 {reset();create();game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  const auto gets=game.rtGets;
  bool dirty=false;HRESULT hr=E_FAIL;unsigned calls=0;
  auto stock=[&](){++calls;return S_OK;};
  auto seed=+[](IDirect3DDevice9*,DWORD,D3DCOLOR,float,DWORD)->HRESULT{return S_OK;};
  assert(!R7TryDeferredRetainedColorClear(&game,0,nullptr,1,stock,hr,dirty,seed,50,1.f,0));
  assert(!calls&&!dirty&&game.rtGets==gets&&ExternalAtomicReplayEpoch==PresentEpoch);
  reset();++cases;}
 // A raw stock call that retires its boundary may not revoke a newly
 // seeded pair with the same PresentEpoch.
 for(unsigned raw=0;raw<2;++raw){
  reset();create();game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[]{return S_OK;})==S_OK);
  unsigned calls=0;auto stock=[&](){++calls;++R7CandidateBoundarySerial;ExternalAtomicReplayEpoch=PresentEpoch;return S_OK;};
  assert(R7ExecuteAuxiliaryRaster(&game,stock,raw!=0)==S_OK&&calls==1);
  assert(ExternalAtomicReplayEpoch==PresentEpoch);
  reset();++cases;
 }
 // A scene RTT allocation, existing RTT composite or direct shared
 // source proof can synchronously retire its Present/boundary before the
 // first physical StretchRect. Preserve the replacement serial/receipt.
 for(unsigned eye=0;eye<2;++eye)for(unsigned route=0;route<3;++route)for(unsigned fault=0;fault<3;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  privateCreate=true;auto* live=eye?&right:&left;
  live->pixels=11;(eye?cr:cl).pixels=21;
  if(route==1)assert(StretchRectDest(&game,live,nullptr,&aux,nullptr,0)==S_OK);
  if(route==2)assert(ColorFillDest(&game,&aux,nullptr,72)==S_OK);
  const auto before=copies;const auto serial=R7AuxiliaryContentSerial;
  static unsigned mutation;mutation=fault;
  if(fault&&route==0)onPrivateTextureCreate=+[](){
   onPrivateTextureCreate=nullptr;
   if(mutation==1)++PresentEpoch;else ++R7CandidateBoundarySerial;
   ExternalAtomicReplayEpoch=PresentEpoch;
  };
  if(fault&&route!=0)onSurfaceRelease=+[](IDirect3DSurface9* p){
   if(p!=&left&&p!=&right)return;
   onSurfaceRelease=nullptr;
   if(mutation==1)++PresentEpoch;else ++R7CandidateBoundarySerial;
   ExternalAtomicReplayEpoch=PresentEpoch;
  };
  const auto hr=route==0?StretchRectDest(&game,live,nullptr,&aux,nullptr,0):
      StretchRectDest(&game,&aux,nullptr,live,nullptr,0);
  onPrivateTextureCreate=nullptr;onSurfaceRelease=nullptr;
  assert(hr==(fault?E_FAIL:S_OK)&&copies==before+(fault?0u:2u));
  assert(ExternalAtomicReplayEpoch==PresentEpoch);
  assert(R7AuxiliaryContentSerial==serial+unsigned(!fault));
  reset();assert(!texture.refs&&!aux.refs);++cases;
 }
 // Native post-glass physical ColorFill must not raster after the
 // layout proof retires the original FIFO owner. Same-eye leases release
 // on both cancellation and successful physical/isolated writes.
 for(unsigned eye=0;eye<2;++eye)for(unsigned fault=0;fault<3;++fault){
  reset();using namespace OutRunVR::DinoSidecar;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=true;replay.opaqueStaged=replay.glassStaged=true;
  replay.opened=replay.closed=3;replay.physicalEntries=1;replay.omitted[0]=replay.omitted[1]=1;
  auto* live=eye?&right:&left;auto* candidate=eye?&cr:&cl;
  static unsigned mutation;mutation=fault;
  if(fault)live->onDesc=+[](){
   if(mutation==1)++PresentEpoch;else ++R7CandidateBoundarySerial;
   ExternalAtomicReplayEpoch=PresentEpoch;
  };
  {
   ScopedNativeVehicleStockReplay scope(replay);assert(replay.AuxiliaryTail());
   RECT part{0,0,100,100};
   const auto hr=ColorFillDest(&game,live,&part,73);
   assert(hr==(fault?E_FAIL:S_OK)&&fills==(fault?0u:2u));
   assert(ExternalAtomicReplayEpoch==PresentEpoch);
   assert(replay.auxiliary[eye]==unsigned(!fault));
  }
  live->onDesc=nullptr;
  assert(!live->refs&&!candidate->refs);
  reset();++cases;
 }
 // Native screen admission itself can cross a Present or same-frame
 // generation boundary before a stock or private explicit write starts.
 for(unsigned copy=0;copy<2;++copy)for(unsigned fault=0;fault<2;++fault){
  reset();using namespace OutRunVR::DinoSidecar;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=true;replay.opaqueStaged=replay.glassStaged=true;
  replay.opened=replay.closed=3;replay.physicalEntries=1;replay.omitted[0]=replay.omitted[1]=1;
  replay.stereoWitness.pose=7;
  static unsigned mutation;mutation=fault;
  replay.stereoCurrent=[](const NativeVehicleStereoWitness&) noexcept{
   if(mutation)++R7CandidateBoundarySerial;else ++PresentEpoch;
   ExternalAtomicReplayEpoch=PresentEpoch;return true;
  };
  {
   ScopedNativeVehicleStockReplay scope(replay);
   RECT part{0,0,100,100};
   const auto hr=copy?StretchRectDest(&game,&aux,nullptr,&left,&part,0):ColorFillDest(&game,&left,&part,73);
   assert(hr==E_FAIL&&!fills&&!copies&&ExternalAtomicReplayEpoch==PresentEpoch);
   assert(!replay.auxiliary[0]&&!replay.openRasterTicket);
  }
  reset();++cases;
 }
 // Full standalone fill proof also crosses physical GetContainer/RT
 // readback before the common copy/write owner captures its own boundary.
 for(unsigned fault=0;fault<3;++fault){
  reset();create();
  static unsigned mutation;mutation=fault;
  if(fault)onSurfaceRelease=+[](IDirect3DSurface9* p){
   if(p!=&left)return;
   onSurfaceRelease=nullptr;
   if(mutation==1)++PresentEpoch;else ++R7CandidateBoundarySerial;
   ExternalAtomicReplayEpoch=PresentEpoch;
  };
  const auto serial=R7AuxiliaryContentSerial;
  const auto hr=ColorFillDest(&game,&aux,nullptr,73);
  onSurfaceRelease=nullptr;
  assert(hr==(fault?E_FAIL:S_OK)&&fills==unsigned(!fault));
  assert(R7AuxiliaryContentSerial==serial+unsigned(!fault)&&ExternalAtomicReplayEpoch==PresentEpoch);
  reset();++cases;
 }
 // The actual native gap producer, not just a stand-alone sampler
 // predicate: retain a sparse MRT + INTZ producer and recover only the
 // old private graph. An admitted successor owns even identical RT/Z.
 // Explicit successor samplers must not be overwritten.
 for(unsigned admitted=0;admitted<2;++admitted)
 for(unsigned eye=0;eye<2;++eye)for(unsigned epoch=0;epoch<2;++epoch)for(unsigned fault=0;fault<8;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;
  assert(StretchRectDest(&game,eye?&right:&left,nullptr,&aux,nullptr,0)==S_OK);
  third.textureParent=fourth.textureParent=true;
  third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&third;game.rt[2]=&fourth;game.depth=TrackedDepthStencil=&auxZ;
  game.samples[0]=&texture;game.samples[20]=&texture;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=true;replay.opaqueStaged=true;
  replay.opened=replay.closed=1;
  bool dirty=false;HRESULT hr=E_FAIL;unsigned stock=0,mirrored=0;
  {
   ScopedNativeVehicleStockReplay scope(replay);assert(replay.AuxiliaryGap());
   auto clear=[](){game.rt[0]->pixels=31;game.rt[2]->pixels=41;game.depth->pixels=51;return S_OK;};
   assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true,false,false,true,0,1.f,0)&&!dirty&&hr==S_OK);
   auto& primary=ExternalAtomicCandidates.sceneCopies[2+eye];
   auto& secondary=ExternalAtomicCandidates.sceneCopies[4+eye];
   assert(primary.depthTextureEpoch==PresentEpoch&&secondary.colorValid);
   const auto before=replay.auxiliary[eye];
   unsigned beforeBinds=0,beforeDepthBinds=0;
   ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   auto draw=[&](){
    if(InternalStereoPass){
     ++mirrored;assert(game.rt[0]==primary.mirror&&game.rt[2]==secondary.mirror&&game.depth==primary.mirrorDepth);
     assert(game.samples[0]==ExternalAtomicCandidates.sceneCopies[eye].mirrorTexture);
     assert(game.samples[20]==game.samples[0]);
     beforeBinds=game.binds;beforeDepthBinds=game.depthBinds;
     if(fault){
      if(epoch)++PresentEpoch;else ++R7CandidateBoundarySerial;
      ExternalAtomicReplayEpoch=admitted?PresentEpoch:0;
      if(fault==2)game.rt[0]=&unknown;
      if(fault==3)game.rt[2]=&unknown;
      if(fault==4)game.depth=&auxZ2;
      if(fault==5)--game.clip.right;
      if(fault==6)game.samples[0]=&material;
      if(fault==7)game.samples[1]=&material;
     }
    }else{
     ++stock;assert(game.rt[0]==&third&&game.rt[2]==&fourth&&game.depth==&auxZ);
    }
    return S_OK;
   };
   assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty));
   assert(!dirty&&hr==(fault?E_FAIL:S_OK)&&mirrored==1&&stock==unsigned(!fault));
   assert(ExternalAtomicReplayEpoch==(!fault||admitted?PresentEpoch:0));
   assert(replay.auxiliary[eye]==before+unsigned(!fault));
   auto* expectedSampler=fault&&admitted?ExternalAtomicCandidates.sceneCopies[eye].mirrorTexture:&texture;
   assert(game.samples[0]==(fault==6?static_cast<IDirect3DBaseTexture9*>(&material):expectedSampler)&&game.samples[20]==expectedSampler);
   assert(game.samples[1]==(fault==7?&material:nullptr));
   if((fault&&admitted)||(fault>=2&&fault<=5)){
    assert(game.rt[0]==(fault==2?&unknown:primary.mirror));
    assert(game.rt[2]==(fault==3?&unknown:secondary.mirror));
    assert(game.depth==(fault==4?&auxZ2:primary.mirrorDepth));
    assert(game.clip.right==(fault==5?799:800));
    assert(game.binds==beforeBinds&&game.depthBinds==beforeDepthBinds);
   }else assert(game.rt[0]==&third&&game.rt[2]==&fourth&&game.depth==&auxZ);
  }
  currentCommand={};reset();assert(!third.refs&&!fourth.refs&&!auxZ.refs&&!depthTexture.refs&&!texture.refs&&!material.refs);++cases;
 }
 // Partial installation of an actual native sparse MRT/INTZ producer.
 // The RT0 witness plus exact installed attachments allows recovery only
 // before a new replay owns the frame; no producer/consumer receipt escapes.
 for(unsigned eye=0;eye<2;++eye)for(unsigned phase=0;phase<3;++phase)
 for(unsigned fault=0;fault<7;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;assert(StretchRectDest(&game,eye?&right:&left,nullptr,&aux,nullptr,0)==S_OK);
  third.textureParent=fourth.textureParent=true;
  third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&third;game.rt[2]=&fourth;game.depth=TrackedDepthStencil=&auxZ;
  game.samples[0]=&texture;game.samples[20]=&texture;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  replay.orderedStage=true;replay.opaqueStaged=true;replay.opened=replay.closed=1;
  bool dirty=false;HRESULT hr=E_FAIL;
  {
   ScopedNativeVehicleStockReplay scope(replay);assert(replay.AuxiliaryGap());
   auto clear=[](){game.rt[0]->pixels=31;game.rt[2]->pixels=41;game.depth->pixels=51;return S_OK;};
   assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true,false,false,true,0,1.f,0)&&!dirty&&hr==S_OK);
   auto& primary=ExternalAtomicCandidates.sceneCopies[2+eye];
   auto& secondary=ExternalAtomicCandidates.sceneCopies[4+eye];
   const auto before=replay.auxiliary[eye];
   // A legal retained producer can have a partial viewport. The mock RT
   // setter resets it to full size, exactly as the D3D9 RT0 owner does.
   game.vp.Width=640;game.clip.right=640;
   static unsigned selected,at,injection,bindsAt,depthBindsAt;
   selected=eye;at=phase;injection=fault;bindsAt=depthBindsAt=0;
   game.onAttachmentBind=+[](unsigned slot,IDirect3DSurface9* bound){
    auto& p=ExternalAtomicCandidates.sceneCopies[2+selected];
    auto& q=ExternalAtomicCandidates.sceneCopies[4+selected];
    if(!((at==0&&slot==0&&bound==p.mirror)||(at==1&&slot==2&&bound==q.mirror)||
         (at==2&&slot==4&&bound==p.mirrorDepth)))return;
    game.onAttachmentBind=nullptr;
    if(at==1)++PresentEpoch;else ++R7CandidateBoundarySerial;
    ExternalAtomicReplayEpoch=injection==5?PresentEpoch:0;
    if(injection==1)game.rt[0]=&unknown;
    if(injection==2)game.rt[2]=&unknown;
    if(injection==3)game.depth=&auxZ2;
    if(injection==4)game.vp.Width=799;
    if(injection==6)++ExternalAtomicCandidates.generation;
    bindsAt=game.binds;depthBindsAt=game.depthBinds;
   };
   currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
   ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
   unsigned draws=0;auto draw=[&](){++draws;return S_OK;};
   assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty)&&hr==E_FAIL&&!draws);
   assert(!game.onAttachmentBind&&dirty==(fault==6)&&replay.auxiliary[eye]==before);
   if(!fault){
    assert(game.rt[0]==&third&&game.rt[2]==&fourth&&game.depth==&auxZ);
    assert(game.vp.Width==640&&game.clip.right==640);
    assert(game.binds>bindsAt&&game.depthBinds>depthBindsAt);
   }else{
    assert(game.binds==bindsAt&&game.depthBinds==depthBindsAt);
    assert(game.rt[0]==(fault==1?&unknown:primary.mirror));
    assert(game.rt[2]==(fault==2?&unknown:(phase?secondary.mirror:nullptr)));
    assert(game.depth==(fault==3?&auxZ2:(phase==2?primary.mirrorDepth:nullptr)));
    if(fault==4)assert(game.vp.Width==799);
   }
   assert(ExternalAtomicReplayEpoch==(fault==5?PresentEpoch:0));
   // The old native FIFO is unable to authorize a downstream consumer.
   assert(!R7NativeAuxiliaryStamp{}.Allowed());
  }
  currentCommand={};reset();assert(!third.refs&&!fourth.refs&&!auxZ.refs&&!depthTexture.refs&&!texture.refs);++cases;
 }
 // The exact sampler/attachment layout belongs to one transaction.
 // A capability change during GetTexture, SetTexture or a final physical
 // output Release cannot authorize an unchecked extra sampler/RT.
 for(unsigned eye=0;eye<2;++eye)for(unsigned fault=0;fault<7;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  privateCreate=true;assert(StretchRectDest(&game,eye?&right:&left,nullptr,&aux,nullptr,0)==S_OK);
  game.samples[0]=&texture;game.samples[20]=&texture;
  auto* replacement=ExternalAtomicCandidates.sceneCopies[eye].mirrorTexture;
  if(fault==1)game.onSample=+[](){game.onSample=nullptr;ExternalAtomicCandidates.sceneSamplerMask=0xffff;};
  if(fault==2)game.onSet=+[](){game.onSet=nullptr;ExternalAtomicCandidates.simultaneousTargets=3;};
  if(fault==3)onSurfaceRelease=+[](IDirect3DSurface9* p){if(p==&left){onSurfaceRelease=nullptr;ExternalAtomicCandidates.simultaneousTargets=3;}};
  if(fault==4)game.onSet=+[](){game.onSet=nullptr;ExternalAtomicCandidates.sceneSamplerMask=0xffff;};
  bool dirty=false;unsigned draws=0;
  R7NativeStockSamplerIdentity identity;
  auto draw=[&](){
   ++draws;assert(game.samples[0]==replacement&&game.samples[20]==replacement);
   if(fault==5)ExternalAtomicCandidates.sceneSamplerMask=0xffff;
   if(fault==6)ExternalAtomicCandidates.simultaneousTargets=3;
   return S_OK;
  };
  assert(R7ExecuteSceneSamplerDraw(&game,eye,draw,dirty,false,nullptr,nullptr,0,nullptr,&identity)==(fault?E_FAIL:S_OK));
  assert(draws==unsigned(!fault||fault>=5)&&dirty==(fault==4||fault==5)&&identity.Captured()==!fault);
  assert(game.samples[0]==&texture&&game.samples[20]==&texture);
  identity.Release();onSurfaceRelease=nullptr;reset();assert(!texture.refs&&!replacement->refs);++cases;
 }
 // Cross-owner output proof may change a non-substituted sampler.
 // Both private eye paths must reject the draw and recover stock even
 // without any RTT substitution; a failed repair remains dirty.
 for(unsigned eye=0;eye<2;++eye)for(unsigned fault=0;fault<6;++fault){
  reset();game.samples[4]=&material;bool dirty=false;unsigned draws=0,checks=0;
  if(fault==4)game.failSet=1;
  auto output=[&](){
   ++checks;
   if(fault==1||fault==2||fault==4||fault==5)game.samples[4]=nullptr;
   if(fault==5)game.skipSet=1;
   return fault!=2&&fault!=3;
  };
  auto draw=[&](){++draws;assert(game.samples[4]==&material);return S_OK;};
  R7NativeStockSamplerIdentity identity;
  const auto hr=R7ExecuteSceneSamplerDraw(&game,eye,draw,dirty,false,nullptr,nullptr,0,nullptr,&identity,
      [](void* p){return (*static_cast<decltype(output)*>(p))();},&output);
  assert(hr==(fault?E_FAIL:S_OK)&&checks==1&&draws==unsigned(!fault));
  assert(dirty==(fault==4||fault==5)&&identity.Captured()==!fault);
  assert(game.samples[4]==(fault==5?nullptr:&material));
  identity.Release();assert(!material.refs);++cases;
 }
 // An actual detached-output read after the private raster can mutate
 // a stock material slot. It must be repaired before the stock raster.
 for(unsigned eye=0;eye<2;++eye)for(unsigned fault=0;fault<3;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  privateCreate=true;assert(StretchRectDest(&game,eye?&right:&left,nullptr,&aux,nullptr,0)==S_OK);
  game.samples[0]=&texture;game.samples[4]=&material;
  bool dirty=false;unsigned draws=0;
  auto draw=[&](){
   ++draws;assert(game.samples[0]==ExternalAtomicCandidates.sceneCopies[eye].mirrorTexture);
   if(fault)onSurfaceRelease=+[](IDirect3DSurface9* p){
    if(p==&left){onSurfaceRelease=nullptr;game.samples[4]=nullptr;}
   };
   if(fault==2)game.skipSet=3;
   return S_OK;
  };
  assert(R7ExecuteSceneSamplerDraw(&game,eye,draw,dirty)==(fault?E_FAIL:S_OK));
  assert(draws==1&&dirty==(fault==2)&&game.samples[0]==&texture);
  assert(game.samples[4]==(fault==2?nullptr:&material));
  onSurfaceRelease=nullptr;reset();++cases;
 }
 // Retained stock identity must keep the mask through final release,
 // including a mask change when no texture needed a substitution.
 for(unsigned fault=0;fault<4;++fault){
  reset();game.samples[0]=&material;
  R7NativeStockSamplerIdentity identity;bool dirty=false;auto draw=[](){return S_OK;};
  assert(R7ExecuteSceneSamplerDraw(&game,0,draw,dirty,false,nullptr,nullptr,0,nullptr,&identity)==S_OK&&identity.Captured());
  if(fault==1)ExternalAtomicCandidates.sceneSamplerMask=0xffff;
  if(fault==2)game.onSample=+[](){game.onSample=nullptr;ExternalAtomicCandidates.sceneSamplerMask=0xffff;};
  if(fault==3)onTextureFinalRelease=+[](IDirect3DBaseTexture9* p){if(p==&material){onTextureFinalRelease=nullptr;ExternalAtomicCandidates.sceneSamplerMask=0xffff;}};
  identity.Finish();
  assert(!identity.Captured()&&!material.refs);
  assert(ExternalAtomicReplayEpoch==(fault?0:PresentEpoch));
  onTextureFinalRelease=nullptr;reset();++cases;
 }
 // A successor can be admitted inside a physical sampler read after
 // retirement but before restoration. Exact private pointer reuse is not
 // permission to change either pixel or vertex sampler.
 for(unsigned eye=0;eye<2;++eye)for(unsigned fault=0;fault<4;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  privateCreate=true;
  assert(StretchRectDest(&game,eye?&right:&left,nullptr,&aux,nullptr,0)==S_OK);
  game.samples[0]=game.samples[20]=&texture;
  auto* replacement=ExternalAtomicCandidates.sceneCopies[eye].mirrorTexture;
  bool dirty=false;unsigned draws=0;
  auto draw=[&](){
   ++draws;assert(game.samples[0]==replacement&&game.samples[20]==replacement);
   ++PresentEpoch;ExternalAtomicReplayEpoch=0;
   if(fault==1)ExternalAtomicReplayEpoch=PresentEpoch;
   if(fault==2)game.onSample=+[](){game.onSample=nullptr;ExternalAtomicReplayEpoch=PresentEpoch;};
   if(fault==3)game.onSet=+[](){game.onSet=nullptr;ExternalAtomicReplayEpoch=PresentEpoch;};
   return S_OK;
  };
  assert(R7ExecuteSceneSamplerDraw(&game,eye,draw,dirty)==E_FAIL&&!dirty&&draws==1);
  assert(game.samples[0]==((fault==1||fault==2)?replacement:&texture));
  assert(game.samples[20]==(fault?replacement:&texture));
  assert(game.sets==(fault==0?4u:fault==3?3u:2u));
  assert(ExternalAtomicReplayEpoch==(fault?PresentEpoch:0));
  reset();assert(!texture.refs&&!replacement->refs);++cases;
 }
 // Both actual replay callers use the same UP restoration transaction.
 // A successor may keep the same RT/Z graph yet change only vertex/index
 // bindings. Preserve that new input, including explicitly null slots.
 for(unsigned route=0;route<2;++route)for(unsigned eye=0;eye<2;++eye)
 for(unsigned indexed=0;indexed<2;++indexed)for(unsigned fault=0;fault<12;++fault){
  reset();IDirect3DVertexBuffer9 replacementVb{};IDirect3DIndexBuffer9 replacementIb{};
  if(route){
   IDirect3DTexture9* out=nullptr;
   assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
   privateCreate=true;assert(StretchRectDest(&game,eye?&right:&left,nullptr,&aux,nullptr,0)==S_OK);
   game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  }
  static IDirect3DVertexBuffer9* newVb=nullptr;newVb=&replacementVb;
  static IDirect3DIndexBuffer9* newIb=nullptr;newIb=&replacementIb;
  if(fault==6)game.onStreamSet=+[](){
   game.onStreamSet=nullptr;++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;
   game.stream=newVb;game.indices=newIb;game.offset=7;game.stride=24;
  };
  if(fault==7&&indexed)game.onIndexSet=+[](){
   game.onIndexSet=nullptr;++R7CandidateBoundarySerial;ExternalAtomicReplayEpoch=PresentEpoch;
   game.stream=newVb;game.indices=newIb;game.offset=7;game.stride=24;
  };
  unsigned privateDraws=0,stockDraws=0;
  auto draw=[&](){
   const bool privatePass=route?InternalStereoPass:game.rt[0]==ExternalAtomicCandidates.eyes[eye].color;
   if(privatePass){
    ++privateDraws;game.stream=nullptr;if(indexed)game.indices=nullptr;
    if(fault>=1&&fault<=5){
     if(fault==2||fault==4)++R7CandidateBoundarySerial;else ++PresentEpoch;
     ExternalAtomicReplayEpoch=fault==5?0:PresentEpoch;
     if(fault==3||fault==4||fault==5){game.stream=&replacementVb;game.offset=7;game.stride=24;if(indexed)game.indices=&replacementIb;}
    }
    if(fault>=8){
     ++PresentEpoch;ExternalAtomicReplayEpoch=0;
     if(fault==9)game.onStreamGet=+[](){game.onStreamGet=nullptr;ExternalAtomicReplayEpoch=PresentEpoch;};
     if(fault==10&&indexed)game.onIndexGet=+[](){game.onIndexGet=nullptr;ExternalAtomicReplayEpoch=PresentEpoch;};
     if(fault==11)game.onStreamSet=+[](){game.onStreamSet=nullptr;game.indices=newIb;};
    }
   }else{
    ++stockDraws;assert(game.stream==&vb&&game.indices==&ib);
    game.stream=nullptr;if(indexed)game.indices=nullptr;
   }
   return S_OK;
  };
  const bool retired=fault!=0&&(fault!=7||indexed);
  if(route){
   bool dirty=false;HRESULT hr=E_FAIL;
   assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty,0,false,true,indexed)&&!dirty);
   assert(hr==(retired?E_FAIL:S_OK)&&stockDraws==unsigned(!retired));
  }else{
   R7NativeOmissionTicket pending{};
   const auto result=R7ReplayInactiveDraw(&game,eye,eye?&right:&left,eye?&rd:&ld,draw,true,indexed,true,&pending);
   assert(result==(retired?R7CandidateSeedResult::Unavailable:R7CandidateSeedResult::Seeded)&&!pending.owner);
  }
  assert(privateDraws==1);
  assert(ExternalAtomicReplayEpoch==((fault==5||fault==8||fault==11||(fault==10&&!indexed))?0:PresentEpoch));
  if(fault==1||fault==2){assert(!game.stream&&game.indices==(indexed?nullptr:&ib));assert(!game.streamSets&&!game.indexSets);}
  if(fault>=3&&fault<8&&retired){
   assert(game.stream==&replacementVb&&game.offset==7&&game.stride==24);
   assert(game.indices==((indexed||fault>=6)?&replacementIb:&ib));
   assert(game.streamSets==unsigned(fault>=6));
   assert(game.indexSets==unsigned(fault==7&&indexed));
  }
  if(!retired)assert(game.streamSets==1&&game.indexSets==indexed);
  if(fault>=8){
   assert(game.stream==(fault==9?nullptr:&vb));
   assert(game.indices==(fault==11?&replacementIb:((indexed&&(fault==9||fault==10))?nullptr:&ib)));
   assert(game.streamSets==unsigned(fault!=9));
   assert(game.indexSets==unsigned(indexed&&fault==8));
  }
  assert(!vb.refs&&!ib.refs&&!replacementVb.refs&&!replacementIb.refs);
  reset();++cases;
 }
 // A full ColorFill is independently sampleable without an offscreen draw.
 reset();IDirect3DTexture9* filled=nullptr;
 assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&filled,nullptr)==S_OK);
 texture.usage=1;assert(ColorFillDest(&game,&aux,nullptr,72)==S_OK);
 game.samples[0]=&texture;bool fillDirty=false;auto fillDraw=[](){assert(aux.pixels==72);return S_OK;};
 R7InvalidateSealedContent();
 assert(R7ExecuteSceneSamplerDraw(&game,0,fillDraw,fillDirty)==S_OK&&!fillDirty);++cases;
 reset();
 assert(!left.refs&&!right.refs&&!aux.refs&&!unknown.refs&&!cl.refs&&!cr.refs&&!game.refs&&!texture.refs&&!secondTexture.refs);
 // Physical copy/fill witnesses cover sparse MRT, retained depth and c64
 // at the original callback, private copy and final reference release.
 for(unsigned fault=0;fault<14;++fault){
  reset();create();game.depth=TrackedDepthStencil=&ld;game.rt[2]=&third;
  left.pixels=11;cl.pixels=22;privateCreate=fault>=5&&fault<=7;
  if(!privateCreate)assert(ColorFillDest(&game,&aux,nullptr,42)==S_OK);
  if(fault==7)assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  const unsigned startCopies=copies,startFills=fills;
  if(fault>=1&&fault<=8){
   copyCallbackAt=startCopies+((fault==2||fault==4||fault==6)?2u:1u);
   if(fault==1||fault==2||fault==5||fault==6||fault==7)onCopy=+[](){game.mesh.vc[256]=99.f;};
   if(fault==3)onCopy=+[](){game.rt[2]=&fourth;};
   if(fault==4)onCopy=+[](){game.depth=&auxZ;};
   if(fault==8)onCopy=+[](){game.NativeWvp();};
  }
  if(fault>=9&&fault<=11){fillCallbackAt=startFills+1;onFill=+[](){game.clip.right=7;};}
  if(fault==10)onFill=+[](){game.mesh.vc[256]=99.f;};
  if(fault==11)onFill=+[](){game.rt[2]=&fourth;};
  if(fault==12||fault==13){
   copyCallbackAt=startCopies+2;
   onCopy=+[](){onSurfaceRelease=+[](IDirect3DSurface9* p){
    if(p!=&cl)return;
    onSurfaceRelease=nullptr;game.mesh.vc[256]=99.f;
   };};
   if(fault==13)onCopy=+[](){onSurfaceRelease=+[](IDirect3DSurface9* p){
    if(p!=&cl)return;
    onSurfaceRelease=nullptr;game.rt[2]=&fourth;
   };};
  }
  HRESULT hr=E_FAIL;
  if(fault>=9&&fault<=11)hr=ColorFillDest(&game,fault==11?&aux:&left,nullptr,42);
  else hr=StretchRectDest(&game,(fault==5||fault==6)?&left:&aux,nullptr,
    (fault==5||fault==6)?&aux:&left,nullptr,0);
  assert(hr==S_OK);
  assert(bool(ExternalAtomicReplayEpoch)==(fault==0));
  assert(FrameStereoIncomplete==(fault!=0&&fault!=8));
  if(fault<9||fault>=12)assert(copies==startCopies+(fault==0||fault==2||fault==4||fault==6||fault>=12?2u:1u));
  else assert(fills==startFills+1);
  if(fault==1||fault==2||fault==5||fault==6||fault==7||fault==10)assert(game.mesh.vc[256]==99.f);
  onSurfaceRelease=nullptr;onFill=onCopy=nullptr;reset();++cases;
 }
 // Direct shared RTT and live-eye color writes must not rebase a
 // resource revision or physical layout after the original callback.
 for(unsigned fault=0;fault<9;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  texture.usage=1;assert(ColorFillDest(&game,&aux,nullptr,41)==S_OK);
  const auto identity=R7SharedInputIdentity(&aux);assert(identity.Valid());
  if(fault)copyCallbackAt=fault==4||fault==5||fault>=7?2u:1u;
  if(fault==1||fault==4)onCopy=+[](){for(auto& e:ExternalAtomicCandidates.sharedSamples)if(e.surface==&aux)++e.revision;};
  if(fault==2||fault==5)onCopy=+[](){--cl.desc.Width;};
  if(fault==3)onCopy=+[](){--cl.desc.Width;--left.desc.Width;};
  if(fault==6||fault==7)onCopy=+[](){cl.onDesc=+[](){cl.onDesc=nullptr;game.rt[2]=&fourth;};};
  if(fault==8)onCopy=+[](){onSurfaceRelease=+[](IDirect3DSurface9* surface){
   if(surface!=&cl)return;
   onSurfaceRelease=nullptr;cl.onDesc=+[](){cl.onDesc=nullptr;game.clip.right=7;};
  };};
  assert(StretchRectDest(&game,&aux,nullptr,&left,nullptr,0)==S_OK);
  assert(copies==(!fault||fault==4||fault==5||fault>=7?2u:1u)&&bool(ExternalAtomicReplayEpoch)==!fault);
  if(fault>=6)assert(FrameStereoIncomplete&&FrameRightDrawFailed);
  onSurfaceRelease=nullptr;cl.onDesc=nullptr;
  if(!fault)assert(cl.pixels==41&&identity.Same(R7SharedInputIdentity(&aux)));
  cl.desc.Width=left.desc.Width=800;onCopy=nullptr;reset();++cases;
 }
 // Initial physical getter Release can retire Present before either hook
 // admits a new scene/copy proof. Never submit the old call to its successor.
 for(unsigned fill=0;fill<2;++fill){
  reset();create();privateCreate=true;
  onSurfaceRelease=+[](IDirect3DSurface9* p){
   if(p!=&left)return;
   onSurfaceRelease=nullptr;++PresentEpoch;ExternalAtomicReplayEpoch=PresentEpoch;
  };
  const HRESULT hr=fill?ColorFillDest(&game,&aux,nullptr,42):
   StretchRectDest(&game,&left,nullptr,&aux,nullptr,0);
  assert(hr==E_FAIL&&!copies&&!fills&&ExternalAtomicReplayEpoch==PresentEpoch&&!FrameStereoIncomplete);
  assert(!ExternalAtomicCandidates.sceneCopies[0].stock);
  onSurfaceRelease=nullptr;reset();++cases;
 }
 // Explicit copy leases survive only the exact stock/candidate operation.
 // Non-native shared copies, scene-derived snapshots and copies back to
 // the live eye all reject a writer or surface change without replaying stock.
 for(unsigned fault=0;fault<10;++fault){
  reset();using namespace OutRunVR::DinoSidecar;
  create();left.pixels=11;cl.pixels=22;
  const bool scene=fault>=5;privateCreate=scene;
  if(!scene){assert(ColorFillDest(&game,&aux,nullptr,42)==S_OK);}
  if(fault>=7){assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);}
  const unsigned startCopies=copies;
  copyCallbackAt=startCopies+((fault==2||fault==4||fault==6||fault==8)?2u:1u);
  if(fault==0)onCopy=+[](){assert(aux.refs&&cl.refs);};
  if(fault==1||fault==2||fault==5||fault==6||fault==7||fault==8)onCopy=+[](){game.NativeWvp();};
  if(fault==3||fault==4)onCopy=+[](){assert(cl.refs);ExternalAtomicCandidates.eyes[0].color=&cr;};
  if(fault==9)onCopy=+[](){++ExternalAtomicCandidates.sceneCopies[0].id;};
  auto* src=scene&&fault<7?&left:&aux;
  auto* dst=scene&&fault<7?&aux:&left;
  assert(StretchRectDest(&game,src,nullptr,dst,nullptr,0)==S_OK);
  assert(copies==startCopies+(fault==0||fault==2||fault==4||fault==6||fault==8?2u:1u));
  assert(bool(ExternalAtomicReplayEpoch)==(fault==0));
  if(fault==0)assert(left.pixels==42&&cl.pixels==42);
  if(fault==3)assert(cr.pixels==0);
  if(fault==5||fault==6)assert(!ExternalAtomicCandidates.sceneCopies[0].epoch);
  if(fault==1||fault==2||(fault>=5&&fault<=8))assert(game.mesh.vc[256]==77.f);
  ExternalAtomicCandidates.eyes[0].color=&cl;onCopy=nullptr;reset();
  assert(!cl.refs&&!cr.refs&&!aux.refs&&!left.refs);++cases;
 }
 // Canonical color/depth receipt identity must survive later independent
 // sampler proofs, SetTexture, actual raster and cleanup. Duplicate input
 // slots must not resurrect a revoked parent or add a second COM proof.
 for(unsigned fault=0;fault<7;++fault){
  reset();using namespace OutRunVR::DinoSidecar;
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  third.textureParent=fourth.textureParent=true;
  third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&third;game.rt[2]=&fourth;game.depth=TrackedDepthStencil=&auxZ;
  game.samples[0]=&texture;
  HRESULT hr=E_FAIL;bool dirty=false;
  auto clear=[](){game.rt[0]->pixels=31;game.rt[2]->pixels=41;game.depth->pixels=51;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true,false,false,true,0,1.f,0)&&!dirty&&hr==S_OK);
  auto& primary=ExternalAtomicCandidates.sceneCopies[2];
  assert(primary.stock==&third&&primary.stockDepth==&auxZ&&primary.colorValid&&primary.depthTextureEpoch==PresentEpoch);
  game.rt[0]=TrackedRenderTarget=&left;game.rt[2]=nullptr;game.depth=TrackedDepthStencil=&ld;
  game.samples[0]=&thirdTexture;game.samples[1]=&depthTexture;game.samples[20]=&thirdTexture;
  if(fault==1)third.onDesc=+[](){third.onDesc=nullptr;++ExternalAtomicCandidates.sceneCopies[2].id;};
  if(fault==2)auxZ.onDesc=+[](){auxZ.onDesc=nullptr;++ExternalAtomicCandidates.sceneCopies[2].depthSerial;};
  if(fault==3)auxZ.onDesc=+[](){auxZ.onDesc=nullptr;++ExternalAtomicCandidates.sceneCopies[2].id;};
  if(fault==4)game.onSet=+[](){game.onSet=nullptr;++ExternalAtomicCandidates.sceneCopies[2].depthTextureId;};
  if(fault==6)game.onSet=+[](){game.onSet=nullptr;onSurfaceRelease=+[](IDirect3DSurface9* s){
   if(s!=&left)return;
   onSurfaceRelease=nullptr;++ExternalAtomicCandidates.sceneCopies[2].id;
  };};
  const auto colorRefs=primary.mirrorTexture->refs,depthRefs=primary.mirrorDepthTexture->refs;
  unsigned draws=0;auto draw=[&](){
   ++draws;assert(game.samples[0]==primary.mirrorTexture&&game.samples[20]==primary.mirrorTexture&&game.samples[1]==primary.mirrorDepthTexture);
   assert(primary.mirrorTexture->refs==colorRefs+1&&primary.mirrorDepthTexture->refs==depthRefs+1);
   if(fault==5)++primary.depthSerial;
   return S_OK;
  };
  hr=R7ExecuteSceneSamplerDraw(&game,0,draw,dirty);
  assert(hr==(fault?E_FAIL:S_OK)&&!dirty&&draws==unsigned(!fault||fault==5));
  assert(game.samples[0]==&thirdTexture&&game.samples[20]==&thirdTexture&&game.samples[1]==&depthTexture);
  assert(primary.mirrorTexture->refs==colorRefs&&primary.mirrorDepthTexture->refs==depthRefs);
  onSurfaceRelease=nullptr;game.onSet=nullptr;reset();
  assert(!third.refs&&!fourth.refs&&!auxZ.refs&&!thirdTexture.refs&&!depthTexture.refs);++cases;
 }
 // Real scene RTT + INTZ/MRT producer, physical sampler substitution and
 // cleanup, with original writer retirement at each dependent boundary.
 for(unsigned fault=0;fault<8;++fault){
  namespace W=OutRunVR::InternalWvp;
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  third.textureParent=fourth.textureParent=true;
  third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&third;game.rt[2]=&fourth;game.depth=TrackedDepthStencil=&auxZ;
  game.samples[0]=&texture;game.samples[20]=&texture;game.samples[5]=&material;
  HRESULT hr=E_FAIL;bool dirty=false;
  auto clear=[](){game.rt[0]->pixels=31;game.rt[2]->pixels=41;game.depth->pixels=51;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true,false,false,true,0,1.f,0)&&!dirty&&hr==S_OK);
  if(fault==1)game.onSample=+[](){game.onSample=nullptr;W::NoteOriginalWrite();};
  if(fault==2)game.onSet=+[](){if(!InternalStereoPass)return;game.onSet=nullptr;W::NoteOriginalWrite();};
  if(fault==4)game.onViewport=+[](){if(game.rt[0]!=&third||!InternalStereoPass)return;game.onViewport=nullptr;W::NoteOriginalWrite();};
  unsigned privateDraws=0,stockDraws=0;
  auto draw=[&](){
   if(InternalStereoPass){
    ++privateDraws;
    assert(game.rt[0]!=&third&&game.rt[2]!=&fourth&&game.depth!=&auxZ);
    if(fault==3)W::NoteOriginalWrite();
   }else{
    ++stockDraws;
    assert(game.rt[0]==&third&&game.rt[2]==&fourth&&game.depth==&auxZ);
    if(fault==5)W::NoteOriginalWrite();
    if(fault==6)game.onSample=+[](){game.onSample=nullptr;W::NoteOriginalWrite();};
    if(fault==7)game.onScissorRead=+[](){game.onScissorRead=nullptr;W::NoteOriginalWrite();};
   }
   ++game.rt[0]->pixels;return S_OK;
  };
  assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty));
  assert(privateDraws==unsigned(fault!=1&&fault!=2));
  assert(stockDraws==unsigned(fault==0||fault>=5));
  assert(hr==((fault>=1&&fault<=4)?E_FAIL:S_OK)&&dirty==bool(fault));
  assert((ExternalAtomicReplayEpoch==PresentEpoch)==(fault==0));
  assert(game.rt[0]==&third&&game.rt[2]==&fourth&&game.depth==&auxZ);
  assert(game.samples[0]==&texture&&game.samples[20]==&texture&&game.samples[5]==&material);
  game.onSample=nullptr;game.onSet=nullptr;game.onViewport=nullptr;game.onScissorRead=nullptr;
  TrackedDepthStencil=&ld;reset();
  assert(!third.refs&&!fourth.refs&&!auxZ.refs&&!texture.refs&&!material.refs&&!depthTexture.refs);
  ++cases;
 }
 // Actual INTZ/MRT producer must not publish on a silent c64 mutation.
 for(unsigned fault=0;fault<3;++fault){
  reset();IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  privateCreate=true;assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  third.textureParent=fourth.textureParent=true;
  third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&third;game.rt[2]=&fourth;game.depth=TrackedDepthStencil=&auxZ;
  game.samples[0]=&texture;
  HRESULT hr=E_FAIL;bool dirty=false;
  auto clear=[](){game.rt[0]->pixels=31;game.rt[2]->pixels=41;game.depth->pixels=51;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true,false,false,true,0,1.f,0)&&!dirty&&hr==S_OK);
  unsigned stockDraws=0,privateDraws=0;
  auto draw=[&](){
   if(InternalStereoPass){++privateDraws;if(fault==1)game.mesh.vc[256]=99.f;}
   else{++stockDraws;if(fault==2)game.mesh.vc[256]=99.f;}
   return S_OK;
  };
  assert(R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty));
  assert(privateDraws==1&&stockDraws==unsigned(fault!=1));
  assert(dirty==bool(fault)&&bool(ExternalAtomicReplayEpoch)==!fault);
  assert(hr==(fault?E_FAIL:S_OK));
  assert(game.rt[0]==&third&&game.rt[2]==&fourth&&game.depth==&auxZ);
  if(fault)assert(game.mesh.vc[256]==99.f);
  reset();++cases;
 }
 // End-to-end production mesh member -> actual offscreen producer -> actual
 // sampler consumer -> glass -> final native candidate. One physical device.
 // The physical stock boundary must distinguish candidate-only geometry
 // mismatch from a dirty real stock graph or a retired native owner.
 for(unsigned fault=0;fault<6;++fault){
  reset();using namespace OutRunVR::DinoSidecar;
  game.depth=TrackedDepthStencil=&ld;game.rt[0]=TrackedRenderTarget=&left;
  game.clip.left=8;const auto vp=game.vp;const auto clip=game.clip;
  NativeVehicleStockReplay replay{};replay.key={1,0,PresentEpoch,1,7,1};
  R7NativeOmissionTicket ticket{};ticket.owner=&replay;ticket.key=replay.key;ticket.auxiliary=true;
  ticket.inputs.captured=true;ticket.inputs.CaptureRaster(vp,clip);
  if(fault==1||fault==4)++ticket.inputs.scissor[2];
  if(fault==2)--game.clip.right;
  if(fault==3)ticket.inputs.mainDepthAbsent=true;
  if(fault==4)++R7CandidateBoundarySerial;
  if(fault==5)ticket.inputs.rasterCaptured=false;
  R7NativeStockSamplerIdentity identity;
  const bool safe=R7VerifyStockSamplerBoundary(identity,&game,&left,&ld,vp,1,&clip,&ticket);
  assert(safe==(fault!=2));
  assert(ExternalAtomicReplayEpoch==((fault==1||fault==3||fault==5)?0:PresentEpoch));
  assert(game.rt[0]==&left&&game.depth==&ld&&game.clip.right==clip.right-int(fault==2));
  reset();++cases;
 }
 // Final stock RT/Z reference release must not invalidate the original
 // viewport or clip just before an ordered native raster is authorized.
 for(unsigned fault=0;fault<3;++fault){
  reset();game.rt[0]=TrackedRenderTarget=&left;game.depth=TrackedDepthStencil=&ld;
  const auto vp=game.vp;const auto clip=game.clip;
  static unsigned mode;mode=fault;
  onSurfaceRelease=+[](IDirect3DSurface9* surface){if(surface!=&ld)return;onSurfaceRelease=nullptr;
   if(mode==1)--game.vp.Width;
   if(mode==2)--game.clip.right;};
  assert(R7VerifyNativeOuterRestore(&game,&left,&ld,vp,1,&clip)==!fault);
  assert(!onSurfaceRelease);reset();++cases;
 }
 // Merged body/dashboard transparent plans on real private eye attachments.
 // The overlay's far and near glass straddle the body's glass. Verify the
 // actual raw DIP owner, Z write policy, restoration and pair rejection.
 for(bool pbr:{false,true})for(bool split:{false,true})for(unsigned layout=0;layout<3;++layout)
 for(unsigned fault=0;fault<(layout?1u:11u);++fault)for(bool rawCopy:{false,true})for(bool offscreenCopy:{false,true})for(bool depthOnlyCopy:{false,true})for(bool depthTransfer:{false,true})for(bool separateDepth:{false,true}){
  if(!split&&fault>=8)continue;
  if((rawCopy&&(!split||fault||layout))||(offscreenCopy&&!rawCopy)||(depthOnlyCopy&&!offscreenCopy)||(depthTransfer&&!depthOnlyCopy)||(separateDepth&&!depthTransfer))continue;
  reset();using namespace OutRunVR::DinoSidecar;
  orderedOverlayGlass=true;orderedGlassLayout=layout;orderedPbr=pbr;
  GlobalGpu().Init(pbr);GlobalDashboardGpu().Init(pbr);
  R7SubmittedRasterEpoch=R7SubmittedRasterSerial=0;useActualMainSeed=true;
  R7StagedVehicle={};R7NativeCompletedVehicle={};R7NativePublicationInput={};R7NativePublicationRaster={};
  R7StagedVehicleStereo=OutRunVRRenderer::LatchedStereoFrame{};R7StagedVehicleTargets=0;
  orderedRaw=orderedRestoreErrors=0;orderedFailAt=fault==1?4u:fault==2?12u:0u;
  orderedSilentWvpAt=fault==3?5u:0u;
  game.failMeshApply=fault==4?3u:0u;
  NativeVehicleModelEdgesReady=true;NativeVehiclePmtConsumerReady=true;
  game.depth=TrackedDepthStencil=&ld;game.rt[0]=TrackedRenderTarget=&left;
  game.mesh.vc[256]=13.f;game.mesh.decl=&game.fvfDecl;
  ld.pixels=rd.pixels=czl.pixels=czr.pixels=0;
  FrameStereoMetadata={true,7,{{-1.f,0,0,0},{1.f,0,0,0}}};
  ExternalVehicleStageInput input{};
  for(unsigned e=0;e<2;++e)for(unsigned i=0;i<16;++i)nativeEyes[e][i]=i%5==0?1.f:0.f;
  nativeEyes[1][12]=0.06f;
  for(unsigned i=0;i<4;++i)input.world.m[i][i]=input.centerView.m[i][i]=input.centerProjection.m[i][i]=1.f;
  input.centerProjection._34=1.f;input.dashboard={50.f,3000.f,2,true};
  input.bodyGeneration=input.dashboardGeneration=1;input.includeDashboard=true;
  input.nativeFrame=1;input.pose=7;input.player=1;
  input.nativeCurrent=input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept{return true;};
  if(fault==5)input.nativeCurrent=[](const ExternalVehicleStageInput&) noexcept{return orderedRaw<6;};
  if(fault==6)input.nativeCurrent=[](const ExternalVehicleStageInput&) noexcept{return orderedRaw<10;};
  const bool compose=split&&!fault&&!layout;
  if(compose){
   IDirect3DTexture9* out=nullptr;
   assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);texture.usage=1;
   unknown.textureParent=true;unknown.textureId=++R7AuxiliaryCreationId;
   secondTexture.level=&unknown;secondTexture.usage=1;
   if(offscreenCopy){
    third.textureParent=fourth.textureParent=true;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
    thirdTexture.level=&third;fourthTexture.level=&fourth;thirdTexture.usage=fourthTexture.usage=1;
    assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
    if(separateDepth){createSecondStockDepth=true;assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);createSecondStockDepth=false;}
   }
   privateCreate=true;
  }
  NativeVehicleStockReplay replay{};
  assert(BeginNativeVehicleReplacement(&game,input,replay));
  if(fault==7)GlobalDashboardGpu().BreakGlassPlan();
  auto before=game.CaptureMesh();IsolatedStageResult result=IsolatedStageResult::Unavailable;
  if(!split)result=StageExternalVehiclePair(&game,input);
  else{
   replay.model=2;replay.orderedStage=true;replay.stageContext=&input;
   replay.stageBoundary=[](void* ctx,NativeVehicleStockReplay& owner,bool before) noexcept {
    return StageNativeVehicleQueueBoundary(&game,*static_cast<ExternalVehicleStageInput*>(ctx),owner,before);
   };
   unsigned stockBegins=0,stockEnds=0,stockBody=0;
   unsigned passengerPrivate=0,passengerStock=0,hudPrivate=0,hudStock=0;
   {
    ScopedNativeVehicleStockReplay owner(replay);
    auto nativePair=[&](bool hud){
     using namespace OutRunVR::GameSemantic;
     OutRunVR::QuestCockpitV2::passenger=!hud;
     currentCommand=hud?PhysicalDrawCommand{RenderScope::ScreenHud,ProducerToken::OutRunHudText}:PhysicalDrawCommand{};
     game.rt[0]=TrackedRenderTarget=&left;game.depth=TrackedDepthStencil=hud?nullptr:&ld;
     ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
     for(unsigned eye=0;eye<2;++eye){
      auto* live=eye?&right:&left;auto* rt=eye?&unknown:&aux;
      auto* sample=eye?&secondTexture:&texture;
      if(!hud){
       auto produce=[&](){
        assert(StretchRectDest(&game,live,nullptr,rt,nullptr,0)==S_OK);
        RECT region{0,0,100,100};
        assert(ColorFillDest(&game,rt,&region,77)==S_OK&&ExternalAtomicReplayEpoch==PresentEpoch);
       };
       if(offscreenCopy){
        game.rt[0]=live;game.depth=eye?&rd:&ld;
        {InternalPassScope guard;assert(StretchRectDest(&game,live,nullptr,rt,nullptr,0)==S_OK);}
        game.rt[0]=TrackedRenderTarget=&third;game.rt[2]=depthOnlyCopy?nullptr:&fourth;game.depth=TrackedDepthStencil=separateDepth&&eye?&auxZ2:&auxZ;
        if(depthOnlyCopy)game.colorMask=0;
        game.samples[0]=sample;unsigned clears=0;
        auto clear=[&](){++clears;if(!depthOnlyCopy){game.rt[0]->pixels=11;game.rt[2]->pixels=22;}game.depth->pixels=33;return S_OK;};
        {
         InternalPassScope guard;
         assert(R7ExecuteRawCandidateVb(&game,clear,false,false,depthOnlyCopy?6u:7u,true,0,1.f,0)==S_OK&&clears==2);
         if(!depthTransfer){
         RECT crop{0,0,400,300},full{0,0,800,600};
         if(depthOnlyCopy){
          assert(StretchRectDest(&game,rt,&crop,&fourth,&full,0)==S_OK);
          assert(!ExternalAtomicCandidates.sceneCopies[2+eye].colorValid);
         }else assert(StretchRectDest(&game,&fourth,&crop,rt,&full,0)==S_OK);
         RECT region{0,0,100,100};
         assert(ColorFillDest(&game,rt,&region,77)==S_OK&&ExternalAtomicReplayEpoch==PresentEpoch);
         }
        }
        if(depthTransfer){
         auto& old=ExternalAtomicCandidates.sceneCopies[2+eye];
         auto* z=old.mirrorDepth;
         assert(z&&!old.colorValid);
         game.samples[0]=nullptr;
         assert(R7ExecuteAuxiliaryTargetBind(&game,0,[&](){game.rt[0]=rt;return S_OK;},rt,true)==S_OK);
         TrackedRenderTarget=rt;game.colorMask=15;
         assert(R7ExecuteAuxiliaryTargetBind(&game,2,[]{game.rt[2]=&fourth;return S_OK;},&fourth,true)==S_OK);
         auto color=[&](){++clears;game.rt[0]->pixels=77;game.rt[2]->pixels=22;return S_OK;};
         {InternalPassScope guard;assert(R7ExecuteRawCandidateVb(&game,color,false,false,1,true,0,1.f,0)==S_OK);}
         const auto& now=ExternalAtomicCandidates.sceneCopies[eye];
         assert(clears==4&&ExternalAtomicReplayEpoch&&now.mirrorDepth==z&&!old.mirrorDepth&&z->pixels==33);
        }
        assert(ExternalAtomicCandidates.sceneCopies[depthTransfer?eye:2+eye].depthSerial==R7AuxiliaryContentSerial);
        game.samples[0]=nullptr;
        if(separateDepth){
         assert(R7ExecuteAuxiliaryTargetBind(&game,2,[]{game.rt[2]=nullptr;return S_OK;},nullptr,true)==S_OK);
         {InternalPassScope guard;assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,false,[]{game.depth=nullptr;return S_OK;})==S_OK);}
         assert(R7RawSceneDepthHandoffEligible(&game,nullptr)&&TrackedDepthStencil==(eye?&auxZ2:&auxZ)&&!game.depth);
        }
        assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
        TrackedDepthStencil=nullptr;
        if(separateDepth)assert(!R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch);
        if((!depthOnlyCopy||depthTransfer)&&!separateDepth)assert(R7ExecuteAuxiliaryTargetBind(&game,2,[]{game.rt[2]=nullptr;return S_OK;},nullptr,true)==S_OK);
        game.colorMask=15;
        assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
        game.rt[0]=live;TrackedRenderTarget=&left;game.depth=eye?&rd:&ld;TrackedDepthStencil=&ld;
       }else if(rawCopy){
        game.rt[0]=live;game.depth=eye?&rd:&ld;
        InternalPassScope guard;produce();
        assert(game.rt[0]==live&&game.depth==(eye?&rd:&ld));
       }else produce();
      }
      game.samples[0]=game.samples[20]=sample;
      // The actual passenger/HUD stage consumes the transferred depth
      // after physical detachment, without sampling the placeholder.
      if(depthTransfer&&(!hud||separateDepth))game.samples[1]=separateDepth&&eye?&depthTexture2:&depthTexture;
      game.rt[0]=live;game.depth=hud?nullptr:eye?&rd:&ld;
      auto draw=[&](){
       const bool candidate=game.rt[0]==ExternalAtomicCandidates.eyes[eye].color;
       if(candidate){
        ++(hud?hudPrivate:passengerPrivate);
        assert(game.depth==(hud?nullptr:ExternalAtomicCandidates.eyes[eye].depth));
        const auto& receipt=ExternalAtomicCandidates.sceneCopies[eye];
        assert(game.samples[0]==receipt.mirrorTexture&&game.samples[20]==receipt.mirrorTexture);
        assert(receipt.mirror->pixels==77);
        if(depthTransfer&&(!hud||separateDepth))assert(game.samples[1]==receipt.mirrorDepthTexture&&receipt.mirrorDepth->pixels==33);
       }else{
        ++(hud?hudStock:passengerStock);
        assert(game.rt[0]==live&&game.depth==(hud?nullptr:eye?&rd:&ld));
        assert(game.samples[0]==sample&&game.samples[20]==sample);
       }
       ++game.rt[0]->pixels;if(game.depth)++game.depth->pixels;
       return S_OK;
      };
      {InternalPassScope guard;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
      assert(ExternalAtomicReplayEpoch==PresentEpoch&&!replay.openRasterTicket&&game.samples[0]==sample&&game.samples[20]==sample);
      game.samples[0]=game.samples[20]=nullptr;game.samples[1]=nullptr;
      game.rt[0]=&left;game.depth=hud?nullptr:&ld;
     }
     assert(!replay.pendingAuxCount&&!replay.failed);
     OutRunVR::QuestCockpitV2::passenger=false;currentCommand={};
     game.rt[0]=TrackedRenderTarget=&left;game.depth=TrackedDepthStencil=&ld;
    };
    for(unsigned i=0;i<3;++i){
     ExecuteNativeQueueBegin([](){return true;},[&](){++stockBegins;},[](){return true;});
     if(!replay.failed){
      assert(replay.opaqueStaged&&!replay.glassStaged&&orderedRaw==6);
      ScopedNativeVehiclePhysical physical(true);
      for(unsigned eye=0;eye<2;++eye){
       auto* live=eye?&right:&left;auto* z=eye?&rd:&ld;
       game.rt[0]=live;game.depth=z;
       auto never=[](){assert(false);return E_FAIL;};
       R7NativeOmissionTicket ticket{};
       assert(R7ReplayInactiveDraw(&game,eye,live,z,never,false,false,true,&ticket)==R7CandidateSeedResult::Seeded);
       assert(ticket.owner==&replay&&!ticket.auxiliary);
       ++stockBody;R7CompleteNativeStockOmission(ticket,eye,S_OK);
      }
     }else stockBody+=2; // original physical body still owns both eyes
     game.rt[0]=TrackedRenderTarget=&left;game.depth=TrackedDepthStencil=&ld;
     ExecuteNativeQueueEnd([](){return true;},[&](){++stockEnds;});
     if(compose&&i==0){assert(replay.AuxiliaryGap());nativePair(false);}
     // Same-generation private depth and retained live proof changes must
     // cancel the next ordered stage, not rebase the glass pass.
     if(i==0&&fault==8)ExternalAtomicCandidates.eyes[1].depth=&auxZ;
     if(i==0&&fault==9)ExternalAtomicCandidates.provenLiveLeases[1].color=&aux;
    }
    if(compose){assert(replay.AuxiliaryTail());nativePair(true);}
   }
   assert(stockBegins==3&&stockEnds==3&&stockBody==6);
   if(compose)assert(passengerPrivate==2&&passengerStock==2&&hudPrivate==2&&hudStock==2);
   if(fault==10)ExternalAtomicCandidates.eyes[0].color=&aux;
   result=FinishNativeVehicleReplacement(&game,input,replay);
   ExternalAtomicCandidates.eyes[1].depth=&czr;
   ExternalAtomicCandidates.provenLiveLeases[1].color=&right;
   ExternalAtomicCandidates.eyes[0].color=&cl;
   if(!fault)assert(R7StagedVehicleCurrent(&game)&&replay.glassStaged);
   else assert((replay.failed||fault==10)&&!R7StagedVehicleCurrent(&game));
  }
  assert((result==IsolatedStageResult::Complete)==!fault);
  if(!fault){
   assert(orderedRaw==12&&ExternalAtomicReplayEpoch==PresentEpoch&&R7StagedVehicle.present==PresentEpoch);
   const unsigned allTags[]{0,0,1,2,2,2,0,0,1,2,2,2};
   const unsigned allOwners[3][12]{{0,0,1,1,0,1,0,0,1,1,0,1},
     {0,0,1,1,1,0,0,0,1,1,1,0},{0,0,1,0,1,1,0,0,1,0,1,1}};
   const unsigned splitTags[]{0,0,1,0,0,1,2,2,2,2,2,2};
   const unsigned splitOwners[3][12]{{0,0,1,0,0,1,1,0,1,1,0,1},
     {0,0,1,0,0,1,1,1,0,1,1,0},{0,0,1,0,0,1,0,1,1,0,1,1}};
   assert(!std::memcmp(orderedTags,split?splitTags:allTags,sizeof(allTags)));
   assert(!std::memcmp(orderedGlassOwners,split?splitOwners[layout]:allOwners[layout],sizeof(allTags)));
   assert(czl.pixels==3u+unsigned(compose)&&czr.pixels==3u+unsigned(compose)&&ld.pixels==unsigned(compose)&&rd.pixels==unsigned(compose));
   // One saved block per adjacent owner run; native raw replay itself
   // does not use GpuOwner's mesh state blocks.
   assert(game.meshBlocks==(layout?8u:10u)&&game.meshApplies==game.meshBlocks);
  }else {
   assert(!ExternalAtomicReplayEpoch&&!R7StagedVehicle.present);
   if(fault==7)assert(!orderedRaw&&!game.meshBlocks);
   if(fault==8||fault==9)assert(orderedRaw==6);
   if(fault==10)assert(orderedRaw==12);
  }
  assert(game.rt[0]==&left&&game.depth==&ld&&!InternalStereoPass);
  assert(GlobalGpu().RefsBalanced()&&GlobalDashboardGpu().RefsBalanced()&&!game.fvfDecl.refs);
  if(fault!=3&&fault!=4)assert(game.CaptureMesh().Same(before));
  orderedOverlayGlass=false;orderedGlassLayout=0;orderedSilentWvpAt=orderedFailAt=0;
  R7StagedVehicle={};R7NativeCompletedVehicle={};reset();++cases;
 }
 // Reject forged run identity/order before any physical state capture.
 for(unsigned fault=0;fault<8;++fault){
  reset();using namespace OutRunVR::DinoSidecar;
  orderedOverlayGlass=true;GlobalGpu().Init(false);GlobalDashboardGpu().Init(false);
  D3DMATRIX world{},view{},projection{};
  for(unsigned i=0;i<4;++i)world.m[i][i]=view.m[i][i]=projection.m[i][i]=1.f;
  projection._34=1.f;DashboardTelemetry telemetry{50.f,3000.f,2,true};
  std::array<GlassDepthItem,MaxGroups*2u> plan{};unsigned count=0;
  assert(GlobalGpu().CollectIsolatedGlass(world,view,projection,telemetry,0,0,plan.data(),plan.size(),count)&&count==1);
  assert(GlobalDashboardGpu().CollectIsolatedGlass(world,view,projection,telemetry,0,0,plan.data(),plan.size(),count)&&count==3);
  SortGlassBackToFront(plan.data(),count);
  assert(plan[0].index==MaxGroups+1&&plan[1].index==2&&plan[2].index==MaxGroups+2);
  GlassDepthItem items[2]{plan[0],plan[2]};
  IsolatedGlassRun run{items,1,MaxGroups};
  if(fault==0)run.base=0;
  if(fault==1)items[0].index=MaxGroups; // opaque mesh
  if(fault==2)items[0].index=MaxGroups*2;
  if(fault==3)items[0].viewZ+=1.f;
  if(fault==4){items[1]=items[0];run.count=2;}
  if(fault==5)run.count=0;
  if(fault==6)run.items=nullptr;
  if(fault==7){std::swap(items[0],items[1]);run.count=2;}
  IsolatedEyeRaster raster{nullptr,[](void*) noexcept{return true;},[](void*) noexcept{return true;},
   [](void*,UINT,UINT,void*,IsolatedEyeRaster::MaterialCheck) noexcept->HRESULT{assert(false);return E_FAIL;}};
  auto r=GlobalDashboardGpu().DrawNativeScene(&game,world,view,projection,telemetry,0,1,7,0,&raster,
    IsolatedMeshPass::GlassOnly,nullptr,&run);
  assert(!r.isolatedEyeComplete&&!game.meshBlocks&&!r.receipt.possiblySubmitted);
  assert(GlobalGpu().RefsBalanced()&&GlobalDashboardGpu().RefsBalanced());
  orderedOverlayGlass=false;reset();++cases;
 }
 // Real GpuOwner + R7 private whole-vehicle stage, including c64
 // StateBlock, material proof and final RT restoration faults (fixed-function and PBR).
 for(bool usePbr:{false,true})for(unsigned fault=0;fault<12;++fault){
  reset();using namespace OutRunVR::DinoSidecar;
  orderedPbr=usePbr;GlobalGpu().Init(usePbr);GlobalDashboardGpu().Init(usePbr);
  R7SubmittedRasterEpoch=R7SubmittedRasterSerial=0;useActualMainSeed=true;
  R7StagedVehicle={};R7NativeCompletedVehicle={};R7NativePublicationInput={};R7NativePublicationRaster={};
  R7StagedVehicleStereo=OutRunVRRenderer::LatchedStereoFrame{};R7StagedVehicleTargets=0;orderedRaw=orderedRestoreErrors=orderedFailAt=0;
  orderedSilentWvpAt=fault==10?1u:fault==11?5u:0u;
  NativeVehicleModelEdgesReady=true;NativeVehiclePmtConsumerReady=true;
  game.depth=TrackedDepthStencil=&ld;game.rt[0]=TrackedRenderTarget=&left;
  game.mesh.vc[256]=13.f;game.mesh.decl=&game.fvfDecl;
  FrameStereoMetadata={true,7,{{-1.f,0,0,0},{1.f,0,0,0}}};
  ExternalVehicleStageInput input{};
  for(unsigned e=0;e<2;++e)for(unsigned i=0;i<16;++i)nativeEyes[e][i]=i%5==0?1.f:0.f;
  nativeEyes[1][12]=0.06f;
  for(unsigned i=0;i<4;++i)input.world.m[i][i]=input.centerView.m[i][i]=input.centerProjection.m[i][i]=1.f;
  input.centerProjection._34=1.f;input.dashboard={50.f,3000.f,2,true};
  input.bodyGeneration=input.dashboardGeneration=1;input.includeDashboard=true;
  input.nativeFrame=1;input.pose=7;input.player=1;
  input.nativeCurrent=input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept{return true;};
  NativeVehicleStockReplay replay{};
  assert(BeginNativeVehicleReplacement(&game,input,replay));
  if(fault==1)game.writerCapture=1;
  if(fault==2)game.writerApply=1;
  if(fault==3)game.writerRelease=1;
  if(fault==4)game.silentApply=2;
  if(fault==5)game.silentRelease=1;
  if(fault==6||fault==7){
   game.onAttachmentBind=fault==6?+[](unsigned slot,IDirect3DSurface9* s){
    if(slot==0&&s==&left&&orderedRaw){game.onAttachmentBind=nullptr;game.NativeWvp();}
   }:+[](unsigned slot,IDirect3DSurface9* s){
    if(slot==0&&s==&left&&orderedRaw){game.onAttachmentBind=nullptr;game.mesh.vc[256]=99.f;}
   };
  }
  if(fault==8)game.onSample=+[](){
   if(!game.meshBlocks||!orderedRaw||game.rt[0]!=&cl)return;
   game.onSample=nullptr;game.NativeWvp();
  };
  if(fault==9)input.nativeCurrent=[](const ExternalVehicleStageInput&) noexcept {
   if(R7VehicleStageInFlight)game.mesh.vc[256]=99.f;
   return true;
  };
  const auto before=game.CaptureMesh();
  const auto result=StageExternalVehiclePair(&game,input);
  assert(result==(fault==0?IsolatedStageResult::Complete:fault==6?IsolatedStageResult::Unavailable:IsolatedStageResult::DirtyRestore));
  assert(orderedRestoreErrors==unsigned(fault!=0&&fault!=6));
  assert(bool(ExternalAtomicReplayEpoch)==(fault==0));
  assert(game.mesh.vc[256]==(fault==0?13.f:fault<=3||fault==6||fault==8?77.f:99.f));
  auto recovered=game.CaptureMesh();recovered.p.vc[256]=before.p.vc[256];
  assert(recovered.Same(before)&&game.rt[0]==&left&&game.depth==&ld&&!InternalStereoPass);
  assert(GlobalGpu().RefsBalanced()&&GlobalDashboardGpu().RefsBalanced()&&!game.fvfDecl.refs);
  if(fault==1||fault==9)assert(!orderedRaw&&!game.meshApplies);
  if(fault==8)assert(orderedRaw==1&&!game.meshApplies);
  if(fault==10)assert(orderedRaw==2&&!game.meshApplies);
  if(fault==11)assert(orderedRaw==5&&game.meshApplies==1);
  game.onAttachmentBind=nullptr;orderedSilentWvpAt=0;R7StagedVehicle={};R7NativeCompletedVehicle={};reset();++cases;
 }
 for(bool usePbr:{false,true})for(unsigned fault=0;fault<88;++fault){
  reset();using namespace OutRunVR::DinoSidecar;using namespace OutRunVR::GameSemantic;
  // A new fixture frame must not inherit the previous sealed copy serial.
  R7SubmittedRasterEpoch=R7SubmittedRasterSerial=0;
  const bool standaloneScene=fault>=64;
  const bool twoIntz=fault>=40&&!standaloneScene;
  const unsigned transportMode=standaloneScene?0:twoIntz?(fault==42?1u:0u):fault>=25?fault-18:fault>=15&&fault<=20?fault-14:0;
  const unsigned drawFault=fault>=15?0:fault;
  const bool depthFault=(fault>=43&&fault<=46)||(fault>=65&&fault<=67)||(fault>=69&&fault<=71)||fault==73||fault==75||fault==76||fault==78||fault==79||fault==83||fault==84||fault==85||fault==87;
  const unsigned finishFault=fault>=22&&fault<=24?fault-21:0;
  orderedPbr=usePbr;GlobalGpu().Init(usePbr);GlobalDashboardGpu().Init(usePbr);
  game.mesh.freq={3,4};game.mesh.sample[0][D3DSAMP_MINFILTER]=99;
  game.mesh.raster[D3DRS_ZWRITEENABLE]=88;game.mesh.vc[0]=17.f;game.mesh.pc[0]=19.f;
  game.mesh.decl=&game.fvfDecl;game.failMeshApply=drawFault==6?6u:0u;
  useActualMainSeed=true;R7StagedVehicle={};R7NativeCompletedVehicle={};R7NativePublicationInput={};R7NativePublicationRaster={};
  R7StagedVehicleStereo=OutRunVRRenderer::LatchedStereoFrame{};R7StagedVehicleTargets=0;orderedRaw=orderedRestoreErrors=0;orderedFailAt=drawFault==4?9u:drawFault==5?10u:0u;
  NativeVehicleModelEdgesReady=true;NativeVehiclePmtConsumerReady=true;
  game.depth=TrackedDepthStencil=&ld;game.rt[0]=TrackedRenderTarget=&left;
  ld.pixels=rd.pixels=czl.pixels=czr.pixels=0;
  FrameStereoMetadata={true,7,{{-1.f,0,0,0},{1.f,0,0,0}}};
  ExternalVehicleStageInput input{};
  for(unsigned e=0;e<2;++e)for(unsigned i=0;i<16;++i)nativeEyes[e][i]=i%5==0?1.f:0.f;
  nativeEyes[1][12]=0.06f;
  for(unsigned i=0;i<4;++i)input.world.m[i][i]=input.centerView.m[i][i]=input.centerProjection.m[i][i]=1.f;
  input.centerProjection._34=1.f;input.dashboard={50.f,3000.f,2,true};
  input.bodyGeneration=input.dashboardGeneration=1;input.includeDashboard=true;
  input.nativeFrame=1;input.pose=7;input.player=1;
  input.nativeCurrent=input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept{return true;};
  if(transportMode==15||transportMode==16)input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {
   if(transportFault==15)game.mesh.vc[256]=99.f;
   if(transportFault==16)game.NativeWvp();
   return true;
  };
  if(finishFault==1)input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {
   if(R7NativeFinishInFlight)game.NativeWvp();
   return true;
  };
  if(finishFault==2)input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {
   if(R7NativeFinishInFlight)game.mesh.vc[256]=99.f;
   return true;
  };
  if(finishFault==3)input.publishCurrent=[](const ExternalVehicleStageInput&) noexcept {
   return !R7NativeFinishInFlight;
  };
  NativeVehicleStockReplay replay{};
  assert(BeginNativeVehicleReplacement(&game,input,replay));
  replay.model=2;replay.orderedStage=true;replay.stageContext=&input;
  replay.stageBoundary=[](void* ctx,NativeVehicleStockReplay& owner,bool before) noexcept {
   return StageNativeVehicleQueueBoundary(&game,*static_cast<ExternalVehicleStageInput*>(ctx),owner,before);
  };
  IDirect3DTexture9* out=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&out,nullptr)==S_OK);
  if(standaloneScene&&fault<82){depthTagged=true;auxZ.desc.Usage=auxZ2.desc.Usage=D3DUSAGE_DEPTHSTENCIL;auxZ.desc.Format=auxZ2.desc.Format=D3DFMT_D24S8;}
  else assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK);
  if(twoIntz||fault>=82){
   createSecondStockDepth=true;
   assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,D3DUSAGE_DEPTHSTENCIL,R7SampleableDepthFormat,0,&out,nullptr)==S_OK&&out==&depthTexture2);
   createSecondStockDepth=false;depthOnlyRt.id=++R7AuxiliaryCreationId;
  }
  privateCreate=true;
  unknown.textureParent=third.textureParent=fourth.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;fourth.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;fourthTexture.level=&fourth;
  secondTexture.usage=thirdTexture.usage=fourthTexture.usage=1;
  unsigned stock=0,mirrored=0,consumers=0,bodyStock=0,depthStock=0,depthPrivate=0;
  unsigned passengerPrivate=0,passengerStock=0,hudPrivate=0,hudStock=0;
  bool dirty=false;HRESULT hr=E_FAIL;
  {
   ScopedNativeVehicleStockReplay owner(replay);
   auto restoreMain=[](){game.rt[0]=TrackedRenderTarget=&left;game.depth=TrackedDepthStencil=&ld;};
   auto body=[&](){
    restoreMain();currentCommand={};replay.OpenAtBoundary(true);
    if(!replay.failed){
     ScopedNativeVehiclePhysical physical(true);
     for(unsigned eye=0;eye<2;++eye){
      auto* live=eye?&right:&left;auto* z=eye?&rd:&ld;
      game.rt[0]=live;game.depth=z;
      auto never=[](){assert(false);return E_FAIL;};
      R7NativeOmissionTicket ticket{};
      assert(R7ReplayInactiveDraw(&game,eye,live,z,never,false,false,true,&ticket)==R7CandidateSeedResult::Seeded);
      assert(ticket.owner==&replay&&!ticket.auxiliary);++bodyStock;
      R7CompleteNativeStockOmission(ticket,eye,S_OK);
     }
    }
    restoreMain();replay.CloseAtBoundary(true);
   };
   // Exercise the actual physical raw owner, not synthetic FIFO receipts.
   // The passenger has real main-scene depth; the post-glass HUD has no Z.
   auto nativePair=[&](bool hud){
    OutRunVR::QuestCockpitV2::passenger=!hud;
    currentCommand=hud?PhysicalDrawCommand{RenderScope::ScreenHud,ProducerToken::OutRunHudText}:PhysicalDrawCommand{};
    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
    // Positive and transport-only faults go through the real outer
    // eye-owner clip service and physical RT switch/restore. Keep the
    // deliberately mismatched raw negative cases independently injectable.
    const bool upper=!drawFault;
    const RECT clip{16,0,784,600};const D3DVIEWPORT9 vp{};
    game.rt[0]=TrackedRenderTarget=&left;game.depth=TrackedDepthStencil=hud?nullptr:&ld;
    game.vp=vp;game.clip=clip;
    R7NativeOuterRasterScope outer(upper);
    if(upper)assert(outer.Active()&&outer.CaptureClip(&game,vp)&&!replay.Ready());
    for(unsigned eye=0;eye<2;++eye){
     if(hud&&eye&&drawFault==13)break;
     const bool depthless=hud&&!(eye&&drawFault==10);
     TrackedDepthStencil=depthless?nullptr:&ld;
     if(upper&&eye){
      InternalPassScope guard;
      assert(SetRenderTargetHook.stdcall<HRESULT>(&game,0,&right)==S_OK);
      assert(SetDepthStencilSurfaceHook.stdcall<HRESULT>(&game,depthless?nullptr:&rd)==S_OK);
      assert(game.SetViewport(&vp)==S_OK&&outer.ApplyClip(&game,&right,depthless?nullptr:&rd,vp));
     }else{
      game.rt[0]=eye?&right:&left;game.depth=depthless?nullptr:eye?&rd:&ld;
      game.vp=vp;game.clip=clip;
     }
     if(!hud&&eye&&drawFault==7)--game.clip.right;
     if(!hud&&eye&&drawFault==8)game.vp.MinZ=0.25f;
     if(hud&&eye&&drawFault==9)--game.vp.Width;
     auto draw=[&](){
      if(InternalStereoPass){
       assert(game.rt[0]==ExternalAtomicCandidates.eyes[eye].color);
       assert(game.depth==(depthless?nullptr:ExternalAtomicCandidates.eyes[eye].depth));
       ++(hud?hudPrivate:passengerPrivate);
       if((hud&&eye&&drawFault==11)||(!hud&&!eye&&drawFault==14))return E_FAIL;
      }else{
       assert(game.rt[0]==(eye?&right:&left));
       assert(game.depth==(depthless?nullptr:eye?&rd:&ld));
       ++(hud?hudStock:passengerStock);
      }
      game.rt[0]->pixels+=hud?10u:1u;
      if(!hud&&game.depth)++game.depth->pixels;
      if(hud&&eye&&drawFault==12&&!InternalStereoPass)--game.clip.right;
      return S_OK;
     };
     assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);
     if(!hud)assert(game.depth==(eye?&rd:&ld));
     else if(depthless)assert(!game.depth);
    }
    if(upper){
     InternalPassScope guard;
     assert(SetRenderTargetHook.stdcall<HRESULT>(&game,0,&left)==S_OK);
     assert(SetDepthStencilSurfaceHook.stdcall<HRESULT>(&game,hud?nullptr:&ld)==S_OK);
     assert(game.SetViewport(&vp)==S_OK&&outer.ApplyClip(&game,&left,hud?nullptr:&ld,vp));
     outer.Complete(true,&game,&left,hud?nullptr:&ld,vp);
     assert(!replay.outerRasterScopes&&!replay.failed);
    }
    OutRunVR::QuestCockpitV2::passenger=false;
    currentCommand={};game.vp={};game.clip={};restoreMain();
   };
   const auto stockBefore=game.CaptureMesh();
   body();assert(replay.AuxiliaryGap()&&orderedRaw==8&&game.CaptureMesh().Same(stockBefore));
   assert(game.meshBlocks==4&&game.meshApplies==4&&GlobalGpu().RefsBalanced()&&GlobalDashboardGpu().RefsBalanced());
   // Exercise a real native shared producer before either eye has
   // scene color. Its outputs are consumed by both private eyes, then
   // overwritten by the later eye-specific graph without stale credit.
   if(!standaloneScene&&(fault==40||fault>=47)){
    const bool standalone=fault>=47&&fault<=49;
    auto* sharedZ=standalone?&firstSharedZ:&auxZ2;
    if(standalone){sharedZ->desc.Usage=D3DUSAGE_DEPTHSTENCIL;sharedZ->desc.Format=fault==48?D3DFMT_D16:D3DFMT_D24S8;depthTagged=true;}
    currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
    game.rt[0]=TrackedRenderTarget=&third;game.depth=TrackedDepthStencil=nullptr;
    if(fault>=52){
     if(fault==52)assert(SetDepthStencilSurfaceDest(&game,sharedZ)==S_OK);
     assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
     assert(SetRenderTargetDest(&game,2,&aux)==S_OK);
     if(fault>=53)assert(SetDepthStencilSurfaceDest(&game,sharedZ)==S_OK);
     assert(!R7RawSceneDepthPending.device&&R7AuxiliaryFill.firstIndependentOrigin);
    }else{
    {
     InternalPassScope raw;
     assert(SetDepthStencilSurfaceDest(&game,sharedZ)==S_OK);
     assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
     if(fault==48){assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
      assert(SetRenderTargetDest(&game,0,&aux)==S_OK);
      assert(SetDepthStencilSurfaceDest(&game,sharedZ)==S_OK);
      assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);}
     assert(SetRenderTargetDest(&game,2,&aux)==S_OK);
    }
    assert(R7RawSceneDepthPending.firstIndependent&&ExternalAtomicReplayEpoch);
    assert(R7RawSceneDepthPending.freshStandaloneDepth==standalone);
    assert(SetRenderTargetDest(&game,2,&aux)==S_OK);
    assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
    assert(SetDepthStencilSurfaceDest(&game,sharedZ)==S_OK);
    if(fault==51){InternalPassScope raw;assert(SetRenderTargetDest(&game,0,&third)==S_OK);
     assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);assert(SetDepthStencilSurfaceDest(&game,sharedZ)==S_OK);}
    if(fault==51){assert(SetRenderTargetDest(&game,0,&third)==S_OK);}
    }
    if(fault>=49){assert(SetRenderTargetDest(&game,0,&third)==S_OK);
     assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
     assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
     assert(SetDepthStencilSurfaceDest(&game,sharedZ)==S_OK);}
    assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.rawFirstIndependent&&!R7AuxiliaryFill.samplerIndependent);
    unsigned sharedClears=0,sharedDraws=0,sharedConsumers=0;
    auto clear=[&](){++sharedClears;return S_OK;};
    if(fault>=49){
     if(fault==50||fault>=52){HRESULT result=E_FAIL;assert(R7TryRawIndependentRaster(&game,clear,6,true,0,1.f,0,result,false)&&result==S_OK);}
     else{InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,6,true)==S_OK);}
     game.colorMask=0;game.mesh.raster[D3DRS_COLORWRITEENABLE2]=0;
     {ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
      auto depthDraw=[&](){++sharedDraws;return S_OK;};
      if(fault>=50){HRESULT result=E_FAIL;assert(R7TryNormalIndependentDepthDraw(&game,depthDraw,result)&&result==S_OK);}
      else{InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,depthDraw)==S_OK);}}
     assert(R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent&&R7AuxiliaryFill.depth==sharedZ);
     if(fault>=62){
      if(fault==63){InternalPassScope raw;assert(SetRenderTargetDest(&game,0,&third)==S_OK);
       assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);}
      assert(SetRenderTargetDest(&game,0,&third)==S_OK);
      assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
      if(fault==63){InternalPassScope raw;assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
       assert(SetRenderTargetDest(&game,2,&aux)==S_OK);}
      assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
      assert(SetRenderTargetDest(&game,2,&aux)==S_OK);
      assert(R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent&&R7AuxiliaryFill.depth==sharedZ);
     }
     if(fault>=60){
      if(fault==61){InternalPassScope raw;assert(SetRenderTargetDest(&game,1,nullptr)==S_OK);
       assert(SetDepthStencilSurfaceDest(&game,sharedZ)==S_OK);}
      assert(SetRenderTargetDest(&game,1,nullptr)==S_OK);
      assert(SetDepthStencilSurfaceDest(&game,sharedZ)==S_OK);
      assert(R7AuxiliaryFill.Current()&&!R7AuxiliaryFill.samplerIndependent&&R7AuxiliaryFill.depth==sharedZ);
     }
     game.colorMask=15;game.mesh.raster[D3DRS_COLORWRITEENABLE2]=15;
     {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,1,true)==S_OK);}
    }else{InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,fault==48?3:7,true)==S_OK);}
    {
     ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
     auto draw=[&](){++sharedDraws;return S_OK;};
     if(fault>=52){HRESULT result=E_FAIL;assert(R7TryNormalIndependentDepthDraw(&game,draw,result)&&result==S_OK);}
     else{InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,draw)==S_OK);}
    }
    if(fault>=54){
     fourth.pixels=61;aux.pixels=62;sharedZ->pixels=71;
     if(fault>=56){
      if(fault==57){InternalPassScope raw;
       assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
       assert(SetRenderTargetDest(&game,2,&aux)==S_OK);
       assert(SetDepthStencilSurfaceDest(&game,sharedZ)==S_OK);}
      assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
      assert(SetRenderTargetDest(&game,2,&aux)==S_OK);
      assert(SetDepthStencilSurfaceDest(&game,sharedZ)==S_OK);
      assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&R7AuxiliaryFill.depth==sharedZ);
      if(fault==57){InternalPassScope raw;assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);}
      assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
      assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&!R7AuxiliaryFill.depth&&!R7AuxiliaryFill.depthFlags);
     }
     if(fault==55||fault==57){InternalPassScope raw;assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);}
     assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
     assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.firstIndependentColorRetained&&
      !R7AuxiliaryFill.samplerIndependent&&R7AuxiliaryFill.independentDepth==&auxZ&&!R7AuxiliaryFill.depth);
     if(fault>=58){
      if(fault%2){InternalPassScope raw;assert(SetRenderTargetDest(&game,1,nullptr)==S_OK);
       assert(SetRenderTargetDest(&game,2,&aux)==S_OK);assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);}
      assert(SetRenderTargetDest(&game,1,nullptr)==S_OK);
      assert(SetRenderTargetDest(&game,2,&aux)==S_OK);
      assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
      assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.firstIndependentColorRetained&&!R7AuxiliaryFill.depth);
     }
     auto newZ=[&](){++sharedClears;auxZ.pixels=72;return S_OK;};
     HRESULT result=E_FAIL;
     assert(R7TryNormalFirstIndependentRaster(&game,newZ,result,false,6,true,0,1.f,0)&&result==S_OK);
     assert(R7AuxiliaryFill.Current()&&R7AuxiliaryFill.samplerIndependent&&R7AuxiliaryFill.depth==&auxZ&&
      fourth.pixels==61&&aux.pixels==62&&sharedZ->pixels==71&&auxZ.pixels==72);
     ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::IndexedUP,{4,0,12,1,101,24}});
     auto draw=[&](){++sharedDraws;return S_OK;};
     assert(R7TryNormalIndependentDepthDraw(&game,draw,result)&&result==S_OK);
     assert(replay.sharedAuxiliary==6);
    }
    assert(sharedClears==(fault>=54?3u:fault>=49?2u:1u)&&sharedDraws==(fault>=54?3u:fault>=49?2u:1u)&&replay.sharedAuxiliary==(fault>=54?6u:fault>=49?4u:2u));
    assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
    {InternalPassScope raw;assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);}
    assert(SetRenderTargetDest(&game,0,&left)==S_OK);
    assert(R7SharedInputIdentity(&fourth).Valid()&&R7SharedInputIdentity(&aux).Valid());
    restoreMain();AuxRenderTargetActive[1]=false;
    if(standalone){assert(!firstSharedZ.refs);depthTagged=false;}
    game.samples[0]=&fourthTexture;game.samples[20]=&texture;
    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
    for(unsigned eye=0;eye<2;++eye){
     auto* live=eye?&right:&left;auto* z=eye?&rd:&ld;
     game.rt[0]=live;game.depth=z;
     auto consume=[&](){++sharedConsumers;assert(game.samples[0]==&fourthTexture&&game.samples[20]==&texture);return S_OK;};
     R7NativeOmissionTicket ticket{};
     assert(R7ReplayInactiveDraw(&game,eye,live,z,consume,false,false,true,&ticket)==R7CandidateSeedResult::Seeded);
     R7CompleteNativeStockOmission(ticket,eye,S_OK);
    }
    assert(sharedConsumers==2&&!replay.pendingAuxCount&&!replay.failed&&ExternalAtomicReplayEpoch);
    for(auto& sample:game.samples)sample=nullptr;
    restoreMain();
   }
   // Native producer uploads a new original WVP between ordered phases.
   // The glass phase must capture its own physical baseline, not opaque's.
   if(fault==21)game.NativeWvp();
   for(unsigned eye=0;eye<2;++eye){
    if(eye&&drawFault==1)break;
    currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
    const bool taggedSecond=fault>=82;
    auto* live=eye?&right:&left;auto* source=eye?&unknown:&aux;
    for(auto& sample:game.samples)sample=nullptr;
    game.depth=TrackedDepthStencil=nullptr;
    if(!twoIntz||!eye)assert(StretchRectDest(&game,live,nullptr,source,nullptr,0)==S_OK);
    if(twoIntz&&!eye)assert(StretchRectDest(&game,&right,nullptr,&unknown,nullptr,0)==S_OK);
    assert(ExternalAtomicReplayEpoch);
    if(twoIntz&&!eye){
     // Both color domains exist before the first native depth graph.
     // The real raw RT0/MRT/Z sequence selects the sampled left domain,
     // not whichever registry entry was most recently created.
     game.rt[0]=TrackedRenderTarget=&depthOnlyRt;game.rt[2]=nullptr;AuxRenderTargetActive[1]=false;
     game.depth=TrackedDepthStencil=nullptr;game.samples[0]=&texture;
     {
      InternalPassScope raw;
      if(fault==41)assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
      assert(SetRenderTargetDest(&game,0,&third)==S_OK);
      assert(R7RawSceneDepthPending.firstFresh&&R7RawSceneDepthPending.sceneIndex%2==0&&ExternalAtomicReplayEpoch);
      assert(SetRenderTargetDest(&game,2,&fourth)==S_OK);
      if(fault!=41)assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
     }
     assert(R7RawSceneDepthPending.firstFresh&&ExternalAtomicReplayEpoch);
     assert(SetRenderTargetDest(&game,2,&fourth)==S_OK);
     assert(SetDepthStencilSurfaceDest(&game,&auxZ)==S_OK);
     assert(SetRenderTargetDest(&game,0,&third)==S_OK);
     assert(!R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch);
    }else{
     game.rt[0]=TrackedRenderTarget=&third;game.rt[2]=&fourth;
     if(standaloneScene){
      game.depth=TrackedDepthStencil=nullptr;AuxRenderTargetActive[1]=true;
      game.samples[0]=eye?&secondTexture:&texture;
      auto* newZ=eye?&auxZ2:&auxZ;
      if(eye&&fault>=74&&fault<=76){
       // Real raw/normal depthless RT graph switches; an old output
       // remains live until a later verified full clear, never on bind.
       const auto& old0=ExternalAtomicCandidates.sceneCopies[2];
       const auto& old2=ExternalAtomicCandidates.sceneCopies[4];
       const auto s0=old0.serial,s2=old2.serial;
       if(fault==75)game.samples[20]=&fourthTexture;
       {InternalPassScope raw;assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);}
       if(fault!=75)assert(R7RawSceneDepthPending.switchingEyeOutputs&&ExternalAtomicReplayEpoch);
       assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
       if(fault==75){
        assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7RawSceneDepthPending.device);
        game.samples[20]=nullptr;
        assert(SetRenderTargetDest(&game,0,&left)==S_OK);
        restoreMain();break;
       }
       assert(!R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch&&!game.rt[2]);
       {InternalPassScope raw;assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);}
       assert(R7RawSceneDepthPending.switchingEyeOutputs&&ExternalAtomicReplayEpoch);
       if(fault==76)onShadowReplace=+[](){++fourth.textureId;};
       assert(SetRenderTargetDest(&game,0,&fourth)==S_OK);
       if(fault==76){
        assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7RawSceneDepthPending.device);
        assert(SetRenderTargetDest(&game,0,&left)==S_OK);
        restoreMain();break;
       }
       {InternalPassScope raw;assert(SetRenderTargetDest(&game,0,&third)==S_OK);}
       assert(R7RawSceneDepthPending.switchingEyeOutputs&&ExternalAtomicReplayEpoch);
       assert(SetRenderTargetDest(&game,0,&third)==S_OK);
       {InternalPassScope raw;assert(SetRenderTargetDest(&game,2,&fourth)==S_OK);}
       assert(R7RawSceneDepthPending.switchingEyeOutputs&&ExternalAtomicReplayEpoch);
       assert(SetRenderTargetDest(&game,2,&fourth)==S_OK);
       assert(!R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch&&old0.colorValid&&old2.colorValid&&
        old0.serial==s0&&old2.serial==s2&&old0.mirror->pixels==32&&old2.mirror->pixels==42);
      }
      if(eye&&fault>=77){
       // A new opposite-eye output graph has no pixels on bind.
       // Use two previously unseen tagged stock RTTs with real parents.
       fifth.textureParent=sixth.textureParent=true;
       fifth.textureId=++R7AuxiliaryCreationId;sixth.textureId=++R7AuxiliaryCreationId;
       fifth.desc=third.desc;sixth.desc=fourth.desc;
       fifthTexture.level=&fifth;sixthTexture.level=&sixth;
       fifthTexture.usage=sixthTexture.usage=D3DUSAGE_RENDERTARGET;
       const auto& old0=ExternalAtomicCandidates.sceneCopies[2];
       const auto& old2=ExternalAtomicCandidates.sceneCopies[4];
       const auto serial0=old0.serial,serial2=old2.serial;
       if(fault>=81){
        const auto binds=game.depthBinds;
        {InternalPassScope raw;
         if(fault>=86){
          assert(SetDepthStencilSurfaceDest(&game,newZ)==S_OK);
          assert(R7RawSceneDepthPending.switchingEyeOutputs&&ExternalAtomicReplayEpoch);
          assert(SetRenderTargetDest(&game,2,&sixth)==S_OK);
         }else{
          assert(SetRenderTargetDest(&game,2,&sixth)==S_OK);
          if(fault==83)game.samples[20]=&depthTexture2;
          assert(SetDepthStencilSurfaceDest(&game,newZ)==S_OK);
         }
         if(fault!=83){
          assert(R7RawSceneDepthPending.switchingEyeOutputs&&ExternalAtomicReplayEpoch);
          assert(R7RawSceneDepthPending.freshStandaloneDepth==!taggedSecond);
          assert(SetRenderTargetDest(&game,0,&fifth)==S_OK);
         }
        }
        assert(game.depthBinds==binds+1);
        if(fault==84)onShadowReplace=+[](){++auxZ2.depthTextureId;};
        if(fault==85)onShadowReplace=+[](){auxZ2.desc.MultiSampleQuality=1;};
        if(fault==81){
         assert(SetRenderTargetDest(&game,0,&fifth)==S_OK);
         assert(SetRenderTargetDest(&game,2,&sixth)==S_OK);
         assert(SetDepthStencilSurfaceDest(&game,newZ)==S_OK);
        }else{
         assert(SetDepthStencilSurfaceDest(&game,newZ)==S_OK);
         if(fault==82||fault>=86){
          assert(SetRenderTargetDest(&game,2,&sixth)==S_OK);
          assert(SetRenderTargetDest(&game,0,&fifth)==S_OK);
         }
        }
        if(fault>=83&&fault<=85){
         assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7RawSceneDepthPending.device);
         game.samples[20]=nullptr;
         assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
         assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
         assert(SetRenderTargetDest(&game,0,&left)==S_OK);
         restoreMain();break;
        }
        assert(!R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch&&TrackedDepthStencil==newZ&&
         old0.serial==serial0&&old2.serial==serial2&&old0.mirror->pixels==32&&old2.mirror->pixels==42);
        for(const auto& c:ExternalAtomicCandidates.sceneCopies)assert(c.stock!=&fifth&&c.stock!=&sixth);
       }else{
       if(fault==78)game.samples[20]=&sixthTexture;
       {InternalPassScope raw;assert(SetRenderTargetDest(&game,2,&sixth)==S_OK);
        if(fault==80){
         assert(SetRenderTargetDest(&game,0,&fifth)==S_OK);
         assert(SetRenderTargetDest(&game,0,&third)==S_OK);
         assert(SetRenderTargetDest(&game,0,&fifth)==S_OK);
        }
       }
       if(fault!=78)assert(R7RawSceneDepthPending.switchingEyeOutputs&&ExternalAtomicReplayEpoch);
       assert(SetRenderTargetDest(&game,2,&sixth)==S_OK);
       if(fault!=78){
        if(fault!=80){InternalPassScope raw;assert(SetRenderTargetDest(&game,0,&fifth)==S_OK);}
        assert(R7RawSceneDepthPending.switchingEyeOutputs&&ExternalAtomicReplayEpoch);
        if(fault==79)onShadowReplace=+[](){++fifth.textureId;};
        assert(SetRenderTargetDest(&game,0,&fifth)==S_OK);
       }
       if(fault==78||fault==79){
        assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7RawSceneDepthPending.device);
        game.samples[20]=nullptr;
        assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
        assert(SetRenderTargetDest(&game,0,&left)==S_OK);
        restoreMain();break;
       }
       assert(!R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch&&
        old0.colorValid&&old2.colorValid&&old0.serial==serial0&&old2.serial==serial2&&
        old0.mirror->pixels==32&&old2.mirror->pixels==42);
       for(const auto& c:ExternalAtomicCandidates.sceneCopies)assert(c.stock!=&fifth&&c.stock!=&sixth);
       }
      }
      // The new Z bind must not overwrite the previous eye's still
      // live color graph. Only a detached current-eye sampler may
      // identify the second eye before its full seed.
      if(eye&&fault>=81){assert(game.depth==newZ&&TrackedDepthStencil==newZ);}
      else if(!eye||fault>=68){
       const auto binds=game.depthBinds;
       if(fault==65)depthTagged=false; // unproved DISCARD/retention
       if(eye&&fault==69)game.samples[20]=&thirdTexture;
       if(eye&&fault==70)game.samples[0]=nullptr;
       const auto& prior=ExternalAtomicCandidates.sceneCopies[2];
       const auto& priorMrt=ExternalAtomicCandidates.sceneCopies[4];
       const auto priorSerial=prior.serial,priorMrtSerial=priorMrt.serial;
       {InternalPassScope raw;assert(SetDepthStencilSurfaceDest(&game,newZ)==S_OK);}
       assert(game.depthBinds==binds+1&&game.depth==newZ);
       if(fault!=65&&!(eye&&(fault==69||fault==70))){
        assert((taggedSecond?R7RawSceneDepthPending.freshDepthId!=0:R7RawSceneDepthPending.freshStandaloneDepth)&&ExternalAtomicReplayEpoch);
        assert(R7RawSceneDepthPending.retainedEyeOutputs==bool(taggedSecond||(eye&&fault<77)));
        if(fault==66||(eye&&fault==71))onShadowReplace=+[](){depthTagged=false;};
       }
       assert(SetDepthStencilSurfaceDest(&game,newZ)==S_OK);
       if(fault==65||fault==66||(eye&&fault>=69&&fault<=71)){
        assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7RawSceneDepthPending.device);
        assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
        assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
        assert(SetRenderTargetDest(&game,0,&left)==S_OK);
        restoreMain();break;
       }
       assert(!R7RawSceneDepthPending.device&&TrackedDepthStencil==newZ&&ExternalAtomicReplayEpoch);
       if(eye)assert(prior.colorValid&&priorMrt.colorValid&&prior.epoch==PresentEpoch&&
          priorMrt.epoch==PresentEpoch&&prior.serial==priorSerial&&priorMrt.serial==priorMrtSerial&&
          prior.mirror->pixels==32&&priorMrt.mirror->pixels==42);
      }else game.depth=TrackedDepthStencil=newZ;
     }else game.depth=TrackedDepthStencil=&auxZ;
    }
    game.samples[0]=eye?&secondTexture:&texture;
    auto clear=[](){game.rt[0]->pixels=31;game.rt[2]->pixels=41;game.depth->pixels=51;return S_OK;};
    if(eye&&fault==87){
     unsigned partialCalls=0;
     auto partial=[&](){++partialCalls;game.depth->pixels=51;return S_OK;};
     {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,partial,false,false,2,true)==S_OK);}
     assert(partialCalls==1&&!ExternalAtomicReplayEpoch&&!R7AuxiliaryFill.deferredClear);
     assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
     assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
     assert(SetRenderTargetDest(&game,0,&left)==S_OK);
     restoreMain();break;
    }
    if(twoIntz){InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,clear,false,false,7,true)==S_OK);}
    else assert(R7TrySceneAuxiliaryRaster(&game,clear,true,hr,dirty,7,true,false,false,true,0,1.0f,0)&&!dirty&&hr==S_OK);
    auto& primary=ExternalAtomicCandidates.sceneCopies[2+eye];
    auto& secondary=ExternalAtomicCandidates.sceneCopies[4+eye];
    assert((standaloneScene&&!taggedSecond?(!primary.depthTextureEpoch&&primary.depthSerial&&primary.stockDepth==(eye?&auxZ2:&auxZ)):primary.depthTextureEpoch==PresentEpoch)&&secondary.colorValid);
    if(eye&&(fault==77||fault>=80))assert(primary.stock==&fifth&&secondary.stock==&sixth&&primary.mirror->pixels==31&&secondary.mirror->pixels==41);
    ScopedNativeAuxiliaryRasterShape shape({NativeAuxiliaryRasterKind::Indexed,{4,0,0,12,0,1}});
    auto shadow=[&](){
     if(game.rt[0]==primary.mirror){++mirrored;assert(game.rt[2]==secondary.mirror&&game.depth==primary.mirrorDepth);}
     else ++stock;
     ++game.rt[0]->pixels;++game.rt[2]->pixels;++game.depth->pixels;return S_OK;};
    if(twoIntz){InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,shadow)==S_OK);}
    else assert(R7TrySceneAuxiliaryRaster(&game,shadow,false,hr,dirty)&&!dirty&&hr==S_OK);
    if(twoIntz){
     for(auto& sample:game.samples)sample=nullptr;
     AuxRenderTargetActive[1]=true;
     {
      InternalPassScope raw;
      assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
      assert(SetRenderTargetDest(&game,0,&depthOnlyRt)==S_OK);
     }
     assert(R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch);
     if(fault==41){ // adopt the entire color graph before raw Z attachment
      assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
      assert(SetRenderTargetDest(&game,0,&depthOnlyRt)==S_OK);
     }
     if(eye&&fault==43)++auxZ2.depthTextureId;
     if(eye&&fault==44)game.samples[20]=&depthTexture2;
     const auto oldBinds=game.depthBinds;
     {
      InternalPassScope raw;
      assert(SetDepthStencilSurfaceDest(&game,&auxZ2)==S_OK);
     }
     assert(game.depthBinds==oldBinds+1);
     if(eye&&(fault==43||fault==44)){
      assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7RawSceneDepthPending.device);
      game.samples[20]=nullptr;
      assert(SetDepthStencilSurfaceDest(&game,&auxZ2)==S_OK);
      assert(SetRenderTargetDest(&game,0,&depthOnlyRt)==S_OK);
      assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
      assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
      assert(SetRenderTargetDest(&game,0,&left)==S_OK);
      restoreMain();break;
     }
     assert(R7RawSceneDepthPending.freshDepthId&&ExternalAtomicReplayEpoch);
     if(fault!=41)assert(SetRenderTargetDest(&game,0,&depthOnlyRt)==S_OK);
     if(eye&&fault==45)onShadowReplace=+[](){game.samples[20]=&depthTexture2;};
     assert(SetDepthStencilSurfaceDest(&game,&auxZ2)==S_OK);
     if(eye&&fault==45){
      assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7RawSceneDepthPending.device);
      game.samples[20]=nullptr;
      assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
      assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
      assert(SetRenderTargetDest(&game,0,&left)==S_OK);
      restoreMain();break;
     }
     assert(!R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch);
     game.samples[0]=&depthTexture;
     game.colorMask=0;game.mesh.raster[D3DRS_COLORWRITEENABLE2]=0;
     unsigned seedCalls=0;
     auto seed=[&](){++seedCalls;game.depth->pixels=71;return S_OK;};
     {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,seed,false,false,eye&&fault==46?2u:6u,true)==S_OK);}
     if(eye&&fault==46){
      assert(seedCalls==1&&!ExternalAtomicReplayEpoch);
      game.samples[0]=nullptr;
      assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
      assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
      assert(SetRenderTargetDest(&game,0,&left)==S_OK);
      game.colorMask=stockBefore.colorMask;restoreMain();break;
     }
     assert(seedCalls==2);
     auto& depthOnly=ExternalAtomicCandidates.sceneCopies[6+eye];
     assert(depthOnly.stock==&depthOnlyRt&&!depthOnly.colorValid&&depthOnly.stockDepth==&auxZ2&&
       depthOnly.depthTextureEpoch==PresentEpoch&&depthOnly.mirrorDepth->pixels==71&&ExternalAtomicReplayEpoch);
     auto depthDraw=[&](){
      if(game.depth==&auxZ2){++depthStock;assert(game.samples[0]==&depthTexture);}
      else{++depthPrivate;assert(game.depth==depthOnly.mirrorDepth&&game.samples[0]==primary.mirrorDepthTexture&&game.rt[2]==secondary.mirror);}
      ++game.depth->pixels;return S_OK;};
     {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,depthDraw)==S_OK);}
     assert(depthOnly.mirrorDepth->pixels==72&&primary.mirrorDepth->pixels==52&&ExternalAtomicReplayEpoch);
     if(eye){
      const auto& priorDepth=ExternalAtomicCandidates.sceneCopies[6];
      const auto& priorPrimary=ExternalAtomicCandidates.sceneCopies[2];
      assert(!priorDepth.depthTextureEpoch&&!priorDepth.depthSerial&&priorDepth.mirrorDepth->pixels==72);
      assert(!priorPrimary.depthTextureEpoch&&!priorPrimary.depthSerial&&priorPrimary.mirrorDepth->pixels==52);
      assert(priorDepth.mirrorDepth!=depthOnly.mirrorDepth&&priorPrimary.mirrorDepth!=primary.mirrorDepth);
     }
     game.samples[0]=nullptr;
     {InternalPassScope raw;assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);}
     assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
     assert(!R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch);
     assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
     assert(SetRenderTargetDest(&game,0,&left)==S_OK);
     restoreMain();game.rt[0]=live;game.depth=eye?&rd:&ld;
     game.colorMask=stockBefore.colorMask;game.mesh.raster[D3DRS_COLORWRITEENABLE2]=stockBefore.p.raster[D3DRS_COLORWRITEENABLE2];
     game.samples[0]=&thirdTexture;game.samples[1]=&depthTexture;game.samples[2]=&fourthTexture;game.samples[3]=&depthTexture2;game.samples[20]=&thirdTexture;
    }else{
    if(standaloneScene){
     auto* oldZ=eye?&auxZ2:&auxZ;
     auto* privateZ=primary.mirrorDepth;
     for(auto& sample:game.samples)sample=nullptr;
     const auto binds=game.depthBinds;
     if(fault==67)depthTagged=false;
     {InternalPassScope raw;assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);}
     assert(game.depthBinds==binds+1&&game.depth==nullptr);
     if(fault==67){
      assert(!ExternalAtomicReplayEpoch&&replay.failed&&!R7RawSceneDepthPending.device);
      assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
      assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
      assert(SetRenderTargetDest(&game,0,&left)==S_OK);
      restoreMain();break;
     }
     assert(R7RawSceneDepthPending.device&&primary.depthSerial);
     assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
     assert(!R7RawSceneDepthPending.device&&!TrackedDepthStencil&&ExternalAtomicReplayEpoch&&
       (taggedSecond?(primary.depthSerial&&primary.depthTextureEpoch==PresentEpoch):(!primary.depthSerial&&!primary.depthTextureEpoch))&&primary.stockDepth==oldZ&&primary.mirrorDepth==privateZ);
     if(fault>=72&&fault<81){
      // Same-eye full depth reseed across a different stock surface.
      // Both color receipts and the original private Z allocation survive.
      auto* replacement=eye?&auxZ:&firstSharedZ;
      replacement->desc=oldZ->desc;
      game.samples[0]=eye?&secondTexture:&texture;
      AuxRenderTargetActive[1]=true;
      const auto allocs=game.depthCreates;
      const auto colorPixels=primary.mirror->pixels,mrtPixels=secondary.mirror->pixels;
      {InternalPassScope raw;assert(SetDepthStencilSurfaceDest(&game,replacement)==S_OK);}
      assert(R7RawSceneDepthPending.retainedEyeOutputs&&R7RawSceneDepthPending.freshStandaloneDepth);
      assert(SetDepthStencilSurfaceDest(&game,replacement)==S_OK);
      assert(!R7RawSceneDepthPending.device&&ExternalAtomicReplayEpoch&&
          !primary.depthSerial&&primary.stockDepth==oldZ&&primary.mirrorDepth==privateZ);
      unsigned clearCalls=0;
      auto reseed=[&](){++clearCalls;game.depth->pixels=52;return S_OK;};
      if(fault==73){
       {InternalPassScope raw;assert(R7ExecuteRawCandidateVb(&game,reseed,false,false,2,true)==S_OK);}
       assert(clearCalls==1&&!ExternalAtomicReplayEpoch);
       assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
       assert(SetRenderTargetDest(&game,2,nullptr)==S_OK);
       assert(SetRenderTargetDest(&game,0,&left)==S_OK);
       restoreMain();break;
      }
      assert(R7TrySceneAuxiliaryRaster(&game,reseed,true,hr,dirty,6,true,false,false,true,0,1.0f,0)&&!dirty&&hr==S_OK);
      assert(clearCalls==2&&game.depthCreates==allocs&&primary.stockDepth==replacement&&
          primary.mirrorDepth==privateZ&&primary.depthSerial&&primary.mirrorDepth->pixels==52&&
          primary.mirror->pixels==colorPixels&&secondary.mirror->pixels==mrtPixels);
      for(auto& sample:game.samples)sample=nullptr;
      {InternalPassScope raw;assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);}
      assert(SetDepthStencilSurfaceDest(&game,nullptr)==S_OK);
      assert(!R7RawSceneDepthPending.device&&!primary.depthSerial&&ExternalAtomicReplayEpoch);
     }
    }else{
     assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,[]{game.depth=nullptr;return S_OK;})==S_OK);
     TrackedDepthStencil=nullptr;
    }
    assert(R7ExecuteAuxiliaryTargetBind(&game,2,[]{game.rt[2]=nullptr;return S_OK;},nullptr,true)==S_OK);
    assert(R7ExecuteAuxiliaryTargetBind(&game,0,[&](){game.rt[0]=source;return S_OK;},source,true)==S_OK);
    TrackedRenderTarget=source;
    game.samples[0]=eye&&(fault==77||fault>=80)?&fifthTexture:&thirdTexture;game.samples[1]=taggedSecond?(eye?&depthTexture2:&depthTexture):standaloneScene?nullptr:&depthTexture;game.samples[2]=eye&&(fault==77||fault>=80)?&sixthTexture:&fourthTexture;game.samples[20]=game.samples[0];
    auto nextClear=[](){game.rt[0]->pixels=61;return S_OK;};
    assert(R7TrySceneAuxiliaryRaster(&game,nextClear,true,hr,dirty,1,true,false,false,true,61)&&!dirty&&hr==S_OK);
    assert(R7ExecuteAuxiliaryTargetBind(&game,0,[]{game.rt[0]=&left;return S_OK;},&left,true)==S_OK);
    restoreMain();game.rt[0]=live;game.depth=eye?&rd:&ld;
    }
    if(eye&&drawFault==2)game.samples[2]=nullptr;
    if(eye&&drawFault==3)game.failSet=game.sets+1;
    const auto colorRefs=primary.mirrorTexture->refs,depthRefs=standaloneScene&&!taggedSecond?0:primary.mirrorDepthTexture->refs;
    auto consume=[&](){
     ++consumers;assert(game.samples[0]==primary.mirrorTexture&&game.samples[1]==primary.mirrorDepthTexture);
     assert(game.samples[20]==primary.mirrorTexture&&game.rt[0]==ExternalAtomicCandidates.eyes[eye].color);
     // Two color slots share ONE retained proof, depth has its own.
     assert(primary.mirrorTexture->refs==colorRefs+1&&((standaloneScene&&!taggedSecond)||primary.mirrorDepthTexture->refs==depthRefs+1));
     assert(primary.mirrorDepth->pixels==52);
     if(twoIntz){const auto& d=ExternalAtomicCandidates.sceneCopies[6+eye];
      assert(game.samples[3]==d.mirrorDepthTexture&&d.mirrorDepth->pixels==72);}
     game.rt[0]->pixels=90+eye;return S_OK;
    };
    R7NativeOmissionTicket ticket{};
    const auto result=R7ReplayInactiveDraw(&game,eye,live,eye?&rd:&ld,consume,false,false,true,&ticket);
    assert(primary.mirrorTexture->refs==colorRefs&&((standaloneScene&&!taggedSecond)||primary.mirrorDepthTexture->refs==depthRefs));
    if(eye&&drawFault==3){assert(result!=R7CandidateSeedResult::Seeded&&!ExternalAtomicReplayEpoch);break;}
    assert(result==R7CandidateSeedResult::Seeded);
    assert(game.samples[0]==(eye&&(fault==77||fault>=80)?&fifthTexture:&thirdTexture)&&game.samples[1]==(taggedSecond?(eye?&depthTexture2:&depthTexture):standaloneScene?nullptr:&depthTexture));
    R7CompleteNativeStockOmission(ticket,eye,S_OK);
    restoreMain();
    if(!ExternalAtomicReplayEpoch)break;
   }
   for(auto& sample:game.samples)sample=nullptr;
   restoreMain();
   if(ExternalAtomicReplayEpoch&&!replay.failed&&!replay.pendingAuxCount)nativePair(false);
   body();body();
   if(ExternalAtomicReplayEpoch&&!replay.failed&&replay.AuxiliaryTail())nativePair(true);
  }
  const auto result=FinishNativeVehicleReplacement(&game,input,replay);
  if(fault==21||finishFault==1)assert(game.mesh.vc[256]==77.f);
  if(finishFault==2)assert(game.mesh.vc[256]==99.f);
  assert(result==(drawFault==6||finishFault==2?IsolatedStageResult::DirtyRestore:drawFault||finishFault||depthFault?IsolatedStageResult::Unavailable:IsolatedStageResult::Complete));
  assert(R7StagedVehicleCurrent(&game)==(!drawFault&&!finishFault&&!depthFault)&&orderedRestoreErrors==unsigned(drawFault==6||finishFault==2));
  assert(GlobalGpu().RefsBalanced()&&GlobalDashboardGpu().RefsBalanced()&&!game.fvfDecl.refs);
  if(!depthFault&&(!drawFault||(drawFault>=4&&drawFault<=6)|| (drawFault>=9&&drawFault<=13)))
   assert(game.meshBlocks==unsigned(drawFault==4?5:6)&&game.meshApplies==game.meshBlocks);
  if(drawFault==7||drawFault==8||drawFault==14)
   assert(game.meshBlocks==4&&game.meshApplies==4&&passengerStock==2&&!hudStock);
  if(drawFault>=9&&drawFault<=13)assert(passengerStock==2&&passengerPrivate==2&&hudStock==(drawFault==13?1u:2u));
  assert(game.rt[0]==&left&&game.depth==&ld&&!game.rt[2]&&!InternalStereoPass);
  if(!drawFault&&!depthFault){
   const unsigned order[]{0,0,1,1,0,0,1,1,2,2};
   assert(orderedRaw==10&&!std::memcmp(orderedTags,order,sizeof(order)));
   assert(bodyStock==6&&stock==2&&mirrored==2&&consumers==2);
   if(twoIntz)assert(depthStock==2&&depthPrivate==2);
   assert(passengerPrivate==2&&passengerStock==2&&hudPrivate==2&&hudStock==2);
   assert(cl.pixels==102&&cr.pixels==103&&czl.pixels==5&&czr.pixels==5);
   assert(left.pixels==11&&right.pixels==11&&ld.pixels==1&&rd.pixels==1);
  }else assert(!ExternalAtomicReplayEpoch);
  // The SAME physical device now executes the actual two-eye copy,
  // EVENT, pre-Present stock reserve and shared descriptor writer.
  IDirect3DSurface9 output[2]{},reserveOutput[2]{};Event event{},reserveEvent{};reserveEvent.index=1;
  DirectTransportSlots={};ActiveDirectTransportSlot=0;DirectTransportResourcesReady=true;DirectTransportGeneration=4;
  for(unsigned i=0;i<2;++i){
   auto& slot=DirectTransportSlots[i];auto* dst=i?reserveOutput:output;
   slot.leftSurface=&dst[0];slot.rightSurface=&dst[1];slot.fence=i?&reserveEvent:&event;
   slot.leftHandle=&dst[0];slot.rightHandle=&dst[1];
  }
  testRing={};testRing.clientPid=123;testRing.reserved0=RenderFrameRunGeneration;
  transportFault=transportMode;transportIssues=transportPolls=descriptorCalls=0;ticks=0;
  const auto copyStart=copies;
  auto& slot=DirectTransportSlots[0];
  if(transportMode==7||transportMode==8||transportMode==9||transportMode==18||transportMode==19){
   copyCallbackAt=copyStart+(transportMode==9||transportMode==18||transportMode==19?3:1);
   if(transportMode==7||transportMode==19)onCopy=+[](){game.NativeWvp();};
   if(transportMode==8)onCopy=+[](){game.mesh.vc[256]=99.f;};
   if(transportMode==9||transportMode==18)onCopy=+[](){game.rt[2]=&third;};
  }
  if(transportMode==17||transportMode==18)DirectTransportSlots[1].atomicCopyQuarantined=true;
  auto transferResult=R7TransferStagedVehicle(&game,slot,&left,&right,D3DTEXF_NONE);
  if(drawFault||finishFault||depthFault){
   assert(!transferResult.handled&&copies==copyStart&&!slot.producerPending&&!ExternalAtomicReplayEpoch);
  }else if(transportMode==8||transportMode==15){
   // A silent stock constant mutation invalidates the shared raster.
   assert(transferResult.handled&&FAILED(transferResult.hr)&&FrameStereoIncomplete&&!ExternalAtomicReplayEpoch);
   assert(copies==copyStart+unsigned(transportMode==8)&&!slot.published&&!testRing.slots[2].frameId);
  }else if(transportMode==16){
   // A newer recorded writer before either copy is a clean stock route.
   assert(!transferResult.handled&&copies==copyStart&&!ExternalAtomicReplayEpoch&&!FrameStereoIncomplete);
   assert(game.mesh.vc[256]==77.f&&!testRing.slots[2].frameId);
  }else if(transportMode==7){
   // First private copy retired: overwrite BOTH destination eyes with stock.
   assert(transferResult.handled&&transferResult.hr==S_OK&&copies==copyStart+3);
   assert(!slot.nativeVehicle.Same(slot.nativeVehicle)&&!ExternalAtomicReplayEpoch);
   assert(output[0].pixels==11&&output[1].pixels==11&&transportIssues==1);
   slot.frameId=slot.pendingFrameId=71;slot.producerPending=true;
   const auto primary=R7CaptureAtomicPresent(71);
   assert(R7PublishAtomicPairOrStock(&game,primary,{},7,42)&&slot.published);
  }else{
   assert(transferResult.handled&&transferResult.hr==S_OK&&copies==copyStart+2);
   slot.frameId=slot.pendingFrameId=71;slot.producerPending=true;
   auto primary=R7CaptureAtomicPresent(71);
   if(transportMode==17)game.NativeWvp();
   auto reserve=R7PrepareAtomicPresentFallback(&game,primary);
   if(transportMode==9||transportMode==11||transportMode==18){
    assert(!reserve&&FrameStereoIncomplete&&!ExternalAtomicReplayEpoch);
    assert(!R7PublishAtomicPairOrStock(&game,primary,reserve,7,42)&&!slot.published&&!testRing.slots[2].frameId);
   }else if(transportMode==17){
    assert(primary&&!reserve&&!primary.nativeVehicle.Same(primary.nativeVehicle)&&transportIssues==2&&copies==copyStart+4);
    assert(output[0].pixels==11&&output[1].pixels==11);
    assert(R7PublishAtomicPairOrStock(&game,primary,reserve,7,42)&&slot.published);
   }else{
   assert(primary&&reserve&&transportIssues==2&&copies==copyStart+4);
   // No descriptor is advertised before the producer fences complete.
   assert(!slot.published&&!DirectTransportSlots[1].published&&!testRing.slots[2].frameId);
   assert(output[0].pixels==102&&output[1].pixels==103);
   assert(reserveOutput[0].pixels==11&&reserveOutput[1].pixels==11);
   const bool published=R7PublishAtomicPairOrStock(&game,primary,reserve,7,42);
   const bool sharedRetired=transportMode==4||transportMode==6;
   assert(published==!sharedRetired);
   assert(slot.published==(!transportMode));
   assert(DirectTransportSlots[1].published==(!sharedRetired&&transportMode!=0));
   const auto& desc=testRing.slots[2];
   if(published){
    assert(desc.frameId==71&&desc.sourcePoseSequence==7&&
        (desc.flags&OutRunVR::RenderFrameDirectGpuTransport)&&
        desc.reserved[OutRunVR::RenderFrameDirectSlotIndex]==(transportMode?1u:0u));
   }else assert(!desc.frameId);
   }
  }
  assert(!event.refs&&!reserveEvent.refs&&!output[0].refs&&!output[1].refs&&!reserveOutput[0].refs&&!reserveOutput[1].refs);
  transportFault=0;onCopy=nullptr;DirectTransportSlots={};
  R7StagedVehicle={};R7NativeCompletedVehicle={};currentCommand={};reset();++cases;
 }
 // Reuse the actual sparse MRT producer without allocating new surfaces.
 // Corrupt either retained endpoint before replay or from the stock draw.
 for(unsigned endpoint=0;endpoint<2;++endpoint)for(unsigned fault=0;fault<5;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&unknown;game.rt[1]=&third;game.samples[0]=&texture;
  bool dirty=false;HRESULT hr=E_FAIL;unsigned draws=0;
  auto seed=[&](){++draws;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,seed,true,hr,dirty,1,true)&&!dirty&&draws==2);
  auto& c=ExternalAtomicCandidates.sceneCopies[endpoint?4:2];
  assert(c.stock==(endpoint?&third:&unknown)&&c.mirrorTexture);
  auto* parent=c.mirrorTexture;auto* surface=c.mirror;
  const auto allocations=privateAlloc;
  if(fault==1)parent->wrongDevice=true;
  if(fault==2)parent->level=&aux;
  if(fault==3)parent->count=2;
  draws=0;
  auto draw=[&](){++draws;if(fault==4&&!InternalStereoPass)++surface->desc.Format;return S_OK;};
  const bool handled=R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty);
  if(!handled)assert(draw()==S_OK);
  assert(!dirty&&privateAlloc==allocations&&game.rt[0]==&unknown&&game.rt[1]==&third);
  assert(draws==(fault>=1&&fault<=3?1u:2u));
  assert((ExternalAtomicReplayEpoch==PresentEpoch)==(fault==0));
  if(!fault){
   game.rt[0]=TrackedRenderTarget=&left;game.rt[1]=nullptr;game.samples[0]=endpoint?&thirdTexture:&secondTexture;
   unsigned sampled=0;auto consumer=[&](){++sampled;assert(game.samples[0]==parent);return S_OK;};
   assert(R7ExecuteSceneSamplerDraw(&game,0,consumer,dirty)==S_OK&&!dirty&&sampled==1);
  }
  reset();++cases;
 }
 // Actual retained MRT owner: a reset inside the first private AddRef
 // may not acquire the following borrowed texture references or replay.
 for(unsigned fault=0;fault<2;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  unknown.textureParent=third.textureParent=true;
  unknown.textureId=++R7AuxiliaryCreationId;third.textureId=++R7AuxiliaryCreationId;
  secondTexture.level=&unknown;thirdTexture.level=&third;secondTexture.usage=thirdTexture.usage=1;
  game.rt[0]=TrackedRenderTarget=&unknown;game.rt[1]=&third;game.samples[0]=&texture;
  bool dirty=false;HRESULT hr=E_FAIL;unsigned draws=0;
  auto draw=[&](){++draws;return S_OK;};
  assert(R7TrySceneAuxiliaryRaster(&game,draw,true,hr,dirty,1,true)&&!dirty&&draws==2);
  auto& c=ExternalAtomicCandidates.sceneCopies[4];
  assert(c.stock==&third&&c.mirror);
  if(fault)c.mirror->onAdd=+[](){++ExternalAtomicCandidates.generation;};
  draws=0;dirty=false;hr=E_FAIL;
  const bool handled=R7TrySceneAuxiliaryRaster(&game,draw,false,hr,dirty);
  assert(handled&&draws==(fault?0u:2u));
  if(fault)assert(dirty&&hr==E_FAIL);
  reset();++cases;
 }
 // An early capture callback must not start another isolated producer.
 for(unsigned fault=0;fault<4;++fault){
  reset();IDirect3DTexture9* first=nullptr;
  assert(R7AuxiliaryTextureCreateDest(&game,800,600,1,1,1,0,&first,nullptr)==S_OK);
  texture.usage=1;privateCreate=true;
  assert(StretchRectDest(&game,&left,nullptr,&aux,nullptr,0)==S_OK);
  game.rt[0]=TrackedRenderTarget=&aux;game.samples[0]=&texture;
  bool dirty=false;HRESULT hr=E_FAIL;unsigned draws=0;
  auto draw=[&](){++draws;return S_OK;};
  // Capture starts before the first graph read; a nested candidate may
  // neither raster nor release the original reservation.
  static unsigned mode;mode=fault;
  game.onScissorRead=+[](){
   game.onScissorRead=nullptr;
   assert(ExternalAtomicCandidates.sceneTransferInFlight);
   if(mode==1){
    bool nestedDirty=false;HRESULT nestedHr=E_FAIL;
    auto nested=[](){assert(false);return S_OK;};
    assert(!R7TrySceneAuxiliaryRaster(&game,nested,true,nestedHr,nestedDirty,1,true));
    assert(ExternalAtomicCandidates.sceneTransferInFlight);
   }
   if(mode==2){++ExternalAtomicCandidates.generation;ExternalAtomicCandidates.sceneTransferInFlight=true;}
  };
  if(fault==3)game.onSample=+[](){
   game.onSample=nullptr;
   game.mesh.vc[64*4]+=1.0f; // a bypassed writer, no serial change
  };
  const bool handled=R7TrySceneAuxiliaryRaster(&game,draw,true,hr,dirty,1,true);
  if(!fault){assert(handled&&!dirty&&draws==2&&hr==S_OK&&!ExternalAtomicCandidates.sceneTransferInFlight);}
  if(fault==1){assert(!draws&&!ExternalAtomicReplayEpoch&&!ExternalAtomicCandidates.sceneTransferInFlight);}
  if(fault==2){assert(handled&&dirty&&!draws&&hr==E_FAIL&&ExternalAtomicCandidates.sceneTransferInFlight);}
  if(fault==3)assert(handled&&dirty&&!draws&&hr==E_FAIL&&!ExternalAtomicReplayEpoch&&
      !ExternalAtomicCandidates.sceneTransferInFlight);
  reset();++cases;
 }
 // General Clear, both physical bind helpers, and outer witness capture
 // reserve before the first driver callback. A nested candidate must not
 // certify pixels or clear the surrounding scope.
 for(unsigned route=0;route<4;++route)for(unsigned fault=0;fault<2;++fault){
  reset();create();game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=nullptr;
  assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,[]{return S_OK;})==S_OK);
  assert(R7AuxiliaryFill.Current());
  static bool nested; nested=fault!=0;
  game.onScissorRead=+[](){
   game.onScissorRead=nullptr;
   assert(ExternalAtomicCandidates.sceneTransferInFlight);
   if(nested){
    bool dirty=false;HRESULT result=E_FAIL;
    auto draw=[](){assert(false);return S_OK;};
    assert(!R7TrySceneAuxiliaryRaster(&game,draw,true,result,dirty,1,true));
    assert(ExternalAtomicCandidates.sceneTransferInFlight);
   }
  };
  unsigned calls=0;
  auto stock=[&](){++calls;return S_OK;};
  if(route==0)assert(R7ExecuteAuxiliaryClear(&game,0,nullptr,1,stock)==S_OK);
  if(route==1)assert(R7ExecuteAuxiliaryTargetBind(&game,0,stock,&aux,true)==S_OK);
  if(route==2)assert(R7ExecuteAuxiliaryDepthBind(&game,nullptr,true,stock)==S_OK);
  if(route==3){
   R7IndependentStockRaster witness;
   witness.Capture(&game,[]{return true;});
   assert(witness.CandidateEvidenceMissing()==bool(fault));
  }
  assert(calls==unsigned(route!=3));
  assert(!ExternalAtomicCandidates.sceneTransferInFlight);
  assert((ExternalAtomicReplayEpoch==PresentEpoch)==!fault);
  if(fault)assert(!R7AuxiliaryFill.Current());
  reset();++cases;
 }
 std::cout<<"R7_AUXILIARY_FILL_PROVENANCE_PASS "<<cases<<"\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
 p=Path(tmp)
 mesh_headers=r'''#include "../ipc/protocol.hpp"
#include "../d3d9/internal_wvp_write.hpp"
#include "external_car_texture_alias.hpp"
#include "external_car_pbr_constants.hpp"
#include "external_car_draw_order.hpp"
#include "external_car_ac_glass_face.hpp"
#include "external_car_pbr_eye_math.hpp"
#include "external_car_pbr_normal_math.hpp"
#include "external_car_stereo_retry.hpp"
#include "dino_external_original_car_gate.hpp"
'''
 (p/"test.cpp").write_text(mesh_headers+native_types+semantic+stub+seal+native_semantics+admission_support+s[a:b]+explicit_hooks+unmirrored+actual_admission+main_stub+main_replay+ordered_support+raw_replay+transport_support+rt_hook+cases)
 subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-I",str(Path("src/vr/game").resolve()),str(p/"test.cpp"),"-o",str(p/"test")],check=True)
 subprocess.run([str(p/"test")],check=True)