"""Use the existing R7 extraction and production functions, adding a native
two-queue car and the manager's three non-overlay camera routes.
Device, meshes, game and host are fakes. Not an optical acceptance test.
"""
from pathlib import Path
import sys
root=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]
script=root/'tests/r7_external_vehicle_stage_transport_test.py'
support=script.read_text()
include='#include "src/vr/game/external_car_native_stock_replay.hpp"'
assert support.count(include)==1
support=support.replace(include,include+'\n#include "src/vr/game/ac_view_policy.hpp"')
entry='int main(){unsigned cases=0;\n'
assert support.count(entry)==1
extra=r'''
    {unsigned acCases=0;
     for(int model=0;model<30;++model)
     for(int path=0;path<4;++path)for(int fault=0;fault<5;++fault){
        Fixture f;
        const bool alternate=path==3;
        f.input.acCamera=alternate?1:path;
        f.input.carId=static_cast<unsigned char>(model);f.input.slot=FerrariModelSlot::GenericId;
        f.input.includeDashboard=false;f.input.dashboardGeneration=0;
        dashAdmission=false; // the management route must not require an OVC dashboard
        acHead={};for(int i=0;i<4;++i)acHead.m[i][i]=1;
        FrameStereoMetadata.eyeOffset[0][0]=0.f;
        FrameStereoMetadata.eyeOffset[1][0]=-.06f;
        NativeVehicleStockReplay r{};
        assert(BeginNativeVehicleReplacement(&f.d,f.input,r));
        r.model=model;r.orderedStage=true;r.stageContext=&f;
        const auto& profile=*NativeModelProfileFor(model);
        if(alternate)r.alternateBody=AcAlternateId(model);
        if(!alternate&&AcAuxId(model)!=0xffffffffu)r.auxObject=AcAuxId(model);
        r.stageBoundary=[](void* ctx,NativeVehicleStockReplay& receipt,bool before) noexcept {
            auto& v=*static_cast<Fixture*>(ctx);
            return StageNativeVehicleQueueBoundary(&v.d,v.input,receipt,before);
        };
        {
            ScopedNativeVehicleStockReplay owner(r);
            const unsigned n=alternate?2:3;
            for(unsigned group=0;group<n;++group){
                r.OpenAtBoundary(true);
                if(!alternate||group==1){
                    unsigned id=profile.prefix|static_cast<unsigned>(__builtin_ctz(profile.parts[group]));
                    if(alternate)id=r.alternateBody;
                    if(!group&&r.auxObject)id=r.auxObject;
                    if(fault==1&&group==1)id^=0x80000000u;
                    ScopedNativeVehiclePhysical physical(r.OwnsObject(id));
                    for(unsigned eye=0;eye<2;++eye){
                        auto ticket=R7CaptureNativeStockOmission();
                        ++f.stock[eye].draws;++f.stockZ[eye].draws;
                        if(ticket.owner)R7CompleteNativeStockOmission(ticket,eye,S_OK);
                    }
                }
                if(group+1==n){
                    if(fault==2)f.input.acCamera=f.input.acCamera==2?1:2;
                    if(fault==3)++bodyGeneration;
                    if(fault==4)FrameStereoMetadata.eyeFov[0].angleLeft-=.1f;
                }
                r.CloseAtBoundary(true);
            }
        }
        auto result=FinishNativeVehicleReplacement(&f.d,f.input,r);
        if(!fault){
            assert(result==IsolatedStageResult::Complete&&r.opaqueStaged&&r.glassStaged);
            assert(rawCalls==6&&r.omitted[0]==(alternate?1u:3u)&&r.omitted[0]==r.omitted[1]);
            assert(f.Transfer().handled&&copyCalls==2);
        }else{
            assert(result!=IsolatedStageResult::Complete);
            assert(!f.Transfer().handled&&!copyCalls);
        }
        ++acCases;
     }
     assert(acCases==600);
     std::cout<<"AC_STEREO_ORDERED_QUEUE_PASS "<<acCases<<" cases; original owner, mocked game/transport\n";
    }
'''
support=support.replace(entry,entry+extra)
exec(compile(support,str(script),'exec'),{'__file__':str(script),'__name__':'__main__'})
