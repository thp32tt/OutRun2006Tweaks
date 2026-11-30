#!/usr/bin/env python3
"""Actual R7 standalone auxiliary creation/fill/copy owner, with D3D9 mocks."""
from pathlib import Path
import subprocess,tempfile
s=Path("src/vr/d3d9/stereo_renderer_r7.inc").read_text()
a=s.index("constexpr GUID R7AuxiliaryCreationGuid")
b=s.index("// UpdateSurface can upload",a)
seal=s[s.index("void R7InvalidateSealedContent()"):s.index("void RevokeDepthClearReplayBeforeLeftDraw(")]
stub=r'''
#define __stdcall
#include <cassert>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <iostream>
using HRESULT=int;using UINT=unsigned;using DWORD=unsigned;using BOOL=int;using INT=int;
using HANDLE=void*;using D3DFORMAT=unsigned;using D3DMULTISAMPLE_TYPE=unsigned;
using D3DCOMPOSERECTSOP=unsigned;using D3DCOLOR=unsigned;using D3DTEXTUREFILTERTYPE=unsigned;
constexpr HRESULT S_OK=0,E_FAIL=-1,D3DERR_NOTFOUND=-2;
bool FAILED(HRESULT hr){return hr<0;}bool SUCCEEDED(HRESULT hr){return hr>=0;}
struct GUID{unsigned a;unsigned short b,c;unsigned char d[8];};
struct RECT{int left=0,top=0,right=800,bottom=600;};
struct D3DRECT{};struct D3DRECTPATCH_INFO{};struct D3DTRIPATCH_INFO{};
struct D3DSURFACE_DESC{UINT Width=800,Height=600;};
struct D3DVIEWPORT9{UINT X=0,Y=0,Width=800,Height=600;};
constexpr DWORD D3DCLEAR_TARGET=1;
struct IDirect3DVertexBuffer9{};
struct IDirect3DSurface9{
 std::uint64_t id=0;unsigned refs=0;bool tagFail=false;unsigned pixels=0;
 HRESULT GetDesc(D3DSURFACE_DESC* d){*d={};return S_OK;}
 HRESULT SetPrivateData(const GUID&,const void* p,DWORD n,DWORD){assert(n==8);if(tagFail)return E_FAIL;std::memcpy(&id,p,8);return S_OK;}
 HRESULT GetPrivateData(const GUID&,void* p,DWORD* n){if(!id)return E_FAIL;std::memcpy(p,&id,8);*n=8;return S_OK;}
};
IDirect3DSurface9 left,right,ld,rd,cl,cr,czl,czr,aux,unknown;
struct IDirect3DDevice9{
 IDirect3DSurface9* rt[4]{&left,nullptr,nullptr,nullptr};
 D3DVIEWPORT9 vp{};RECT clip{};
 HRESULT GetViewport(D3DVIEWPORT9* v){*v=vp;return S_OK;}
 HRESULT GetScissorRect(RECT* r){*r=clip;return S_OK;}
 HRESULT GetRenderTarget(UINT slot,IDirect3DSurface9** out){*out=rt[slot];if(*out){++(*out)->refs;return S_OK;}return D3DERR_NOTFOUND;}
} game,other;
using IDirect3DDevice9Ex=IDirect3DDevice9;
void ReleaseCom(IDirect3DSurface9*& p){if(p){assert(p->refs);--p->refs;p=nullptr;}}
auto* BackBuffer=&left;auto* RightEyeSurface=&right;auto* TrackedDepthStencil=&ld;auto* RightEyeDepth=&rd;
IDirect3DSurface9* TrackedRenderTarget=&left;
bool R7CandidateDisjointOffscreenRaster(IDirect3DDevice9* d) noexcept{return d==&game&&d->rt[0]==&aux;}
struct Pair{struct Eye{IDirect3DSurface9* color;IDirect3DSurface9* depth;};
 Eye eyes[2]{{&cl,&czl},{&cr,&czr}};
 IDirect3DSurface9* provenLiveColor[2]{&left,&right},*provenLiveDepth[2]{&ld,&rd};
 IDirect3DDevice9* device=&game;std::uint64_t generation=1;UINT simultaneousTargets=4;
} ExternalAtomicCandidates;
std::atomic<bool> StereoBaseCallbacksArmed{true};
std::uint64_t PresentEpoch=9,ExternalAtomicReplayEpoch=9,R7CandidateBoundarySerial=0;
std::uint64_t R7SubmittedRasterEpoch=0,R7SubmittedRasterSerial=0,R7AuxiliaryContentSerial=0;
bool R7AuxiliaryCreationCovered=true,R7CandidateReadbackCovered=true,InternalStereoPass=false;
bool FrameStereoIncomplete=false,FrameRightDrawFailed=false;
bool IsGameDevice(IDirect3DDevice9* d){return d==&game;}
struct Stamp{void Invalidate(){}} LastMainDepthClearStamp;
unsigned creates=0,copies=0,fills=0,composes=0,copyFail=0,copyReentry=0;
bool createFail=false,fillFail=false,fillReentry=false,delegateBase=false;
void R7InvalidateSealedContent() noexcept;
HRESULT __stdcall R7AuxiliaryCreateDest(IDirect3DDevice9*,UINT,UINT,D3DFORMAT,D3DMULTISAMPLE_TYPE,DWORD,BOOL,IDirect3DSurface9**,HANDLE*);
struct CreateHook{
 template<class H> H stdcall(IDirect3DDevice9*,UINT,UINT,D3DFORMAT,D3DMULTISAMPLE_TYPE,DWORD,BOOL,IDirect3DSurface9** out,HANDLE*){
  ++creates;if(out)*out=&aux;return createFail?E_FAIL:S_OK;
 }
} CandidateAuxCreateHook;
struct CreateExHook{
 template<class H> H stdcall(IDirect3DDevice9* d,UINT w,UINT h,D3DFORMAT f,D3DMULTISAMPLE_TYPE m,DWORD q,BOOL,IDirect3DSurface9** out,HANDLE*,DWORD){
  ++creates;if(delegateBase)R7AuxiliaryCreateDest(d,w,h,f,m,q,0,out,nullptr);
  else if(out)*out=&aux;
  return createFail?E_FAIL:S_OK;
 }
} CandidateAuxCreateExHook;
struct ComposeHook{
 template<class H> H stdcall(IDirect3DDevice9*,IDirect3DSurface9*,IDirect3DSurface9*,IDirect3DVertexBuffer9*,UINT,IDirect3DVertexBuffer9*,D3DCOMPOSERECTSOP,INT,INT){++composes;return E_FAIL;}
} CandidateAuxComposeHook;
struct PatchHook{unsigned calls=0;template<class H,class T>H stdcall(IDirect3DDevice9*,UINT,const float*,const T*){++calls;return E_FAIL;}} CandidateAuxRectPatchHook,CandidateAuxTriPatchHook;
struct FillHook{
 template<class H> H stdcall(IDirect3DDevice9*,IDirect3DSurface9* d,const RECT*,D3DCOLOR color){
  ++fills;if(fillReentry)R7InvalidateSealedContent();if(fillFail)return E_FAIL;d->pixels=color;return S_OK;
 }
} ColorFillHook;
struct CopyHook{
 template<class H> H stdcall(IDirect3DDevice9*,IDirect3DSurface9* src,const RECT*,IDirect3DSurface9* dst,const RECT*,D3DTEXTUREFILTERTYPE){
  ++copies;if(copies==copyReentry)R7InvalidateSealedContent();if(copies==copyFail)return E_FAIL;dst->pixels=src->pixels;return S_OK;
 }
} StretchRectHook;
'''
cases=r'''
void reset(){
 ExternalAtomicReplayEpoch=PresentEpoch=9;R7CandidateBoundarySerial=0;ExternalAtomicCandidates.generation=1;
 R7AuxiliaryFill={};R7AuxiliaryContentSerial=0;R7AuxiliaryCreationCovered=R7CandidateReadbackCovered=true;
 InternalStereoPass=FrameStereoIncomplete=FrameRightDrawFailed=false;StereoBaseCallbacksArmed=true;
 aux={};unknown={};game.rt[0]=TrackedRenderTarget=&left;game.rt[1]=game.rt[2]=game.rt[3]=nullptr;
 game.vp={};game.clip={};
 creates=copies=fills=composes=copyFail=copyReentry=0;createFail=fillFail=fillReentry=delegateBase=false;
 cl.pixels=cr.pixels=left.pixels=right.pixels=0;
}
void create(){
 IDirect3DSurface9* out=nullptr;
 assert(R7AuxiliaryCreateDest(&game,800,600,1,0,0,0,&out,nullptr)==S_OK&&out==&aux&&aux.id);
}
int main(){
 unsigned cases=0;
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
  if(fault==17)R7ExecuteAuxiliaryTargetBind(&game,0,[]{return S_OK;});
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
 assert(!left.refs&&!right.refs&&!aux.refs&&!cl.refs&&!cr.refs);
 std::cout<<"R7_AUXILIARY_FILL_PROVENANCE_PASS "<<cases<<"\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
 p=Path(tmp);(p/"test.cpp").write_text(stub+seal+s[a:b]+cases)
 subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror",str(p/"test.cpp"),"-o",str(p/"test")],check=True)
 subprocess.run([str(p/"test")],check=True)
