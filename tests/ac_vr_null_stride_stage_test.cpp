// Actual helpers: ordered stereo phases + retained stock state + private
// pair publication. All D3D resources here are harmless reference mocks.
#include "../src/vr/game/ac_mono_geometry_return.hpp"
#include "../src/vr/game/external_car_isolated_transaction.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>
using namespace OutRunVR::DinoSidecar;
struct Report {
 const char* stage="NOT_OFFERED";unsigned delta=0,foreign=0;
 bool corrected=false,dormantStride=false;
 unsigned stockNull=2,returnedNull=2,stockStride=0,observedStride=0,returnedStride=0,lastStride=0;
};
struct Ref{int refs=0;void Release(){if(--refs<0)std::abort();}};
using G=ExternalGeometryIdentity<Ref,Ref>;
using R=ExternalTextureRestoreResult;
enum Case {Normal,BoundDrift,OtherKnown,UnknownStride,UnknownVB,UnknownIB,Offset,Divider,
 ReadError,WriteError,OtherBank,ReleaseDrift,OwnerLost,PartialOpaque,MissingRequiredGlass,OuterDirty,
 RightFrameRetired,OtherRoute,Count};
int main(){
 unsigned failures=0,cases=0;
 for(unsigned originalStride:{0u,16u,24u,64u})for(unsigned target=0;target<4;target++)for(int type=0;type<Count;++type){
  bool owned=true,published=false;
  int completions=0,drawPhases=0;
  std::vector<unsigned> copies;
  auto owner=[&]{return owned;};
  auto phase=[&](unsigned pass){
   return StageWholeIsolatedVehicle(owner,[&](unsigned eye){
     unsigned point=pass*2u+eye;++drawPhases;
     const auto fault=point==target?type:Normal;
     Ref native,index,lastVertex,lastIndex,unknown;
     const G stock{fault==BoundDrift?&native:nullptr,&index,0u,originalStride,1u,1u};
     const G last{&lastVertex,&lastIndex,0u,32u,1u,1u};
     G p=stock,verified=stock;
     bool wrote=false,first=true,release=false;
     unsigned writes=0;
     auto stream=[&](Ref** b,unsigned* o,unsigned* stride){*b=p.vertex;if(*b)++(*b)->refs;*o=p.offset;*stride=p.stride;return !(wrote&&fault==ReadError);};
     auto idx=[&](Ref** b){*b=p.index;if(*b)++(*b)->refs;return true;};
     auto freq=[&](unsigned n,unsigned* d){*d=n?p.freq1:p.freq0;return true;};
     auto write=[&](const G& g){
       ++writes;wrote=true;if(fault==WriteError)return false;
       auto previous=p.stride;p=g;if(fault==OtherKnown){ /* actual known index repair otherwise succeeds */ }
       else p.stride=previous;
       if(fault==UnknownStride)p.stride=48;
       if(fault==UnknownVB)p.vertex=&unknown;
       if(fault==UnknownIB)p.index=&unknown;
       if(fault==Offset)p.offset=4;
       if(fault==Divider)p.freq1=3;
       if(fault==OwnerLost)owned=false;
       return true;
     };
     ExternalGeometryRestoreWitness<Ref,Ref> w;
     if(!w.CaptureRetained(owner,stream,idx,freq))std::abort();
     // Actual D3D9 sequence: StateBlock returned NULL VB and prior index,
     // but dormant stride remained from the previous external DIP.
     p.stride=last.stride;
     if(fault==OtherKnown)p.index=last.index;
     const unsigned planned=fault==MissingRequiredGlass?0u:354u;
     const unsigned attempted=planned,submitted=fault==PartialOpaque?353u:planned;
     const bool offer=fault!=OtherRoute&&owned&&!stock.vertex&&planned&&planned==submitted;
     Report report;
     auto geometry=[&](){
       if(!offer||!first)return w.Recover(owner,stream,idx,freq,write);
       first=false;
#if defined(AC_VR_BASELINE)
       auto r=w.Recover(owner,stream,idx,freq,write);
#else
       auto r=ReturnMonoGeometry(stock,last,owner,stream,idx,freq,write,report,&verified,true);
       if(r!=R::Exact)(void)w.Recover(owner,stream,idx,freq,write);
#endif
       return r;
     };
     const bool clean=FinishExternalStockStateRetained(owner,geometry,
       [&]{return fault==OtherBank?R::Dirty:R::Exact;},[&]{return R::Exact;},
       [&]{return VerifyExternalGeometry(verified,owner,stream,idx,freq);},
       [&]{w.ReleaseCapture();release=true;if(fault==ReleaseDrift)p.stride=stock.stride;});
     if(native.refs||index.refs||lastVertex.refs||lastIndex.refs||unknown.refs||!release)std::abort();
     if(fault==RightFrameRetired)owned=false;
     if(!clean||fault==OuterDirty)return IsolatedStageResult::DirtyRestore;
     if(!planned||submitted!=attempted||!owner())return IsolatedStageResult::Unavailable;
     if(!report.corrected||!report.dormantStride||verified.stride!=last.stride||verified.vertex!=stock.vertex||
        verified.index!=stock.index||verified.offset!=stock.offset||verified.freq0!=stock.freq0||verified.freq1!=stock.freq1)std::abort();
     ++completions;return IsolatedStageResult::Complete;
   });
  };
  const auto opaque=phase(0);
  const auto glass=opaque==IsolatedStageResult::Complete?phase(1):IsolatedStageResult::Unavailable;
  const bool ready=opaque==IsolatedStageResult::Complete&&glass==IsolatedStageResult::Complete&&completions==4;
  auto transfer=TransferIsolatedPair(owner,[&]{return ready;},[&](bool candidate,unsigned eye){
      copies.push_back(2u*unsigned(candidate)+eye);return true;},[]{return true;});
  published=transfer==IsolatedPairTransfer::Candidate;
  bool expected=type==Normal;
  if(published!=expected||(expected&&(drawPhases!=4||copies!=std::vector<unsigned>{2,3}))||
     (!expected&&owned&&copies!=std::vector<unsigned>{0,1})||(!owned&&!copies.empty())){
    ++failures;if(failures<5)std::fprintf(stderr,"case=%d target=%u nativeStride=%u ready=%d complete=%d\n",type,target,originalStride,ready,completions);
  }
  ++cases;
 }
 std::printf("%u private ordered eye/phase/transport cases, %u failed\n",cases,failures);
 return failures!=0;
}
