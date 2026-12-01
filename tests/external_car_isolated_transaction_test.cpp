#include "../src/vr/game/external_car_isolated_transaction.hpp"
#include <cassert>
#include <iostream>
using namespace OutRunVR::DinoSidecar;
int main(){
    unsigned cases=0;
    IsolatedVehicleKey key{1,0,9,4,7,123};
    assert(key.Same(key));auto wrong=key;wrong.pose++;assert(!key.Same(wrong));
    // Both eyes must run, and an incomplete/dirty first eye vetoes the second.
    for(unsigned fail=0;fail<3;++fail)for(unsigned dirty=0;dirty<2;++dirty)
    for(unsigned retire=0;retire<3;++retire){
        bool current=true;unsigned calls=0;
        const auto r=StageWholeIsolatedVehicle([&](){return current;},[&](unsigned eye){
            assert(eye==calls++);if(retire==eye+1)current=false;
            return fail==eye+1?(dirty?IsolatedStageResult::DirtyRestore:IsolatedStageResult::Unavailable):IsolatedStageResult::Complete;
        });
        const bool complete=fail==0&&retire==0;
        assert((r==IsolatedStageResult::Complete)==complete);
        assert(calls==((fail==1||retire==1)?1u:2u));++cases;
    }
    // Actual transfer algorithm: the unpublished pair is always all-stock
    // or all-candidate before fence; no mixed pair ever gets a fence.
    for(unsigned admit=0;admit<2;++admit)
    for(unsigned fail=0;fail<5;++fail)
    for(unsigned retire=0;retire<6;++retire)
    for(unsigned revoke=0;revoke<4;++revoke)
    for(unsigned fenceFail=0;fenceFail<2;++fenceFail){
        bool owner=true,candidate=bool(admit);unsigned calls=0,fences=0;
        unsigned pixels[2]{0,0};
        const auto r=TransferIsolatedPair([&](){return owner;},[&](){return candidate;},
            [&](bool external,unsigned eye){
                assert(owner);++calls;
                if(calls==retire)owner=false;
                if(calls==revoke)candidate=false;
                if(calls==fail)return false;
                pixels[eye]=external?2u:1u;return true;
            },[&](){
                assert(owner&&pixels[0]&&pixels[0]==pixels[1]);++fences;
                return !fenceFail;
            });
        if(r==IsolatedPairTransfer::Candidate||r==IsolatedPairTransfer::Stock){
            assert(fences==1&&pixels[0]==pixels[1]);
            assert(pixels[0]==(r==IsolatedPairTransfer::Candidate?2u:1u));
        }else if(r==IsolatedPairTransfer::FenceFailed||r==IsolatedPairTransfer::CandidateRevokedAfterFence)assert(fences==1);
        else assert(fences==0);
        ++cases;
    }
    // Even a successful EVENT cannot certify a receipt invalidated during Issue.
    for(unsigned mode=0;mode<3;++mode) {
        bool owner=true,candidate=true;unsigned copies=0,fences=0;
        const auto r=TransferIsolatedPair([&](){return owner;},[&](){return candidate;},
            [&](bool external,unsigned){assert(external);++copies;return true;},
            [&](){++fences;if(mode==1)candidate=false;if(mode==2)owner=false;return true;});
        assert(copies==2&&fences==1);
        assert(r==(mode==0?IsolatedPairTransfer::Candidate:mode==1?IsolatedPairTransfer::CandidateRevokedAfterFence:IsolatedPairTransfer::Retired));
        ++cases;
    }
    // A true-returning candidate validator can retire the transport owner.
    // No physical copy or fence may run after any such callback.
    for(unsigned revoke=1;revoke<=7;++revoke){
        bool owner=true;unsigned checks=0,copies=0,fences=0;
        const auto result=TransferIsolatedPair([&](){return owner;},[&](){
            if(++checks==revoke)owner=false;
            return true;
        },[&](bool external,unsigned){assert(owner&&external);++copies;return true;},
        [&](){assert(owner);++fences;return true;});
        assert(result==IsolatedPairTransfer::Retired&&checks==revoke);
        assert(copies==(revoke<=2?0u:revoke<=4?1u:2u));
        assert(fences==unsigned(revoke==7));++cases;
    }
    std::cout<<"ISOLATED_WHOLE_VEHICLE_PAIR_PASS "<<cases<<"\n";
}
