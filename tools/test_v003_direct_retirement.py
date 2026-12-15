#!/usr/bin/env python3
"""Run the shipping reader, XR transition/selection and R32 -> R13 ACK bodies.

Only OS mappings, clocks, D3D11 queries and unrelated display side effects
are stubs. An unsignaled query or failed publication is not an ACK.
"""
from pathlib import Path
import os
import subprocess as sp
import tempfile

root = Path(__file__).resolve().parents[1]
vr = root / 'vrhost/src'
def read(p):
    return p.read_text(encoding='utf-8')

def part(src, start, stop):
    at = src.index(start)
    return src[at:src.index(stop, at)]

host = read(vr / 'main_r23.cpp')
host_base = read(vr / 'main.cpp')
gpu = read(vr / 'runtime/r32_direct_submit.hpp')
ipc = read(vr / 'runtime/d3d9ex_direct_passthrough.hpp')
producer = read(root / 'src/vr/d3d9/stereo_renderer_r13.cpp')
def tail(s, start):
    return s[s.index(start)+len(start):]

source = r"""
#include "src/vr/ipc/protocol.hpp"
#include "src/vr/ipc/direct_ack_r13.hpp"
#include "runtime/direct_ack_device_epoch.hpp"
#include "runtime/direct_run_epoch.hpp"
#include "runtime/direct_ring_latest.hpp"
#include "runtime/direct_ring_skip_ack.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <utility>
#include <cstring>
#include <iostream>

using namespace OutRunVR;
using Frame = SharedRenderFrameState;
SharedRenderFrameRing ring;
R13::DirectGpuAckState receipts;
using LONG = std::uint32_t;
using ULONGLONG = std::uint64_t;
inline void MemoryBarrier() {}
struct LARGE_INTEGER {std::int64_t QuadPart;};
bool QueryPerformanceCounter(LARGE_INTEGER* now){now->QuadPart=15000;return true;}
inline LONG InterlockedIncrement(volatile LONG* value){return ++*value;}
inline ULONGLONG GetTickCount64(){static ULONGLONG tick=100;return tick+=20;}
struct RenderFrameReader {
    const SharedRenderFrameRing* state_ = &ring;
""" + part(tail(host_base, 'class RenderFrameReader'), 'bool Read(', 'HANDLE mapping_ =') + r"""
};
namespace OutRunVrD3D9ExDirectPassthrough {
    auto* FrameRing = &ring;
    auto* DirectAckState = &receipts;
    bool mapOK=true, publishOK=true;
    unsigned writes[4]{}, attempts=0;
    bool EnsureFrameRing(){return mapOK;}
    bool EnsureDirectAckState(){++attempts;return publishOK;}
    unsigned GetCurrentProcessId(){return 700;}
    void PublishLegacyConsumedFrame(const Frame& f){++writes[f.reserved[RenderFrameDirectSlotIndex]];}
""" + part(ipc, 'inline bool BeginAckWrite(', 'inline bool EnsureDirectAckState(') + part(ipc, 'inline bool PublishCompletedFrame(', 'inline bool EnsureSharedEyeCacheSlot(') + r"""
}
namespace game {
    struct Slot { bool published=true, producerPending=false;
                  unsigned frameId=0,leftHandle=3,rightHandle=4; };
    std::array<Slot,4> DirectTransportSlots{};
    unsigned ActiveDirectTransportSlot=0;
    bool DirectTransportResourcesReady=true;
    auto* RenderFrameRing=&ring;
    auto* R13AckState=&receipts;
    SharedPoseState shared;
    auto* SharedState=&shared;
    unsigned DirectTransportGeneration=8,RenderFrameRunGeneration=40;
    unsigned GetCurrentProcessId(){return ring.clientPid;}
    bool R13EnsureAckState(){return true;}
    void R13ReleaseAckState(){}
""" + part(producer, 'struct R13GpuCompletionSnapshot', 'namespace\n') + part(producer,'enum class R13GpuCompletionReadResult','bool ResolveDirectTransportR13(') + r"""
    bool recycled(unsigned slot, unsigned frame){
        R13GpuCompletionSnapshot s;
        return R13ReadGpuCompletionSnapshotWithRebind(s) &&
            R13SlotCompletionMatches(s.completedFrameId[slot], frame);
    }
}

using HRESULT=int;
constexpr int S_OK=0, S_FALSE=1, D3D11_ASYNC_GETDATA_DONOTFLUSH=1, D3D11_QUERY_EVENT=2;
bool SUCCEEDED(int hr){return hr>=0;}
struct D3D11_QUERY_DESC{int Query;};
struct ID3D11Query {int result=S_FALSE; void Release(){delete this;}};
struct Ref {void AddRef(){} void Release(){}};
struct ID3D11Device: Ref {
    int CreateQuery(D3D11_QUERY_DESC* desc, ID3D11Query** out){
        assert(desc->Query==D3D11_QUERY_EVENT);*out=new ID3D11Query;return S_OK;
    }
} device;
struct ID3D11DeviceContext: Ref {
    void End(ID3D11Query* q){q->result=S_FALSE;}
    int GetData(ID3D11Query* q,void*,int,int){return q->result;}
    void Flush(){}
} context;
namespace OutRunVrFinalTest {auto* Device=&device;auto* Context=&context;}
namespace OutRunVrR23VerifiedBundle {void Invalidate(){}}
namespace OutRunVrR26RecenterHardening {void InvalidateFallbackAnchor(){}}
""" + part(gpu,'namespace OutRunVrR32DirectSubmit\n{','inline bool MetadataValid(') + r"""
}
namespace fence=OutRunVrR32DirectSubmit;
namespace ack=OutRunVrD3D9ExDirectPassthrough;
""" + part(host,'bool R23UsableGameplayBootstrapFrame(', 'std::uint64_t R23CachedProjectionSubmits') + part(host,'bool R36FirstDirectBootstrapLogged', 'void R23ReleaseDirectHoldResources') + r"""
struct Loop {
    RenderFrameReader renderFrames;
    bool directTransportOnly=true;
    ClientPresentationMode lastPresentation=PresentationTheater;
    struct Shared {
        ClientPresentationMode requested=PresentationGameplay;
        auto Presentation() const{return requested;}
        struct Meta {unsigned frame;};
        Meta ReadStereoMeta()const{return {9999};}
    } shared;
    struct Compositor {void ReferenceSpaceChanged(){}} compositor;
    struct Theater {bool accepted=false;void Enter(bool){}} theaterCenter;
    struct Quad {void Reset(){}} bootstrapQuad;
    bool matchedStereoValid=false,cachedProjectionValid=false,cachedMenuProjectionValid=false;
    bool awaitingFirstGameplayStereo=false,menuProjectionAnchorValid=false,refreshMenuAnchorAfterLocate=false;
    unsigned cachedProjectionRenderedMs=0,lastStereoMatchMs=0;
""" + part(host,'std::uint32_t lastProcessedStereoFrame = 0;', 'ULONGLONG lastStereoMatchMs =') + r"""
    void tick(){
""" + part(tail(host,'if (exitRequested && GetTickCount64() - exitRequestMs > 2000) break;'),'','if (!running) { Sleep(10);') + r"""
    }
    void stop(){
""" + part(tail(host, 'R23RetireSessionDirectGpu(compositor);'),'','}\n                    else if (state == XR_SESSION_STATE_EXITING') + r"""
    }
    void invalidate(){
""" + part(tail(host,'const auto invalidateSpatialCaches ='), 'OutRunVrR23VerifiedBundle::Invalidate();','spatialCachesInvalidatedThisFrame = true;') + r"""
    }
    void present(ClientPresentationMode mode){
        shared.requested=mode;
""" + part(host,'const auto requestedPresentation = shared.Presentation();','// ReferenceSpaceChanged() on a presentation') + r"""
    }
    unsigned select(){
""" + part(host, 'OutRunVR::SharedRenderFrameState before{};\n                    bool have =', 'constexpr std::uint32_t need =') + r"""
        return have ? before.frameId : 0;
    }
};
unsigned failures=0, checks=0;
#define CHECK(x) do {++checks; if(!(x)){ ++failures; std::fprintf(stderr,"FAIL line %d: %s\n", __LINE__, #x); }}while(false)
void reset(unsigned run=40,unsigned pid=900,unsigned generation=8){
    fence::ReleasePending();
    fence::Pending={};
    fence::ActiveAckGeneration=0;fence::ActiveAckRunGeneration=0;fence::ActiveAckGamePid=0;
    ack::mapOK=ack::publishOK=true;
    for(auto& n:ack::writes)n=0;
    ack::attempts=0;
    receipts={};
    game::shared.hostPid=700;
    game::DirectTransportGeneration=generation;game::RenderFrameRunGeneration=run;
    ring={};ring.clientPid=pid;ring.reserved0=run;
    ring.magic=RenderFrameMagic;ring.protocolVersion=RenderFrameProtocolVersion;
    ring.structSize=sizeof(ring);ring.slotCount=RenderFrameRingSize;
    for(auto& f:ring.slots){
        f.magic=RenderFrameMagic; f.protocolVersion=RenderFrameProtocolVersion;
        f.structSize=sizeof(f);f.clientPid=pid;f.reserved[RenderFrameRunGenerationIndex]=run;
    }
}
Frame& put(unsigned slot,unsigned id){
    auto& f=ring.slots[slot];ring.latestSlot=slot;
    f.state=StereoSbsActive;f.frameId=id;f.sourcePoseSequence=200;
    f.presentationMode=PresentationGameplay;f.presentQpc=12345;
    f.flags=RenderFrameDirectGpuTransport|RenderFrameStereoComplete|RenderFrameWorldStereo|
            RenderFrameDrawDuplicated|RenderFrameEffectivePoseValid;
    f.reserved[RenderFrameDirectWidthIndex]=f.backbufferWidth=2496;
    f.reserved[RenderFrameDirectHeightIndex]=f.backbufferHeight=2688;
    f.reserved[RenderFrameDirectSlotIndex]=slot;
    f.reserved[RenderFrameDirectLeftHandleIndex]=slot+1;
    f.reserved[RenderFrameDirectRightHandleIndex]=slot+5;
    f.reserved[RenderFrameDirectGenerationIndex]=game::DirectTransportGeneration;
    game::ActiveDirectTransportSlot=slot;game::DirectTransportSlots[slot].frameId=id;
    unsigned descriptor=88;
    assert(game::R26SelectFrameDescriptor(id,true,false,descriptor)&&descriptor==slot);
    return f;
}
void fill(unsigned n=101){for(unsigned i=0;i<4;i++)put(i,n+i);}
void readEyes(Frame f){assert(fence::BeginProducerRead(f));fence::EndProducerRead(f);}
int main(){
    { // START must not acknowledge or skip its own first complete projection.
        reset(); Loop h; put(3,101);h.present(PresentationGameplay);
        CHECK(h.lastProcessedStereoFrame==0);CHECK(h.select()==101);
        CHECK(!game::recycled(3,101));CHECK(ack::writes[3]==0);
    }
    {
        reset(); Loop h;fill();h.present(PresentationGameplay);
        CHECK(h.select()==104);
        for(unsigned i=0;i<3;i++)CHECK(game::recycled(i,101+i));
        CHECK(!game::recycled(3,104));
        unsigned marker=0;CHECK(game::R26SelectFrameDescriptor(0,false,false,marker)&&marker<3);
    }
    for(int boundary=0;boundary<3;++boundary){
        reset(); Loop h;h.lastPresentation=PresentationGameplay;h.lastProcessedStereoFrame=100;
        fill();
        if(boundary==0)h.stop();
        if(boundary==1)h.invalidate();
        if(boundary==2)h.present(PresentationTheater);
        CHECK(h.lastProcessedStereoFrame==104);
        for(unsigned i=0;i<4;++i)CHECK(game::recycled(i,101+i));
        CHECK(h.select()==0);
        put(2,105);h.present(PresentationGameplay);CHECK(h.select()==105);
    }
    for(int mode=0;mode<2;++mode){ // IPC unavailable during skip: a newer projection races ahead.
        reset();Loop h; fill();h.lastPresentation=PresentationGameplay;
        if(mode==0)ack::publishOK=false;else ack::mapOK=false;
        CHECK(h.select()==104);h.lastProcessedStereoFrame=104;
        h.tick();CHECK(!game::recycled(1,102));ack::mapOK=ack::publishOK=true;
        h.tick();h.tick();CHECK(h.select()==0);
        for(unsigned i=0;i<3;i++){CHECK(game::recycled(i,101+i));CHECK(ack::writes[i]==1);}
        CHECK(ack::writes[3]==0);
    }
    { // A real producer read stays on its own EVENT across skip + invalidation.
        reset(); Loop h;fill();readEyes(ring.slots[0]);
        CHECK(h.select()==104);h.stop();h.tick();fence::PollCompletedAcks();
        CHECK(!game::recycled(0,101));CHECK(game::recycled(1,102));CHECK(game::recycled(3,104));
        fence::Pending[0].fence->result=S_OK;
        ack::publishOK=false;fence::PollCompletedAcks();h.tick();CHECK(!game::recycled(0,101));
        ack::publishOK=true;fence::PollCompletedAcks();h.tick();
        CHECK(game::recycled(0,101));CHECK(ack::writes[0]==1);
    }
    { // Slot becomes sampled while a never-read retry is outstanding.
        reset();Loop h;fill();ack::publishOK=false;CHECK(h.select()==104);
        readEyes(ring.slots[0]);ack::publishOK=true;h.tick();
        CHECK(!game::recycled(0,101));CHECK(game::recycled(2,103));
        fence::Pending[0].fence->result=-1;fence::PollCompletedAcks();h.invalidate();h.tick();
        CHECK(ack::writes[0]==0);CHECK(ack::writes[3]==1);
    }
    for(int mode=0;mode<3;mode++){
        reset();Loop h;fill();ack::publishOK=false;CHECK(h.select()==104);h.lastProcessedStereoFrame=104;
        if(mode==0){for(auto& f:ring.slots)f.reserved[RenderFrameDirectGenerationIndex]=9;}
        if(mode==1){++ring.reserved0;for(auto& f:ring.slots)++f.reserved[RenderFrameRunGenerationIndex];}
        if(mode==2){++ring.clientPid;for(auto& f:ring.slots)++f.clientPid;}
        ack::publishOK=true;h.tick();CHECK(!receipts.transportGeneration);
    }
    { // A seqlock collision must neither lose the drain nor expose old pixels.
        reset();Loop h;fill();ring.publishSequence=1;h.invalidate();CHECK(!receipts.transportGeneration);
        ring.publishSequence=2;h.tick();CHECK(h.lastProcessedStereoFrame==104);
        for(unsigned i=0;i<4;i++)CHECK(game::recycled(i,101+i));
        CHECK(h.select()==0);
    }
    { // Last descriptor is a mono marker, not the direct cursor.
        reset();Loop h;put(2,21);put(3,22);ring.latestSlot=0;h.stop();
        CHECK(game::recycled(2,21));CHECK(game::recycled(3,22));CHECK(h.lastProcessedStereoFrame==22);
    }
    {
        reset();Loop h;h.lastProcessedStereoFrame=0xfffffffdU;
        put(2,0xfffffffeU);put(1,0xffffffffU);put(0,1);h.invalidate();
        CHECK(h.lastProcessedStereoFrame==1);CHECK(game::recycled(2,0xfffffffeU));
        CHECK(game::recycled(1,0xffffffffU));CHECK(game::recycled(0,1));
        put(3,2);CHECK(h.select()==2);
    }
    {
        reset();Loop h;h.directTransportOnly=false;fill();h.present(PresentationGameplay);
        CHECK(h.lastProcessedStereoFrame==104);h.invalidate();h.stop();h.tick();CHECK(!receipts.transportGeneration);
    }
    { // A last published direct frame may already carry Theater telemetry.
        reset();Loop h;h.lastPresentation=PresentationGameplay;
        put(2,61).presentationMode=PresentationTheater;
        h.present(PresentationTheater);
        CHECK(game::recycled(2,61));CHECK(h.lastProcessedStereoFrame==61);
    }
    { // The old XR discard cannot cross a restart while its ring was torn.
        reset();Loop h;put(3,301);CHECK(h.select()==301);
        h.lastProcessedStereoFrame=301;ring.publishSequence=1;h.stop();
        reset(41,901,1);put(3,1);h.tick();h.present(PresentationGameplay);
        CHECK(h.select()==1);CHECK(ack::writes[3]==0);
    }
    { // A torn older row cannot turn the next stable frame into a discard.
        reset();Loop h;for(unsigned i=1;i<4;i++)put(i,101+i);
        ring.slots[1].sequence=1;h.invalidate();
        ring.slots[1].sequence=2;
        put(0,105);h.tick();
        CHECK(h.select()==105);CHECK(ack::writes[0]==0);
        for(unsigned i=1;i<4;++i)CHECK(game::recycled(i,101+i));
    }
    { // Old EVENT blocks slot reuse across reset until it safely completes.
        reset();Loop h;readEyes(put(0,32));game::DirectTransportGeneration=9;
        put(0,33);put(1,34);CHECK(h.select()==34);h.lastProcessedStereoFrame=34;
        h.tick();CHECK(!game::recycled(0,33));fence::Pending[0].fence->result=S_OK;
        fence::PollCompletedAcks();h.tick();CHECK(game::recycled(0,33));
        CHECK(ack::writes[0]==1 && receipts.transportGeneration==9);
    }
    { // The newest frame is never released via an older stale skip mask.
        reset();Loop h;fill();ack::publishOK=false;CHECK(h.select()==104);
        put(0,105);ack::publishOK=true;h.tick();
        CHECK(!game::recycled(0,105));CHECK(ack::writes[0]==0);
        CHECK(game::recycled(1,102) && game::recycled(2,103));
    }
    { // Never turn in-flight, physically inconsistent or foreign rows into ACKs.
        reset();Loop h;fill();
        ring.slots[0].flags|=RenderFramePresentInFlight;
        ring.slots[1].reserved[RenderFrameDirectSlotIndex]=3;
        ring.slots[2].reserved[RenderFrameDirectGenerationIndex]=7;
        h.invalidate();CHECK(ack::writes[0]+ack::writes[1]+ack::writes[2]==0);
        CHECK(ack::writes[3]==1 && game::recycled(3,104));
    }
    { // No prior producer observed: shutdown of empty origin cannot retire the next owner.
        reset();Loop h;
        h.lastPresentation=PresentationUnknown;ring.reserved0=0;ring.clientPid=0;
        h.present(PresentationTheater);
        reset(41,901,1);put(0,1).presentQpc=20000;
        h.tick();h.present(PresentationGameplay);
        CHECK(h.select()==1);CHECK(ack::writes[0]==0);
    }
    { // Mono latestSlot at a real exit with old ring entries still eligible.
        reset();Loop h;h.lastPresentation=PresentationGameplay;
        put(2,61).presentQpc=12500;ring.latestSlot=1;
        ring.slots[1].presentQpc=12600;ring.slots[1].presentationMode=PresentationTheater;
        ring.slots[0].sequence=1;h.present(PresentationTheater);ring.slots[0].sequence=2;
        put(0,62).presentQpc=20000;h.tick();h.present(PresentationGameplay);
        CHECK(h.select()==62);CHECK(ack::writes[0]==0);CHECK(game::recycled(2,61));
    }
    { // Entire ring unavailable at invalidate; fresh producer finishes after a new stable origin.
        reset();Loop h;put(2,61).presentQpc=12500;CHECK(h.select()==61);
        ring.publishSequence=1;h.invalidate();ring.publishSequence=2;
        put(0,62).presentQpc=20000;h.tick();h.present(PresentationGameplay);
        CHECK(h.select()==62);CHECK(ack::writes[0]==0);CHECK(game::recycled(2,61));
    }
    std::fprintf(stderr,"R41 focused: %u checks, %u failures\n",checks,failures);
    { // External deterministic validation only: every length/order, rollover, EVENT splits and transport fault.
        std::cout.setstate(std::ios_base::failbit); // Avoid repeated synthetic transition output.
        unsigned scenarios=0;
        std::array<unsigned,4> order{0,1,2,3};
        do {
            for(unsigned n=1;n<=4;n++)for(unsigned path=0;path<4;path++)
            for(unsigned mode=0;mode<3;mode++)for(unsigned seed=0;seed<2;seed++)
            for(unsigned sampled=0;sampled<(1u<<n);sampled++){
                if(path==0&&(sampled&(1u<<(n-1))))continue;
                reset();Loop h;
                unsigned id=seed ? 0xfffffffdU : 100;
                h.lastProcessedStereoFrame=id;
                unsigned ids[4]{};
                for(unsigned i=0;i<n;i++){
                    if(!++id)++id;
                    unsigned s=order[i];ids[s]=id;put(s,id);
                    if(sampled&(1u<<i))readEyes(ring.slots[s]);
                }
                if(mode==1)ack::mapOK=false;
                if(mode==2)ack::publishOK=false;
                if(path==0){
                    h.present(PresentationGameplay);CHECK(h.select()==id);
                    CHECK(ack::writes[order[n-1]]==0);
                    h.lastProcessedStereoFrame=id;
                } else {
                    h.lastPresentation=PresentationGameplay;
                    if(path==1)h.stop();
                    if(path==2)h.invalidate();
                    if(path==3)h.present(PresentationTheater);
                    CHECK(h.lastProcessedStereoFrame==id);
                }
                h.tick();fence::PollCompletedAcks();
                ack::mapOK=ack::publishOK=true;
                h.tick();fence::PollCompletedAcks();
                if(!path)readEyes(ring.slots[order[n-1]]);
                for(unsigned i=0;i<n;i++){
                    unsigned s=order[i];bool held=(sampled&(1u<<i))||(!path&&i==n-1);
                    CHECK(game::recycled(s,ids[s])==!held);
                    if(held)fence::Pending[s].fence->result=S_OK;
                }
                fence::PollCompletedAcks();h.tick();fence::PollCompletedAcks();h.tick();
                for(unsigned i=0;i<n;i++){
                    unsigned s=order[i];CHECK(game::recycled(s,ids[s]));
                    CHECK(ack::writes[s]==1);
                }
                CHECK(h.select()==0);
                ++scenarios;
            }
        }while(std::next_permutation(order.begin(),order.end()));
        std::fprintf(stderr,"R41 ordering/rollover/ownership stress: %u scenarios\n",scenarios);
    }
    fence::ReleasePending();
    std::fprintf(stderr,"R41 host/IPC/producer: %u checks, %u failures\n",checks,failures);
    return failures?1:0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)/'retire.cpp'
    path.write_text(source,encoding='utf-8')
    target = Path(tmp)/'retire'
    sp.run([os.environ.get('CXX','c++'),'-std=c++17','-O2','-Wall','-Wextra','-Werror',
            '-pedantic','-fsanitize=undefined','-fno-sanitize-recover=all',
            '-DOUTRUN_VR_R26_HUD_COMPARE=1','-I',str(root),'-I',str(vr),
            str(path),'-o',str(target)],check=True)
    raise SystemExit(sp.run([str(target)]).returncode)

