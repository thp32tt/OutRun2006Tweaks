"""Source-contract regression checks for failure-only v0.03 hardening."""
from pathlib import Path
root = Path(__file__).resolve().parents[1]
def read(path):
    return (root / path).read_text(encoding="utf-8")
dll = read("src/dllmain.cpp")
proxy = read("src/Proxy.cpp")
ring = read("src/vr/d3d9/stereo_renderer_r7.inc")
mono = read("src/vr/d3d9/stereo_renderer.cpp")
host = read("vrhost/src/runtime/d3d9ex_direct_passthrough.hpp")
r32 = read("vrhost/src/runtime/d3d9ex_direct_passthrough_r32.hpp")
launcher = read("Start-OutRun.cmd")
assert "if (!proxy::on_attach(Module::DllHandle))" in dll
assert dll.index("if (!proxy::on_attach") < dll.index("std::call_once(flag, Plugin_Init)")
assert proxy.index("if (!DirectInput8Create_orig)") < proxy.index("return DirectInput8Create_orig(")
assert "systemPathLength >= _countof(modulePath)" in proxy
assert "modulePathLength >= _countof(ourModulePath)" in proxy
for guard in ("!slot.leftTexture||!slot.rightTexture", "!slot.leftSurface", "!slot.rightSurface", "!DirectInteropProbeSurface", "!LeftResolveTexture", "!RightResolveTexture", "!LeftResolveSurface", "!RightResolveSurface", "!RightEyeSurface||!CreateRightDepthForTracked", "&& RightEyeDepth != nullptr", "ReleaseCom(currentRt);ReleaseStereoResources();return false;", "ReleaseCom(currentDepth);ReleaseStereoResources();return false;"):
    assert guard in ring, guard
assert "|| !R9MonoDepth)" in mono
assert "fresh.desc.MipLevels == 1 && second.MipLevels == 1" in host
assert "fresh.desc.ArraySize == 1 && second.ArraySize == 1" in host
assert "fresh.desc.SampleDesc.Quality == 0 && second.SampleDesc.Quality == 0" in host
assert "desc[0].MipLevels == 1 && desc[1].MipLevels == 1" in r32
assert "desc[0].ArraySize == 1 && desc[1].ArraySize == 1" in r32
assert "desc[0].SampleDesc.Quality == 0 && desc[1].SampleDesc.Quality == 0" in r32
assert "GetDeviceRemovedReason()" in host
assert "wcslen(modulePath) + 1 + wcslen(exeName) + wcslen(extName) >= MAX_PATH" in proxy
assert "published = {w0, h0}" in ring
assert "ResolveGame(" in ring
for setting in ("-VR.RenderWidth=2496", "-VR.RenderHeight=2688", "-VR.DirectGpuOnly=true", "-VR.QuestCockpitV2F0RenderScope=true"):
    assert setting in launcher
print("v0.03 failure-path source guards PASS (not a runtime test)")
