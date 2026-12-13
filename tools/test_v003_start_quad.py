#!/usr/bin/env python3
"""Exercise the release host's direct-only transition and its actual receipt state."""
from pathlib import Path
import os, subprocess as sp, tempfile

root = Path(__file__).resolve().parents[1]
src = root/'vrhost/src'
host = (src/'main_r23.cpp').read_text()
base = (src/'main.cpp').read_text()
begin = host.index('// If Gameplay was announced before a releasable stereo')
end = host.index('// Classic recovery remains separate', begin)
route = host[begin:end]
# Holding the menu must not cause another desktop capture, GPU copy or ACK.
for forbidden in ('R23Capture(', 'R23RenderTheater(', 'Acquire(', 'Release(', 'AckDirect', 'R23RenderProjection('):
    assert forbidden not in route, forbidden
assert 'gameplay-bootstrap-local-quad' in route, 'LOCAL menu quad is discarded on direct-only bootstrap'
assert 'bootstrapQuad.Observe(' in host[host.index('const bool actualSubmittedLayer ='):host.index('fieldHost.StartHandoff(')]
assert host.index('bootstrapQuad.Reset();') < host.index('state = e->state;')
assert 'bootstrapQuad.Reset();' in host[host.index('if (directRunEpoch.Observe('):host.index('// R41: one pass identifies')]
assert host.count('menuQuadCandidate = true;')==1
assert host.index('menuQuadCandidate = true;') > host.index('const bool haveMenuMirrorFrame =')
assert 'if (!layerReady && directTransportOnly &&' in route and 'awaitingFirstGameplayStereo' in route
acq = base[base.index('void Acquire(SwapchainSet&'):base.index('void CreateShaders()')]
assert acq.index('xrAcquireSwapchainImage(s.handle') < acq.index('s.imageReceipt.Acquired();') < acq.index('xrWaitSwapchainImage(s.handle')
assert acq.index('CheckImageResult(xrReleaseSwapchainImage(s.handle') < acq.index('s.imageReceipt.Released();')
assert 'OutRunVrFinalTest::LastSubmittedInLocal' in host and 'actualFinalLayerKind == finalLayerKind' in host
for check in ('spatialCachesInvalidatedThisFrame', 'pendingReferenceSpaceChanges.empty()',
              'PendingFocusRecenter', 'PendingApplicationRecenter.load(', 'PendingGameRequestId.load(',
              'GetDeviceRemovedReason()', 'OutRunVrFinalTest::Context', 'OutRunVrFinalTest::Session',
              'XR_SESSION_STATE_FOCUSED', 'XR_VIEW_STATE_POSITION_TRACKED_BIT',
              'XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT', 'fs.shouldRender == XR_TRUE',
              'captureOutputGeneration_', 'ApplicationSpaceGeneration.load(', 'RenderFrameRunGenerationIndex'):
    assert check in host[host.index('const auto startupBasisPending ='):host.index('bool intentionalMonoProjection =')], check
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp)/'bootstrap'
    sp.run([os.environ.get('CXX','c++'), '-std=c++17','-Wall','-Wextra','-Werror','-pedantic',
            '-fsanitize=undefined','-fno-sanitize-recover=all','-O2','-I',str(src),
            str(root/'tools/tests/v003_start_quad.cpp'),'-o',str(exe)],check=True)
    sp.run([str(exe)],check=True)

# Compile the actual frame gates, transition branch and no-desktop finalizer
# against deterministic XR/GPU handles. In particular, never interpret a
# shouldRender=false frame as an empty bootstrap eligible for reconstruction.
dispatch = (src/'runtime/r32_direct_submit.hpp').read_text()
helper = dispatch[dispatch.index('inline XrResult EndEmptyStartupFrame('):dispatch.index('// Compatibility entry for the legacy')]
gate = host[host.index('const auto startupBasisPending ='):host.index('bool layerReady = false;', host.index('const auto startupBasisPending ='))]
submit = host[host.index('const bool emptyStartup ='):host.index('QueryPerformanceCounter(&ee);',host.index('const bool emptyStartup ='))]
counters = host[host.index('struct R23FinalCounters'):host.index('struct R23MetricWindow')]
fixture = (root/'tools/tests/v003_start_quad.cpp').read_text().split('int main()')[0] + r"""
#include <atomic>
#include <vector>
#include <string_view>
using XrCompositionLayerBaseHeader=XrCompositionLayerQuad;
struct XrFrameEndInfo {};
struct Gpu{int status{};int GetDeviceRemovedReason(){return status;}} gpu;
int ctx;
constexpr int XR_SESSION_STATE_FOCUSED=5,XR_TRUE=1,S_OK=0;
constexpr int R45MenuAnchorFlags=3,neededViews=3,XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT=4,
    XR_SPACE_LOCATION_POSITION_TRACKED_BIT=8,XR_VIEW_STATE_ORIENTATION_TRACKED_BIT=4,XR_VIEW_STATE_POSITION_TRACKED_BIT=8;
namespace OutRunVrR26RecenterHardening {
    bool PendingFocusRecenter{};std::atomic<bool> PendingApplicationRecenter{false};
    std::atomic<int> PendingGameRequestId{0};std::atomic<std::uint64_t> ApplicationSpaceGeneration{10};
}
namespace OutRunVrFinalTest {int Session=1,LocalSpace=2;Gpu* Device=&gpu;int* Context=&ctx;}
namespace OutRunVR {
    struct SharedRenderFrameState {unsigned clientPid{42},reserved[1]{5};};
    constexpr int RenderFrameRunGenerationIndex=0,PresentationGameplay=1;
}
namespace OutRunVrR23VerifiedBundle {enum class SourceKind{None};}
namespace OutRunVrR23RuntimeHardening {
    std::atomic<std::uint64_t> SubmissionSerial{78};
    int empty=0, receipts=0;
    int SubmitNoLayer(int,const XrFrameEndInfo*) { ++empty;return 0; }
    int RecordFinalSubmissionResult(int r,int f,OutRunVrR23VerifiedBundle::SourceKind,bool layer){
        assert(f==0&&!layer);++receipts;return r;
    }
}
namespace OutRunVrR32DirectSubmit {
    int polled=0;
    bool SyncAckDeviceOwner(){return true;}
    void PollCompletedAcks(){++polled;}
    int EndFrame(int,const XrFrameEndInfo*,bool visible){return visible?1:2;}
""" + helper + r"""
}
namespace OutRunVrR24BlackScreenGuard {
    std::uint64_t ExactProjectionSubmits{}, SoftGraceProjectionSubmits{}, DirectSafeProjectionSubmits{},
        LiveTheaterFallbacks{}, DirectFlatFallbacks{}, CachedLayerFallbacks{},
        EmergencyLayerFallbacks{}, EmptyFrameFallbacks{}, MixedValidatedSubmits{};
}
namespace OutRunVrR32DirectSubmit { std::uint64_t FastDirectSubmits{}; }
namespace OutRunVrR26RecenterHardening { std::uint64_t AnchoredStartupFallbacks{}; }
namespace OutRunVrSbsCaptureOverride {
    std::uint64_t LastEndFrameReceiptSerial{};
    bool LastEndFrameReceiptProjection{};
    std::uint32_t LastEndFrameReceiptLayerCount{};
}
""" + counters + r"""
std::uint64_t GetTickCount64(){return 229296;}
int main(){
 const char* direct="direct-only-no-classic-fallback";
 auto last=R23ReadFinalCounters();
 auto finalRoute=[&](){
    const auto after=R23ReadFinalCounters();
    auto kind=R23ActualFinalKind(last,after,direct); last=after; return std::string_view(kind);
 };
 assert(finalRoute()==direct);
 ++OutRunVrR26RecenterHardening::AnchoredStartupFallbacks;
 assert(finalRoute()=="fallback-r26-local-quad");
 ++OutRunVrSbsCaptureOverride::LastEndFrameReceiptSerial;
 assert(finalRoute()=="no-layer");
 ++OutRunVrSbsCaptureOverride::LastEndFrameReceiptSerial;
 OutRunVrSbsCaptureOverride::LastEndFrameReceiptLayerCount=1;
 assert(finalRoute()=="fallback-r19-quad");
 ++OutRunVrSbsCaptureOverride::LastEndFrameReceiptSerial;
 OutRunVrSbsCaptureOverride::LastEndFrameReceiptProjection=true;
 assert(finalRoute()=="fallback-r19-projection");
 ++OutRunVrR32DirectSubmit::FastDirectSubmits;
 assert(finalRoute()=="projection-direct-r32-fast");
 for(int mode=0;mode<26;mode++){
    Bridge bootstrapQuad;
    Tick menu{1,2,3,&gpu,&ctx,10,2,1,42,5,229125,1000000000,true};
    XrCompositionLayerQuad quad{};
    bootstrapQuad.Observe(menu,quad,Receipt{0,77,78,true,true,true,0,0},true,false);
    bool theaterBlocked=false,running=true,exitRequested=false,directTransportOnly=true,spatialCachesInvalidatedThisFrame=false,
        needTrackedRaceOrigin=false,awaitingFirstGameplayStereo=true,layerReady=false,bootstrapQuadHeld=false;
    int waitResult=0,beginResult=0,headResult=0,viewsResult=0,vc=2,state=5,session=1,localSpace=2,presentation=1;
    unsigned gamePid=42,publishedClientPid=42;
    std::vector<int> pendingReferenceSpaceChanges;
    struct {int shouldRender=1;XrTime predictedDisplayTime=1171000000;} fs;
    struct {int locationFlags=15;} head;
    struct {int viewStateFlags=15;} vs;
    struct {Gpu* device_=&gpu;int* context_=&ctx;std::uint64_t captureOutputGeneration_=2;
       struct {int handle=3;ImageReceipt imageReceipt{1,1};} theater_;} compositor;
    struct {bool ready=true;bool Read(OutRunVR::SharedRenderFrameState&){return ready;}} renderFrames;
    Tick quadTick{};
    const XrCompositionLayerBaseHeader* layers[1]{};
    const char* finalLayerKind="none";
    XrFrameEndInfo end{};
    using namespace OutRunVrR26RecenterHardening;
    gpu.status=0;PendingFocusRecenter=false;PendingApplicationRecenter=false;PendingGameRequestId=0;
    switch(mode){
        case 1:fs.shouldRender=0;break;case 2:spatialCachesInvalidatedThisFrame=true;break;
        case 3:pendingReferenceSpaceChanges.push_back(123);break;case 4:PendingFocusRecenter=true;break;
        case 5:PendingApplicationRecenter=true;break;case 6:PendingGameRequestId=123;break;
        case 7:state=4;break;case 8:head.locationFlags=3;break;case 9:vs.viewStateFlags=3;break;
        case 10:waitResult=1;break;case 11:beginResult=1;break;case 12:headResult=1;break;
        case 13:viewsResult=1;break;case 14:vc=1;break;case 15:exitRequested=true;break;
        case 16:publishedClientPid=53;break;case 17:gpu.status=-1;break;case 18:renderFrames.ready=false;break;
        case 19:needTrackedRaceOrigin=true;break;case 20:directTransportOnly=false;break;
        case 21:layerReady=true;break;case 22:awaitingFirstGameplayStereo=false;break;
        case 23:fs.predictedDisplayTime=1500000000;break;
        case 24:layerReady=true;PendingGameRequestId=123;break;
        case 25:spatialCachesInvalidatedThisFrame=true;awaitingFirstGameplayStereo=false;break;
    }
""" + gate + route + submit + r"""
    assert(bootstrapQuadHeld==(mode==0));
    assert(layers[0]==(mode==0?&quad:nullptr));
    assert((std::string_view(finalLayerKind)=="gameplay-bootstrap-local-quad")==bootstrapQuadHeld);
    const bool block=(mode>=2&&mode<=6)||mode==19||mode==25;
    assert(endResult==(mode==1?2:block?0:1));
    assert((std::string_view(finalLayerKind)=="direct-empty-spatial-change")==block);
 }
 using namespace OutRunVrR23RuntimeHardening;
 assert(receipts==7&&empty==7&&OutRunVrR32DirectSubmit::polled==7);
 std::cout<<"PASS: actual host eligibility and direct bootstrap branch; 26 modes, 7 guarded spatial misses; hidden, normal fallback, first stereo and R26/R19 labels preserved\n";
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp)/'host'
    sp.run([os.environ.get('CXX','c++'),'-std=c++17','-Wall','-Wextra','-Werror','-pedantic',
            '-fsanitize=undefined','-fno-sanitize-recover=all','-O2','-I',str(src),'-x','c++','-','-o',str(exe)],
            input=fixture,text=True,check=True)
    sp.run([str(exe)],check=True)
