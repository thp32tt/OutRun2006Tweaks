#pragma once
#include <cstdint>

namespace KoDesktop::Dnf {
// This is a synchronous capability for one particular call, not a generic
// return-address heuristic (the midhook can relocate the native E8).
struct CallSlot {
    std::uintptr_t address=0;
    void enter(std::uintptr_t p) noexcept { address=p; }
    void leave() noexcept { address=0; }
    bool take(std::uintptr_t p) noexcept {
        if (!address || address!=p) return false;
        leave();
        return true;
    }
};
inline thread_local CallSlot pending{};
constexpr bool resultPhase(int state) noexcept {
    return state==0x13 || state==0x14 || state==0x15;
}
constexpr bool accepts(bool owned, unsigned id) noexcept {
    return owned && id==1080;
}
}
