#pragma once
#include "external_car_selection.hpp"

namespace OutRunVR::DinoSidecar {
// PC C2C: 4C9290 confirms a *menu* index through table 68EA10 before
// 48B130 queues a physical model. The callback and signed EVWORK_CAR +11
// both carry that model (PMT table 5B2FE0); +10 is a lane, not a car.
// Keep the physical ID for ownership, replay and all native layout checks.
// Only cross to the asset namespace when selecting / checking a KN5 owner.
// See tests/ac_wholecar_test.cpp for independent menu and PMT bank checks.
inline constexpr unsigned char AcMenuByNative[30]={
     2, 0, 7,10, 1,14, 6, 3,11, 9, 4, 8,13,12, 5,
    17,15,22,25,16,29,21,18,26,24,19,23,28,27,20
};
constexpr unsigned char AcMenuVariant(int nativeModel) noexcept {
    return nativeModel>=0&&nativeModel<30?AcMenuByNative[nativeModel]:255u;
}
constexpr unsigned char AcAssetSlot(int nativeModel) noexcept {
    return CanonicalFerrariExternalCarId(AcMenuVariant(nativeModel));
}
// R7 and the GPU retain the exact variant (e.g. 17 for the tuned F50).
// Collapse only for the existing canonical asset/manager comparison.
// Non-AC callers retain the original legacy identity byte unchanged.
constexpr unsigned char AcModel(bool all,int nativeModel,unsigned char legacy) noexcept {
    return all?AcMenuVariant(nativeModel):legacy;
}
constexpr bool AcSelected(int menuVariant,int signedKind,int selected) noexcept {
    return menuVariant>=0&&menuVariant<30&&menuVariant==AcMenuVariant(signedKind)&&
        selected>=0&&selected<30&&IsFerrari16CanonicalCarId(static_cast<unsigned char>(selected))&&
        AcAssetSlot(signedKind)==selected;
}
// A callback must match +11 exactly, not just after collapsing tuned aliases.
constexpr bool AcNativeSelected(int nativeModel,int signedKind,int selected) noexcept {
    return nativeModel==signedKind&&AcSelected(AcMenuVariant(nativeModel),signedKind,selected);
}
static_assert(AcNativeSelected(0,0,2)&&AcNativeSelected(15,15,2)&&
              !AcNativeSelected(2,2,2)&&!AcNativeSelected(0,15,2)&&
              AcNativeSelected(1,1,0)&&AcNativeSelected(27,27,28)&&
              AcNativeSelected(28,28,12),"C2C native-to-asset contract");
} // OutRunVR::DinoSidecar
