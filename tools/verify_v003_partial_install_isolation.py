#!/usr/bin/env python3
"""Exercise release-path rollback, partial publication and buffer isolation."""
from pathlib import Path
import re
import unittest

BASE = Path(__file__).resolve().parents[1] / "src/vr/d3d9"
def source(tag):
    return (BASE / ("stereo_renderer" + tag + ".cpp")).read_text()
def body(text, name):
    match = re.search(r"^\s*(?:[\w:<>*]+\s+)+(?:WINAPI\s+|__stdcall\s+)?" + name +
                      r"\([^;{}]*?\)\s*(?:noexcept\s*)?(?:try\s*)?\{", text, re.M)
    if not match:
        raise AssertionError("No definition: " + name)
    p, level = match.end(), 1
    while level:
        if text[p] == "{": level += 1
        if text[p] == "}": level -= 1
        p += 1
    return text[match.start():p]

class Isolation(unittest.TestCase):
    def test_r9_policy_only_after_commit(self):
        s = source("")
        for fn in ("SetDepthStencilSurfaceDestR9", "SetRenderTargetDestR9", "ClearDestR9",
                   "R9ExecuteDraw", "PresentDestR9", "ResetDestR9"):
            self.assertIn("R9PolicyReady()", body(s, fn).split("{",1)[1][:360], fn)
        install = body(s,"R9InstallCallbackPolicy")
        for ref in ("TrackedDepthStencil","TrackedRenderTarget","R9CaptureMainDepth"):
            self.assertNotIn(ref,install)

    def test_passive_baseline_can_adopt_existing_depth_without_worker(self):
        passive = body(source("_r23"), "ClearDestR23")
        self.assertLess(passive.index("const HRESULT hr = ClearHook.stdcall"),
                        passive.index("R9ObserveInitialMainClearDepth"))
        self.assertLess(passive.index("R9ObserveInitialMainClearDepth"),
                        passive.index("R23ObservePassiveDepthClear"))
        self.assertIn("!mrtActive && fullGameClear", passive)
        self.assertIn("R9ObserveInitialMainClearDepth", body(source(""), "ClearDestR9"))

    def test_inflight_trampolines_retained(self):
        for f, fn in (("_r13","R13RollbackOverlayHooks"),("_r22","R22RollbackHooks"),
                      ("_r26","R26RollbackHooks")):
            s = body(source(f), fn)
            self.assertNotRegex(s, r"Hook\s*=\s*\{\}")
            self.assertIn("RetirePublishedHook",s)

    def test_owner_and_budget_follow_resource_not_address(self):
        s = source("_r30_r26_safe")
        self.assertIn("GetDevice(", body(s,"R30IsGameBuffer"))
        for kind in ("Vertex","Index"):
            fn = body(s, "R30Ensure"+kind+"Shadow")
            self.assertIn("R30IsGameBuffer",fn)
        self.assertIn("D3DSPD_IUNKNOWN",s)
        self.assertNotIn("R30VertexShadows",s)
        self.assertNotIn("R30IndexShadows",s)

if __name__ == "__main__":
    unittest.main()
