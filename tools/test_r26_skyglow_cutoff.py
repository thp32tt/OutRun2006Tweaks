#!/usr/bin/env python3
"""Exercise the delivered capture + outer draw gate against a failing D3D9 copy.
No Direct3D runtime is needed; both functions compiled here are the production bodies.
"""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "src/vr/d3d9/stereo_renderer_r30_r26_safe.cpp").read_text(encoding="utf-8")
start = source.index("bool R30CaptureSkyGlowSceneBeforeHud(")
stop = source.index("bool R30ApplyStereoSkyGlow(", start)
test = r"""
#include <cassert>
#include <cstdint>
namespace Settings { int SkyGlowFactor = 1; }
namespace OutRunVR::GameSemantic {
enum class RenderScope { ScreenHud, World };
bool IsSkyGlowPreHudBoundary(RenderScope s) { return s == RenderScope::ScreenHud; }
}
constexpr unsigned long long none = ~0ULL;
unsigned long long PresentEpoch = 0, R30SkyGlowSceneCaptureEpoch = none,
    R30SkyGlowScreenDrawEpoch = none;
bool FrameHadWorldStereo = true, FrameHadDuplicatedDraw = true,
    FrameRightDrawFailed = false, FrameStereoIncomplete = false, InternalStereoPass = false;
constexpr int D3DTEXF_LINEAR = 1;
bool FAILED(int h) { return h < 0; }
bool SUCCEEDED(int h) { return h >= 0; }
struct IDirect3DSurface9 { void Release() {} } surface[2];
auto* BackBuffer = surface;
auto* RightEyeSurface = surface + 1;
struct Texture {
    int GetSurfaceLevel(unsigned, IDirect3DSurface9** s) { *s = surface; return 0; }
} tex[2];
struct { Texture* reduced[2]; } R30SkyGlow{{tex, tex + 1}};
int copies = 0, failAt = -1;
struct IDirect3DDevice9 {
    int StretchRect(IDirect3DSurface9*, void*, IDirect3DSurface9*, void*, int) {
        return ++copies == failAt ? -1 : 0;
    }
};
bool R30EnsureSkyGlowResources(IDirect3DDevice9*) { return true; }
bool IsGameDevice(IDirect3DDevice9*) { return true; }
bool TargetIsBackBuffer() { return true; }
"""
main = r"""
int main() {
    IDirect3DDevice9 device;
    using OutRunVR::GameSemantic::RenderScope;
    Settings::SkyGlowFactor = 0;
    R30BeforeScreenDrawForSkyGlow(&device, RenderScope::ScreenHud);
    Settings::SkyGlowFactor = 1;
    assert(!R30CaptureSkyGlowSceneBeforeHud(&device) && copies == 0);
    for (const int badEye : {1, 2}) {
        ++PresentEpoch;
        R30BeforeScreenDrawForSkyGlow(&device, RenderScope::World);
        assert(R30SkyGlowScreenDrawEpoch != PresentEpoch);
        copies = 0;
        failAt = badEye;
        R30BeforeScreenDrawForSkyGlow(&device, RenderScope::ScreenHud);
        assert(copies == badEye && R30SkyGlowSceneCaptureEpoch != PresentEpoch);
        // The original HUD draw can now have landed. A subsequent owned UI
        // draw in this Present must not label a retry as a clean scene.
        assert(!R30CaptureSkyGlowSceneBeforeHud(&device));
        assert(copies == badEye && R30SkyGlowSceneCaptureEpoch != PresentEpoch);
    }
    ++PresentEpoch;
    copies = 0;
    FrameHadWorldStereo = false;
    assert(!R30CaptureSkyGlowSceneBeforeHud(&device));  // owned route only
    FrameHadWorldStereo = true;
    assert(!R30CaptureSkyGlowSceneBeforeHud(&device) && copies == 0);
    ++PresentEpoch;
    failAt = -1;
    assert(R30CaptureSkyGlowSceneBeforeHud(&device) && copies == 2);
    assert(R30CaptureSkyGlowSceneBeforeHud(&device) && copies == 2);
    // Resource recreation discarded the earlier clean copy, not the cutoff.
    R30SkyGlowSceneCaptureEpoch = none;
    assert(!R30CaptureSkyGlowSceneBeforeHud(&device) && copies == 2);
    ++PresentEpoch;
    assert(R30CaptureSkyGlowSceneBeforeHud(&device) && copies == 4);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    cpp = Path(tmp) / "cutoff.cpp"
    exe = Path(tmp) / "cutoff"
    cpp.write_text("#include <initializer_list>\n" + test + source[start:stop] + main,
                   encoding="utf-8")
    subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-Wall", "-Wextra",
                    "-Werror", str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print("PASS R26 pre-HUD bilateral capture: no stale/late retry, next Present recovers")
