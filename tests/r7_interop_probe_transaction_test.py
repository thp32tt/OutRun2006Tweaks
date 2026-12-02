"""Execute actual R7 D3D9 interop probe and adapter cache with injected driver faults."""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parent.parent
s=(root/"src/vr/d3d9/stereo_renderer_r7.inc").read_text()
def extract(a,b):
 i=s.index(a)
 return s[i:s.index(b,i)]
release=extract("template <typename T>\n\t\tvoid ReleaseCom","// Transfer the incoming ref")
retire=extract("void RetireDirectInteropProbePublication() noexcept","void ReleaseDirectTransportSlotObjects() noexcept")
probe=extract("bool QueryGameAdapterLuid(","void ReleaseDirectTransportSlots(){")
convert=extract("template<class Current>\n        bool CanConvertForDirectTransport(","bool FrameIdAtOrAfter(")
stub=r'''
#include <cassert>
#include <cstdint>
#include <functional>
#include <iostream>
#include <utility>
#include "src/vr/ipc/coherent_host_identity.hpp"
using HRESULT=int;using DWORD=unsigned;using UINT=unsigned;using LONG=int;using HANDLE=void*;using D3DFORMAT=unsigned;
constexpr HRESULT S_OK=0,S_FALSE=1,E_FAIL=-1;
#define FAILED(x) ((x)<0)
#define SUCCEEDED(x) ((x)>=0)
#define __uuidof(x) 0
#define D3DCOLOR_ARGB(a,b,c,d) 0u
constexpr unsigned D3DUSAGE_RENDERTARGET=1,D3DFMT_A8R8G8B8=2,D3DPOOL_DEFAULT=0,D3DQUERYTYPE_EVENT=1,D3DISSUE_END=1,D3DGETDATA_FLUSH=1;
struct LUID{unsigned LowPart=0;int HighPart=0;};
struct D3DDEVICE_CREATION_PARAMETERS{UINT AdapterOrdinal=0,DeviceType=0;};
void MemoryBarrier(){}
LONG InterlockedExchange(volatile LONG* p,LONG v){LONG old=*p;*p=v;return old;}
unsigned GetCurrentProcessId(){return 23;}
unsigned GetTickCount(){return 100;}
std::uint64_t clockTick=0;
std::uint64_t GetTickCount64(){return clockTick++;}
void Sleep(unsigned){}
namespace spdlog{template<class... A>void warn(const char*,A...){} template<class... A>void info(const char*,A...){}}
unsigned steps=0,failAt=0,retireAt=0,hostChangeAt=0,neverReady=0;
std::function<void()> callback;
std::uint64_t R7CoreRetirementSerial=0,R7TransportRetirementSerial=0,R7ProbeRetirementSerial=0,frame=1;
unsigned R7CoreReleaseDepth=0,R7DirectRetirementDepth=0;
bool R7ProbeInFlight=false;
OutRunVR::SharedPoseState shared{};
OutRunVR::SharedPoseState* SharedState=&shared,*R7ProbeShared=nullptr;
OutRunVR::HostIdentity::Snapshot R7ProbeHost{};
struct IDirect3DDevice9;IDirect3DDevice9 *R7CoreDevice=nullptr,*R7ProbeDevice=nullptr;
std::pair<std::uint64_t,std::uint64_t> R7EyeStateFrame(){return {frame,0};}
HRESULT Step(){
 ++steps;
 if(steps==retireAt)++R7CoreRetirementSerial;
 if(steps==hostChangeAt)++shared.hostPid;
 if(callback){auto cb=std::move(callback);callback={};cb();}
 return steps==failAt?E_FAIL:S_OK;
}
struct Ref{
 unsigned refs=0;std::function<void()> onRelease;
 void AddRef(){++refs;}
 void Release(){assert(refs);--refs;if(onRelease){auto cb=std::move(onRelease);onRelease={};cb();}}
};
struct IDirect3DSurface9:Ref{};
struct IDirect3DTexture9:Ref{
 IDirect3DSurface9 surface{};
 HRESULT GetSurfaceLevel(UINT,IDirect3DSurface9** out){*out=&surface;surface.AddRef();return Step();}
};
struct IDirect3DQuery9:Ref{
 HRESULT Issue(DWORD){return Step();}
 HRESULT GetData(void*,UINT,DWORD){auto hr=Step();return FAILED(hr)?hr:neverReady?S_FALSE:S_OK;}
};
struct IDirect3DDevice9:Ref{
 IDirect3DTexture9 texture{};
 IDirect3DQuery9 query{};
 HRESULT QueryInterface(int,void** out){*out=this;AddRef();return Step();}
 HRESULT GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS*){return Step();}
 HRESULT GetDirect3D(IDirect3DDevice9** out){*out=this;AddRef();return Step();}
 HRESULT GetAdapterLUID(UINT,LUID* out){*out={12,34};return Step();}
 HRESULT CheckDeviceFormatConversion(UINT,UINT,D3DFORMAT,D3DFORMAT){return Step();}
 HRESULT CreateTexture(UINT,UINT,UINT,UINT,UINT,UINT,IDirect3DTexture9** out,HANDLE* h){
  *out=&texture;texture.AddRef();*h=reinterpret_cast<HANDLE>(0x1234);return Step();
 }
 HRESULT ColorFill(IDirect3DSurface9* p,const void*,DWORD){assert(p==&texture.surface);return Step();}
 HRESULT CreateQuery(UINT,IDirect3DQuery9** out){*out=&query;query.AddRef();return Step();}
};
using IDirect3DDevice9Ex=IDirect3DDevice9;using IDirect3D9=IDirect3DDevice9;using IDirect3D9Ex=IDirect3DDevice9;
IDirect3DTexture9* DirectInteropProbeTexture=nullptr;
IDirect3DSurface9 *DirectInteropProbeSurface=nullptr,*BackBuffer=nullptr,*RightEyeSurface=nullptr,
 *TrackedRenderTarget=nullptr,*TrackedDepthStencil=nullptr,*RightEyeDepth=nullptr;
IDirect3DQuery9* DirectInteropProbeFence=nullptr;
HANDLE DirectInteropProbeHandle=nullptr;
std::uint32_t DirectInteropProbeToken=0;
bool DirectInteropVerified=false,FirstD3D9ExUnavailableLogged=false,FirstAdapterMismatchLogged=false,FirstInteropVerifiedLogged=false;
unsigned DirectInteropProbeFailures=0,ringRetires=0;
struct Facts{IDirect3DDevice9* device=nullptr;bool adapterLuidKnown=false;LUID gameAdapterLuid{};} DirectTransportFacts;
void BindDirectTransportFacts(IDirect3DDevice9* d){if(DirectTransportFacts.device!=d){DirectTransportFacts={};DirectTransportFacts.device=d;}}
bool HostDirectTransportSupported(){return (shared.flags&OutRunVR::HostDirectGpuTransport)!=0;}
bool EnsureSharedState(){return true;}
void ReleaseDirectTransportSlots(){++R7TransportRetirementSerial;++ringRetires;}
'''
cases=r'''
void reset(IDirect3DDevice9& d){
 ReleaseDirectInteropProbe();R7CoreDevice=&d;assert(!d.refs&&!d.texture.refs&&!d.texture.surface.refs&&!d.query.refs);
 steps=failAt=retireAt=hostChangeAt=neverReady=0;clockTick=0;DirectTransportFacts={};
 shared={};shared.magic=OutRunVR::SharedMagic;shared.protocolVersion=OutRunVR::SharedProtocolVersion;
 shared.structSize=sizeof(shared);shared.flags=OutRunVR::HostAlive|OutRunVR::HostAdapterLuidValid|OutRunVR::HostDirectGpuTransport;
 shared.hostPid=7;shared.hostAdapterLuidLow=12;shared.hostAdapterLuidHigh=34;
}
int main(){
 unsigned cases=0;
 // Five adapter getters followed by six local GPU operations.
 for(unsigned fault=0;fault<34;++fault){
  IDirect3DDevice9 d;reset(d);
  if(fault>=1&&fault<=11)failAt=fault;
  if(fault>=12&&fault<=22)retireAt=fault-11;
  if(fault>=23&&fault<=33)hostChangeAt=fault-22;
  assert(!EnsureDirectInteropProbe(&d));
  const bool expect=fault==0;
  assert(bool(DirectInteropProbeToken)==expect);
  assert(bool(DirectInteropProbeTexture)==expect&&bool(DirectInteropProbeSurface)==expect&&bool(DirectInteropProbeFence)==expect);
  assert(bool(shared.clientInteropProbeToken)==expect&&!DirectInteropVerified);
  if(expect){shared.hostInteropProbeAckToken=DirectInteropProbeToken;assert(EnsureDirectInteropProbe(&d)&&R7VerifiedInteropCurrent());}
  reset(d);++cases;
 }
 {IDirect3DDevice9 d;reset(d);neverReady=1;assert(!EnsureDirectInteropProbe(&d)&&!DirectInteropProbeToken);reset(d);++cases;}
 {IDirect3DDevice9 d;reset(d);callback=[&](){assert(!EnsureDirectInteropProbe(&d));};
  assert(!EnsureDirectInteropProbe(&d)&&DirectInteropProbeToken);
  const auto old=DirectInteropProbeToken;
  shared.hostInteropProbeAckToken=old;assert(EnsureDirectInteropProbe(&d));
  ++shared.hostPid;assert(!R7VerifiedInteropCurrent()&&!EnsureDirectInteropProbe(&d)&&!DirectInteropProbeToken);
  assert(!EnsureDirectInteropProbe(&d)&&DirectInteropProbeToken!=old);
  shared.hostInteropProbeAckToken=old;assert(!EnsureDirectInteropProbe(&d)&&!R7VerifiedInteropCurrent());
  shared.hostInteropProbeAckToken=DirectInteropProbeToken;assert(EnsureDirectInteropProbe(&d));
  shared.hostInteropProbeAckToken=0;assert(!EnsureDirectInteropProbe(&d)&&!DirectInteropProbeToken);
  reset(d);++cases;}
 {IDirect3DDevice9 d;reset(d);d.onRelease=[](){++R7CoreRetirementSerial;};
  LUID luid{};assert(!QueryGameAdapterLuid(&d,luid)&&!DirectTransportFacts.adapterLuidKnown);
  reset(d);++cases;}
 // Same host/LUID cannot authorize another device, including a cached ACK.
 {IDirect3DDevice9 d,other;reset(d);assert(!EnsureDirectInteropProbe(&d)&&DirectInteropProbeToken);
  shared.hostInteropProbeAckToken=DirectInteropProbeToken;assert(EnsureDirectInteropProbe(&d));
  assert(!EnsureDirectInteropProbe(&other)&&R7ProbeDevice==&d);
  R7CoreDevice=&other;assert(!R7VerifiedInteropCurrent());
  assert(!EnsureDirectInteropProbe(&other)&&!DirectInteropProbeToken&&!d.texture.refs);
  assert(!EnsureDirectInteropProbe(&other)&&R7ProbeDevice==&other);
  reset(other);++cases;}
 // Format check must release failure outputs and stop after each retired callback.
 for(unsigned fault=0;fault<7;++fault){
  IDirect3DDevice9 d;reset(d);const auto owner=R7CoreRetirementSerial;
  if(fault>=1&&fault<=3)failAt=fault;
  if(fault>=4)retireAt=fault-3;
  assert(CanConvertForDirectTransport(&d,1,2,[&](){return owner==R7CoreRetirementSerial;})==(fault==0));
  assert(!d.refs&&steps==(fault?((fault-1)%3+1):3));reset(d);++cases;}
 std::cout<<"R7_INTEROP_PROBE_TRANSACTION_PASS "<<cases<<"\n";
}
'''
with tempfile.TemporaryDirectory() as td:
 cpp=Path(td)/"probe.cpp";exe=Path(td)/"probe"
 cpp.write_text(stub+release+retire+probe+convert+cases)
 subprocess.run(["g++","-std=c++17","-O0","-Wall","-Wextra","-Werror","-pedantic","-I",str(root),str(cpp),"-o",str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
