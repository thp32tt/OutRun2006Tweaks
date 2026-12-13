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
    // PC executable: vehicle selection table 68EA10, resource table 5B2FE0.
    // Cross-check by model path: r4dius/outrun2-decomp @
    // 260995bffc739e6f228be08ba15d3d0e3c86e8b3 src/platform/frontend_vehicle_data.hpp.
    // Native F50/F50_t use PMT 1/14e; Dino/Dino_t use 2/14f. This is NOT
    // a test derived by round-tripping the production conversion.
    constexpr int physicalByMenu[]={1,4,0,7,10,14,6,2,11,9,3,8,13,12,5,
                                    16,19,15,22,25,29,21,17,26,24,18,23,28,27,20};
    constexpr unsigned bankByMenu[]={2,5,1,8,6,0x14d,7,3,0x14a,0xb,0xa,9,0x14c,0x14b,4,
        0x14f,0x152,0x14e,0x155,0x153,0x15c,0x154,0x150,0x159,0x158,0x157,0x156,0x15b,0x15a,0x151};
    constexpr int manager[]={0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,28};
    unsigned cases=0;
    assert(AcModel(true,0,0)==2&&AcModel(true,15,0)==17);
    assert(AcModel(true,1,0)==0&&AcModel(true,16,0)==15);
    assert(AcModel(true,27,0)==28&&AcModel(true,28,0)==27);
    for(int menu=0;menu<30;++menu){
        const int m=physicalByMenu[menu];
        const int canonical=menu==28?28:menu%15;
        const auto* profile=NativeModelProfileFor(m);
        assert(profile&&(profile->prefix>>16)==bankByMenu[menu]);
        for(int lane=0;lane<8;++lane)for(int camera=0;camera<3;++camera){
            const auto id=AcModel(true,m,lane);
            assert(id==menu&&AcModel(false,m,lane)==lane);
            assert(!AcSelected(id,(m+1)%30,canonical));
            assert(!AcSelected(id,m,-1)&&!AcSelected(id,m,30));
            for(int requested:manager){
                assert(AcSelected(id,m,requested)==(requested==canonical));
                assert(AcNativeSelected(m,m,requested)==(requested==canonical));
                assert(!AcNativeSelected(m,(m+15)%30,requested));
                assert(!AcNativeSelected(m,(m+1)%30,requested));
            }
            assert(AcView(true,camera));
            assert(AcView(false,camera)==(camera==1));
            ++cases;
        }
    }
    for(int bad:{-257,-1,30,127,255,256,257}){
        assert(!AcNativeSelected(bad,bad,2)&&AcMenuVariant(bad)==255&&AcAssetSlot(bad)==255);
        assert(!AcNativeSelected(0,0,bad));
    }
    assert(!AcNativeSelected(0,0,17)&&!AcNativeSelected(15,15,17));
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
