#pragma once
#include <cstddef>
struct ImFont;
struct ImDrawData;
namespace KoDesktop { ImFont* ui_face_for(const char*const* labels,std::size_t n); void deviceLost();
// New HUD scope has independent native gameplay owner and pair evidence.
bool hudRenderActive();
void hudStereoResult(bool success);
void beginHudStereoPass();
void endHudStereoPass();
bool splitHudDrawData(ImDrawData*,ImDrawData& hud,ImDrawData& main); void addFont(); void draw(); }
