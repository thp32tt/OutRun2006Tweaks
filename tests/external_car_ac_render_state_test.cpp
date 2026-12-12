#include "../src/vr/game/external_car_texture_alias.hpp"
#include "../src/vr/game/external_car_pbr_constants.hpp"
#include <cassert>
#include <algorithm>
#include <iostream>
using namespace OutRunVR::DinoSidecar;
struct TextureSpy { unsigned refs=0; void Release(){assert(refs);--refs;} };
struct D3DSpy {
    float v[60]{}, p[24]{};
    long GetVertexShaderConstantF(unsigned,float* out,unsigned n){std::copy_n(v,n*4,out);return 0;}
    long GetPixelShaderConstantF(unsigned,float* out,unsigned n){std::copy_n(p,n*4,out);return 0;}
    long SetVertexShaderConstantF(unsigned,const float* in,unsigned n){std::copy_n(in,n*4,v);return 0;}
    long SetPixelShaderConstantF(unsigned,const float* in,unsigned n){std::copy_n(in,n*4,p);return 0;}
};
int main(){
    for(bool left:{true,false}){
        TextureSpy textures[5]; TextureSpy* bound[]{&textures[0],&textures[1],&textures[2],&textures[3]};
        auto current=[](){return true;};
        auto read=[&](unsigned i,TextureSpy** p){*p=bound[i];if(*p)++(*p)->refs;return true;};
        auto write=[&](unsigned i,TextureSpy* p){bound[i]=p;return true;};
        ExternalTextureRestoreWitness<TextureSpy> saved; saved.activeSlots=4;
        assert(saved.CaptureRetained(current,read));
        ExternalTextureBindCache<TextureSpy> cache; cache.activeSlots=4;
        for (unsigned i=0;i<4;++i)assert(cache.Bind(i,&textures[4],true,current,write));
        auto match=[&](unsigned i,TextureSpy* p){return bound[i]==p;};
        assert(cache.Verify(15,current,match));
        for (unsigned i=0;i<3;++i)bound[i]=&textures[i];
        assert(!cache.Verify(15,current,match));
        assert(saved.Finish(current,read,write)==ExternalTextureRestoreResult::Repaired);
        assert(bound[3]==&textures[3]&&textures[3].refs==0);
        D3DSpy device; device.p[23]=left?1.f:2.f;
        ExternalPbrConstantState state; state.pixelRegisters=6;
        assert(state.Capture(current,&device));
        device.p[23]=0; assert(!state.Verify(current,&device));
        assert(!state.Finish(current,&device));
        assert(device.p[23]==(left?1.f:2.f));
    }
    std::cout<<"AC extra physical texture and PS register verified both phase directions\n";
}
