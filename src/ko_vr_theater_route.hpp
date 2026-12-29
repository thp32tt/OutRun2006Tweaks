#pragma once
#include "vr/ui/menu_letterbox_geometry.hpp"
namespace KoDesktop::VrTheater {
// Explicitly *not* every non-gameplay state: loading, attract demos,
// course movement, scores over the 3D world and name-entry are ambiguous.
constexpr bool accepts(int mode,bool gameplay){
  return !gameplay && (mode==0x04 || mode==0x09 || mode==0x0a || mode==0x20);
}
}
