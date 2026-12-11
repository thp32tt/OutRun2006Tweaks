#!/usr/bin/env python3
"""Source wiring checks for the release host; no runtime or HMD claim."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1] / "vrhost/src"
HOST = (ROOT / "main_r23.cpp").read_text(encoding="utf-8")
def runtime(name):
    return (ROOT / "runtime" / name).read_text(encoding="utf-8")
R32 = runtime("r32_direct_submit.hpp")
R26 = runtime("r26_recenter_hardening.hpp")
R23 = runtime("r23_runtime_hardening.hpp")

class Lifecycle(unittest.TestCase):
    def test_poll_distinguishes_loss_from_empty(self):
        pump = HOST.split("XrEventDataBuffer event{", 1)[1].split("XrFrameWaitInfo wi", 1)[0]
        self.assertIn("XR_EVENT_UNAVAILABLE", pump)
        self.assertIn("poll == XR_ERROR_INSTANCE_LOST", pump)
        self.assertIn("poll == XR_SUCCESS &&", pump)
        self.assertIn("event.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING", pump)
        loss = pump.split("XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING", 1)[1].split("CheckXr(poll", 1)[0]
        self.assertIn("instanceLost = true;", loss)
        self.assertIn("quit = true;", loss)
        self.assertIn("break;", loss)
        self.assertLess(pump.index("if (quit) break;"), pump.index("if (!running)"))
        teardown = HOST.split("compositor.Shutdown();")[-1].split("catch (", 1)[0]
        for marker in ("TeardownHostXr(d3d, viewSpace, localSpace, session, instance)", "return instanceLost || !clean ? 1 : 0;"):
            self.assertIn(marker, teardown)

    def test_hidden_frame_finishes_once_without_reconstruction(self):
        self.assertRegex(HOST, r"OutRunVrR32DirectSubmit::EndFrame\(\s*session, &end, fs.shouldRender == XR_TRUE\)")
        dispatch = R32.split("inline XrResult XRAPI_CALL EndFrame(", 1)[1]
        self.assertLess(dispatch.index("PollCompletedAcks();"), dispatch.index("if (!shouldRender)"))
        self.assertLess(dispatch.index("if (!shouldRender)"), dispatch.index("CanFastSubmit(endInfo"))
        hidden = dispatch.split("if (!shouldRender)", 1)[1].split("OutRunVrR23VerifiedBundle::Snapshot verified", 1)[0]
        self.assertIn("SubmitNoLayer(session, endInfo)", hidden)
        self.assertIn("return OutRunVrR23RuntimeHardening::RecordFinalSubmissionResult(", hidden)
        self.assertIn("SourceKind::None, false", hidden)
        self.assertNotIn("OutRunVrR26", hidden)
        submit = R23.split("inline XrResult SubmitNoLayer(", 1)[1].split("inline bool IncomingContainsProjection", 1)[0]
        self.assertIn("safe.layerCount = 0;", submit)
        self.assertIn("safe.layers = nullptr;", submit)
        self.assertIn("OutRunVrFinalTest::EndFrame(session, &safe)", submit)
        self.assertIn("return ::xrEndFrame(session, endInfo);", runtime("openxr_api_compat.hpp"))
        self.assertIn("TrySubmitAnchoredStartupFallback(", R26.split("inline XrResult XRAPI_CALL EndFrame(", 1)[1])

    def test_recenter_requires_actual_layer_receipt(self):
        fallback = R26.split("inline bool TrySubmitAnchoredStartupFallback(", 1)[1].split("inline void WriteSynthetic", 1)[0]
        self.assertIn("RecordFinalSubmissionResult(", fallback)
        self.assertLess(fallback.index("result = OutRunVrFinalTest::EndFrame"), fallback.index("RecordFinalSubmissionResult("))
        end = R26.split("inline XrResult XRAPI_CALL EndFrame(", 1)[1].split("inline XrResult XRAPI_CALL DestroySession", 1)[0]
        self.assertIn("LastSubmittedLayer.load", end)
        self.assertIn("SubmissionSerial.load", end)
        self.assertIn("visibleSubmission", end.split("if (ticket.requestId &&", 1)[1].split("CompletePendingGameRequestAfterVisibleProjection", 1)[0])

if __name__ == "__main__":
    unittest.main()
