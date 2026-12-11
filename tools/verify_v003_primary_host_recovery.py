#!/usr/bin/env python3
"""Check the release host's real wiring; no graphics-runtime or hardware claim."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / 'vrhost/src/main.cpp').read_text(encoding='utf-8')
R23 = (ROOT / 'vrhost/src/main_r23.cpp').read_text(encoding='utf-8')


class HostRecovery(unittest.TestCase):
    def test_primary_sets_are_borrowed_from_session(self):
        swap = MAIN.split('struct SwapchainSet', 1)[1].split('struct CaptureStatus', 1)[0]
        self.assertNotIn('xrDestroySwapchain(', swap)
        self.assertIn('ReleaseCom(pair[0]);', swap)
        self.assertIn('ReleaseCom(pair[1]);', swap)
        self.assertNotIn('handle = XR_NULL_HANDLE;', swap.split('void ReleaseViews', 1)[1])
        self.assertIn('projection_.ReleaseViews();', MAIN)
        self.assertIn('theater_.ReleaseViews();', MAIN)

    def test_teardown_drains_bound_context_on_normal_and_exception_exit(self):
        for source in (MAIN, R23):
            entry = source.split('int main(int argc, char** argv)', 1)[1]
            self.assertIn('D3DObjects d3d;', entry.split('try', 1)[0])
            self.assertEqual(entry.count('TeardownHostXr(d3d, viewSpace, localSpace, session, instance)'), 2)
            self.assertNotIn('xrDestroySession(', entry)
        body = MAIN.split('OutRunVrHostRecovery::Drain DrainHostGraphics', 1)[1].split('D3DObjects CreateD3D11Device', 1)[0]
        self.assertLess(body.index('DrainHostGraphics('), body.index('xrDestroySession(session)'))
        self.assertIn('D3D11_QUERY_EVENT', MAIN)
        self.assertIn('D3D11_ASYNC_GETDATA_DONOTFLUSH', body)
        self.assertIn('GetDeviceRemovedReason()', body)
        self.assertIn('Sleep(1)', body)

    def test_adapter_failure_is_not_dereferenced_or_matched_on_empty_luid(self):
        find = MAIN.split('IDXGIAdapter1* FindAdapter(', 1)[1].split('struct D3DObjects', 1)[0]
        self.assertLess(find.index('if (!f)'), find.index('f->EnumAdapters1'))
        self.assertLess(find.index('FAILED(enumHr) || !a'), find.index('a->GetDesc1('))
        self.assertIn('SUCCEEDED(a->GetDesc1(&d)) && SameLuid(', find)

    def test_capture_outage_without_direct_transport_is_explicit(self):
        startup = MAIN.split('bool Initialize()', 1)[1].split('CreateShaders();', 1)[0]
        self.assertIn('CaptureStartupAllowed(', startup)
        duplicate = MAIN.split('bool RecreateDuplication(', 1)[1].split('bool EnsureSource', 1)[0]
        self.assertNotIn('throw ', duplicate)

    def test_rebind_retries_do_not_bypass_backoff_or_republish_old_pixels(self):
        for source, capture_start in ((MAIN, 'CaptureStatus Capture('), (R23, 'CaptureStatus R23Capture(')):
            cap = source.split(capture_start, 1)[1].split('AcquireNextFrame', 1)[0]
            self.assertIn('BindCaptureOutput(false)', cap)
            self.assertNotIn('RecreateDuplication(', cap)
        bind = MAIN.split('bool BindCaptureOutput(bool initial)', 1)[1].split('bool RecreateDuplication(', 1)[0]
        self.assertLess(bind.index('captureRetry_.Ready('), bind.index('device_->QueryInterface('))
        self.assertLess(bind.index('RetireCaptureOutput();'), bind.index('if (!IsWindow(hwnd_))'))
        self.assertIn('FAILED(enumHr) || !out', bind)
        self.assertIn('SUCCEEDED(out->GetDesc(&d))', bind)

if __name__ == '__main__':
    unittest.main()
