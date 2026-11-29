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
assert "if (!proxy::ensure_attached())" in dll
assert dll.index("if (!proxy::ensure_attached())") < dll.index("std::call_once(flag, Plugin_Init)")
assert "if (lpReserved && ArmStaticGameBootstrap(hModule))" in dll
assert dll.index("std::memcpy(BootstrapEntry, BootstrapOriginal") < dll.index("!InitializePluginOutsideLoader()")
assert "jmp dword ptr [BootstrapEntry]" in dll
assert "InitOnceExecuteOnce(&attachOnce" in proxy
assert proxy.index("if (!proxy::ensure_attached() || !DirectInput8Create_orig)") < proxy.index("return DirectInput8Create_orig(")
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
reset = read("src/vr/d3d9/ex_device_upgrade_r13.cpp")
r15 = read("src/vr/d3d9/ex_device_upgrade_r15.cpp")
renderer13 = read("src/vr/d3d9/stereo_renderer_r13.cpp")
renderer22 = read("src/vr/d3d9/stereo_renderer_r22.cpp")
ack = read("vrhost/src/runtime/r32_direct_submit.hpp")
main = read("vrhost/src/main_r23.cpp")
assert "D3DPRESENT_PARAMETERS effective = *params;" in reset
assert "result = deviceEx->ResetEx(&effective, fullscreenPtr);" in reset
assert reset.index("if (SUCCEEDED(result))") < reset.index("*params = effective;")
assert "if (!params || !IsCompatDevice(device))" in r15
assert "ExternalSafetyBlock.load(" in renderer13 and "ExternalSafetyBlock.load(" in renderer22
assert "if (EnsureStereoResources(device) && TrackedDepthStencil &&" in renderer13
assert "if (hr == S_OK)" in ack and "Only S_OK is proof of GPU completion." in ack
assert "if (cc < 2 || cc > cv.size())" in main
host_base = read("vrhost/src/main.cpp")
device = read("src/vr/d3d9/ex_device_upgrade.cpp")
assert "FAILED(enumHr) || !a" in host_base
assert "FAILED(descHr)" in host_base
assert "!out.device || !out.context" in host_base
assert "identity.DriverVersion.QuadPart" in device
assert "if (deviceEx) deviceEx->Release();" in device
assert 'NoteRestoreFailure("EnsureStereoResources/init")' in ring
assert "bool ok=savedRt!=nullptr" in ring
assert 'set "VR_FILE_LOG_ARG=-VR.FileLogging=false"' in launcher
assert 'set "VR_FILE_LOG_ARG=-VR.FileLogging=true"' in launcher
assert 'if /I "%~2"=="diag"' in launcher
assert 'call "%~dp0Start-OutRun.cmd" vr diag' in read("Start-OutRun-VR.cmd")
shadow_test = read("vrhost/tests/car_base_shadow_stereo_smoke.cpp")
assert "mutation.currentDrawSerial = 0" in shadow_test
assert "mutation.nextDrawSerial" not in shadow_test
assert "pending.fence = candidate;" in ack
assert "CopyFence = candidate;" in host
assert "Keep this slot quarantined until resource retirement/Reset." in ring
assert "ReleaseCom(newBackBuffer);return false;" in ring
r14 = read("src/vr/d3d9/ex_device_upgrade_r14.cpp")
track = r14.split("bool R14Track(", 1)[1].split("bool R14TrackDirectOnly(", 1)[0]
assert track.index("device->AddRef();") < track.index("entry->device = device;")
assert track.index("R14Shadows.emplace") < track.index("entry->shadowBytes = reservation.Transfer();")
create_shadow = r14.split("HRESULT R14CreateCpuShadow(", 1)[1].split("ULONG __stdcall TextureReleaseDestR14", 1)[0]
assert create_shadow.index("reservation.Acquire(estimate)") < create_shadow.index("device->CreateTexture(")
assert "struct R14ShadowReservation" in r14
direct = r14.split("bool R14TrackDirectOnly(", 1)[1].split("bool R14TrackDirectLockable(", 1)[0]
assert direct.index("device->AddRef();") < direct.index("entry->device = device;")
assert "return FAILED(hr) ? hr : E_FAIL;" in r14
assert "if (!entry->cpu || !locked || (entry->lockedMask & bit) != 0)" in r14
assert "!locked->pBits || locked->Pitch == 0" in r14
assert "desc.Format != gpuDesc.Format" in r14
assert "!safeSpan(sourcePitch) || !safeSpan(destinationPitch)" in r14
for source in (main, host_base):
    assert source.index("D3DObjects d3d;") < source.index("d3d = CreateD3D11Device(req);")
    assert "if (!getReq)" in source
assert "OutRun2006Tweaks.VR.Host.Singleton" in main
assert "singletonError == ERROR_ALREADY_EXISTS" in main
assert 'if (_wcsicmp(exeName, L"dinput8") == 0 && !DirectInput8Create_orig)' in proxy
assert "if (!lpReserved)" in dll
assert "VirtualQuery(reinterpret_cast<const void*>(address)" in device
assert "bytes <= imageSize - offset" in device
assert "original == &HookedDirect3DCreate9" in device
assert "R14ShadowBudgetBytes / d.Height" in r14
assert "if (!levels || levels > R14MaxTrackedLevels) return 0;" in r14
assert "CreateProcessW(hostPath.c_str(), command.data()" in read("src/vr/settings.cpp")
eligibility = read("src/vr/runtime_eligibility.hpp")
renderer23 = read("src/vr/d3d9/stereo_renderer_r23.cpp")
assert "RendererSafetyBlock" in eligibility
assert "SetRendererSafetyBlock(true)" in ring
assert "return savedRt&&attempt();" in ring
assert "R23NativeBackbufferRestored(device)" in renderer23
assert "RendererRequiresNativeReset = true;" in renderer23
assert "RendererRequiresNativeReset = false;" in renderer13
assert "r == XR_SESSION_LOSS_PENDING" in host_base
assert "void SuspendSession() noexcept" in host_base
assert "state_->hostInteropProbeAckToken = 0;" in host_base
assert "mapped.pData && mapped.RowPitch >= 4" in host_base
assert "reconnectAttempt >= 3" in main
assert "QueryProcessLiveness(expectedGamePid)" in main
assert "CheckXr(pollResult, \"xrPollEvent\")" in main
assert "XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING" in main
assert "if (recoverable) return restartHost();" in main
assert "compressedRowBytes > rowBytes" in r14
assert "OUTRUN_VR_RECONNECT_PARENT_PID" in main
assert "WaitForSingleObject(parent, 10000)" in main
assert "EnsureDirectTransportHostEpoch()" in ring
assert "WaitForSingleObject(previous, 0) == WAIT_OBJECT_0" in ring
assert "else terminated = GetLastError() == ERROR_INVALID_PARAMETER;" in ring
assert "DirectTransportHostPid = hostPid;" in ring
print("v0.03 failure-path source guards PASS (not a runtime test)")
