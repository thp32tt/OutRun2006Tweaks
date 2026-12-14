#pragma once
#include <algorithm>
#include <cmath>

namespace OutRunVR::CockpitKeys {
enum Key : unsigned {
    Enter=1u<<0, Back=1u<<1, SeatForward=1u<<2, SeatBack=1u<<3,
    SeatUp=1u<<4, SeatDown=1u<<5, SeatLeft=1u<<6, SeatRight=1u<<7
};
struct Result { bool advance=false; int back=0,down=0,right=0; };
inline float Trim(float value, int direction, float low, float high) noexcept {
    if (!std::isfinite(value)) value=0.f;
    return std::clamp(value + static_cast<float>(direction)*0.02f,low,high);
}
struct InputState {
    // Original CAMERA owns transition snapshots, blending and view selection.
    // Never write EvWorkCamera: request a native ChangeView edge and observe
    // 0 -> 2 -> 1 -> 0 before deciding whether a second edge is needed.
    Result Update(unsigned keys, int view, bool physical, bool previousGameView,
                  bool eligible, bool viewOwner, bool newRace, bool modified=false) noexcept {
        // Alt/Shift inhibit new actions, not physical key history. Releasing
        // either after Alt+Tab or a remap must not synthesize a Ctrl press.
        const auto pressed=modified ? 0u : keys&~held_;
        held_=keys;
        if(newRace) { lastOutside_=-1; Cancel(); }
        if(!eligible || !viewOwner || view<0 || view>2) {
            Cancel();
            return {};
        }
        if(physical) {
            Cancel();
            if(view!=1) lastOutside_=view;
            return {};
        }
        if(target_>=0) {
            if(waiting_) {
                if(view==expected_) waiting_=false;
                else {
                    if(view!=sentFrom_ || ++elapsed_>=8) Cancel();
                    return {};
                }
            }
            // End the confirmed transaction, not this input poll. A new
            // press on arrival still goes through the native release gate.
            if(view==target_) Cancel();
        }
        if(target_<0) {
            if(view!=1) lastOutside_=view;
            switch(pressed&(Enter|Back)) {
            case Enter:
                if(view!=1) target_=1;
                break;
            case Back:
                if(view==1 && lastOutside_>=0) target_=lastOutside_;
                break;
            default:
                break;
            }
        }
        if(target_>=0) {
            if(previousGameView) return {};
            if(edges_>=2) { Cancel(); return {}; }
            ++edges_;
            sentFrom_=view;
            expected_=view==0 ? 2 : view-1;
            elapsed_=0;
            waiting_=true;
            return {true};
        }
        if(view==1) {
            return {false,
                    int((pressed&SeatBack)!=0)-int((pressed&SeatForward)!=0),
                    int((pressed&SeatDown)!=0)-int((pressed&SeatUp)!=0),
                    int((pressed&SeatRight)!=0)-int((pressed&SeatLeft)!=0)};
        }
        return {};
    }
private:
    void Cancel() noexcept {
        target_=-1;
        waiting_=false;
        edges_=elapsed_=0;
    }
    unsigned held_=0;
    int lastOutside_=-1, target_=-1, expected_=-1, sentFrom_=-1;
    unsigned edges_=0, elapsed_=0;
    bool waiting_=false;
};
} // namespace OutRunVR::CockpitKeys
