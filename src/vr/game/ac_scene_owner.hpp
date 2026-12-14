#pragma once
// Include after game_addrs.hpp. Use the same presentation decision as the
// host and HUD, but never treat every stereo transition as player gameplay.
#include "ac_view_policy.hpp"
namespace OutRunVR::DinoSidecar {
inline AcSceneWitness::Phase VehicleScenePhase(bool managed) noexcept {
    using Phase=AcSceneWitness::Phase;
    if(!Game::current_mode)return Phase::Closed;
    const auto state=*Game::current_mode;
    if(state==GameState::STATE_GAME)return Phase::Race;
    // No new legacy/OVC paths, no loading, pause, warp, restart or results.
    if(!managed||!Game::is_vr_gameplay_presentation())return Phase::Closed;
    if(state==GameState::STATE_GOAL)return Phase::Goal;
    if(state==GameState::STATE_START&&Game::game_start_progress_code&&
       *Game::game_start_progress_code==65)return Phase::Start;
    return Phase::Closed;
}
// Initial alternate admission still verifies the native memory range.
// Re-read all four timer bytes from the current, already matched EVWORK_CAR
// on every mesh/eye and at publication, without a VirtualQuery per draw.
template<class Car>
inline bool AcVisibleBodyCurrent(const Car* player,int camera,bool alternate) noexcept {
    if(!player)return false;
    const auto mode=player->flags_4&0xc000u;
    if(!alternate)return mode==0x4000u;
    return camera==1&&mode==0x8000u&&player->dwordE9C==1.f&&
           !player->wordEA0&&!player->gapEA2[0]&&!player->gapEA2[1];
}
} // namespace OutRunVR::DinoSidecar
