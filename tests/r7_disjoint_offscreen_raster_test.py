#!/usr/bin/env python3
"""Compile the actual R7 auxiliary raster admission with fake D3D attachments."""
from pathlib import Path
import subprocess, tempfile
s=Path("src/vr/d3d9/stereo_renderer_r7.inc").read_text()
a=s.index("bool R7NativeNonBodyCommand(")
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

b=s.index("// Replay one physical draw",a)
g=s.index("        template<class Current>\n        bool R7VerifyAuxiliaryOutputGraph(",s.index("// Physical output identity is independent"))
graph=s[g:s.index("        // Clear is clipped by BOTH",g)]
depth=s[s.index("HRESULT __stdcall SetDepthStencilSurfaceDest("):s.index("HRESULT __stdcall QueryIssueDest(")]
binding=s[s.index("struct R7SceneBindingProof {"):s.index("// A full bound Clear may survive")]
readback=s[s.index("HRESULT __stdcall CandidateReadbackDest("):s.index("HRESULT __stdcall UpdateSurfaceDest(")]
scene_start=s.index("int R7SceneAuxiliarySource(")
scene_source=s[scene_start:s.index("bool R7SceneStandaloneProof(",scene_start)]
seal=s[s.index("void R7InvalidateSealedContent()"):s.index("void RevokeDepthClearReplayBeforeLeftDraw(")]
stub=r'''
#define __stdcall
#include <cassert>
#include <atomic>
#include <cstdint>
#include <iostream>
using UINT=unsigned;using HRESULT=int;using DWORD=unsigned;
constexpr DWORD D3DDMAPSAMPLER=256,D3DCLEAR_TARGET=1;
constexpr HRESULT S_OK=0,D3DERR_NOTFOUND=-1,E_FAIL=-2;
bool SUCCEEDED(HRESULT h){return h>=0;}
constexpr DWORD D3DUSAGE_RENDERTARGET=1,D3DPOOL_DEFAULT=0,D3DMULTISAMPLE_NONE=0;
struct D3DSURFACE_DESC{UINT Width=800,Height=600,Format=1,MultiSampleType=0,MultiSampleQuality=0,Usage=1,Pool=0;};
struct IDirect3DSurface9{int refs=0;HRESULT GetDesc(D3DSURFACE_DESC* d){*d={};return S_OK;}};
IDirect3DSurface9 lc,rc,ld,rd,pc[2],pd[2],aux,aux2,aux3,auxDepth;
std::uint64_t PresentEpoch=3,ExternalAtomicReplayEpoch=3,R7CandidateBoundarySerial=0,FrameStereoPoseSequence=5;
bool R7CandidateReadbackCovered=false;
bool InternalStereoPass=false,R7CandidateResetInFlight=false,R7VehicleStageInFlight=false,mainTarget=false,mrt=false;
struct Key{std::uint64_t present=0;} R7StagedVehicle;
namespace OutRunVR::DinoSidecar{
// Real native replay/key types supplied by extracted headers.
}
struct IDirect3DBaseTexture9{int refs=0;};
using IDirect3DTexture9=IDirect3DBaseTexture9;
IDirect3DTexture9 stockTex,privateTex;
struct IDirect3DDevice9{
 IDirect3DBaseTexture9* samples[21]{};
 HRESULT GetTexture(DWORD slot,IDirect3DBaseTexture9** out){*out=samples[slot<16?slot:slot-D3DDMAPSAMPLER+16];if(*out)++(*out)->refs;return S_OK;}
 IDirect3DSurface9* rt[4]{&aux,nullptr,nullptr,nullptr};IDirect3DSurface9* depth=&auxDepth;
 unsigned calls=0,retireAt=0,failAt=0,openAt=0,semanticAt=0;
 HRESULT get(IDirect3DSurface9* p,IDirect3DSurface9** out){
  ++calls;if(calls==retireAt)++R7CandidateBoundarySerial;
  if(calls==semanticAt)OutRunVR::GameSemantic::currentCommand={};
  if(calls==openAt&&OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay)
      OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay->group=true;
  *out=nullptr;if(calls==failAt)return E_FAIL;
  if(!p)return D3DERR_NOTFOUND;
  *out=p;++p->refs;return S_OK;
 }
 HRESULT GetRenderTarget(UINT i,IDirect3DSurface9** out){return get(rt[i],out);}
 HRESULT GetDepthStencilSurface(IDirect3DSurface9** out){return get(depth,out);}
} game;
struct Pair{struct Eye{IDirect3DSurface9* color;IDirect3DSurface9* depth;};
 Eye eyes[2]{{&pc[0],&pd[0]},{&pc[1],&pd[1]}};
 Eye provenLiveLeases[2]{{&lc,&ld},{&rc,&rd}};
 IDirect3DSurface9* provenLiveColor[2]{&lc,&rc},*provenLiveDepth[2]{&ld,&rd};
 struct Copy{IDirect3DSurface9* stock=nullptr,*mirror=nullptr;IDirect3DTexture9* stockTexture=nullptr,*mirrorTexture=nullptr;IDirect3DSurface9* stockDepth=nullptr,*mirrorDepth=nullptr;std::uint64_t depthSerial=0,epoch=0,boundary=0;IDirect3DTexture9* stockDepthTexture=nullptr,*mirrorDepthTexture=nullptr;std::uint64_t depthTextureId=0,depthTextureEpoch=0;} sceneCopies[8]{};
 struct SharedSample{std::uint64_t id=0,epoch=0,boundary=0;IDirect3DSurface9* surface=nullptr;std::uint64_t generation=0;} sharedSamples[8]{};
 void ClearSharedSamples(){for(auto& e:sharedSamples)e={};}
 bool sceneTransferInFlight=false;DWORD sceneSamplerMask=0x1fffff;
 IDirect3DDevice9* device=&game;unsigned simultaneousTargets=4;std::uint64_t generation=1;
} ExternalAtomicCandidates;
IDirect3DSurface9* TrackedRenderTarget=&aux,*TrackedDepthStencil=&auxDepth;
IDirect3DSurface9* RightEyeSurface=&rc,*RightEyeDepth=&rd;
bool TargetIsBackBuffer(){return mainTarget;}
bool AnyAuxRenderTargetActive(){return mrt;}
void ReleaseCom(IDirect3DSurface9*& p){if(p){assert(p->refs>0);--p->refs;p=nullptr;}}
void ReleaseCom(IDirect3DBaseTexture9*& p){if(p){assert(p->refs>0);--p->refs;p=nullptr;}}
// Fresh RTT provenance is tested with actual production helper in the
// auxiliary test; this admission probe models no creation-tagged surfaces.
bool R7SceneTextureProof(IDirect3DSurface9*,std::uint64_t&,IDirect3DTexture9**) noexcept{return false;}
bool IsGameDevice(IDirect3DDevice9* d){return d==&game;}
void R7ForgetSharedSurface(IDirect3DDevice9*,IDirect3DSurface9* surface) noexcept{for(auto& e:ExternalAtomicCandidates.sharedSamples)if(e.surface==surface)e={};}
std::atomic<bool> StereoBaseCallbacksArmed{true};
std::uint64_t R7SubmittedRasterEpoch=0,R7SubmittedRasterSerial=0,R7AuxiliaryContentSerial=0;
struct ClearReceipt{bool Current()const{return false;}bool awaitingUnbind=false,samplerIndependent=false;void* deferredClear=nullptr;DWORD depthFlags=0,deferredFlags=0;IDirect3DSurface9* surface=nullptr,*depth=nullptr;std::uint64_t serial=0;UINT deferredGraphSlots=0,independentSlots=0;IDirect3DSurface9* deferredGraphDepth=nullptr,*independentDepth=nullptr;} R7AuxiliaryFill;
bool R7DeferredGraphMatches(IDirect3DDevice9*,const ClearReceipt&){return false;}
// No deferred graph is admitted in this disjoint-only extraction. The
// production binding/clear owner is executed by the provenance test.
struct R7NativeAuxiliaryStamp;
bool R7CarryDeferredGraphBinding(IDirect3DDevice9*,const ClearReceipt&,UINT,IDirect3DSurface9*,std::uint64_t,const R7NativeAuxiliaryStamp&){assert(false);return false;}
// The independent color receipt owner is exercised in the auxiliary probe.
bool R7AuxiliaryBoundCurrent(IDirect3DDevice9*,const ClearReceipt&){return false;}
bool R7IndependentMrtMatches(IDirect3DDevice9*,const ClearReceipt&,IDirect3DSurface9*){return false;}
bool StereoResourcesReady=true,RightDepthSynchronized=true,RightStencilSynchronized=true;
bool TrackedStencilFormatKnown=true,FrameHadDuplicatedDraw=false,FrameHadWorldStereo=false,FirstMainDepthReuseLogged=false;
D3DSURFACE_DESC BackBufferDesc;
struct Stamp{unsigned bindings=0;void OnBindingChange(bool changed){bindings+=changed;}} LastMainDepthClearStamp;
void ReplaceSurfaceRef(IDirect3DSurface9*& p,IDirect3DSurface9* s){p=s;}
bool FormatHasStencil(UINT){return true;}
bool CreateRightDepthForTracked(IDirect3DDevice9*){return false;}
namespace OutRunVR{enum Failure{StereoFailureDepthStateChanged};}
void PoisonFrame(OutRunVR::Failure){}
namespace spdlog{template<class... A>void info(A...){}}
struct DepthHook{
 bool mismatch=false;unsigned calls=0;
 template<class H>H stdcall(IDirect3DDevice9* d,IDirect3DSurface9* p){
 ++calls;d->depth=mismatch?&auxDepth:p;return S_OK;
 }
} SetDepthStencilSurfaceHook;
struct ReadbackHook{unsigned calls=0;template<class H>H stdcall(IDirect3DDevice9*,IDirect3DSurface9*,IDirect3DSurface9*){++calls;return S_OK;}} CandidateReadbackHook;
'''
cases=r'''
int main(){
 ExternalAtomicCandidates.sharedSamples[0]={1,PresentEpoch,0,&aux};ExternalAtomicCandidates.sharedSamples[1]={2,PresentEpoch,0,&aux2};
 assert(R7CandidateDisjointOffscreenRaster(&game));assert(game.calls==10);
 assert(!ExternalAtomicCandidates.sharedSamples[0].id&&ExternalAtomicCandidates.sharedSamples[1].id==2);
 ExternalAtomicCandidates.sceneCopies[6].stockTexture=&stockTex;ExternalAtomicCandidates.sceneCopies[6].mirrorTexture=&privateTex;
 for(unsigned slot:{0u,16u,20u}){
  game.samples[slot]=&stockTex;assert(!R7CandidateDisjointOffscreenRaster(&game));
  game.samples[slot]=&privateTex;assert(!R7CandidateDisjointOffscreenRaster(&game));game.samples[slot]=nullptr;
 }
 assert(R7CandidateDisjointOffscreenRaster(&game));assert(!stockTex.refs&&!privateTex.refs);
 ExternalAtomicCandidates.sceneCopies[6].stock=&aux;
 game.samples[0]=&stockTex;
 assert(!R7CandidateDisjointOffscreenRaster(&game));
 assert(R7CandidateOffscreenRasterAdmission(&game,&aux));
 assert(!R7CandidateOffscreenRasterAdmission(&game,&aux2));
 game.rt[1]=&aux;assert(!R7CandidateOffscreenRasterAdmission(&game,&aux));game.rt[1]=nullptr;
 // Only the full scene transaction may admit another retained stock RTT;
 // independent mono/shadow admission still rejects it.
 ExternalAtomicCandidates.sceneCopies[4].stock=&aux2;
 game.rt[2]=&aux2;
 assert(!R7CandidateOffscreenRasterAdmission(&game,&aux));
 assert(R7CandidateOffscreenRasterAdmission(&game,&aux,true));
 assert(!R7CandidateDisjointOffscreenRaster(&game));
 game.rt[2]=nullptr;ExternalAtomicCandidates.sceneCopies[4]={};
 game.samples[0]=nullptr;
 ExternalAtomicCandidates.sceneCopies[6].stockDepth=&auxDepth;
 assert(!R7CandidateDisjointOffscreenRaster(&game));
 assert(R7CandidateOffscreenRasterAdmission(&game,&aux));
 ExternalAtomicCandidates.sceneCopies[6].stockDepth=nullptr;
 ExternalAtomicCandidates.sceneCopies[6].mirrorDepth=&auxDepth;
 assert(!R7CandidateOffscreenRasterAdmission(&game,&aux));
 ExternalAtomicCandidates.sceneCopies[6]={};
 // A depth-only receipt cannot be silently consumed by a mono shadow.
 ExternalAtomicCandidates.sceneCopies[6].stockDepthTexture=&stockTex;
 ExternalAtomicCandidates.sceneCopies[6].mirrorDepthTexture=&privateTex;
 for(unsigned slot:{0u,16u,20u}){
  game.samples[slot]=&stockTex;assert(!R7CandidateDisjointOffscreenRaster(&game));
  game.samples[slot]=&privateTex;assert(!R7CandidateDisjointOffscreenRaster(&game));game.samples[slot]=nullptr;
 }
 assert(R7CandidateDisjointOffscreenRaster(&game)&&!stockTex.refs&&!privateTex.refs);
 ExternalAtomicCandidates.sceneCopies[6]={};
 ExternalAtomicCandidates.sceneTransferInFlight=true;assert(!R7CandidateDisjointOffscreenRaster(&game));ExternalAtomicCandidates.sceneTransferInFlight=false;
 for(auto* surface:{&lc,&rc,&ld,&rd,&pc[0],&pc[1],&pd[0],&pd[1]}){
  game.rt[0]=TrackedRenderTarget=surface;assert(!R7CandidateDisjointOffscreenRaster(&game));
  game.rt[0]=TrackedRenderTarget=&aux;
  game.depth=TrackedDepthStencil=surface;assert(!R7CandidateDisjointOffscreenRaster(&game));
 }
 game.depth=TrackedDepthStencil=&auxDepth;
 // Independent MRT writes must survive; any protected attachment in
 // any MRT slot still revokes, regardless of the shadow flags.
 game.rt[1]=&aux2;game.rt[2]=&aux3;mrt=true;
 assert(R7CandidateDisjointOffscreenRaster(&game));
 for(unsigned slot=1;slot<4;++slot){
  auto* before=game.rt[slot];
  for(auto* surface:{&lc,&rc,&ld,&rd,&pc[0],&pc[1],&pd[0],&pd[1]}){
   game.rt[slot]=surface;assert(!R7CandidateDisjointOffscreenRaster(&game));
  }
  game.rt[slot]=before;
 }
 mainTarget=true;assert(!R7CandidateDisjointOffscreenRaster(&game));mainTarget=false;
 game.rt[1]=game.rt[2]=nullptr;mrt=false;
 for(unsigned i=1;i<4;++i){game.rt[i]=&lc;assert(!R7CandidateDisjointOffscreenRaster(&game));game.rt[i]=nullptr;}
 for(unsigned i=1;i<=5;++i){
  game.calls=0;game.retireAt=i;assert(!R7CandidateDisjointOffscreenRaster(&game));
  game.calls=0;game.retireAt=0;game.failAt=i;assert(!R7CandidateDisjointOffscreenRaster(&game));game.failAt=0;
 }
 using namespace OutRunVR::DinoSidecar;
 NativeVehicleStockReplay native;ActiveNativeVehicleStockReplay=&native;
 for(unsigned mask=0;mask<64;++mask){
  native.group=(mask&1)!=0;native.failed=(mask&2)!=0;native.physicalDepth=(mask&4)?1:0;
  native.omitted[0]=(mask&8)?1:0;native.omitted[1]=(mask&16)?1:0;
  R7CandidateReadbackCovered=(mask&32)!=0;
  const bool expected=!native.group&&!native.failed&&!native.physicalDepth&&
      ((!native.omitted[0]&&!native.omitted[1])||R7CandidateReadbackCovered);
  assert(R7CandidateDisjointOffscreenRaster(&game)==expected);
 }
 // Exact native auxiliary producer remains eligible inside an open
 // group, but only with stable command/owner and readback coverage.
 using namespace OutRunVR::GameSemantic;
 for(unsigned mask=0;mask<32;++mask){
  { OutRunVR::DinoSidecar::NativeVehicleStockReplay fresh{}; native=fresh; }native.key={1,R7CandidateBoundarySerial,PresentEpoch,1,FrameStereoPoseSequence,1};
  native.opened=1;native.group=true;native.physicalDepth=(mask&1)?1:0;
  R7CandidateReadbackCovered=(mask&2)!=0;
  currentCommand={RenderScope::WorldParticle,(mask&4)?ProducerToken::None:ProducerToken::CarBaseShadow};
  OutRunVR::QuestCockpitV2::passenger=(mask&8)!=0;
  if(mask&16)++native.key.pose;
  assert(R7CandidateDisjointOffscreenRaster(&game)==
    (bool(mask&2)&&(!(mask&4)||bool(mask&8))&&!(mask&16)));
 }
 { OutRunVR::DinoSidecar::NativeVehicleStockReplay fresh{}; native=fresh; }native.key={1,R7CandidateBoundarySerial,PresentEpoch,1,FrameStereoPoseSequence,1};
 native.opened=1;native.group=true;R7CandidateReadbackCovered=true;
 OutRunVR::QuestCockpitV2::passenger=false;
 currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
 game.calls=0;game.semanticAt=3;
 assert(!R7CandidateDisjointOffscreenRaster(&game));game.semanticAt=0;
 currentCommand={};OutRunVR::QuestCockpitV2::passenger=false;
 { OutRunVR::DinoSidecar::NativeVehicleStockReplay fresh{}; native=fresh; }game.calls=0;game.openAt=3;
 assert(!R7CandidateDisjointOffscreenRaster(&game));game.openAt=0;
 ActiveNativeVehicleStockReplay=nullptr;R7CandidateReadbackCovered=false;
 R7StagedVehicle.present=PresentEpoch;assert(!R7CandidateDisjointOffscreenRaster(&game));
 R7CandidateReadbackCovered=true;assert(R7CandidateDisjointOffscreenRaster(&game));
 R7StagedVehicle.present=0;
 game.depth=TrackedDepthStencil=nullptr;assert(R7CandidateDisjointOffscreenRaster(&game));
 // Rebind original main depth after shadow pass; only retained exact
 // attachment identity and actual RT/MRT/depth readback admit resume.
 mainTarget=true;game.rt[0]=TrackedRenderTarget=&lc;game.depth=&ld;
 assert(R7ResumeProvenMainDepth(&game,&ld,1,PresentEpoch,R7CandidateBoundarySerial));
 assert(!R7ResumeProvenMainDepth(&game,&auxDepth,1,PresentEpoch,R7CandidateBoundarySerial));
 assert(!R7ResumeProvenMainDepth(&game,&ld,2,PresentEpoch,R7CandidateBoundarySerial));
 game.rt[1]=&aux;assert(!R7ResumeProvenMainDepth(&game,&ld,1,PresentEpoch,R7CandidateBoundarySerial));game.rt[1]=nullptr;
 game.depth=&auxDepth;assert(!R7ResumeProvenMainDepth(&game,&ld,1,PresentEpoch,R7CandidateBoundarySerial));game.depth=&ld;
 ExternalAtomicCandidates.provenLiveLeases[0].depth=nullptr;
 assert(!R7ResumeProvenMainDepth(&game,&ld,1,PresentEpoch,R7CandidateBoundarySerial));
 ExternalAtomicCandidates.provenLiveLeases[0].depth=&ld;
 for(unsigned n=1;n<=5;++n){game.calls=0;game.retireAt=n;
  assert(!R7ResumeProvenMainDepth(&game,&ld,1,PresentEpoch,R7CandidateBoundarySerial));}
 game.retireAt=0;
 // Actual D3D9 hook must preserve sync for a proven return and revoke
 // on false-success or a different surface; preserve stock-only semantics.
 TrackedDepthStencil=&auxDepth;game.depth=&auxDepth;
 assert(SetDepthStencilSurfaceDest(&game,&ld)==S_OK&&TrackedDepthStencil==&ld&&
   ExternalAtomicReplayEpoch==PresentEpoch&&RightDepthSynchronized&&RightStencilSynchronized);
 TrackedDepthStencil=&auxDepth;game.depth=&auxDepth;SetDepthStencilSurfaceHook.mismatch=true;
 assert(SetDepthStencilSurfaceDest(&game,&ld)==S_OK&&!ExternalAtomicReplayEpoch&&!RightDepthSynchronized);
 SetDepthStencilSurfaceHook.mismatch=false;
 TrackedDepthStencil=&auxDepth;game.depth=&auxDepth;RightDepthSynchronized=true;
 assert(SetDepthStencilSurfaceDest(&game,&ld)==S_OK&&!RightDepthSynchronized);
 // A protected readback after transfer must invalidate the sealed receipt;
 // reading an independent shadow surface must not.
 ExternalAtomicReplayEpoch=R7SubmittedRasterEpoch=PresentEpoch;R7SubmittedRasterSerial=0;
 assert(CandidateReadbackDest(&game,&aux,&aux2)==S_OK&&ExternalAtomicReplayEpoch==PresentEpoch&&!R7SubmittedRasterSerial);
 assert(CandidateReadbackDest(&game,&lc,&aux2)==S_OK&&!ExternalAtomicReplayEpoch&&R7SubmittedRasterSerial==1&&CandidateReadbackHook.calls==2);
 ExternalAtomicCandidates.sceneCopies[6].stock=&aux;ExternalAtomicReplayEpoch=PresentEpoch;
 assert(CandidateReadbackDest(&game,&aux,&aux2)==S_OK&&!ExternalAtomicReplayEpoch&&CandidateReadbackHook.calls==3);
 assert(!lc.refs&&!rc.refs&&!ld.refs&&!rd.refs&&!aux.refs&&!aux2.refs&&!aux3.refs&&!auxDepth.refs);
 std::cout<<"R7_DISJOINT_OFFSCREEN_PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
 p=Path(d);(p/"probe.cpp").write_text(native_types+semantic+stub+s[a:b]+graph+seal+binding+depth+scene_source+readback+cases)
 subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror",str(p/"probe.cpp"),"-o",str(p/"probe")],check=True)
 subprocess.run([str(p/"probe")],check=True)
