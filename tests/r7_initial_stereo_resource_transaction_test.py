"""Compile actual R7 initial stereo and shared ring transactions with a fault-injected D3D9 device."""
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parent.parent
r7=(root/"src/vr/d3d9/stereo_renderer_r7.inc").read_text()
def extract(a,b):
    i=r7.index(a)
    return r7[i:r7.index(b,i)]
release_com=extract("template <typename T>\n\t\tvoid ReleaseCom", "struct InternalPassScope")
release_direct=extract("void ReleaseDirectInteropProbe() noexcept", "void RetireDirectTransportFramePublications() noexcept")
release_core=extract("void ReleaseStereoResources()\n        {", "bool CreateRightDepthForTracked(")
candidate_pair=extract("struct R7AtomicCandidatePair\n", "R7AtomicCandidatePair ExternalAtomicCandidates{}")
release_ring=extract("void ReleaseDirectTransportSlots(){", "bool DirectTransportTargetSize(")
ensure_ring=extract("bool EnsureDirectTransportResources(IDirect3DDevice9* device)\n", "// A3: select the entire private pair")
restore=extract("bool RestoreRightPassState(IDirect3DDevice9* device,IDirect3DSurface9* savedRt,\n            IDirect3DSurface9* savedDepth,const D3DVIEWPORT9& savedViewport,\n            const float* originalConstants,bool restoreWvp,std::uint64_t generation,\n            std::pair<std::uint64_t,std::uint64_t> frame=", "bool TryBootstrapRightDepthFromRecentClear(")
init=extract("template<class Current>\n        bool R7VerifyInitialEyeGraph", "void NoteRestoreFailure(const char* what){")
stub=r'''
#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iostream>
#include <utility>
using UINT=unsigned;using DWORD=unsigned;using LONG=int;using HRESULT=int;using HANDLE=void*;using D3DFORMAT=unsigned;
constexpr HRESULT S_OK=0,E_FAIL=-1,D3DERR_NOTFOUND=-2;
#define FAILED(x) ((x)<0)
#define SUCCEEDED(x) ((x)>=0)
constexpr int FALSE=0,D3DUSAGE_RENDERTARGET=1,D3DPOOL_DEFAULT=0,D3DBACKBUFFER_TYPE_MONO=0,D3DQUERYTYPE_EVENT=1;
constexpr D3DFORMAT D3DFMT_UNKNOWN=0;
constexpr DWORD D3DCLEAR_TARGET=1,D3DCLEAR_ZBUFFER=2,D3DCLEAR_STENCIL=4;
#define D3DCOLOR_XRGB(a,b,c) 0u
struct RECT{LONG left,top,right,bottom;};struct D3DRECT{};
struct D3DVIEWPORT9{UINT X,Y,Width,Height;float MinZ,MaxZ;};
struct D3DSURFACE_DESC{UINT Width=0,Height=0,Format=0,MultiSampleType=0,MultiSampleQuality=0;};
struct D3DCAPS9{UINT NumSimultaneousRTs=4,DevCaps2=0,VertexShaderVersion=0;};
constexpr DWORD D3DDEVCAPS2_DMAPNPATCH=1,D3DDEVCAPS2_PRESAMPLEDDMAPNPATCH=2;
#define D3DVS_VERSION(a,b) ((a)*256+(b))
struct Ref {
    unsigned refs=0;std::function<void()> onRelease,onAddRef;
    void AddRef(){++refs;if(onAddRef){auto cb=std::move(onAddRef);onAddRef={};cb();}}
    void Release(){assert(refs);--refs;if(!refs&&onRelease){auto cb=std::move(onRelease);onRelease={};cb();}}
};
struct IDirect3DSurface9:Ref{
    D3DSURFACE_DESC desc{800,600,1,0,0};
    bool retained=false,discard=false;
    HRESULT GetDesc(D3DSURFACE_DESC* d){*d=desc;return S_OK;}
};
bool R7DepthRetentionProven(IDirect3DSurface9* s){return s&&s->retained&&!s->discard;}
bool R7DepthDiscardProven(IDirect3DSurface9* s){return s&&s->discard;}
struct IDirect3DTexture9:Ref{
    IDirect3DSurface9 surface{};
    HRESULT GetSurfaceLevel(UINT,IDirect3DSurface9** out){*out=&surface;surface.AddRef();return S_OK;}
};
struct IDirect3DQuery9:Ref{};
namespace spdlog{template<class... T>void info(const char*,T...){}}
namespace OutRunVR {namespace InternalWvp{std::uint64_t Serial(){return 1;}}}
bool RestoreWvpOneRegisterAtATime(void*,const float*){return true;}
bool FormatHasStencil(D3DFORMAT f){return f==2;}
struct Candidate{std::uint64_t generation=1;void Reset(){++generation;if(!generation)++generation;}} ExternalAtomicCandidates;
std::uint64_t PresentEpoch=5,R7CandidateBoundarySerial=0,R7CoreRetirementSerial=0,R7TransportRetirementSerial=0;
unsigned R7CoreReleaseDepth=0,R7DirectRetirementDepth=0;bool R7CoreInitInFlight=false,R7DirectAllocationInFlight=false;
std::uint64_t R7ProbeRetirementSerial=0; struct ProbeHost{unsigned hostPid=0;} R7ProbeHost;int* R7ProbeShared=nullptr; struct IDirect3DDevice9;IDirect3DDevice9* R7CoreDevice=nullptr,*R7ProbeDevice=nullptr;
std::uint64_t R7EyeStateGeneration(){return ExternalAtomicCandidates.generation;}
std::pair<std::uint64_t,std::uint64_t> R7EyeStateFrame(){return {PresentEpoch,R7CandidateBoundarySerial};}
IDirect3DSurface9 *BackBuffer=nullptr,*TrackedRenderTarget=nullptr,*TrackedDepthStencil=nullptr,
    *RightEyeSurface=nullptr,*RightEyeDepth=nullptr,*LeftResolveSurface=nullptr,*RightResolveSurface=nullptr;
IDirect3DTexture9 *LeftResolveTexture=nullptr,*RightResolveTexture=nullptr,*DirectInteropProbeTexture=nullptr;
IDirect3DSurface9* DirectInteropProbeSurface=nullptr;
IDirect3DQuery9* DirectInteropProbeFence=nullptr;
HANDLE DirectInteropProbeHandle=nullptr;std::uint32_t DirectInteropProbeToken=0;
bool DirectInteropVerified=false;
struct DirectTransportSlot{IDirect3DTexture9 *leftTexture=nullptr,*rightTexture=nullptr;
    IDirect3DSurface9 *leftSurface=nullptr,*rightSurface=nullptr;IDirect3DQuery9* fence=nullptr;
    HANDLE leftHandle=nullptr,rightHandle=nullptr;};
std::array<DirectTransportSlot,4> DirectTransportSlots{};
bool DirectTransportResourcesReady=false,StereoResourcesReady=false,TrackedStencilFormatKnown=false,ProjectionInverseValid=false;
bool RightDepthSynchronized=true,RightStencilSynchronized=true;
D3DSURFACE_DESC BackBufferDesc{};
D3DFORMAT DirectTransportFormat=0;
std::uint32_t DirectTransportWidth=0,DirectTransportHeight=0,DirectTransportGeneration=0,RenderFrameRunGeneration=17;
std::uint64_t R7SubmittedRasterEpoch=0,R7SubmittedRasterSerial=0,ExternalAtomicReplayEpoch=0,ExternalAtomicAllocationAttemptEpoch=0;
struct {void Invalidate(){}} LastMainDepthClearStamp;
struct Facts{} DirectTransportFacts;
struct Extent{UINT w,h;};
struct {Extent e{};void Reset(){e={};}bool Matches(Extent v){return e.w==v.w&&e.h==v.h;}void Commit(Extent v){e=v;}} DirectEyeExtentGeneration;
std::array<bool,3> AuxRenderTargetActive{};
int sharedToken=1;int* SharedState=&sharedToken;
void RetireDirectInteropProbePublication(){}
void RetireDirectTransportFramePublications(){}
bool EnsureRenderFrameState(){return true;}
bool EnsureDirectInteropProbe(void*){return true;}
bool R7VerifiedInteropCurrent(){return true;}
UINT targetW=1024,targetH=768;
bool DirectTransportTargetSize(void*,UINT& w,UINT& h){w=targetW;h=targetH;return true;}
D3DFORMAT ChooseDirectTransportFormat(D3DFORMAT f){return f;}
template<class Current>bool CanConvertForDirectTransport(void*,D3DFORMAT,D3DFORMAT,Current&& current){return current();}
bool InternalStereoPass=false;
struct InternalPassScope{bool previous=InternalStereoPass;InternalPassScope(){InternalStereoPass=true;}~InternalPassScope(){InternalStereoPass=previous;}};
unsigned restoreFailures=0;
void NoteRestoreFailure(const char*){++restoreFailures;}
struct IDirect3DDevice9 {
    IDirect3DSurface9 back{},z{},right{},rightZ{},foreign{};
    IDirect3DTexture9 textures[24]{};
    IDirect3DQuery9 queries[12]{};
    IDirect3DSurface9* rt[4]{&back,nullptr,nullptr,nullptr};
    IDirect3DSurface9* depth=&z;
    D3DVIEWPORT9 vp{10,20,640,480,0,1};RECT clip{10,20,650,500};
    unsigned slots=4,allocs=0,texCount=0,queryCount=0,clearCalls=0,stockWrites=0,sets=0;
    unsigned failAt=0,retireAt=0;bool duplicateHandle=false,privateRtNoOp=false,privateZNoOp=false,
        restoreRtNoOp=false,lateMrt=false,clearFail=false,clearMutate=false,scissorNoOp=false;
    std::function<void()> allocationCallback;
    HRESULT Step(){++allocs;if(allocs==retireAt)++PresentEpoch;
        if(allocationCallback){auto cb=std::move(allocationCallback);allocationCallback={};cb();}
        return allocs==failAt?E_FAIL:S_OK;}
    HRESULT GetDeviceCaps(D3DCAPS9* out){out->NumSimultaneousRTs=slots;return S_OK;}
    HRESULT GetBackBuffer(UINT,UINT,UINT,IDirect3DSurface9** out){*out=&back;back.AddRef();return S_OK;}
    HRESULT GetRenderTarget(UINT n,IDirect3DSurface9** out){assert(n<slots);*out=rt[n];if(*out)(*out)->AddRef();return *out?S_OK:D3DERR_NOTFOUND;}
    HRESULT GetDepthStencilSurface(IDirect3DSurface9** out){*out=depth;if(*out)(*out)->AddRef();return *out?S_OK:D3DERR_NOTFOUND;}
    HRESULT GetViewport(D3DVIEWPORT9* out){*out=vp;return S_OK;}
    HRESULT GetScissorRect(RECT* out){*out=clip;return S_OK;}
    HRESULT SetViewport(const D3DVIEWPORT9* v){++sets;vp=*v;return S_OK;}
    HRESULT SetScissorRect(const RECT* v){++sets;if(!scissorNoOp)clip=*v;return S_OK;}
    HRESULT SetDepthStencilSurface(IDirect3DSurface9* d){++sets;if(!(privateZNoOp&&d==&rightZ))depth=d;return S_OK;}
    HRESULT SetRenderTarget(UINT n,IDirect3DSurface9* v){
        ++sets;
        if((privateRtNoOp&&v==&right)||(restoreRtNoOp&&v==&back))return S_OK;
        rt[n]=v;if(n==0&&v==&right&&lateMrt)rt[1]=&foreign;return S_OK;
    }
    HRESULT CreateRenderTarget(UINT w,UINT h,D3DFORMAT f,UINT m,UINT q,int,IDirect3DSurface9** out,HANDLE*){
        *out=&right;right.desc={w,h,f,m,q};right.AddRef();return Step();}
    HRESULT CreateDepthStencilSurface(UINT w,UINT h,D3DFORMAT f,UINT m,UINT q,int,IDirect3DSurface9** out,HANDLE*){
        *out=&rightZ;rightZ.desc={w,h,f,m,q};rightZ.AddRef();return Step();}
    HRESULT CreateTexture(UINT w,UINT h,UINT,UINT,D3DFORMAT f,UINT,IDirect3DTexture9** out,HANDLE* handle){
        assert(texCount<24);auto& texture=textures[texCount++];texture.surface.desc={w,h,f,0,0};
        *out=&texture;texture.AddRef();if(handle)*handle=duplicateHandle?static_cast<void*>(&textures[0]):static_cast<void*>(&texture);
        return Step();}
    HRESULT CreateQuery(UINT,IDirect3DQuery9** out){assert(queryCount<12);*out=&queries[queryCount++];(*out)->AddRef();return Step();}
};
struct RtHook{template<class T>T stdcall(IDirect3DDevice9* d,UINT n,IDirect3DSurface9* v){return d->SetRenderTarget(n,v);}} SetRenderTargetHook;
struct DepthHook{explicit operator bool() const{return true;}template<class T>T stdcall(IDirect3DDevice9* d,IDirect3DSurface9* v){return d->SetDepthStencilSurface(v);}} SetDepthStencilSurfaceHook;
struct ClearMock{template<class T>T stdcall(IDirect3DDevice9* d,UINT,const D3DRECT*,DWORD flags,DWORD,float,DWORD){
    ++d->clearCalls;if(d->rt[0]!=&d->right||d->rt[1]||d->rt[2]||d->rt[3]||
        (flags&D3DCLEAR_ZBUFFER&&d->depth!=&d->rightZ))++d->stockWrites;
    assert(d->vp.X==0&&d->vp.Y==0&&d->vp.Width==800&&d->vp.Height==600);
    if(d->clearMutate)d->rt[1]=&d->foreign;
    return d->clearFail?E_FAIL:S_OK;
}} ClearHook;
'''
cases=r'''
void clean(IDirect3DDevice9& d){
    ReleaseStereoResources();
    assert(!d.back.refs&&!d.z.refs&&!d.right.refs&&!d.rightZ.refs);
    for(auto& t:d.textures)assert(!t.refs&&!t.surface.refs);
    for(auto& q:d.queries)assert(!q.refs);
}
int main(){
    unsigned cases=0;
    for(unsigned fault=0;fault<15;++fault){
        IDirect3DDevice9 d;
        restoreFailures=0;
        if(fault==1)d.depth=nullptr;
        if(fault==2)d.rt[1]=&d.foreign;
        if(fault>=3&&fault<=6)d.failAt=fault-2;
        if(fault==7)d.privateRtNoOp=true;
        if(fault==8)d.privateZNoOp=true;
        if(fault==9)d.lateMrt=true;
        if(fault==10)d.clearFail=true;
        if(fault==11)d.clearMutate=true;
        if(fault==12)d.restoreRtNoOp=true;
        if(fault==13)d.retireAt=2;
        if(fault==14)d.scissorNoOp=true;
        const auto vp=d.vp;const auto clip=d.clip;bool retired=false;
        const bool ok=EnsureStereoResources(&d,&retired);
        assert(ok==(fault<2)&&StereoResourcesReady==ok&&!d.stockWrites);
        assert(d.clearCalls==unsigned(fault<2||(fault>=10&&fault<=12)));
        if(fault==2)assert(!d.allocs&&!d.sets&&d.rt[1]==&d.foreign);
        if(fault!=2&&fault!=12){assert(d.rt[0]==&d.back&&d.depth==(fault==1?nullptr:&d.z)&&!d.rt[1]);}
        if(fault!=12){assert(!std::memcmp(&vp,&d.vp,sizeof(vp))&&!std::memcmp(&clip,&d.clip,sizeof(clip)));}
        if(fault==12||fault==13)assert(retired);
        if(ok){
            assert(RightEyeSurface==&d.right&&RightEyeDepth==(fault==1?nullptr:&d.rightZ));
            assert(RightStencilSynchronized&&RightDepthSynchronized==(fault==1));
            const auto calls=d.allocs;assert(EnsureStereoResources(&d)&&calls==d.allocs);
        }else assert(!RightEyeSurface&&!RightEyeDepth&&!LeftResolveTexture&&!RightResolveTexture);
        clean(d);++cases;
    }
    // Sparse real initialization: exact retained MRTs are detached only
    // for private clear and restored before any resource publication.
    for(unsigned fault=0;fault<6;++fault){
        IDirect3DDevice9 d;d.rt[2]=&d.foreign;d.z.retained=true;
        if(fault==1)d.z.discard=true;
        if(fault==2)d.clearFail=true;
        if(fault==3)d.lateMrt=true;
        if(fault==4)d.depth=nullptr;
        if(fault==5)d.rt[1]=&d.foreign;
        bool retired=false;const auto vp=d.vp;const auto clip=d.clip;
        const bool ok=EnsureStereoResources(&d,&retired);
        assert(ok==(fault==0||fault==4)&&!d.stockWrites);
        assert(d.rt[0]==&d.back&&d.rt[2]==&d.foreign&&d.rt[1]==(fault==5?&d.foreign:nullptr));
        assert(d.depth==(fault==4?nullptr:&d.z));
        assert(!std::memcmp(&vp,&d.vp,sizeof(vp))&&!std::memcmp(&clip,&d.clip,sizeof(clip)));
        if(fault==1||fault==5)assert(!d.allocs&&!d.sets&&!d.clearCalls);
        if(ok)assert(AuxRenderTargetActive[1]&&!AuxRenderTargetActive[0]);
        clean(d);assert(!d.foreign.refs);++cases;
    }
    // Final temporary lease release can retire an initialization owner.
    {IDirect3DDevice9 d;d.rt[2]=&d.foreign;d.z.retained=true;
     d.foreign.onRelease=[&](){++PresentEpoch;};
     bool retired=false;assert(!EnsureStereoResources(&d,&retired)&&retired);
     assert(!StereoResourcesReady&&!d.stockWrites);clean(d);assert(!d.foreign.refs);++cases;}
    // Reentrant initialization must not observe partially allocated globals.
    {IDirect3DDevice9 d;d.allocationCallback=[&](){assert(!RightEyeSurface&&!EnsureStereoResources(&d));};
     assert(EnsureStereoResources(&d));clean(d);++cases;}
    // Real ring allocation: failure outputs, partial slots and nested retire
    // are all local until an independent whole-ring commit.
    for(unsigned fault=0;fault<16;++fault){
        IDirect3DDevice9 d;assert(EnsureStereoResources(&d));d.allocs=0;
        if(fault>=1&&fault<=12)d.failAt=fault;
        if(fault==13)d.duplicateHandle=true;
        if(fault==14)d.retireAt=4;
        if(fault==15)d.allocationCallback=[&](){assert(!EnsureDirectTransportResources(&d));ReleaseDirectTransportSlots();};
        const bool ok=EnsureDirectTransportResources(&d);
        assert(ok==(fault==0)&&DirectTransportResourcesReady==ok);
        for(const auto& slot:DirectTransportSlots)assert(bool(slot.leftTexture)==ok&&bool(slot.rightTexture)==ok&&bool(slot.fence)==ok);
        if(ok){const auto calls=d.allocs;assert(EnsureDirectTransportResources(&d)&&calls==d.allocs);}
        clean(d);++cases;
    }
    // A core retirement callback cannot repopulate or erase a successor
    // tracked reference. It is intentionally not an initialization owner.
    {IDirect3DDevice9 d;assert(EnsureStereoResources(&d));
     d.right.onRelease=[&](){assert(!EnsureStereoResources(&d));TrackedRenderTarget=&d.foreign;d.foreign.AddRef();};
     ReleaseStereoResources();assert(TrackedRenderTarget==&d.foreign&&d.foreign.refs==1);
     clean(d);assert(!d.foreign.refs);++cases;}
    // Resizing an existing ring must not publish a new generation if
    // retirement reenters a physical frame transition.
    {IDirect3DDevice9 d;assert(EnsureStereoResources(&d)&&EnsureDirectTransportResources(&d));
     const auto old=DirectTransportGeneration;
     DirectTransportSlots[0].fence->onRelease=[](){++PresentEpoch;};
     targetW=1280;assert(!EnsureDirectTransportResources(&d)&&!DirectTransportResourcesReady&&DirectTransportGeneration==old);
     targetW=1024;clean(d);++cases;}
    // Execute the real tracked-reference transfer across AddRef and Release.
    for(unsigned fault=0;fault<3;++fault){
        IDirect3DSurface9 old{},incoming{},successor{};
        IDirect3DSurface9* slot=&old;old.AddRef();
        unsigned serial=1;auto current=[&](){return serial==1;};
        auto rebind=[&](){++serial;successor.AddRef();auto* previous=slot;slot=&successor;previous->Release();};
        if(fault==1)incoming.onAddRef=rebind;
        if(fault==2)old.onRelease=rebind;
        assert(ReplaceSurfaceRef(slot,&incoming,current)==(fault==0));
        assert(slot==(fault?&successor:&incoming)&&!old.refs);
        ReleaseCom(slot);assert(!incoming.refs&&!successor.refs);++cases;
    }
    // An extent update during ring allocation must not publish old dimensions.
    {IDirect3DDevice9 d;assert(EnsureStereoResources(&d));d.allocationCallback=[](){targetW=1280;};
     assert(!EnsureDirectTransportResources(&d)&&!DirectTransportResourcesReady);
     targetW=1024;clean(d);++cases;}
    // A new device cannot reuse the old device's eye or ring objects.
    {IDirect3DDevice9 oldDevice,newDevice;assert(EnsureStereoResources(&oldDevice));
     assert(EnsureDirectTransportResources(&oldDevice));
     assert(!EnsureDirectTransportResources(&newDevice));
     assert(EnsureStereoResources(&newDevice)&&R7CoreDevice==&newDevice&&BackBuffer==&newDevice.back);
     assert(!oldDevice.back.refs&&!oldDevice.right.refs&&!oldDevice.z.refs&&!oldDevice.rightZ.refs);
     clean(newDevice);assert(!R7CoreDevice);++cases;}
    // Actual A2 live proof and scene lease retirement across reentrant COM.
    for(unsigned fault=0;fault<3;++fault){
        IDirect3DSurface9 old[4]{},next[4]{},successor[4]{};
        R7AtomicCandidatePair pair;
        auto capture=[&](IDirect3DSurface9 (&surfaces)[4]){
            return pair.CaptureLiveProof(&surfaces[0],&surfaces[1],&surfaces[2],&surfaces[3],[](){return true;});
        };
        assert(capture(old));
        if(fault==1)old[1].onRelease=[&](){assert(!capture(successor));};
        if(fault==2)old[1].onRelease=[&](){pair.Reset();assert(capture(successor));};
        assert(capture(next)==(fault!=2));
        assert(pair.provenLiveColor[0]==(fault==2?&successor[0]:&next[0]));
        pair.Reset();
        for(unsigned i=0;i<4;++i)assert(!old[i].refs&&!next[i].refs&&!successor[i].refs);
        ++cases;
    }
    std::cout<<"R7_INITIAL_STEREO_RESOURCE_TRANSACTION_PASS "<<cases<<"\n";
}
'''
with tempfile.TemporaryDirectory() as td:
    cpp=Path(td)/"test.cpp";exe=Path(td)/"test"
    cpp.write_text(stub+release_com+candidate_pair+release_direct+release_core+release_ring+ensure_ring+restore+init+cases)
    subprocess.run(["g++","-std=c++17","-O0","-Wall","-Wextra","-Werror","-pedantic",str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
