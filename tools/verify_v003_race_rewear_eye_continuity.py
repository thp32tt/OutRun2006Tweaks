from pathlib import Path
from sys import path
path.insert(0,str(Path('tools').resolve()))
from verify_v003_xr_edges_mock import cpp,recenter
game=Path("src/vr/game/quest_cockpit_v2_apk_xr_pose.hpp").resolve()
code=recenter+'\n#include "'+game.as_posix()+'"\n'+r"""
#include <random>
using namespace OutRunVR::QuestCockpitV2;
using namespace OutRunVrR26RecenterHardening;
XrPosef convert(NativePose p){return {{p.q.x,p.q.y,p.q.z,p.q.w},{p.p.x,p.p.y,p.p.z}};}
NativePose convert(XrPosef p){return {{p.orientation.x,p.orientation.y,p.orientation.z,p.orientation.w},{p.position.x,p.position.y,p.position.z}};}
bool closePose(NativePose x,NativePose y) {
  auto d=[](float a,float b){return std::abs(a-b)<.00002f;};
  const float dot=x.q.x*y.q.x+x.q.y*y.q.y+x.q.z*y.q.z+x.q.w*y.q.w;
  return d(1.f,std::abs(dot))&&d(x.p.x,y.p.x)&&d(x.p.y,y.p.y)&&d(x.p.z,y.p.z);
}
int main(){
    std::mt19937 rng(14623);
    std::uniform_real_distribution<float> d(-1.f,1.f);
    auto q=[&](float y,float p,float r){
      return ProductNative({0,std::sin(y),0,std::cos(y)},
         ProductNative({std::sin(p),0,0,std::cos(p)},{0,0,std::sin(r),std::cos(r)}));
    };
    auto pose=[&](){return NativePose{q(d(rng)*1.55f,d(rng)*.55f,d(rng)*.4f),
                        {d(rng)*2,d(rng)*2,d(rng)*2}};};
    for(int i=0;i<20000;++i){
        auto a=pose(),oldHead=pose(),event=pose();NativePose center,head{},newHead{},newHeadInApp{};
        CHECK(NativeYawOrigin(pose(),center));
        CHECK(NativeInverseOriginCompose(a,oldHead,head));
        CHECK(NativeInverseOriginCompose(event,oldHead,newHead));
        auto b=convert(a);
        CHECK(RebaseOffset(b,convert(event)));
        CHECK(NativeInverseOriginCompose(convert(b),newHead,newHeadInApp));
        CHECK(closePose(head,newHeadInApp));
        for(int side:{-1,1}){
            NativePose left{},right{};
            const NativePose eye{q(side*.03f,0,0),{side*.032f,.001f,-.003f}};
            CHECK(NativeStereoEye(center,head,eye,left));
            CHECK(NativeStereoEye(center,newHeadInApp,eye,right));
            CHECK(closePose(left,right));
        }
    }
    return 0;
}
"""
cpp(code,[0])
print('PASS: 20,000 seeded 6DoF LOCAL-origin transforms and 40,000 Quest NativeStereoEye pose comparisons at 2e-5 tolerance, non-zero app offsets, randomized pitch/roll/yaw, canted eyes.')
