#pragma once
struct ImDrawData;
namespace KoDesktop { void deviceLost();
// New HUD scope has independent native gameplay owner and pair evidence.
bool hudRenderActive();
void hudStereoResult(bool success);
void beginHudStereoPass();
void endHudStereoPass();
bool splitHudDrawData(ImDrawData*,ImDrawData& hud,ImDrawData& main); void addFont(); void draw(); }
