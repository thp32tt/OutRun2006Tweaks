#!/usr/bin/env python3
"""Execute release-host function bodies against deterministic mock DXGI/XR/IPC results."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "vrhost/src"
M, H, R, S = [(SRC / f).read_text(encoding="utf-8") for f in
               ("main.cpp", "main_r23.cpp", "runtime/r26_recenter_hardening.hpp", "runtime/sbs_capture_override.hpp")]

def function(src, sig):
    start = src.index(sig)
    begin = src.index("{", start)
    depth = 0
    for i in range(begin, len(src)):
        if src[i] == "{":
            depth += 1
        elif src[i] == "}":
            depth -= 1
            if not depth:
                return src[start:i+1]
    raise ValueError(sig)

def cpp(fragment, scenarios, receipt_prefix=None):
    with tempfile.TemporaryDirectory() as tmp:
        p = Path(tmp)
        source = p / "mock.cpp"
        source.write_text(fragment, encoding="utf-8")
        binary = p / ("mock.exe" if os.name == "nt" else "mock")
        compiler = os.environ.get("CXX") or next((c for c in ("g++", "clang++", "cl") if shutil.which(c)), None)
        if not compiler:
            raise RuntimeError("C++ compiler required")
        if Path(compiler).stem.lower() == "cl":
            args = [compiler, "/nologo", "/std:c++17", "/EHsc", f"/I{SRC}", str(source), f"/Fe:{binary}"]
        else:
            args = [compiler, "-std=c++17", "-pthread", "-I", str(SRC), str(source), "-o", str(binary)]
        subprocess.run(args, cwd=p, check=True)
        failed = []
        for scenario in scenarios:
            run = subprocess.run([str(binary), str(scenario)], capture_output=True, text=True)
            if receipt_prefix:
                receipt=[x for x in run.stderr.splitlines() if x.startswith(receipt_prefix)]
                if len(receipt)!=1: raise AssertionError((scenario,receipt))
                print(receipt[0], flush=True)
            if run.returncode:
                failed.append((scenario, run.stderr[-600:]))
        if failed:
            raise AssertionError(failed)

preamble = r"""
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <thread>
#include "runtime/recenter_generation.hpp"
using LONG=int; using DWORD=unsigned; using XrSession=int; using XrSpace=int;
using XrTime=int; using XrInstance=int; using XrResult=int; using XrSpaceLocationFlags=int;
struct XrVector3f {float x,y,z;}; struct XrQuaternionf{float x,y,z,w;};
struct XrPosef{XrQuaternionf orientation; XrVector3f position;};
constexpr int XR_NULL_HANDLE=0, XR_TYPE_SPACE_LOCATION=1, XR_TYPE_REFERENCE_SPACE_CREATE_INFO=2,
 XR_SPACE_LOCATION_ORIENTATION_VALID_BIT=1, XR_SPACE_LOCATION_POSITION_VALID_BIT=2,
 XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT=4, XR_SPACE_LOCATION_POSITION_TRACKED_BIT=8,
 XR_REFERENCE_SPACE_TYPE_LOCAL=4, XR_SUCCESS=0;
#define XR_FAILED(x) ((x)<0)
#define XR_SUCCEEDED(x) ((x)>=0)
struct XrSpaceLocation{int type, locationFlags; XrPosef pose;};
struct XrReferenceSpaceCreateInfo{int type,referenceSpaceType; XrPosef poseInReferenceSpace;};
int flags=3, creates=0, destroys=0, sessionResult=0, instanceResult=0, instanceDestroys=0, sessionDestroys=0;
XrPosef located{{0,0,0,1},{}}, created{}; int createResult=0;
int xrLocateSpace(int,int,int,XrSpaceLocation* l){l->locationFlags=flags;l->pose=located;return 0;}
int xrCreateReferenceSpace(int, XrReferenceSpaceCreateInfo* i,int* s){created=i->poseInReferenceSpace;if(createResult)return createResult; *s=20+ ++creates;return 0;}
int xrDestroySpace(int){++destroys;return 0;} int xrDestroyInstance(int){++instanceDestroys;return instanceResult;}
namespace OutRunVrFinalTest {int BaseLocalSpace=10, LocalSpace=10,Session=1; bool LastSubmittedInLocal=false, LastFrameHadLayer=false;}
namespace OutRunVrSbsCaptureOverride {DWORD pid=99; DWORD FindGamePid(){return pid;}}
namespace OutRunVR::RecenterIpc {struct Channel{std::atomic<int> requested{3},received{3},applied{0},calls{0};
 std::atomic<bool> holdAck{false}, insideAck{false};
 bool Pending(int& id,unsigned& pid){id=requested;pid=99;return id!=0 && id!=received;}
 void MarkReceived(int id){insideAck=true;while(holdAck)std::this_thread::yield();received=id;}
 bool RequeueReceived(int id){++calls;if(received!=id || requested!=id) return false;received=0;return true;}
 void MarkApplied(int id){applied=id;}
}; Channel& SharedChannel(){static Channel c;return c;}}
#define CHECK(x) do {if(!(x)){std::cerr<<"failed line "<<__LINE__<<": " #x;return 1;}}while(0)
"""
# Pull local ownership, recenter, and terminal cleanup from production; only the
# IO and XR runtime calls below them are replaced.
recenter = (preamble + R[R.index("namespace OutRunVrR26RecenterHardening"):R.index("    inline bool EnsureFallbackAnchor")] + "}\n")
teardown = r"""
#include "runtime/host_terminal_recovery.hpp"
struct D3DObjects{};
using OutRunVrHostRecovery::Drain; Drain gpu=Drain::Complete;
Drain DrainHostGraphics(const D3DObjects&){return gpu;}
int xrDestroySession(int){++sessionDestroys;if(!sessionResult)OutRunVrR26RecenterHardening::ResetSessionState();return sessionResult;}
""" + function(M, "bool TeardownHostXr(")
seed = r"""
using namespace OutRunVrR26RecenterHardening;
void accept(){PendingGameRequestId=3;PendingGameRequesterPid=99;PendingGameTargetGeneration=0;
QueueApplicationRecenter(ApplicationRecenterSourceGame);}
"""
class HostEdgeMock(unittest.TestCase):
    def test_race_focus_keeps_the_forward_basis(self):
        # Exercise the actual frame transaction on baseline as well as fixed hosts.
        declarations=H[H.index("        bool refreshMenuAnchorAfterLocate = true;"):H.index("        while (!quit)")]
        event=function(H,"if (event.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING)")
        transaction=H[H.index("bool spatialCachesInvalidatedThisFrame ="):H.index("XrSpaceLocation head{",H.index("bool spatialCachesInvalidatedThisFrame ="))]
        code=recenter+seed+r"""
#include <vector>
constexpr int XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING=9, XR_TRUE=1, XR_SESSION_STATE_FOCUSED=5, XR_TYPE_FRAME_BEGIN_INFO=8;
struct XrFrameBeginInfo{int type;};
struct XrEventDataReferenceSpaceChangePending {
 int type,referenceSpaceType; XrTime changeTime; XrSession session;
 bool poseValid; XrPosef poseInPreviousSpace;
};
int xrBeginFrame(int,XrFrameBeginInfo*){return 0;}
void CheckXr(int,const char*){}
struct R23FieldHostLog { explicit operator bool() const {return false;}
 template<typename... T> void Row(const char*,const T&...) {}};
namespace OutRunVR {struct SharedRenderFrameState {int frameId;};constexpr int PresentationGameplay=1;}
namespace OutRunVrR23VerifiedBundle {int drops=0;void Invalidate(){++drops;}}
struct Mock {int changes=0,mode=1;int Presentation(){return mode;} void ReferenceSpaceChanged(){++changes;}
 void Clear(){++changes;} bool Read(OutRunVR::SharedRenderFrameState&){return false;}
 struct Meta{int frame;};Meta ReadStereoMeta(){return {99};}
} shared,compositor,viewHistory,renderFrames;
// R41 is executed against the real reader/ACK owner in test_v003_direct_retirement.
// Stub ONLY the transport side effect here; run every XR case with both paths.
int directRunEpoch=0;
struct Retirement {void Discard(Mock&, int&, int& cursor){cursor=101;}} directRetirement;
int main(int argc,char** argv){
 int mode=std::atoi(argv[1]);
 bool matchedStereoValid=true,cachedProjectionValid=true,cachedMenuProjectionValid=true,
      cachedMenuSourceFovValid=true,awaitingFirstGameplayStereo=true,menuProjectionAnchorValid=true;
 int cachedProjectionRenderedMs=1,lastProcessedStereoFrame=0;
 const bool directTransportOnly=mode>=100; if(directTransportOnly)mode-=100;
"""+declarations+r"""
 const int session=1, viewSpace=2, state=XR_SESSION_STATE_FOCUSED;
 int localSpace=10;flags=15;
 auto notify=[&](int time,int type,bool valid,XrPosef transform){
   XrEventDataReferenceSpaceChangePending event{9,type,time,session,valid,transform};
"""+event+r"""
 };
 auto tick=[&](int time) {
   struct {int predictedDisplayTime, shouldRender;} fs{time,1};
"""+transaction+r"""
 };
 const float s=.70710678118f;
 const auto near=[](float a,float b){return std::fabs(a-b)<0.0001f;};
 const XrPosef turn{{0,s,0,s},{1,2,3}}, move{{0,0,0,1},{.5f,0,0}};
 located={{.5f,0,0,.8660254f},{.1f,.2f,.3f}};
 if(mode<3){
   QueueApplicationRecenter(ApplicationRecenterSourceFocus);
   if(mode==1)shared.mode=2;
   if(mode==2)accept();
   notify(0,4,false,{});tick(10);
   CHECK(!cachedProjectionValid && !cachedMenuProjectionValid && !matchedStereoValid && !menuProjectionAnchorValid);
   CHECK(compositor.changes==1 && viewHistory.changes==1 && OutRunVrR23VerifiedBundle::drops==1);
   CHECK(lastProcessedStereoFrame==(directTransportOnly?101:99));
   if(!mode){CHECK(creates==0 && shared.changes==0 && localSpace==10 && !PendingApplicationRecenter);}
   else {CHECK(creates==1 && shared.changes==1);CHECK(near(created.orientation.x,0));CHECK(near(created.position.z,.3f));}
   if(mode==2)CHECK(ApplicationRecenterAppliedForPendingGameRequest());
   return 0;
 }
 if(mode==3||mode==4||mode==5||mode==6||mode==7||mode==8||mode==9){
   if(mode==4)notify(30,4,true,move);
   if(mode==6) createResult=-1;
   if(mode==8) { accept();located=move;tick(1);CHECK(creates==1 && shared.changes==1); }
   const int previous=creates, generation=shared.changes;
   notify(20,mode==7?77:4,mode!=5,mode==9?XrPosef{}:turn);
   tick(19);CHECK(creates==previous && shared.changes==generation);
   tick(mode==4?31:20);
   if(mode==5||mode==6||mode==9){CHECK(creates==0 && shared.changes==1 && localSpace==10);return 0;}
   if(mode==7){CHECK(creates==0 && shared.changes==0 && compositor.changes==1);return 0;}
   CHECK(creates==previous+1 && shared.changes==generation);
   CHECK(near(created.orientation.y,-s) && near(created.orientation.w,s));
   CHECK(near(created.position.x,mode==4?2.5f:3.f) && near(created.position.y,-2.f));
   CHECK(near(created.position.z,mode==8?-.5f:-1.f));
   CHECK(destroys==(mode==8));tick(40);CHECK(creates==previous+1);return 0;
 }
 return 1;
}
"""
        cpp(code,[*range(10), *range(100,110)])

    def test_overlapping_reference_changes_and_fallback_pose(self):
        # Execute the actual event-to-frame transaction. Each simulated
        # intervening frame can reacquire the LOCAL fallback in the old space.
        declarations=H[H.index("        bool refreshMenuAnchorAfterLocate = true;"):H.index("        while (!quit)")]
        event=function(H,"if (event.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING)")
        apply=H[H.index("bool spatialCachesInvalidatedThisFrame ="):H.index("XrFrameBeginInfo bi",H.index("bool spatialCachesInvalidatedThisFrame ="))]
        code=recenter+r"""
#include <vector>
using namespace OutRunVrR26RecenterHardening;
constexpr int XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING=9;

struct XrEventDataReferenceSpaceChangePending {
 int type,referenceSpaceType; XrTime changeTime; XrSession session;
 bool poseValid{}; XrPosef poseInPreviousSpace{};
};
struct R23FieldHostLog {
 explicit operator bool() const {return false;}
 template<typename... T> void Row(const char*,const T&...) {}
};
namespace OutRunVR {struct SharedRenderFrameState {int frameId;}; constexpr int PresentationGameplay=1;}
namespace OutRunVrR23VerifiedBundle {int drops=0;void Invalidate(){++drops;}}
struct Mock {int changes=0;int Presentation(){return 2;}void ReferenceSpaceChanged(){++changes;}
 void Clear(){++changes;} bool Read(OutRunVR::SharedRenderFrameState&){return false;}
 struct Meta{int frame;};Meta ReadStereoMeta(){return {99};}
} shared,compositor,viewHistory,renderFrames;
// R41 is executed against the real reader/ACK owner in test_v003_direct_retirement.
// Stub ONLY the transport side effect here; run every XR case with both paths.
int directRunEpoch=0;
struct Retirement {void Discard(Mock&, int&, int& cursor){cursor=101;}} directRetirement;
int main(int argc,char** argv){
 int mode=std::atoi(argv[1]);
 bool matchedStereoValid=true,cachedProjectionValid=true,cachedMenuProjectionValid=true,
      cachedMenuSourceFovValid=true,awaitingFirstGameplayStereo=true,menuProjectionAnchorValid=true;
 int cachedProjectionRenderedMs=1,lastProcessedStereoFrame=0;
 const bool directTransportOnly=mode>=100; if(directTransportOnly)mode-=100;
"""+declarations+r"""
 const XrSession session=1; int localSpace=10;
 auto notify=[&](XrTime time,int type=XR_REFERENCE_SPACE_TYPE_LOCAL,XrSession owner=1){
  XrEventDataReferenceSpaceChangePending event{XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING,type,time,owner};
"""+event+r"""
 };
 auto tick=[&](XrTime time){
  FallbackAnchorValid=true;
  struct {XrTime predictedDisplayTime;} fs{time};
"""+apply+r"""
 };
 auto invalidated=[&](int n){
  return shared.changes==n && compositor.changes==n && viewHistory.changes==n &&
    OutRunVrR23VerifiedBundle::drops==n && (!n || lastProcessedStereoFrame==(directTransportOnly?101:99));
 };
 if(mode==0){notify(20);notify(0,XR_REFERENCE_SPACE_TYPE_LOCAL,XR_NULL_HANDLE);}  // Runtime then synthetic F10/focus
 if(mode==1){notify(0);notify(20);}  // Opposite poll order
 if(mode==2){notify(20);notify(30);}
 if(mode==3){notify(30);notify(20);}
 if(mode==4){notify(20);}            // Fallback rebuilt before the effective time
 if(mode==5){notify(15);notify(20);notify(20);} // One invalidation per frame
 if(mode==6){notify(20,77);}          // Preserve menu invalidation, not race rebase
 if(mode==7){notify(20,XR_REFERENCE_SPACE_TYPE_LOCAL,9);} // Foreign session
 if(mode==8){notify(20,XR_REFERENCE_SPACE_TYPE_LOCAL,XR_NULL_HANDLE);} // Not synthetic
 int n=mode<2;
 tick(10);CHECK(invalidated(n));
 if(mode>=6){tick(20);CHECK(invalidated(mode==6?1:0));return 0;}
 if(mode!=5){tick(19);CHECK(invalidated(n));CHECK(FallbackAnchorValid);}
 tick(20);CHECK(invalidated(++n));CHECK(!FallbackAnchorValid);
 tick(21);CHECK(invalidated(n));CHECK(FallbackAnchorValid);
 if(mode==2||mode==3){tick(31);CHECK(invalidated(++n));CHECK(!FallbackAnchorValid);}
 tick(32);CHECK(invalidated(n));CHECK(FallbackAnchorValid);
 return 0;}
"""
        cpp(code,[*range(9), *range(100,109)])

    def test_focus_does_not_spend_manual_request(self):
        cpp(recenter + seed + r"""
int main(int argc,char** argv){int mode=std::atoi(argv[1]), local=10;accept();
QueueApplicationRecenter(ApplicationRecenterSourceFocus);
if(mode>=3){
    // Valid explicit applies once, but cannot spend an ineligible focus. A
    // still-accepted F10 awaiting visible presentation is not a new input.
    flags=3;ApplyPendingApplicationRecenter(1,2,local,2,false);
    CHECK(creates==1);CHECK(PendingApplicationRecenterSources==ApplicationRecenterSourceFocus);
    const auto target=PendingGameTargetGeneration.load();
    ApplyPendingApplicationRecenter(1,2,local,3,mode==4);
    CHECK(creates==1);CHECK(PendingGameTargetGeneration==target);
    flags=15;ApplyPendingApplicationRecenter(1,2,local,4,true);
    CHECK(creates==2 && PendingApplicationRecenterSources==0);
    CHECK(ApplicationRecenterAppliedForPendingGameRequest());return 0;
}
OutRunVrSbsCaptureOverride::pid=0;
flags=mode==1?3:15;
ApplyPendingApplicationRecenter(1,2,local,3,mode!=0);
if(mode<2){CHECK(creates==0);CHECK(PendingApplicationRecenterSources==3);return 0;}
CHECK(creates==1);CHECK(PendingApplicationRecenterSources==ApplicationRecenterSourceGame);
CHECK(!ApplicationRecenterAppliedForPendingGameRequest());CHECK(PendingGameRequestId==3);
OutRunVrSbsCaptureOverride::pid=99;flags=3;
CHECK(ApplyPendingApplicationRecenter(1,2,local,4,false));CHECK(creates==2);
CHECK(ApplicationRecenterAppliedForPendingGameRequest());CHECK(PendingApplicationRecenterSources==0);
return 0;}""", range(5))

    def test_mid_race_unknown_origin_fallback_after_first_invalidated_frame(self):
        api=(SRC/"runtime/openxr_api_compat.hpp").read_text(encoding="utf-8")
        r23=(SRC/"runtime/r23_runtime_hardening.hpp").read_text(encoding="utf-8")
        r32=(SRC/"runtime/r32_direct_submit.hpp").read_text(encoding="utf-8")
        fixture=(ROOT/"tools/tests/v003_unresolved_race_origin.cpp.in").read_text(encoding="utf-8")
        inv=H[H.index("const auto invalidateSpatialCaches ="):H.index("auto due = pendingReferenceSpaceChanges.begin();")]
        assert "if (race && !keepGameBasis) needTrackedRaceOrigin = true;" in H
        replacements={"INVALIDATE_HANDOFF":next(x.strip() for x in inv.splitlines() if "awaitingFirstGameplayStereo =" in x),
            "UNLOCK":H[H.index("constexpr XrSpaceLocationFlags R45MenuAnchorFlags"):H.index("const std::uint32_t hostSequence = shared.Write")],
            "ROUTE":H[H.index("const bool emptyStartup ="):H.index("QueryPerformanceCounter(&ee);",H.index("const bool emptyStartup ="))],
            "TICKET":R[R.index("    struct GameSubmissionTicket"):R.index("    inline XrResult XRAPI_CALL EndFrame(")]}
        for tag,src,sig in (("RAW",api,"inline XrResult XRAPI_CALL EndFrame("),("RECORD",r23,"inline XrResult RecordFinalSubmissionResult("),
            ("EMPTY",r32,"inline XrResult EndEmptyStartupFrame("),("SUBMIT_EMPTY",r23,"inline XrResult SubmitNoLayer("),
            ("ENSURE",R,"inline bool EnsureFallbackAnchor("),("TRY",R,"inline bool TrySubmitAnchoredStartupFallback(")):
            replacements[tag]=function(src,sig)
        for tag,body in replacements.items():fixture=fixture.replace("@"+tag+"@",body)
        cpp(recenter+seed+fixture,[0],"race-origin sequences=")

    def test_terminal_f10_handoff(self):
        cpp(recenter + teardown + seed + r"""
int main(int argc,char** argv){int mode=std::atoi(argv[1]);accept();
auto& ch=OutRunVR::RecenterIpc::SharedChannel();
if(mode==1||mode==4) gpu=Drain::Unproven;
if(mode==2) gpu=Drain::DeviceRemoved;
if(mode==3) sessionResult=-1;
if(mode==5) instanceResult=-1;
if(mode==6) ch.requested=4;
if(mode==7){CHECK(ClearPendingGameRequest(3));ch.MarkApplied(3);}
// Includes error/exception caller's terminal teardown, with or without a session.
bool clean=TeardownHostXr({},2,10,mode==8?0:1,1);
CHECK(clean==(mode!=1 && mode!=3 && mode!=4 && mode!=5));
CHECK(ch.received==(mode==6||mode==7?3:0));CHECK(PendingGameRequestId==0);
CHECK(ch.calls==(mode==7?0:1));
if(mode==1||mode==4){CHECK(destroys==0);CHECK(sessionDestroys==0);CHECK(instanceDestroys==0);}
if(mode==3)CHECK(instanceDestroys==0);
ResetSessionState();CHECK(ch.calls==(mode==7?0:1));return 0;}""", range(9))

    def test_accept_complete_abandon_are_mutually_exclusive(self):
        # Actual publisher-ack, pending ticket, final raw submit, result
        # recorder and R26 completion, with only the OS/runtime calls mocked.
        api=(SRC/"runtime/openxr_api_compat.hpp").read_text(encoding="utf-8")
        auth=(SRC/"runtime/r23_runtime_hardening.hpp").read_text(encoding="utf-8")
        ticket=R[R.index("    struct GameSubmissionTicket"):R.index("    inline XrResult XRAPI_CALL EndFrame(")]
        code=recenter+teardown+seed+r"""
#define XRAPI_CALL
constexpr int XR_EVENT_UNAVAILABLE=4,XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED=8,
 XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING=9,XR_SESSION_STATE_FOCUSED=10,
 XR_TYPE_COMPOSITION_LAYER_PROJECTION=17, XR_TYPE_COMPOSITION_LAYER_QUAD=18;
struct XrEventDataBuffer{int type,session,state;};
using XrEventDataSessionStateChanged=XrEventDataBuffer;
struct XrEventDataReferenceSpaceChangePending{int type,session,referenceSpaceType;};
int xrPollEvent(int,XrEventDataBuffer*){return XR_EVENT_UNAVAILABLE;}
struct Layer{int type,space;};
struct XrFrameEndInfo{unsigned layerCount;const Layer** layers;};
int finalResult=0;
int xrEndFrame(int,const XrFrameEndInfo*){return finalResult;}
namespace OutRunVrFinalTest {
"""+function(api,"inline XrResult XRAPI_CALL EndFrame(")+r"""
}
namespace OutRunVrR23VerifiedBundle{enum class SourceKind{None};}
namespace OutRunVrR23RuntimeHardening{bool visible=false;
void RecordFinalSubmission(unsigned,OutRunVrR23VerifiedBundle::SourceKind,bool ok){visible=ok;}
"""+function(auth,"inline XrResult RecordFinalSubmissionResult(")+r"""
}
namespace OutRunVrR26RecenterHardening {
void WriteSyntheticLocalChange(XrEventDataBuffer* e,int){e->type=XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING;}
"""+function(R,"inline void DiscardStaleGameRequest(")+function(R,"inline XrResult XRAPI_CALL PollEvent(")+ticket+r"""
}
int main(int argc,char** argv){
 int mode=std::atoi(argv[1]);auto& ch=OutRunVR::RecenterIpc::SharedChannel();
 ch.received=0; XrEventDataBuffer e{};
 if(mode==0){
    // Hold the real accept transaction before it publishes the shared ACK.
    ch.holdAck=true;
    std::thread acceptThread([&]{PollEvent(1,&e);});
    while(!ch.insideAck)std::this_thread::yield();
    std::atomic<bool> exiting{false};
    std::thread exitThread([&]{exiting=true;AbandonPendingGameRequestOnHostExit();});
    while(!exiting)std::this_thread::yield();
    ch.holdAck=false;acceptThread.join();exitThread.join();
    CHECK(!ch.received && !ch.applied && ch.calls==1 && !PendingGameRequestId);
    CHECK(PollEvent(1,&e)==XR_EVENT_UNAVAILABLE);CHECK(!ch.received);return 0;
 }
 CHECK(PollEvent(1,&e)==XR_SUCCESS);CHECK(ch.received==3);
 int local=10;CHECK(ApplyPendingApplicationRecenter(1,2,local,1,false));
 const auto stamped=PendingGameSubmissionTicket();CHECK(stamped.requestId==3 && stamped.generation);
 Layer layer{XR_TYPE_COMPOSITION_LAYER_QUAD,mode==2?2:local};
 const Layer* single=&layer;XrFrameEndInfo info{mode==3?0u:1u,&single};
 if(mode==4) finalResult=3; // positive XR_SESSION_LOSS_PENDING
 if(mode==5) finalResult=-1;
 auto result=OutRunVrFinalTest::EndFrame(1,&info);
 OutRunVrR23RuntimeHardening::RecordFinalSubmissionResult(result,0,OutRunVrR23VerifiedBundle::SourceKind::None,true);
 if(mode==6) { // LOCAL changed between rendering and completion
    QueueApplicationRecenter(ApplicationRecenterSourceFocus);flags=15;
    ApplyPendingApplicationRecenter(1,2,local,2,true);
 }
 if(mode==7) { // superseding F10 between serials
    ch.requested=4;CHECK(PollEvent(1,&e)==XR_SUCCESS);
    CHECK(ApplyPendingApplicationRecenter(1,2,local,2,false));
 }
 if(mode==8) AbandonPendingGameRequestOnHostExit();
 bool done=OutRunVrR23RuntimeHardening::visible && CompletePendingGameRequestAfterVisibleProjection(stamped);
 CHECK(done==(mode==1));CHECK(ch.applied==(mode==1?3:0));
 AbandonPendingGameRequestOnHostExit();CHECK(ch.calls==(mode==1?0:1));
 return 0;}
"""
        cpp(code,range(9))

    def test_capture_is_ineligible_after_retirement(self):
        template=(ROOT/"tools/tests/v003_dxgi_edges_mock.cpp.in").read_text(encoding="utf-8")
        rcap=function(H,"CaptureStatus R23Capture(")
        capture=rcap[rcap.index("CaptureStatus status{};"):rcap.index("// DXGI dirty/move metadata")]
        publish=rcap[rcap.index("OutRunVrSbsCaptureOverride::PublishProductionCapture("):rcap.index("R23Pixels.ScheduleSource")]
        code=template.replace("@CAPTURE@",capture).replace("@PUBLISH@",publish)
        for tag,src,sig in (
            ("RETIRE",M,"void RetireCaptureOutput()"),
            ("DEFER",M,"void DeferCaptureRecovery()"),
            ("PUB",S,"inline bool PublishProductionCapture("),
            ("DESKTOP",S,"inline bool CaptureDesktop(")):
            code=code.replace("@"+tag+"@",function(src,sig))
        for tag,src,sig in (("RETIRE_FALLBACK",S,"inline void RetireProductionCapture("),
                             ("CURRENT",S,"inline bool CapturePixelsCurrent("),
                             ("REVOKE",M,"void RevokeCapturePixels()"),
                             ("TERMINAL",M,"static bool TerminalCaptureFailure(")):
            code=code.replace("@"+tag+"@",function(src,sig) if sig in src else "")
        cpp(code,range(15))

if __name__=="__main__": unittest.main()
