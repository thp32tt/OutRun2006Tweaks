#pragma once
// Original D3D9 compatibility shader, not an AC binary shader or a CSP implementation.
// Material semantics: rhythmerc/open-ac b6a88e2d54171226da7cd97c870204e63375d572,
// docs/formats/assetto_corsa.md "Materials"; no proprietary car assets are included.
#include <algorithm>
#include <cmath>
#include <string_view>

namespace OutRunVR::DinoSidecar::AcMaterial {
enum MapBits : unsigned { Normal=1u, Maps=2u, Detail=4u };

struct Params {
    float ambient=.5f,diffuse=.5f,specular=0.f,exponent=1.f;
    float fresnelBase=0.f,fresnelCap=0.f,fresnelExponent=5.f;
    float detailTiling=1.f,alphaRef=0.f,emission[3]{};
    bool additive=true,useDetail=false;
};
struct Material {
    Params params;
    unsigned diffuse=~0u,normal=~0u,maps=~0u,detail=~0u;
    bool blended=false,alphaTested=false;
};
inline bool SetScalar(Params& p,std::string_view key,float v) noexcept {
    if(!std::isfinite(v))return false;
    // Bounds are for hostile/corrupt inputs, not a claim that AC imposes them.
    auto clamp=[&](float lo,float hi){return (std::clamp)(v,lo,hi);};
    if(key=="ksambient")p.ambient=clamp(0,16);
    else if(key=="ksdiffuse")p.diffuse=clamp(0,16);
    else if(key=="ksspecular")p.specular=clamp(0,16);
    else if(key=="ksspecularexp")p.exponent=clamp(1,4096);
    else if(key=="fresnelc")p.fresnelBase=clamp(0,1);
    else if(key=="fresnelmaxlevel")p.fresnelCap=clamp(0,1);
    else if(key=="fresnelexp")p.fresnelExponent=clamp(0,128);
    else if(key=="ksalpharef")p.alphaRef=clamp(0,1);
    else if(key=="usedetail")p.useDetail=v>.5f;
    else if(key=="isadditive")p.additive=v>.5f;
    else if(key=="detailuvmultiplier")p.detailTiling=v>0?clamp(0,4096):1.f;
    else return false;
    return true;
}
inline bool SetEmission(Params& p,float r,float g,float b) noexcept {
    if(!std::isfinite(r)||!std::isfinite(g)||!std::isfinite(b))return false;
    p.emission[0]=(std::clamp)(r,0.f,16.f);
    p.emission[1]=(std::clamp)(g,0.f,16.f);
    p.emission[2]=(std::clamp)(b,0.f,16.f);
    return true;
}
// c1.xyz matches the existing per-eye external shader contract. No scene state
// is borrowed: if no proven game-to-light direction is supplied, use a fixed sun.
inline bool PixelConstants(const Params& p,const float* eye,unsigned flags,
                           bool blended,bool alphaTested,float* out,
                           const float* worldToLight=nullptr) noexcept {
    if(!eye||!out||!std::isfinite(eye[0])||!std::isfinite(eye[1])||!std::isfinite(eye[2]))return false;
    const float fallback[3]{-.45f,.85f,-.28f};
    const auto l=worldToLight?worldToLight:fallback;
    const double len=std::sqrt(double(l[0])*l[0]+double(l[1])*l[1]+double(l[2])*l[2]);
    if(!std::isfinite(len)||len<1.e-8)return false;
    const float cutoff=(alphaTested||blended)&&p.alphaRef>0.f?p.alphaRef:(alphaTested?.5f:-1.f);
    const float regs[24]{
        p.ambient,p.diffuse,p.specular,p.exponent,
        eye[0],eye[1],eye[2],cutoff,
        p.fresnelBase,(std::max)(p.fresnelBase,p.fresnelCap),p.fresnelExponent,p.additive?1.f:0.f,
        (flags&Normal)?1.f:0.f,(flags&Maps)?1.f:0.f,(flags&Detail)&&p.useDetail?1.f:0.f,p.detailTiling,
        float(l[0]/len),float(l[1]/len),float(l[2]/len),blended?1.f:0.f,
        p.emission[0],p.emission[1],p.emission[2],0.f};
    std::copy(regs,regs+24,out);return true;
}

// Same input layout as the OVC PBR vertex shader, distinct PS/resource semantics.
// Display-space compatibility shading with an analytic sky/ground environment.
// Not game scene capture: no track buildings, moving cars, real mirrors, shadows,
// AC post-processing or car/CSP custom shaders are inferred.
inline constexpr const char* PixelHlsl() noexcept {
    return R"HLSL(
sampler2D baseTex   : register(s0);
sampler2D normalTex : register(s1);
sampler2D maskTex   : register(s2);
sampler2D detailTex : register(s3);
float4 lighting : register(c0);
float4 eyeCut   : register(c1);
float4 fresnel  : register(c2);
float4 maps     : register(c3);
float4 sunBlend : register(c4);
float4 emission : register(c5);
struct PixelIn {
    float3 pos : TEXCOORD0;
    float3 norm : TEXCOORD1;
    float2 uv : TEXCOORD2;
};
float3 safeUnit(float3 v,float3 fallback){
    float q=dot(v,v);
    return q>1.e-20 ? v*rsqrt(max(q,1.e-20)) : fallback;
}
float4 mainPS(PixelIn input) : COLOR0 {
    float2 uv=input.uv;
    float2 ux=ddx(uv),uy=ddy(uv);
    float3 px=ddx(input.pos),py=ddy(input.pos);
    float4 base=tex2D(baseTex,uv);
    // The same alpha plane may store a paint mask, cutout coverage, or
    // true window transparency; never apply a colour-space transform to it.
    if(eyeCut.w>=0 && base.a<=eyeCut.w) discard;
    float3 n=safeUnit(input.norm,safeUnit(cross(px,py),float3(0,1,0)));
    if(maps.x>.5) {
        float det=ux.x*uy.y-ux.y*uy.x;
        float energy=dot(ux,ux)*dot(uy,uy);
        if(energy>1.e-30 && det*det>1.e-8*energy) {
            float3 tx=(px*uy.y-py*ux.y)/det;
            float3 ty=(py*ux.x-px*uy.x)/det;
            tx-=n*dot(n,tx);
            float orientation=dot(cross(n,tx),ty);
            float basis=dot(tx,tx)*dot(ty,ty);
            if(basis>1.e-30 && orientation*orientation>1.e-8*basis){
                float3 t=safeUnit(tx,float3(0,0,0));
                float3 b=cross(n,t)*(orientation<0 ? -1.0:1.0);
                float3 m=tex2Dgrad(normalTex,uv,ux,uy).xyz*2.0-1.0;
                n=safeUnit(t*m.x+b*m.y+n*m.z,n);
            }
        }
    }
    float3 masks=float3(1,1,sunBlend.w>.5?1.0:base.a);
    if(maps.y>.5) masks=tex2Dgrad(maskTex,uv,ux,uy).rgb;
    float specWeight=masks.r;
    float gloss=max(1.0,lighting.w*masks.g);
    if(maps.z>.5){
        float4 d=tex2Dgrad(detailTex,uv*maps.w,ux*maps.w,uy*maps.w);
        float x=sunBlend.w>.5?0.0:base.a;
        base.rgb*=lerp(d.rgb,float3(1,1,1),x);
        float y=d.a, k=y-1.0;
        specWeight*=x*x*k*k-x*y*k+y;
    }
    float3 v=safeUnit(eyeCut.xyz-input.pos,float3(0,0,0));
    float3 l=sunBlend.xyz;
    float nl=saturate(dot(n,l));
    float3 h=safeUnit(l+v,float3(0,0,0));
    float spec=(nl>0 && dot(v,v)>.5)?pow(saturate(dot(n,h)),gloss):0.0;
    float3 color=base.rgb*(lighting.x*(.75+.25*n.y)+lighting.y*nl+emission.rgb);
    color+=lighting.z*specWeight*spec;
    if(fresnel.y>0 && dot(v,v)>.5){
        float nv=dot(n,v);
        // Thin glazed sheets reflect on both sides without turning the eye vector around.
        float edge=saturate(1.0-(sunBlend.w>.5?abs(nv):saturate(nv)));
        float f=min(fresnel.x+(1.0-fresnel.x)*(fresnel.z>0?pow(edge,fresnel.z):1.0),fresnel.y)*masks.b;
        float3 r=reflect(-v,n);
        // World-anchored sky hemisphere and softened ground. More glossy surfaces
        // resolve the horizon more sharply. This is NOT a reflection of the track.
        float softness=clamp(2.0/sqrt(gloss),.025,.7);
        float horizon=smoothstep(-softness,softness,r.y);
        float3 sky=lerp(float3(.65,.72,.78),float3(.20,.40,.70),saturate(r.y));
        float3 env=lerp(float3(.16,.15,.14),sky,horizon);
        color=fresnel.w>.5?color+f*env:lerp(color,env,f);
    }
    return float4(saturate(color),sunBlend.w>.5 ? base.a:1.0);
}
)HLSL";
}
} // namespace OutRunVR::DinoSidecar::AcMaterial
