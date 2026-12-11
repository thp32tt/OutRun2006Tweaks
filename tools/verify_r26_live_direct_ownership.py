#!/usr/bin/env python3
"""Execute the R26 R9 Present/Frame.v2/R13 producer path with a delayed host.

Extract from the compiled include chain rather than testing a parallel model.
Only D3D/Windows IO and unrelated rendering are simulated, not decisions
about publication or slot acquisition. Linux g++/clang++ or VS Developer CMD.
"""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def function(source, signature):
    start = source.index(signature)
    opening = source.index("{", start)
    depth = 0
    for end in range(opening, len(source)):
        depth += (source[end] == "{") - (source[end] == "}")
        if not depth:
            return source[start:end + 1]
    raise ValueError(signature)


def main():
    d = ROOT / "src/vr/d3d9"
    r7, r9, r13 = [(d / name).read_text(encoding="utf-8") for name in
                   ("stereo_renderer_r7.inc", "stereo_renderer.cpp",
                    "stereo_renderer_r13.cpp")]
    present = function(r9, "HRESULT __stdcall PresentDestR9(")
    # Keep the hook-install guard and end-of-frame cleanup out of this
    # transport-only fixture. All decisions between these points execute.
    present = present[present.index("const bool stereoRequested"):present.index(
        "OutRunVRRenderer::NotifyGamePresent();")]
    def optional(source, signature):
        # The same runner can be copied onto the unfixed commit: exercise the
        # original detoured R9 path and fail on *observed* pre-Present handles.
        return function(source, signature) if signature in source else ""

    code = [function(r7, "bool FrameIdAtOrAfter("),
            function(r7, "std::uint32_t NextStereoFrameId("),
            function(r7, "bool WaitForEventQuery("),
            function(r7, "bool DirectTransportFrameReadyAfterPresent("),
            function(r13, "R13GpuCompletionReadResult R13ReadGpuCompletionSnapshot("),
            function(r13, "bool R13ReadGpuCompletionSnapshotWithRebind("),
            optional(r13, "bool R13SlotCompletionMatches("),
            optional(r13, "bool R26SelectFrameDescriptor("),
            function(r13, "bool ResolveDirectTransportR13("),
            "bool ResolveDirectTransport(IDirect3DDevice9* d, unsigned id) "
            "{++legacyCalls; return ResolveDirectTransportR13(d,id);}",
            optional(r7, "bool ResolvePresentDirectTransport("),
            function(r7, "void PublishRenderFrame("),
            "void present() {" + present + "}"]
    with tempfile.TemporaryDirectory() as folder:
        p = Path(folder)
        (p / "live_producer.inc").write_text("\n".join(code), encoding="utf-8")
        target = str(p / "live_producer.exe")
        source = str(ROOT / "tools/tests/r26_live_direct_ownership.cpp")
        cl = os.name == "nt" and shutil.which("cl")
        args = ([cl, "/nologo", "/std:c++17", "/EHsc", "/I" + str(p),
                 "/I" + str(ROOT / "src"), source, "/Fe:" + target] if cl else
                [os.environ.get("CXX", "c++"), "-std=c++17", "-I", str(p),
                 "-I", str(ROOT / "src"), source, "-o", target])
        for shipping in (True, False):
            define = ("/D" if cl else "-D") + "OUTRUN_VR_R26_HUD_COMPARE=1"
            command = args[:1] + ([define] if shipping else []) + args[1:]
            subprocess.run(command, cwd=p, check=True)
            scenarios = (("slow-host", "descriptor-pressure", "timeout-and-error", "failed-present",
                          "wrap", "classic", "r13-pending") if shipping else
                         ("excluded-route",))
            for scenario in scenarios:
                subprocess.run([target, scenario], cwd=p, check=True)


if __name__ == "__main__":
    main()
