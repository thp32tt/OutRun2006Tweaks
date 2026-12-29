// No assets, D3D runtime, or raw user logs. Tests the real saved-state finish and COM capture code.
#include "../src/vr/game/external_car_texture_alias.hpp"
#if !defined(AC_BASELINE_3774535)
#include "../src/vr/game/ac_mono_geometry_return.hpp"
#define HAS_RETURN 1
#endif
#include <iostream>
using namespace OutRunVR::DinoSidecar;
// Bit positions encode fields, never addresses or filenames:
// 1 VB, 2 IB, 4 offset, 8 stride, 16 frequency 0, 32 frequency 1.
struct MonoGeometryReturn {
    const char* stage="NOT_OFFERED";
    unsigned delta=0,foreign=0;
    bool corrected=false,dormantStride=false;
    unsigned stockNull=2,returnedNull=2,stockStride=0,observedStride=0,returnedStride=0,lastStride=0;
};

struct Obj{int refs=0;void Release(){if(--refs<0)std::abort();}};
using G=ExternalGeometryIdentity<Obj,Obj>;
using R=ExternalTextureRestoreResult;
int main(){
 int failed=0, count=0;
 for(unsigned mask=0;mask<64;++mask)for(int k=0;k<17;++k){
   Obj v,i,extV,extI,unknown;
   const G stock{k==14?nullptr:&v,k==14?nullptr:&i,8,16,2,3},last{&extV,&extI,0,32,1,1};
   G physical=stock;
   bool live=true;bool afterCapture=false, released=false;int writes=0;
   auto current=[&]{return live;};
   auto s=[&](Obj** b,unsigned* o,unsigned* z){*b=physical.vertex;if(*b)++(*b)->refs;
      *o=physical.offset;*z=physical.stride;return !(k==7&&afterCapture);};
   auto ix=[&](Obj** b){*b=physical.index;if(*b)++(*b)->refs;return true;};
   auto f=[&](unsigned stream,unsigned* n){*n=stream?physical.freq1:physical.freq0;return true;};
   auto write=[&](const G& g){++writes;
       if(k==4) return false;
       if(k!=5) physical=g; // silent setter
       if(k==6) live=false; // retirement
       return true;};
   ExternalGeometryRestoreWitness<Obj,Obj> w;
   if(!w.CaptureRetained(current,s,ix,f))return 3;
   afterCapture=true;
   if(mask&1)physical.vertex=last.vertex;
   if(mask&2)physical.index=last.index;
   if(mask&4)physical.offset=last.offset;
   if(mask&8)physical.stride=last.stride;
   if(mask&16)physical.freq0=last.freq0;
   if(mask&32)physical.freq1=last.freq1;
   if(k==1)physical.vertex=&unknown;
   if(k==2)physical.offset=20;
   if(k==3)physical.freq1=7;
   if(k==15)physical.index=&unknown;
   if(k==16)physical.stride=23;
   bool enabled=k!=12; // ineligible call retains original behavior
   bool repaired=false;
   const auto geometry=[&]{
#ifdef HAS_RETURN
       if(enabled){
         MonoGeometryReturn report;
         auto verdict=ReturnMonoGeometry(stock,last,current,s,ix,f,write,report);
         if(report.corrected)repaired=true;
         if(verdict!=R::Exact) (void)w.Recover(current,s,ix,f,write); // existing cleanup, never approval
         return verdict;
       }
#else
       (void)enabled;
#endif
       return w.Recover(current,s,ix,f,write);
   };
   bool result=FinishExternalStockStateRetained(current,geometry,
      [&]{return k==8?R::Repaired:R::Exact;},[&]{return k==9?R::Dirty:R::Exact;},
      [&]{return k!=10&&VerifyExternalGeometry(stock,current,s,ix,f);},
      [&]{w.ReleaseCapture();released=true;if(k==11)physical.vertex=&unknown;if(k==13)live=false;});
   bool expect=(k==0||k==14||((k==4||k==5||k==6||k==12)&&mask==0));
   if((result!=expect)||!released||v.refs||i.refs||extV.refs||extI.refs||unknown.refs||
      (expect&&mask&&(!repaired||writes!=1))){++failed;if(failed<5)std::cerr<<"mask="<<mask<<" case="<<k<<" result="<<result<<" expected="<<expect<<'\n';}
   ++count;
 }
 std::cout<<count<<" cases, "<<failed<<" failed\n";return failed!=0;
}
