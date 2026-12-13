#pragma once
#include <cstddef>
#include <cstdint>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#define OUTRUN_KN5_UNDEF_NOMINMAX
#endif
#include <windows.h>
#ifdef OUTRUN_KN5_UNDEF_NOMINMAX
#undef NOMINMAX
#undef OUTRUN_KN5_UNDEF_NOMINMAX
#endif
#endif

namespace OutRunVR::DinoSidecar {
// Charge ONLY selected resources. A file's unreferenced pictures do not
// occupy the retained Model or subsequent upload. Within the x86 process,
// budget one share of the tighter of free address space and commit for the
// retained CPU model. Leave two shares for decode/upload staging, driver
// bookkeeping and game growth. This is admission, not a GPU guarantee;
// CreateTexture, lock and UpdateTexture still have to succeed independently.
inline constexpr std::size_t Kn5WorkingBudget(std::uint64_t freeVirtual,
                                             std::uint64_t freeCommit) noexcept {
    const auto available=freeVirtual<freeCommit?freeVirtual:freeCommit;
    return static_cast<std::size_t>((available<0xffffffffu?available:0xffffffffu)/3u);
}
inline std::size_t Kn5ProcessBudget() noexcept {
#ifdef _WIN32
    MEMORYSTATUSEX state{};
    state.dwLength=sizeof(state);
    if(!::GlobalMemoryStatusEx(&state))return 0;
    return Kn5WorkingBudget(state.ullAvailVirtual,state.ullAvailPageFile);
#else
    // The portable parser models a fresh 2 GiB x86 process, not the host's
    // potentially much larger 64-bit address space.
    return Kn5WorkingBudget(1ull<<31,1ull<<31);
#endif
}
} // namespace OutRunVR::DinoSidecar
