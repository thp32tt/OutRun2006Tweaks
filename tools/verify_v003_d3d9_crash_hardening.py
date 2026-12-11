#!/usr/bin/env python3
"""Pinned v0.03 R26+HUD resource-callback architecture checks.

Windows runtime/driver behavior is covered separately. The test reads the
actual release renderer sources, not a copy of the repaired implementations.
"""
from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
R30 = (ROOT / "src/vr/d3d9/stereo_renderer_r30_r26_safe.cpp").read_text(encoding="utf-8")
R9 = (ROOT / "src/vr/d3d9/stereo_renderer.cpp").read_text(encoding="utf-8")


def definition(source, name):
    match = re.search(rf"^[ \t]*(?:bool|void|HRESULT(?: __stdcall)?|R30ShadowPtr) "
                      rf"{name}\(", source, re.MULTILINE)
    if not match:
        raise AssertionError(f"missing definition: {name}")
    start = source.index("{", match.end())
    depth = 1
    for end in range(start + 1, len(source)):
        if source[end] == "{":
            depth += 1
        elif source[end] == "}":
            depth -= 1
        if depth == 0:
            # Include function-try-block catch when present.
            catch = re.match(r"\s*catch \(\.\.\.\)\s*\{[^{}]*\}", source[end + 1:])
            return source[match.start():end + 1 + (catch.end() if catch else 0)]
    raise AssertionError(f"unterminated definition: {name}")


class D3D9BufferAndResetContract(unittest.TestCase):
    def test_creation_and_nested_resource_detours_publish_first(self):
        install = definition(R30, "R30InstallBufferCreationHooks")
        vertex = definition(R30, "R30EnsureVertexBufferHooks")
        index = definition(R30, "R30EnsureIndexBufferHooks")
        for body in (install, vertex, index):
            self.assertNotIn("safetyhook::create_inline", body,
                             "the worker must not activate an unpublished trampoline")
            self.assertIn("R30PublishBufferHook", body)
        publish = definition(R30, "R30PublishBufferHook")
        creation = publish.index("hook = safetyhook::create_inline")
        disabled = publish.index("StartDisabled", creation)
        self.assertLess(disabled, publish.index("hook.enable()", disabled))
        for body, kind in ((vertex, "Vertex"), (index, "Index")):
            self.assertNotIn(f"R30{kind}BufferReleaseHook", body,
                             "D3D private data now owns retirement, not a Release detour")
            self.assertLess(body.index(f"R30{kind}BufferUnlockHook"),
                            body.index(f"R30{kind}BufferLockHook"))

    def test_r9_worker_publishes_all_callback_trampolines_before_activation(self):
        install = definition(R9, "R9InstallCallbackPolicy")
        create = re.findall(r"= safetyhook::create_inline\([^;]+\);", install)
        self.assertEqual(len(create), 9)
        self.assertTrue(all(call.endswith(", disabled);") for call in create),
                        "R9 must not activate Reset/Present/Draw before publishing originals")
        self.assertIn("StartDisabled", install)
        enable = install.index("hook->enable()")
        self.assertLess(install.rindex("= safetyhook::create_inline"), enable)
        self.assertLess(install.index("if (!*hook)"), enable)
        self.assertLess(enable, install.index("R9InstallReady"))
        rollback = definition(R9, "R9RollbackCallbackPolicy")
        self.assertIn("RetirePublishedHook(*hook)", rollback)
        self.assertNotRegex(rollback, r"\bR9\w*CallbackHook\s*=\s*\{\}",
                            "in-flight detours need the original even after disable")

    def test_outer_r30_callbacks_forward_while_pending_or_failed(self):
        for callback, hook in (
            ("PresentDestR30", "R30PresentR29Hook"),
            ("ResetDestR30", "R30ResetR29Hook"),
            ("DrawPrimitiveDestR30", "R30DrawPrimitiveR29Hook"),
            ("DrawIndexedPrimitiveDestR30", "R30DrawIndexedPrimitiveR29Hook"),
            ("DrawPrimitiveUPDestR30", "R30DrawPrimitiveUPR29Hook"),
            ("DrawIndexedPrimitiveUPDestR30", "R30DrawIndexedPrimitiveUPR29Hook"),
        ):
            with self.subTest(callback=callback):
                body = definition(R30, callback).split("{", 1)[1]
                self.assertRegex(body[:400], rf"if \(!R30OverlayCallbacksArmed\(\)\)\s+"
                                             rf"return {hook}\.stdcall<HRESULT>\(")
        armed = definition(R30, "R30OverlayCallbacksArmed")
        self.assertIn("R30InstallState.load(std::memory_order_acquire)", armed)
        self.assertIn("InstallState::Ready", armed)
        rollback = definition(R30, "R30RollbackHooks")
        self.assertLess(rollback.index("State::Failed"), rollback.index("hook->disable()"))
        self.assertNotRegex(rollback, r"\bR30\w*R29Hook\s*=\s*\{\}")

    def test_failure_retires_optional_work_without_dropping_live_originals(self):
        self.assertNotIn("R30RollbackBufferShadowHooks", definition(R30, "R30StopBufferShadowCapture"),
                         "an in-flight COM detour can still need its published trampoline")
        stop = definition(R30, "R30StopBufferShadowCapture")
        self.assertIn("R30BufferShadowObserversAllowed.store(false", stop)
        for name in ("R30CreateVertexBufferDest", "R30CreateIndexBufferDest",
                     "R30VertexBufferLockDest", "R30IndexBufferLockDest",
                     "R30VertexBufferUnlockDest", "R30IndexBufferUnlockDest"):
            self.assertIn("R30BufferShadowObserversAllowed", definition(R30, name))

    def test_optional_shadow_registration_can_fail_without_throwing(self):
        for kind in ("Vertex", "Index"):
            with self.subTest(kind=kind):
                body = definition(R30, f"R30Ensure{kind}Shadow")
                self.assertRegex(body, r"noexcept\s+try\b")
                self.assertLess(body.index("R30IsGameBuffer"), body.index("R30PublishShadow"))
                publish = definition(R30, "R30PublishShadow")
                self.assertLess(publish.index("R30TotalShadowBudgetBytes"),
                                publish.index("new R30BufferShadow"))
                self.assertLess(publish.index("new R30BufferShadow"), publish.index("SetPrivateData"))
                self.assertIn("D3DSPD_IUNKNOWN", publish)
                self.assertRegex(body, r"catch \(\.\.\.\)\s*\{\s*(?://[^\n]*\n\s*)*return nullptr;")
                for operation in ("Create", "Lock"):
                    name = (f"R30Create{kind}BufferDest" if operation == "Create"
                            else f"R30{kind}BufferLockDest")
                    self.assertRegex(definition(R30, name), r"return hr;\s*\}$")

    def test_foreign_reset_delegates_before_any_game_resource_mutation(self):
        for source, name, hook, first_teardown in (
            (R30, "ResetDestR30", "R30ResetR29Hook", "R30ReleaseSkyGlowResources"),
            (R9, "ResetDestR9", "R9ResetCallbackHook", "R9ReleaseMonoResources"),
        ):
            with self.subTest(renderer=name):
                body = definition(source, name).split("{", 1)[1].lstrip()
                self.assertRegex(body, rf"^if \(!IsGameDevice\(device\)\)\s+"
                                       rf"return {hook}\.stdcall<HRESULT>\(device, params\);")
                self.assertLess(body.index(hook), body.index(first_teardown))


if __name__ == "__main__":
    unittest.main()
