#pragma once
// Desktop AC only. Data-only preflight: no driver calls, so omitted decoration
// has no pixels or device state to roll back. A real driver failure is never
// classified here. Stereo and the native body remain strict.
namespace OutRunVR::DinoSidecar {
enum class MonoPartAdmission { Draw, SkipDecoration, Reject };
constexpr MonoPartAdmission AdmitMonoPart(bool optional, bool physicalMesh,
    bool materialOk, bool baseTextureOk) noexcept {
    return physicalMesh && materialOk && baseTextureOk ? MonoPartAdmission::Draw :
        optional ? MonoPartAdmission::SkipDecoration : MonoPartAdmission::Reject;
}
constexpr bool MonoPartial(bool completed,unsigned driverCalls) noexcept {
    return !completed&&driverCalls!=0;
}
} // namespace OutRunVR::DinoSidecar
