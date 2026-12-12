#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#if !__has_include("../src/vr/game/external_car_ac_material.hpp")
int main(){std::fputs("missing AC material shader/parameters (stock path only)\n",stderr);return 1;}
#else
#include "../src/vr/game/external_car_ac_material.hpp"
using namespace OutRunVR::DinoSidecar::AcMaterial;
int main(){
    Params p; float e[3]={-4.f,2.f,900.f}, o[24];
    assert(PixelConstants(p,e,0,false,false,o));
    assert(o[0]==.5f && o[1]==.5f && o[2]==0.f && o[3]==1.f);
    assert(o[4]==-4.f && o[5]==2.f && o[6]==900.f && o[7]<0.f);
    assert(o[12]==0.f && o[13]==0.f && o[14]==0.f && o[19]==0.f);
    assert(SetScalar(p,"ksambient",.25f)&&SetScalar(p,"ksdiffuse",.6f));
    assert(SetScalar(p,"ksspecular",.8f)&&SetScalar(p,"ksspecularexp",210.f));
    assert(SetScalar(p,"fresnelc",.3f)&&SetScalar(p,"fresnelmaxlevel",0.f));
    assert(SetScalar(p,"fresnelexp",2.8f)&&SetScalar(p,"detailuvmultiplier",20.f));
    assert(SetScalar(p,"isadditive",0.f)&&SetScalar(p,"ksalpharef",.075f));
    assert(PixelConstants(p,e,Normal|Maps|Detail,true,false,o));
    assert(o[0]==.25f && o[1]==.6f && o[2]==.8f && o[3]==210.f);
    assert(o[7]==.075f && o[8]==.3f && o[9]==.3f && o[10]==2.8f && o[11]==0.f);
    assert(o[12]==1.f && o[13]==1.f && o[14]==0.f && o[19]==1.f);
    assert(SetScalar(p,"usedetail",1.f)&&SetScalar(p,"isadditive",1.f));
    assert(SetEmission(p,.1f,.2f,.3f));
    float light[3]={0.f,8.f,0.f};
    assert(PixelConstants(p,e,Detail,false,true,o,light));
    assert(o[7]==.075f && o[11]==1.f && o[12]==0.f && o[13]==0.f && o[14]==1.f && o[15]==20.f);
    assert(o[16]==0.f && o[17]==1.f && o[18]==0.f && o[19]==0.f && o[20]==.1f && o[21]==.2f && o[22]==.3f);
    assert(SetScalar(p,"ksalpharef",0.f) && PixelConstants(p,e,0,false,true,o) && o[7]==.5f);
    assert(PixelConstants(p,e,0,true,false,o) && o[7]<0.f);
    assert(!SetScalar(p,"txmaps",1.f));
    assert(!SetScalar(p,"ksambient",std::numeric_limits<float>::infinity()) && p.ambient==.25f);
    assert(!SetEmission(p,1.f,0.f,std::numeric_limits<float>::quiet_NaN()));
    assert(!PixelConstants(p,nullptr,0,false,false,o));
    light[1]=0.f; assert(!PixelConstants(p,e,0,false,false,o,light));
    e[2]=std::numeric_limits<float>::quiet_NaN();assert(!PixelConstants(p,e,0,false,false,o));
    puts("AC material constants: per-eye, channel/alpha masks, detail opt-in, irradiance bounds PASS");
}
#endif
