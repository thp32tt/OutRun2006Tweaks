#pragma once
// Device-independent proof for the physical external-car fixed-function path.
// A pair of successful eye DIPs still draws mono if camera centres coincide.
// Distinct projection alone (asymmetric lenses) does NOT prove stereo depth.
#include <cmath>
#include <cstddef>
#include "external_car_pbr_eye_math.hpp"

namespace OutRunVR::DinoSidecar {
// R7's row-vector ProjectionFromFov replaces x/y but retains the native
// depth/homogeneous coefficients. If clip Z and W are proportional, Z/W
// is constant wherever defined (or W is identically zero). Never admit
// that as usable game depth; asymmetric/reversed-Z projections remain valid.
inline bool ExternalProjectionHasDepth(const float* p) noexcept {
    // Usual perspective and orthographic forms only need this one 2x2 minor.
    // Use double: products of finite binary32 coefficients fit exactly.
    if(double(p[10])*p[15]!=double(p[11])*p[14])return true;
    // Oblique/general input may also have independent x/y depth terms.
    for(unsigned row=0;row<2;++row)
        for(unsigned other=row+1;other<4;++other)
            if(double(p[4*row+2])*p[4*other+3]!=
               double(p[4*row+3])*p[4*other+2])return true;
    return false;
}
inline bool DistinctFiniteExternalEyeTransforms(
    const float* leftView,const float* rightView,
    const float* leftProjection,const float* rightProjection) noexcept
{
    if(!leftView || !rightView || !leftProjection || !rightProjection)
        return false;
    for(std::size_t i=0;i<16u;++i) {
        if(!std::isfinite(leftProjection[i]) || !std::isfinite(rightProjection[i]))
            return false;
    }
    if(!ExternalProjectionHasDepth(leftProjection)||
       !ExternalProjectionHasDepth(rightProjection))return false;
    // Use the same affine inverse as material binding: different scale or
    // shear around one centre is not binocular parallax. Keep double precision
    // until after subtraction; distant centres can round to one shader float.
    double leftCentre[3]{},rightCentre[3]{};
    if(!ExternalAffineEyeCentre(leftView,leftCentre)||
       !ExternalAffineEyeCentre(rightView,rightCentre))return false;
    constexpr double separationSqMin=1.0e-12; // 1e-6 world units
    double separationSq=0.0;
    for(std::size_t axis=0;axis<3u;++axis) {
        const double delta=leftCentre[axis]-rightCentre[axis];
        if(!std::isfinite(delta))return false;
        separationSq+=delta*delta;
    }
    return std::isfinite(separationSq) && separationSq>separationSqMin;
}
} // namespace OutRunVR::DinoSidecar
