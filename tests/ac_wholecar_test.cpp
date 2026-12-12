// Portable tests for selection, actual owner, queue count, and fallback.
#include "ac_view_policy.hpp"
#include <cassert>
#include <cstdio>
using namespace OutRunVR::DinoSidecar;
int main(){
    assert(AcRequested(L"2D",L"1")==AcMode::Desktop);
    assert(AcRequested(L"VR",L"1")==AcMode::Stereo);
    assert(AcRequested(nullptr,nullptr)==AcMode::Off);
    for(auto s:{L"",L"vr",L"2D ",L"2DVR"})assert(AcRequested(s,L"1")==AcMode::Off);
    for(auto s:{L"",L"0",L"01",L"11"})assert(AcRequested(L"VR",s)==AcMode::Off);
    unsigned cases=0;
    for(int m=0;m<30;++m)for(int lane=0;lane<8;++lane)for(int camera=0;camera<3;++camera){
        const auto canonical=CanonicalFerrariExternalCarId(static_cast<unsigned char>(m));
        assert(AcModel(true,m,lane)==m);
        assert(AcModel(false,m,lane)==lane);
        assert(AcSelected(m,m,canonical));
        assert(!AcSelected(m,(m+1)%30,canonical));
        assert(!AcSelected(m,m,-1));
        assert(!AcSelected(m,m,(canonical+1)%15));
        assert(AcView(true,camera));
        assert(AcView(false,camera)==(camera==1));
        ++cases;
    }
    assert(!AcSelected(255,255,2)&&!AcSelected(-1,-1,2)&&!AcSelected(30,30,2));
    assert(!AcView(true,-1)&&!AcView(true,3));
    const auto& profile=*NativeModelProfileFor(2);
    for(unsigned fault=0;fault<8;++fault){
        AcMonoGroups g{2};
        unsigned omissions=0,draws=0;
        assert(!g.Owns(profile.prefix));
        for(unsigned group=0;group<3;++group){
            g.Begin(fault!=1);g.Started(fault!=2);
            const auto id=profile.prefix+unsigned(group==0?17:group==1?0:1);
            assert(!g.Owns(id+0x10000u));
            assert(!g.Owns(profile.prefix+(group==1?17u:0u)));
            if(g.Admit(g.Owns(id)&&fault!=3,fault!=4,[&](){++draws;return fault!=5;}))++omissions;
            if(fault==6)g.failed=true;
            g.End(fault!=7);
        }
        assert(g.Complete()==(fault==0));
        assert(draws==(fault>0&&fault<5?0:1));
        assert(omissions==(!fault?3u:fault>=6?1u:0u));
    }
    AcMonoGroups c2c{2};c2c.c2c=true;
    c2c.Begin(true);c2c.Started(true);
    assert(c2c.Owns(0x30011)&&c2c.Owns(0x30000)&&!c2c.Owns(0x30001));
    c2c.End(true);c2c.Begin(true);c2c.Started(true);
    assert(!c2c.Owns(0x30011)&&!c2c.Owns(0x30000)&&c2c.Owns(0x30001));
    AcMonoGroups alt{2};alt.alternate=0x30010;
    alt.Begin(true);alt.Started(true);assert(!alt.Owns(0x30010));alt.End(true);
    alt.Begin(true);alt.Started(true);assert(alt.Owns(0x30010)&&!alt.Owns(0x30000));
    NativeVehicleStockReplay r{};r.model=2;r.alternateBody=0x30010;r.group=true;
    r.opened=1;assert(!r.OwnsObject(0x30010));r.opened=2;assert(r.OwnsObject(0x30010));
    assert(!r.OwnsObject(0x30000)&&r.ExpectedGroups()==2);
    std::printf("AC all views: %u model/lane/camera rows; mono refusal and group ownership OK\n",cases);
}
