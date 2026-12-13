// IO fixture for verify_r26_live_direct_ownership.py. Production R9 control
// flow, Frame.v2 writer, producer EVENT, R13 seqlock read and ring scan are
// compiled verbatim in live_producer.inc; there is no second state machine.
#include "vr/ipc/protocol.hpp"
#include "vr/game/field_start_evidence.hpp"
namespace OutRunVR::FieldSky { bool Enabled() noexcept { return true; } }
#include "vr/ipc/direct_ack_r13.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#define CHECK(expr) do {if (!(expr)) { std::cerr << __LINE__ << ": " #expr "\n"; std::exit(1); }} while (false)
using DWORD = unsigned; using ULONGLONG = unsigned long long;
using LONG = std::int32_t; using HRESULT = int;
constexpr int S_OK=0, S_FALSE=1, E_FAIL=-1, D3DISSUE_END=1, D3DGETDATA_FLUSH=1;
bool FAILED(int x){return x < 0;} bool SUCCEEDED(int x){return x >= 0;}
void MemoryBarrier(){} LONG InterlockedIncrement(volatile LONG* x){return ++*x;}
unsigned GetCurrentProcessId(){return 23;}
ULONGLONG GetTickCount64(){static ULONGLONG n; return ++n;}
void Sleep(int){}
struct LARGE_INTEGER { std::int64_t QuadPart; };
void QueryPerformanceCounter(LARGE_INTEGER* q){q->QuadPart=42;}
namespace spdlog {template<class... T> void info(T...){}
                  template<class... T> void warn(T...){}}
namespace OutRunVRRenderer {
    unsigned GetActiveCadenceRequestId() noexcept {return 0;}
}
namespace OutRunVR::Pacing {bool Enabled(){return false;}
    void StampPublished(SharedRenderFrameState&, std::int64_t,bool) {}}
namespace Settings {bool VRTelemetry=false;}
struct IDirect3DDevice9 {} dev, *device=&dev;
int sourceRect, destRect, destWindowOverride, dirtyRegion;
struct IDirect3DQuery9 {
    HRESULT status=S_OK; int polls=0, issues=0, flags=0;
    HRESULT GetData(void*,int,DWORD f){++polls; flags|=f; return status;}
    HRESULT Issue(int){++issues; return S_OK;}
};
struct Slot {unsigned frameId=0, pendingFrameId=0;
    bool producerPending=false, published=false;
    IDirect3DQuery9* fence{}; int leftSurface=0,rightSurface=0;
    void* leftHandle{}; void* rightHandle{};};
std::array<IDirect3DQuery9,4> fences;
std::array<Slot,4> DirectTransportSlots;
unsigned ActiveDirectTransportSlot, DirectTransportGeneration=71, RenderFrameRunGeneration=51;
unsigned DirectTransportWidth=1600, DirectTransportHeight=1400, DirectTransportFormat=21;
unsigned DirectTransportRingBackpressure,DirectTransportFenceTimeouts, R13SafeAckBackpressure;
bool DirectTransportResourcesReady=true, R13FirstSafeAckBlockLogged, R13DirectCopyPathRejected;
HRESULT R13DirectCopyRejectHr;
int legacyCalls, trampolineCalls;
struct InternalPassScope {};
int BackBuffer=1, RightEyeSurface=2;
struct {unsigned Width=1920,Height=1080;} BackBufferDesc;
bool EnsureDirectTransportResources(IDirect3DDevice9*){
    if (!DirectTransportResourcesReady) {++DirectTransportGeneration; DirectTransportResourcesReady=true;}
    return true;
}
void ReleaseDirectTransportSlots() {
    DirectTransportResourcesReady=false;
    for (auto& s: DirectTransportSlots){s.published=s.producerPending=false; s.frameId=s.pendingFrameId=0;}
}
HRESULT StretchDirectEye(IDirect3DDevice9*,int,int){return S_OK;}
std::atomic<bool> R13OverlayReady{true};
struct {template<class T> T call(IDirect3DDevice9*,unsigned){++trampolineCalls;return false;}} R13ResolveDirectHook;
OutRunVR::SharedPoseState pose{};
auto* SharedState=&pose;
struct R13GpuCompletionSnapshot {std::uint32_t completedFrameId[4]{};};
enum class R13GpuCompletionReadResult {Unavailable, Ready, RetryAfterRebind};
OutRunVR::R13::DirectGpuAckState ack{};
auto* R13AckState=&ack;
bool R13EnsureAckState(){return true;} void R13ReleaseAckState(){}
unsigned StereoFrameCounter, PresentEpoch=1, beginDelta=1, DirectTransportFrames, DirectTransportFallbacks;
unsigned StereoComposeSuccess, StereoComposeFailure, R9MonoElisionFailureStreak,R9MonoElisionRecoveryCount;
bool stereo=true, hostReady=true, directOnlySetting=true, R9StereoSeeded=true;
bool R9FirstDirectOnlyWaitLogged, FirstDirectFallbackLogged, FirstStereoActiveLogged,FirstDirectDeferredLogged;
bool FrameRightDrawFailed, FrameStereoIncomplete, R9MonoElisionArmed,R9MonoBackupGap,R9MonoSeeded;
bool FrameHadWorldStereo=true,FrameHadDuplicatedDraw=true;
unsigned FrameStereoPoseSequence=5;
auto FrameFailureReason=OutRunVR::StereoFailureNone;
OutRunVRRenderer::LatchedStereoFrame FrameStereoMetadata{};
bool StereoWanted(){return stereo;} bool R9DirectOnlyTransport(){return directOnlySetting;}
bool HostDirectTransportReady(){return hostReady;} bool EnsureStereoResources(IDirect3DDevice9*){return true;}
bool ComposeSbs(IDirect3DDevice9*){return true;}
void R9Poison(OutRunVR::StereoFailureReason reason,const char*,int=0){FrameFailureReason=reason;FrameStereoIncomplete=true;}
const char* R9FailureName(OutRunVR::StereoFailureReason){return "";}
bool R9RestoreMonoBeforePresent(IDirect3DDevice9*,const char*){return true;}
void R9LogFirstFailure(const char*,int){} void MaybeLogSummary(){} void R9MaybeLogSummary(){}
void PublishStereoState(unsigned,bool,unsigned,unsigned){}
namespace OutRunVRD3D9ExUpgradeR13 {int NormalizeLegacyPresentResult(IDirect3DDevice9*,int hr){return hr;}}
OutRunVR::SharedRenderFrameRing ring{};
auto* RenderFrameRing=&ring;
bool EnsureRenderFrameState(){return true;} bool GameplayActive(){return true;}
void WriteGameBuildTag(OutRunVR::SharedRenderFrameState&){} void WriteGameMirrorClientRect(OutRunVR::SharedRenderFrameState&){}
const auto& latest(){return ring.slots[ring.latestSlot];}
int nativeHr=S_OK, nativeCalls=0, preDirect=0;
struct {template<class T,class... Args>T stdcall(Args...){
    ++nativeCalls;
    if (latest().flags & OutRunVR::RenderFramePresentInFlight)
        preDirect += (latest().flags & OutRunVR::RenderFrameDirectGpuTransport) != 0;
    return nativeHr;
}} PresentHook;

#include "live_producer.inc"

int main(int argc, char** argv){
    CHECK(argc==2);
    FrameStereoMetadata.valid=true;
    pose.hostPid=ack.hostPid=94;
    ack.transportGeneration=DirectTransportGeneration;
    ack.reserved[OutRunVR::R13::DirectGpuAckRunGenerationIndex]=RenderFrameRunGeneration;
    ack.reserved[OutRunVR::R13::DirectGpuAckGamePidIndex]=GetCurrentProcessId();
    for (unsigned i=0;i<4;++i) {
        auto& s=DirectTransportSlots[i]; s.fence=&fences[i];
        s.leftHandle=reinterpret_cast<void*>(std::uintptr_t(10+i));
        s.rightHandle=reinterpret_cast<void*>(std::uintptr_t(20+i));
    }
    const std::string scenario=argv[1];
    if(scenario=="slow-host"){
        for(unsigned i=0;i<4;++i){
            present(); CHECK(nativeCalls==int(i+1)); CHECK(preDirect==0);
            CHECK(latest().frameId==i+1 && (latest().flags & OutRunVR::RenderFrameDirectGpuTransport));
            CHECK(DirectTransportSlots[i].published && !DirectTransportSlots[i].producerPending);
            CHECK(fences[i].polls==1 && fences[i].flags==0);
        }
        auto seq=ring.publishSequence;
        for(int n=0;n<12;++n) present();
        CHECK(ring.publishSequence==seq);
        for(auto& f:fences) CHECK(f.issues==1);
        // Ahead is not an ACK of this particular slot. Nor is an exact frame
        // from a different game/run, host or allocation.
        ack.completedFrameId[2]=99; present();
        ack.completedFrameId[2]=3; ++ack.reserved[0]; present(); --ack.reserved[0];
        ++ack.reserved[1]; present(); --ack.reserved[1];
        ++ack.hostPid; present(); --ack.hostPid;
        ++ack.transportGeneration; present(); --ack.transportGeneration;
        CHECK(ring.publishSequence==seq && fences[2].issues==1);
        present();
        CHECK(latest().reserved[OutRunVR::RenderFrameDirectSlotIndex]==2);
        CHECK(fences[2].issues==2 && DirectTransportSlots[2].published);
    } else if(scenario=="descriptor-pressure"){
        for (int i=0; i<4; ++i) present();
        ack.completedFrameId[2]=3;
        present(); // frame 5 nominally maps to 0, but only texture 2 is free.
        CHECK(ring.slots[0].frameId==1 && ring.slots[1].frameId==2 &&
              ring.slots[2].frameId==5 && ring.slots[3].frameId==4);
        const auto seq=ring.publishSequence;
        stereo=false; present(); // Every direct descriptor still needs an ACK.
        CHECK(ring.publishSequence==seq);
        ++ack.reserved[0]; ack.completedFrameId[1]=2; present();
        CHECK(ring.publishSequence==seq); --ack.reserved[0];
        present(); // Menu/mono is allowed through the acknowledged slot.
        CHECK(ring.latestSlot==1 && latest().frameId==0);
        for(int i=0;i<8;++i) present();
        CHECK(ring.slots[0].frameId==1 && ring.slots[2].frameId==5 &&
              ring.slots[3].frameId==4);
    } else if(scenario=="timeout-and-error"){
        for(auto& f:fences) f.status=S_FALSE;
        auto& trace=OutRunVR::FieldSky::StartTrace;
        std::string receipt;
        trace.Source(13,1,1,2,3,4,5,6);
        auto observe=[&](unsigned i) {
            trace.Finish(1000+i,i,13,i,5,0,0,true,true,false,false,"fixture",
                         [&](const char* p,std::size_t n){ receipt.append(p,n); });
        };
        for(unsigned i=1;i<=5;++i) {present(); observe(i);}
        CHECK(preDirect==0 && ring.publishSequence==0 && !R9MonoElisionArmed);
        for(const auto& s:DirectTransportSlots) CHECK(s.producerPending && !s.published);
        fences[2].status=S_OK; present();
        CHECK(latest().frameId==6 && DirectTransportSlots[2].published);
        observe(6);
        fences[3].status=E_FAIL; present();
        observe(7);
        CHECK(R13DirectCopyPathRejected && latest().frameId==6);
        observe(8); // exercise the actual batch output, without an eighth Present
        for(unsigned i=1;i<=8;++i) {
            const auto expected="pending="+std::to_string(i)+" published="+
                (i==6 ? "6 " : "0 ");
            CHECK(receipt.find(expected)!=std::string::npos);
        }
    } else if(scenario=="failed-present"){
        nativeHr=E_FAIL; present();
        CHECK(preDirect==0 && !(latest().flags & OutRunVR::RenderFrameDirectGpuTransport));
        CHECK(!DirectTransportSlots[0].published && DirectTransportSlots[0].producerPending);
        CHECK(!R9MonoElisionArmed && nativeCalls==1);
    } else if(scenario=="wrap"){
        StereoFrameCounter=UINT32_MAX-4;
        for(int i=0;i<4;++i) present();
        CHECK(latest().frameId==UINT32_MAX);
        // ACKs remain zero. Do not overwrite those allocations under the old
        // generation after the counter repeats; stale ACK(1) cannot release 1.
        const auto old=DirectTransportGeneration;
        ack.completedFrameId[0]=1; present();
        CHECK(DirectTransportGeneration!=old && latest().frameId==1);
        for(int i=0;i<4;++i) present();
        CHECK(latest().frameId==4);
    } else if(scenario=="r13-pending"){
        R13OverlayReady.store(false); present();
        CHECK(!preDirect && ring.publishSequence==0 && legacyCalls==0 && trampolineCalls==0);
        R13OverlayReady.store(true); present();
        CHECK(latest().frameId==2 && DirectTransportSlots[1].published);
    } else if(scenario=="excluded-route"){
        R13OverlayReady.store(false); present();
        CHECK(legacyCalls==1 && trampolineCalls==1);
    } else if(scenario=="classic"){
        directOnlySetting=false; R13DirectCopyPathRejected=true; present();
        CHECK(nativeCalls==1 && !preDirect && latest().state==OutRunVR::StereoSbsActive);
        CHECK(!(latest().flags & OutRunVR::RenderFrameDirectGpuTransport));
    } else {CHECK(false);}
    std::cout << "PASS R26 live producer: " << scenario << '\n';
}
