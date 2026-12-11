#!/usr/bin/env python3
"""Primary XR swapchain: a complete frame's subImage is not a saved image index."""
from pathlib import Path
import subprocess
import tempfile
import shutil
import os
root = Path(__file__).resolve().parents[1]
src = root / "vrhost/src"
main = (src / "main.cpp").read_text()
host = (src / "main_r23.cpp").read_text()
r24 = (src / "runtime/r24_black_screen_guard.hpp").read_text()
r32 = (src / "runtime/r32_direct_submit.hpp").read_text()
bundle = (src / "runtime/r23_verified_bundle.hpp").read_text()

def scope(text, start, end):
    return text.split(start, 1)[1].split(end, 1)[0]

def ordered(text, *tokens):
    offset = 0
    for token in tokens:
        at = text.find(token, offset)
        assert at >= 0, f"missing/late primary projection pixel guard: {token}"
        offset = at + len(token)

# All four primary projection writers use this acquire. Acquire failure doesn't
# change the release proof; a successful acquire retires it before even waiting.
acquire = scope(main, "void Acquire(SwapchainSet&", "void Release(")
ordered(acquire, "xrAcquireSwapchainImage(s.handle", "if (XR_SUCCEEDED(acquired) && &s == &projection_)",
        "Pixels<XrSwapchain>.BeginWrite()", "CheckImageResult(acquired", "CheckImageResult(xrWaitSwapchainImage")
assert main.count("Acquire(projection_, image)") == 2
assert host.count("c.Acquire(c.projection_, image)") == 2
draw = scope(host, "bool R23RenderProjection(", "bool R23RenderWorldLockedMenuProjection(")
ordered(draw, "if (!c.HasStereoSource()) return false;", "c.Acquire(c.projection_, image);",
        "if (image >= c.projection_.rtvs.size())", "firstEyeOk", "secondEyeOk", "firstEyeOk && secondEyeOk",
        "c.Release(c.projection_);", "if (!ok) return false;", "Pixels<XrSwapchain>.CompletePair(")
loop = scope(host, "const bool hadCachedProjection", "QueryPerformanceCounter(&re);")
ordered(loop, "R23RenderProjection(", "primaryPixels.serial", "cachedProjectionValid = false",
        "cachedMenuProjectionValid = false", "OutRunVrR23VerifiedBundle::Invalidate()", "if (refreshed)",
        "cachedProjectionViews = pv", "OutRunVrR23VerifiedBundle::Publish(", "else if (cachedProjectionValid")
ordered(bundle, "inline void Publish(", "ProjectionRelease.store(", "inline bool Read(",
        "s.projectionRelease = ProjectionRelease.load(")
selection = scope(r24, "inline bool ProjectionMatchesSnapshot(", "inline bool ReadDisplayGraceSnapshot(")
ordered(selection, "Pixels<XrSwapchain>.Matches(", "snapshot.projectionRelease",
        "IncomingPoseMatchesCommittedFrame(")
ordered(r32, "inline bool CanFastSubmit(", "ProjectionMatchesSnapshot(", "return true;")
# Independent R19/R24 fallback uses a DIFFERENT Projection object; a partial
# release or release error must revoke its own reusable content generation.
fallback = (src / "runtime/sbs_capture_override.hpp").read_text()
release = scope(fallback, "inline bool Release(Swapchain&", "inline bool FrameComplete(")
ordered(release, "xrReleaseSwapchainImage", "contentComplete ? swapchain.generation : 0",
        "swapchain.committedGeneration = 0")
ordered(r24, "inline bool BuildCachedVisibleQuad(", "Projection.committedGeneration == Projection.generation",
        "Projection.visibleCacheOwned", "BuildViewQuad(Projection.handle", "Theater.visibleCacheOwned")
ordered(r24, "const bool released = Release(Projection, ok)", "if (!ok || !released)", "Projection.visibleCacheOwned = true")
# Every producer read is protected whether or not the corresponding XR draw succeeds.
copy = scope(host, "bool R23StageDirectHold(", "const char* R23SourceKindName(")
ordered(copy, "BeginProducerRead(frame)", "CopyResource(R23DirectHold.eye[0]",
        "CopyResource(R23DirectHold.eye[1]", "EndProducerRead(frame)")
ordered(r32, "const bool ackDeviceReady", "PollCompletedAcks()", "if (!shouldRender)")

# Run the real acquire/wait/release and R23 stereo rendering bodies. The
# fixture simulates only the XR/D3D boundary with a rotating two-image chain.
with tempfile.TemporaryDirectory() as tmp:
    cpp = root / "tools/tests/primary_projection_pixels_smoke.cpp"
    exe = Path(tmp) / ("pixels.exe" if os.name == "nt" else "pixels")
    (Path(tmp) / "primary-acquire-release.inl").write_text(
        "static void CheckImageResult(" + scope(main, "static void CheckImageResult(", "void CreateShaders()"))
    (Path(tmp) / "primary-render.inl").write_text("bool R23RenderProjection(" + draw)
    (Path(tmp) / "alternate-acquire-release.inl").write_text("inline bool Acquire(Swapchain&" +
        scope(fallback, "inline bool Acquire(Swapchain&", "inline bool FrameComplete("))
    if shutil.which("g++"):
        cmd = ["g++", "-std=c++17", "-I", str(src), "-I", tmp, str(cpp), "-o", str(exe)]
    elif shutil.which("clang++"):
        cmd = ["clang++", "-std=c++17", "-I", str(src), "-I", tmp, str(cpp), "-o", str(exe)]
    else:
        cmd = ["cl", "/nologo", "/EHsc", "/std:c++17", f"/I{src}", f"/I{tmp}", str(cpp), f"/Fe:{exe}"]
    subprocess.run(cmd, cwd=tmp, check=True)
    subprocess.run([str(exe)], cwd=tmp, check=True)
print("PASS primary released-pixel ownership, alternate writer, independent fallback and ACK guards; HMD UNTESTED")
