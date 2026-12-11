#include "../src/vr/game/external_car_eye_transform_proof.hpp"
#include <algorithm>
#include <cassert>
#include <limits>

using OutRunVR::DinoSidecar::DistinctFiniteExternalEyeTransforms;
int main() {
    float lv[16]{},rv[16]{},lp[16]{},rp[16]{};
    lv[0]=lv[5]=lv[10]=lv[15]=1.f;
    lp[0]=lp[5]=lp[10]=lp[15]=1.f;
    std::copy(lv,lv+16,rv);
    std::copy(lp,lp+16,rp);
    assert(!DistinctFiniteExternalEyeTransforms(lv,rv,lp,rp));
    rv[12]=0.032f; // distinct left/right eye translations
    assert(DistinctFiniteExternalEyeTransforms(lv,rv,lp,rp));
    rv[12]=0.f;
    rp[8]=0.012f; // canted/asymmetric eye projection
    assert(!DistinctFiniteExternalEyeTransforms(lv,rv,lp,rp)); // zero IPD, projection-only
    rp[8]=0.f;
    assert(!DistinctFiniteExternalEyeTransforms(lv,rv,lp,rp));
    assert(!DistinctFiniteExternalEyeTransforms(nullptr,rv,lp,rp));
    rv[0]=std::numeric_limits<float>::quiet_NaN();
    assert(!DistinctFiniteExternalEyeTransforms(lv,rv,lp,rp));
    rv[0]=lv[0];
    rv[12]=1.e-8f; // numerical jitter cannot be eye baseline
    assert(!DistinctFiniteExternalEyeTransforms(lv,rv,lp,rp));
    rv[12]=0.f;
    rv[0]=0.f;rv[1]=1.f;rv[4]=-1.f;rv[5]=0.f;
    assert(!DistinctFiniteExternalEyeTransforms(lv,rv,lp,rp)); // orientation-only
    rv[12]=0.032f;
    assert(DistinctFiniteExternalEyeTransforms(lv,rv,lp,rp)); // rotated + real baseline
    rv[3]=0.1f;
    assert(!DistinctFiniteExternalEyeTransforms(lv,rv,lp,rp)); // invalid affine eye
    rv[3]=0.f;
    rp[11]=std::numeric_limits<float>::infinity();
    assert(!DistinctFiniteExternalEyeTransforms(lv,rv,lp,rp));

    // Native camera inputs can include scale or shear. Both transforms map
    // the same known world-space eye (3,4,0) to zero; they are not stereo.
    const float sharedA[16]={1,0,0,0, 0,1,0,0, 0,0,1,0, -3,-4,0,1};
    const float sharedB[16]={2,.5f,0,0, 0,1,0,0, 0,0,1,0, -6,-5.5f,0,1};
    assert(!DistinctFiniteExternalEyeTransforms(sharedA,sharedB,lp,lp));
    // Conversely these have different centres (2 and 0.5), even though
    // the old transpose formula claimed the same x coordinate for both.
    const float distinctA[16]={1,0,0,0, 0,1,0,0, 0,0,1,0, -2,0,0,1};
    const float distinctB[16]={2,0,0,0, 0,1,0,0, 0,0,1,0, -1,0,0,1};
    assert(DistinctFiniteExternalEyeTransforms(distinctA,distinctB,lp,lp));
    const float singular[16]={1,0,0,0, 1,0,0,0, 0,0,1,0, -3,-4,0,1};
    assert(!DistinctFiniteExternalEyeTransforms(sharedA,singular,lp,lp));
    // Centres should be compared before rounding to PBR's shader floats.
    // Both round to 100000000 in float, but their true separation is >1.
    const float farA[16]={1,0,0,0, 0,1,0,0, 0,0,1,0, -100000000.f,0,0,1};
    const float farB[16]={3,0,0,0, 0,1,0,0, 0,0,1,0, -300000000.f,0,0,1};
    assert(!DistinctFiniteExternalEyeTransforms(farA,farB,lp,lp));
    float nearFarB[16];std::copy(farB,farB+16,nearFarB);
    nearFarB[0]=13.f;
    nearFarB[12]=-1300000000.f;
    nearFarB[4]=.25f; nearFarB[13]=-64.f;
    // x=(1300000000 - .25*64)/13, as well as y=64.
    float nearFarA[16];std::copy(farA,farA+16,nearFarA);
    nearFarA[13]=-64.f;
    assert(DistinctFiniteExternalEyeTransforms(nearFarA,nearFarB,lp,lp));
    // R7 FOV synthesis sets x/y and copies z/w from the native base.
    // Distinct eyes do not rescue a zero clip-W or constant NDC depth.
    const float badW[16]={1,0,0,0, 0,1,0,0, .1f,-.1f,1,0, 0,0,0,0};
    const float flatDepth[16]={1,0,0,0, 0,1,0,0, .1f,-.1f,2,1, 0,0,0,0};
    const float reversedInfinite[16]={1,0,0,0, 0,1,0,0, .1f,-.1f,0,-1, 0,0,.05f,0};
    assert(!DistinctFiniteExternalEyeTransforms(distinctA,distinctB,badW,lp));
    assert(!DistinctFiniteExternalEyeTransforms(distinctA,distinctB,lp,flatDepth));
    assert(DistinctFiniteExternalEyeTransforms(distinctA,distinctB,reversedInfinite,reversedInfinite));
    const float perspective[16]={1,0,0,0, 0,2,0,0, -.02f,.03f,-1.02f,-1, 0,0,-.102f,0};
    const float ortho[16]={.5f,0,0,0, 0,2,0,0, 0,0,-.01f,0, -.2f,.3f,-.1f,1};
    const float oblique[16]={1,0,1,0, 0,1,0,0, 0,0,0,-1, 0,0,0,0};
    assert(DistinctFiniteExternalEyeTransforms(distinctA,distinctB,perspective,perspective));
    assert(DistinctFiniteExternalEyeTransforms(distinctA,distinctB,ortho,ortho));
    assert(OutRunVR::DinoSidecar::ExternalProjectionHasDepth(oblique));
}
