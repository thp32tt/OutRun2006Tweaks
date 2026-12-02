#include "../src/vr/game/external_car_native_stock_replay.hpp"
#include <cassert>
#include <iostream>
using namespace OutRunVR::DinoSidecar;
int main(){
    unsigned cases=0;
    for(unsigned missing=0;missing<4;++missing)
    for(unsigned invalid=0;invalid<4;++invalid)
    for(unsigned mismatch=0;mismatch<3;++mismatch){
        NativeVehicleStockReplay r{};r.key={1,2,3,4,5,6};
        {
            ScopedNativeVehicleStockReplay owner(r);
            assert(ActiveNativeVehicleStockReplay==&r&&!r.StockOnly());
            for(unsigned group=1;group<=3;++group){
                if(group==missing)continue;
                r.Open(group!=invalid);
                {ScopedNativeVehiclePhysical p(true);
                 if(r.StockOnly()){++r.omitted[0];if(mismatch!=group)++r.omitted[1];}}
                r.Close(true);
            }
        }
        assert(!ActiveNativeVehicleStockReplay);
        assert(r.Ready()==(missing==0&&invalid==0&&mismatch==0));
        ++cases;
    }
    // Independent retail field fixture, extracted from the SHA-pinned executable.
    constexpr std::uint32_t retail[30][26]={
        {0x10011u,0x10012u,0x10000u,0x10014u,0x10015u,0x10013u,0xffffffffu,0x1000du,0x1000eu,0x1000fu,0x10016u,0x10001u,0x10005u,0x10009u,0x10017u,0x10002u,0x10006u,0x1000au,0x10018u,0x10003u,0x10007u,0x1000bu,0x10019u,0x10004u,0x10008u,0x1000cu}, // model 0
        {0x20005u,0x20006u,0x20000u,0x20008u,0x20009u,0x20007u,0xffffffffu,0x20001u,0x20002u,0x20003u,0x2000au,0xffffffffu,0xffffffffu,0xffffffffu,0x2000bu,0xffffffffu,0xffffffffu,0xffffffffu,0x2000cu,0xffffffffu,0xffffffffu,0xffffffffu,0x2000du,0xffffffffu,0xffffffffu,0xffffffffu}, // model 1
        {0x30011u,0x30012u,0x30000u,0x30015u,0x30016u,0x30013u,0x30014u,0x3000du,0x3000eu,0x3000fu,0x30017u,0x30001u,0x30005u,0x30009u,0x30018u,0x30002u,0x30006u,0x3000au,0x30019u,0x30003u,0x30007u,0x3000bu,0x3001au,0x30004u,0x30008u,0x3000cu}, // model 2
        {0xa0011u,0xa0012u,0xa0000u,0xa0015u,0xa0016u,0xa0013u,0xa0014u,0xa000du,0xa000eu,0xa000fu,0xa0017u,0xa0001u,0xa0005u,0xa0009u,0xa0018u,0xa0002u,0xa0006u,0xa000au,0xa0019u,0xa0003u,0xa0007u,0xa000bu,0xa001au,0xa0004u,0xa0008u,0xa000cu}, // model 3
        {0x50011u,0x50012u,0x50000u,0x50015u,0x50016u,0x50013u,0x50014u,0x5000du,0x5000eu,0x5000fu,0x50017u,0x50001u,0x50005u,0x50009u,0x50018u,0x50002u,0x50006u,0x5000au,0x50019u,0x50003u,0x50007u,0x5000bu,0x5001au,0x50004u,0x50008u,0x5000cu}, // model 4
        {0x40011u,0x40012u,0x40000u,0x40019u,0x40014u,0x40013u,0xffffffffu,0x4000du,0x4000eu,0x4000fu,0x40015u,0x40001u,0x40005u,0x40009u,0x40016u,0x40002u,0x40006u,0x4000au,0x40017u,0x40003u,0x40007u,0x4000bu,0x40018u,0x40004u,0x40008u,0x4000cu}, // model 5
        {0x70011u,0x70012u,0x70000u,0x70015u,0x70016u,0x70013u,0x70014u,0x7000du,0x7000eu,0x7000fu,0x70017u,0x70001u,0x70005u,0x70009u,0x70018u,0x70002u,0x70006u,0x7000au,0x70019u,0x70003u,0x70007u,0x7000bu,0x7001au,0x70004u,0x70008u,0x7000cu}, // model 6
        {0x80011u,0x80012u,0x80000u,0xffffffffu,0x80014u,0x80013u,0xffffffffu,0x8000du,0x8000eu,0x8000fu,0x80015u,0x80001u,0x80005u,0x80009u,0x80016u,0x80002u,0x80006u,0x8000au,0x80017u,0x80003u,0x80007u,0x8000bu,0x80018u,0x80004u,0x80008u,0x8000cu}, // model 7
        {0x90011u,0x90012u,0x90000u,0x90015u,0x90016u,0x90013u,0x90014u,0x9000du,0x9000eu,0x9000fu,0x90017u,0x90001u,0x90005u,0x90009u,0x90018u,0x90002u,0x90006u,0x9000au,0x90019u,0x90003u,0x90007u,0x9000bu,0x9001au,0x90004u,0x90008u,0x9000cu}, // model 8
        {0xb0005u,0xb0006u,0xb0000u,0xb0008u,0xb0009u,0xb0007u,0xffffffffu,0xb0001u,0xb0002u,0xb0003u,0xb000au,0xffffffffu,0xffffffffu,0xffffffffu,0xb000bu,0xffffffffu,0xffffffffu,0xffffffffu,0xb000cu,0xffffffffu,0xffffffffu,0xffffffffu,0xb000du,0xffffffffu,0xffffffffu,0xffffffffu}, // model 9
        {0x60011u,0x60012u,0x60000u,0x60015u,0x60016u,0x60013u,0x60014u,0x6000du,0x6000eu,0x6000fu,0x60017u,0x60001u,0x60005u,0x60009u,0x60018u,0x60002u,0x60006u,0x6000au,0x60019u,0x60003u,0x60007u,0x6000bu,0x6001au,0x60004u,0x60008u,0x6000cu}, // model 10
        {0x14a0011u,0x14a0012u,0x14a0000u,0x14a0015u,0x14a0016u,0x14a0013u,0x14a0014u,0x14a000du,0x14a000eu,0x14a000fu,0x14a0017u,0x14a0001u,0x14a0005u,0x14a0009u,0x14a0018u,0x14a0002u,0x14a0006u,0x14a000au,0x14a0019u,0x14a0003u,0x14a0007u,0x14a000bu,0x14a001au,0x14a0004u,0x14a0008u,0x14a000cu}, // model 11
        {0x14b0011u,0x14b0012u,0x14b0000u,0xffffffffu,0x14b0014u,0x14b0013u,0xffffffffu,0x14b000du,0x14b000eu,0x14b000fu,0x14b0015u,0x14b0001u,0x14b0005u,0x14b0009u,0x14b0016u,0x14b0002u,0x14b0006u,0x14b000au,0x14b0017u,0x14b0003u,0x14b0007u,0x14b000bu,0x14b0018u,0x14b0004u,0x14b0008u,0x14b000cu}, // model 12
        {0x14c0011u,0x14c0012u,0x14c0000u,0x14c0014u,0x14c0015u,0x14c0013u,0xffffffffu,0x14c000du,0x14c000eu,0x14c000fu,0x14c0016u,0x14c0001u,0x14c0005u,0x14c0009u,0x14c0017u,0x14c0002u,0x14c0006u,0x14c000au,0x14c0018u,0x14c0003u,0x14c0007u,0x14c000bu,0x14c0019u,0x14c0004u,0x14c0008u,0x14c000cu}, // model 13
        {0x14d0011u,0x14d0012u,0x14d0000u,0xffffffffu,0x14d0015u,0x14d0013u,0xffffffffu,0x14d000du,0x14d000eu,0x14d000fu,0x14d0016u,0x14d0001u,0x14d0005u,0x14d0009u,0x14d0017u,0x14d0002u,0x14d0006u,0x14d000au,0x14d0018u,0x14d0003u,0x14d0007u,0x14d000bu,0x14d0019u,0x14d0004u,0x14d0008u,0x14d000cu}, // model 14
        {0x14e0011u,0x14e0012u,0x14e0000u,0x14e0014u,0x14e0015u,0x14e0013u,0xffffffffu,0x14e000du,0x14e000eu,0x14e000fu,0x14e0016u,0x14e0001u,0x14e0005u,0x14e0009u,0x14e0017u,0x14e0002u,0x14e0006u,0x14e000au,0x14e0018u,0x14e0003u,0x14e0007u,0x14e000bu,0x14e0019u,0x14e0004u,0x14e0008u,0x14e000cu}, // model 15
        {0x14f0005u,0x14f0006u,0x14f0000u,0x14f0008u,0x14f0009u,0x14f0007u,0xffffffffu,0x14f0001u,0x14f0002u,0x14f0003u,0x14f000au,0xffffffffu,0xffffffffu,0xffffffffu,0x14f000bu,0xffffffffu,0xffffffffu,0xffffffffu,0x14f000cu,0xffffffffu,0xffffffffu,0xffffffffu,0x14f000du,0xffffffffu,0xffffffffu,0xffffffffu}, // model 16
        {0x1500011u,0x1500012u,0x1500000u,0x1500015u,0x1500016u,0x1500013u,0x1500014u,0x150000du,0x150000eu,0x150000fu,0x1500017u,0x1500001u,0x1500005u,0x1500009u,0x1500018u,0x1500002u,0x1500006u,0x150000au,0x1500019u,0x1500003u,0x1500007u,0x150000bu,0x150001au,0x1500004u,0x1500008u,0x150000cu}, // model 17
        {0x1570011u,0x1570012u,0x1570000u,0x1570015u,0x1570016u,0x1570013u,0x1570014u,0x157000du,0x157000eu,0x157000fu,0x1570017u,0x1570001u,0x1570005u,0x1570009u,0x1570018u,0x1570002u,0x1570006u,0x157000au,0x1570019u,0x1570003u,0x1570007u,0x157000bu,0x157001au,0x1570004u,0x1570008u,0x157000cu}, // model 18
        {0x1520011u,0x1520012u,0x1520000u,0x1520015u,0x1520016u,0x1520013u,0x1520014u,0x152000du,0x152000eu,0x152000fu,0x1520017u,0x1520001u,0x1520005u,0x1520009u,0x1520018u,0x1520002u,0x1520006u,0x152000au,0x1520019u,0x1520003u,0x1520007u,0x152000bu,0x152001au,0x1520004u,0x1520008u,0x152000cu}, // model 19
        {0x1510011u,0x1510012u,0x1510000u,0xffffffffu,0x1510014u,0x1510013u,0xffffffffu,0x151000du,0x151000eu,0x151000fu,0x1510015u,0x1510001u,0x1510005u,0x1510009u,0x1510016u,0x1510002u,0x1510006u,0x151000au,0x1510017u,0x1510003u,0x1510007u,0x151000bu,0x1510018u,0x1510004u,0x1510008u,0x151000cu}, // model 20
        {0x1540011u,0x1540012u,0x1540000u,0x1540015u,0x1540016u,0x1540013u,0x1540014u,0x154000du,0x154000eu,0x154000fu,0x1540017u,0x1540001u,0x1540005u,0x1540009u,0x1540018u,0x1540002u,0x1540006u,0x154000au,0x1540019u,0x1540003u,0x1540007u,0x154000bu,0x154001au,0x1540004u,0x1540008u,0x154000cu}, // model 21
        {0x1550011u,0x1550012u,0x1550000u,0xffffffffu,0x1550014u,0x1550013u,0xffffffffu,0x155000du,0x155000eu,0x155000fu,0x1550015u,0x1550001u,0x1550005u,0x1550009u,0x1550016u,0x1550002u,0x1550006u,0x155000au,0x1550017u,0x1550003u,0x1550007u,0x155000bu,0x1550018u,0x1550004u,0x1550008u,0x155000cu}, // model 22
        {0x1560011u,0x1560012u,0x1560000u,0x1560015u,0x1560016u,0x1560013u,0x1560014u,0x156000du,0x156000eu,0x156000fu,0x1560017u,0x1560001u,0x1560005u,0x1560009u,0x1560018u,0x1560002u,0x1560006u,0x156000au,0x1560019u,0x1560003u,0x1560007u,0x156000bu,0x156001au,0x1560004u,0x1560008u,0x156000cu}, // model 23
        {0x1580005u,0x1580006u,0x1580000u,0x1580008u,0x1580009u,0x1580007u,0xffffffffu,0x1580001u,0x1580002u,0x1580003u,0x158000au,0xffffffffu,0xffffffffu,0xffffffffu,0x158000bu,0xffffffffu,0xffffffffu,0xffffffffu,0x158000cu,0xffffffffu,0xffffffffu,0xffffffffu,0x158000du,0xffffffffu,0xffffffffu,0xffffffffu}, // model 24
        {0x1530011u,0x1530012u,0x1530000u,0x1530015u,0x1530016u,0x1530013u,0x1530014u,0x153000du,0x153000eu,0x153000fu,0x1530017u,0x1530001u,0x1530005u,0x1530009u,0x1530018u,0x1530002u,0x1530006u,0x153000au,0x1530019u,0x1530003u,0x1530007u,0x153000bu,0x153001au,0x1530004u,0x1530008u,0x153000cu}, // model 25
        {0x1590011u,0x1590012u,0x1590000u,0x1590015u,0x1590016u,0x1590013u,0x1590014u,0x159000du,0x159000eu,0x159000fu,0x1590017u,0x1590001u,0x1590005u,0x1590009u,0x1590018u,0x1590002u,0x1590006u,0x159000au,0x1590019u,0x1590003u,0x1590007u,0x159000bu,0x159001au,0x1590004u,0x1590008u,0x159000cu}, // model 26
        {0x15a0011u,0x15a0012u,0x15a0000u,0xffffffffu,0x15a0014u,0x15a0013u,0xffffffffu,0x15a000du,0x15a000eu,0x15a000fu,0x15a0015u,0x15a0001u,0x15a0005u,0x15a0009u,0x15a0016u,0x15a0002u,0x15a0006u,0x15a000au,0x15a0017u,0x15a0003u,0x15a0007u,0x15a000bu,0x15a0018u,0x15a0004u,0x15a0008u,0x15a000cu}, // model 27
        {0x15b0011u,0x15b0012u,0x15b0000u,0x15b0014u,0x15b0015u,0x15b0013u,0xffffffffu,0x15b000du,0x15b000eu,0x15b000fu,0x15b0016u,0x15b0001u,0x15b0005u,0x15b0009u,0x15b0017u,0x15b0002u,0x15b0006u,0x15b000au,0x15b0018u,0x15b0003u,0x15b0007u,0x15b000bu,0x15b0019u,0x15b0004u,0x15b0008u,0x15b000cu}, // model 28
        {0x15c0011u,0x15c0012u,0x15c0000u,0xffffffffu,0x15c0015u,0x15c0013u,0xffffffffu,0x15c000du,0x15c000eu,0x15c000fu,0x15c0016u,0x15c0001u,0x15c0005u,0x15c0009u,0x15c0017u,0x15c0002u,0x15c0006u,0x15c000au,0x15c0018u,0x15c0003u,0x15c0007u,0x15c000bu,0x15c0019u,0x15c0004u,0x15c0008u,0x15c000cu}, // model 29
    };
    for(int model=0;model<30;++model){
        std::uint32_t actual[0x3e]{};unsigned pos=0;
        for(unsigned group=0;group<3;++group)
            for(unsigned i=0;i<NativeModelFieldCounts[group];++i)
                actual[NativeModelFields[group][i]]=retail[model][pos++];
        assert(pos==26&&NativeModelLayoutMatches(model,actual,0x3e));
    }
    for(int model=0;model<30;++model){
        const auto& profile=NativeModelProfiles[model];
        std::uint32_t layout[0x3e];for(auto& id:layout)id=0xffffffffu;
        for(unsigned group=1;group<=3;++group){
            NativeVehicleStockReplay r{};r.model=model;r.opened=group;r.group=true;
            unsigned field=0;
            for(unsigned part=0;part<32;++part){
                const bool owned=(profile.parts[group-1]&(std::uint32_t{1}<<part))!=0;
                assert(r.OwnsObject(profile.prefix|part)==owned);
                assert(!r.OwnsObject((profile.prefix^0x80000000u)|part));
                if(owned)layout[NativeModelFields[group-1][field++]]=profile.prefix|part;
                ++cases;
            }
            assert(!r.OwnsObject(profile.prefix|0xffffu));
            r.group=false;assert(!r.OwnsObject(profile.prefix));
        }
        assert(NativeModelLayoutMatches(model,layout,0x3e));
        assert(!NativeModelLayoutMatches(model,layout,0x3d));
        const auto original=layout[0xa];layout[0xa]^=0x10000u;
        assert(!NativeModelLayoutMatches(model,layout,0x3e));layout[0xa]=original;
        layout[0xa]=0xffffffffu;assert(!NativeModelLayoutMatches(model,layout,0x3e));
        ++cases;
    }
    assert(!NativeModelProfileFor(-1)&&!NativeModelProfileFor(30));
    for(unsigned count:{0u,1u,3u,256u,257u})for(unsigned index:{0u,1u,2u,255u,256u})
    for(unsigned offset:{0u,1u,59u}){
        const auto address=0x1000u+0x3cu*index+offset;
        assert(NativeQueueEntryInPool(count,256,0x1000,address)==
            (count<=256&&index<count&&offset==0));++cases;
    }
    assert(!NativeQueueEntryInPool(1,256,0x1000,0xfff));
    assert(!NativeQueueEntryInPool(1,257,0x1000,0x1000));
    assert(!NativeQueueEntryInPool(1,256,0,0));
    // Between all three real queue groups, independent native shadow/
    // passenger draws do not enter or invalidate the body transaction.
    {NativeVehicleStockReplay a{};a.key={1,2,3,4,5,6};ScopedNativeVehicleStockReplay owner(a);
     for(unsigned group=0;group<3;++group){
        {ScopedNativeVehiclePhysical unrelated(false);assert(!a.StockOnly()&&!a.failed&&!a.physicalDepth);}
        a.Open(true);
        {ScopedNativeVehiclePhysical ordinary(true);assert(a.StockOnly());++a.omitted[0];++a.omitted[1];}
        {ScopedNativeVehiclePhysical sortedAlpha(true);assert(a.StockOnly());++a.omitted[0];++a.omitted[1];}
        a.Close(true);
     }
     assert(a.Ready()&&a.physicalEntries==6);++cases;}
    // Native auxiliary-only entries are accepted only after the exact
    // same source completes on both eyes. A full vehicle still needs body omissions.
    for(unsigned fault=0;fault<5;++fault){
        NativeVehicleStockReplay a{};a.key={1,2,3,4,5,6};
        ScopedNativeVehicleStockReplay owner(a);
        for(unsigned group=0;group<3;++group){
            a.Open(true);
            if(fault!=4){ScopedNativeVehiclePhysical body(true);++a.omitted[0];++a.omitted[1];}
            {ScopedNativeVehiclePhysical aux(true);
             NativeAuxiliaryDrawIdentity id{1,2,&a,3,0,true,false};
             a.RecordAuxiliary(0,id);
             if(fault==1)++id.queueEpoch;
             if(fault!=2)a.RecordAuxiliary(fault==3?0:1,id);}
            a.Close(true);
        }
        assert(a.Ready()==(fault==0));++cases;
    }
    // A shared producer is distinct from both-eye replay. It cannot
    // bridge unmatched per-eye work or substitute for vehicle body omission.
    for(unsigned fault=0;fault<5;++fault){
        NativeVehicleStockReplay a{};a.key={1,2,3,4,5,6};
        ScopedNativeVehicleStockReplay owner(a);
        for(unsigned group=0;group<3;++group){
            a.Open(true);
            if(fault!=4){ScopedNativeVehiclePhysical body(true);++a.omitted[0];++a.omitted[1];}
            {ScopedNativeVehiclePhysical aux(true);
             NativeAuxiliaryDrawIdentity id{1,2,&a,3,0,true,false};
             id.shape={NativeAuxiliaryRasterKind::Primitive,{4,0,1}};
             if(fault==1)a.RecordAuxiliary(0,id);
             if(fault==2)a.ReserveRasterTicket();
             if(fault!=3)a.RecordSharedAuxiliary();
             if(fault==1)a.RecordAuxiliary(1,id);
            }
            a.Close(true);
        }
        assert(a.Ready()==(!fault));++cases;
    }
    // Ordered runs, unequal shapes, wrong domains and capacity overflow.
    for(unsigned fault=0;fault<10;++fault){
        NativeVehicleStockReplay a{};a.key={1,2,3,4,5,6};
        ScopedNativeVehicleStockReplay owner(a);
        for(unsigned group=0;group<3;++group){
            a.Open(true);
            {ScopedNativeVehiclePhysical body(true);++a.omitted[0];++a.omitted[1];}
            {ScopedNativeVehiclePhysical aux(true);
             const unsigned lead=fault==9?1:0;
             NativeAuxiliaryDrawIdentity x{1,2,&a,3,0,true,false};
             x.shape={NativeAuxiliaryRasterKind::Indexed,{4,0,0,100,0,20}};
             auto y=x;y.shape.args[4]=60;
             a.RecordAuxiliary(lead,x);a.RecordAuxiliary(lead,y);
             if(fault==1){a.RecordAuxiliary(1-lead,y);a.RecordAuxiliary(1-lead,x);}
             else{
                auto match=x;
                if(fault==2)++match.shape.args[5];
                if(fault==3)match.domain=NativeAuxiliaryRasterDomain::Offscreen;
                if(fault==4)++match.attachmentRole;
                if(fault==5)++match.queueEpoch;
                a.RecordAuxiliary(1-lead,match);
                if(fault!=6)a.RecordAuxiliary(1-lead,y);
             }
             if(fault==7)for(unsigned n=0;n<=a.AuxiliaryCapacity;++n)a.RecordAuxiliary(lead,x);
             if(fault==8){a.RecordAuxiliary(lead,{});a.RecordAuxiliary(lead,{});}
             if(!fault||fault==9){
                a.RecordAuxiliary(lead,x);
                for(unsigned n=0;n<130;++n){a.RecordAuxiliary(lead,x);a.RecordAuxiliary(1-lead,x);}
                a.RecordAuxiliary(1-lead,x);
             }}
            a.Close(true);
        }
        assert(a.Ready()==(!fault||fault==9));++cases;
    }
    {NativeAuxiliaryRasterShape x{NativeAuxiliaryRasterKind::Primitive,{4,0,3}};
     ScopedNativeAuxiliaryRasterShape outer(x);
     {ScopedNativeAuxiliaryRasterShape inner({NativeAuxiliaryRasterKind::Indexed,{4,0,0,10,0,3}});
      assert(!ActiveNativeAuxiliaryRasterShape.Same(x));}
     assert(ActiveNativeAuxiliaryRasterShape.Same(x));++cases;}
    assert(!ActiveNativeAuxiliaryRasterShape.Known());
    NativeVehicleStockReplay r{};r.key={1,2,3,4,5,6};
    {ScopedNativeVehicleStockReplay owner(r);r.Open(true);
     {ScopedNativeVehiclePhysical p(false);assert(!r.StockOnly());}
     r.Close(true);}
    assert(r.failed&&!r.Ready());++cases;
    {NativeVehicleStockReplay a{},b{};ScopedNativeVehicleStockReplay first(a);
     {ScopedNativeVehicleStockReplay nested(b);assert(a.failed&&b.failed);}
     assert(ActiveNativeVehicleStockReplay==&a);}++cases;
    // Actual queue wrapper: the original functions always execute once.
    // A different receipt appearing during the physical queue is never
    // adopted; failed mode/entry/close immediately notifies the old owner.
    for(unsigned closing=0;closing<2;++closing)for(unsigned fault=0;fault<6;++fault){
        NativeVehicleStockReplay a{},b{};unsigned stock=0,notifications=0,checks=0;
        a.orderedStage=true;a.stageContext=&notifications;
        a.stageBoundary=[](void* ctx,NativeVehicleStockReplay& r,bool) noexcept {
            if(r.failed)++*static_cast<unsigned*>(ctx);
            return !r.failed;
        };
        ScopedNativeVehicleStockReplay scope(a);
        if(closing)a.Open(true);
        if(fault==4)ActiveNativeVehicleStockReplay=nullptr;
        if(fault==5)a.failed=true;
        auto empty=[&](){++checks;return fault!=2;};
        auto physical=[&](){++stock;if(fault==3)ActiveNativeVehicleStockReplay=&b;};
        if(closing)ExecuteNativeQueueEnd(empty,physical);
        else ExecuteNativeQueueBegin(empty,physical,[&](){++checks;return fault!=1;});
        assert(stock==1&&!b.failed&&!b.opened&&!b.closed);
        assert(a.failed==(fault==2||fault==3||fault==5||(!closing&&fault==1)));
        assert(bool(notifications)==(fault==2||fault==5||(!closing&&fault==1)));
        if(fault==4)assert(!checks&&!a.failed);
        ActiveNativeVehicleStockReplay=&a;++cases;
    }
    for(unsigned fault=0;fault<3;++fault){
        NativeVehicleStockReplay a{};unsigned notified=0;
        a.orderedStage=true;a.stageContext=&notified;
        a.stageBoundary=[](void* p,NativeVehicleStockReplay& r,bool) noexcept{
            if(r.failed)++*static_cast<unsigned*>(p);
            return !r.failed;
        };
        ScopedNativeVehicleStockReplay owner(a);a.Open(true);
        {ScopedNativeVehiclePhysical physical(fault!=1);
         if(fault!=2){++a.omitted[0];++a.omitted[1];}}
        assert(a.failed==bool(fault)&&bool(notified)==bool(fault));++cases;
    }
    std::cout<<"EXT16_A4_NATIVE_STOCK_REPLAY_PASS "<<cases<<"\n";
}
