#!/usr/bin/env python3
"""Native v0.03 LOCAL theater latch checks, no HMD or game assets required."""
from verify_v003_xr_edges_mock import H, M, R, cpp, function, recenter

# Runs against d127fce too. The host previously accepted untracked seeds
# and kept R26's startup anchor when the first post-race screen arrived.
if 'theater_center.hpp' not in H:
    legacy = recenter + r"""
namespace OutRunVrSbsCaptureOverride { bool EnsureViewSpace(int){return true;} int ViewSpace=1; }
namespace OutRunVrR26RecenterHardening {
""" + function(R, 'inline bool EnsureFallbackAnchor(') + r"""
}
using OutRunVrR26RecenterHardening::RotateVector;
struct Legacy { XrPosef theaterAnchor_{};bool theaterAnchorValid_=false;
""" + function(M, 'bool EnsureTheaterAnchor(') + r"""
};
int main(int argc,char** argv){
 Legacy c;
 using namespace OutRunVrR26RecenterHardening;
 switch(std::atoi(argv[1])){
 case 0: flags=3;CHECK(!c.EnsureTheaterAnchor(1,2,3));break;
 case 1: flags=15; CHECK(EnsureFallbackAnchor(1,2));
         located.position.x=0.25f;CHECK(c.EnsureTheaterAnchor(1,2,3));
         CHECK(EnsureFallbackAnchor(1,3));CHECK(FallbackAnchor.position.x==c.theaterAnchor_.position.x);break;
 case 2: flags=15; located.orientation={0,0,0.2f,0.9797959f};
         CHECK(c.EnsureTheaterAnchor(1,2,3));
         CHECK(std::abs(RotateVector(c.theaterAnchor_.orientation,{1,0,0}).y)<1.e-5f);break;
 }
 return 0;
}
"""
    cpp(legacy, range(3))
    raise AssertionError("production theater latch missing")

assert H.index('theaterCenter.Enter(lastPresentation == OutRunVR::PresentationGameplay)') > H.index('if (presentation != lastPresentation)')
assert H.index('theaterCenter.Bind(compositor);') < H.index('if (!theaterBlocked && capture.available &&')
assert '(emptyStartup || theaterBlocked)' in H
assert H.index('theaterCenter.Finish(primaryTheaterReceipt)') > H.index('const bool actualSubmittedLayer =')
gate = H[H.index('                        using namespace OutRunVrR26RecenterHardening;',H.index('// One sample per real theater entry')):]
gate = gate[:gate.index('\n                    }\n                    if (!theaterBlocked')]
for forbidden in ('ReferenceSpaceChanged(', 'QueueApplicationRecenter(', 'xrLocateSpace(', 'shared.Write('):
    assert forbidden not in gate
ticket=R[R.index("    struct GameSubmissionTicket"):R.index("    inline XrResult XRAPI_CALL EndFrame(")]
code = recenter + "\nnamespace OutRunVrR26RecenterHardening {\n" + ticket + "}\n" + r"""
#include <limits>
#include <algorithm>
#include <vector>
#include <random>
#include "runtime/theater_center.hpp"
#include "../../src/vr/ipc/protocol.hpp"
using namespace OutRunVrTheaterCenter;
using namespace OutRunVrR26RecenterHardening;
constexpr int XR_TRUE=1,XR_SESSION_STATE_FOCUSED=5,R45MenuAnchorFlags=3,neededViews=3,
    XR_VIEW_STATE_ORIENTATION_TRACKED_BIT=4,XR_VIEW_STATE_POSITION_TRACKED_BIT=8;
struct Compositor{XrPosef theaterAnchor_{};bool theaterAnchorValid_=false;std::int64_t lastCapturePresentQpc_=200;};
using StereoCompositor=Compositor;
struct LARGE_INTEGER{std::int64_t QuadPart;};
bool QueryPerformanceFrequency(LARGE_INTEGER* f){f->QuadPart=1000;return true;}
#include <array>
struct RenderFrameReader{
 using Frame=OutRunVR::SharedRenderFrameState;
 std::array<Frame,OutRunVR::RenderFrameRingSize> history{};
 bool stable=true;
 bool ReadHistory(decltype(history)& dest,std::size_t& count) const {
   dest=history;count=history.size();return stable;
 }
};
""" + function(H, 'bool R23TheaterFrameMatchesCapture(') + "\n" + (
    function(H, 'bool R23MenuCenterCaptureMatches(') if 'bool R23MenuCenterCaptureMatches(' in H else '') + r"""
int main(int argc,char** argv){
 const int mode=std::atoi(argv[1]);
 Latch theaterCenter;
 Compositor compositor;RenderFrameReader renderFrames;
 int session=1,localSpace=10,state=5,vc=2,waitResult=0,beginResult=0,viewsResult=0,headResult=0;
 bool running=true,exitRequested=false,refreshMenuAnchorAfterLocate=true,menuProjectionAnchorValid=false;
 unsigned gamePid=123,publishedClientPid=123,clientGameState=4,theaterState=0;
 int requestedPresentation=2;
 std::vector<int> pendingReferenceSpaceChanges;
 struct {int shouldRender=1,predictedDisplayTime=2000;} fs;
 struct {int viewStateFlags=15;} vs;
 struct {bool fresh=true,available=true;} capture;
 // Real Frame.v2 state: successful mono menus have frameId=0, unlike
 // actual gameplay. Even the reset marker has a matching PID and mode.
 OutRunVR::SharedRenderFrameState menuMirrorFrame{};
 menuMirrorFrame.clientPid=123;menuMirrorFrame.presentQpc=100;
 menuMirrorFrame.presentationMode=OutRunVR::PresentationTheater;
 bool haveMenuOwner=true,haveMenuMirrorFrame=true;
 bool theaterBlocked=true,theaterSampled=false,theaterCandidate=false;
 XrPosef menuProjectionAnchor{};
 XrSpaceLocation head{1,15,{{0,0,0.2f,0.9797959f},{0.2f,0.1f,0.3f}}};
 auto update=[&](){
  theaterBlocked=true;theaterSampled=theaterCandidate=false;
""" + gate + r"""
 };
 ApplicationSpaceGeneration=3;
 if(mode>=32) {
   // Consume the original one-shot before re-wear. A newly constructed
   // latch would conceal reuse of this receipt in the next LOCAL.
   update();CHECK(theaterSampled&&theaterCandidate&&!theaterBlocked);
   theaterCenter.Finish(true);CHECK(!theaterCenter.pending);
   const bool manual=mode==40||mode==41||mode>=50;
   const bool focus=mode!=40&&mode!=44;
   flags=15;
   if(focus)QueueApplicationRecenter(ApplicationRecenterSourceFocus);
   if(manual){
     PendingGameRequestId=3;PendingGameRequesterPid=99;
     QueueApplicationRecenter(ApplicationRecenterSourceGame);
   }
   const int oldSpace=localSpace;
   if(mode==39){
     flags=3;CHECK(!ApplyPendingApplicationRecenter(session,2,localSpace,2001,true));
     update();CHECK(theaterBlocked&&!theaterSampled);flags=15;
   }
   CHECK(ApplyPendingApplicationRecenter(session,2,localSpace,2002,true));
   CHECK((localSpace!=oldSpace)==(mode!=44));
   CHECK(ApplicationSpaceGeneration.load()==(mode==44?3u:4u));
   // Same-space invalidation is possible on a timed reference event.
   refreshMenuAnchorAfterLocate=true;menuProjectionAnchorValid=false;
   head.pose.position.x=.32f;
   switch(mode) {
    case 33:capture.available=false;break; // recovery pending
    case 34:haveMenuMirrorFrame=false;break; // Present in flight
    case 35:clientGameState=0x1c;break; // GAMEEXIT
    case 36:publishedClientPid=234;break; // client handoff
    case 37:requestedPresentation=1;break; // stereo grace
    case 38:menuMirrorFrame.clientPid=456;break;
    case 42:break; // immediate fresh menu, not provisional
    case 45:case 50:haveMenuOwner=haveMenuMirrorFrame=false;break; // torn owner
    case 46:case 51:menuMirrorFrame.presentQpc=0;break; // R13ResetCommonPre
    case 47:case 52:menuMirrorFrame.failureReason=OutRunVR::StereoFailurePresentFailed;break;
    case 48:case 53:menuMirrorFrame.state=OutRunVR::StereoSbsActive;break; // final race pair
    case 49: // A stereo-only failure may still have a real mono Present.
     menuMirrorFrame.state=OutRunVR::StereoSbsFallbackMono;
     menuMirrorFrame.failureReason=OutRunVR::StereoFailureMissingLatchedPose;break;
    default:capture.fresh=false;break; // cached desktop
   }
   update();
   const bool immediate=mode==42||mode==49;
   CHECK(!theaterBlocked&&theaterSampled&&theaterCandidate==immediate);
   CHECK(FallbackAnchor.position.x==.32f&&compositor.theaterAnchor_.position.x==.32f);
   theaterCenter.Finish(capture.available);
   if(manual){
     OutRunVrFinalTest::LastSubmittedInLocal=true;
     CHECK(CompletePendingGameRequestAfterVisibleProjection(PendingGameSubmissionTicket()));
     CHECK(OutRunVR::RecenterIpc::SharedChannel().applied==3);
   }
   if(mode==43) {
     // Another generation while the first one is still provisional.
     QueueApplicationRecenter(ApplicationRecenterSourceFocus);
     CHECK(ApplyPendingApplicationRecenter(session,2,localSpace,2003,true));
     refreshMenuAnchorAfterLocate=true;menuProjectionAnchorValid=false;
     head.pose.position.x=.32f;update();CHECK(theaterSampled&&!theaterCandidate);
     theaterCenter.Finish(false);
   }
   for(int i=0;i<20;++i) {
     head.pose.position.x=.33f+.01f*i;
     update();CHECK(!theaterBlocked&&!theaterSampled&&!theaterCandidate);
     CHECK(FallbackAnchor.position.x==.32f&&compositor.theaterAnchor_.position.x==.32f);
     theaterCenter.Finish(capture.available);
   }
   capture.available=capture.fresh=haveMenuOwner=haveMenuMirrorFrame=true;
   menuMirrorFrame.presentQpc=200;menuMirrorFrame.state=OutRunVR::StereoDisabled;
   menuMirrorFrame.failureReason=OutRunVR::StereoFailureNone;
   publishedClientPid=menuMirrorFrame.clientPid=123;requestedPresentation=2;clientGameState=0x20;
   head.pose.position.x=.65f;update();
   const bool rearm=!manual&&!immediate;
   CHECK(!theaterBlocked);
   const float center=rearm?.65f:.32f;
   CHECK(FallbackAnchor.position.x==center&&compositor.theaterAnchor_.position.x==center);
   CHECK(theaterSampled==rearm&&theaterCandidate==rearm);
   // A failed primary receipt retries the SAME proposal, not a moving head lock.
   theaterCenter.Finish(false);
   head.pose.position.x=.87f;update();
   CHECK(!theaterSampled&&theaterCandidate==rearm&&FallbackAnchor.position.x==center);
   theaterCenter.Finish(true);
   for(int i=0;i<500;++i) {
     head.pose.position.x+=.01f;InvalidateFallbackAnchor();update();
     CHECK(!theaterBlocked&&!theaterSampled&&!theaterCandidate);
     CHECK(FallbackAnchor.position.x==center&&compositor.theaterAnchor_.position.x==center);
     theaterCenter.Finish(true);
   }
   CHECK(creates==(mode==44?0:mode==43?2:1));
   return 0;
 }


 // Exercise the live gate with synthetic pitch/roll and nonzero yaw. Test
 // both distances at the source eye height, not just the quad's orientation.
 if(mode<0) {
   const auto level=[&](float yaw,float eyeY){
     const auto& p=compositor.theaterAnchor_;
     const auto& r=FallbackAnchor;
     for(const auto* plane:{&p,&r}){
       const auto f=RotateVector(plane->orientation,{0,0,-1});
       const auto up=RotateVector(plane->orientation,{0,1,0});
       const float d=plane==&p?1.f:1.5f;
       if(std::abs(f.x+std::sin(yaw))>1.e-5f || std::abs(f.y)>1.e-5f ||
          std::abs(f.z+std::cos(yaw))>1.e-5f || std::abs(up.y-1.f)>1.e-5f ||
          std::abs(plane->position.x-(.2f-d*std::sin(yaw)))>1.e-5f ||
          std::abs(plane->position.y-eyeY)>1.e-5f ||
          std::abs(plane->position.z-(.3f-d*std::cos(yaw)))>1.e-5f)return false;
     }
     return true;
   };
   if(mode>=-4){
     const float yaw=mode==-1?0.f:.24f,pitch=mode==-2?-.17f:.225f,roll=-.055f;
     const float x=std::sin(.5f*pitch),y=std::sin(.5f*yaw),z=std::sin(.5f*roll);
     const float a=std::cos(.5f*pitch),b=std::cos(.5f*yaw),c=std::cos(.5f*roll);
     head.pose.orientation={x*b*c+a*y*z,a*y*c-x*b*z,a*b*z-x*y*c,a*b*c+x*y*z};
     if(mode==-1)capture.available=false; // boot fallback
     if(mode==-2){theaterCenter.Enter(true);clientGameState=0x22;} // return
     if(mode==-3){PendingGameRequestId=7;PendingGameTargetGeneration=3;}
     update();CHECK(!theaterBlocked&&theaterSampled&&level(yaw,.1f));
     CHECK(theaterCandidate==(mode==-2||mode==-4));
     theaterCenter.Finish(mode!=-1);
     PendingGameRequestId=0;PendingGameTargetGeneration=0;
     capture.available=true;head.pose.position.y=.25f;head.pose.orientation={0,0,0,1};
     update();CHECK(!theaterBlocked&&theaterSampled==(mode==-1));
     CHECK(mode==-1?level(0.f,.25f):level(yaw,.1f));
     return 0;
   }
   capture.fresh=mode!=-5;
   update();CHECK(!theaterBlocked&&theaterSampled);
   theaterCenter.Finish(true);
   capture.fresh=true;
   head.pose.position.y=.7f;
   head.pose.orientation={-.70710678f,0,0,.70710678f}; // no horizontal heading
   if(mode==-7)++ApplicationSpaceGeneration;
   if(mode==-8)head.pose.orientation={0,0,0,0};
   update();CHECK(theaterBlocked==(mode==-7||mode==-8));
   CHECK(!theaterSampled&&!theaterCandidate);
   if(!theaterBlocked)CHECK(level(0.f,.1f));
   theaterCenter.Finish(!theaterBlocked);
   head.pose.orientation={0,0,0,1};update();
   const bool retry=mode==-5||mode==-7;
   CHECK(!theaterBlocked&&theaterSampled==retry&&theaterCandidate==retry);
   CHECK(level(0.f,retry?.7f:.1f));
   return 0;
 }
 switch(mode) {
 case 0: state=2;break; // actual READY before FOCUSED
 case 1: head.locationFlags=3;break;case 2:vs.viewStateFlags=3;break;
 case 3: vc=1;break;case 4: beginResult=1;break;case 5: headResult=1;break;
 case 6: viewsResult=1;break;case 7:waitResult=1;break;
 case 8: fs.shouldRender=0;break;case 9: exitRequested=true;break;
 case 10: pendingReferenceSpaceChanges.push_back(1);break;
 case 11: PendingFocusRecenter=true;break;case 12: PendingApplicationRecenter=true;break;
 case 13: PendingGameRequestId=7;break;case 14:head.pose.orientation={0,0,0,0};break;
 case 15: head.pose.position.y=std::numeric_limits<float>::quiet_NaN();break;
 case 16: localSpace=11;break;case 17: session=2;break;
 case 18:head.pose.orientation={.70710678f,0,0,.70710678f};break;
 case 19: clientGameState=0x10;break; // stale race word
 case 20: clientGameState=0x1c;break; // GAMEEXIT
 case 21: requestedPresentation=1;break; // stereo not ready, still drawing old menu
 case 22: capture.fresh=false;break;case 23: publishedClientPid=234;break;
 case 24: haveMenuMirrorFrame=false;break;case 25: clientGameState=0xd;break;
 case 26: capture.available=false;break;case 27:clientGameState=0xffffffffu;break;
 case 28: menuMirrorFrame.clientPid=456;break;
 case 29: PendingGameRequestId=7;PendingGameTargetGeneration=3;break;
 case 30: break;
 case 31: {
   std::mt19937 rand(123);
   std::uniform_real_distribution<float> d(-1.f,1.f);
   for(int i=0;i<20000;++i){
     auto q=XrQuaternionf{d(rand),d(rand),d(rand),d(rand)};
     float k=1.f/std::sqrt(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);
     XrPosef a{{q.x*k,q.y*k,q.z*k,q.w*k},{d(rand),d(rand),d(rand)}};
     auto expected=a; CHECK(NormalizeRigidPose(expected));
     const auto f=RotateVector(expected.orientation,{0,0,-1});
     const float h=std::sqrt(f.x*f.x+f.z*f.z);
     Latch latch;
     CHECK(latch.Prepare(10,3,true,true,false,true,a));
     const auto p=Plane(latch.center,1);
     CHECK(std::abs(RotateVector(p.orientation,{1,0,0}).y)<1.e-5f);
     CHECK(std::abs(RotateVector(p.orientation,{0,1,0}).y-1.f)<1.e-5f);
     CHECK(std::abs(p.position.x-a.position.x-f.x/h)<1.e-5f);
     CHECK(p.position.y==a.position.y);
     CHECK(std::abs(p.position.z-a.position.z-f.z/h)<1.e-5f);
   }
   return 0;
 }
 }
 update();
 if(mode<=18) {
   CHECK(theaterBlocked&&!theaterSampled&&!theaterCandidate&&!menuProjectionAnchorValid);
   CHECK(!compositor.theaterAnchorValid_&&!FallbackAnchorValid);return 0;
 }
 CHECK(!theaterBlocked&&theaterSampled&&menuProjectionAnchorValid&&FallbackAnchorValid);
 CHECK(compositor.theaterAnchorValid_&&compositor.theaterAnchor_.position.x==0.2f);
 CHECK(std::abs(RotateVector(compositor.theaterAnchor_.orientation,{1,0,0}).y)<1.e-5f);
 CHECK(std::abs(FallbackAnchor.position.z+1.2f)<1.e-5f);
 CHECK(std::abs(compositor.theaterAnchor_.position.z+.7f)<1.e-5f);
 CHECK(theaterCandidate==(mode==30));
 theaterCenter.Finish(true);
 PendingGameRequestId=0;PendingGameTargetGeneration=0;
 capture.available=capture.fresh=haveMenuMirrorFrame=true;
 publishedClientPid=menuMirrorFrame.clientPid=123;requestedPresentation=2;clientGameState=0x20;
 head.pose.position.x=.4f;update();
 CHECK(theaterCandidate==(mode<29));
 CHECK(compositor.theaterAnchor_.position.x==(mode<29?.4f:.2f));theaterCenter.Finish(true);
 const float old=compositor.theaterAnchor_.position.x;
 for(int i=0;i<500;++i){
   head.pose.position.x+=.01f;clientGameState=i%2?0x04:0x20;
   InvalidateFallbackAnchor();update();
   CHECK(!theaterBlocked&&!theaterSampled&&!theaterCandidate);
   CHECK(compositor.theaterAnchor_.position.x==old&&FallbackAnchor.position.x==old);
 }
 // GAME -> GAMEEXIT -> RESULT, independent LOCAL anchor, no new cockpit basis.
 theaterCenter.Enter(true);refreshMenuAnchorAfterLocate=true;menuProjectionAnchorValid=false;
 CHECK(!FallbackAnchorValid);clientGameState=0x1c;head.pose.position.x=.68f;update();
 CHECK(theaterSampled&&!theaterCandidate&&theaterCenter.returning);
 CHECK(FallbackAnchor.position.x==.68f);
 clientGameState=0x16;head.pose.position.x=.72f;update();CHECK(theaterCandidate);
 theaterCenter.Finish(false);CHECK(theaterCenter.pending);
 head.pose.position.x=.82f;update();
 CHECK(FallbackAnchor.position.x==.72f); // no head-lock if primary fails repeatedly
 theaterCenter.Finish(true);CHECK(!theaterCenter.pending);
 head.pose.position.x=.87f;update();
 CHECK(!theaterSampled&&FallbackAnchor.position.x==.72f);
 ++ApplicationSpaceGeneration;refreshMenuAnchorAfterLocate=true;
 head.locationFlags=3;update();CHECK(theaterBlocked);
 head.locationFlags=15;update();CHECK(!theaterBlocked&&theaterSampled);
 CHECK(FallbackAnchor.position.x==.87f);
 CHECK(creates==0&&destroys==0&&ApplicationSpaceGeneration==4);
 return 0;
}
"""
cpp(code,range(-8,54))
print('PASS: real host theater gate, 62 routes, 20k level LOCAL headings, LOCAL plane and fallback, F10, startup, game exit and delayed fresh menu on re-wear, reset markers and race tail')

# A proposed anchor can survive a failed primary render. The successful
# retry has no new head sample and can come after both periodic traces end.
# Run the real logging branch, not just Latch::Finish, against a bounded sink.
log_type = function(H, 'struct R23FieldHostLog')
log_type = log_type.replace(function(H, 'R23FieldHostLog() noexcept'), '')
log_type = log_type.replace('std::ofstream sink;', 'TestSink sink;')
post = H[H.index('const bool primaryTheaterReceipt ='):H.index('fieldHost.StartHandoff(')]
receipt, center = post.split(function(post, 'if (fieldHost.SkySinkReady())'))
support = r"""
#include <array>
#include <sstream>
#include <string>
using ULONGLONG=unsigned long long;
ULONGLONG GetTickCount64(){return 100;}
struct TestSink : std::ostringstream {
 bool enabled=true; bool is_open()const noexcept{return enabled;}
};
""" + log_type + ';\n'
proof = code[:code.index(' if(mode>=32)')].replace('int main(',support+'int main(') + r"""
 R23FieldHostLog fieldHost;
 fieldHost.sink.enabled=mode!=5;
 bool theaterWaiting=false, unseenTheaterProposal=false;
 unsigned hostSequence=0;
 auto full=[&](){for(int i=0;i<520;++i)fieldHost.Row("pose_basis",i);};
 auto show=[&](float x,bool render,bool fallback=false){
   head.pose.position.x=x;
   if(fs.shouldRender&&vc>=2)update();
   else {theaterBlocked=fs.shouldRender;theaterSampled=theaterCandidate=false;}
   ++hostSequence;
   const auto presentation=OutRunVR::PresentationTheater;
   const bool layerReady=render,actualSubmittedLayer=render||fallback;
   const int endResult=XR_SUCCESS,submissionSerialBefore=7,submissionSerialAfter=8;
   struct Counts{unsigned anchoredLocal;} finalBefore{0},finalAfter{unsigned(fallback)};
   const char* finalLayerKind=render?"menu-local-fixed-quad-fresh":"none";
   const char* actualFinalLayerKind=fallback?"fallback-r26-local-quad":finalLayerKind;
   OutRunVrFinalTest::LastSubmittedInLocal=actualSubmittedLayer;
   struct {XrPosef pose;} quad{compositor.theaterAnchor_};
""" + receipt + center + r"""
   }
 };
 if(mode>=200){
    // A genuinely fresh desktop is not necessarily the new game's menu.
    // Same causal QPC window as R23RenderTheater; use the latest causal
    // completed mono if the renderer already published the next menu frame.
    const bool expect=mode==200||mode==201||mode==204||mode==211||mode==220||mode==221;
    const auto gen=OutRunVR::RenderFrameRunGenerationIndex;
    menuMirrorFrame.reserved[gen]=8;
    compositor.lastCapturePresentQpc_=1000;
    menuMirrorFrame.presentQpc=mode==200?1000:mode==201?900:mode==202?899:1003;
    auto& h=renderFrames.history;
    h[0]=menuMirrorFrame;h[0].presentQpc=990;
    h[1]=menuMirrorFrame;h[1].presentQpc=995;
    h[3]=menuMirrorFrame;
    if(mode==203)h={};
    if(mode==205)h[1].presentationMode=OutRunVR::PresentationGameplay;
    if(mode==206)h[1].failureReason=OutRunVR::StereoFailurePresentFailed;
    if(mode==207)h[1].flags=OutRunVR::RenderFramePresentInFlight;
    if(mode==208)h[1].reserved[gen]=9;
    if(mode==209)h[1].clientPid=456;
    if(mode==210)renderFrames.stable=false;
    if(mode==211)h[1].failureReason=OutRunVR::StereoFailureMissingLatchedPose;
    if(mode==212)h[1].state=OutRunVR::StereoSbsActive;
    if(mode==213){h[0].presentQpc=h[1].presentQpc;h[0].presentationMode=OutRunVR::PresentationGameplay;}
    if(mode==214)compositor.lastCapturePresentQpc_=0;
    if(mode==215)h[3]={}; // the ring advanced into another owner epoch
    // R13/R7 Reset publishes a real zero-time descriptor, while claiming
    // a new ring initializes unpublished slots with this PID/run and seq=0.
    // Four slot positions including wrap must not bridge the reset. The
    // descriptor allocator may skip outstanding slots, so physical index
    // cannot be used as a publication timestamp.
    if(mode>=216 && mode<=223) {
       const int slot = (mode-216)%4;
       std::array<decltype(menuMirrorFrame),4> ring{};
       auto record = [&](int offset,std::int64_t q, unsigned seq) {
          auto& f=ring[(slot+offset)%4];
          f=menuMirrorFrame;f.presentQpc=q;f.sequence=seq;
          return &f;
       };
       record(0,995,8);
       auto* marker=record(1,0,(mode==220||mode==222)?0:4);
       if(mode==220)marker->presentationMode=0; // virgin, same PID and run
       if(mode==223)marker->presentationMode=OutRunVR::PresentationGameplay;
       marker->state=OutRunVR::StereoDisabled;
       record(2,1003,6);record(3,990,14);
       menuMirrorFrame=ring[(slot+2)%4];renderFrames.history=ring;
       if(mode==221)compositor.lastCapturePresentQpc_=1003; // current post-reset proof
    }
    show(.2f,true);CHECK(!theaterBlocked&&theaterCandidate==expect);
    CHECK(theaterCenter.pending!=expect);
    // Inconclusive provenance never blacks the screen. Only a real fresh
    // menu may take the first durable anchor, then it cannot head-follow.
    compositor.lastCapturePresentQpc_=menuMirrorFrame.presentQpc=1010;
    show(.6f,true);CHECK(!theaterCenter.pending);
    CHECK(theaterCenter.center.position.x==(expect?.2f:.6f));
    return 0;
 }
 if(mode>=100){
    // Run the real zero-layer receipt path, not just an isolated Latch.
    // After a same-LOCAL race return only position may be reacquired.
    const bool vertical=mode==104||mode==105;
    const bool changed=mode==102||mode==103||mode==105||mode==106;
    const float prior=.36f, other=-.72f;
    const auto yaw=[](float a){return XrQuaternionf{0.f,std::sin(.5f*a),0.f,std::cos(.5f*a)};};
    head.pose.orientation=yaw(prior);
    show(.1f,true);CHECK(theaterCenter.accepted&&!theaterCenter.pending);
    theaterCenter.Enter(true);CHECK(theaterCenter.keepHeading);
    refreshMenuAnchorAfterLocate=true;menuProjectionAnchorValid=false;
    if(!vertical){
       head.pose.orientation=yaw(other);
       show(.2f,false);CHECK(theaterCandidate&&unseenTheaterProposal);
       if(mode==101||mode==103)vs.viewStateFlags=3;else head.locationFlags=3;
       show(.3f,false);CHECK(!unseenTheaterProposal);
       head.locationFlags=vs.viewStateFlags=15;
    }
    if(changed){
       refreshMenuAnchorAfterLocate=true;menuProjectionAnchorValid=false;
       if(mode==102||mode==105)++ApplicationSpaceGeneration;
       if(mode==106)PendingGameRequestId=9,PendingGameTargetGeneration=3;
    }
    head.pose.orientation=vertical?XrQuaternionf{-.70710678f,0.f,0.f,.70710678f}:yaw(other);
    show(.61f,true);
    if(mode==105){CHECK(theaterBlocked&&!theaterSampled);head.pose.orientation=yaw(other);show(.61f,true);}
    const float expected=changed?other:prior;
    CHECK(!theaterBlocked&&theaterSampled&&!theaterCenter.pending);
    CHECK(std::abs(theaterCenter.center.orientation.y-yaw(expected).y)<1e-5f);
    CHECK(theaterCenter.center.position.x==.61f&&theaterCenter.center.position.y==head.pose.position.y);
    const auto fixed=compositor.theaterAnchor_;
    head.pose.orientation=yaw(-.97f);show(.9f,true);
    CHECK(!theaterSampled&&compositor.theaterAnchor_.position.x==fixed.position.x);
    return 0;
 }
 if(mode>=9){
    // First menu proposed, but zero layers actually sent. Only a confirmed
    // tracking gap may retire that unseen proposal. A cached or R26 fallback
    // that showed it once already fixes the plane, even across later misses.
    const int path=(mode-9)/4, gap=(mode-9)%4;
    clientGameState=0;
    if(path==1){
       show(.1f,true);CHECK(!theaterCenter.pending);
       theaterCenter.Enter(true);refreshMenuAnchorAfterLocate=true;
       menuProjectionAnchorValid=false;clientGameState=0x16;
    }
    if(path==6){PendingGameRequestId=9;PendingGameTargetGeneration=3;}
    show(.2f,path==3,path==2);
    CHECK(theaterSampled&&theaterCandidate==(path!=6));
    if(path==4)show(.3f,false,true);
    if(path==5){capture.fresh=false;show(.3f,true);capture.fresh=true;}
    show(.4f,false);CHECK(!theaterSampled&&theaterCenter.center.position.x==.2f);
    if(path==11)pendingReferenceSpaceChanges.push_back(fs.predictedDisplayTime+100);
    if(path!=7){
       if(gap&1)vs.viewStateFlags=3;else head.locationFlags=3;
       if(gap&2)fs.shouldRender=0;
       if(path==9)headResult=viewsResult=1;
       if(path==10)beginResult=1;
       show(.5f,false);CHECK(!theaterSampled);
       vs.viewStateFlags=head.locationFlags=15;fs.shouldRender=1;
       headResult=viewsResult=beginResult=0;
    }
    const bool reacquire=path==0||path==1||path==8||path==11;
    if(path==8){capture.fresh=false;show(.55f,true);capture.fresh=true;}
    show(.6f,true);
    const float expected=reacquire?.6f:.2f;
    CHECK(!theaterBlocked&&!theaterCenter.pending&&theaterSampled==reacquire);
    CHECK(compositor.theaterAnchor_.position.x==expected&&FallbackAnchor.position.x==expected);
    // A subsequent genuine tracking-only dropout cannot move a shown menu.
    head.locationFlags=3;show(.7f,false);head.locationFlags=15;show(.8f,true);
    CHECK(!theaterSampled&&theaterCenter.center.position.x==expected);
    return 0;
 }
 if(mode==2)full(); // a boot card must not claim the return-only slot
 clientGameState=0;
 if(mode==8){PendingGameRequestId=9;PendingGameTargetGeneration=3;}
 show(.1f,true);CHECK(!theaterCenter.pending);
 PendingGameRequestId=0;PendingGameTargetGeneration=0;
 if(mode!=0&&mode!=7)full();
 const auto before=fieldHost.rows;
 if(mode==2)CHECK(before<512);
 if(mode==3||mode==8)++ApplicationSpaceGeneration; // re-wear with no race
 else theaterCenter.Enter(mode!=4); // reset or post-race
 refreshMenuAnchorAfterLocate=true;menuProjectionAnchorValid=false;
 clientGameState=0x20;
 if(mode==6){PendingGameRequestId=9;PendingGameTargetGeneration=3;}
 if(mode!=1&&mode!=6)show(.72f,false,mode==7);
 if(mode==6){
    show(.72f,true);CHECK(fieldHost.rows==before); // F12 is not an automatic receipt
    PendingGameRequestId=0;PendingGameTargetGeneration=0;
    theaterCenter.Enter(true);refreshMenuAnchorAfterLocate=true;menuProjectionAnchorValid=false;
 }
 show(mode==1||mode==6?.72f:.82f,true);
 CHECK(!theaterCenter.pending&&theaterCenter.center.position.x==.72f);
 if(mode==5){CHECK(fieldHost.sink.str().empty()&&!fieldHost.rows);return 0;}
 const auto accepted=fieldHost.rows;CHECK(accepted<=512);
 const std::string key="\ttheater_center\t2000\t"+std::to_string(hostSequence)+"\t32\t";
 const auto log=fieldHost.sink.str();
 if(mode==0||mode==7){
   const auto prior=log.find("\ttheater_center\t2000\t2\t32\t");
   CHECK(prior!=std::string::npos);
   const auto first=log.substr(prior,log.find('\n',prior)-prior);
   CHECK(first.find(mode==7?"\tfallback-r26-local-quad\t1\t":"\tnone\t0\t")!=std::string::npos);
 }
 auto pos=log.find(key);CHECK(pos!=std::string::npos);
 const auto line=log.substr(pos,log.find('\n',pos)-pos);
 CHECK(std::count(line.begin(),line.end(),'\t')==27); // 19 legacy fields + hold/head/origin
 CHECK(line.size()<500&&line.find("\t1\tmenu-local-fixed-quad-fresh\t1\t0.72\t")!=std::string::npos);
 for(int i=0;i<120;++i)show(.9f,true);
 CHECK(accepted==fieldHost.rows);
 if(mode!=0&&mode!=7){
   CHECK(accepted==512&&before==511);
   for(int i=0;i<6;++i){theaterCenter.Enter(true);show(.99f,true);}
   CHECK(fieldHost.sink.str()==log&&log.find("\trow_limit\n")!=std::string::npos);
   CHECK(log.find("\trow_limit\n")==log.rfind("\trow_limit\n"));
 }
 return 0;
}
"""
cpp(proof,[*range(9+12*4),*range(100,107),*range(200,224)])
print('PASS: 7 same-LOCAL return-heading/vertical/explicit-center conditions and 24 mono capture provenance conditions')
print('PASS: theater retry confirmation after fallback, boot, F12, re-wear, reset, log-off and event pressure; 48 first-layer tracking transitions')

# The independent fixture runs against the real presentation-switch code.
import subprocess, sys
from pathlib import Path
subprocess.run([sys.executable, str(Path(__file__).with_name("test_v003_menu_return_heading.py"))], check=True)
