#!/usr/bin/env python3
"""Exercise the real LOCAL latch, both distances and the host's race-return branch."""
from verify_v003_xr_edges_mock import H, cpp, recenter

start = H.index('if (presentation != lastPresentation)')
end = H.index('theaterCenter.Enter(lastPresentation == OutRunVR::PresentationGameplay);', start)
entry = H[H.rindex('menuProjectionAnchorValid = false;',start,end):end] + \
    'theaterCenter.Enter(lastPresentation == OutRunVR::PresentationGameplay);'
cpp(recenter + r"""
#include "runtime/theater_center.hpp"
namespace OutRunVR { enum {PresentationGameplay=1}; }
using namespace OutRunVrTheaterCenter;
using namespace OutRunVrR26RecenterHardening;
struct Compositor {XrPosef theaterAnchor_{};bool theaterAnchorValid_=false;};
int main(int argc,char** argv) {
    const int mode=std::atoi(argv[1]);
    Compositor c; Latch theaterCenter;
    XrSpace local=10;unsigned gen=4;
    // Valid prior zero heading or intentional nonzero heading. Signed
    // head rotation on return is not a change of the user's LOCAL basis.
    XrPosef prior{{0,0,0,1},{0,0,0}};
    if(mode==1 || mode==10) prior.orientation={0,-.2588190451f,0,.9659258263f};
    CHECK(theaterCenter.Prepare(local,gen,true,true,mode==10,mode!=7,prior));
    theaterCenter.Finish(mode!=6);
    bool menuProjectionAnchorValid=true,refreshMenuAnchorAfterLocate=mode==4;
    int lastPresentation=mode==5?0:1;
""" + entry + r"""
    CHECK(!menuProjectionAnchorValid&&refreshMenuAnchorAfterLocate);
    if(mode==2)++gen;
    if(mode==3)++local;
    // Rounded sample exercises simultaneous pitch and roll, not a yaw offset.
    XrPosef h{{-.105201f,-.0405755f,.0223093f,-.993372f},{.12f,.14f,.16f}};
    auto current=h; CHECK(NormalizeRigidPose(current)&&LevelHeading(current));
    const auto expected=mode==0||mode==1||mode==9||mode==10 ? prior : current;
    auto check=[&](XrPosef head,bool keep) {
       theaterCenter.Bind(c);
       const auto& q=keep?expected.orientation:current.orientation;
       return std::abs(c.theaterAnchor_.orientation.y-q.y)<1.e-5f &&
              std::abs(FallbackAnchor.orientation.y-q.y)<1.e-5f &&
              std::abs(c.theaterAnchor_.position.x-(head.position.x-2*q.y*q.w))<1.e-5f &&
              std::abs(FallbackAnchor.position.x-(head.position.x-3*q.y*q.w))<1.e-5f &&
              c.theaterAnchor_.position.y==head.position.y &&
              FallbackAnchor.position.y==head.position.y;
    };
    if(mode==9) {
        CHECK(!theaterCenter.Prepare(local,gen,true,false,false,false,h));
        CHECK(theaterCenter.Prepare(local,gen,true,true,false,false,h));
        CHECK(!theaterCenter.candidate&&check(h,true));
        theaterCenter.Finish(true); h.position.x=.21f;
    }
    CHECK(theaterCenter.Prepare(local,gen,mode!=9,true,mode==8,true,h));
    CHECK(check(h,true));
    theaterCenter.Finish(false);
    auto movement=h;movement.position.x+=.5f;movement.orientation={0,0,0,1};
    for(int i=0;i<300;++i) {
        CHECK(theaterCenter.Prepare(local,gen,false,true,false,true,movement));
        CHECK(!theaterCenter.sampled&&check(h,true));theaterCenter.Finish(true);
    }
    // In-theater reference change with identical handle and generation wins.
    CHECK(theaterCenter.Prepare(local,gen,true,true,false,true,h));
    CHECK(check(h,false));
    return 0;
}
""",range(11))
print("PASS 11 menu returns: accepted LOCAL heading, current seat/height, failed receipt retry, no head lock, re-wear/manual/same-handle invalidations")
