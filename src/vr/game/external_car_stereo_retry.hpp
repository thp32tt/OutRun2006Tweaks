#pragma once
#include <cstdint>
#include <utility>
// A failed per-eye draw does not imply damaged DDS, VB/IB or shader resources.
// Skip a bounded number of native callbacks (original PMT remains visible)
// before retrying the same installed sidecar. Actual GPU allocation or
// state-restore failures still use the existing hard device quarantine.
namespace OutRunVR::DinoSidecar {
struct ExternalStereoRetryPolicy final {
    static constexpr unsigned CooldownDraws=120u;
    unsigned remaining=0;
    void OnSoftStereoFailure() noexcept { remaining=CooldownDraws; }
    bool AllowNativeAttempt() noexcept {
        if(remaining!=0u) {
            --remaining;
            return false;
        }
        return true;
    }
    void OnSelectionOrDeviceReset() noexcept { remaining=0; }
};
// Private scene replay is expensive even if the final vehicle stage fails
// cleanly. Charge cooldown once per *distinct Present epoch*, not per eye,
// Clear, mesh, or native callback. The whole stock stereo pair remains live.
// Separate from legacy live-DIP retry: no private-eye failure quarantines
// validated assets. Selection/device reset immediately rearms the owner.
struct ExternalIsolatedRetryPolicy final {
    static constexpr unsigned CooldownFrames=120u;
    unsigned remaining=0;
    std::uint64_t epoch=0;
    bool admitted=false;
    // An Event-8 preview owns neither a gameplay Present nor its retry
    // budget. Park the inactive lane's counter and last stamp, never its
    // admission. No route switch can reopen or double-charge the same stamp.
    bool preview=false;
    unsigned parkedRemaining=0;
    std::uint64_t parkedEpoch=0;
    bool AllowSeed(std::uint64_t next,bool fromPreview=false) noexcept {
        if(!next)return false;
        if(preview!=fromPreview){
            std::swap(remaining,parkedRemaining);
            std::swap(epoch,parkedEpoch);
            preview=fromPreview;
            admitted=false;
        }
        if(epoch==next)return admitted;
        epoch=next;
        admitted=remaining==0;
        if(remaining)--remaining;
        return admitted;
    }
    bool Admitted(std::uint64_t frame,bool fromPreview=false) const noexcept {
        return preview==fromPreview&&frame&&epoch==frame&&admitted;
    }
    void OnCleanStageFailure() noexcept {
        if(!epoch||!admitted)return;
        admitted=false;
        remaining=CooldownFrames;
    }
    void Reset() noexcept {*this={};}
};
// Creation/capture failure occurs before render state changes or raster.
// Retain the uploaded model, but avoid allocating another full state block
// on every native callback. A defensive release handles a nonnull output
// even on a failed create. Successful capture transfers ownership to caller.
template<class State,class Create,class Capture,class Release>
inline bool CaptureExternalDrawState(State*& state,
    ExternalStereoRetryPolicy& retry,Create create,Capture capture,
    Release release,bool chargeLegacyRetry=true) noexcept {
    if(create(&state) && state && capture())return true;
    if(state) {release();state=nullptr;}
    if(chargeLegacyRetry)retry.OnSoftStereoFailure();
    return false;
}
} // namespace OutRunVR::DinoSidecar
