#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace KoDesktop::HudPolicy {
enum class Route { Off, Desktop, Theater, Hud, ResultDesktop, ResultHud, DialogDesktop, RewardDesktop, RewardTheater };
struct PairGate {
    bool previous=false,active=false,failed=false;
    unsigned attempts=0;
    void reset() noexcept { previous=active=failed=false;attempts=0; }
    void begin() noexcept { active=true;failed=false;attempts=0; }
    void record(bool success) noexcept {
        if(!active)return;
        if(attempts<0xffffffffu)++attempts;
        failed|=!success;
    }
    void end() noexcept { previous=active&&attempts>0&&!failed;active=false; }
    bool maySuppress()const noexcept{return previous;}
};
constexpr bool admitsVrRace(int state, bool gameplay) noexcept {
    // No START/load, WARP, pause, GOAL/result, menu or other 3D objects.
    return gameplay&&state==0x10;
}
inline bool compact(uint16_t id,short height,float yScale) noexcept {
    return id<1355&&id!=935&&std::isfinite(yScale)&&
        (height?float(std::abs(int(height))):16.f)*((std::max)(.05f,std::abs(yScale)))<=24.f;
}
inline bool admitsHudId(uint16_t id,short h,float y) noexcept {
    // Exact known table semantics: mission prompt text family, total time,
    // rivalry / score / hearts. Do not broaden to world labels/unknown text.
    return ((id>=847&&id<=883)||id==539||id==983||id==1093||id==1094)&&compact(id,h,y);
}
inline bool validSource(float nativeW,float nativeH,float clientW,float clientH) noexcept {
    return std::isfinite(nativeW)&&std::isfinite(nativeH)&&std::isfinite(clientW)&&std::isfinite(clientH)&&
        nativeW>=320.f&&nativeH>=240.f&&nativeW<=16384.f&&nativeH<=16384.f&&clientW>=1.f&&clientH>=1.f;
}
}
