#pragma once
namespace KoDesktop::AcMenu {
constexpr bool accepts(bool vr, int state, bool gameplay) noexcept {
  return !vr && !gameplay && (state==0x04 || state==0x09 || state==0x0a || state==0x20);
}
}
