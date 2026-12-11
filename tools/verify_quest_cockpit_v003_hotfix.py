#!/usr/bin/env python3
"""Guard the production coupling of the v0.03 hotfix, not HMD acceptance."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
read = lambda p: (root / p).read_text(encoding="utf-8")
host = read("vrhost/src/main_r23.cpp")
recenter = read("vrhost/src/runtime/r26_recenter_hardening.hpp")
base = read("vrhost/src/main.cpp")
sky = read("src/hooks_graphics.cpp")
crash = read("src/hooks_exceptions.cpp")
runner = read("Start-OutRun.cmd")
start = host.index("const auto invalidateSpatialCaches =")
apply = host.index("OutRunVrRecenterGeneration::ApplyAndInvalidate(", start)
locate = host.index("CheckXr(xrLocateSpace(", apply)
assert start < apply < locate
callback = host[start:apply]
for item in (
    "shared.ReferenceSpaceChanged()", "compositor.ReferenceSpaceChanged()",
    "viewHistory.Clear()", "matchedStereoValid = false", "cachedProjectionValid = false",
    "cachedMenuProjectionValid = false", "cachedMenuSourceFovValid = false",
    "menuProjectionAnchorValid = false", "refreshMenuAnchorAfterLocate = true",
    "OutRunVrR23VerifiedBundle::Invalidate()", "lastProcessedStereoFrame =",
    "spatialCachesInvalidatedThisFrame = true",
):
    assert item in callback, item
assert "ApplicationSpaceGeneration.load(" in host[apply:locate]
assert "state == XR_SESSION_STATE_FOCUSED && fs.shouldRender == XR_TRUE" in host[apply:locate]
assert "invalidateSpatialCaches);" in host[apply:locate]
assert "OutRunVrRecenterGeneration::FocusPoseReady(" in recenter
assert "XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT" in recenter
assert "XR_SPACE_LOCATION_POSITION_TRACKED_BIT" in recenter
assert "if (theaterAnchorValid_) return true;" in base
assert "theaterAnchorValid_ = false;" in base
assert "quad.pose = c.theaterAnchor_;" in host
assert "quad.space = localSpace;" in host
scope = sky.split("class ScopedQuestTransitionSkySingleLayer final", 1)[1].split("static void __cdecl RaceSkyObjectQueueDest", 1)[0]
assert scope.index("QuestCockpitGlassLive::Memory(work,0x120u,true)") < scope.index("std::memcpy(&f38")
assert scope.index("QuestSkyTransition::Plan(") < scope.index("std::memcpy(base_+0xc8,&zero")
assert "!Settings::VRStereo" in scope
assert "std::memcpy(base_+0xc8,&oldC8_,sizeof(oldC8_));" in scope
assert "std::memcpy(base_+0xcc,&oldCC_,sizeof(oldCC_));" in scope
assert "if(plan_.incomingMask&1u)std::memcpy(base_+0x38,&new38_,sizeof(new38_));" in scope
assert "if(plan_.incomingMask&2u)std::memcpy(base_+0x3c,&new3C_,sizeof(new3C_));" in scope
assert "if(plan_.outgoingMask&1u)std::memcpy(base_+0xc8,&zero,sizeof(zero));" in scope
assert "if(plan_.outgoingMask&2u)std::memcpy(base_+0xcc,&zero,sizeof(zero));" in scope
assert "ScopedQuestTransitionSkySingleLayer transitionSingleLayer(work);" in sky
assert "state!=STATE_START && state!=STATE_GAME" not in sky.split("class ScopedQuestSkyTransitionProbe final",1)[1].split("class ScopedQuestTransitionSkySingleLayer final",1)[0]
assert "QuestCockpitGlassLive::Memory(work,0x120u)" in sky
opt = crash.split("auto add_optional_vr_file =",1)[1].split("const bool finalized",1)[0]
assert "noexcept" in opt and "is_regular_file(source, optionalError)" in opt
assert opt.index("try") < opt.index("source.wstring()")
assert opt.count("catch (...) {}") >= 2
assert opt.index("try",opt.index("catch (...) {}")+1) < opt.index("add_optional_vr_file(\"crash_signature.json\"")
assert "-FramerateFastLoad=0" in runner and "-SkyGlowFactor=0" in runner
print("v0.03 production recenter/sky scope and crash-evidence wiring PASS")
