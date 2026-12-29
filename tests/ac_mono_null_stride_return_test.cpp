// Replay the observed delta=8 on D3D9-like unbound streams, using the real
// return helper and retained whole-device joint-readback transaction.
// No assets, HWND, or private logs.
#include "../src/vr/game/ac_mono_geometry_return.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
using namespace OutRunVR::DinoSidecar;
struct Report {
 const char* stage="NOT_OFFERED";unsigned delta=0,foreign=0;
 bool corrected=false,dormantStride=false;
 unsigned stockNull=2,returnedNull=2,stockStride=0,observedStride=0,returnedStride=0,lastStride=0;
};
struct Ref {int refs=0;void Release(){if(--refs<0)std::abort();}};
using G=ExternalGeometryIdentity<Ref,Ref>;
using R=ExternalTextureRestoreResult;
enum Case {Dormant,Exact,Bound,ForeignPostStride,Offset,Index,Freq0,Freq1,NewVertex,
 Retirement,ReadFailed,SetterFailed,OtherBank,PostReleaseDrift,PostReleaseOwner,
 ForeignPreStride,Ineligible,OtherDelta,NoWitness,JointFail,OtherBankDirty,Count};
int main(){
 unsigned failures=0,cases=0;
 for(unsigned savedStride:{0u,16u,24u,64u})for(unsigned savedOffset:{0u,4u,16u})
 for(bool nullIndex:{false,true})for(int c=0;c<Count;++c){
  Ref native,index,lastVertex,lastIndex,unknown;
  const G stock{c==Bound?&native:nullptr,nullIndex?nullptr:&index,savedOffset,savedStride,1u,1u};
  const G last{&lastVertex,&lastIndex,0u,32u,1u,1u};
  G physical=stock,verified=stock;
  bool active=true,afterWrite=false,released=false,first=true;
  unsigned writes=0;
  auto owner=[&]{return active;};
  auto stream=[&](Ref** b,unsigned* o,unsigned* s){*b=physical.vertex;if(*b)++(*b)->refs;
      *o=physical.offset;*s=physical.stride;return !(afterWrite&&c==ReadFailed);};
  auto idx=[&](Ref** p){*p=physical.index;if(*p)++(*p)->refs;return true;};
  auto freq=[&](unsigned n,unsigned* p){*p=n?physical.freq1:physical.freq0;return true;};
  auto write=[&](const G& g){
     ++writes;afterWrite=true;
     if(c==SetterFailed)return false;
     const auto priorStride=physical.stride;
     physical=g;
     // Native conformance: unbinding a stream does not update its offset or stride.
     // Only the stride differs in the supplied-log replay; offset is already equal.
     if(c!=Exact)physical.stride=priorStride;
     if(c==ForeignPostStride)physical.stride=48;
     if(c==Offset)physical.offset+=4;
     if(c==Index)physical.index=&unknown;
     if(c==Freq0)physical.freq0=3;
     if(c==Freq1)physical.freq1=3;
     if(c==NewVertex)physical.vertex=&unknown;
     if(c==Retirement)active=false;
     return true;
  };
  ExternalGeometryRestoreWitness<Ref,Ref> w;
  if(!w.CaptureRetained(owner,stream,idx,freq))return 3;
  physical.stride=last.stride; // D3DSBT_ALL restored every field except stride
  if(c==ForeignPreStride)physical.stride=41;
  if(c==OtherDelta)physical.index=last.index; // initial delta 8|2; never permit dormant relaxation
  Report report;
  auto geometry=[&](){
    if(!first||c==Ineligible){return w.Recover(owner,stream,idx,freq,write);}
    first=false;
#if defined(AC_NULL_STRIDE_BASELINE)
    auto r=ReturnMonoGeometry(stock,last,owner,stream,idx,freq,write,report);
#else
    auto r=ReturnMonoGeometry(stock,last,owner,stream,idx,freq,write,report,c==NoWitness?nullptr:&verified);
#endif
    if(r!=R::Exact)(void)w.Recover(owner,stream,idx,freq,write);
    return r;
  };
  const bool actual=FinishExternalStockStateRetained(owner,geometry,
    [&]{return c==OtherBank?R::Repaired:R::Exact;},[&]{return c==OtherBankDirty?R::Dirty:R::Exact;},
    [&]{return c!=JointFail&&VerifyExternalGeometry(verified,owner,stream,idx,freq);},
    [&]{w.ReleaseCapture();released=true;
      if(c==PostReleaseDrift)physical.stride=stock.stride;
      if(c==PostReleaseOwner)active=false;});
  const bool expected=c==Dormant||c==Exact;
  const bool diag=c!=Dormant|| (report.delta==8&&report.foreign==0&&report.corrected&&report.dormantStride&&
       report.stockNull==1&&report.returnedNull==1&&report.stockStride==savedStride&&report.returnedStride==last.stride&&
       std::strcmp(report.stage,"NULL_STRIDE_VERIFIED")==0&&verified.stride==last.stride);
  const bool clean=(!native.refs&&!index.refs&&!lastVertex.refs&&!lastIndex.refs&&!unknown.refs&&released);
  if(actual!=expected||!diag||!clean||(expected&&writes!=1u)||
      (actual&&(verified.vertex!=stock.vertex||verified.index!=stock.index||verified.offset!=stock.offset||
       verified.freq0!=stock.freq0||verified.freq1!=stock.freq1))){
    ++failures;if(failures<5)std::fprintf(stderr,"case=%d stockStride=%u offset=%u actual=%d expected=%d report=%s\n",
        c,savedStride,savedOffset,actual,expected,report.stage);
  }
  ++cases;
 }
 std::printf("%u null-stride real return/commit cases, %u failed\n",cases,failures);return !!failures;
}
