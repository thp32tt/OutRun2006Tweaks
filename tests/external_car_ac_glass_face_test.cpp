// Synthetic opposing panes in front of a driver's eyes. Runs with no D3D runtime.
// Projection test computes winding from actual divided vertex positions, independently
// of the production determinant rule. CW/CCW are visual screen winding, not y-down area.
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include "../src/vr/game/external_car_ac_glass_face.hpp"
using namespace OutRunVR::DinoSidecar;
using M=std::array<float,16>; using P=std::array<double,4>;using Tri=std::array<P,3>;
constexpr M identity={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
static P mul(const P& a,const M& m){P q{};for(int i=0;i<4;++i)for(int k=0;k<4;++k)q[i]+=a[k]*m[k*4+i];return q;}
static bool drawn(Tri t, M w, M v, M p, AcCullFace c){
    for(auto& e:t){e=mul(mul(mul(e,w),v),p);assert(e[3]>0);e[0]/=e[3];e[1]/=e[3];}
    double area=(t[1][0]-t[0][0])*(t[2][1]-t[0][1])-(t[1][1]-t[0][1])*(t[2][0]-t[0][0]); assert(std::abs(area)>1.e-5);
    return c==AcCullFace::None || (area>0&&c==AcCullFace::Clockwise)||(area<0&&c==AcCullFace::CounterClockwise);
}
int main(){
    // In original KN5 RH space +Z is nose. Inside at z=0, so the front of
    // an inward pane at z=2 has a negative-z geometric normal.
    const Tri inward{{P{-.9,-.45,2,1},P{0,.45,2,1},P{.9,-.45,2,1}}};
    auto outward=inward;std::swap(outward[1],outward[2]);
    unsigned n=0;
    for(float head:{-.03f,.03f})for(float wx:{1.f,-1.f})for(float vx:{1.f,-1.f})
    for(float hand:{1.f,-1.f})for(float flipX:{1.f,-1.f})for(float flipY:{1.f,-1.f}){
        M w=identity,v=identity,p{};w[0]=wx;w[4]=.14f;w[12]=.05f;w[5]=.9f;
        v[0]=vx;v[10]=hand;v[12]=head;v[4]=.05f;
        p[0]=flipX*1.4f;p[5]=flipY*1.1f;p[11]=hand;p[8]=.12f;p[9]=-.16f;p[10]=hand;p[14]=-.1f;
        const auto c=AcGlassCullFace(true,true,w.data(),v.data(),p.data());
        const bool inner=drawn(inward,w,v,p,c),outer=drawn(outward,w,v,p,c);
        if(!inner||outer){std::cerr<<"cockpit pane lost or exterior back rendered: inside="<<inner<<" exterior="<<outer<<"\n";return 1;}
        // Authored front pane remains visible; the dark back pane contributes no alpha.
        double dst=.8;if(outer) dst=.1*.55+dst*.45;if(inner)dst=.6*.25+dst*.75;
        assert(std::abs(dst-.75)<1.e-8);
        for(auto mode:{std::array<bool,2>{false,true},{true,false},{false,false}})
            assert(AcGlassCullFace(mode[0],mode[1],w.data(),v.data(),p.data())==AcCullFace::None);
        ++n;
    }
    M p=identity,v=identity,w=identity;
    assert(AcGlassCullFace(true,true,w.data(),v.data(),p.data())==AcCullFace::Unproven); // orthographic isn't the cockpit ray model
    p[15]=0;p[11]=1;p[0]=0;
    assert(AcGlassCullFace(true,true,w.data(),v.data(),p.data())==AcCullFace::Unproven);
    p[0]=1;v[5]=std::numeric_limits<float>::quiet_NaN();
    assert(AcGlassCullFace(true,true,w.data(),v.data(),p.data())==AcCullFace::Unproven);
    std::cout<<"AC facing: "<<n<<" eye/transform cases; authored front tint preserved, exterior back culled, legacy unaffected\n";
}
