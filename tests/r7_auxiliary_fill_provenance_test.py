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
constexpr BOOL FALSE=0;
using D3DPOOL=unsigned;constexpr DWORD D3DUSAGE_RENDERTARGET=1,D3DPOOL_DEFAULT=0,D3DMULTISAMPLE_NONE=0;
constexpr HRESULT S_OK=0,E_FAIL=-1,D3DERR_NOTFOUND=-2;
bool FAILED(HRESULT hr){return hr<0;}bool SUCCEEDED(HRESULT hr){return hr>=0;}
struct GUID{unsigned a;unsigned short b,c;unsigned char d[8];};
constexpr GUID IID_IDirect3DDevice9{1,0,0,{}},IID_IDirect3DTexture9{2,0,0,{}};
struct RECT{int left=0,top=0,right=800,bottom=600;};
struct D3DRECT{};struct D3DRECTPATCH_INFO{};struct D3DTRIPATCH_INFO{};
struct D3DSURFACE_DESC{UINT Width=800,Height=600;DWORD Usage=1;D3DPOOL Pool=0;D3DMULTISAMPLE_TYPE MultiSampleType=0;D3DFORMAT Format=1;DWORD MultiSampleQuality=0;};
struct D3DVIEWPORT9{UINT X=0,Y=0,Width=800,Height=600;};
constexpr DWORD D3DCLEAR_TARGET=1,D3DUSAGE_DEPTHSTENCIL=2,D3DDMAPSAMPLER=256,D3DRTYPE_TEXTURE=3;
struct IDirect3DVertexBuffer9{};
struct IDirect3DSurface9{
 std::uint64_t id=0,textureId=0;unsigned refs=0;bool tagFail=false;unsigned pixels=0;D3DSURFACE_DESC desc{};bool textureParent=false,containerFail=false;
 void AddRef(){++refs;}
 HRESULT GetContainer(const GUID&,void**);
 HRESULT GetDesc(D3DSURFACE_DESC* d){*d=desc;return S_OK;}
 HRESULT SetPrivateData(const GUID& guid,const void* p,DWORD n,DWORD){assert(n==8);if(tagFail)return E_FAIL;auto& value=guid.a==0xb7e28f62?textureId:id;std::memcpy(&value,p,8);return S_OK;}
 HRESULT GetPrivateData(const GUID& guid,void* p,DWORD* n){auto value=guid.a==0xb7e28f62?textureId:id;if(!value)return E_FAIL;std::memcpy(p,&value,8);*n=8;return S_OK;}
};
IDirect3DSurface9 left,right,ld,rd,cl,cr,czl,czr,aux,unknown,privateCopies[2];
struct IDirect3DBaseTexture9{unsigned refs=0;DWORD type=D3DRTYPE_TEXTURE;DWORD GetType(){return type;}};
struct IDirect3DTexture9:IDirect3DBaseTexture9{
 UINT count=1;bool getFail=false,descFail=false;DWORD usage=0;
 HRESULT GetLevelDesc(UINT,D3DSURFACE_DESC* d){d->Usage=usage;return descFail?E_FAIL:S_OK;}
 UINT GetLevelCount(){return count;}
 HRESULT GetSurfaceLevel(UINT i,IDirect3DSurface9** p){assert(i==0);*p=&aux;++aux.refs;return getFail?E_FAIL:S_OK;}
} texture,material;
struct IDirect3DDevice9{
 IDirect3DSurface9* rt[4]{&left,nullptr,nullptr,nullptr};
 D3DVIEWPORT9 vp{};RECT clip{};unsigned refs=0;
 IDirect3DBaseTexture9* samples[21]{};int failSlot=-1;void (*onSample)()=nullptr;
 HRESULT GetTexture(DWORD slot,IDirect3DBaseTexture9** out){
  const unsigned i=slot<16?slot:slot-D3DDMAPSAMPLER+16;assert(i<21);
  *out=samples[i];if(*out)++(*out)->refs;
  if(onSample)onSample();
  return int(i)==failSlot?E_FAIL:S_OK;
 }
 HRESULT GetViewport(D3DVIEWPORT9* v){*v=vp;return S_OK;}
 HRESULT GetScissorRect(RECT* r){*r=clip;return S_OK;}
 HRESULT GetRenderTarget(UINT slot,IDirect3DSurface9** out){*out=rt[slot];if(*out){++(*out)->refs;return S_OK;}return D3DERR_NOTFOUND;}
} game,other;
using IDirect3DDevice9Ex=IDirect3DDevice9;
HRESULT IDirect3DSurface9::GetContainer(const GUID& g,void** out){
 *out=nullptr;
 if(containerFail)return E_FAIL;
 if(textureParent&&g.a==IID_IDirect3DTexture9.a){*out=&texture;++texture.refs;return S_OK;}
 if(!textureParent&&g.a==IID_IDirect3DDevice9.a){*out=&game;++game.refs;return S_OK;}
 return E_FAIL;
}
template<class T>void ReleaseCom(T*& p){if(p){assert(p->refs);--p->refs;p=nullptr;}}
auto* BackBuffer=&left;auto* RightEyeSurface=&right;auto* TrackedDepthStencil=&ld;auto* RightEyeDepth=&rd;
IDirect3DSurface9* TrackedRenderTarget=&left;
bool R7CandidateDisjointOffscreenRaster(IDirect3DDevice9* d) noexcept{return d==&game&&d->rt[0]==&aux;}
struct Pair{struct Eye{IDirect3DSurface9* color;IDirect3DSurface9* depth;};
 Eye eyes[2]{{&cl,&czl},{&cr,&czr}};
 IDirect3DSurface9* provenLiveColor[2]{&left,&right},*provenLiveDepth[2]{&ld,&rd};
 struct SceneCopy{IDirect3DSurface9* stock=nullptr,*mirror=nullptr;std::uint64_t id=0,epoch=0,boundary=0,serial=0;} sceneCopies[2]{};
 IDirect3DDevice9* device=&game;std::uint64_t generation=1;UINT simultaneousTargets=4;
} ExternalAtomicCandidates;
std::atomic<bool> StereoBaseCallbacksArmed{true};
std::uint64_t PresentEpoch=9,ExternalAtomicReplayEpoch=9,R7CandidateBoundarySerial=0;
std::uint64_t R7SubmittedRasterEpoch=0,R7SubmittedRasterSerial=0,R7AuxiliaryContentSerial=0;
bool R7AuxiliaryCreationCovered=true,R7AuxiliaryTextureCovered=true,R7CandidateReadbackCovered=true,InternalStereoPass=false;
bool FrameStereoIncomplete=false,FrameRightDrawFailed=false;
bool IsGameDevice(IDirect3DDevice9* d){return d==&game;}
struct Stamp{void Invalidate(){}} LastMainDepthClearStamp;
unsigned creates=0,copies=0,fills=0,composes=0,copyFail=0,copyReentry=0;
bool createFail=false,fillFail=false,fillReentry=false,delegateBase=false,privateCreate=false;unsigned privateAlloc=0;
void R7InvalidateSealedContent() noexcept;
void RevokeDepthClearReplayBeforeLeftDraw(IDirect3DDevice9* d){if(IsGameDevice(d))R7InvalidateSealedContent();}
HRESULT __stdcall R7AuxiliaryCreateDest(IDirect3DDevice9*,UINT,UINT,D3DFORMAT,D3DMULTISAMPLE_TYPE,DWORD,BOOL,IDirect3DSurface9**,HANDLE*);
struct CreateHook{
 template<class H> H stdcall(IDirect3DDevice9*,UINT,UINT,D3DFORMAT,D3DMULTISAMPLE_TYPE,DWORD,BOOL,IDirect3DSurface9** out,HANDLE*){
  ++creates;if(out){if(privateCreate){assert(privateAlloc<2);*out=&privateCopies[privateAlloc++];++(*out)->refs;}else *out=&aux;}return createFail?E_FAIL:S_OK;
 }
} CandidateAuxCreateHook;
struct CreateExHook{
 template<class H> H stdcall(IDirect3DDevice9* d,UINT w,UINT h,D3DFORMAT f,D3DMULTISAMPLE_TYPE m,DWORD q,BOOL,IDirect3DSurface9** out,HANDLE*,DWORD){
  ++creates;if(delegateBase)R7AuxiliaryCreateDest(d,w,h,f,m,q,0,out,nullptr);
  else if(out)*out=&aux;
  return createFail?E_FAIL:S_OK;
 }
} CandidateAuxCreateExHook;
struct TextureCreateHook{
 template<class H> H stdcall(IDirect3DDevice9* d,UINT w,UINT h,UINT,DWORD,D3DFORMAT f,D3DPOOL,IDirect3DTexture9** out,HANDLE*){
  ++creates;if(delegateBase){IDirect3DSurface9* level=nullptr;R7AuxiliaryCreateDest(d,w,h,f,0,0,0,&level,nullptr);}
  aux.textureParent=true;
  if(out)*out=&texture;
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
 for(auto& c:ExternalAtomicCandidates.sceneCopies){ReleaseCom(c.stock);ReleaseCom(c.mirror);c={};}
 privateCreate=false;privateAlloc=0;privateCopies[0]=privateCopies[1]={};
 R7AuxiliaryFill={};R7AuxiliaryContentSerial=0;R7AuxiliaryTextureCovered=R7AuxiliaryCreationCovered=R7CandidateReadbackCovered=true;
 texture={};material={};uploads=0;uploadReentry=false;nestedUpload=nullptr;
 for(auto& v:game.samples)v=nullptr;
 game.failSlot=-1;game.onSample=nullptr;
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
  assert(hr==((fault==14||fault==16)?E_FAIL:S_OK)&&draws==unsigned(fault!=16));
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
 reset();
 assert(!left.refs&&!right.refs&&!aux.refs&&!unknown.refs&&!cl.refs&&!cr.refs&&!game.refs&&!texture.refs);
 std::cout<<"R7_AUXILIARY_FILL_PROVENANCE_PASS "<<cases<<"\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
 p=Path(tmp);(p/"test.cpp").write_text(stub+seal+s[a:b]+cases)
 subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror",str(p/"test.cpp"),"-o",str(p/"test")],check=True)
 subprocess.run([str(p/"test")],check=True)
