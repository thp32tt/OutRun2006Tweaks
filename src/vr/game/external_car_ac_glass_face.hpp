#pragma once
#include <cmath>

namespace OutRunVR::DinoSidecar {
enum class AcCullFace { None, Clockwise, CounterClockwise, Unproven };

// KN5 stores right-handed, CCW front geometry. Parser::mesh repairs mirrored
// node winding after flattening. See open-ac b6a88e2 kn5_model.cpp:207-215,
// docs/formats/assetto_corsa.md:262-264: tint the FRONT of an authored pane;
// rendering an exterior pane's back also darkens the view from the cockpit.
// A fixed D3DCULL_CW/CCW guess fails for reflected native frames or projections.
inline AcCullFace AcGlassCullFace(bool visual,bool blended,const float* world,
        const float* view,const float* proj) noexcept {
    if(!visual||!blended)return AcCullFace::None;
    if(!world||!view||!proj)return AcCullFace::Unproven;
    // x,y,w derivatives determine winding; a finite projection translation
    // may shift the projection center, but cannot change that orientation.
    for(unsigned i=0;i<16;++i)if(!std::isfinite(world[i])||
        !std::isfinite(view[i])||!std::isfinite(proj[i]))return AcCullFace::Unproven;
    auto affine=[](const float* m) {
        return m[3]==0.f&&m[7]==0.f&&m[11]==0.f&&m[15]==1.f;
    };
    if(!affine(world)||!affine(view))
        return AcCullFace::Unproven;
    auto orientation=[](const float* m,unsigned k) {
        const double a=m[0],b=m[1],c=m[k],d=m[4],e=m[5],f=m[4+k],
                     g=m[8],h=m[9],i=m[8+k];
        const double det=a*(e*i-f*h)+b*(f*g-d*i)+c*(d*h-e*g);
        const double energy=(a*a+b*b+c*c)*(d*d+e*e+f*f)*(g*g+h*h+i*i);
        if(!std::isfinite(det)||!std::isfinite(energy)||det*det<=energy*1.e-16)return 0;
        return det>0.?1:-1;
    };
    // The signed NDC area of the projected indexed triangle is proportional
    // to dot(local center-eye, cross(edge1,edge2)) * det(local->clip[x,y,w]).
    // On its front the dot is negative. For positive det a front is visually
    // CLOCKWISE (NDC Y points up), so D3D must reject the opposite, CCW.
    const int sign=orientation(world,2)*orientation(view,2)*orientation(proj,3);
    return sign>0?AcCullFace::CounterClockwise:
           sign<0?AcCullFace::Clockwise:AcCullFace::Unproven;
}
} // namespace OutRunVR::DinoSidecar
